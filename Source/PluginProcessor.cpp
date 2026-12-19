#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    // Диапазоны: 0 = ДВ (длинные), 1 = СВ (средние), 2 = КВ (короткие)
    constexpr float kBandHp[3]   = { 100.f,  80.f, 180.f };   // ограничение АЧХ тракта
    constexpr float kBandLp[3]   = { 2800.f, 4500.f, 6500.f };
    constexpr float kNoiseLp[3]  = { 1800.f, 4000.f, 9000.f }; // цвет шипения
    constexpr float kFade[3]     = { 0.25f, 0.6f, 1.0f };      // глубина замираний (QSB)
    constexpr float kDrift[3]    = { 0.3f, 0.6f, 1.0f };       // уход настройки
    constexpr float kCrackle[3]  = { 1.5f, 1.0f, 0.6f };       // атмосферные разряды
    constexpr float kHiss[3]     = { 0.8f, 1.0f, 1.3f };
    constexpr float kHum[3]      = { 1.5f, 0.8f, 0.3f };       // фон 50 Гц
    constexpr float kWhistle[3]  = { 0.1f, 0.5f, 1.0f };       // гетеродинный свист
}

RyabProcessor::RyabProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pFreq  = apvts.getRawParameterValue ("freq");
    pWidth = apvts.getRawParameterValue ("width");
    pDrive = apvts.getRawParameterValue ("drive");
    pNoise = apvts.getRawParameterValue ("noise");
    pLink  = apvts.getRawParameterValue ("link");
    pMix   = apvts.getRawParameterValue ("mix");
    pFocus = apvts.getRawParameterValue ("focus");
    pBand  = apvts.getRawParameterValue ("band");
    pMono  = apvts.getRawParameterValue ("mono");
    pPower = apvts.getRawParameterValue ("power");
    ch[0].rng.setSeed (1234); ch[1].rng.setSeed (5678);
}

juce::AudioProcessorValueTreeState::ParameterLayout RyabProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    NormalisableRange<float> fr (20.f, 20000.f);
    fr.setSkewForCentre (1000.f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "freq", 1 }, "Frequency", fr, 1000.f));

    auto pct = [&p] (const char* id, const char* name, float def)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name,
                                                            NormalisableRange<float> (0.f, 1.f), def));
    };
    pct ("width", "Width", 0.6f);
    pct ("drive", "Drive", 0.3f);
    pct ("noise", "Interference", 0.3f);
    pct ("link",  "Link", 0.8f);        // 1 = уверенный приём, ниже -> замирания, дрейф, провалы
    pct ("mix",   "Mix", 1.0f);
    pct ("focus", "Focus", 0.3f);

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "band", 1 }, "Band",
                                                         StringArray { "LW", "MW", "SW" }, 1));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "mono", 1 }, "Mono", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "power", 1 }, "Power", true));
    return { p.begin(), p.end() };
}

bool RyabProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    if (l.getMainOutputChannelSet() != l.getMainInputChannelSet()) return false;
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::mono()
        || l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void RyabProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    const int n = juce::nextPowerOfTwo ((int) (sr * 0.03));
    for (auto& c : ch)
    {
        c.delay.assign ((size_t) n, 0.f);
        c.wpos = 0; c.held = 0; c.holdCount = 0; c.crackleEnv = 0; c.gateLeft = 0; c.env = 0; c.grainState = 0;
        for (auto* b : { &c.hp[0], &c.hp[1], &c.lp[0], &c.lp[1], &c.peak, &c.bandHp, &c.bandLp, &c.noiseLp, &c.noiseHp })
            b->reset();
    }
    freqSm.reset (sr, 0.03);  freqSm.setCurrentAndTargetValue (pFreq->load());
    widthSm.reset (sr, 0.03); widthSm.setCurrentAndTargetValue (pWidth->load());
    mixSm.reset (sr, 0.03);   mixSm.setCurrentAndTargetValue (pMix->load());
    focusSm.reset (sr, 0.03); focusSm.setCurrentAndTargetValue (pFocus->load());
    coefCount = 0; dropLeft = 0; dropGain = 1.f;
}

void RyabProcessor::updateFilters (float fc, float widthOct, float focus, int band)
{
    const float half = std::pow (2.f, widthOct * 0.5f);
    const float lo = fc / half, hi = fc * half;
    for (auto& c : ch)
    {
        c.hp[0].set (Biquad::HP, sr, lo, 0.707);  c.hp[1].set (Biquad::HP, sr, lo, 0.707);
        c.lp[0].set (Biquad::LP, sr, hi, 0.707);  c.lp[1].set (Biquad::LP, sr, hi, 0.707);
        c.peak.set (Biquad::Peak, sr, fc, 1.2 + focus * 7.0, focus * 14.0);
        c.bandHp.set (Biquad::HP, sr, kBandHp[band], 0.707);
        c.bandLp.set (Biquad::LP, sr, kBandLp[band], 0.8);
        c.noiseLp.set (Biquad::LP, sr, kNoiseLp[band], 0.707);
        c.noiseHp.set (Biquad::HP, sr, 40.0, 0.707);
    }
}

void RyabProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nCh = juce::jmin (buffer.getNumChannels(), 2);
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);

    if (pPower->load() < 0.5f) { inputLevel = 0.f; return; }   // «Сеть» выключена = bypass

    const int band = juce::jlimit (0, 2, (int) std::lround (pBand->load()));
    const float drive = pDrive->load(), noiseAmt = pNoise->load(), link = pLink->load();
    const bool mono = pMono->load() > 0.5f;
    freqSm.setTargetValue (juce::jmax (20.f, pFreq->load()));
    widthSm.setTargetValue (pWidth->load());
    mixSm.setTargetValue (pMix->load());
    focusSm.setTargetValue (pFocus->load());

    const float fs = (float) sr;
    const float fadeDepth = (1.f - link) * kFade[band];
    const float g = noiseAmt * (0.5f + 0.5f * (1.f - link));          // «грануляция»
    const int   K = 1 + (int) (g * 6.f);                              // понижение частоты дискретизации
    const float crushQ = std::pow (2.f, 15.f - g * 8.f);              // понижение разрядности
    const float gapProb = g * g * 25.f / fs;                          // микро-выпадения
    const float crackleProb = noiseAmt * noiseAmt * 40.f * kCrackle[band] / fs;
    const float hissAmp = 0.25f * noiseAmt * kHiss[band];
    const float humAmp = 0.03f * noiseAmt * kHum[band];
    const float whAmp = 0.05f * noiseAmt * noiseAmt * kWhistle[band];
    const float driftDepth = (1.f - link) * kDrift[band] * 0.003f * fs;
    const float preGain = 1.f + drive * 14.f;
    const float bias = 0.12f * drive, biasOut = std::tanh (bias);
    const float norm = 1.f / (1.f + 2.f * drive);
    const float agcA = 1.f - std::exp (-1.f / (0.005f * fs));
    const float agcR = 1.f - std::exp (-1.f / (0.25f * fs));

    float level = 0.f;
    float strength = 1.f, whistle = 0.f, hum = 0.f, driftMod = 0.f, makeup = 1.f;

    auto run = [&] (Chan& s, float x) -> float
    {
        // 1) тракт настройки: полосовой фильтр + резонанс «Фокус»
        float y = s.hp[1].process (s.hp[0].process (x));
        y = s.lp[1].process (s.lp[0].process (y));
        y = s.peak.process (y) * makeup;

        // 2) уход настройки (вибрато от линии задержки)
        const int N = (int) s.delay.size();
        s.delay[(size_t) s.wpos] = y;
        float rp = (float) s.wpos - (6.f + driftDepth * (1.3f + driftMod));
        while (rp < 0.f) rp += (float) N;
        const int i0 = (int) rp; const float fr = rp - (float) i0;
        const int i1 = (i0 + 1 >= N) ? 0 : i0 + 1;
        y = s.delay[(size_t) i0] * (1.f - fr) + s.delay[(size_t) i1] * fr;
        if (++s.wpos >= N) s.wpos = 0;

        // 3) ламповое насыщение (асимметричное)
        y = (std::tanh (preGain * y + bias) - biasOut) * norm;

        // 4) полоса тракта выбранного диапазона
        y = s.bandLp.process (s.bandHp.process (y));

        // 5) грануляция: sample&hold, bitcrush, микро-выпадения, шумовая АМ
        if (s.holdCount <= 0) { s.held = y; s.holdCount = K; }
        --s.holdCount; y = s.held;
        y = std::round (y * crushQ) / crushQ;
        if (s.gateLeft > 0) { --s.gateLeft; y *= 0.1f; }
        else if (s.rng.nextFloat() < gapProb) s.gateLeft = (int) (fs * (0.001f + 0.007f * s.rng.nextFloat()));
        s.grainState += 0.05f * ((s.rng.nextFloat() * 2.f - 1.f) - s.grainState);
        y *= juce::jmax (0.f, 1.f + g * 5.f * s.grainState);

        // 6) замирания / провалы сигнала
        y *= strength;

        // 7) АРУ: шум громче в паузах
        const float a = std::abs (y);
        s.env += (a > s.env ? agcA : agcR) * (a - s.env);
        const float duck = 1.f / (1.f + 8.f * s.env);

        // 8) помехи: шипение, потрескивание, фон 50 Гц, свист гетеродина
        float nz = s.noiseHp.process (s.noiseLp.process (s.rng.nextFloat() * 2.f - 1.f)) * hissAmp;
        if (s.rng.nextFloat() < crackleProb)
        {
            s.crackleEnv = (s.rng.nextBool() ? 1.f : -1.f) * (0.2f + 0.8f * s.rng.nextFloat() * s.rng.nextFloat());
            s.crackleDecay = 0.85f + 0.14f * s.rng.nextFloat();
        }
        const float crackle = s.crackleEnv * (s.rng.nextFloat() * 2.f - 1.f) * (0.4f + noiseAmt);
        s.crackleEnv *= s.crackleDecay;

        y += (nz + crackle) * duck + hum + whistle * (0.5f + 0.5f * duck);
        return y;
    };

    for (int i = 0; i < n; ++i)
    {
        const float fc = freqSm.getNextValue();
        const float w01 = widthSm.getNextValue();
        const float mix = mixSm.getNextValue();
        const float focus = focusSm.getNextValue();

        if (--coefCount <= 0)
        {
            updateFilters (fc, 0.25f + w01 * 4.75f, focus, band);
            makeup = 1.f + 2.f * (1.f - w01);
            coefCount = 32;
        }

        // общие модуляторы
        const float rates[3] = { 0.19f, 0.47f, 1.3f };
        for (int k = 0; k < 3; ++k) { fadePh[k] += twoPi * rates[k] / fs; if (fadePh[k] > twoPi) fadePh[k] -= twoPi; }
        const float f01 = 0.5f + 0.3f * std::sin (fadePh[0]) + 0.15f * std::sin (fadePh[1]) + 0.05f * std::sin (fadePh[2]);

        if (dropLeft > 0) --dropLeft;
        else if (link < 0.65f && sharedRng.nextFloat() < (0.65f - link) * 1.5f * kFade[band] / fs)
            dropLeft = (int) (fs * (0.03f + 0.25f * sharedRng.nextFloat()));
        dropGain += ((dropLeft > 0 ? 0.f : 1.f) - dropGain) * 0.003f;
        strength = juce::jlimit (0.f, 1.f, 1.f - fadeDepth * (1.f - f01) * 1.1f) * dropGain;

        driftPh[0] += twoPi * 0.37f / fs; driftPh[1] += twoPi * 4.1f / fs;
        for (auto& ph : driftPh) if (ph > twoPi) ph -= twoPi;
        driftMod = std::sin (driftPh[0]) + 0.2f * std::sin (driftPh[1]);

        wLfoPh += twoPi * 0.06f / fs; wGatePh += twoPi * 0.13f / fs;
        if (wLfoPh > twoPi) wLfoPh -= twoPi;
        if (wGatePh > twoPi) wGatePh -= twoPi;
        whistlePh += twoPi * (400.f + 3200.f * (0.5f + 0.5f * std::sin (wLfoPh))) / fs;
        if (whistlePh > twoPi) whistlePh -= twoPi;
        whistle = std::sin (whistlePh) * juce::jlimit (0.f, 1.f, (std::sin (wGatePh) - 0.1f) * 2.f) * whAmp;

        humPh += twoPi * 50.f / fs; if (humPh > twoPi) humPh -= twoPi;
        hum = (std::sin (humPh) + 0.5f * std::sin (2.f * humPh) + 0.3f * std::sin (3.f * humPh)) * humAmp;

        float in[2] = { 0.f, 0.f }, out[2] = { 0.f, 0.f };
        for (int c = 0; c < nCh; ++c) in[c] = buffer.getReadPointer (c)[i];
        if (nCh == 1) in[1] = in[0];
        if (mono) in[0] = in[1] = 0.5f * (in[0] + in[1]);
        level = juce::jmax (level, std::abs (in[0]), std::abs (in[1]));

        for (int c = 0; c < nCh; ++c)
        {
            const float wet = std::tanh (run (ch[c], in[c]) * 1.2f);
            out[c] = in[c] * (1.f - mix) + wet * mix;
        }
        if (mono && nCh == 2) out[0] = out[1] = 0.5f * (out[0] + out[1]);
        for (int c = 0; c < nCh; ++c) buffer.getWritePointer (c)[i] = out[c];
    }
    inputLevel = inputLevel.load() * 0.8f + level * 0.2f;
}

juce::AudioProcessorEditor* RyabProcessor::createEditor() { return new RyabEditor (*this); }

void RyabProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, dest);
}
void RyabProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RyabProcessor(); }

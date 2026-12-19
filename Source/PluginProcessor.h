#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

// Простой биквад (RBJ), без аллокаций на аудио-потоке
struct Biquad
{
    enum Type { LP, HP, Peak };
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void set (Type t, double sr, double f, double q, double gainDb = 0.0)
    {
        f = juce::jlimit (5.0, sr * 0.45, f);
        const double w0 = juce::MathConstants<double>::twoPi * f / sr;
        const double c = std::cos (w0), s = std::sin (w0), al = s / (2.0 * q);
        double B0, B1, B2, A0, A1, A2;
        switch (t)
        {
            case LP:   B0 = (1 - c) / 2; B1 = 1 - c; B2 = (1 - c) / 2; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case HP:   B0 = (1 + c) / 2; B1 = -(1 + c); B2 = (1 + c) / 2; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            default:
            {
                const double A = std::pow (10.0, gainDb / 40.0);
                B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A;
                A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A;
                break;
            }
        }
        b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
        a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
    }
    inline float process (float x) noexcept
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0; }
};

class RyabProcessor : public juce::AudioProcessor
{
public:
    RyabProcessor();
    ~RyabProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Ryab-117"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<float> inputLevel { 0.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void updateFilters (float fc, float widthOct, float focus, int band);

    struct Chan
    {
        Biquad hp[2], lp[2], peak, bandHp, bandLp, noiseLp, noiseHp;
        std::vector<float> delay;
        int wpos = 0;
        float held = 0.f; int holdCount = 0;
        float crackleEnv = 0.f, crackleDecay = 0.9f;
        int gateLeft = 0;
        float grainState = 0.f;
        float env = 0.f;
        juce::Random rng;
    };

    std::atomic<float> *pFreq {}, *pWidth {}, *pDrive {}, *pNoise {}, *pLink {},
                       *pMix {}, *pFocus {}, *pBand {}, *pMono {}, *pPower {};
    Chan ch[2];
    double sr = 44100.0;
    int coefCount = 0;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> freqSm;
    juce::SmoothedValue<float> widthSm, mixSm, focusSm;

    float fadePh[3] {}, driftPh[2] {}, wLfoPh = 0, wGatePh = 0, whistlePh = 0, humPh = 0;
    int dropLeft = 0;
    float dropGain = 1.f;
    juce::Random sharedRng;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RyabProcessor)
};

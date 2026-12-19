#include "PluginEditor.h"

#define T8(s) juce::String::fromUTF8 (s)
using juce::Colour; using juce::Rectangle;

static juce::Font fnt (float h, int style = juce::Font::plain)
{
    return juce::Font (juce::FontOptions (h, style));
}

// ---------------------------------------------------------------- LookAndFeel
void RyabLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                 float start, float end, juce::Slider&)
{
    auto b = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.f);
    const float r = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f;
    const auto c = b.getCentre();
    const float kr = r * 0.74f;
    const float ang = start + pos * (end - start);
    auto pt = [&] (float a, float rad) { return juce::Point<float> (c.x + rad * std::sin (a), c.y - rad * std::cos (a)); };

    // риски шкалы
    g.setColour (Colour (0xff2b2417));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (float) i / 10.f * (end - start);
        g.drawLine ({ pt (a, r * 0.84f), pt (a, r * 0.97f) }, i % 5 == 0 ? 2.f : 1.2f);
    }
    // тень
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (Rectangle<float> (kr * 2.f, kr * 2.f).withCentre ({ c.x + 2.f, c.y + 4.f }));
    // тёмное кольцо
    g.setColour (Colour (0xff2a2418));
    g.fillEllipse (Rectangle<float> (kr * 2.f, kr * 2.f).withCentre (c));
    // насечка по краю
    g.setColour (Colour (0xff8a7a58).withAlpha (0.7f));
    for (int i = 0; i < 48; ++i)
    {
        const float a = (float) i / 48.f * juce::MathConstants<float>::twoPi;
        g.drawLine ({ pt (a, kr * 0.9f), pt (a, kr * 0.99f) }, 1.f);
    }
    // металлическая крышка
    const float tr = kr * 0.86f;
    g.setGradientFill (juce::ColourGradient (Colour (0xfffaf3e0), c.x - tr * 0.5f, c.y - tr * 0.6f,
                                             Colour (0xff6e6249), c.x + tr, c.y + tr, true));
    g.fillEllipse (Rectangle<float> (tr * 2.f, tr * 2.f).withCentre (c));
    g.setColour (Colour (0xff3a3122).withAlpha (0.5f));
    g.drawEllipse (Rectangle<float> (tr * 1.3f, tr * 1.3f).withCentre (c), 1.f);
    // указатель
    g.setColour (Colour (0xff1c170d));
    g.drawLine ({ pt (ang, tr * 0.25f), pt (ang, tr * 0.92f) }, juce::jmax (2.f, r * 0.07f));
}

void RyabLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const Colour&, bool hl, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.5f);
    const bool power = b.getComponentID() == "power";
    const bool on = b.getToggleState();
    Colour top = power ? (on ? Colour (0xffc23a2e) : Colour (0xff6a2a24)) : Colour (0xff6b6458);
    Colour bot = power ? (on ? Colour (0xff7a1d16) : Colour (0xff3d1612)) : Colour (0xff2c2922);
    if (hl) top = top.brighter (0.15f);
    if (down) r.translate (0.f, 1.5f);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (r.translated (0.f, 2.5f), 5.f);
    g.setGradientFill (juce::ColourGradient (top, 0.f, r.getY(), bot, 0.f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 5.f);
    g.setColour (Colour (0xff15120c));
    g.drawRoundedRectangle (r, 5.f, 1.5f);
    if (! power)   // оранжевый индикатор под активной кнопкой диапазона
    {
        g.setColour (on ? Colour (0xffffa530) : Colour (0xff4a3a22));
        g.fillRoundedRectangle (Rectangle<float> (r.getWidth() * 0.45f, 3.f).withCentre ({ r.getCentreX(), r.getBottom() - 6.f }), 1.5f);
    }
}

void RyabLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool down)
{
    g.setColour (juce::Colours::white.withAlpha (0.92f));
    g.setFont (fnt (16.f, juce::Font::bold));
    auto r = b.getLocalBounds().reduced (2);
    if (down) r.translate (0, 1);
    g.drawFittedText (b.getButtonText(), r.withTrimmedBottom (b.getComponentID() == "power" ? 0 : 6),
                      juce::Justification::centred, 1);
}

// ---------------------------------------------------------------- Editor
RyabEditor::RyabEditor (RyabProcessor& p) : juce::AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&look);
    setSize (720, 435);

    auto initKnob = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters (1.25f * juce::MathConstants<float>::pi, 2.75f * juce::MathConstants<float>::pi, true);
        s.setPopupDisplayEnabled (true, true, this);
        addAndMakeVisible (s);
    };
    for (auto* s : { &sFreq, &sWidth, &sDrive, &sNoise, &sLink, &sMix, &sFocus }) initKnob (*s);

    auto& st = proc.apvts;
    aFreq  = std::make_unique<SA> (st, "freq",  sFreq);
    aWidth = std::make_unique<SA> (st, "width", sWidth);
    aDrive = std::make_unique<SA> (st, "drive", sDrive);
    aNoise = std::make_unique<SA> (st, "noise", sNoise);
    aLink  = std::make_unique<SA> (st, "link",  sLink);
    aMix   = std::make_unique<SA> (st, "mix",   sMix);
    aFocus = std::make_unique<SA> (st, "focus", sFocus);

    bLW.setButtonText (T8 ("ДВ")); bMW.setButtonText (T8 ("СВ")); bSW.setButtonText (T8 ("КВ"));
    bMono.setButtonText (T8 ("МОНО")); bPower.setButtonText (T8 ("СЕТЬ"));
    bPower.setComponentID ("power");
    int idx = 0;
    for (auto* b : { &bLW, &bMW, &bSW })
    {
        const int i = idx++;
        b->onClick = [this, i]
        {
            if (auto* prm = proc.apvts.getParameter ("band"))
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
        };
        addAndMakeVisible (*b);
    }
    bMono.setClickingTogglesState (true);
    bPower.setClickingTogglesState (true);
    addAndMakeVisible (bMono); addAndMakeVisible (bPower);
    aMono  = std::make_unique<BA> (st, "mono",  bMono);
    aPower = std::make_unique<BA> (st, "power", bPower);

    startTimerHz (30);
}

RyabEditor::~RyabEditor() { stopTimer(); setLookAndFeel (nullptr); }

void RyabEditor::timerCallback()
{
    const int band = (int) std::lround (proc.apvts.getRawParameterValue ("band")->load());
    bLW.setToggleState (band == 0, juce::dontSendNotification);
    bMW.setToggleState (band == 1, juce::dontSendNotification);
    bSW.setToggleState (band == 2, juce::dontSendNotification);
    glow += (juce::jmin (1.f, proc.inputLevel.load() * 3.f) - glow) * 0.3f;
    repaint (266, 24, 424, 100);
    repaint (640, 348, 24, 24);
}

void RyabEditor::resized()
{
    auto big = [] (juce::Slider& s, int cx, int cy) { s.setBounds (cx - 54, cy - 54, 108, 108); };
    auto small = [] (juce::Slider& s, int cx, int cy, int r = 37) { s.setBounds (cx - r, cy - r, r * 2, r * 2); };
    big (sFreq, 105, 245);   small (sWidth, 218, 245); small (sDrive, 315, 245);
    small (sNoise, 410, 245); small (sLink, 508, 245); big (sMix, 620, 245);
    small (sFocus, 355, 372, 24);
    bLW.setBounds (54, 332, 72, 44); bMW.setBounds (132, 332, 72, 44); bSW.setBounds (210, 332, 72, 44);
    bMono.setBounds (433, 332, 92, 44); bPower.setBounds (548, 332, 84, 44);
}

void RyabEditor::drawGrille (juce::Graphics& g, Rectangle<float> r)
{
    g.setColour (Colour (0xff201d19)); g.fillRoundedRectangle (r, 6.f);
    g.setColour (Colour (0xff3b3630));
    for (float y = r.getY() + 5.f; y < r.getBottom() - 3.f; y += 5.f) g.drawLine (r.getX() + 4.f, y, r.getRight() - 4.f, y, 1.5f);
    g.setColour (Colour (0xff0c0a08)); g.drawRoundedRectangle (r, 6.f, 2.f);
    auto lf = fnt (44.f, juce::Font::italic | juce::Font::bold);
    g.setFont (juce::Font (juce::FontOptions ("Times New Roman", 44.f, juce::Font::italic | juce::Font::bold)));
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawText (T8 ("Рябь-117"), r.translated (2.f, 2.f), juce::Justification::centred);
    g.setColour (Colour (0xfff3e8cf));
    g.drawText (T8 ("Рябь-117"), r, juce::Justification::centred);
    (void) lf;
}

void RyabEditor::drawDisplay (juce::Graphics& g, Rectangle<float> d)
{
    const float freq = proc.apvts.getRawParameterValue ("freq")->load();
    const float w01  = proc.apvts.getRawParameterValue ("width")->load();
    const float wOct = 0.25f + w01 * 4.75f;

    g.setGradientFill (juce::ColourGradient (Colour (0xff17130d), 0.f, d.getY(), Colour (0xff0a0805), 0.f, d.getBottom(), false));
    g.fillRoundedRectangle (d, 8.f);
    g.setColour (Colour (0xff050403)); g.drawRoundedRectangle (d, 8.f, 3.f);

    auto sc = Rectangle<float> (d.getX() + 18.f, d.getY() + 38.f, d.getWidth() - 62.f, 1.f);
    auto xOf = [&] (float f) { return sc.getX() + sc.getWidth() * (std::log10 (juce::jlimit (20.f, 20000.f, f)) - std::log10 (20.f)) / 3.f; };
    const auto amber = Colour (0xffffa83a);

    // полоса пропускания
    const float lo = xOf (freq / std::pow (2.f, wOct * 0.5f)), hi = xOf (freq * std::pow (2.f, wOct * 0.5f));
    g.setColour (amber.withAlpha (0.10f + 0.05f * glow));
    g.fillRect (Rectangle<float> (lo, d.getY() + 30.f, hi - lo, 38.f));

    // шкала
    g.setColour (Colour (0xffd9c9a0));
    g.drawLine (sc.getX(), sc.getY(), sc.getRight(), sc.getY(), 1.f);
    g.setFont (fnt (12.f, juce::Font::bold));
    for (float dec : { 10.f, 100.f, 1000.f, 10000.f })
        for (int m = 1; m <= 9; ++m)
        {
            const float f = dec * (float) m;
            if (f < 20.f || f > 20000.f) continue;
            g.drawLine (xOf (f), sc.getY(), xOf (f), sc.getY() + 5.f, 1.f);
        }
    const float marks[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
    const char* names[] = { "20", "50", "100", "200", "500", "1к", "2к", "5к", "10к", "20к" };
    for (int i = 0; i < 10; ++i)
    {
        g.drawLine (xOf (marks[i]), sc.getY(), xOf (marks[i]), sc.getY() + 9.f, 1.5f);
        g.drawText (T8 (names[i]), Rectangle<float> (46.f, 16.f).withCentre ({ xOf (marks[i]), d.getY() + 20.f }), juce::Justification::centred);
    }
    g.drawText (T8 ("Гц"), Rectangle<float> (d.getRight() - 36.f, d.getY() + 28.f, 28.f, 16.f), juce::Justification::centredLeft);

    // стрелка настройки
    const float nx = xOf (freq);
    for (int k = 0; k < 4; ++k)
    {
        g.setColour (amber.withAlpha ((0.07f + 0.05f * glow) * (float) (4 - k)));
        g.drawLine (nx, d.getY() + 28.f, nx, d.getY() + 66.f, 8.f - 2.f * (float) k);
    }
    g.setColour (Colour (0xffffc060));
    g.drawLine (nx, d.getY() + 28.f, nx, d.getY() + 66.f, 1.6f);
    juce::Path tri; tri.addTriangle (nx - 5.f, d.getY() + 70.f, nx + 5.f, d.getY() + 70.f, nx, d.getY() + 62.f);
    g.setColour (amber); g.fillPath (tri);

    g.setColour (Colour (0xffe8dcc0));
    g.setFont (fnt (14.f, juce::Font::bold));
    g.drawText (juce::String (juce::roundToInt (freq)) + T8 (" Гц"),
                Rectangle<float> (d.getX(), d.getBottom() - 26.f, d.getWidth(), 20.f), juce::Justification::centred);
}

void RyabEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colour (0xff0d0d0d));
    auto panel = getLocalBounds().toFloat().reduced (6.f);
    g.setGradientFill (juce::ColourGradient (Colour (0xffe6dabf), 0.f, panel.getY(), Colour (0xffb5a582), 0.f, panel.getBottom(), false));
    g.fillRoundedRectangle (panel, 14.f);
    g.setColour (Colour (0xff1a1710)); g.drawRoundedRectangle (panel, 14.f, 3.f);

    drawGrille (g, { 30.f, 28.f, 222.f, 92.f });
    drawDisplay (g, { 266.f, 24.f, 424.f, 100.f });

    g.setColour (Colour (0xff2b2417));
    g.setFont (fnt (15.f, juce::Font::bold));
    struct L { const char* t; int cx, y; };
    const L labels[] = { { "ЧАСТОТА", 105, 170 }, { "ШИРИНА", 218, 190 }, { "ДРАЙВ", 315, 190 },
                         { "ПОМЕХИ", 410, 190 }, { "СВЯЗЬ", 508, 190 }, { "МИКС", 620, 170 } };
    for (auto& l : labels)
        g.drawText (T8 (l.t), Rectangle<int> (110, 20).withCentre ({ l.cx, l.y }), juce::Justification::centred);
    g.setFont (fnt (12.f, juce::Font::bold));
    g.drawText (T8 ("ФОКУС"), Rectangle<int> (80, 16).withCentre ({ 355, 336 }), juce::Justification::centred);

    // лампочка «Сеть»
    const bool on = proc.apvts.getRawParameterValue ("power")->load() > 0.5f;
    const Rectangle<float> led (644.f, 352.f, 16.f, 16.f);
    if (on) { g.setColour (Colour (0xffff7a1a).withAlpha (0.25f + 0.2f * glow)); g.fillEllipse (led.expanded (6.f)); }
    g.setColour (on ? Colour (0xffffa040) : Colour (0xff5a3a1a)); g.fillEllipse (led);
    g.setColour (Colour (0xff2a1a0a)); g.drawEllipse (led, 1.5f);
}

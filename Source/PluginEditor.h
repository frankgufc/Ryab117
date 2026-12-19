#pragma once
#include "PluginProcessor.h"

class RyabLook : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float start, float end, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
};

class RyabEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RyabEditor (RyabProcessor&);
    ~RyabEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void drawDisplay (juce::Graphics&, juce::Rectangle<float>);
    void drawGrille (juce::Graphics&, juce::Rectangle<float>);

    RyabProcessor& proc;
    RyabLook look;
    juce::Slider sFreq, sWidth, sDrive, sNoise, sLink, sMix, sFocus;
    juce::TextButton bLW, bMW, bSW, bMono, bPower;

    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    using BA = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<SA> aFreq, aWidth, aDrive, aNoise, aLink, aMix, aFocus;
    std::unique_ptr<BA> aMono, aPower;
    float glow = 0.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RyabEditor)
};

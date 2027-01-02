#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class PortalVioletLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PortalVioletLookAndFeel();
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;
};

class PortalOrbVisualizer : public juce::Component, private juce::Timer
{
public:
    explicit PortalOrbVisualizer (GritboxProcessor& p);
    void paint (juce::Graphics& g) override;
private:
    void timerCallback() override { repaint(); }
    GritboxProcessor& processor;
    float animPhase = 0.0f;
};

class GritboxEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GritboxEditor (GritboxProcessor&);
    ~GritboxEditor() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    void timerCallback() override;
    void syncModeVisibility();
    void savePresetDialog();

    GritboxProcessor& processor;
    PortalVioletLookAndFeel lnf;
    PortalOrbVisualizer orb;

    juce::ComboBox presetBox;
    juce::TextButton savePresetBtn { "SAVE" };
    juce::TextButton arpModeButton { "ARP WINDOW" };

    // Осцилляторы и режим
    juce::ComboBox osc1WaveBox, osc2WaveBox, playModeBox;
    juce::Slider osc1Oct, osc2Oct, osc2Mix, detune, sub, glide;

    // Сатурация / Перегруз
    juce::Slider sat, dist, fold, bias, drive;
    juce::ToggleButton distBypassBtn { "BYPASS" };

    // Фильтры
    juce::Slider cut1, res1, cut2, res2;
    juce::ToggleButton filterBypassBtn { "BYPASS" };

    // Эффекты (Chorus, Delay, Reverb, Comp)
    juce::ToggleButton chorusBtn { "CHORUS" }, delayBtn { "DELAY" }, reverbBtn { "REVERB" }, compBtn { "COMP" };
    juce::Slider chorusMix, delayMix, delayFb, reverbMix, compThresh, compRatio;

    // Отдельное окно Arp
    juce::Component arpPanel;
    juce::ToggleButton arpOnBtn { "ENABLE ARP" };
    juce::ComboBox arpRateBox, arpPatternBox;
    juce::Slider arpGate, arpOct, arpAccent;
    juce::Label arpStepLabel;

    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> buttonAttachments;

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool showArpWindow = false;

    void setupKnob (juce::Slider& s, const juce::String& label, const juce::String& unit);
    void drawPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GritboxEditor)
};

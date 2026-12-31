#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class VioletLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VioletLookAndFeel();
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                          float sliderPosProportional, float rotaryStartAngle,
                          float rotaryEndAngle, juce::Slider& slider) override;
};

class OrbVisualizerComponent : public juce::Component, private juce::Timer
{
public:
    explicit OrbVisualizerComponent (GritboxProcessor& p);
    void paint (juce::Graphics& g) override;
private:
    void timerCallback() override { repaint(); }
    GritboxProcessor& processor;
    float phaseAnim = 0.0f;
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

    GritboxProcessor& processor;
    VioletLookAndFeel lnf;
    OrbVisualizerComponent orb;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    juce::ComboBox presetBox;
    juce::TextButton arpModeButton { "ARP WINDOW" };

    // Осцилляторы (верхний левый / верхний правый)
    juce::ComboBox osc1WaveBox, osc2WaveBox;
    juce::Slider osc1Oct, osc2Oct, osc2Mix, detune, sub;

    // Режим Poly / Mono / Glide (между осцилляторами)
    juce::ComboBox playModeBox;
    juce::Slider glide;

    // Сатурация / Дисторшн (нижний левый)
    juce::Slider sat, dist, fold, bias, drive;

    // Раздельные фильтры (нижний правый)
    juce::Slider cut1, res1, cut2, res2;

    // Отдельное окно Arp
    juce::Component arpPanel;
    juce::ToggleButton arpOnBtn { "ENABLE ARP" };
    juce::ComboBox arpRateBox, arpPatternBox;
    juce::Slider arpGate, arpOct, arpAccent;
    juce::Label arpStepLabel;

    std::vector<std::unique_ptr<SliderAttachment>> sliderAttachments;
    std::vector<std::unique_ptr<ComboAttachment>> comboAttachments;
    std::vector<std::unique_ptr<ButtonAttachment>> buttonAttachments;

    bool showArpWindow = false;

    void setupKnob (juce::Slider& s, const juce::String& label);
    void setupPanelBox (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GritboxEditor)
};

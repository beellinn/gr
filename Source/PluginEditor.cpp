#include "PluginEditor.h"
#include <cmath>

namespace Palette
{
    const juce::Colour bgDark      { 0xff090611 };
    const juce::Colour panelBg     { 0xff120c21 };
    const juce::Colour border      { 0xff483d8b };
    const juce::Colour violet      { 0xff8a2be2 };
    const juce::Colour lavender    { 0xff9370db };
    const juce::Colour hotMagenta  { 0xffff3898 };
    const juce::Colour textMain    { 0xfff3ecff };
}

VioletLookAndFeel::VioletLookAndFeel()
{
    setColour (juce::Slider::thumbColourId, Palette::lavender);
    setColour (juce::Slider::rotarySliderFillColourId, Palette::violet);
    setColour (juce::Slider::rotarySliderOutlineColourId, Palette::border);
    setColour (juce::ComboBox::backgroundColourId, Palette::panelBg);
    setColour (juce::ComboBox::outlineColourId, Palette::border);
    setColour (juce::ComboBox::textColourId, Palette::textMain);
    setColour (juce::TextButton::buttonColourId, Palette::panelBg);
    setColour (juce::TextButton::buttonOnColourId, Palette::violet);
    setColour (juce::TextButton::textColourOffId, Palette::textMain);
}

void VioletLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPosProportional, float rotaryStartAngle,
                                          float rotaryEndAngle, juce::Slider& slider)
{
    const float radius = static_cast<float> (juce::jmin (width, height)) * 0.40f;
    const float cx = x + width * 0.5f;
    const float cy = y + height * 0.5f;

    juce::Path bgArc;
    bgArc.addCentredArc (cx, cy, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (Palette::border.withAlpha (0.7f));
    g.strokePath (bgArc, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    juce::Path valArc;
    valArc.addCentredArc (cx, cy, radius, radius, 0.0f, rotaryStartAngle, angle, true);
    g.setColour (Palette::violet);
    g.strokePath (valArc, juce::PathStrokeType (3.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float kx = cx + radius * 0.78f * std::cos (angle - juce::MathConstants<float>::halfPi);
    const float ky = cy + radius * 0.78f * std::sin (angle - juce::MathConstants<float>::halfPi);
    g.setColour (Palette::lavender);
    g.fillEllipse (kx - 4.0f, ky - 4.0f, 8.0f, 8.0f);

    g.setColour (Palette::textMain.withAlpha (0.85f));
    g.setFont (11.0f);
    g.drawFittedText (slider.getName(), x, y + height - 16, width, 16, juce::Justification::centred, 1);
}

OrbVisualizerComponent::OrbVisualizerComponent (GritboxProcessor& p) : processor (p)
{
    startTimerHz (60);
}

void OrbVisualizerComponent::paint (juce::Graphics& g)
{
    const float w = static_cast<float> (getWidth());
    const float h = static_cast<float> (getHeight());
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;
    const float baseR = juce::jmin (w, h) * 0.34f;

    const float heat = processor.heatLevel.load();
    const float rms  = processor.rmsLevel.load();
    phaseAnim += 0.03f + rms * 0.12f;

    // Тепло/цвет узора меняется от холодного фиолетового к горячему маджента-белому
    juce::Colour coreColor = Palette::border.interpolatedWith (Palette::violet, juce::jlimit (0.0f, 1.0f, heat));
    coreColor = coreColor.interpolatedWith (Palette::hotMagenta, juce::jlimit (0.0f, 1.0f, (heat - 0.55f) * 2.2f));

    juce::ColourGradient glow (coreColor.withAlpha (0.45f), cx, cy,
                              Palette::bgDark.withAlpha (0.0f), cx, cy, true);
    glow.addColour (0.55, Palette::violet.withAlpha (0.18f + rms * 0.3f));
    g.setGradientFill (glow);
    g.fillEllipse (cx - baseR * 1.45f, cy - baseR * 1.45f, baseR * 2.9f, baseR * 2.9f);

    // Кольцо-узор из буфера формы волны
    juce::Path pattern;
    const int pts = 128;
    for (int i = 0; i <= pts; ++i)
    {
        const float t = static_cast<float> (i) / static_cast<float> (pts);
        const float angle = t * juce::MathConstants<float>::twoPi + phaseAnim * 0.2f;

        const int sIdx = static_cast<int> (t * (GritboxProcessor::scopeSize - 1));
        const float wave = processor.scopeBuffer[static_cast<size_t> (sIdx)];
        const float lobes = std::sin (angle * 6.0f - phaseAnim) * (0.05f + heat * 0.14f);
        const float r = baseR * (0.78f + wave * (0.28f + rms * 0.4f) + lobes);

        const float px = cx + r * std::cos (angle);
        const float py = cy + r * std::sin (angle);
        if (i == 0) pattern.startNewSubPath (px, py);
        else        pattern.lineTo (px, py);
    }
    pattern.closeSubPath();

    g.setColour (coreColor.withAlpha (0.95f));
    g.strokePath (pattern, juce::PathStrokeType (2.4f));

    // Внутренняя геометрия (звезда/резонанс)
    juce::Path inner;
    const int spikes = 12;
    for (int i = 0; i < spikes * 2; ++i)
    {
        const float a = i * juce::MathConstants<float>::pi / spikes - phaseAnim * 0.5f;
        const float mod = (i % 2 == 0) ? (0.35f + rms * 0.45f) : (0.14f + heat * 0.2f);
        const float rad = baseR * mod;
        const float x = cx + rad * std::cos (a);
        const float y = cy + rad * std::sin (a);
        if (i == 0) inner.startNewSubPath (x, y);
        else        inner.lineTo (x, y);
    }
    inner.closeSubPath();
    g.setColour (Palette::lavender.withAlpha (0.55f));
    g.strokePath (inner, juce::PathStrokeType (1.2f));
}

GritboxEditor::GritboxEditor (GritboxProcessor& p)
    : AudioProcessorEditor (&p), processor (p), orb (p)
{
    setLookAndFeel (&lnf);
    setSize (980, 620);

    addAndMakeVisible (orb);

    // Пресеты
    const auto& presets = GritboxProcessor::getPresets();
    for (int i = 0; i < static_cast<int> (presets.size()); ++i)
        presetBox.addItem (presets[static_cast<size_t> (i)].name, i + 1);
    presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        const int idx = presetBox.getSelectedId() - 1;
        if (idx >= 0) processor.setCurrentProgram (idx);
    };
    addAndMakeVisible (presetBox);

    // Кнопка переключения окна Arp
    arpModeButton.setClickingTogglesState (true);
    arpModeButton.onClick = [this]
    {
        showArpWindow = arpModeButton.getToggleState();
        syncModeVisibility();
    };
    addAndMakeVisible (arpModeButton);

    // Осцилляторы
    auto fillWave = [] (juce::ComboBox& cb)
    {
        cb.addItem ("Saw", 1);
        cb.addItem ("Pulse", 2);
        cb.addItem ("Tri", 3);
        cb.addItem ("Fold Sine", 4);
        cb.addItem ("Metallic FM", 5);
    };
    fillWave (osc1WaveBox);
    fillWave (osc2WaveBox);
    addAndMakeVisible (osc1WaveBox);
    addAndMakeVisible (osc2WaveBox);

    setupKnob (osc1Oct, "OCT 1");
    setupKnob (osc2Oct, "OCT 2");
    setupKnob (osc2Mix, "MIX 2");
    setupKnob (detune, "DETUNE");
    setupKnob (sub, "SUB");

    // Poly / Mono / Glide
    playModeBox.addItem ("POLY", 1);
    playModeBox.addItem ("MONO", 2);
    playModeBox.addItem ("GLIDE", 3);
    addAndMakeVisible (playModeBox);
    setupKnob (glide, "GLIDE");

    // Sat / Dist
    setupKnob (sat, "SAT");
    setupKnob (dist, "DIST");
    setupKnob (fold, "FOLD");
    setupKnob (bias, "BIAS");
    setupKnob (drive, "DRIVE");

    // Фильтры
    setupKnob (cut1, "CUT 1");
    setupKnob (res1, "RES 1");
    setupKnob (cut2, "CUT 2");
    setupKnob (res2, "RES 2");

    // Отдельное окно Arp
    addChildComponent (arpPanel);
    arpPanel.addAndMakeVisible (arpOnBtn);
    arpRateBox.addItemList ({ "1/2", "1/4", "1/8", "1/16", "1/16T" }, 1);
    arpPatternBox.addItemList ({ "UP", "DOWN", "PING-PONG", "CHAOS" }, 1);
    arpPanel.addAndMakeVisible (arpRateBox);
    arpPanel.addAndMakeVisible (arpPatternBox);
    setupKnob (arpGate, "GATE");
    setupKnob (arpOct, "OCTAVES");
    setupKnob (arpAccent, "ACCENT");
    arpPanel.addAndMakeVisible (arpGate);
    arpPanel.addAndMakeVisible (arpOct);
    arpPanel.addAndMakeVisible (arpAccent);
    arpStepLabel.setJustificationType (juce::Justification::centred);
    arpStepLabel.setColour (juce::Label::textColourId, Palette::lavender);
    arpPanel.addAndMakeVisible (arpStepLabel);

    auto bindSlider = [this] (juce::Slider& s, const char* id)
    {
        sliderAttachments.push_back (std::make_unique<SliderAttachment> (processor.apvts, id, s));
    };
    auto bindCombo = [this] (juce::ComboBox& c, const char* id)
    {
        comboAttachments.push_back (std::make_unique<ComboAttachment> (processor.apvts, id, c));
    };

    bindCombo (osc1WaveBox, "osc1Wave");
    bindCombo (osc2WaveBox, "osc2Wave");
    bindCombo (playModeBox, "playMode");
    bindCombo (arpRateBox, "arpRate");
    bindCombo (arpPatternBox, "arpPattern");

    bindSlider (osc1Oct, "osc1Oct");
    bindSlider (osc2Oct, "osc2Oct");
    bindSlider (osc2Mix, "osc2Mix");
    bindSlider (detune, "detune");
    bindSlider (sub, "sub");
    bindSlider (glide, "glide");
    bindSlider (sat, "sat");
    bindSlider (dist, "dist");
    bindSlider (fold, "fold");
    bindSlider (bias, "bias");
    bindSlider (drive, "drive");
    bindSlider (cut1, "cut1");
    bindSlider (res1, "res1");
    bindSlider (cut2, "cut2");
    bindSlider (res2, "res2");
    bindSlider (arpGate, "arpGate");
    bindSlider (arpOct, "arpOct");
    bindSlider (arpAccent, "arpAccent");

    sliderAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, "arpOn", arpOnBtn));

    syncModeVisibility();
    startTimerHz (20);
}

GritboxEditor::~GritboxEditor() { setLookAndFeel (nullptr); }

void GritboxEditor::setupKnob (juce::Slider& s, const juce::String& label)
{
    s.setName (label);
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (s);
}

void GritboxEditor::syncModeVisibility()
{
    arpPanel.setVisible (showArpWindow);
    const bool synthVisible = ! showArpWindow;

    osc1WaveBox.setVisible (synthVisible);
    osc2WaveBox.setVisible (synthVisible);
    osc1Oct.setVisible (synthVisible);
    osc2Oct.setVisible (synthVisible);
    osc2Mix.setVisible (synthVisible);
    detune.setVisible (synthVisible);
    sub.setVisible (synthVisible);
    playModeBox.setVisible (synthVisible);
    glide.setVisible (synthVisible);
    sat.setVisible (synthVisible);
    dist.setVisible (synthVisible);
    fold.setVisible (synthVisible);
    bias.setVisible (synthVisible);
    drive.setVisible (synthVisible);
    cut1.setVisible (synthVisible);
    res1.setVisible (synthVisible);
    cut2.setVisible (synthVisible);
    res2.setVisible (synthVisible);
    repaint();
}

void GritboxEditor::timerCallback()
{
    presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    arpStepLabel.setText ("STEP: " + juce::String (processor.arpCurrentStep.load() + 1), juce::dontSendNotification);
}

void GritboxEditor::setupPanelBox (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    g.setColour (Palette::panelBg.withAlpha (0.92f));
    g.fillRoundedRectangle (r.toFloat(), 10.0f);
    g.setColour (Palette::border);
    g.drawRoundedRectangle (r.toFloat(), 10.0f, 1.4f);
    g.setColour (Palette::lavender);
    g.setFont (12.0f);
    g.drawText (title, r.removeFromTop (24).reduced (10, 2), juce::Justification::centredLeft);
}

void GritboxEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::bgDark);

    // Верхняя панель
    g.setColour (Palette::violet);
    g.setFont (20.0f);
    g.drawText ("GRITBOX // VIOLET SHRED", 20, 12, 300, 30, juce::Justification::centredLeft);

    if (! showArpWindow)
    {
        setupPanelBox (g, { 16, 56, 290, 210 }, "OSC 1 (LEFT)");
        setupPanelBox (g, { 674, 56, 290, 210 }, "OSC 2 (RIGHT)");
        setupPanelBox (g, { 320, 56, 340, 86 }, "VOICE MODE");
        setupPanelBox (g, { 16, 356, 340, 246 }, "SAT / DIST / SHRED");
        setupPanelBox (g, { 624, 356, 340, 246 }, "DUAL FILTERS");
    }
}

void GritboxEditor::resized()
{
    presetBox.setBounds (640, 14, 210, 28);
    arpModeButton.setBounds (860, 14, 104, 28);

    // Центральный круг-узор
    orb.setBounds (336, 152, 308, 308);

    // Режим Poly / Mono / Glide между осцилляторами
    playModeBox.setBounds (332, 92, 160, 34);
    glide.setBounds (505, 84, 142, 60);

    // OSC 1 (верхний левый)
    osc1WaveBox.setBounds (28, 88, 135, 30);
    osc1Oct.setBounds (175, 84, 118, 82);
    sub.setBounds (28, 156, 120, 96);

    // OSC 2 (верхний правый)
    osc2WaveBox.setBounds (686, 88, 135, 30);
    osc2Oct.setBounds (832, 84, 118, 82);
    osc2Mix.setBounds (686, 156, 120, 96);
    detune.setBounds (820, 156, 120, 96);

    // SAT / DIST (нижний левый)
    sat.setBounds (28, 392, 100, 96);
    dist.setBounds (136, 392, 100, 96);
    fold.setBounds (244, 392, 100, 96);
    bias.setBounds (80, 498, 110, 96);
    drive.setBounds (200, 498, 110, 96);

    // DUAL FILTERS (нижний правый)
    cut1.setBounds (638, 392, 148, 100);
    res1.setBounds (800, 392, 148, 100);
    cut2.setBounds (638, 498, 148, 100);
    res2.setBounds (800, 498, 148, 100);

    // Отдельное окно Arp
    arpPanel.setBounds (110, 72, 760, 510);
    arpOnBtn.setBounds (24, 20, 160, 36);
    arpRateBox.setBounds (204, 23, 140, 30);
    arpPatternBox.setBounds (364, 23, 160, 30);
    arpStepLabel.setBounds (560, 20, 160, 36);

    arpGate.setBounds (80, 110, 180, 150);
    arpOct.setBounds (290, 110, 180, 150);
    arpAccent.setBounds (500, 110, 180, 150);
}

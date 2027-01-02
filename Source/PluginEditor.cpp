#include "PluginEditor.h"
#include <cmath>

namespace UiColors
{
    const juce::Colour bgTop       { 0xff090611 };
    const juce::Colour bgBottom    { 0xff05030a };
    const juce::Colour panel       { 0xff120c22 };
    const juce::Colour border      { 0xff483d8b };
    const juce::Colour borderGlow  { 0xff6d58c9 };
    const juce::Colour violet      { 0xff8a2be2 };
    const juce::Colour lavender    { 0xff9370db };
    const juce::Colour accent      { 0xffc79dff };
    const juce::Colour text        { 0xfff1ebff };
    const juce::Colour muted       { 0xff8d81ad };
}

PortalVioletLookAndFeel::PortalVioletLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, UiColors::panel);
    setColour (juce::ComboBox::outlineColourId, UiColors::border);
    setColour (juce::ComboBox::textColourId, UiColors::text);
    setColour (juce::TextButton::buttonColourId, UiColors::panel);
    setColour (juce::TextButton::buttonOnColourId, UiColors::violet);
    setColour (juce::TextButton::textColourOffId, UiColors::text);
    setColour (juce::ToggleButton::textColourId, UiColors::text);
    setColour (juce::ToggleButton::tickColourId, UiColors::accent);
}

void PortalVioletLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                                float sliderPosProportional, float rotaryStartAngle,
                                                float rotaryEndAngle, juce::Slider& slider)
{
    const int labelH = 15;
    const int valH = 15;
    const float availH = static_cast<float> (height - labelH - valH - 4);
    const float radius = juce::jlimit (12.0f, 34.0f, juce::jmin (static_cast<float> (width) * 0.44f, availH * 0.48f));
    const float cx = x + width * 0.5f;
    const float cy = y + labelH + availH * 0.5f;

    // Сплошной диск без отдельного "круглешка-ползунка"
    juce::ColourGradient discGrad (UiColors::borderGlow.withAlpha (0.42f), cx - radius * 0.4f, cy - radius * 0.4f,
                                   UiColors::bgTop, cx + radius, cy + radius, true);
    g.setGradientFill (discGrad);
    g.fillEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);

    const float angle = rotaryStartAngle + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
    juce::Path fillSector;
    fillSector.addPieSegment ({ cx - radius + 2.0f, cy - radius + 2.0f, (radius - 2.0f) * 2.0f, (radius - 2.0f) * 2.0f },
                               rotaryStartAngle, angle, 0.0f);
    g.setColour (UiColors::violet.withAlpha (0.55f));
    g.fillPath (fillSector);

    g.setColour (UiColors::borderGlow);
    g.drawEllipse (cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, 1.4f);

    // Радиальная риска от центра к краю
    const float aRad = angle - juce::MathConstants<float>::halfPi;
    g.setColour (UiColors::text);
    g.drawLine (cx, cy, cx + radius * 0.92f * std::cos (aRad), cy + radius * 0.92f * std::sin (aRad), 2.0f);

    g.setColour (UiColors::lavender);
    g.setFont (10.5f);
    g.drawFittedText (slider.getName(), x, y, width, labelH, juce::Justification::centred, 1);

    const juce::String unit = slider.getProperties().getWithDefault ("unit", "%").toString();
    juce::String valText;
    const double v = slider.getValue();
    if (unit == "dB")
        valText = juce::String (v, 1) + " dB";
    else if (unit == "Hz")
        valText = (v >= 1000.0 ? juce::String (v / 1000.0, 1) + "k" : juce::String (static_cast<int> (v))) + " Hz";
    else if (unit == "ms")
        valText = juce::String (static_cast<int> (v)) + " ms";
    else if (unit == "oct")
        valText = (v > 0 ? "+" : "") + juce::String (static_cast<int> (v)) + " oct";
    else if (unit == "st")
        valText = juce::String (v, 1) + " c";
    else if (unit == "x")
        valText = juce::String (v, 1) + "x";
    else
        valText = juce::String (static_cast<int> (std::round (sliderPosProportional * 100.0f))) + "%";

    g.setColour (UiColors::muted);
    g.setFont (10.0f);
    g.drawFittedText (valText, x, y + height - valH, width, valH, juce::Justification::centred, 1);
}

PortalOrbVisualizer::PortalOrbVisualizer (GritboxProcessor& p) : processor (p)
{
    startTimerHz (60);
}

void PortalOrbVisualizer::paint (juce::Graphics& g)
{
    const float w = static_cast<float> (getWidth());
    const float h = static_cast<float> (getHeight());
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;
    const float maxR = juce::jmin (w, h) * 0.45f;

    const float rms = processor.rmsLevel.load();
    const float heat = processor.heatLevel.load();
    animPhase += 0.025f + rms * 0.08f;

    // Внешнее кольцо как в Portal
    g.setColour (UiColors::border.withAlpha (0.65f));
    g.drawEllipse (cx - maxR, cy - maxR, maxR * 2.0f, maxR * 2.0f, 1.5f);

    // Матрица радиальных лучей и точек
    const int rings = 5;
    const int spokes = 36;
    for (int rIdx = 1; rIdx <= rings; ++rIdx)
    {
        const float frac = static_cast<float> (rIdx) / static_cast<float> (rings);
        const float rad = maxR * frac * (0.94f + rms * 0.1f);

        for (int s = 0; s < spokes; ++s)
        {
            const float angle = (static_cast<float> (s) / spokes) * juce::MathConstants<float>::twoPi
                                + animPhase * (rIdx % 2 == 0 ? 0.25f : -0.18f);
            const int scopeIdx = (s * GritboxProcessor::scopeSize) / spokes;
            const float wave = std::abs (processor.scopeBuffer[static_cast<size_t> (scopeIdx)]);

            const float rayLen = (3.0f + wave * 18.0f + rms * 14.0f) * frac;
            const float x1 = cx + rad * std::cos (angle);
            const float y1 = cy + rad * std::sin (angle);
            const float x2 = cx + (rad + rayLen) * std::cos (angle);
            const float y2 = cy + (rad + rayLen) * std::sin (angle);

            const float alpha = juce::jlimit (0.12f, 0.92f, 0.22f + wave * 0.65f + heat * 0.25f);
            g.setColour (UiColors::violet.interpolatedWith (UiColors::accent, heat).withAlpha (alpha));
            g.drawLine (x1, y1, x2, y2, 1.15f);

            const float dotR = 1.4f + wave * 2.6f * frac;
            g.setColour (UiColors::text.withAlpha (alpha * 0.85f));
            g.fillEllipse (x1 - dotR, y1 - dotR, dotR * 2.0f, dotR * 2.0f);
        }
    }

    // Центральное ядро
    const float coreR = 10.0f + rms * 18.0f;
    g.setColour (UiColors::violet.withAlpha (0.35f));
    g.fillEllipse (cx - coreR * 1.6f, cy - coreR * 1.6f, coreR * 3.2f, coreR * 3.2f);
    g.setColour (UiColors::text);
    g.fillEllipse (cx - coreR * 0.55f, cy - coreR * 0.55f, coreR * 1.1f, coreR * 1.1f);
}

GritboxEditor::GritboxEditor (GritboxProcessor& p)
    : AudioProcessorEditor (&p), processor (p), orb (p)
{
    setLookAndFeel (&lnf);
    setSize (1080, 680);

    addAndMakeVisible (orb);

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

    savePresetBtn.onClick = [this] { savePresetDialog(); };
    addAndMakeVisible (savePresetBtn);

    arpModeButton.setClickingTogglesState (true);
    arpModeButton.onClick = [this]
    {
        showArpWindow = arpModeButton.getToggleState();
        syncModeVisibility();
    };
    addAndMakeVisible (arpModeButton);

    auto fillWave = [] (juce::ComboBox& cb)
    {
        cb.addItemList ({ "Saw", "Pulse", "Tri", "Fold Sine", "Metallic FM" }, 1);
    };
    fillWave (osc1WaveBox);
    fillWave (osc2WaveBox);
    addAndMakeVisible (osc1WaveBox);
    addAndMakeVisible (osc2WaveBox);

    playModeBox.addItemList ({ "POLY", "MONO", "LEGATO" }, 1);
    addAndMakeVisible (playModeBox);

    setupKnob (osc1Oct, "OCT 1", "oct");
    setupKnob (osc2Oct, "OCT 2", "oct");
    setupKnob (osc2Mix, "MIX 2", "%");
    setupKnob (detune, "DETUNE", "st");
    setupKnob (sub, "SUB", "%");
    setupKnob (glide, "LEGATO", "ms");

    setupKnob (sat, "SAT", "%");
    setupKnob (dist, "DIST", "%");
    setupKnob (fold, "FOLD", "%");
    setupKnob (bias, "BIAS", "%");
    setupKnob (drive, "DRIVE", "%");
    addAndMakeVisible (distBypassBtn);

    setupKnob (cut1, "CUT 1", "Hz");
    setupKnob (res1, "RES 1", "x");
    setupKnob (cut2, "CUT 2", "Hz");
    setupKnob (res2, "RES 2", "x");
    addAndMakeVisible (filterBypassBtn);

    addAndMakeVisible (chorusBtn);
    addAndMakeVisible (delayBtn);
    addAndMakeVisible (reverbBtn);
    addAndMakeVisible (compBtn);
    setupKnob (chorusMix, "CH MIX", "%");
    setupKnob (delayMix, "DL MIX", "%");
    setupKnob (delayFb, "DL FB", "%");
    setupKnob (reverbMix, "RV MIX", "%");
    setupKnob (compThresh, "THRESH", "dB");
    setupKnob (compRatio, "RATIO", "x");

    // Отдельное окно Arp
    addChildComponent (arpPanel);
    arpPanel.addAndMakeVisible (arpOnBtn);
    arpRateBox.addItemList ({ "1/2", "1/4", "1/8", "1/16", "1/16T" }, 1);
    arpPatternBox.addItemList ({ "UP", "DOWN", "PING-PONG", "CHAOS" }, 1);
    arpPanel.addAndMakeVisible (arpRateBox);
    arpPanel.addAndMakeVisible (arpPatternBox);
    setupKnob (arpGate, "GATE", "%");
    setupKnob (arpOct, "OCTAVES", "oct");
    setupKnob (arpAccent, "ACCENT", "%");
    arpPanel.addAndMakeVisible (arpGate);
    arpPanel.addAndMakeVisible (arpOct);
    arpPanel.addAndMakeVisible (arpAccent);
    arpStepLabel.setJustificationType (juce::Justification::centred);
    arpStepLabel.setColour (juce::Label::textColourId, UiColors::accent);
    arpPanel.addAndMakeVisible (arpStepLabel);

    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;

    auto bindS = [&] (juce::Slider& s, const char* id)
    {
        sliderAttachments.push_back (std::make_unique<SliderAtt> (processor.apvts, id, s));
    };
    auto bindC = [&] (juce::ComboBox& c, const char* id)
    {
        comboAttachments.push_back (std::make_unique<ComboAtt> (processor.apvts, id, c));
    };
    auto bindB = [&] (juce::Button& b, const char* id)
    {
        buttonAttachments.push_back (std::make_unique<ButtonAtt> (processor.apvts, id, b));
    };

    bindC (osc1WaveBox, "osc1Wave");
    bindC (osc2WaveBox, "osc2Wave");
    bindC (playModeBox, "playMode");
    bindC (arpRateBox, "arpRate");
    bindC (arpPatternBox, "arpPattern");

    bindS (osc1Oct, "osc1Oct");
    bindS (osc2Oct, "osc2Oct");
    bindS (osc2Mix, "osc2Mix");
    bindS (detune, "detune");
    bindS (sub, "sub");
    bindS (glide, "glide");
    bindS (sat, "sat");
    bindS (dist, "dist");
    bindS (fold, "fold");
    bindS (bias, "bias");
    bindS (drive, "drive");
    bindS (cut1, "cut1");
    bindS (res1, "res1");
    bindS (cut2, "cut2");
    bindS (res2, "res2");
    bindS (chorusMix, "chorusMix");
    bindS (delayMix, "delayMix");
    bindS (delayFb, "delayFeedback");
    bindS (reverbMix, "reverbMix");
    bindS (compThresh, "compThreshold");
    bindS (compRatio, "compRatio");
    bindS (arpGate, "arpGate");
    bindS (arpOct, "arpOct");
    bindS (arpAccent, "arpAccent");

    bindB (distBypassBtn, "distBypass");
    bindB (filterBypassBtn, "filterBypass");
    bindB (chorusBtn, "chorusOn");
    bindB (delayBtn, "delayOn");
    bindB (reverbBtn, "reverbOn");
    bindB (compBtn, "compOn");
    bindB (arpOnBtn, "arpOn");

    syncModeVisibility();
    startTimerHz (20);
}

GritboxEditor::~GritboxEditor() { setLookAndFeel (nullptr); }

void GritboxEditor::setupKnob (juce::Slider& s, const juce::String& label, const juce::String& unit)
{
    s.setName (label);
    s.getProperties().set ("unit", unit);
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (s);
}

void GritboxEditor::savePresetDialog()
{
    auto startDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Gritbox Presets");
    startDir.createDirectory();
    fileChooser = std::make_unique<juce::FileChooser> ("Save Gritbox Preset", startDir, "*.xml");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f != juce::File {})
            {
                if (! f.hasFileExtension ("xml"))
                    f = f.withFileExtension ("xml");
                processor.savePresetToFile (f);
            }
        });
}

void GritboxEditor::syncModeVisibility()
{
    const bool synthVis = ! showArpWindow;
    arpPanel.setVisible (showArpWindow);
    orb.setVisible (synthVis);

    for (auto* c : std::initializer_list<juce::Component*> {
        &osc1WaveBox, &osc2WaveBox, &playModeBox,
        &osc1Oct, &osc2Oct, &osc2Mix, &detune, &sub, &glide,
        &sat, &dist, &fold, &bias, &drive, &distBypassBtn,
        &cut1, &res1, &cut2, &res2, &filterBypassBtn,
        &chorusBtn, &delayBtn, &reverbBtn, &compBtn,
        &chorusMix, &delayMix, &delayFb, &reverbMix, &compThresh, &compRatio
    })
    {
        c->setVisible (synthVis);
    }
    repaint();
}

void GritboxEditor::timerCallback()
{
    presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    arpStepLabel.setText ("STEP " + juce::String (processor.arpCurrentStep.load() + 1), juce::dontSendNotification);
}

void GritboxEditor::drawPanel (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title)
{
    juce::ColourGradient grad (UiColors::panel.brighter (0.06f), r.getX(), r.getY(),
                              UiColors::panel.darker (0.25f), r.getRight(), r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r.toFloat(), 10.0f);
    g.setColour (UiColors::border.withAlpha (0.85f));
    g.drawRoundedRectangle (r.toFloat(), 10.0f, 1.2f);
    g.setColour (UiColors::accent);
    g.setFont (11.5f);
    g.drawText (title, r.removeFromTop (24).reduced (12, 2), juce::Justification::centredLeft);
}

void GritboxEditor::paint (juce::Graphics& g)
{
    juce::ColourGradient bg (UiColors::bgTop, 0, 0, UiColors::bgBottom, 0, static_cast<float> (getHeight()), false);
    g.setGradientFill (bg);
    g.fillAll();

    g.setColour (UiColors::text);
    g.setFont (20.0f);
    g.drawText ("GRITBOX // PORTAL VIOLET", 20, 12, 320, 30, juce::Justification::centredLeft);

    if (! showArpWindow)
    {
        drawPanel (g, { 18, 56, 300, 195 }, "OSC 1");
        drawPanel (g, { 334, 56, 412, 118 }, "VOICE / LEGATO");
        drawPanel (g, { 762, 56, 300, 195 }, "OSC 2");
        drawPanel (g, { 18, 265, 342, 225 }, "SAT / DIST / BYPASS");
        drawPanel (g, { 720, 265, 342, 225 }, "DUAL FILTERS / BYPASS");
        drawPanel (g, { 18, 504, 1044, 158 }, "FX RACK // CHORUS · DELAY · REVERB · COMP");
    }
    else
    {
        drawPanel (g, { 40, 68, 1000, 586 }, "ARPEGGIATOR MATRIX");
    }
}

void GritboxEditor::resized()
{
    presetBox.setBounds (690, 14, 215, 28);
    savePresetBtn.setBounds (913, 14, 62, 28);
    arpModeButton.setBounds (983, 14, 79, 28);

    // OSC 1
    osc1WaveBox.setBounds (30, 88, 145, 28);
    osc1Oct.setBounds (186, 84, 120, 104);
    sub.setBounds (30, 134, 116, 108);

    // Voice / Legato
    playModeBox.setBounds (348, 96, 140, 32);
    glide.setBounds (504, 84, 116, 82);

    // OSC 2
    osc2WaveBox.setBounds (774, 88, 145, 28);
    osc2Oct.setBounds (930, 84, 120, 104);
    osc2Mix.setBounds (774, 134, 104, 108);
    detune.setBounds (884, 134, 104, 108);

    // Center Portal Visualizer
    orb.setBounds (374, 184, 332, 304);

    // Dist panel
    distBypassBtn.setBounds (266, 269, 86, 20);
    sat.setBounds (32, 300, 102, 92);
    dist.setBounds (140, 300, 102, 92);
    fold.setBounds (248, 300, 102, 92);
    bias.setBounds (86, 392, 108, 92);
    drive.setBounds (204, 392, 108, 92);

    // Filter panel
    filterBypassBtn.setBounds (964, 269, 86, 20);
    cut1.setBounds (736, 300, 148, 92);
    res1.setBounds (896, 300, 148, 92);
    cut2.setBounds (736, 392, 148, 92);
    res2.setBounds (896, 392, 148, 92);

    // FX Rack
    chorusBtn.setBounds (36, 536, 96, 24);
    chorusMix.setBounds (34, 564, 102, 90);

    delayBtn.setBounds (170, 536, 96, 24);
    delayMix.setBounds (156, 564, 96, 90);
    delayFb.setBounds (256, 564, 96, 90);

    reverbBtn.setBounds (396, 536, 96, 24);
    reverbMix.setBounds (394, 564, 104, 90);

    compBtn.setBounds (560, 536, 96, 24);
    compThresh.setBounds (534, 564, 104, 90);
    compRatio.setBounds (644, 564, 104, 90);

    // Arp Window (без наложения орба)
    arpPanel.setBounds (40, 68, 1000, 586);
    arpOnBtn.setBounds (28, 38, 150, 34);
    arpRateBox.setBounds (196, 41, 130, 28);
    arpPatternBox.setBounds (342, 41, 150, 28);
    arpStepLabel.setBounds (820, 38, 150, 34);

    arpGate.setBounds (140, 190, 200, 170);
    arpOct.setBounds (400, 190, 200, 170);
    arpAccent.setBounds (660, 190, 200, 170);
}

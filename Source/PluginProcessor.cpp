#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    float applySaturation (float x, float sat)
    {
        if (sat <= 0.001f) return x;
        float k = 1.0f + sat * 7.0f;
        float asym = x + sat * 0.18f;
        return std::tanh (asym * k) / std::tanh (k);
    }

    float applyDistortion (float x, float dist)
    {
        if (dist <= 0.001f) return x;
        float drive = 1.0f + dist * 16.0f;
        float y = x * drive;
        // Жёсткий клип + лёгкий бит-сдвиг для «убитого» характера
        float hard = juce::jlimit (-0.85f, 0.85f, y);
        float steps = 8.0f + (1.0f - dist) * 56.0f;
        float crushed = std::round (hard * steps) / steps;
        return juce::jmap (dist, x, crushed);
    }
}

GritVoice::GritVoice()
{
    filter1.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    filter2.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
}

void GritVoice::prepare (double sampleRate)
{
    currentSampleRate = sampleRate;
    ampEnv.setSampleRate (sampleRate);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = 512;
    spec.numChannels = 1;
    filter1.prepare (spec);
    filter2.prepare (spec);
}

void GritVoice::updateGlideCoeff (float glideSec)
{
    if (glideSec <= 0.001f)
        glideCoeff = 1.0;
    else
        glideCoeff = 1.0 - std::exp (-1.0 / (glideSec * currentSampleRate));
}

void GritVoice::setTargetFreq (double freqHz, bool glideEnabled)
{
    targetFreq = freqHz;
    if (! glideEnabled)
        currentFreq = targetFreq;
}

void GritVoice::noteStarted()
{
    const double noteFreq = currentlyPlayingNote.getFrequencyInHertz();
    const int playMode = playModeParam ? juce::roundToInt (playModeParam->load()) : 0;
    const float glideSec = glideParam ? glideParam->load() : 0.0f;
    updateGlideCoeff (glideSec);

    const bool useGlide = (playMode == 2) || (playMode == 1 && glideSec > 0.01f);
    if (currentFreq <= 1.0 || ! useGlide)
        currentFreq = noteFreq;
    targetFreq = noteFreq;

    currentPressure = currentlyPlayingNote.pressure.asUnsignedFloat();
    currentTimbre   = currentlyPlayingNote.timbre.asUnsignedFloat();

    if (playMode == 0)
    {
        phase1 = 0.0;
        phase2 = 0.0;
        subPhase = 0.0;
    }

    ampEnv.setParameters ({
        attackParam  ? attackParam->load()  : 0.003f,
        decayParam   ? decayParam->load()   : 0.22f,
        sustainParam ? sustainParam->load() : 0.7f,
        releaseParam ? releaseParam->load() : 0.14f
    });
    ampEnv.noteOn();
}

void GritVoice::noteStopped (bool allowTailOff)
{
    if (allowTailOff)
        ampEnv.noteOff();
    else
    {
        ampEnv.reset();
        clearCurrentNote();
    }
}

void GritVoice::notePressureChanged() { currentPressure = currentlyPlayingNote.pressure.asUnsignedFloat(); }
void GritVoice::notePitchbendChanged() { targetFreq = currentlyPlayingNote.getFrequencyInHertz(); }
void GritVoice::noteTimbreChanged() { currentTimbre = currentlyPlayingNote.timbre.asUnsignedFloat(); }

float GritVoice::waveSample (double phase, int waveType)
{
    const float p = static_cast<float> (phase);
    switch (waveType)
    {
        case 1: // Pulse
            return p < 0.35f ? 0.9f : -0.9f;
        case 2: // Triangle
            return 1.0f - 4.0f * std::abs (std::round (p - 0.25f) - (p - 0.25f));
        case 3: // Folded Sine
            return std::sin (p * juce::MathConstants<float>::twoPi * 2.5f);
        case 4: // Metallic FM
            return std::sin (p * juce::MathConstants<float>::twoPi + 1.4f * std::sin (p * juce::MathConstants<float>::twoPi * 3.0f));
        case 0:
        default: // Saw
            return 2.0f * p - 1.0f;
    }
}

float GritVoice::wavefold (float x, float foldAmount, float bias)
{
    float driven = (x + bias) * (1.0f + foldAmount * 7.5f);
    return std::sin (driven * juce::MathConstants<float>::halfPi);
}

void GritVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    if (! ampEnv.isActive())
    {
        clearCurrentNote();
        return;
    }

    const float subLevel   = subParam      ? subParam->load()      : 0.6f;
    const int   wave1Type  = osc1WaveParam ? juce::roundToInt (osc1WaveParam->load()) : 0;
    const int   oct1       = osc1OctParam  ? juce::roundToInt (osc1OctParam->load())  : 0;
    const int   wave2Type  = osc2WaveParam ? juce::roundToInt (osc2WaveParam->load()) : 3;
    const int   oct2       = osc2OctParam  ? juce::roundToInt (osc2OctParam->load())  : 0;
    const float osc2Mix    = osc2MixParam  ? osc2MixParam->load()  : 0.5f;
    const float detuneCt   = detuneParam   ? detuneParam->load()   : 8.0f;
    const float baseFold   = foldParam     ? foldParam->load()     : 0.4f;
    const float bias       = biasParam     ? biasParam->load()     : 0.0f;
    const float baseDrive  = driveParam    ? driveParam->load()    : 2.0f;
    const float cut1       = cut1Param     ? cut1Param->load()     : 2800.0f;
    const float res1       = res1Param     ? res1Param->load()     : 1.0f;
    const float cut2       = cut2Param     ? cut2Param->load()     : 4200.0f;
    const float res2       = res2Param     ? res2Param->load()     : 1.4f;
    const float glideSec   = glideParam    ? glideParam->load()    : 0.0f;

    updateGlideCoeff (glideSec);

    const float activeFold  = juce::jlimit (0.0f, 1.0f, baseFold + (currentTimbre - 0.5f) * 0.8f);
    const float activeDrive = juce::jlimit (1.0f, 8.0f, baseDrive + currentPressure * 3.5f);

    const double oct1Mult = std::pow (2.0, oct1);
    const double oct2Mult = std::pow (2.0, oct2);
    const double detMult  = std::pow (2.0, detuneCt / 1200.0);
    const float vel       = currentlyPlayingNote.noteOnVelocity.asUnsignedFloat();

    for (int i = 0; i < numSamples; ++i)
    {
        currentFreq += (targetFreq - currentFreq) * glideCoeff;

        const double f1 = currentFreq * oct1Mult;
        const double f2 = currentFreq * oct2Mult * detMult;
        const double fSub = currentFreq * 0.5;

        float s1 = waveSample (phase1, wave1Type);
        float s2 = waveSample (phase2, wave2Type);
        float subOsc = std::sin (static_cast<float> (subPhase * juce::MathConstants<double>::twoPi));

        phase1 += f1 / currentSampleRate;
        if (phase1 >= 1.0) phase1 -= 1.0;

        phase2 += f2 / currentSampleRate;
        if (phase2 >= 1.0) phase2 -= 1.0;

        subPhase += fSub / currentSampleRate;
        if (subPhase >= 1.0) subPhase -= 1.0;

        // Раздельные фильтры для Osc 1 и Osc 2
        filter1.setCutoffFrequency (juce::jlimit (40.0f, 18000.0f, cut1));
        filter1.setResonance (juce::jlimit (0.1f, 4.5f, res1));
        filter2.setCutoffFrequency (juce::jlimit (80.0f, 18000.0f, cut2));
        filter2.setResonance (juce::jlimit (0.1f, 5.0f, res2));

        float o1 = filter1.processSample (0, wavefold (s1, activeFold, bias));
        float o2 = filter2.processSample (0, wavefold (s2, activeFold * 0.85f, -bias * 0.5f));

        float mixed = (o1 * (1.0f - osc2Mix * 0.5f) + o2 * osc2Mix);
        mixed = std::tanh (mixed * activeDrive);

        float env = ampEnv.getNextSample();
        float sample = (mixed * 0.7f + subOsc * subLevel * 0.55f) * env * vel * 0.42f;

        for (int ch = 0; ch < outputBuffer.getNumChannels(); ++ch)
            outputBuffer.addSample (ch, startSample + i, sample);
    }

    if (! ampEnv.isActive())
        clearCurrentNote();
}

// ==============================================================================
const std::array<GritPreset, 6>& GritboxProcessor::getPresets()
{
    static const std::array<GritPreset, 6> presets {{
        // 0: VOID SUB KILLER
        { "VOID SUB KILLER", 1.0f, 3, -1, 0, -1, 0.35f, 4.0f,
          0.75f, 0.25f, 4.6f, 0.90f, 0.75f,
          420.0f, 2.2f, 1100.0f, 1.5f,
          0.12f, 1.0f, 0.002f, 0.35f, 0.85f, 0.25f,
          0.0f, 2.0f, 0.7f, 1.0f, 0.0f, 0.5f },
        // 1: RAZOR SAW BASS
        { "RAZOR SAW BASS", 0.85f, 0, 0, 4, 0, 0.65f, 14.0f,
          0.85f, -0.20f, 5.2f, 0.85f, 0.82f,
          1900.0f, 2.8f, 3600.0f, 2.4f,
          0.08f, 2.0f, 0.001f, 0.18f, 0.65f, 0.12f,
          0.0f, 2.0f, 0.6f, 1.0f, 0.0f, 0.6f },
        // 2: HEAVY FOLD BRICK
        { "HEAVY FOLD BRICK", 0.95f, 2, 0, 3, 1, 0.80f, 22.0f,
          1.0f, 0.45f, 6.5f, 1.0f, 1.0f,
          2800.0f, 3.6f, 5200.0f, 3.2f,
          0.02f, 0.0f, 0.001f, 0.12f, 0.90f, 0.08f,
          0.0f, 2.0f, 0.6f, 1.0f, 0.0f, 0.8f },
        // 3: VIOLET ARP SHRED
        { "VIOLET ARP SHRED", 0.35f, 4, 0, 3, 1, 0.70f, 18.0f,
          0.92f, 0.15f, 5.8f, 0.88f, 0.90f,
          3400.0f, 3.2f, 6400.0f, 3.8f,
          0.04f, 0.0f, 0.001f, 0.09f, 0.40f, 0.09f,
          1.0f, 3.0f, 0.45f, 2.0f, 0.0f, 0.85f },
        // 4: GLASS GATE ARP
        { "GLASS GATE ARP", 0.20f, 1, 1, 4, 1, 0.60f, 11.0f,
          0.78f, -0.35f, 4.9f, 0.75f, 0.86f,
          5200.0f, 2.9f, 7800.0f, 4.1f,
          0.0f, 0.0f, 0.001f, 0.06f, 0.25f, 0.06f,
          1.0f, 4.0f, 0.30f, 3.0f, 2.0f, 0.95f },
        // 5: NOISE CATHEDRAL ARP
        { "NOISE CATHEDRAL ARP", 0.55f, 3, 0, 2, 2, 0.90f, 32.0f,
          1.0f, -0.10f, 7.2f, 0.95f, 0.95f,
          2400.0f, 3.9f, 4900.0f, 4.4f,
          0.18f, 0.0f, 0.005f, 0.20f, 0.55f, 0.25f,
          1.0f, 2.0f, 0.65f, 2.0f, 3.0f, 0.90f }
    }};
    return presets;
}

GritboxProcessor::GritboxProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    juce::MPEZoneLayout layout;
    layout.setLowerZone (15, 48, 2);
    synth.setZoneLayout (layout);

    for (int i = 0; i < 8; ++i)
    {
        auto* voice = new GritVoice();
        voice->subParam      = apvts.getRawParameterValue ("sub");
        voice->osc1WaveParam = apvts.getRawParameterValue ("osc1Wave");
        voice->osc1OctParam  = apvts.getRawParameterValue ("osc1Oct");
        voice->osc2WaveParam = apvts.getRawParameterValue ("osc2Wave");
        voice->osc2OctParam  = apvts.getRawParameterValue ("osc2Oct");
        voice->osc2MixParam  = apvts.getRawParameterValue ("osc2Mix");
        voice->detuneParam   = apvts.getRawParameterValue ("detune");
        voice->foldParam     = apvts.getRawParameterValue ("fold");
        voice->biasParam     = apvts.getRawParameterValue ("bias");
        voice->driveParam    = apvts.getRawParameterValue ("drive");
        voice->cut1Param     = apvts.getRawParameterValue ("cut1");
        voice->res1Param     = apvts.getRawParameterValue ("res1");
        voice->cut2Param     = apvts.getRawParameterValue ("cut2");
        voice->res2Param     = apvts.getRawParameterValue ("res2");
        voice->glideParam    = apvts.getRawParameterValue ("glide");
        voice->playModeParam = apvts.getRawParameterValue ("playMode");
        voice->attackParam   = apvts.getRawParameterValue ("attack");
        voice->decayParam    = apvts.getRawParameterValue ("decay");
        voice->sustainParam  = apvts.getRawParameterValue ("sustain");
        voice->releaseParam  = apvts.getRawParameterValue ("release");
        synth.addVoice (voice);
    }

    applyPreset (0);
}

int GritboxProcessor::getNumPrograms() { return static_cast<int> (getPresets().size()); }

const juce::String GritboxProcessor::getProgramName (int index)
{
    const auto& p = getPresets();
    if (index >= 0 && index < static_cast<int> (p.size()))
        return p[static_cast<size_t> (index)].name;
    return {};
}

void GritboxProcessor::setCurrentProgram (int index)
{
    const auto& p = getPresets();
    if (index >= 0 && index < static_cast<int> (p.size()))
        applyPreset (index);
}

void GritboxProcessor::applyPreset (int index)
{
    const auto& p = getPresets()[static_cast<size_t> (index)];
    currentPresetIndex = index;

    auto setParam = [this] (const char* id, float val)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (val));
    };

    setParam ("sub", p.sub);
    setParam ("osc1Wave", p.osc1Wave);
    setParam ("osc1Oct", p.osc1Oct);
    setParam ("osc2Wave", p.osc2Wave);
    setParam ("osc2Oct", p.osc2Oct);
    setParam ("osc2Mix", p.osc2Mix);
    setParam ("detune", p.detune);
    setParam ("fold", p.fold);
    setParam ("bias", p.bias);
    setParam ("drive", p.drive);
    setParam ("sat", p.sat);
    setParam ("dist", p.dist);
    setParam ("cut1", p.cut1);
    setParam ("res1", p.res1);
    setParam ("cut2", p.cut2);
    setParam ("res2", p.res2);
    setParam ("glide", p.glide);
    setParam ("playMode", p.playMode);
    setParam ("attack", p.attack);
    setParam ("decay", p.decay);
    setParam ("sustain", p.sustain);
    setParam ("release", p.release);
    setParam ("arpOn", p.arpOn);
    setParam ("arpRate", p.arpRate);
    setParam ("arpGate", p.arpGate);
    setParam ("arpOct", p.arpOct);
    setParam ("arpPattern", p.arpPattern);
    setParam ("arpAccent", p.arpAccent);
}

juce::AudioProcessorValueTreeState::ParameterLayout GritboxProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("sub", "Sub", 0.0f, 1.0f, 0.85f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("osc1Wave", "Osc 1 Wave", 0.0f, 4.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("osc1Oct", "Osc 1 Oct", -2.0f, 2.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("osc2Wave", "Osc 2 Wave", 0.0f, 4.0f, 3.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("osc2Oct", "Osc 2 Oct", -2.0f, 2.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("osc2Mix", "Osc 2 Mix", 0.0f, 1.0f, 0.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("detune", "Detune", 0.0f, 50.0f, 12.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("fold", "Fold", 0.0f, 1.0f, 0.75f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("bias", "Bias", -0.8f, 0.8f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("drive", "Drive", 1.0f, 8.0f, 4.5f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("sat", "Saturator", 0.0f, 1.0f, 0.8f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("dist", "Distortion", 0.0f, 1.0f, 0.7f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("cut1", "Filter 1 Cut", juce::NormalisableRange<float> (60.0f, 16000.0f, 1.0f, 0.3f), 2200.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("res1", "Filter 1 Res", 0.2f, 4.5f, 1.6f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("cut2", "Filter 2 Cut", juce::NormalisableRange<float> (80.0f, 16000.0f, 1.0f, 0.3f), 4200.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("res2", "Filter 2 Res", 0.2f, 5.0f, 2.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("glide", "Glide", 0.0f, 0.6f, 0.06f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("playMode", "Play Mode", 0.0f, 2.0f, 0.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("attack", "Attack", 0.001f, 1.0f, 0.003f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("decay", "Decay", 0.02f, 2.0f, 0.22f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("sustain", "Sustain", 0.0f, 1.0f, 0.7f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("release", "Release", 0.01f, 2.0f, 0.14f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("arpOn", "Arp On", 0.0f, 1.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("arpRate", "Arp Rate", 0.0f, 4.0f, 2.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("arpGate", "Arp Gate", 0.1f, 1.0f, 0.55f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("arpOct", "Arp Oct", 1.0f, 3.0f, 1.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("arpPattern", "Arp Pattern", 0.0f, 3.0f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("arpAccent", "Arp Accent", 0.0f, 1.0f, 0.75f));

    return { params.begin(), params.end() };
}

void GritboxProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    synth.setCurrentPlaybackSampleRate (sampleRate);

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<GritVoice*> (synth.getVoice (i)))
            v->prepare (sampleRate);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = static_cast<juce::uint32> (samplesPerBlock);
    spec.numChannels = 2;
    combDelay.prepare (spec);
    combDelay.setMaximumDelaySizeInSamples (4096);
    combDelay.reset();
    combFeedbackState = 0.0f;
}

bool GritboxProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void GritboxProcessor::processArp (int numSamples, juce::MidiBuffer& midiOut)
{
    const bool arpOn = apvts.getRawParameterValue ("arpOn")->load() > 0.5f;
    if (! arpOn)
    {
        if (activeArpNote >= 0)
        {
            midiOut.addEvent (juce::MidiMessage::noteOff (1, activeArpNote), 0);
            activeArpNote = -1;
        }
        return;
    }

    if (heldNotes.empty())
    {
        if (activeArpNote >= 0)
        {
            midiOut.addEvent (juce::MidiMessage::noteOff (1, activeArpNote), 0);
            activeArpNote = -1;
        }
        return;
    }

    double bpm = 135.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition(); pos.hasValue() && pos->getBpm().hasValue())
            bpm = *pos->getBpm();

    const int rateIdx = juce::roundToInt (apvts.getRawParameterValue ("arpRate")->load());
    const double stepDivs[5] { 0.5, 0.25, 0.125, 0.0625, 0.0833333 };
    const double stepSec = (60.0 / bpm) * (stepDivs[juce::jlimit (0, 4, rateIdx)] * 4.0);
    const double stepSamples = juce::jmax (1.0, stepSec * currentSampleRate);

    const float gate = apvts.getRawParameterValue ("arpGate")->load();
    const int octSpan = juce::roundToInt (apvts.getRawParameterValue ("arpOct")->load());
    const int pattern = juce::roundToInt (apvts.getRawParameterValue ("arpPattern")->load());
    const float accent = apvts.getRawParameterValue ("arpAccent")->load();

    const double prevPhase = arpPhase;
    arpPhase += static_cast<double> (numSamples) / stepSamples;

    const int gateSample = juce::jlimit (0, numSamples - 1, static_cast<int> (numSamples * gate));
    if (activeArpNote >= 0 && prevPhase < gate && arpPhase >= gate)
    {
        midiOut.addEvent (juce::MidiMessage::noteOff (1, activeArpNote), gateSample);
        activeArpNote = -1;
    }

    if (arpPhase >= 1.0)
    {
        arpPhase -= std::floor (arpPhase);
        if (activeArpNote >= 0)
            midiOut.addEvent (juce::MidiMessage::noteOff (1, activeArpNote), 0);

        std::vector<HeldNote> expanded;
        for (int o = 0; o < octSpan; ++o)
            for (const auto& h : heldNotes)
                expanded.push_back ({ juce::jlimit (0, 127, h.note + o * 12), h.vel });

        int idx = 0;
        if (pattern == 1) // Down
            idx = static_cast<int> (expanded.size()) - 1 - (arpStep % static_cast<int> (expanded.size()));
        else if (pattern == 2) // PingPong
        {
            idx = arpStep % static_cast<int> (expanded.size());
            if (arpPingPongDown) idx = static_cast<int> (expanded.size()) - 1 - idx;
            if (arpStep > 0 && arpStep % static_cast<int> (expanded.size()) == 0) arpPingPongDown = !arpPingPongDown;
        }
        else if (pattern == 3) // Chaos
            idx = (arpStep * 7 + 3) % static_cast<int> (expanded.size());
        else // Up
            idx = arpStep % static_cast<int> (expanded.size());

        const auto chosen = expanded[static_cast<size_t> (idx)];
        const bool isAccent = (arpStep % 4 == 0);
        const float vel = juce::jlimit (0.1f, 1.0f, chosen.vel + (isAccent ? accent * 0.35f : 0.0f));

        midiOut.addEvent (juce::MidiMessage::noteOn (1, chosen.note, vel), 0);
        activeArpNote = chosen.note;
        arpCurrentStep.store (arpStep % 16);
        arpStep++;
    }
}

void GritboxProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    const int numSamples = buffer.getNumSamples();
    const int playMode = juce::roundToInt (apvts.getRawParameterValue ("playMode")->load());
    const bool arpOn = apvts.getRawParameterValue ("arpOn")->load() > 0.5f;

    juce::MidiBuffer synthMidi;

    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            heldNotes.erase (std::remove_if (heldNotes.begin(), heldNotes.end(),
                [&] (const HeldNote& n) { return n.note == msg.getNoteNumber(); }), heldNotes.end());
            heldNotes.push_back ({ msg.getNoteNumber(), msg.getFloatVelocity() });
            lastMonoNote = msg.getNoteNumber();

            if (! arpOn)
            {
                if (playMode >= 1) synthMidi.addEvent (juce::MidiMessage::allNotesOff (msg.getChannel()), metadata.samplePosition);
                synthMidi.addEvent (msg, metadata.samplePosition);
            }
        }
        else if (msg.isNoteOff())
        {
            heldNotes.erase (std::remove_if (heldNotes.begin(), heldNotes.end(),
                [&] (const HeldNote& n) { return n.note == msg.getNoteNumber(); }), heldNotes.end());
            if (! arpOn)
                synthMidi.addEvent (msg, metadata.samplePosition);
        }
        else
        {
            synthMidi.addEvent (msg, metadata.samplePosition);
        }
    }

    if (arpOn)
        processArp (numSamples, synthMidi);

    synth.renderNextBlock (buffer, synthMidi, 0, numSamples);

    // Блок Sat / Dist / Comb (убитый характер на выходе)
    const float sat  = apvts.getRawParameterValue ("sat")->load();
    const float dist = apvts.getRawParameterValue ("dist")->load();
    const float fold = apvts.getRawParameterValue ("fold")->load();

    float sumSq = 0.0f;
    int writeIdx = scopeWriteIndex.load();

    for (int i = 0; i < numSamples; ++i)
    {
        float sample = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            float s = buffer.getSample (ch, i);
            s = applySaturation (s, sat);
            s = applyDistortion (s, dist);

            // Лёгкий резонансный comb на высоких перегрузах
            if (dist > 0.55f)
            {
                float delayIn = s + combFeedbackState * 0.22f;
                combDelay.pushSample (ch, delayIn);
                float delayed = combDelay.popSample (ch, 37.0f, false);
                combFeedbackState = delayed;
                s = juce::jlimit (-1.0f, 1.0f, s * 0.85f + delayed * 0.18f);
            }

            buffer.setSample (ch, i, s);
            sample += s;
        }
        sample /= juce::jmax (1, buffer.getNumChannels());
        sumSq += sample * sample;

        if (i % 4 == 0)
        {
            scopeBuffer[static_cast<size_t> (writeIdx)] = juce::jlimit (-1.0f, 1.0f, sample);
            writeIdx = (writeIdx + 1) % scopeSize;
        }
    }

    scopeWriteIndex.store (writeIdx);
    const float rms = std::sqrt (sumSq / juce::jmax (1, numSamples));
    rmsLevel.store (rms);
    heatLevel.store (juce::jlimit (0.0f, 1.0f, rms * 1.4f + sat * 0.35f + dist * 0.35f + fold * 0.2f));
}

juce::AudioProcessorEditor* GritboxProcessor::createEditor() { return new GritboxEditor (*this); }

void GritboxProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void GritboxProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GritboxProcessor(); }

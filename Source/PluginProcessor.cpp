#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <algorithm>

namespace
{
    float fastTanh (float x) noexcept
    {
        return std::tanh (x);
    }

    int rateToStepsPerBeat (int rateIdx)
    {
        switch (rateIdx)
        {
            case 0: return 1; // 1/2? нет, 0.5 beat -> используем деление ниже
            default: break;
        }
        return 4;
    }

    double rateToBeats (int rateIdx)
    {
        switch (rateIdx)
        {
            case 0: return 2.0;        // 1/2
            case 1: return 1.0;        // 1/4
            case 2: return 0.5;        // 1/8
            case 3: return 0.25;       // 1/16
            case 4: return 1.0 / 6.0;  // 1/16T
            default: return 0.5;
        }
    }
}

GritVoice::GritVoice()
{
    for (int i = 0; i < 4; ++i)
        setCurrentPlaybackSampleRate (44100.0);
}

void GritVoice::prepare (double sampleRate)
{
    sr = std::max (8000.0, sampleRate);
    juce::dsp::ProcessSpec spec { sr, 512, 1 };
    filter1L.prepare (spec);
    filter1R.prepare (spec);
    filter2L.prepare (spec);
    filter2R.prepare (spec);
    filter1L.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    filter1R.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
    filter2L.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
    filter2R.setType (juce::dsp::StateVariableTPTFilterType::bandpass);
}

void GritVoice::noteStarted (juce::MPENote note)
{
    const int midi = note.initialNote;
    const float freq = static_cast<float> (juce::MidiMessage::getMidiNoteInHertz (midi));
    noteVel = juce::jlimit (0.1f, 1.0f, note.noteOnVelocity.asUnsignedFloat());

    const bool legatoRetrigger = (pPlayMode == 2 && gateHeld);
    targetFreq = freq;
    if (! legatoRetrigger)
        currentFreq = freq;

    activeNote = midi;
    gateHeld = true;
    arpGateSamplesLeft = 0.0;
    if (! legatoRetrigger)
        envLevel = std::max (envLevel, 0.25f);
}

void GritVoice::noteStopped (bool)
{
    if (arpGateSamplesLeft > 0.0)
        return;
    gateHeld = false;
    activeNote = -1;
}

void GritVoice::notePitchbendChanged (juce::MPENote note)
{
    const double semitones = note.pitchbend.asSignedFloat() * 2.0;
    pitchBendRatio = std::pow (2.0, semitones / 12.0);
}

void GritVoice::triggerArpNote (int midiNote, float velocity, float gateSec)
{
    targetFreq = juce::MidiMessage::getMidiNoteInHertz (midiNote);
    if (pPlayMode != 2 || ! gateHeld)
        currentFreq = targetFreq;
    noteVel = juce::jlimit (0.15f, 1.0f, velocity);
    activeNote = midiNote;
    gateHeld = true;
    arpGateSamplesLeft = std::max (1.0, gateSec * sr);
    envLevel = std::max (envLevel, 0.35f);
}

void GritVoice::setSharedParams (int wave1, int wave2, float oct1, float oct2, float mix2,
                                 float detuneCents, float subLvl, int playMode, float glideMs,
                                 float satAmt, float distAmt, float foldAmt, float biasAmt, float driveAmt,
                                 bool distBypassed, float cut1Hz, float res1Q, float cut2Hz, float res2Q,
                                 bool filterBypassed)
{
    pWave1 = wave1;
    pWave2 = wave2;
    pOct1 = oct1;
    pOct2 = oct2;
    pMix2 = mix2;
    pDetune = detuneCents;
    pSub = subLvl;
    pPlayMode = playMode;
    pGlideMs = glideMs;
    pSat = satAmt;
    pDist = distAmt;
    pFold = foldAmt;
    pBias = biasAmt;
    pDrive = driveAmt;
    pDistBypass = distBypassed;
    pCut1 = cut1Hz;
    pRes1 = res1Q;
    pCut2 = cut2Hz;
    pRes2 = res2Q;
    pFilterBypass = filterBypassed;
}

float GritVoice::wavefold (float x, float amount)
{
    if (amount <= 0.001f) return x;
    const float gain = 1.0f + amount * 5.0f;
    float y = x * gain;
    for (int i = 0; i < 2; ++i)
    {
        if (y > 1.0f)  y = 2.0f - y;
        if (y < -1.0f) y = -2.0f - y;
    }
    return juce::jmap (amount, x, y);
}

float GritVoice::renderOsc (double& phase, int wave, double freq, double fmMod)
{
    const double p = std::fmod (phase + fmMod, 1.0);
    const double wrapped = p < 0.0 ? p + 1.0 : p;
    switch (wave)
    {
        case 0: // Saw
            return static_cast<float> (2.0 * wrapped - 1.0);
        case 1: // Pulse
            return wrapped < 0.35 ? 0.9f : -0.9f;
        case 2: // Tri
            return static_cast<float> (1.0 - 4.0 * std::abs (wrapped - 0.5));
        case 3: // Fold Sine
            return wavefold (std::sin (static_cast<float> (wrapped * juce::MathConstants<double>::twoPi)), 0.7f);
        case 4: // Metallic FM
        default:
        {
            const float carrier = std::sin (static_cast<float> ((wrapped + 0.25 * std::sin (phase * 3.7)) * juce::MathConstants<double>::twoPi));
            return fastTanh (carrier * 2.2f);
        }
    }
}

void GritVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    const double glideCoeff = (pPlayMode == 0)
        ? 1.0
        : 1.0 - std::exp (-1.0 / std::max (1.0, (pGlideMs * 0.001) * sr));

    filter1L.setCutoffFrequency (juce::jlimit (30.0f, 16000.0f, pCut1));
    filter1R.setCutoffFrequency (juce::jlimit (30.0f, 16000.0f, pCut1));
    filter1L.setResonance (juce::jlimit (0.2f, 4.0f, pRes1));
    filter1R.setResonance (juce::jlimit (0.2f, 4.0f, pRes1));

    filter2L.setCutoffFrequency (juce::jlimit (80.0f, 14000.0f, pCut2));
    filter2R.setCutoffFrequency (juce::jlimit (80.0f, 14000.0f, pCut2));
    filter2L.setResonance (juce::jlimit (0.2f, 4.0f, pRes2));
    filter2R.setResonance (juce::jlimit (0.2f, 4.0f, pRes2));

    const float detuneRatio = std::pow (2.0f, pDetune / 1200.0f);
    const float oct1Ratio = std::pow (2.0f, pOct1);
    const float oct2Ratio = std::pow (2.0f, pOct2);

    for (int i = 0; i < numSamples; ++i)
    {
        if (arpGateSamplesLeft > 0.0)
        {
            arpGateSamplesLeft -= 1.0;
            if (arpGateSamplesLeft <= 0.0)
                gateHeld = false;
        }

        currentFreq += (targetFreq - currentFreq) * glideCoeff;
        const double fBase = currentFreq * pitchBendRatio;
        const double f1 = fBase * oct1Ratio;
        const double f2 = fBase * oct2Ratio * detuneRatio;
        const double fSub = fBase * 0.5;

        const float targetEnv = gateHeld ? noteVel : 0.0f;
        const float rate = gateHeld ? (1.0f - std::exp (-1.0f / (0.008f * static_cast<float> (sr))))
                                    : (1.0f - std::exp (-1.0f / (0.09f * static_cast<float> (sr))));
        envLevel += (targetEnv - envLevel) * rate;

        if (envLevel < 1e-5f && ! gateHeld)
        {
            clearCurrentNote();
            return;
        }

        const float fm = std::sin (static_cast<float> (phaseFm * juce::MathConstants<double>::twoPi)) * 0.08f;
        float o1 = renderOsc (phase1, pWave1, f1, fm);
        float o2 = renderOsc (phase2, pWave2, f2, fm * 0.6f);
        float subSample = std::sin (static_cast<float> (phaseSub * juce::MathConstants<double>::twoPi)) * pSub;

        phase1 = std::fmod (phase1 + f1 / sr, 1.0);
        phase2 = std::fmod (phase2 + f2 / sr, 1.0);
        phaseSub = std::fmod (phaseSub + fSub / sr, 1.0);
        phaseFm = std::fmod (phaseFm + (f1 * 2.0) / sr, 1.0);

        float sL = o1 * (1.0f - pMix2 * 0.5f) + o2 * pMix2 + subSample;
        float sR = o1 * (1.0f - pMix2 * 0.5f) + o2 * pMix2 * 0.92f + subSample;

        if (! pFilterBypass)
        {
            sL = filter1L.processSample (0, sL) + filter2L.processSample (0, sL) * 0.45f;
            sR = filter1R.processSample (1, sR) + filter2R.processSample (1, sR) * 0.45f;
        }

        if (! pDistBypass)
        {
            const float preGain = 1.0f + pDrive * 6.0f;
            sL = wavefold (sL * preGain + pBias * 0.7f, pFold);
            sR = wavefold (sR * preGain + pBias * 0.7f, pFold);

            sL = fastTanh (sL * (1.0f + pSat * 5.0f));
            sR = fastTanh (sR * (1.0f + pSat * 5.0f));

            const float clipThresh = juce::jmap (pDist, 1.0f, 0.14f);
            sL = juce::jlimit (-clipThresh, clipThresh, sL) / clipThresh;
            sR = juce::jlimit (-clipThresh, clipThresh, sR) / clipThresh;
        }

        const float outGain = envLevel * 0.36f;
        outputBuffer.getWritePointer (0)[startSample + i] += sL * outGain;
        if (outputBuffer.getNumChannels() > 1)
            outputBuffer.getWritePointer (1)[startSample + i] += sR * outGain;
    }
}

void GritSynth::noteAddedToNoteStack (juce::MPENote newNote)
{
    if (playMode == 0) return;
    for (int i = 0; i < getNumVoices(); ++i)
    {
        if (auto* v = dynamic_cast<GritVoice*> (getVoice (i)))
            v->noteStarted (newNote);
    }
}

void GritSynth::triggerArpStep (int midiNote, float velocity, float gateSec)
{
    for (int i = 0; i < getNumVoices(); ++i)
    {
        if (auto* v = dynamic_cast<GritVoice*> (getVoice (i)))
        {
            v->triggerArpNote (midiNote, velocity, gateSec);
            break;
        }
    }
}

const std::vector<GritPreset>& GritboxProcessor::getPresets()
{
    static const std::vector<GritPreset> bank = {
        // 0: INIT (всё отключено / нейтрально)
        { "INIT // CLEAN", 0, 2, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0, 5.0f,
          0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, 14000.0f, 0.7f, 14000.0f, 0.7f, true,
          false, 2, 0, 0.5f, 1.0f, 0.0f, false, 0.0f, false, 0.0f, 0.0f, false, 0.0f, false, -12.0f, 2.0f },

        // 1: СОТНЯ И ИНДАСТРИАЛ-БАС (темный перегруз, без кислоты)
        { "IRON SUB // IND-HIPHOP", 0, 1, -2.0f, -1.0f, 0.65f, 11.0f, 0.92f, 2, 85.0f,
          0.78f, 0.72f, 0.35f, 0.18f, 0.75f, false, 520.0f, 1.15f, 1150.0f, 0.85f, false,
          false, 3, 0, 0.6f, 1.0f, 0.4f, false, 0.15f, false, 0.1f, 0.25f, true, 0.14f, true, -14.0f, 4.5f },

        // 2: ГРЯЗНЫЙ МОНО-КАЧ
        { "DIESEL LEGATO", 3, 0, -2.0f, -2.0f, 0.55f, 16.0f, 0.85f, 2, 130.0f,
          0.85f, 0.80f, 0.55f, 0.28f, 0.82f, false, 410.0f, 1.35f, 920.0f, 0.9f, false,
          false, 3, 1, 0.55f, 1.0f, 0.6f, false, 0.1f, true, 0.18f, 0.35f, false, 0.1f, true, -16.0f, 6.0f },

        // 3: СУХОЙ КИРПИЧНЫЙ 808
        { "BRICK 808 // DRY", 2, 4, -2.0f, -1.0f, 0.35f, 6.0f, 0.96f, 1, 35.0f,
          0.92f, 0.88f, 0.25f, 0.12f, 0.90f, false, 340.0f, 0.95f, 760.0f, 0.75f, false,
          false, 3, 0, 0.5f, 1.0f, 0.3f, false, 0.0f, false, 0.0f, 0.0f, false, 0.0f, true, -10.0f, 5.0f },

        // 4: РЖАВЫЙ АРП
        { "RUST ARP // 16TH", 1, 4, -1.0f, 0.0f, 0.70f, 19.0f, 0.55f, 1, 20.0f,
          0.70f, 0.66f, 0.48f, -0.15f, 0.68f, false, 980.0f, 1.4f, 2100.0f, 1.2f, false,
          true, 3, 2, 0.45f, 2.0f, 0.75f, true, 0.22f, true, 0.24f, 0.42f, true, 0.20f, true, -15.0f, 4.0f },

        // 5: БУНКЕРНЫЙ ДРОН
        { "BUNKER DRONE", 4, 3, -2.0f, -2.0f, 0.85f, 24.0f, 0.78f, 2, 240.0f,
          0.68f, 0.58f, 0.62f, 0.22f, 0.64f, false, 640.0f, 1.2f, 1500.0f, 1.0f, false,
          false, 0, 3, 0.8f, 1.0f, 0.2f, true, 0.32f, true, 0.30f, 0.55f, true, 0.35f, true, -18.0f, 3.5f },

        // 6: ТЯЖЕЛЫЙ ХОРУС-РИФФ
        { "STEEL CHORUS BASS", 0, 3, -1.0f, 0.0f, 0.60f, 14.0f, 0.72f, 2, 70.0f,
          0.74f, 0.62f, 0.40f, 0.0f, 0.65f, false, 820.0f, 1.1f, 1950.0f, 0.95f, false,
          false, 2, 0, 0.5f, 1.0f, 0.5f, true, 0.45f, false, 0.15f, 0.3f, true, 0.22f, true, -13.0f, 4.0f },

        // 7: НОЧНОЙ МЕТРО-КАЧ
        { "METRO CHAOS ARP", 1, 2, -1.0f, 0.0f, 0.50f, 12.0f, 0.62f, 1, 40.0f,
          0.76f, 0.70f, 0.32f, -0.10f, 0.72f, false, 720.0f, 1.25f, 1700.0f, 1.1f, false,
          true, 4, 3, 0.38f, 2.0f, 0.85f, false, 0.15f, true, 0.28f, 0.48f, true, 0.18f, true, -14.0f, 5.0f }
    };
    return bank;
}

GritboxProcessor::GritboxProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    for (int i = 0; i < 8; ++i)
    {
        auto* voice = new GritVoice();
        synth.addVoice (voice);
    }
    synth.addSound (new juce::MPESound());
    setCurrentProgram (1);
}

juce::AudioProcessorValueTreeState::ParameterLayout GritboxProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    auto addChoice = [&] (const char* id, const char* name, juce::StringArray items, int def)
    {
        p.push_back (std::make_unique<juce::AudioParameterChoice> (id, name, items, def));
    };
    auto addFloat = [&] (const char* id, const char* name, float minV, float maxV, float def, float skew = 1.0f)
    {
        p.push_back (std::make_unique<juce::AudioParameterFloat> (
            id, name, juce::NormalisableRange<float> (minV, maxV, 0.0f, skew), def));
    };
    auto addBool = [&] (const char* id, const char* name, bool def)
    {
        p.push_back (std::make_unique<juce::AudioParameterBool> (id, name, def));
    };

    juce::StringArray waves { "Saw", "Pulse", "Tri", "Fold Sine", "Metallic FM" };
    addChoice ("osc1Wave", "OSC 1 Wave", waves, 0);
    addChoice ("osc2Wave", "OSC 2 Wave", waves, 1);
    addFloat ("osc1Oct", "OSC 1 Oct", -3.0f, 2.0f, -2.0f);
    addFloat ("osc2Oct", "OSC 2 Oct", -3.0f, 2.0f, -1.0f);
    addFloat ("osc2Mix", "OSC 2 Mix", 0.0f, 1.0f, 0.65f);
    addFloat ("detune", "Detune", 0.0f, 50.0f, 11.0f);
    addFloat ("sub", "Sub", 0.0f, 1.0f, 0.9f);

    addChoice ("playMode", "Play Mode", { "POLY", "MONO", "LEGATO" }, 2);
    addFloat ("glide", "Legato Glide", 1.0f, 400.0f, 85.0f, 0.5f);

    addFloat ("sat", "Saturation", 0.0f, 1.0f, 0.78f);
    addFloat ("dist", "Distortion", 0.0f, 1.0f, 0.72f);
    addFloat ("fold", "Wavefold", 0.0f, 1.0f, 0.35f);
    addFloat ("bias", "Bias", -1.0f, 1.0f, 0.18f);
    addFloat ("drive", "Drive", 0.0f, 1.0f, 0.75f);
    addBool ("distBypass", "Dist Bypass", false);

    addFloat ("cut1", "Cutoff 1", 30.0f, 16000.0f, 520.0f, 0.35f);
    addFloat ("res1", "Res 1", 0.2f, 4.0f, 1.15f);
    addFloat ("cut2", "Cutoff 2", 80.0f, 14000.0f, 1150.0f, 0.35f);
    addFloat ("res2", "Res 2", 0.2f, 4.0f, 0.85f);
    addBool ("filterBypass", "Filter Bypass", false);

    addBool ("arpOn", "Arp Enable", false);
    addChoice ("arpRate", "Arp Rate", { "1/2", "1/4", "1/8", "1/16", "1/16T" }, 3);
    addChoice ("arpPattern", "Arp Pattern", { "UP", "DOWN", "PING-PONG", "CHAOS" }, 0);
    addFloat ("arpGate", "Arp Gate", 0.1f, 0.95f, 0.6f);
    addFloat ("arpOct", "Arp Octaves", 1.0f, 3.0f, 1.0f);
    addFloat ("arpAccent", "Arp Accent", 0.0f, 1.0f, 0.4f);

    addBool ("chorusOn", "Chorus On", false);
    addFloat ("chorusMix", "Chorus Mix", 0.0f, 1.0f, 0.15f);

    addBool ("delayOn", "Delay On", false);
    addFloat ("delayMix", "Delay Mix", 0.0f, 1.0f, 0.1f);
    addFloat ("delayFeedback", "Delay FB", 0.0f, 0.88f, 0.25f);

    addBool ("reverbOn", "Reverb On", true);
    addFloat ("reverbMix", "Reverb Mix", 0.0f, 1.0f, 0.14f);

    addBool ("compOn", "Comp On", true);
    addFloat ("compThreshold", "Comp Thresh", -36.0f, 0.0f, -14.0f);
    addFloat ("compRatio", "Comp Ratio", 1.0f, 12.0f, 4.5f);

    return { p.begin(), p.end() };
}

int GritboxProcessor::getNumPrograms() { return static_cast<int> (getPresets().size()); }

const juce::String GritboxProcessor::getProgramName (int index)
{
    const auto& bank = getPresets();
    if (index >= 0 && index < static_cast<int> (bank.size()))
        return bank[static_cast<size_t> (index)].name;
    return customPresetName.isNotEmpty() ? customPresetName : "INIT";
}

void GritboxProcessor::setCurrentProgram (int index)
{
    const auto& bank = getPresets();
    if (index < 0 || index >= static_cast<int> (bank.size())) return;
    currentPresetIndex = index;
    const auto& pr = bank[static_cast<size_t> (index)];

    auto setParam = [&] (const char* id, float value)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };

    setParam ("osc1Wave", static_cast<float> (pr.osc1Wave));
    setParam ("osc2Wave", static_cast<float> (pr.osc2Wave));
    setParam ("osc1Oct", pr.osc1Oct);
    setParam ("osc2Oct", pr.osc2Oct);
    setParam ("osc2Mix", pr.osc2Mix);
    setParam ("detune", pr.detune);
    setParam ("sub", pr.sub);
    setParam ("playMode", static_cast<float> (pr.playMode));
    setParam ("glide", pr.glide);
    setParam ("sat", pr.sat);
    setParam ("dist", pr.dist);
    setParam ("fold", pr.fold);
    setParam ("bias", pr.bias);
    setParam ("drive", pr.drive);
    setParam ("distBypass", pr.distBypass ? 1.0f : 0.0f);
    setParam ("cut1", pr.cut1);
    setParam ("res1", pr.res1);
    setParam ("cut2", pr.cut2);
    setParam ("res2", pr.res2);
    setParam ("filterBypass", pr.filterBypass ? 1.0f : 0.0f);
    setParam ("arpOn", pr.arpOn ? 1.0f : 0.0f);
    setParam ("arpRate", static_cast<float> (pr.arpRate));
    setParam ("arpPattern", static_cast<float> (pr.arpPattern));
    setParam ("arpGate", pr.arpGate);
    setParam ("arpOct", pr.arpOct);
    setParam ("arpAccent", pr.arpAccent);
    setParam ("chorusOn", pr.chorusOn ? 1.0f : 0.0f);
    setParam ("chorusMix", pr.chorusMix);
    setParam ("delayOn", pr.delayOn ? 1.0f : 0.0f);
    setParam ("delayMix", pr.delayMix);
    setParam ("delayFeedback", pr.delayFeedback);
    setParam ("reverbOn", pr.reverbOn ? 1.0f : 0.0f);
    setParam ("reverbMix", pr.reverbMix);
    setParam ("compOn", pr.compOn ? 1.0f : 0.0f);
    setParam ("compThreshold", pr.compThreshold);
    setParam ("compRatio", pr.compRatio);
}

void GritboxProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    synth.setCurrentPlaybackSampleRate (sampleRate);

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<GritVoice*> (synth.getVoice (i)))
            v->prepare (sampleRate);

    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (samplesPerBlock), 2 };
    chorus.prepare (spec);
    chorus.setRate (0.65f);
    chorus.setDepth (0.35f);
    chorus.setCentreDelay (8.0f);
    chorus.setFeedback (0.15f);

    delayLine.prepare (spec);
    delayLine.reset();
    delayFeedbackState = { 0.0f, 0.0f };

    reverb.prepare (spec);
    compressor.prepare (spec);
    compressor.setAttack (12.0f);
    compressor.setRelease (120.0f);
}

void GritboxProcessor::updateArp (int numSamples, double bpm)
{
    const bool arpOn = apvts.getRawParameterValue ("arpOn")->load() > 0.5f;
    if (! arpOn || heldNotes.empty())
    {
        arpPhaseSamples = 0.0;
        return;
    }

    const int rateIdx = static_cast<int> (apvts.getRawParameterValue ("arpRate")->load());
    const int patIdx  = static_cast<int> (apvts.getRawParameterValue ("arpPattern")->load());
    const float gate  = apvts.getRawParameterValue ("arpGate")->load();
    const int octs    = juce::jlimit (1, 3, static_cast<int> (std::round (apvts.getRawParameterValue ("arpOct")->load())));
    const float acc   = apvts.getRawParameterValue ("arpAccent")->load();

    const double beatsPerSec = std::max (0.5, bpm / 60.0);
    const double stepSec = rateToBeats (rateIdx) / beatsPerSec;
    const double stepSamples = std::max (1.0, stepSec * currentSampleRate);

    arpPhaseSamples += numSamples;
    while (arpPhaseSamples >= stepSamples)
    {
        arpPhaseSamples -= stepSamples;

        std::vector<int> pool;
        pool.reserve (heldNotes.size() * static_cast<size_t> (octs));
        for (int o = 0; o < octs; ++o)
            for (int n : heldNotes)
                pool.push_back (juce::jlimit (0, 127, n + o * 12));

        if (pool.empty()) break;

        int idx = 0;
        if (patIdx == 0) // UP
        {
            idx = arpStepIndex % static_cast<int> (pool.size());
            arpStepIndex++;
        }
        else if (patIdx == 1) // DOWN
        {
            const int n = static_cast<int> (pool.size());
            idx = (n - 1) - (arpStepIndex % n);
            arpStepIndex++;
        }
        else if (patIdx == 2) // PING-PONG
        {
            const int n = static_cast<int> (pool.size());
            idx = juce::jlimit (0, n - 1, arpStepIndex);
            if (n > 1)
            {
                if (idx >= n - 1) arpPingDir = -1;
                else if (idx <= 0) arpPingDir = 1;
                arpStepIndex += arpPingDir;
            }
        }
        else // CHAOS
        {
            rngState = rngState * 1664525u + 1013904223u;
            idx = static_cast<int> (rngState % static_cast<uint32_t> (pool.size()));
        }

        const int note = pool[static_cast<size_t> (idx)];
        const bool accented = (idx % 4 == 0);
        const float vel = juce::jlimit (0.25f, 1.0f, accented ? (0.75f + acc * 0.25f) : 0.65f);
        synth.triggerArpStep (note, vel, static_cast<float> (stepSec * gate));
        arpCurrentStep.store (idx);
        arpLastNote = note;
    }
}

void GritboxProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    for (const auto metadata : midiMessages)
    {
        const auto msg = metadata.getMessage();
        if (msg.isNoteOn())
        {
            if (std::find (heldNotes.begin(), heldNotes.end(), msg.getNoteNumber()) == heldNotes.end())
                heldNotes.push_back (msg.getNoteNumber());
        }
        else if (msg.isNoteOff())
        {
            heldNotes.erase (std::remove (heldNotes.begin(), heldNotes.end(), msg.getNoteNumber()), heldNotes.end());
        }
        else if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            heldNotes.clear();
        }
    }

    const int playMode = static_cast<int> (apvts.getRawParameterValue ("playMode")->load());
    synth.setPlayMode (playMode);

    const int wave1 = static_cast<int> (apvts.getRawParameterValue ("osc1Wave")->load());
    const int wave2 = static_cast<int> (apvts.getRawParameterValue ("osc2Wave")->load());
    const float oct1 = apvts.getRawParameterValue ("osc1Oct")->load();
    const float oct2 = apvts.getRawParameterValue ("osc2Oct")->load();
    const float mix2 = apvts.getRawParameterValue ("osc2Mix")->load();
    const float detune = apvts.getRawParameterValue ("detune")->load();
    const float sub = apvts.getRawParameterValue ("sub")->load();
    const float glide = apvts.getRawParameterValue ("glide")->load();

    const float sat = apvts.getRawParameterValue ("sat")->load();
    const float dist = apvts.getRawParameterValue ("dist")->load();
    const float fold = apvts.getRawParameterValue ("fold")->load();
    const float bias = apvts.getRawParameterValue ("bias")->load();
    const float drive = apvts.getRawParameterValue ("drive")->load();
    const bool distBypass = apvts.getRawParameterValue ("distBypass")->load() > 0.5f;

    const float cut1 = apvts.getRawParameterValue ("cut1")->load();
    const float res1 = apvts.getRawParameterValue ("res1")->load();
    const float cut2 = apvts.getRawParameterValue ("cut2")->load();
    const float res2 = apvts.getRawParameterValue ("res2")->load();
    const bool filterBypass = apvts.getRawParameterValue ("filterBypass")->load() > 0.5f;

    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<GritVoice*> (synth.getVoice (i)))
            v->setSharedParams (wave1, wave2, oct1, oct2, mix2, detune, sub, playMode, glide,
                                  sat, dist, fold, bias, drive, distBypass, cut1, res1, cut2, res2, filterBypass);

    double bpm = 130.0;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (pos->getBpm().hasValue())
                bpm = *pos->getBpm();

    const bool arpOn = apvts.getRawParameterValue ("arpOn")->load() > 0.5f;
    if (arpOn)
    {
        juce::MidiBuffer filtered;
        for (const auto m : midiMessages)
            if (! m.getMessage().isNoteOnOrOff())
                filtered.addEvent (m.getMessage(), m.samplePosition);
        synth.renderNextBlock (buffer, filtered, 0, buffer.getNumSamples());
        updateArp (buffer.getNumSamples(), bpm);
    }
    else
    {
        synth.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());
    }

    // Chorus
    if (apvts.getRawParameterValue ("chorusOn")->load() > 0.5f)
    {
        const float mix = apvts.getRawParameterValue ("chorusMix")->load();
        chorus.setMix (mix);
        juce::dsp::AudioBlock<float> block (buffer);
        chorus.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    // Delay
    if (apvts.getRawParameterValue ("delayOn")->load() > 0.5f)
    {
        const float mix = apvts.getRawParameterValue ("delayMix")->load();
        const float fb = apvts.getRawParameterValue ("delayFeedback")->load();
        const float delaySamples = static_cast<float> ((60.0 / std::max (40.0, bpm)) * 0.375 * currentSampleRate);

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* data = buffer.getWritePointer (ch);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                const float delayed = delayLine.popSample (ch);
                const float inSample = data[i] + delayed * fb;
                delayLine.pushSample (ch, inSample);
                delayLine.setDelay (juce::jlimit (1.0f, 190000.0f, delaySamples));
                data[i] = data[i] * (1.0f - mix) + delayed * mix;
            }
        }
    }

    // Reverb
    if (apvts.getRawParameterValue ("reverbOn")->load() > 0.5f)
    {
        const float mix = apvts.getRawParameterValue ("reverbMix")->load();
        juce::dsp::Reverb::Parameters rp;
        rp.roomSize = 0.42f;
        rp.damping = 0.68f;
        rp.wetLevel = mix * 0.65f;
        rp.dryLevel = 1.0f - mix * 0.25f;
        reverb.setParameters (rp);
        juce::dsp::AudioBlock<float> block (buffer);
        reverb.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    // Compressor
    if (apvts.getRawParameterValue ("compOn")->load() > 0.5f)
    {
        compressor.setThreshold (apvts.getRawParameterValue ("compThreshold")->load());
        compressor.setRatio (apvts.getRawParameterValue ("compRatio")->load());
        juce::dsp::AudioBlock<float> block (buffer);
        compressor.process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    // Визуализация (RMS + Heat + Scope)
    float sumSq = 0.0f;
    const auto* ch0 = buffer.getReadPointer (0);
    int wIdx = scopeWriteIndex.load();
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        const float s = ch0[i];
        sumSq += s * s;
        scopeBuffer[static_cast<size_t> (wIdx)] = juce::jlimit (-1.0f, 1.0f, s);
        wIdx = (wIdx + 1) % scopeSize;
    }
    scopeWriteIndex.store (wIdx);

    const float rms = std::sqrt (sumSq / std::max (1, buffer.getNumSamples()));
    rmsLevel.store (rmsLevel.load() * 0.78f + std::min (1.0f, rms * 2.2f) * 0.22f);

    const float heatTarget = distBypass
        ? 0.08f
        : juce::jlimit (0.0f, 1.0f, sat * 0.35f + dist * 0.35f + fold * 0.3f);
    heatLevel.store (heatLevel.load() * 0.9f + heatTarget * 0.1f);
}

void GritboxProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void GritboxProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

bool GritboxProcessor::savePresetToFile (const juce::File& file)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
        return xml->writeTo (file);
    return false;
}

bool GritboxProcessor::loadPresetFromFile (const juce::File& file)
{
    if (auto xml = juce::XmlDocument::parse (file))
    {
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            customPresetName = file.getFileNameWithoutExtension();
            return true;
        }
    }
    return false;
}

juce::AudioProcessorEditor* GritboxProcessor::createEditor()
{
    return new GritboxEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GritboxProcessor();
}

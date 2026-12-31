#include "PluginProcessor.h"

GritVoice::GritVoice()
{
    filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
}

void GritVoice::prepare (double sampleRate)
{
    currentSampleRate = sampleRate;
    ampEnv.setSampleRate (sampleRate);

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = 512;
    spec.numChannels = 1;
    filter.prepare (spec);
}

void GritVoice::updateFreq()
{
    // Учитываем MPE Pitch Bend (по умолчанию до ±48 полутонов из зоны Ableton)
    currentFreq = currentlyPlayingNote.getFrequencyInHertz();
}

void GritVoice::noteStarted()
{
    updateFreq();
    currentPressure = currentlyPlayingNote.pressure.asUnsignedFloat();
    currentTimbre   = currentlyPlayingNote.timbre.asUnsignedFloat();

    phase = 0.0;
    subPhase = 0.0;
    filter.reset();

    ampEnv.setParameters ({
        attackParam  ? attackParam->load()  : 0.005f,
        decayParam   ? decayParam->load()   : 0.25f,
        sustainParam ? sustainParam->load() : 0.7f,
        releaseParam ? releaseParam->load() : 0.15f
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

void GritVoice::notePressureChanged()
{
    currentPressure = currentlyPlayingNote.pressure.asUnsignedFloat();
}

void GritVoice::notePitchbendChanged()
{
    updateFreq();
}

void GritVoice::noteTimbreChanged()
{
    currentTimbre = currentlyPlayingNote.timbre.asUnsignedFloat();
}

float GritVoice::wavefold (float x, float foldAmount, float bias)
{
    float driven = (x + bias) * (1.0f + foldAmount * 6.0f);
    // Мягкий треугольный фолдер без жёсткого алиасинга на малых значениях
    return std::sin (driven * juce::MathConstants<float>::halfPi);
}

void GritVoice::renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples)
{
    if (! ampEnv.isActive())
    {
        clearCurrentNote();
        return;
    }

    const float subLevel = subLevelParam ? subLevelParam->load() : 0.5f;
    const float baseFold = foldParam     ? foldParam->load()     : 0.2f;
    const float bias     = biasParam     ? biasParam->load()     : 0.0f;
    const float baseDrv  = driveParam    ? driveParam->load()    : 1.0f;
    const float cutoff   = cutoffParam   ? cutoffParam->load()   : 4000.0f;
    const float res      = resParam      ? resParam->load()      : 0.7f;

    // MPE модуляции: Slide (Y) крутит Fold, Pressure (Z) добавляет Drive
    const float activeFold  = juce::jlimit (0.0f, 1.0f, baseFold + (currentTimbre - 0.5f) * 0.8f);
    const float activeDrive = juce::jlimit (1.0f, 6.0f, baseDrv + currentPressure * 3.0f);

    filter.setCutoffFrequency (juce::jlimit (60.0f, 18000.0f, cutoff));
    filter.setResonance (juce::jlimit (0.1f, 5.0f, res));

    const double phaseInc = currentFreq / currentSampleRate;
    const double subInc   = (currentFreq * 0.5) / currentSampleRate;
    const float vel       = currentlyPlayingNote.noteOnVelocity.asUnsignedFloat();

    for (int i = 0; i < numSamples; ++i)
    {
        // Основная пила [-1, 1]
        float mainOsc = static_cast<float> (2.0 * phase - 1.0);
        // Чистый синус Sub на октаву ниже
        float subOsc  = std::sin (static_cast<float> (subPhase * juce::MathConstants<double>::twoPi));

        phase += phaseInc;
        if (phase >= 1.0) phase -= 1.0;

        subPhase += subInc;
        if (subPhase >= 1.0) subPhase -= 1.0;

        // Ломаем ТОЛЬКО основной осциллятор, Sub оставляем чистым
        float grit = wavefold (mainOsc, activeFold, bias);
        grit = std::tanh (grit * activeDrive);
        grit = filter.processSample (0, grit);

        float sample = (grit * 0.65f + subOsc * subLevel * 0.5f) * ampEnv.getNextSample() * vel * 0.4f;

        for (int ch = 0; ch < outputBuffer.getNumChannels(); ++ch)
            outputBuffer.addSample (ch, startSample + i, sample);
    }

    if (! ampEnv.isActive())
        clearCurrentNote();
}

// ==============================================================================
GritboxProcessor::GritboxProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createParameterLayout())
{
    // Настраиваем MPE зону (нижняя зона, каналы 2..16 под ноты)
    juce::MPEZoneLayout layout;
    layout.setLowerZone (15, 48, 2);
    synth.setZoneLayout (layout);

    for (int i = 0; i < 8; ++i)
    {
        auto* voice = new GritVoice();
        voice->subLevelParam = apvts.getRawParameterValue ("sub");
        voice->foldParam     = apvts.getRawParameterValue ("fold");
        voice->biasParam     = apvts.getRawParameterValue ("bias");
        voice->driveParam    = apvts.getRawParameterValue ("drive");
        voice->cutoffParam   = apvts.getRawParameterValue ("cutoff");
        voice->resParam      = apvts.getRawParameterValue ("res");
        voice->attackParam   = apvts.getRawParameterValue ("attack");
        voice->decayParam    = apvts.getRawParameterValue ("decay");
        voice->sustainParam  = apvts.getRawParameterValue ("sustain");
        voice->releaseParam  = apvts.getRawParameterValue ("release");
        synth.addVoice (voice);
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout GritboxProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> ("sub",     "Sub Level", 0.0f, 1.0f, 0.6f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("fold",    "Fold",      0.0f, 1.0f, 0.35f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("bias",    "Bias",     -0.8f, 0.8f, 0.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("drive",   "Drive",     1.0f, 5.0f, 1.8f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("cutoff",  "Cutoff",    juce::NormalisableRange<float> (80.0f, 16000.0f, 1.0f, 0.3f), 3200.0f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("res",     "Resonance", 0.2f, 4.0f, 0.8f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("attack",  "Attack",    0.001f, 1.0f, 0.005f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("decay",   "Decay",     0.02f,  2.0f, 0.25f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("sustain", "Sustain",   0.0f,   1.0f, 0.65f));
    params.push_back (std::make_unique<juce::AudioParameterFloat> ("release", "Release",   0.01f,  2.0f, 0.12f));

    return { params.begin(), params.end() };
}

void GritboxProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    synth.setCurrentPlaybackSampleRate (sampleRate);
    for (int i = 0; i < synth.getNumVoices(); ++i)
        if (auto* v = dynamic_cast<GritVoice*> (synth.getVoice (i)))
            v->prepare (sampleRate);
}

bool GritboxProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void GritboxProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    synth.renderNextBlock (buffer, midiMessages, 0, buffer.getNumSamples());
}

juce::AudioProcessorEditor* GritboxProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
}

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

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GritboxProcessor();
}

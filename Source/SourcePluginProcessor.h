#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

class GritVoice : public juce::MPESynthesiserVoice
{
public:
    GritVoice();

    void noteStarted() override;
    void noteStopped (bool allowTailOff) override;
    void notePressureChanged() override;
    void notePitchbendChanged() override;
    void noteTimbreChanged() override;
    void noteKeyStateChanged() override {}

    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples) override;
    void prepare (double sampleRate);

    // Ссылки на параметры из процессора
    std::atomic<float>* subLevelParam   = nullptr;
    std::atomic<float>* foldParam       = nullptr;
    std::atomic<float>* biasParam       = nullptr;
    std::atomic<float>* driveParam      = nullptr;
    std::atomic<float>* cutoffParam     = nullptr;
    std::atomic<float>* resParam        = nullptr;
    std::atomic<float>* attackParam     = nullptr;
    std::atomic<float>* decayParam      = nullptr;
    std::atomic<float>* sustainParam    = nullptr;
    std::atomic<float>* releaseParam    = nullptr;

private:
    double currentSampleRate = 44100.0;
    double phase = 0.0;
    double subPhase = 0.0;
    double currentFreq = 440.0;

    float currentPressure = 0.0f;
    float currentTimbre   = 0.5f;

    juce::ADSR ampEnv;
    juce::dsp::StateVariableTPTFilter<float> filter;

    static float wavefold (float x, float foldAmount, float bias);
    void updateFreq();
};

class GritboxProcessor : public juce::AudioProcessor
{
public:
    GritboxProcessor();
    ~GritboxProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::MPESynthesiser synth;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GritboxProcessor)
};

#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>

struct GritPreset
{
    const char* name;
    float sub, osc1Wave, osc1Oct, osc2Wave, osc2Oct, osc2Mix, detune;
    float fold, bias, drive, sat, dist;
    float cut1, res1, cut2, res2;
    float glide, playMode; // 0=Poly, 1=Mono, 2=Glide
    float attack, decay, sustain, release;
    float arpOn, arpRate, arpGate, arpOct, arpPattern, arpAccent;
};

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

    // Ссылки на параметры
    std::atomic<float>* subParam        = nullptr;
    std::atomic<float>* osc1WaveParam   = nullptr;
    std::atomic<float>* osc1OctParam    = nullptr;
    std::atomic<float>* osc2WaveParam   = nullptr;
    std::atomic<float>* osc2OctParam    = nullptr;
    std::atomic<float>* osc2MixParam    = nullptr;
    std::atomic<float>* detuneParam     = nullptr;
    std::atomic<float>* foldParam       = nullptr;
    std::atomic<float>* biasParam       = nullptr;
    std::atomic<float>* driveParam      = nullptr;
    std::atomic<float>* cut1Param       = nullptr;
    std::atomic<float>* res1Param        = nullptr;
    std::atomic<float>* cut2Param       = nullptr;
    std::atomic<float>* res2Param       = nullptr;
    std::atomic<float>* glideParam      = nullptr;
    std::atomic<float>* playModeParam   = nullptr;
    std::atomic<float>* attackParam     = nullptr;
    std::atomic<float>* decayParam      = nullptr;
    std::atomic<float>* sustainParam    = nullptr;
    std::atomic<float>* releaseParam    = nullptr;

    void setTargetFreq (double freqHz, bool glideEnabled);

private:
    double currentSampleRate = 44100.0;
    double phase1 = 0.0;
    double phase2 = 0.0;
    double subPhase = 0.0;

    double currentFreq = 110.0;
    double targetFreq  = 110.0;
    double glideCoeff  = 0.0;

    float currentPressure = 0.0f;
    float currentTimbre   = 0.5f;

    juce::ADSR ampEnv;
    juce::dsp::StateVariableTPTFilter<float> filter1;
    juce::dsp::StateVariableTPTFilter<float> filter2;

    static float waveSample (double phase, int waveType);
    static float wavefold (float x, float foldAmount, float bias);
    void updateGlideCoeff (float glideSec);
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

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Данные для визуализатора в редакторе
    static constexpr int scopeSize = 256;
    std::array<float, scopeSize> scopeBuffer {};
    std::atomic<int> scopeWriteIndex { 0 };
    std::atomic<float> rmsLevel { 0.0f };
    std::atomic<float> heatLevel { 0.0f };
    std::atomic<int> arpCurrentStep { 0 };

    static const std::array<GritPreset, 6>& getPresets();

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void applyPreset (int index);
    void processArp (int numSamples, juce::MidiBuffer& midiOut);

    juce::MPESynthesiser synth;
    double currentSampleRate = 44100.0;
    int currentPresetIndex = 0;

    // Состояние Arp
    struct HeldNote { int note; float vel; };
    std::vector<HeldNote> heldNotes;
    int activeArpNote = -1;
    double arpPhase = 0.0;
    int arpStep = 0;
    bool arpPingPongDown = false;

    // Состояние Mono/Glide
    int lastMonoNote = -1;

    // DSP шины эффектов (после микса голосов)
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> combDelay { 4096 };
    float combFeedbackState = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GritboxProcessor)
};

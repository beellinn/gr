#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <vector>

struct GritPreset
{
    const char* name;
    int osc1Wave;
    int osc2Wave;
    float osc1Oct;
    float osc2Oct;
    float osc2Mix;
    float detune;
    float sub;
    int playMode; // 0=POLY, 1=MONO, 2=LEGATO
    float glide;
    float sat;
    float dist;
    float fold;
    float bias;
    float drive;
    bool distBypass;
    float cut1;
    float res1;
    float cut2;
    float res2;
    bool filterBypass;
    bool arpOn;
    int arpRate;
    int arpPattern;
    float arpGate;
    float arpOct;
    float arpAccent;
    bool chorusOn;
    float chorusMix;
    bool delayOn;
    float delayMix;
    float delayFeedback;
    bool reverbOn;
    float reverbMix;
    bool compOn;
    float compThreshold;
    float compRatio;
};

class GritVoice : public juce::MPESynthesiserVoice
{
public:
    GritVoice();
    void prepare (double sampleRate);
    void noteStarted (juce::MPENote note) override;
    void noteStopped (bool allowTailOff) override;
    void notePressureChanged (juce::MPENote) override {}
    void notePitchbendChanged (juce::MPENote note) override;
    void noteTimbreChanged (juce::MPENote) override {}
    void noteKeyStateChanged() override {}
    void renderNextBlock (juce::AudioBuffer<float>& outputBuffer, int startSample, int numSamples) override;

    void setSharedParams (int wave1, int wave2, float oct1, float oct2, float mix2,
                          float detuneCents, float subLvl, int playMode, float glideMs,
                          float satAmt, float distAmt, float foldAmt, float biasAmt, float driveAmt,
                          bool distBypassed, float cut1Hz, float res1Q, float cut2Hz, float res2Q,
                          bool filterBypassed);
    void triggerArpNote (int midiNote, float velocity, float gateSec);

private:
    float renderOsc (double& phase, int wave, double freq, double fmMod);
    float wavefold (float x, float amount);

    double sr = 44100.0;
    double phase1 = 0.0, phase2 = 0.0, phaseSub = 0.0, phaseFm = 0.0;
    double currentFreq = 110.0, targetFreq = 110.0, pitchBendRatio = 1.0;
    float envLevel = 0.0f;
    bool gateHeld = false;
    int activeNote = -1;
    float noteVel = 0.8f;
    double arpGateSamplesLeft = 0.0;

    juce::dsp::StateVariableTPTFilter<float> filter1L, filter1R, filter2L, filter2R;

    int pWave1 = 0, pWave2 = 1, pPlayMode = 0;
    float pOct1 = 0.0f, pOct2 = 0.0f, pMix2 = 0.5f, pDetune = 8.0f, pSub = 0.4f;
    float pGlideMs = 60.0f, pSat = 0.3f, pDist = 0.3f, pFold = 0.0f, pBias = 0.0f, pDrive = 0.2f;
    bool pDistBypass = false, pFilterBypass = false;
    float pCut1 = 1800.0f, pRes1 = 0.7f, pCut2 = 4200.0f, pRes2 = 0.7f;
};

class GritSynth : public juce::MPESynthesiser
{
public:
    void setPlayMode (int mode) { playMode = mode; }
    void noteAddedToNoteStack (juce::MPENote newNote) override;
    void triggerArpStep (int midiNote, float velocity, float gateSec);
private:
    int playMode = 0;
};

class GritboxProcessor : public juce::AudioProcessor
{
public:
    GritboxProcessor();
    ~GritboxProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Gritbox"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentPresetIndex; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    bool savePresetToFile (const juce::File& file);
    bool loadPresetFromFile (const juce::File& file);

    static const std::vector<GritPreset>& getPresets();

    juce::AudioProcessorValueTreeState apvts;

    static constexpr int scopeSize = 256;
    std::array<float, scopeSize> scopeBuffer {};
    std::atomic<float> rmsLevel { 0.0f };
    std::atomic<float> heatLevel { 0.0f };
    std::atomic<int> arpCurrentStep { 0 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void updateArp (int numSamples, double bpm);

    GritSynth synth;
    double currentSampleRate = 44100.0;
    int currentPresetIndex = 0;
    juce::String customPresetName;

    // Эффекты шины
    juce::dsp::Chorus<float> chorus;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delayLine { 192000 };
    juce::dsp::Reverb reverb;
    juce::dsp::Compressor<float> compressor;
    std::array<float, 2> delayFeedbackState { 0.0f, 0.0f };

    // Состояние арпеджиатора
    std::vector<int> heldNotes;
    double arpPhaseSamples = 0.0;
    int arpStepIndex = 0;
    int arpPingDir = 1;
    int arpLastNote = -1;
    uint32_t rngState = 0x9E3779B9u;

    std::atomic<int> scopeWriteIndex { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GritboxProcessor)
};

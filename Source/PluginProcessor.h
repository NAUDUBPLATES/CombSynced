#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <vector>

class CombProcessor : public juce::AudioProcessor
{
public:
    CombProcessor();
    ~CombProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "CombSynced"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    static constexpr int maxChannels = 2;

    double sr = 44100.0;
    int bufSize = 0, bufMask = 0;
    std::array<std::vector<float>, maxChannels> line;
    std::array<int, maxChannels> writePos { 0, 0 };
    std::array<float, maxChannels> dcX { 0.f, 0.f }, dcY { 0.f, 0.f };

    float noteCur = 57.f;      // nota actual con glide (en semitonos MIDI, fraccionaria)
    float lfoPhase = 0.f;      // fase del LFO (0..1), común a ambos canales
    int   lastMidiNote = 57;
    bool  gotMidiNote = false;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fineSm, depthSm, fbSm, mixSm, stereoSm;

    std::atomic<float>* pNote = nullptr; std::atomic<float>* pFine = nullptr;
    std::atomic<float>* pGlide = nullptr; std::atomic<float>* pFb = nullptr;
    std::atomic<float>* pMix = nullptr; std::atomic<float>* pDepth = nullptr;
    std::atomic<float>* pRatio = nullptr; std::atomic<float>* pShape = nullptr;
    std::atomic<float>* pStereo = nullptr; std::atomic<float>* pMidi = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombProcessor)
};

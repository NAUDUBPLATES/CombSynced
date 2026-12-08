#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

// Utilidades compartidas entre DSP e interfaz
namespace CombDsp
{
    // ---------- RATE ----------
    constexpr int   numSyncSteps = 13;
    constexpr float rateMax      = 127.f;

    inline const char* syncLabel (int i)
    {
        static const char* l[numSyncSteps] = { "16/4", "12/4", "8/4", "6/4", "4/4", "3/4", "2/4",
                                               "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
        return l[i];
    }

    // duracion de cada subdivision en negras (16/4 = 16 negras = 4 compases de 4/4)
    inline double syncBeats (int i)
    {
        static const double b[numSyncSteps] = { 16.0, 12.0, 8.0, 6.0, 4.0, 3.0, 2.0,
                                                1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
        return b[i];
    }

    inline int syncIndex (float rate)
    {
        return juce::jlimit (0, numSyncSteps - 1, juce::roundToInt (rate / rateMax * (float) (numSyncSteps - 1)));
    }

    // Free Rate: escala propia 0..127 -> 0.05 Hz .. 2000 Hz (exponencial, no es MIDI)
    inline float freeRateHz (float rate)
    {
        return 0.05f * std::pow (40000.f, juce::jlimit (0.f, rateMax, rate) / rateMax);
    }

    inline juce::String rateText (float rate, bool sync)
    {
        if (sync) return syncLabel (syncIndex (rate));
        const float hz = freeRateHz (rate);
        const int dec = hz < 10.f ? 2 : (hz < 100.f ? 1 : 0);
        return juce::String (hz, dec) + " Hz";
    }

    // ---------- CALIDAD DE INTERPOLACION (75% .. 200%) ----------
    //   75%        : lineal (2 puntos)
    //   76% - 99%  : mezcla lineal -> Hermite (0% .. 100% de Hermite)
    //   100%       : Hermite cubico (4 puntos)
    //   101% - 200%: sinc ventaneado (Blackman), de 6 a 32 puntos
    constexpr int minTaps = 4, maxTaps = 32, numSincTables = (maxTaps - minTaps) / 2 + 1;

    inline int sincTaps (int qualityPct)   // solo para quality > 100
    {
        return 2 * (3 + ((qualityPct - 100) * 13) / 100);
    }

    inline juce::String qualityText (float q)
    {
        if (q <= 75.5f)  return "Linear, 2 points";
        if (q < 99.5f)   return "Linear/Hermite blend (" + juce::String (juce::roundToInt ((q - 75.f) * 4.f)) + "% Hermite)";
        if (q < 100.5f)  return "Hermite cubic, 4 points";
        return "Windowed sinc, " + juce::String (sincTaps (juce::roundToInt (q))) + " points";
    }

    inline juce::String qualityCost (float q)
    {
        if (q <= 75.5f) return "minimal";
        if (q < 100.5f) return "low";
        const int t = sincTaps (juce::roundToInt (q));
        return t <= 12 ? "medium" : (t <= 22 ? "high" : "very high");
    }
}

class CombProcessor : public juce::AudioProcessor
{
public:
    enum LedState { ledOff = 0, ledRedBlink, ledIdle, ledActive };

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
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<int> ledState { ledOff };       // LED de RETRIG (lo lee la interfaz)
    std::atomic<int> gateLedState { ledOff };   // LED de GATE

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void buildSincTables();
    float readDelay (const std::vector<float>& d, int ri, float fr, float delaySamples, float quality) const;

    static constexpr int maxChannels = 2;
    static constexpr int sincPhases = 256;

    double sr = 44100.0;
    int bufSize = 0, bufMask = 0;
    std::array<std::vector<float>, maxChannels> line;
    std::array<int, maxChannels> writePos { 0, 0 };
    std::array<float, maxChannels> dcX { 0.f, 0.f }, dcY { 0.f, 0.f };

    // tablas del interpolador sinc: una por cantidad de puntos (4,6,...,32), (sincPhases+1) filas cada una
    std::array<std::vector<float>, CombDsp::numSincTables> sincTables;

    float noteCur = 57.f;
    float lfoPhase = 0.f;
    int   lastMidiNote = 57;
    bool  gotMidiNote = false;

    std::array<bool, 128> held {};
    int  heldCount = 0;
    bool midiSeen = false;

    bool   wasPlaying = false;
    double lastPpqEnd = 0.0;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fineSm, depthSm, fbSm, mixSm, stereoSm, gateSm;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> lfoHzSm;

    std::atomic<float>* pNote = nullptr;   std::atomic<float>* pFine = nullptr;
    std::atomic<float>* pGlide = nullptr;  std::atomic<float>* pFb = nullptr;
    std::atomic<float>* pMix = nullptr;    std::atomic<float>* pDepth = nullptr;
    std::atomic<float>* pRate = nullptr;   std::atomic<float>* pSync = nullptr;
    std::atomic<float>* pShape = nullptr;  std::atomic<float>* pStereo = nullptr;
    std::atomic<float>* pRetrig = nullptr; std::atomic<float>* pMidi = nullptr;
    std::atomic<float>* pGate = nullptr;   std::atomic<float>* pQuality = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombProcessor)
};

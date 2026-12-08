#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "LfoCurve.h"
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

// Utilidades compartidas entre DSP e interfaz
namespace CombDsp
{
    // ---------- RATE del LFO ----------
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

    // ---------- GLIDE (mismo concepto: un knob, dos escalas segun SYNC) ----------
    constexpr int numGlideSteps = 9;

    inline const char* glideLabel (int i)
    {
        static const char* l[numGlideSteps] = { "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4", "2/4", "4/4", "8/4" };
        return l[i];
    }

    inline double glideBeats (int i)
    {
        static const double b[numGlideSteps] = { 0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.5, 1.0, 2.0, 4.0, 8.0 };
        return b[i];
    }

    inline int glideIndex (float v)
    {
        return juce::jlimit (0, numGlideSteps - 1, juce::roundToInt (v / rateMax * (float) (numGlideSteps - 1)));
    }

    // Free: 0..127 -> 0..2000 ms (cuadratica: mas resolucion en tiempos cortos)
    inline float glideMs (float v)
    {
        const float t = juce::jlimit (0.f, rateMax, v) / rateMax;
        return 2000.f * t * t;
    }

    inline juce::String glideText (float v, bool sync)
    {
        if (sync) return glideLabel (glideIndex (v));
        const float ms = glideMs (v);
        return ms < 10.f ? juce::String (ms, 1) + " ms" : juce::String (juce::roundToInt (ms)) + " ms";
    }

    // ---------- Escala de DEPTH al 100% ----------
    constexpr float depthNoteSemis = 12.f,  depthNoteHz = 500.f;   // destino NOTE
    constexpr float depthFineSemis = 1.f,   depthFineHz = 40.f;    // destino FINE

    // ---------- Interpolador (siempre al maximo: sinc ventaneado de hasta 32 puntos) ----------
    constexpr int minTaps = 4, maxTaps = 32, numSincTables = (maxTaps - minTaps) / 2 + 1;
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
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Forma de onda personalizada del LFO (se guarda dentro del estado del plugin / preset del DAW)
    void setCustomCurve (const LfoCurve& curve);
    juce::String getCustomCurveString() const;

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<int>   ledState { ledOff };        // LED de RETRIG
    std::atomic<int>   gateLedState { ledOff };    // LED de GATE
    std::atomic<float> lfoUiPhase { -1.f };        // posicion del LFO dentro de su ciclo (-1 = inactivo), para el editor

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void buildSincTables();
    float readDelay (const std::vector<float>& d, int ri, float fr, float delaySamples) const;

    static constexpr int maxChannels = 2;
    static constexpr int sincPhases = 256;
    static constexpr int tableN = LfoCurve::tableSize;
    using Table = std::array<float, (size_t) tableN + 1>;

    double sr = 44100.0;
    int bufSize = 0, bufMask = 0;
    std::array<std::vector<float>, maxChannels> line;
    std::array<int, maxChannels> writePos { 0, 0 };
    std::array<float, maxChannels> dcX { 0.f, 0.f }, dcY { 0.f, 0.f };

    std::array<std::vector<float>, CombDsp::numSincTables> sincTables;

    // formas del LFO: 0..4 tradicionales, 5 personalizada (copia del lado de audio)
    std::array<Table, 6> shapeTables;
    Table pendingCustom;
    juce::SpinLock tableLock;
    std::atomic<bool> customDirty { false };

    float noteCur = 57.f;
    int   lastMidiNote = 57;
    bool  gotMidiNote = false;

    std::array<bool, 128> held {};
    int  heldCount = 0;
    bool midiSeen = false;

    // reloj musical y fase del LFO
    double songPos = 0.0;      // posicion en negras (se re-ancla a la posicion PPQ del host cuando reproduce)
    double anchorPos = 0.0;    // con RETRIG + SYNC: posicion del ultimo Note On
    float  accPhase = 0.f;     // fase en modo Free Rate
    bool   osActive = false;   // GATE (one-shot) en curso
    float  osPhase = 0.f;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fineSm, depthSm, fbSm, stereoSm, amtNoteSm, amtFbSm, amtFineSm;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> lfoHzSm;

    std::atomic<float>* pNote = nullptr;     std::atomic<float>* pFine = nullptr;
    std::atomic<float>* pGlide = nullptr;    std::atomic<float>* pGlideSync = nullptr;
    std::atomic<float>* pFb = nullptr;       std::atomic<float>* pMidi = nullptr;
    std::atomic<float>* pRate = nullptr;     std::atomic<float>* pSync = nullptr;
    std::atomic<float>* pDepth = nullptr;    std::atomic<float>* pUnit = nullptr;
    std::atomic<float>* pShape = nullptr;    std::atomic<float>* pCycles = nullptr;
    std::atomic<float>* pStereo = nullptr;   std::atomic<float>* pRetrig = nullptr;
    std::atomic<float>* pGate = nullptr;
    std::atomic<float>* pModNoteOn = nullptr;  std::atomic<float>* pModNoteAmt = nullptr;
    std::atomic<float>* pModFbOn = nullptr;    std::atomic<float>* pModFbAmt = nullptr;
    std::atomic<float>* pModFineOn = nullptr;  std::atomic<float>* pModFineAmt = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombProcessor)
};

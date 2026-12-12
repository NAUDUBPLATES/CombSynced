#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "LfoCurve.h"
#include "SeqModel.h"
#include "Ior.h"
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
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

    // ---------- GLIDE (un knob, dos escalas segun SYNC) ----------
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

    // ---------- Interpolador (siempre al maximo: sinc ventaneado de hasta 32 puntos) ----------
    constexpr int minTaps = 4, maxTaps = 32, numSincTables = (maxTaps - minTaps) / 2 + 1;

    // ---------- Modulacion ----------
    constexpr int noteLimits[3] = { 3, 7, 9 };     // semitonos maximos respecto de la nota del knob NOTE
    constexpr float outputCompExp = 0.3f;          // compensacion de salida del feedback: K = (1 - g^2)^exp

    // rango de cada slot del LFO (para controles de la interfaz)
    inline void slotRange (int slot, float& lo, float& hi, float& step, float& def)
    {
        using namespace Seq;
        lo = 0.f; hi = 1.f; step = 1.f; def = 0.f;
        switch (slot)
        {
            case sRate:   hi = rateMax; step = 0.f; def = 40.f; break;
            case sSync:   def = 1.f; break;
            case sDepth:  lo = -100.f; hi = 100.f; step = 0.1f; break;
            case sShape:  hi = 5.f; break;
            case sPhase:  hi = 360.f; break;
            case sStereo: hi = 0.5f; step = 0.001f; break;
            case sR0Min:  lo = -9.f; hi = 9.f; def = -3.f; break;
            case sR0Max:  lo = -9.f; hi = 9.f; def = 3.f; break;
            case sR1Min: case sR2Min: hi = 100.f; step = 1.f; def = 0.f; break;
            case sR1Max: case sR2Max: hi = 100.f; step = 1.f; def = 100.f; break;
            case sR0On:   def = 1.f; break;
            case sNoteLimit: hi = 2.f; break;
            default: break;
        }
    }
}

class CombProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    enum LedState { ledOff = 0, ledRedBlink, ledIdle, ledActive };

    struct BarClip
    {
        bool valid = false;
        std::array<std::array<float, Seq::kNumSlots>, Seq::kLfos> val {};
        std::array<std::string, Seq::kLfos> curve;
    };

    CombProcessor();
    ~CombProcessor() override;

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

    // ---------- API para la interfaz (hilo de mensajes) ----------
    juce::RangedAudioParameter* baseParam (int lfo, int slot) const;
    float getLfoValue (int bar, int lfo, int slot) const;                 // valor efectivo en ese compas
    void  setLfoValue (int bar, int lfo, int slot, float v);              // sin gesto (para arrastres)
    void  setLfoValueGestured (int bar, int lfo, int slot, float v);      // con gesto (clics, pegado)
    void  beginSlotGesture (int bar, int lfo, int slot);
    void  endSlotGesture (int bar, int lfo, int slot);
    void  clearLfoOverride (int bar, int lfo, int flag);
    bool  isLfoOverridden (int bar, int lfo, int flag) const { return seq.isOverridden (bar, lfo, flag); }
    LfoCurve getCurve (int bar, int lfo) const;
    void  setCurve (int bar, int lfo, const LfoCurve& c);
    BarClip makeClip (int bar) const;
    void  pasteClip (int bar, const BarClip& c);
    void  publishSeq();
    void  applySeqChange();                                              // cambio de modo/compas: reconstruye curvas y publica                                                  // reconstruye la foto del secuenciador para el audio y la guarda en el estado

    Seq::Model seq;                                                      // solo se toca desde el hilo de mensajes
    juce::AudioProcessorValueTreeState apvts;

    // ---------- telemetria del audio hacia la interfaz ----------
    std::array<std::atomic<float>, Seq::kLfos> lfoUiPhase;               // posicion dentro del ciclo (-1 = inactivo)
    std::array<std::atomic<int>, Seq::kLfos> retrigLed, gateLed;
    std::atomic<float> uiModNote { 0.f }, uiModFb { 0.f }, uiModFine { 0.f };   // modulacion efectiva (semitonos, fraccion, cents)
    std::atomic<int>   uiPlayBar { 0 };
    std::atomic<int>   midiLedState { 0 };                               // 0 = sin MIDI real, 1 = MIDI presente, 2 = nota activa
    std::atomic<double> uiSongPos { 0.0 }, uiBpm { 120.0 }, uiStamp { 0.0 };
    std::atomic<int>   uiRunning { 0 };
    std::atomic<int>   iorFlash { 0 };                                   // contador de onsets detectados

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void handleAsyncUpdate() override { setLatencySamples (latencyWanted.load()); }
    void buildSincTables();
    float readDelay (const std::vector<float>& d, int ri, float fr, float delaySamples) const;
    void uploadCurve (int slotBar, int lfo, const LfoCurve& c);
    void rebuildCurvePool();
    void refreshCfg (int bar);
    float baseVal (int lfo, int slot) const;

    static constexpr int maxChannels = 2;
    static constexpr int sincPhases = 256;
    static constexpr int tableN = LfoCurve::tableSize;
    static constexpr int ringSize = 8;
    using Table = std::array<float, (size_t) tableN + 1>;

    // ---- delay del comb ----
    double sr = 44100.0;
    int bufSize = 0, bufMask = 0;
    std::array<std::vector<float>, maxChannels> line;
    std::array<int, maxChannels> writePos { 0, 0 };
    std::array<float, maxChannels> dcX { 0.f, 0.f }, dcY { 0.f, 0.f };
    std::array<std::vector<float>, CombDsp::numSincTables> sincTables;

    // ---- formas del LFO ----
    std::array<Table, 5> presetTables;
    struct CurveSlot { juce::SpinLock lock; Table t {}; std::atomic<uint32_t> ver { 1 }; };
    std::unique_ptr<CurveSlot[]> curvePool;                                // [bar * kLfos + lfo]
    std::array<Table, Seq::kLfos> work;                                    // copia local del lado de audio
    std::array<int, Seq::kLfos> workSlot { -1, -1, -1, -1 };
    std::array<uint32_t, Seq::kLfos> workVer { 0, 0, 0, 0 };

    // ---- foto del secuenciador (anillo: el audio lee el ultimo puntero publicado) ----
    std::array<Seq::Snapshot, ringSize> ring;
    int ringHead = 0;
    std::atomic<const Seq::Snapshot*> seqLatest { nullptr };

    // ---- estado de los cuatro motores LFO (independientes) ----
    struct Eng
    {
        float accPhase = 0.f;
        double anchorPos = 0.0;
        bool anchorValid = false;
        bool osActive = false;
        float osPhase = 0.f;
        int slewCount = 0;
        float slewFrom[2] = { 0.f, 0.f };
        float last[2] = { 0.f, 0.f };
        float freeHz = 1.f;                 // Free Rate suavizado
    };
    std::array<Eng, Seq::kLfos> eng;
    std::array<std::array<float, Seq::kNumSlots>, Seq::kLfos> cfg {}, cfgPrev {};
    std::array<int, Seq::kLfos> curveSlot { 0, 1, 2, 3 };
    int curBarCfg = -1;

    struct Sm { float v = 0.f; float next (float t, float c) { v += (t - v) * c; return v; } };
    std::array<Sm, Seq::kLfos> depthSm, stereoSm;
    std::array<Sm, 3> rOnSm, rMinSm, rMaxSm;
    float smCoef = 0.001f;

    // ---- MIDI / reloj ----
    float noteCur = 57.f;
    int   lastMidiNote = 57;
    bool  gotMidiNote = false;
    std::array<bool, 128> held {};
    int  heldCount = 0;
    bool midiRealSeen = false;
    int  greenTail = 0;
    double songPos = 0.0;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> fineSm, fbSm, polSm;

    // ---- IOR ----
    IorDetector ior;
    struct Pending { int countdown = 0; int back = 0; };
    std::array<Pending, 8> pending;
    int numPending = 0;
    std::array<std::vector<float>, maxChannels> lookBuf;
    int lookW = 0, curLook = 0;
    std::atomic<int> latencyWanted { 0 };

    std::array<std::array<std::atomic<float>*, Seq::kNumSlots>, Seq::kLfos> pSlot {};
    std::atomic<float>* pNote = nullptr;     std::atomic<float>* pFine = nullptr;
    std::atomic<float>* pGlide = nullptr;    std::atomic<float>* pGlideSync = nullptr;
    std::atomic<float>* pFbAmt = nullptr;    std::atomic<float>* pFbPol = nullptr;
    std::atomic<float>* pMidi = nullptr;     std::atomic<float>* pIorModel = nullptr;
    std::atomic<float>* pIorLook = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombProcessor)
};

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    constexpr float kMinNote = 12.f;          // C0  (~16.35 Hz -> ~61 ms)
    constexpr float kMaxNote = 120.f;
    constexpr float kMaxLoopGain = 0.998f;    // 100% de feedback = ganancia de lazo 0.998 (maxima estable)
    constexpr int   kTable = LfoCurve::tableSize;
    constexpr int   kLfos = Seq::kLfos;

    juce::String noteName (float v)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = juce::roundToInt (v);
        const int oct = (int) std::floor ((float) n / 12.f) - 1;
        return juce::String (names[((n % 12) + 12) % 12]) + juce::String (oct);
    }

    inline float noteToHz (float n) { return 440.f * std::exp2 ((n - 69.f) / 12.f); }
    inline float lerpf (float a, float b, float t) { return a + (b - a) * t; }

    inline float shapeAt (const std::array<float, (size_t) kTable + 1>& t, float p)
    {
        const float pos = p * (float) kTable;
        const int i = juce::jmin (kTable - 1, (int) pos);
        const float f = pos - (float) i;
        return t[(size_t) i] + f * (t[(size_t) i + 1] - t[(size_t) i]);
    }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout CombProcessor::createLayout()
{
    using namespace juce;
    using P = AudioParameterFloat;
    using A = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout l;

    auto signedPct = [] (float v, int)
    {
        const int p = roundToInt (v);
        return String (p > 0 ? "+" : "") + String (p) + "%";
    };

    // ---- COMB ----
    l.add (std::make_unique<P> (ParameterID { "note", 1 }, "Note",
        NormalisableRange<float> (kMinNote, 108.f, 1.f), 57.f,
        A().withStringFromValueFunction ([] (float v, int) { return noteName (v); })));

    l.add (std::make_unique<P> (ParameterID { "fbamt", 1 }, "Feedback",
        NormalisableRange<float> (0.f, 100.f, 0.1f), 70.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + "%"; })));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "fbpol", 1 }, "Feedback Polarity",
        StringArray { "Negative", "Positive" }, 1));

    l.add (std::make_unique<P> (ParameterID { "fine", 1 }, "Fine",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ct"; })));

    l.add (std::make_unique<P> (ParameterID { "glide", 1 }, "Glide",
        NormalisableRange<float> (0.f, CombDsp::rateMax, 0.f), 20.f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "glidesync", 1 }, "Glide Sync", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "midi", 1 }, "MIDI Track", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "ledsim", 1 }, "MIDI LED Simulation", true));

    // ---- IOR (motor compartido): modelo y lookahead de prueba ----
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "iormodel", 1 }, "IOR Model",
        StringArray { "A", "B", "C" }, 2));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "iorlook", 1 }, "IOR Lookahead",
        StringArray { "0 ms", "1 ms", "2 ms", "5 ms" }, 0));

    // ---- cuatro LFO independientes ----
    static const char* lfoNames[kLfos] = { "Master", "Note", "Feedback", "Fine" };
    for (int lfo = 0; lfo < kLfos; ++lfo)
    {
        const String pre = "l" + String (lfo) + "_";
        const String nm = String ("LFO ") + lfoNames[lfo] + " ";

        l.add (std::make_unique<P> (ParameterID { pre + "rate", 1 }, nm + "Rate",
            NormalisableRange<float> (0.f, CombDsp::rateMax, 0.f), 40.f));
        l.add (std::make_unique<AudioParameterBool> (ParameterID { pre + "sync", 1 }, nm + "Sync", true));
        l.add (std::make_unique<P> (ParameterID { pre + "depth", 1 }, nm + "Depth",
            NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f, A().withStringFromValueFunction (signedPct)));
        l.add (std::make_unique<AudioParameterChoice> (ParameterID { pre + "shape", 1 }, nm + "Shape",
            StringArray { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Custom" }, 0));
        l.add (std::make_unique<P> (ParameterID { pre + "phase", 1 }, nm + "Phase",
            NormalisableRange<float> (0.f, 360.f, 1.f), 0.f,
            A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " deg"; })));
        l.add (std::make_unique<P> (ParameterID { pre + "stereo", 1 }, nm + "Stereo Phase",
            NormalisableRange<float> (0.f, 0.5f, 0.001f), 0.f,
            A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 360.f)) + " deg"; })));
        l.add (std::make_unique<AudioParameterBool> (ParameterID { pre + "retrig", 1 }, nm + "Retrig (MIDI)", false));
        l.add (std::make_unique<AudioParameterBool> (ParameterID { pre + "gate", 1 }, nm + "Gate (One-Shot)", false));
        l.add (std::make_unique<AudioParameterBool> (ParameterID { pre + "ior", 1 }, nm + "IOR", false));

        if (lfo == 0)
        {
            static const char* dest[3] = { "Note", "Feedback", "Fine" };
            for (int r = 0; r < 3; ++r)
            {
                const String rid = pre + "r" + String (r);
                const String rn = String ("Route ") + dest[r] + " ";
                l.add (std::make_unique<AudioParameterBool> (ParameterID { rid + "on", 1 }, rn + "On", r == 0));
                if (r == 0)
                {
                    l.add (std::make_unique<P> (ParameterID { rid + "min", 1 }, rn + "Min",
                        NormalisableRange<float> (-9.f, 9.f, 1.f), -3.f,
                        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " st"; })));
                    l.add (std::make_unique<P> (ParameterID { rid + "max", 1 }, rn + "Max",
                        NormalisableRange<float> (-9.f, 9.f, 1.f), 3.f,
                        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " st"; })));
                }
                else
                {
                    l.add (std::make_unique<P> (ParameterID { rid + "min", 1 }, rn + "Min",
                        NormalisableRange<float> (0.f, 100.f, 1.f), 0.f));
                    l.add (std::make_unique<P> (ParameterID { rid + "max", 1 }, rn + "Max",
                        NormalisableRange<float> (0.f, 100.f, 1.f), 100.f));
                }
            }
            l.add (std::make_unique<AudioParameterChoice> (ParameterID { pre + "nlim", 1 }, "Note Range Limit",
                StringArray { "3 st", "7 st", "9 st" }, 0));
        }
    }
    return l;
}

//==============================================================================
CombProcessor::CombProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    for (auto& a : lfoUiPhase) a.store (-1.f);
    for (auto& a : retrigLed) a.store (0);
    for (auto& a : gateLed) a.store (0);

    pNote = apvts.getRawParameterValue ("note");        pFine = apvts.getRawParameterValue ("fine");
    pGlide = apvts.getRawParameterValue ("glide");      pGlideSync = apvts.getRawParameterValue ("glidesync");
    pFbAmt = apvts.getRawParameterValue ("fbamt");      pFbPol = apvts.getRawParameterValue ("fbpol");
    pMidi = apvts.getRawParameterValue ("midi");
    pIorModel = apvts.getRawParameterValue ("iormodel"); pIorLook = apvts.getRawParameterValue ("iorlook");

    for (int l = 0; l < kLfos; ++l)
        for (int s = 0; s < Seq::kNumSlots; ++s)
            if (Seq::slotUsedBy (l, s))
                pSlot[(size_t) l][(size_t) s] = apvts.getRawParameterValue ("l" + juce::String (l) + "_" + Seq::slotId (s));

    for (int s = 0; s < 5; ++s)
        for (int k = 0; k <= kTable; ++k)
            presetTables[(size_t) s][(size_t) k] = LfoCurve::presetValue (s, (float) k / (float) kTable);

    curvePool.reset (new CurveSlot[(size_t) (Seq::kMaxBars * kLfos)]);
    rebuildCurvePool();
    for (auto& w : work) w = presetTables[0];

    seq.build (ring[0]);
    seqLatest.store (&ring[0]);
    apvts.state.setProperty ("seq", juce::String (seq.toString()), nullptr);

    setLatencySamples (0);
}

CombProcessor::~CombProcessor() { cancelPendingUpdate(); }

bool CombProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == l.getMainInputChannelSet();
}

//==============================================================================
// API de la interfaz
juce::RangedAudioParameter* CombProcessor::baseParam (int lfo, int slot) const
{
    if (! Seq::slotUsedBy (lfo, slot)) return nullptr;
    return apvts.getParameter ("l" + juce::String (lfo) + "_" + Seq::slotId (slot));
}

float CombProcessor::baseVal (int lfo, int slot) const
{
    if (auto* p = pSlot[(size_t) lfo][(size_t) slot]) return p->load();
    float lo, hi, st, def;
    CombDsp::slotRange (slot, lo, hi, st, def);
    return def;
}

float CombProcessor::getLfoValue (int bar, int lfo, int slot) const
{
    const int src = seq.srcBar (bar, lfo, slot);
    return src == 0 ? baseVal (lfo, slot) : seq.bars[(size_t) src].val[(size_t) lfo][(size_t) slot];
}

void CombProcessor::setLfoValue (int bar, int lfo, int slot, float v)
{
    if (! Seq::slotUsedBy (lfo, slot)) return;
    if (! seq.setOverride (bar, lfo, slot, v))                      // destino = configuracion base (parametro del host)
        if (auto* p = baseParam (lfo, slot)) p->setValueNotifyingHost (p->convertTo0to1 (v));
    publishSeq();
}

void CombProcessor::setLfoValueGestured (int bar, int lfo, int slot, float v)
{
    beginSlotGesture (bar, lfo, slot);
    setLfoValue (bar, lfo, slot, v);
    endSlotGesture (bar, lfo, slot);
}

void CombProcessor::beginSlotGesture (int bar, int lfo, int slot)
{
    if (seq.canonical (bar) == 0) if (auto* p = baseParam (lfo, slot)) p->beginChangeGesture();
}

void CombProcessor::endSlotGesture (int bar, int lfo, int slot)
{
    if (seq.canonical (bar) == 0) if (auto* p = baseParam (lfo, slot)) p->endChangeGesture();
}

void CombProcessor::clearLfoOverride (int bar, int lfo, int flag)
{
    seq.clearOverride (bar, lfo, flag);
    publishSeq();
}

LfoCurve CombProcessor::getCurve (int bar, int lfo) const
{
    LfoCurve c;
    const auto s = seq.getCurve (bar, lfo);
    if (s.empty() || ! c.fromString (juce::String (s))) c = LfoCurve();
    return c;
}

void CombProcessor::setCurve (int bar, int lfo, const LfoCurve& c)
{
    seq.setCurve (bar, lfo, c.toString().toStdString());
    uploadCurve (seq.canonical (bar), lfo, c);
    publishSeq();
}

CombProcessor::BarClip CombProcessor::makeClip (int bar) const
{
    BarClip c;
    c.valid = true;
    for (int l = 0; l < kLfos; ++l)
    {
        for (int s = 0; s < Seq::kNumSlots; ++s)
            c.val[(size_t) l][(size_t) s] = getLfoValue (bar, l, s);
        c.curve[(size_t) l] = seq.getCurve (bar, l);
    }
    return c;
}

void CombProcessor::pasteClip (int bar, const BarClip& c)
{
    if (! c.valid) return;
    for (int l = 0; l < kLfos; ++l)
    {
        for (int s = 0; s < Seq::kNumSlots; ++s)
            if (Seq::slotUsedBy (l, s))
                setLfoValueGestured (bar, l, s, c.val[(size_t) l][(size_t) s]);
        LfoCurve cv;
        if (c.curve[(size_t) l].empty() || ! cv.fromString (juce::String (c.curve[(size_t) l]))) cv = LfoCurve();
        setCurve (bar, l, cv);
    }
}

void CombProcessor::publishSeq()
{
    ringHead = (ringHead + 1) % ringSize;
    seq.build (ring[(size_t) ringHead]);
    seqLatest.store (&ring[(size_t) ringHead], std::memory_order_release);
    apvts.state.setProperty ("seq", juce::String (seq.toString()), nullptr);
}

void CombProcessor::applySeqChange()
{
    rebuildCurvePool();
    publishSeq();
}

void CombProcessor::uploadCurve (int slotBar, int lfo, const LfoCurve& c)
{
    auto& cs = curvePool[(size_t) (slotBar * kLfos + lfo)];
    {
        const juce::SpinLock::ScopedLockType lock (cs.lock);
        c.fillTable (cs.t.data());
    }
    cs.ver.fetch_add (1);
}

void CombProcessor::rebuildCurvePool()
{
    for (int b = 0; b < Seq::kMaxBars; ++b)
        for (int l = 0; l < kLfos; ++l)
        {
            const bool used = b == 0 || seq.bars[(size_t) b].ovr[(size_t) l][Seq::kCurveFlag];
            if (! used) continue;
            LfoCurve c;
            const auto& s = seq.bars[(size_t) b].curve[(size_t) l];
            if (s.empty() || ! c.fromString (juce::String (s))) c = LfoCurve();
            uploadCurve (b, l, c);
        }
}

//==============================================================================
// Kernels sinc ventaneados (Blackman) de 4 a 32 puntos, normalizados para que su ganancia de magnitud
// maxima (en todas las frecuencias y fases) no supere 1.0: el interpolador nunca amplifica dentro del lazo.
void CombProcessor::buildSincTables()
{
    const double pi = juce::MathConstants<double>::pi;

    static double cosT[49][CombDsp::maxTaps], sinT[49][CombDsp::maxTaps];
    for (int fi = 0; fi <= 48; ++fi)
        for (int k = 0; k < CombDsp::maxTaps; ++k)
        {
            cosT[fi][k] = std::cos (pi * fi / 48.0 * k);
            sinT[fi][k] = std::sin (pi * fi / 48.0 * k);
        }

    for (int idx = 0; idx < CombDsp::numSincTables; ++idx)
    {
        const int N = CombDsp::minTaps + 2 * idx;
        const int h = N / 2;
        auto& t = sincTables[(size_t) idx];
        t.assign ((size_t) ((sincPhases + 1) * N), 0.f);

        std::array<double, CombDsp::maxTaps> c {};
        for (int ph = 0; ph <= sincPhases; ++ph)
        {
            const double p = (double) ph / (double) sincPhases;
            double sum = 0.0;
            for (int k = 0; k < N; ++k)
            {
                const double x = (double) (k - (h - 1)) - p;
                const double s = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (pi * x) / (pi * x);
                const double w = std::abs (x) >= (double) h ? 0.0
                                 : 0.42 + 0.5 * std::cos (pi * x / h) + 0.08 * std::cos (2.0 * pi * x / h);
                c[(size_t) k] = s * w;
                sum += c[(size_t) k];
            }
            for (int k = 0; k < N; ++k)
                t[(size_t) (ph * N + k)] = (float) (c[(size_t) k] / sum);
        }

        double maxGain = 0.0;
        for (int ph = 0; ph <= sincPhases; ph += 4)
            for (int fi = 0; fi <= 48; ++fi)
            {
                double re = 0.0, im = 0.0;
                for (int k = 0; k < N; ++k)
                {
                    const double cf = (double) t[(size_t) (ph * N + k)];
                    re += cf * cosT[fi][k];
                    im -= cf * sinT[fi][k];
                }
                maxGain = juce::jmax (maxGain, std::hypot (re, im));
            }
        if (maxGain > 1.0)
            for (auto& v : t) v = (float) ((double) v / maxGain);
    }
}

// Lectura fraccionaria con sinc ventaneado (maxima calidad fija). Con delays muy cortos (notas agudas)
// el kernel solo puede usar muestras ya escritas, asi que se reduce la cantidad de puntos; no agrega latencia.
float CombProcessor::readDelay (const std::vector<float>& d, int ri, float fr, float D) const
{
    int N = juce::jmin (CombDsp::maxTaps, 2 * ((int) std::floor (D) - 1));
    N = juce::jlimit (CombDsp::minTaps, CombDsp::maxTaps, N);

    const auto& tab = sincTables[(size_t) ((N - CombDsp::minTaps) / 2)];
    const float pos = fr * (float) sincPhases;
    const int ph = juce::jmin (sincPhases - 1, (int) pos);
    const float f2 = pos - (float) ph;

    const float* r0 = tab.data() + (size_t) (ph * N);
    const float* r1 = r0 + N;
    const int first = ri - (N / 2 - 1);

    float acc = 0.f;
    for (int k = 0; k < N; ++k)
        acc += d[(size_t) ((first + k) & bufMask)] * (r0[k] + f2 * (r1[k] - r0[k]));
    return acc;
}

//==============================================================================
void CombProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    bufSize = juce::nextPowerOfTwo ((int) (sr * 0.1) + 8);
    bufMask = bufSize - 1;
    for (auto& d : line) d.assign ((size_t) bufSize, 0.f);
    for (auto& d : lookBuf) d.assign ((size_t) juce::nextPowerOfTwo ((int) (sr * 0.008) + 8), 0.f);
    writePos.fill (0);
    dcX.fill (0.f);
    dcY.fill (0.f);
    lookW = 0;
    curLook = 0;
    latencyWanted.store (0);
    numPending = 0;
    buildSincTables();

    ior.prepare (sr);

    noteCur = pNote->load();
    gotMidiNote = false;
    held.fill (false);
    heldCount = 0;
    midiRealSeen = false;
    greenTail = 0;
    songPos = 0.0;
    curBarCfg = -1;

    for (auto& e : eng) { e = Eng(); e.freeHz = 1.f; }
    for (auto& s : depthSm) s.v = 0.f;
    for (auto& s : stereoSm) s.v = 0.f;
    for (int r = 0; r < 3; ++r) { rOnSm[(size_t) r].v = 0.f; rMinSm[(size_t) r].v = 0.f; rMaxSm[(size_t) r].v = 0.f; }
    workSlot.fill (-1);

    smCoef = 1.f - std::exp (-1.f / (0.015f * (float) sr));

    fineSm.reset (sr, 0.02);   fineSm.setCurrentAndTargetValue (pFine->load());
    fbSm.reset (sr, 0.03);     fbSm.setCurrentAndTargetValue (pFbAmt->load() * 0.01f);       // 30 ms: sin clicks
    polSm.reset (sr, 0.03);    polSm.setCurrentAndTargetValue (pFbPol->load() > 0.5f ? 1.f : -1.f);

    for (auto& a : lfoUiPhase) a.store (-1.f);
    for (auto& a : retrigLed) a.store (0);
    for (auto& a : gateLed) a.store (0);
    midiLedState.store (0);
}

void CombProcessor::refreshCfg (int bar)
{
    const Seq::Snapshot* snap = seqLatest.load (std::memory_order_acquire);
    bar = juce::jlimit (0, Seq::kMaxBars - 1, bar);
    for (int l = 0; l < kLfos; ++l)
    {
        for (int s = 0; s < Seq::kNumSlots; ++s)
        {
            const int src = snap->src[(size_t) bar][(size_t) l][(size_t) s];
            cfg[(size_t) l][(size_t) s] = src == 0 ? baseVal (l, s) : snap->val[(size_t) src][(size_t) l][(size_t) s];
        }
        curveSlot[(size_t) l] = (int) snap->src[(size_t) bar][(size_t) l][(size_t) Seq::kCurveFlag] * kLfos + l;
    }
}

//==============================================================================
void CombProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (buffer.getNumChannels(), maxChannels);
    const int n = buffer.getNumSamples();
    for (int c = numCh; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);
    if (numCh == 0) return;

    const float fsr = (float) sr;
    const int slewN = juce::jmax (8, (int) (0.0007 * sr));          // micro-rampa de 0.7 ms solo en el instante del reinicio

    // ---------- MIDI: eventos con su posicion dentro del bloque ----------
    struct Ev { int pos; int note; int kind; };                     // kind: 0 = Note Off, 1 = Note On, 2 = All Notes Off
    std::array<Ev, 256> evs;
    int numEv = 0;

    auto applyHeld = [this] (const Ev& e)
    {
        if (e.kind == 1)      { if (! held[(size_t) e.note]) { held[(size_t) e.note] = true; ++heldCount; } }
        else if (e.kind == 0) { if (held[(size_t) e.note])   { held[(size_t) e.note] = false; --heldCount; } }
        else                  { held.fill (false); heldCount = 0; }
    };

    for (const auto metadata : midi)
    {
        const auto m = metadata.getMessage();
        int kind = -1, note = 0;

        // "MIDI real": cualquier mensaje de canal o sistema excepto reloj, start/stop/continue y active sensing
        const bool housekeeping = m.isMidiClock() || m.isMidiStart() || m.isMidiContinue() || m.isMidiStop()
                                  || m.isActiveSense() || m.isSongPositionPointer();
        if (! housekeeping) midiRealSeen = true;

        if (m.isNoteOn())       { kind = 1; note = juce::jlimit (0, 127, m.getNoteNumber()); }
        else if (m.isNoteOff()) { kind = 0; note = juce::jlimit (0, 127, m.getNoteNumber()); }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { kind = 2; }
        if (kind < 0) continue;

        const Ev e { juce::jlimit (0, juce::jmax (0, n - 1), metadata.samplePosition), note, kind };
        if (numEv < (int) evs.size()) evs[(size_t) numEv++] = e;
        else applyHeld (e);
    }

    // ---------- Transporte ----------
    double bpm = 120.0, ppq = 0.0;
    bool playing = false, havePpq = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            playing = pos->getIsPlaying();
            if (auto p = pos->getPpqPosition()) { ppq = *p; havePpq = true; }
        }
    bpm = juce::jlimit (20.0, 999.0, bpm);
    const double dppq = bpm / 60.0 / sr;

    // Con el transporte en marcha la posicion musical SIEMPRE sale del PPQ del host; detenido, el reloj
    // interno sigue con el BPM actual y se vuelve a anclar al host al reproducir.
    if (playing && havePpq) songPos = ppq;

    // ---------- Secuenciador por compases ----------
    const Seq::Snapshot* snap = seqLatest.load (std::memory_order_acquire);
    const double bpb = (double) juce::jmax (1, snap->beatsPerBar);
    const int loopBars = juce::jmax (1, snap->loopBars);
    auto wrapBar = [loopBars] (long long b) { long long r = b % loopBars; if (r < 0) r += loopBars; return (int) r; };
    long long barAbs = (long long) std::floor (songPos / bpb);
    int curBar = wrapBar (barAbs);
    double nextBarPos = (double) (barAbs + 1) * bpb;

    // ---------- Configuracion efectiva de los cuatro LFO ----------
    struct Lc { bool sync, gate, retrig, ior; int shape; float phase; double beats; float syncHz, freeT; const Table* tab; };
    std::array<Lc, kLfos> lc {};
    float depthT[kLfos] {}, stereoT[kLfos] {}, onT[3] {}, minT[3] {}, maxT[3] {};
    int noteLimit = 3;

    auto applyCfg = [&]
    {
        for (int l = 0; l < kLfos; ++l)
        {
            const auto& c = cfg[(size_t) l];
            auto& q = lc[(size_t) l];
            q.sync = c[Seq::sSync] > 0.5f;
            q.gate = c[Seq::sGate] > 0.5f;
            q.ior = c[Seq::sIor] > 0.5f;
            q.retrig = c[Seq::sRetrig] > 0.5f && ! q.ior;           // RETRIG MIDI e IOR son excluyentes
            q.shape = juce::jlimit (0, 5, (int) c[Seq::sShape]);
            q.phase = c[Seq::sPhase];
            q.beats = CombDsp::syncBeats (CombDsp::syncIndex (c[Seq::sRate]));
            q.syncHz = (float) (bpm / 60.0 / q.beats);
            q.freeT = CombDsp::freeRateHz (c[Seq::sRate]);
            q.tab = q.shape < 5 ? &presetTables[(size_t) q.shape] : &work[(size_t) l];
            depthT[l] = c[Seq::sDepth] * 0.01f;
            stereoT[l] = c[Seq::sStereo];
        }
        const auto& m = cfg[0];
        noteLimit = CombDsp::noteLimits[juce::jlimit (0, 2, (int) m[Seq::sNoteLimit])];
        for (int r = 0; r < 3; ++r)
        {
            onT[r] = m[(size_t) (Seq::sR0On + 3 * r)] > 0.5f ? 1.f : 0.f;
            minT[r] = m[(size_t) (Seq::sR0On + 3 * r + 1)];
            maxT[r] = m[(size_t) (Seq::sR0On + 3 * r + 2)];
        }
    };

    auto refreshTables = [&]
    {
        for (int l = 0; l < kLfos; ++l)
        {
            const int slot = curveSlot[(size_t) l];
            auto& cs = curvePool[(size_t) slot];
            const uint32_t v = cs.ver.load();
            if (slot != workSlot[(size_t) l] || v != workVer[(size_t) l])
            {
                const juce::SpinLock::ScopedTryLockType lk (cs.lock);          // sin bloquear: si esta ocupado, se reintenta
                if (lk.isLocked())
                {
                    work[(size_t) l] = cs.t;
                    workSlot[(size_t) l] = slot;
                    workVer[(size_t) l] = cs.ver.load();
                }
            }
        }
    };

    refreshCfg (curBar);
    refreshTables();
    applyCfg();
    if (curBarCfg >= 0 && curBarCfg != curBar)
        for (int l = 0; l < kLfos; ++l)
            if (cfg[(size_t) l] != cfgPrev[(size_t) l]) { eng[(size_t) l].slewCount = slewN; eng[(size_t) l].slewFrom[0] = eng[(size_t) l].last[0]; eng[(size_t) l].slewFrom[1] = eng[(size_t) l].last[1]; }
    curBarCfg = curBar;
    cfgPrev = cfg;

    // ---------- Parametros del comb ----------
    const bool  midiTrack = pMidi->load() > 0.5f;
    const float noteParam = pNote->load();
    const float glideV = pGlide->load();
    const float glideSec = pGlideSync->load() > 0.5f
                               ? (float) (CombDsp::glideBeats (CombDsp::glideIndex (glideV)) * 60.0 / bpm)
                               : CombDsp::glideMs (glideV) * 0.001f;
    const float glideCoef = glideSec <= 0.0005f ? 1.f : 1.f - std::exp (-1.f / (glideSec * fsr * 0.33f));

    fineSm.setTargetValue (pFine->load());
    fbSm.setTargetValue (pFbAmt->load() * 0.01f);
    polSm.setTargetValue (pFbPol->load() > 0.5f ? 1.f : -1.f);

    // ---------- IOR: lookahead (latencia) y modelo ----------
    bool iorAny = false;
    for (const auto& q : lc) iorAny = iorAny || q.ior;
    static const float lookMs[4] = { 0.f, 1.f, 2.f, 5.f };
    const int lookTarget = iorAny ? (int) (lookMs[juce::jlimit (0, 3, (int) pIorLook->load())] * 0.001f * fsr) : 0;
    if (lookTarget != curLook)
    {
        curLook = lookTarget;
        latencyWanted.store (curLook);
        triggerAsyncUpdate();
    }
    const int lookMask = (int) lookBuf[0].size() - 1;
    ior.setModel ((int) pIorModel->load());

    const float fMin = noteToHz (kMinNote), fMax = noteToHz (kMaxNote);
    int evIdx = 0;
    float uiNote = 0.f, uiFb = 0.f, uiFine = 0.f;

    // reinicio de un LFO: fase a 0 (retroactiva 'back' muestras), one-shot si GATE, con micro-rampa anti-click
    auto trigger = [&] (int l, int back)
    {
        auto& e = eng[(size_t) l];
        const auto& q = lc[(size_t) l];
        e.slewCount = slewN;
        e.slewFrom[0] = e.last[0];
        e.slewFrom[1] = e.last[1];
        const float hz = q.sync ? q.syncHz : e.freeHz;
        if (q.gate) { e.osActive = true; e.osPhase = juce::jmin (0.999f, (float) back * hz / fsr); }
        if (q.retrig || q.ior)
        {
            float p = (float) back * e.freeHz / fsr;
            e.accPhase = p - std::floor (p);
            e.anchorPos = songPos - (double) back * dppq;
            e.anchorValid = true;
        }
    };
    auto fireIor = [&] (int back) { for (int l = 0; l < kLfos; ++l) if (lc[(size_t) l].ior) trigger (l, back); };

    for (int i = 0; i < n; ++i)
    {
        // ---- cambio de compas exactamente en el limite musical ----
        if (songPos >= nextBarPos - 1.0e-9)
        {
            ++barAbs;
            nextBarPos += bpb;
            const int nb = wrapBar (barAbs);
            if (nb != curBar)
            {
                curBar = nb;
                cfgPrev = cfg;
                refreshCfg (curBar);
                refreshTables();
                applyCfg();
                for (int l = 0; l < kLfos; ++l)
                    if (cfg[(size_t) l] != cfgPrev[(size_t) l])
                    {
                        auto& e = eng[(size_t) l];
                        e.slewCount = slewN; e.slewFrom[0] = e.last[0]; e.slewFrom[1] = e.last[1];
                    }
                curBarCfg = curBar;
            }
        }

        // ---- eventos MIDI con precision de muestra ----
        while (evIdx < numEv && evs[(size_t) evIdx].pos <= i)
        {
            const auto& e = evs[(size_t) evIdx++];
            applyHeld (e);
            if (e.kind == 0 && heldCount == 0) greenTail = (int) (0.12 * sr);
            if (e.kind == 1)
            {
                lastMidiNote = e.note;
                gotMidiNote = true;
                for (int l = 0; l < kLfos; ++l)
                    if (! lc[(size_t) l].ior && (lc[(size_t) l].retrig || lc[(size_t) l].gate)) trigger (l, 0);
            }
        }

        // ---- entrada (con lookahead opcional) y detector IOR compartido ----
        float* d0 = buffer.getWritePointer (0);
        float* d1 = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
        const float inL = d0[i], inR = d1 != nullptr ? d1[i] : inL;

        int back = 0;
        if (ior.process (0.5f * (inL + inR), back))
        {
            iorFlash.fetch_add (1, std::memory_order_relaxed);
            if (iorAny)
            {
                const int delay = curLook - back;                    // el audio sale 'curLook' muestras despues de entrar
                if (delay <= 0) fireIor (-delay);
                else if (numPending < (int) pending.size()) pending[(size_t) numPending++] = { delay, 0 };
            }
        }
        for (int p = 0; p < numPending;)
        {
            if (--pending[(size_t) p].countdown <= 0) { fireIor (0); pending[(size_t) p] = pending[(size_t) --numPending]; }
            else ++p;
        }

        float xL = inL, xR = inR;
        if (curLook > 0)
        {
            lookBuf[0][(size_t) (lookW & lookMask)] = inL;
            lookBuf[1][(size_t) (lookW & lookMask)] = inR;
            xL = lookBuf[0][(size_t) ((lookW - curLook) & lookMask)];
            xR = lookBuf[1][(size_t) ((lookW - curLook) & lookMask)];
            ++lookW;
        }

        // ---- cuatro motores LFO independientes ----
        float L[kLfos][2];
        for (int l = 0; l < kLfos; ++l)
        {
            auto& e = eng[(size_t) l];
            const auto& q = lc[(size_t) l];
            e.freeHz += (q.freeT - e.freeHz) * smCoef;
            const float lfoHz = q.sync ? q.syncHz : e.freeHz;
            const float stereo = stereoSm[(size_t) l].next (stereoT[l], smCoef);

            float mainPhase;
            if (q.sync)
            {
                double qq = (songPos - ((q.retrig || q.ior) && e.anchorValid ? e.anchorPos : 0.0)) / q.beats;
                qq -= std::floor (qq);
                mainPhase = (float) qq;
                e.accPhase = mainPhase;                              // al pasar a Free Rate continua desde aqui
            }
            else mainPhase = e.accPhase;

            const float phOff = q.phase / 360.f;
            const auto& tb = *q.tab;
            for (int ch = 0; ch < 2; ++ch)
            {
                float v = 0.f;
                if (q.gate)
                {
                    if (e.osActive)
                        v = shapeAt (tb, e.osPhase) - (tb[0] + (tb[(size_t) kTable] - tb[0]) * e.osPhase);   // empieza y termina en 0
                }
                else
                {
                    float ph = mainPhase + phOff + (ch == 1 ? stereo : 0.f);
                    ph -= std::floor (ph);
                    v = shapeAt (tb, ph);
                }
                if (e.slewCount > 0) v += (e.slewFrom[ch] - v) * ((float) e.slewCount / (float) slewN);
                L[l][ch] = v;
                e.last[ch] = v;
            }
            if (e.slewCount > 0) --e.slewCount;

            float ph0 = mainPhase + phOff;
            ph0 -= std::floor (ph0);
            if (i == n - 1) lfoUiPhase[(size_t) l].store (q.gate ? (e.osActive ? e.osPhase : -1.f) : ph0);

            if (! q.sync) { e.accPhase += e.freeHz / fsr; e.accPhase -= std::floor (e.accPhase); }
            if (e.osActive)
            {
                e.osPhase += lfoHz / fsr;
                if (e.osPhase >= 1.f) { e.osActive = false; e.osPhase = 1.f; }   // fin del ciclo unico: espera otro disparo
            }
        }

        // ---- parametros suavizados ----
        float d[kLfos];
        for (int l = 0; l < kLfos; ++l) d[l] = depthSm[(size_t) l].next (depthT[l], smCoef);
        float rOn[3], rMn[3], rMx[3];
        for (int r = 0; r < 3; ++r)
        {
            rOn[r] = rOnSm[(size_t) r].next (onT[r], smCoef);
            rMn[r] = rMinSm[(size_t) r].next (minT[r], smCoef);
            rMx[r] = rMaxSm[(size_t) r].next (maxT[r], smCoef);
        }
        const float fine = fineSm.getNextValue();
        const float fbBase = fbSm.getNextValue();
        const float pol = polSm.getNextValue();

        const float target = (midiTrack && gotMidiNote ? (float) lastMidiNote : noteParam);
        noteCur += (target - noteCur) * glideCoef;
        noteCur = juce::jlimit (kMinNote, kMaxNote, noteCur);

        const float amt0 = std::abs (d[0]);
        const float lim = (float) noteLimit;

        for (int ch = 0; ch < numCh; ++ch)
        {
            // MASTER: cada destino se mueve dentro de su rango [min, max]; DEPTH negativo invierte la polaridad de la modulacion
            const float L0 = L[0][ch];
            const float t01 = ((d[0] < 0.f ? -L0 : L0) + 1.f) * 0.5f;
            const float stMin = juce::jlimit (-lim, lim, rMn[0]), stMax = juce::jlimit (-lim, lim, rMx[0]);
            float noteOff = rOn[0] * amt0 * lerpf (stMin, stMax, t01);
            float fbOff   = rOn[1] * amt0 * ((lerpf (rMn[1], rMx[1], t01) - 50.f) / 50.f);
            float fineOff = rOn[2] * amt0 * ((lerpf (rMn[2], rMx[2], t01) - 50.f) / 50.f) * 100.f;

            // LFO dedicados: destino fijo, se suman de forma determinista (en el dominio natural de cada parametro)
            noteOff += d[1] * L[1][ch] * lim;
            fbOff   += d[2] * L[2][ch];
            fineOff += d[3] * L[3][ch] * 100.f;

            const float noteTot = juce::jlimit (-12.f, 12.f, noteOff);                       // semitonos
            const float fineTot = juce::jlimit (-100.f, 100.f, fine + fineOff);              // cents
            const float inten = juce::jlimit (0.f, 1.f, fbBase + fbOff);                     // intensidad de feedback 0..1

            const float baseSemi = noteCur + fineTot * 0.01f + noteTot;
            const float freq = juce::jlimit (fMin, fMax, noteToHz (baseSemi));
            const float D = juce::jlimit (3.f, (float) (bufSize - 8), fsr / freq);
            const float g = pol * inten * kMaxLoopGain;                                      // el signo es la polaridad (selector)

            if (ch == 0 && i == n - 1) { uiNote = noteTot; uiFb = inten - fbBase; uiFine = fineTot - fine; }

            auto& dl = line[(size_t) ch];
            int& w = writePos[(size_t) ch];

            const float rp = (float) w - D;
            const int   ri = (int) std::floor (rp);
            const float fr = rp - (float) ri;
            const float del = readDelay (dl, ri, fr, D);

            const float x = ch == 0 ? xL : xR;

            // g > 0 conserva la polaridad; g < 0 la invierte 180 grados DENTRO del lazo, antes de volver al delay.
            // Sin saturacion, sin limitador, sin atenuar la entrada.
            float y = x + g * del;

            // guarda anti-runaway: solo ante valores no finitos o absurdos (> +80 dBFS); nunca en uso normal
            if (! std::isfinite (y) || std::abs (y) > 1.0e4f)
            {
                std::fill (dl.begin(), dl.end(), 0.f);
                dcX[(size_t) ch] = dcY[(size_t) ch] = 0.f;
                y = x;
            }

            // bloqueo de DC (~10 Hz) solo dentro del lazo: con feedback 0% la salida es bit a bit la entrada
            const float hp = y - dcX[(size_t) ch] + 0.9985f * dcY[(size_t) ch];
            dcX[(size_t) ch] = y;
            dcY[(size_t) ch] = hp;
            dl[(size_t) (w & bufMask)] = hp;
            w = (w + 1) & bufMask;

            // compensacion de nivel de salida (lineal, no comprime): K = (1 - g^2)^0.3. Con g = 0 es exactamente 1.
            const float K = std::pow (1.f - g * g, CombDsp::outputCompExp);
            buffer.getWritePointer (ch)[i] = y * K;                // 100% wet
        }

        songPos += dppq;
    }

    greenTail = juce::jmax (0, greenTail - n);

    // ---------- telemetria hacia la interfaz ----------
    uiModNote.store (uiNote);
    uiModFb.store (uiFb);
    uiModFine.store (uiFine);
    uiPlayBar.store (curBar);
    uiSongPos.store (songPos);
    uiBpm.store (bpm);
    uiStamp.store (juce::Time::getMillisecondCounterHiRes());
    uiRunning.store (playing ? 1 : 0);
    midiLedState.store (! midiRealSeen ? 0 : ((heldCount > 0 || greenTail > 0) ? 2 : 1));

    for (int l = 0; l < kLfos; ++l)
    {
        const auto& q = lc[(size_t) l];
        retrigLed[(size_t) l].store (! q.retrig ? ledOff : (! midiRealSeen ? ledRedBlink : (heldCount > 0 ? ledActive : ledIdle)));
        gateLed[(size_t) l].store (! q.gate ? ledOff : (! midiRealSeen && ! q.ior ? ledRedBlink : (eng[(size_t) l].osActive ? ledActive : ledIdle)));
    }
}

//==============================================================================
juce::AudioProcessorEditor* CombProcessor::createEditor()
{
    return new CombEditor (*this);
}

void CombProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    apvts.state.setProperty ("seq", juce::String (seq.toString()), nullptr);
    auto state = apvts.copyState();
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void CombProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            Seq::Model m;
            if (m.fromString (apvts.state.getProperty ("seq").toString().toStdString())) seq = m;
            rebuildCurvePool();
            publishSeq();
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CombProcessor(); }

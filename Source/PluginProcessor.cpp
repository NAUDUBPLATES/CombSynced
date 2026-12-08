#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    constexpr float kMinNote = 12.f;          // C0  (~16.35 Hz -> ~61 ms)
    constexpr float kMaxNote = 120.f;
    constexpr float kMaxLoopGain = 0.998f;    // +-100% del knob = +-0.998 de ganancia real del lazo (maxima estable)
    constexpr int   kTable = LfoCurve::tableSize;

    juce::String noteName (float v)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = juce::roundToInt (v);
        const int oct = (int) std::floor ((float) n / 12.f) - 1;
        return juce::String (names[((n % 12) + 12) % 12]) + juce::String (oct);
    }

    inline float noteToHz (float n) { return 440.f * std::exp2 ((n - 69.f) / 12.f); }

    inline float shapeAt (const std::array<float, (size_t) kTable + 1>& t, float p)
    {
        const float pos = p * (float) kTable;
        const int i = juce::jmin (kTable - 1, (int) pos);
        const float f = pos - (float) i;
        return t[(size_t) i] + f * (t[(size_t) i + 1] - t[(size_t) i]);
    }
}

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

    l.add (std::make_unique<P> (ParameterID { "feedback", 1 }, "Feedback",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 70.f,
        A().withStringFromValueFunction (signedPct)));

    l.add (std::make_unique<P> (ParameterID { "fine", 1 }, "Fine",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ct"; })));

    // Glide: un solo knob, la escala (ms libres o subdivision del BPM) la define glidesync
    l.add (std::make_unique<P> (ParameterID { "glide", 1 }, "Glide",
        NormalisableRange<float> (0.f, CombDsp::rateMax, 0.f), 20.f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "glidesync", 1 }, "Glide Sync", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "midi", 1 }, "MIDI Track", false));

    // ---- LFO ----
    l.add (std::make_unique<P> (ParameterID { "rate", 1 }, "LFO Rate",
        NormalisableRange<float> (0.f, CombDsp::rateMax, 0.f), 40.f));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "sync", 1 }, "LFO Sync", true));

    l.add (std::make_unique<P> (ParameterID { "depth", 1 }, "LFO Depth",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f,
        A().withStringFromValueFunction (signedPct)));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "unit", 1 }, "LFO Depth Unit",
        StringArray { "Semitones", "Hz" }, 0));

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "shape", 1 }, "LFO Shape",
        StringArray { "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Custom" }, 0));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "cycles", 1 }, "LFO Cycles", 1, 8, 1));

    l.add (std::make_unique<P> (ParameterID { "stereo", 1 }, "LFO Stereo Phase",
        NormalisableRange<float> (0.f, 0.5f, 0.001f), 0.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 360.f)) + " deg"; })));

    l.add (std::make_unique<AudioParameterBool> (ParameterID { "retrig", 1 }, "LFO Retrig", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "gate", 1 }, "LFO Gate (One-Shot)", false));

    // ---- Modulation routing: una sola fuente LFO, tres destinos independientes ----
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "modnoteon", 1 }, "Mod Note On", true));
    l.add (std::make_unique<P> (ParameterID { "modnoteamt", 1 }, "Mod Note Amount",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 100.f, A().withStringFromValueFunction (signedPct)));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "modfbon", 1 }, "Mod Feedback On", false));
    l.add (std::make_unique<P> (ParameterID { "modfbamt", 1 }, "Mod Feedback Amount",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 100.f, A().withStringFromValueFunction (signedPct)));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "modfineon", 1 }, "Mod Fine On", false));
    l.add (std::make_unique<P> (ParameterID { "modfineamt", 1 }, "Mod Fine Amount",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 100.f, A().withStringFromValueFunction (signedPct)));

    return l;
}

CombProcessor::CombProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pNote = apvts.getRawParameterValue ("note");         pFine = apvts.getRawParameterValue ("fine");
    pGlide = apvts.getRawParameterValue ("glide");       pGlideSync = apvts.getRawParameterValue ("glidesync");
    pFb = apvts.getRawParameterValue ("feedback");       pMidi = apvts.getRawParameterValue ("midi");
    pRate = apvts.getRawParameterValue ("rate");         pSync = apvts.getRawParameterValue ("sync");
    pDepth = apvts.getRawParameterValue ("depth");       pUnit = apvts.getRawParameterValue ("unit");
    pShape = apvts.getRawParameterValue ("shape");       pCycles = apvts.getRawParameterValue ("cycles");
    pStereo = apvts.getRawParameterValue ("stereo");     pRetrig = apvts.getRawParameterValue ("retrig");
    pGate = apvts.getRawParameterValue ("gate");
    pModNoteOn = apvts.getRawParameterValue ("modnoteon");   pModNoteAmt = apvts.getRawParameterValue ("modnoteamt");
    pModFbOn = apvts.getRawParameterValue ("modfbon");       pModFbAmt = apvts.getRawParameterValue ("modfbamt");
    pModFineOn = apvts.getRawParameterValue ("modfineon");   pModFineAmt = apvts.getRawParameterValue ("modfineamt");

    // tablas de las formas tradicionales
    for (int s = 0; s < 5; ++s)
        for (int k = 0; k <= kTable; ++k)
            shapeTables[(size_t) s][(size_t) k] = LfoCurve::presetValue (s, (float) k / (float) kTable);

    LfoCurve def;                                   // curva personalizada inicial (sinusoide editable)
    def.fillTable (pendingCustom.data());
    shapeTables[5] = pendingCustom;
    apvts.state.setProperty ("customCurve", def.toString(), nullptr);

    setLatencySamples (0);   // el interpolador solo lee muestras pasadas: no agrega latencia
}

void CombProcessor::setCustomCurve (const LfoCurve& curve)
{
    Table tmp;
    curve.fillTable (tmp.data());
    {
        const juce::SpinLock::ScopedLockType lock (tableLock);
        pendingCustom = tmp;
    }
    customDirty.store (true);
    apvts.state.setProperty ("customCurve", curve.toString(), nullptr);
}

juce::String CombProcessor::getCustomCurveString() const
{
    return apvts.state.getProperty ("customCurve", LfoCurve().toString()).toString();
}

bool CombProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == l.getMainInputChannelSet();
}

// Kernels sinc ventaneados (Blackman): para cada cantidad de puntos N (4..32) y cada fase fraccionaria
// (256 pasos + 1), N coeficientes. Luego cada tabla se normaliza para que su ganancia de magnitud
// maxima (en todas las frecuencias y fases) no supere 1.0: asi el lazo de feedback nunca puede
// amplificar por culpa del interpolador. Se calcula una sola vez, fuera del audio thread.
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

// Lectura fraccionaria con sinc ventaneado (calidad maxima, equivalente al 200%).
// El kernel solo puede usar muestras ya escritas: con delays muy cortos (notas agudas) se reduce
// la cantidad de puntos a lo que cabe antes del cabezal de escritura (no agrega latencia).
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

void CombProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    bufSize = juce::nextPowerOfTwo ((int) (sr * 0.1) + 8);
    bufMask = bufSize - 1;
    for (auto& d : line) d.assign ((size_t) bufSize, 0.f);
    writePos.fill (0);
    dcX.fill (0.f);
    dcY.fill (0.f);
    buildSincTables();

    noteCur = pNote->load();
    gotMidiNote = false;
    held.fill (false);
    heldCount = 0;
    midiSeen = false;
    songPos = 0.0;
    anchorPos = 0.0;
    accPhase = 0.f;
    osActive = false;
    osPhase = 0.f;

    const double ramp = 0.02;
    fineSm.reset (sr, ramp);     fineSm.setCurrentAndTargetValue (pFine->load());
    depthSm.reset (sr, ramp);    depthSm.setCurrentAndTargetValue (pDepth->load() * 0.01f);
    stereoSm.reset (sr, ramp);   stereoSm.setCurrentAndTargetValue (pStereo->load());
    amtNoteSm.reset (sr, ramp);  amtNoteSm.setCurrentAndTargetValue (pModNoteOn->load() > 0.5f ? pModNoteAmt->load() * 0.01f : 0.f);
    amtFbSm.reset (sr, ramp);    amtFbSm.setCurrentAndTargetValue (pModFbOn->load() > 0.5f ? pModFbAmt->load() * 0.01f : 0.f);
    amtFineSm.reset (sr, ramp);  amtFineSm.setCurrentAndTargetValue (pModFineOn->load() > 0.5f ? pModFineAmt->load() * 0.01f : 0.f);

    // el feedback se suaviza mas (30 ms): cruzar por 0% o invertir polaridad no genera clicks
    fbSm.reset (sr, 0.03);
    fbSm.setCurrentAndTargetValue (pFb->load() * 0.01f);

    lfoHzSm.reset (sr, ramp);
    lfoHzSm.setCurrentAndTargetValue (CombDsp::freeRateHz (pRate->load()));

    ledState.store (ledOff);
    gateLedState.store (ledOff);
    lfoUiPhase.store (-1.f);
}

void CombProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (buffer.getNumChannels(), maxChannels);
    const int n = buffer.getNumSamples();
    for (int c = numCh; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);

    // forma personalizada nueva desde la interfaz (sin bloquear el audio: si el lock esta ocupado, queda para el proximo bloque)
    if (customDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType lock (tableLock);
        if (lock.isLocked())
        {
            shapeTables[5] = pendingCustom;
            customDirty.store (false);
        }
    }

    // ---------- MIDI: eventos con su posicion dentro del bloque ----------
    struct Ev { int pos; int note; int kind; };          // kind: 0 = Note Off, 1 = Note On, 2 = All Notes Off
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

        if (m.isNoteOn())       { kind = 1; note = juce::jlimit (0, 127, m.getNoteNumber()); }
        else if (m.isNoteOff()) { kind = 0; note = juce::jlimit (0, 127, m.getNoteNumber()); }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { kind = 2; }

        midiSeen = true;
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
    const double dppq = bpm / 60.0 / sr;                  // negras por muestra

    // Con el transporte en marcha, la posicion musical SIEMPRE se toma del host (PPQ).
    // Detenido, el reloj interno sigue avanzando con el BPM actual y se re-ancla al volver a reproducir.
    if (playing && havePpq) songPos = ppq;

    // ---------- Parametros del bloque ----------
    const bool  syncOn    = pSync->load() > 0.5f;
    const bool  retrig    = pRetrig->load() > 0.5f;
    const bool  gateOn    = pGate->load() > 0.5f;
    const bool  midiTrack = pMidi->load() > 0.5f;
    const bool  hzMode    = pUnit->load() > 0.5f;
    const int   shapeIdx  = juce::jlimit (0, 5, (int) pShape->load());
    const int   cycles    = juce::jlimit (1, 8, (int) pCycles->load());
    const float noteParam = pNote->load();
    const float rateV     = pRate->load();
    const double beats    = CombDsp::syncBeats (CombDsp::syncIndex (rateV));
    const float syncHz    = (float) (bpm / 60.0 / beats);
    const auto& tab       = shapeTables[(size_t) shapeIdx];

    if (! gateOn) osActive = false;

    lfoHzSm.setTargetValue (CombDsp::freeRateHz (rateV));

    // Glide: libre (ms) o sincronizado al BPM del proyecto (duracion de la subdivision elegida)
    const float glideV = pGlide->load();
    const float glideSec = pGlideSync->load() > 0.5f
                               ? (float) (CombDsp::glideBeats (CombDsp::glideIndex (glideV)) * 60.0 / bpm)
                               : CombDsp::glideMs (glideV) * 0.001f;
    const float glideCoef = glideSec <= 0.0005f ? 1.f
                                                : 1.f - std::exp (-1.f / (glideSec * (float) sr * 0.33f));

    fineSm.setTargetValue (pFine->load());
    depthSm.setTargetValue (pDepth->load() * 0.01f);
    fbSm.setTargetValue (pFb->load() * 0.01f);
    stereoSm.setTargetValue (pStereo->load());
    amtNoteSm.setTargetValue (pModNoteOn->load() > 0.5f ? pModNoteAmt->load() * 0.01f : 0.f);
    amtFbSm.setTargetValue (pModFbOn->load() > 0.5f ? pModFbAmt->load() * 0.01f : 0.f);
    amtFineSm.setTargetValue (pModFineOn->load() > 0.5f ? pModFineAmt->load() * 0.01f : 0.f);

    const float fsr = (float) sr;
    const float maxD = (float) (bufSize - 8);
    const float fMin = noteToHz (kMinNote), fMax = noteToHz (kMaxNote);
    int evIdx = 0;
    float uiPhaseLocal = -1.f;

    for (int i = 0; i < n; ++i)
    {
        // Eventos MIDI con precision de muestra
        while (evIdx < numEv && evs[(size_t) evIdx].pos <= i)
        {
            const auto& e = evs[(size_t) evIdx++];
            applyHeld (e);

            if (e.kind == 1)
            {
                lastMidiNote = e.note;
                gotMidiNote = true;

                if (gateOn) { osActive = true; osPhase = 0.f; }               // GATE: dispara un ciclo unico desde 0
                if (retrig) { accPhase = 0.f; anchorPos = songPos; }          // RETRIG: reinicia la fase del LFO continuo
            }
        }

        const float fine   = fineSm.getNextValue();
        const float depth  = depthSm.getNextValue();
        const float fbBase = fbSm.getNextValue();
        const float stereo = stereoSm.getNextValue();
        const float aNote  = amtNoteSm.getNextValue();
        const float aFb    = amtFbSm.getNextValue();
        const float aFine  = amtFineSm.getNextValue();
        const float freeHz = lfoHzSm.getNextValue();
        const float lfoHz  = syncOn ? syncHz : freeHz;

        const float target = (midiTrack && gotMidiNote ? (float) lastMidiNote : noteParam);
        noteCur += (target - noteCur) * glideCoef;
        noteCur = juce::jlimit (kMinNote, kMaxNote, noteCur);

        // Fase del LFO continuo. SYNC: derivada de la posicion musical (se recalcula sola al cambiar
        // RATE, BPM o transporte). Free: acumulador independiente del tempo.
        float mainPhase;
        if (syncOn)
        {
            double q = (songPos - (retrig ? anchorPos : 0.0)) / beats;
            q -= std::floor (q);
            mainPhase = (float) q;
            accPhase = mainPhase;                  // al pasar a Free Rate continua desde donde estaba
        }
        else
        {
            mainPhase = accPhase;
        }

        for (int ch = 0; ch < numCh; ++ch)
        {
            float lfo = 0.f, uiPc = -1.f;

            if (gateOn)
            {
                if (osActive)
                {
                    float pc = osPhase * (float) cycles;
                    pc -= std::floor (pc);
                    // la recta entre el valor inicial y final se resta: el ciclo empieza y termina exactamente en 0
                    lfo = shapeAt (tab, pc) - (tab[0] + (tab[(size_t) kTable] - tab[0]) * osPhase);
                    uiPc = pc;
                }
            }
            else
            {
                float ph = mainPhase + (ch == 1 ? stereo : 0.f);
                ph -= std::floor (ph);
                float pc = ph * (float) cycles;
                pc -= std::floor (pc);
                lfo = shapeAt (tab, pc);
                uiPc = pc;
            }
            if (ch == 0) uiPhaseLocal = uiPc;

            // Una unica fuente LFO, tres destinos con cantidad y polaridad propias
            const float dm = depth * lfo;           // DEPTH bipolar: invierte solo la modulacion

            const float baseSemi = noteCur + fine * 0.01f;
            float freq;
            if (hzMode) freq = noteToHz (baseSemi) + dm * (aNote * CombDsp::depthNoteHz + aFine * CombDsp::depthFineHz);
            else        freq = noteToHz (baseSemi + dm * (aNote * CombDsp::depthNoteSemis + aFine * CombDsp::depthFineSemis));
            freq = juce::jlimit (fMin, fMax, freq);

            const float D = juce::jlimit (3.f, maxD, fsr / freq);
            const float g = juce::jlimit (-1.f, 1.f, fbBase + dm * aFb) * kMaxLoopGain;

            auto& d = line[(size_t) ch];
            int& w = writePos[(size_t) ch];

            const float rp = (float) w - D;
            const int   ri = (int) std::floor (rp);
            const float fr = rp - (float) ri;
            const float del = readDelay (d, ri, fr, D);

            float* data = buffer.getWritePointer (ch);
            const float x = data[i];

            // g > 0 conserva la polaridad; g < 0 la invierte 180 grados dentro del lazo, antes de volver al delay.
            // Sin saturacion, sin limitador y sin atenuar la entrada: la salida es la senal del comb al 100% wet.
            float y = x + g * del;

            // Guarda anti-runaway: solo actua ante valores no finitos o absurdos (> +80 dBFS); nunca en uso normal
            if (! std::isfinite (y) || std::abs (y) > 1.0e4f)
            {
                std::fill (d.begin(), d.end(), 0.f);
                dcX[(size_t) ch] = dcY[(size_t) ch] = 0.f;
                y = x;
            }

            // El bloqueo de DC (~10 Hz) vive solo dentro del lazo: con feedback 0% la salida es bit a bit la entrada
            const float hp = y - dcX[(size_t) ch] + 0.9985f * dcY[(size_t) ch];
            dcX[(size_t) ch] = y;
            dcY[(size_t) ch] = hp;

            d[(size_t) (w & bufMask)] = hp;
            w = (w + 1) & bufMask;

            data[i] = y;
        }

        songPos += dppq;
        if (! syncOn)
        {
            accPhase += freeHz / fsr;
            accPhase -= std::floor (accPhase);
        }

        if (osActive)
        {
            osPhase += lfoHz / fsr;
            if (osPhase >= 1.f) { osActive = false; osPhase = 1.f; }   // fin del ciclo unico: vuelve a 0 y espera otro Note On
        }
    }

    lfoUiPhase.store (uiPhaseLocal);

    // ---------- LEDs ----------
    int st = ledOff;
    if (retrig)
        st = ! midiSeen ? ledRedBlink : (heldCount > 0 ? ledActive : ledIdle);   // verde = nota mantenida
    ledState.store (st);

    int gst = ledOff;
    if (gateOn)
        gst = ! midiSeen ? ledRedBlink : (osActive ? ledActive : ledIdle);       // verde = ciclo one-shot en curso
    gateLedState.store (gst);
}

juce::AudioProcessorEditor* CombProcessor::createEditor()
{
    return new CombEditor (*this);
}

void CombProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, dest);
}

void CombProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (juce::ValueTree::fromXml (*xml));

            LfoCurve c;
            if (c.fromString (apvts.state.getProperty ("customCurve").toString()))
                setCustomCurve (c);
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CombProcessor(); }

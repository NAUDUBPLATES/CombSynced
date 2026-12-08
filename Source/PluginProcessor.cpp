#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

namespace
{
    constexpr float kMinNote = 12.f;          // C0  (~16.35 Hz -> ~61 ms)
    constexpr float kMaxNote = 120.f;
    constexpr float kMaxLoopGain = 0.985f;    // +-100% del knob = +-0.985 de ganancia real del lazo

    juce::String noteName (float v)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = juce::roundToInt (v);
        const int oct = (int) std::floor ((float) n / 12.f) - 1;
        return juce::String (names[((n % 12) + 12) % 12]) + juce::String (oct);
    }

    inline float hermite (float xm1, float x0, float x1, float x2, float t)
    {
        const float c1 = 0.5f * (x1 - xm1);
        const float c2 = xm1 - 2.5f * x0 + 2.f * x1 - 0.5f * x2;
        const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    inline float noteToHz (float n) { return 440.f * std::exp2 ((n - 69.f) / 12.f); }

    // Lineal hasta 0.95 y luego curva suave que nunca pasa de 1.0: sin clipping duro
    inline float softLimit (float x)
    {
        constexpr float T = 0.95f;
        const float a = std::abs (x);
        if (a <= T) return x;
        return std::copysign (T + (1.f - T) * std::tanh ((a - T) / (1.f - T)), x);
    }

    // Ambas formas arrancan en 0 y suben, asi RETRIG empieza el ciclo desde el centro
    inline float lfoWave (float p, bool triangle)
    {
        if (! triangle) return std::sin (juce::MathConstants<float>::twoPi * p);
        if (p < 0.25f) return 4.f * p;
        if (p < 0.75f) return 2.f - 4.f * p;
        return 4.f * p - 4.f;
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout CombProcessor::createLayout()
{
    using namespace juce;
    using P = AudioParameterFloat;
    using A = AudioParameterFloatAttributes;
    AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<P> (ParameterID { "note", 1 }, "Note",
        NormalisableRange<float> (kMinNote, 108.f, 1.f), 57.f,
        A().withStringFromValueFunction ([] (float v, int) { return noteName (v); })));

    l.add (std::make_unique<P> (ParameterID { "fine", 1 }, "Fine",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " ct"; })));

    l.add (std::make_unique<P> (ParameterID { "glide", 1 }, "Glide",
        NormalisableRange<float> (0.f, 2000.f, 1.f, 0.4f), 60.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " ms"; })));

    // Feedback bipolar: -100% .. 0% .. +100%
    l.add (std::make_unique<P> (ParameterID { "feedback", 1 }, "Feedback",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 70.f,
        A().withStringFromValueFunction ([] (float v, int)
        {
            const int p = roundToInt (v);
            return String (p > 0 ? "+" : "") + String (p) + "%";
        })));

    l.add (std::make_unique<P> (ParameterID { "mix", 1 }, "Mix",
        NormalisableRange<float> (0.f, 1.f, 0.001f), 0.5f,
        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.f)) + "%"; })));

    l.add (std::make_unique<P> (ParameterID { "depth", 1 }, "LFO Depth",
        NormalisableRange<float> (0.f, 12.f, 1.f), 0.f,
        A().withStringFromValueFunction ([] (float v, int) { return "+/-" + String (roundToInt (v)) + " st"; })));

    // Un solo knob para ambos modos: la escala la define SYNC
    l.add (std::make_unique<P> (ParameterID { "rate", 1 }, "LFO Rate",
        NormalisableRange<float> (0.f, CombDsp::rateMax, 0.f), 40.f));

    l.add (std::make_unique<AudioParameterBool> (ParameterID { "sync", 1 }, "LFO Sync", true));

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "shape", 1 }, "LFO Shape",
        StringArray { "Sine", "Triangle" }, 0));

    l.add (std::make_unique<P> (ParameterID { "stereo", 1 }, "LFO Stereo Phase",
        NormalisableRange<float> (0.f, 0.5f, 0.001f), 0.f,
        A().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 360.f)) + " deg"; })));

    l.add (std::make_unique<AudioParameterBool> (ParameterID { "retrig", 1 }, "LFO Retrig", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "gate", 1 }, "LFO Gate", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "midi", 1 }, "MIDI Track", false));

    // Calidad de interpolacion: cambia el algoritmo real del motor (ver CombDsp en el header).
    // No automatizable: es un ajuste de motor, no un control de interpretacion.
    l.add (std::make_unique<P> (ParameterID { "quality", 1 }, "Interp Quality",
        NormalisableRange<float> (75.f, 200.f, 1.f), 100.f,
        A().withAutomatable (false)
           .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + "%"; })));

    return l;
}

CombProcessor::CombProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pNote    = apvts.getRawParameterValue ("note");
    pFine    = apvts.getRawParameterValue ("fine");
    pGlide   = apvts.getRawParameterValue ("glide");
    pFb      = apvts.getRawParameterValue ("feedback");
    pMix     = apvts.getRawParameterValue ("mix");
    pDepth   = apvts.getRawParameterValue ("depth");
    pRate    = apvts.getRawParameterValue ("rate");
    pSync    = apvts.getRawParameterValue ("sync");
    pShape   = apvts.getRawParameterValue ("shape");
    pStereo  = apvts.getRawParameterValue ("stereo");
    pRetrig  = apvts.getRawParameterValue ("retrig");
    pGate    = apvts.getRawParameterValue ("gate");
    pMidi    = apvts.getRawParameterValue ("midi");
    pQuality = apvts.getRawParameterValue ("quality");

    setLatencySamples (0);   // el interpolador solo lee muestras pasadas: no agrega latencia
}

bool CombProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == l.getMainInputChannelSet();
}

// Kernels sinc ventaneados (Blackman). Para cada cantidad de puntos N (4..32) y cada fase fraccionaria
// (256 pasos + 1), N coeficientes normalizados a suma 1. Se calcula una sola vez, fuera del audio thread.
void CombProcessor::buildSincTables()
{
    const double pi = juce::MathConstants<double>::pi;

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
                const double x = (double) (k - (h - 1)) - p;      // distancia de la muestra k al punto leido
                const double s = std::abs (x) < 1.0e-9 ? 1.0 : std::sin (pi * x) / (pi * x);
                const double w = std::abs (x) >= (double) h ? 0.0
                                 : 0.42 + 0.5 * std::cos (pi * x / h) + 0.08 * std::cos (2.0 * pi * x / h);
                c[(size_t) k] = s * w;
                sum += c[(size_t) k];
            }

            for (int k = 0; k < N; ++k)
                t[(size_t) (ph * N + k)] = (float) (c[(size_t) k] / sum);
        }
    }
}

// Lectura fraccionaria del delay. 'quality' (75..200) elige el algoritmo, ver CombDsp en el header.
float CombProcessor::readDelay (const std::vector<float>& d, int ri, float fr, float D, float q) const
{
    const int m = bufMask;

    if (q <= 100.f)
    {
        const float x0 = d[(size_t) (ri & m)];
        const float x1 = d[(size_t) ((ri + 1) & m)];
        const float lin = x0 + fr * (x1 - x0);
        if (q <= 75.f) return lin;

        const float herm = hermite (d[(size_t) ((ri - 1) & m)], x0, x1, d[(size_t) ((ri + 2) & m)], fr);
        return lin + ((q - 75.f) * 0.04f) * (herm - lin);      // 75% -> lineal puro, 100% -> Hermite puro
    }

    // sinc: el kernel solo puede usar muestras ya escritas, asi que con delays muy cortos
    // (notas agudas) se limita la cantidad de puntos a lo que cabe antes del cabezal de escritura
    int N = CombDsp::sincTaps (juce::roundToInt (q));
    N = juce::jmin (N, 2 * ((int) std::floor (D) - 1));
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
        acc += d[(size_t) ((first + k) & m)] * (r0[k] + f2 * (r1[k] - r0[k]));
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
    lfoPhase = 0.f;
    gotMidiNote = false;
    held.fill (false);
    heldCount = 0;
    midiSeen = false;
    wasPlaying = false;
    lastPpqEnd = 0.0;

    const double ramp = 0.02;
    fineSm.reset (sr, ramp);   fineSm.setCurrentAndTargetValue (pFine->load());
    depthSm.reset (sr, ramp);  depthSm.setCurrentAndTargetValue (pDepth->load());
    mixSm.reset (sr, ramp);    mixSm.setCurrentAndTargetValue (pMix->load());
    stereoSm.reset (sr, ramp); stereoSm.setCurrentAndTargetValue (pStereo->load());

    // el feedback se suaviza mas (30 ms) para que cruzar por 0% o invertir polaridad no haga clicks
    fbSm.reset (sr, 0.03);
    fbSm.setCurrentAndTargetValue (pFb->load() * 0.01f * kMaxLoopGain);

    // la modulacion entra y sale con una rampa de 5 ms al abrir o cerrar GATE
    gateSm.reset (sr, 0.005);
    gateSm.setCurrentAndTargetValue (pGate->load() > 0.5f ? 0.f : 1.f);

    const float rate = pRate->load();
    const float hz0 = pSync->load() > 0.5f ? (float) (120.0 / 60.0 / CombDsp::syncBeats (CombDsp::syncIndex (rate)))
                                           : CombDsp::freeRateHz (rate);
    lfoHzSm.reset (sr, ramp);
    lfoHzSm.setCurrentAndTargetValue (hz0);

    ledState.store (ledOff);
    gateLedState.store (ledOff);
}

void CombProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (buffer.getNumChannels(), maxChannels);
    const int n = buffer.getNumSamples();
    for (int c = numCh; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);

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
        else applyHeld (e);                               // desborde (muy raro): se aplica sin posicion exacta
    }

    // ---------- Transporte (BPM / posicion) ----------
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

    // ---------- Parametros del bloque ----------
    const bool  syncOn    = pSync->load() > 0.5f;
    const bool  retrig    = pRetrig->load() > 0.5f;
    const bool  gateOn    = pGate->load() > 0.5f;
    const bool  midiTrack = pMidi->load() > 0.5f;
    const bool  triangle  = pShape->load() > 0.5f;
    const float noteParam = pNote->load();
    const float rateV     = pRate->load();
    const float quality   = pQuality->load();
    const double beats    = CombDsp::syncBeats (CombDsp::syncIndex (rateV));

    lfoHzSm.setTargetValue (syncOn ? (float) (bpm / 60.0 / beats) : CombDsp::freeRateHz (rateV));

    // SYNC: si el host reproduce y no hay RETRIG ni GATE, el LFO se alinea a la grilla del proyecto
    if (syncOn && ! retrig && ! gateOn && playing && havePpq)
    {
        if (! wasPlaying || std::abs (ppq - lastPpqEnd) > 0.02)
        {
            double ph = std::fmod (ppq / beats, 1.0);
            if (ph < 0.0) ph += 1.0;
            lfoPhase = (float) ph;
        }
    }
    wasPlaying = playing;
    lastPpqEnd = ppq + (double) n * bpm / 60.0 / sr;

    const float glideSec = pGlide->load() * 0.001f;
    const float glideCoef = glideSec <= 0.0005f ? 1.f
                                                : 1.f - std::exp (-1.f / (glideSec * (float) sr * 0.33f));

    fineSm.setTargetValue (pFine->load());
    depthSm.setTargetValue (pDepth->load());
    fbSm.setTargetValue (pFb->load() * 0.01f * kMaxLoopGain);
    mixSm.setTargetValue (pMix->load());
    stereoSm.setTargetValue (pStereo->load());

    const float fsr = (float) sr;
    const float maxD = (float) (bufSize - 8);
    int evIdx = 0;

    for (int i = 0; i < n; ++i)
    {
        // Eventos MIDI con precision de muestra
        while (evIdx < numEv && evs[(size_t) evIdx].pos <= i)
        {
            const auto& e = evs[(size_t) evIdx++];
            const int heldBefore = heldCount;
            applyHeld (e);

            if (e.kind == 1)
            {
                lastMidiNote = e.note;
                gotMidiNote = true;

                if (retrig)
                    lfoPhase = 0.f;                                    // RETRIG: cada Note On reinicia la fase
                else if (gateOn && heldBefore == 0 && syncOn && playing && havePpq)
                {
                    // GATE sin RETRIG y con SYNC: al abrirse, el LFO arranca alineado a la grilla del proyecto
                    double ph = std::fmod ((ppq + (double) i * bpm / 60.0 / sr) / beats, 1.0);
                    if (ph < 0.0) ph += 1.0;
                    lfoPhase = (float) ph;
                }
            }
        }

        // GATE: con GATE activado el LFO solo corre mientras haya al menos una nota activa
        const bool gateOpen = ! gateOn || heldCount > 0;
        gateSm.setTargetValue (gateOpen ? 1.f : 0.f);
        const float gateGain = gateSm.getNextValue();

        const float fine   = fineSm.getNextValue();
        const float depth  = depthSm.getNextValue();
        const float g      = fbSm.getNextValue();        // -0.985 .. +0.985 (el signo es la polaridad)
        const float mix    = mixSm.getNextValue();
        const float stereo = stereoSm.getNextValue();
        const float lfoHz  = lfoHzSm.getNextValue();

        const float target = (midiTrack && gotMidiNote ? (float) lastMidiNote : noteParam) + fine * 0.01f;
        noteCur += (target - noteCur) * glideCoef;
        noteCur = juce::jlimit (kMinNote, kMaxNote, noteCur);

        // compensacion de entrada: ganancia de potencia constante para senales de banda ancha
        const float k = std::sqrt (1.f - g * g);

        for (int ch = 0; ch < numCh; ++ch)
        {
            float ph = lfoPhase + (ch == 1 ? stereo : 0.f);
            ph -= std::floor (ph);
            const float lfo = lfoWave (ph, triangle) * gateGain;

            const float noteEff = juce::jlimit (kMinNote, kMaxNote, noteCur + depth * lfo);
            const float D = juce::jlimit (3.f, maxD, fsr / noteToHz (noteEff));

            auto& d = line[(size_t) ch];
            int& w = writePos[(size_t) ch];

            const float rp = (float) w - D;
            const int   ri = (int) std::floor (rp);
            const float fr = rp - (float) ri;
            const float del = readDelay (d, ri, fr, D, quality);

            float* data = buffer.getWritePointer (ch);
            const float x = data[i];

            // g > 0 conserva la polaridad; g < 0 la invierte 180 grados dentro del lazo, antes de volver al delay
            const float y = k * x + g * del;

            // bloqueo de DC (~10 Hz) y limitador suave dentro del lazo (nunca supera 1.0)
            const float hp = y - dcX[(size_t) ch] + 0.9985f * dcY[(size_t) ch];
            dcX[(size_t) ch] = y;
            dcY[(size_t) ch] = hp;
            const float wet = softLimit (hp);

            d[(size_t) (w & bufMask)] = wet;
            w = (w + 1) & bufMask;

            data[i] = x * (1.f - mix) + wet * mix;
        }

        if (gateOpen)                                    // con la compuerta cerrada la fase queda congelada
        {
            lfoPhase += lfoHz / fsr;
            lfoPhase -= std::floor (lfoPhase);
        }
    }

    // ---------- LEDs ----------
    int st = ledOff;
    if (retrig)
        st = ! midiSeen ? ledRedBlink : (heldCount > 0 ? ledActive : ledIdle);
    ledState.store (st);

    int gst = ledOff;
    if (gateOn)
        gst = ! midiSeen ? ledRedBlink : (heldCount > 0 ? ledActive : ledIdle);   // verde = LFO corriendo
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
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CombProcessor(); }

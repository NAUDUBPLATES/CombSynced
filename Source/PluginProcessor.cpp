#include "PluginProcessor.h"
#include <cmath>

namespace
{
    constexpr float kMinNote = 12.f;    // C0  (~16.35 Hz  -> ~61 ms)
    constexpr float kMaxNote = 120.f;   // C9
    constexpr float kRatios[] = { 0.125f, 0.25f, 0.5f, 1.f, 2.f, 3.f, 4.f };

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
}

juce::AudioProcessorValueTreeState::ParameterLayout CombProcessor::createLayout()
{
    using namespace juce;
    using P = AudioParameterFloat;
    AudioProcessorValueTreeState::ParameterLayout l;

    l.add (std::make_unique<P> (ParameterID { "note", 1 }, "Note",
        NormalisableRange<float> (kMinNote, 108.f, 1.f), 57.f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return noteName (v); })));

    l.add (std::make_unique<P> (ParameterID { "fine", 1 }, "Fine (cents)",
        NormalisableRange<float> (-100.f, 100.f, 0.1f), 0.f));

    l.add (std::make_unique<P> (ParameterID { "glide", 1 }, "Glide (ms)",
        NormalisableRange<float> (0.f, 2000.f, 1.f, 0.4f), 60.f));

    l.add (std::make_unique<P> (ParameterID { "fb", 1 }, "Feedback",
        NormalisableRange<float> (-0.95f, 0.95f, 0.001f), 0.7f));

    l.add (std::make_unique<P> (ParameterID { "mix", 1 }, "Mix",
        NormalisableRange<float> (0.f, 1.f, 0.001f), 0.5f));

    // Intensidad del LFO en semitonos enteros (por notas). Para continuo: bajar el step a 0.01f.
    l.add (std::make_unique<P> (ParameterID { "depth", 1 }, "LFO Depth (st)",
        NormalisableRange<float> (0.f, 12.f, 1.f), 0.f));

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "ratio", 1 }, "LFO Ratio",
        StringArray { "1/8x", "1/4x", "1/2x", "1x", "2x", "3x", "4x" }, 3));

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "shape", 1 }, "LFO Shape",
        StringArray { "Sine", "Triangle" }, 0));

    l.add (std::make_unique<P> (ParameterID { "stereo", 1 }, "LFO Stereo Phase",
        NormalisableRange<float> (0.f, 0.5f, 0.001f), 0.f));

    l.add (std::make_unique<AudioParameterBool> (ParameterID { "midi", 1 }, "MIDI Track", false));

    return l;
}

CombProcessor::CombProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    pNote   = apvts.getRawParameterValue ("note");
    pFine   = apvts.getRawParameterValue ("fine");
    pGlide  = apvts.getRawParameterValue ("glide");
    pFb     = apvts.getRawParameterValue ("fb");
    pMix    = apvts.getRawParameterValue ("mix");
    pDepth  = apvts.getRawParameterValue ("depth");
    pRatio  = apvts.getRawParameterValue ("ratio");
    pShape  = apvts.getRawParameterValue ("shape");
    pStereo = apvts.getRawParameterValue ("stereo");
    pMidi   = apvts.getRawParameterValue ("midi");
}

bool CombProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto& out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
           && out == l.getMainInputChannelSet();
}

void CombProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    bufSize = juce::nextPowerOfTwo ((int) (sr * 0.1) + 8);   // 100 ms > 61 ms de la nota más grave
    bufMask = bufSize - 1;
    for (auto& d : line) d.assign ((size_t) bufSize, 0.f);
    writePos.fill (0);
    dcX.fill (0.f);
    dcY.fill (0.f);

    noteCur = pNote->load();
    lfoPhase = 0.f;
    gotMidiNote = false;

    const double ramp = 0.02;   // 20 ms de suavizado para el resto de parámetros
    fineSm.reset (sr, ramp);   fineSm.setCurrentAndTargetValue (pFine->load());
    depthSm.reset (sr, ramp);  depthSm.setCurrentAndTargetValue (pDepth->load());
    fbSm.reset (sr, ramp);     fbSm.setCurrentAndTargetValue (pFb->load());
    mixSm.reset (sr, ramp);    mixSm.setCurrentAndTargetValue (pMix->load());
    stereoSm.reset (sr, ramp); stereoSm.setCurrentAndTargetValue (pStereo->load());
}

void CombProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numCh = juce::jmin (buffer.getNumChannels(), maxChannels);
    const int n = buffer.getNumSamples();
    for (int c = numCh; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) { lastMidiNote = m.getNoteNumber(); gotMidiNote = true; }
    }

    const bool  midiTrack = pMidi->load() > 0.5f;
    const float noteParam = pNote->load();
    const float ratio     = kRatios[juce::jlimit (0, 6, (int) pRatio->load())];
    const bool  triangle  = pShape->load() > 0.5f;

    // Glide: one-pole en el dominio de notas => corrimiento exponencial en frecuencia, musicalmente parejo
    const float glideSec = pGlide->load() * 0.001f;
    const float glideCoef = glideSec <= 0.0005f ? 1.f
                                                : 1.f - std::exp (-1.f / (glideSec * (float) sr * 0.33f));

    fineSm.setTargetValue (pFine->load());
    depthSm.setTargetValue (pDepth->load());
    fbSm.setTargetValue (pFb->load());
    mixSm.setTargetValue (pMix->load());
    stereoSm.setTargetValue (pStereo->load());

    const float fsr = (float) sr;
    const float maxD = (float) (bufSize - 8);

    for (int i = 0; i < n; ++i)
    {
        const float fine   = fineSm.getNextValue();
        const float depth  = depthSm.getNextValue();
        const float fb     = fbSm.getNextValue();
        const float mix    = mixSm.getNextValue();
        const float stereo = stereoSm.getNextValue();

        const float target = (midiTrack && gotMidiNote ? (float) lastMidiNote : noteParam) + fine * 0.01f;
        noteCur += (target - noteCur) * glideCoef;
        noteCur = juce::jlimit (kMinNote, kMaxNote, noteCur);

        // El LFO corre a (frecuencia base del comb) x ratio: queda siempre en sincronía con el pitch
        const float baseHz = noteToHz (noteCur);
        lfoPhase += baseHz * ratio / fsr;
        lfoPhase -= std::floor (lfoPhase);

        for (int ch = 0; ch < numCh; ++ch)
        {
            float ph = lfoPhase + (ch == 1 ? stereo : 0.f);
            ph -= std::floor (ph);
            const float lfo = triangle ? (1.f - 4.f * std::abs (ph - 0.5f))
                                       : std::sin (juce::MathConstants<float>::twoPi * ph);

            const float noteEff = juce::jlimit (kMinNote, kMaxNote, noteCur + depth * lfo);
            const float D = juce::jlimit (3.f, maxD, fsr / noteToHz (noteEff));

            auto& d = line[(size_t) ch];
            int& w = writePos[(size_t) ch];

            const float rp = (float) w - D;
            const int   ri = (int) std::floor (rp);
            const float fr = rp - (float) ri;
            const float del = hermite (d[(size_t) ((ri - 1) & bufMask)], d[(size_t) (ri & bufMask)],
                                       d[(size_t) ((ri + 1) & bufMask)], d[(size_t) ((ri + 2) & bufMask)], fr);

            float* data = buffer.getWritePointer (ch);
            const float x = data[i];
            const float y = x + fb * del;

            // bloqueo de DC (~10 Hz) + saturación suave dentro del lazo para que nunca explote
            const float hp = y - dcX[(size_t) ch] + 0.9985f * dcY[(size_t) ch];
            dcX[(size_t) ch] = y;
            dcY[(size_t) ch] = hp;

            d[(size_t) (w & bufMask)] = std::tanh (hp);
            w = (w + 1) & bufMask;

            const float wet = hp * (1.f - 0.5f * std::abs (fb));   // compensación de ganancia
            data[i] = x * (1.f - mix) + wet * mix;
        }
    }
}

juce::AudioProcessorEditor* CombProcessor::createEditor()
{
    return new juce::GenericAudioProcessorEditor (*this);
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

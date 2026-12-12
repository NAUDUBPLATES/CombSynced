#pragma once
// Modelo del BAR SEQUENCER. Sin dependencias de JUCE (se prueba por separado).
// Cada compas guarda solo OVERRIDES por parametro. El valor efectivo de un parametro en un compas es el del
// override mas cercano hacia atras (el compas 0 = configuracion base, que vive en los parametros del host).
#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <string>

namespace Seq
{
constexpr int kLfos = 4;          // 0 MASTER, 1 NOTE, 2 FEEDBACK, 3 FINE
constexpr int kMaxBars = 32;
constexpr int kPhrase = 8;

enum Slot
{
    sRate = 0, sSync, sDepth, sShape, sPhase, sStereo, sRetrig, sGate, sIor,
    sR0On, sR0Min, sR0Max, sR1On, sR1Min, sR1Max, sR2On, sR2Min, sR2Max, sNoteLimit,
    kNumSlots
};
constexpr int kCurveFlag = kNumSlots;       // la curva tambien se hereda/sobrescribe
constexpr int kFlags = kNumSlots + 1;

inline const char* slotId (int s)
{
    static const char* n[kNumSlots] = { "rate", "sync", "depth", "shape", "phase", "stereo", "retrig", "gate", "ior",
                                        "r0on", "r0min", "r0max", "r1on", "r1min", "r1max", "r2on", "r2min", "r2max", "nlim" };
    return n[s];
}

// los slots de ruteo y el limite de NOTE solo existen en el LFO MASTER
inline bool slotUsedBy (int lfo, int s) { return s <= sIor || lfo == 0; }

struct BarCell
{
    std::array<std::array<float, kNumSlots>, kLfos> val {};
    std::array<std::bitset<kFlags>, kLfos> ovr {};
    std::array<std::string, kLfos> curve;      // curva serializada (solo valida si el flag de curva esta activo; en el compas 0 es la base)
    bool manipulated = false;                  // estado explicito de activacion musical
};

// Foto inmutable para el hilo de audio (sin punteros ni memoria dinamica)
struct Snapshot
{
    int loopBars = 8;
    int beatsPerBar = 4;
    std::array<std::array<std::array<uint8_t, kFlags>, kLfos>, kMaxBars> src {};   // compas de origen de cada parametro (0 = base)
    std::array<std::array<std::array<float, kNumSlots>, kLfos>, kMaxBars> val {};  // valores de los overrides
};

class Model
{
public:
    std::array<BarCell, kMaxBars> bars;
    int mirrorMode = 0;        // 0 OFF, 1 MIRROR, 2 REVERSE
    int beatsPerBar = 4;       // 4 (4/4) o 2 (2/4)
    int shownPerPage = 4;      // cuadros por pagina visibles
    int maxBars = 16;          // 16 o 32
    int editBar = 0;           // EDIT SELECTION
    int viewPage = 0;          // VIEW PAGE
    bool follow = true;        // BAR INDICATOR: el panel de edicion sigue al compas que suena

    // Correspondencia de simetria dentro de cada frase de 8 compases. El compas "canonico" de un par
    // es el de abajo: ambos comparten un unico espacio de almacenamiento (no se pisa nada al apagar el modo).
    int canonical (int bar) const
    {
        const int p = bar / kPhrase, k = bar % kPhrase;
        if (k < 4) return bar;
        if (mirrorMode == 1) return p * kPhrase + (k - 4);
        if (mirrorMode == 2) return p * kPhrase + (7 - k);
        return bar;
    }

    int srcBar (int bar, int lfo, int flag) const
    {
        for (int j = canonical (bar); j >= 1; --j)
            if (bars[(size_t) j].ovr[(size_t) lfo][(size_t) flag]) return j;
        return 0;
    }

    bool phraseActive (int p) const
    {
        if (p == 0) return true;
        if (! phraseActive (p - 1)) return false;
        for (int k = 0; k < kPhrase; ++k)
            if (bars[(size_t) (p * kPhrase + k)].manipulated) return true;
        return false;
    }

    int loopBars() const
    {
        int n = 1;
        while (n < kMaxBars / kPhrase && phraseActive (n)) ++n;
        return n * kPhrase;
    }

    void touch (int bar)
    {
        bars[(size_t) bar].manipulated = true;
        bars[(size_t) canonical (bar)].manipulated = true;
    }

    // devuelve false si el destino es la configuracion base (el que llama debe escribir el parametro del host)
    bool setOverride (int bar, int lfo, int slot, float v)
    {
        touch (bar);
        const int c = canonical (bar);
        if (c == 0) return false;
        auto& b = bars[(size_t) c];
        b.val[(size_t) lfo][(size_t) slot] = v;
        b.ovr[(size_t) lfo].set ((size_t) slot);
        return true;
    }

    void setCurve (int bar, int lfo, const std::string& s)
    {
        touch (bar);
        const int c = canonical (bar);
        bars[(size_t) c].curve[(size_t) lfo] = s;
        if (c > 0) bars[(size_t) c].ovr[(size_t) lfo].set (kCurveFlag);
    }

    std::string getCurve (int bar, int lfo) const
    {
        return bars[(size_t) srcBar (bar, lfo, kCurveFlag)].curve[(size_t) lfo];
    }

    void clearOverride (int bar, int lfo, int flag)
    {
        const int c = canonical (bar);
        if (c == 0) return;
        bars[(size_t) c].ovr[(size_t) lfo].reset ((size_t) flag);
        if (flag == kCurveFlag) bars[(size_t) c].curve[(size_t) lfo].clear();
    }

    bool isOverridden (int bar, int lfo, int flag) const
    {
        const int c = canonical (bar);
        return c > 0 && bars[(size_t) c].ovr[(size_t) lfo][(size_t) flag];
    }

    void build (Snapshot& s) const
    {
        s.loopBars = loopBars();
        s.beatsPerBar = beatsPerBar;
        for (int b = 0; b < kMaxBars; ++b)
            for (int l = 0; l < kLfos; ++l)
            {
                for (int f = 0; f < kFlags; ++f)
                    s.src[(size_t) b][(size_t) l][(size_t) f] = (uint8_t) srcBar (b, l, f);
                s.val[(size_t) b][(size_t) l] = bars[(size_t) b].val[(size_t) l];
            }
    }

    std::string toString() const
    {
        std::ostringstream o;
        o.precision (9);
        o << "SEQ1 " << mirrorMode << ' ' << beatsPerBar << ' ' << shownPerPage << ' ' << maxBars << ' '
          << editBar << ' ' << viewPage << ' ' << (follow ? 1 : 0) << '\n';

        for (int b = 0; b < kMaxBars; ++b)
        {
            const auto& c = bars[(size_t) b];
            bool any = c.manipulated;
            for (int l = 0; l < kLfos; ++l) any = any || c.ovr[(size_t) l].any() || ! c.curve[(size_t) l].empty();
            if (! any) continue;

            o << "B " << b << ' ' << (c.manipulated ? 1 : 0) << '\n';
            for (int l = 0; l < kLfos; ++l)
            {
                if (! (c.ovr[(size_t) l].any() || ! c.curve[(size_t) l].empty())) continue;
                o << "L " << l << ' ' << c.ovr[(size_t) l].to_ulong();
                for (int s = 0; s < kNumSlots; ++s)
                    if (c.ovr[(size_t) l][(size_t) s]) o << ' ' << c.val[(size_t) l][(size_t) s];
                o << ' ' << (c.curve[(size_t) l].empty() ? std::string ("-") : c.curve[(size_t) l]) << '\n';
            }
        }
        return o.str();
    }

    bool fromString (const std::string& str)
    {
        std::istringstream in (str);
        std::string line;
        if (! std::getline (in, line)) return false;

        Model m;
        {
            std::istringstream h (line);
            std::string tag;
            int fo = 1;
            h >> tag;
            if (tag != "SEQ1") return false;
            h >> m.mirrorMode >> m.beatsPerBar >> m.shownPerPage >> m.maxBars >> m.editBar >> m.viewPage >> fo;
            m.follow = fo != 0;
            m.mirrorMode = std::clamp (m.mirrorMode, 0, 2);
            m.beatsPerBar = m.beatsPerBar == 2 ? 2 : 4;
            m.shownPerPage = m.shownPerPage == 8 ? 8 : 4;
            m.maxBars = m.maxBars == 32 ? 32 : 16;
            m.editBar = std::clamp (m.editBar, 0, kMaxBars - 1);
            m.viewPage = std::clamp (m.viewPage, 0, kMaxBars - 1);
        }

        int cur = -1;
        while (std::getline (in, line))
        {
            std::istringstream ls (line);
            std::string t;
            ls >> t;
            if (t == "B")
            {
                int b = 0, man = 0;
                ls >> b >> man;
                if (b < 0 || b >= kMaxBars) { cur = -1; continue; }
                cur = b;
                m.bars[(size_t) b].manipulated = man != 0;
            }
            else if (t == "L" && cur >= 0)
            {
                int lfo = 0;
                unsigned long mask = 0;
                ls >> lfo >> mask;
                if (lfo < 0 || lfo >= kLfos) continue;
                auto& c = m.bars[(size_t) cur];
                c.ovr[(size_t) lfo] = std::bitset<kFlags> (mask);
                for (int s = 0; s < kNumSlots; ++s)
                    if ((mask >> s) & 1UL) ls >> c.val[(size_t) lfo][(size_t) s];
                std::string cv;
                ls >> cv;
                if (cv != "-") c.curve[(size_t) lfo] = cv;
            }
        }
        *this = m;
        return true;
    }
};
}

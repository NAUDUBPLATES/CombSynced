#pragma once
// INTELLIGENT ONSET RETRIGGER: detector de ataques por audio. Sin dependencias de JUCE.
// Un unico detector central; se alimenta con la entrada (antes del comb) y devuelve, en la misma muestra,
// si hay un nuevo ataque y cuantas muestras atras empezo a crecer la senal (para retrasar/alinear la fase del LFO).
//
// Modelos (se eligen por boton para comparar):
//   0  A  Pendiente adaptativa: envolvente rapida vs lenta, umbral aprendido de los ataques anteriores.
//   1  B  Bandas: 4 bandas; dispara cuando al menos 2 suben juntas respecto de su propio fondo y la energia total tambien sube.
//   2  C  Hibrido: dispara temprano como A, pero solo si al menos 3 de 4 bandas suben a la vez (rechaza cambios de timbre).
#include <algorithm>
#include <array>
#include <cmath>

class IorDetector
{
public:
    static constexpr int kHop = 8;          // las decisiones se toman cada 8 muestras (~0.18 ms a 44.1 kHz)
    static constexpr int kBands = 4;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        aF = coef (0.1);  rF = coef (14.0);       // envolvente rapida: ataque 0.1 ms, caida 14 ms (inmune al rizado de graves)
        aS = coef (10.0); rS = coef (200.0);      // envolvente lenta (referencia de fondo)
        aB = coef (0.3);  rB = coef (6.0);        // envolventes por banda
        refractoryHops = std::max (1, (int) (0.002 * sr / kHop));
        measureHops = std::max (1, (int) (0.006 * sr / kHop));
        designBands();
        reset();
    }

    void setModel (int m) { model = std::clamp (m, 0, 2); }
    int getModel() const { return model; }

    void reset()
    {
        xm1 = ym1 = 0.f;
        e1 = e3 = 0.f;
        be.fill (0.f);
        for (auto& b : bq) b.z1 = b.z2 = 0.f;
        hist.fill (-120.f);
        for (auto& h : bhist) h.fill (-120.f);
        histPos = 0; hop = 0; hopIdx = 0;
        floorLvl = 1.0e-4f;
        armed = true; sinceFire = 0; peakDb = -120.f; lastBaseHop = 0;
        typical = 14.f; Ta = 6.3f;
        measuring = false; measureLeft = 0; peakRise = 0.f;
    }

    // true si hay un ataque nuevo en esta muestra. back = muestras desde que la senal empezo a crecer.
    bool process (float x, int& back)
    {
        const float y = x - xm1 + 0.995f * ym1;      // bloqueo de DC
        xm1 = x; ym1 = y;
        const float r = std::fabs (y);
        e1 += (r > e1 ? aF : rF) * (r - e1);
        e3 += (r > e3 ? aS : rS) * (r - e3);

        if (model != 0)
            for (int k = 0; k < kBands; ++k)
            {
                auto& b = bq[(size_t) k];
                const float o = b.b0 * y + b.z1;
                b.z1 = b.z2 - b.a1 * o;               // forma transpuesta II (b1 = 0, b2 = -b0)
                b.z2 = -b.b0 * y - b.a2 * o;
                const float a = std::fabs (o);
                be[(size_t) k] += (a > be[(size_t) k] ? aB : rB) * (a - be[(size_t) k]);
            }

        if (++hopCounter < kHop) return false;
        hopCounter = 0;
        return hopStep (back);
    }

private:
    struct Bq { float b0 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; };

    double coef (double ms) const { return 1.0 - std::exp (-1.0 / (ms * 0.001 * sr)); }
    static float toDb (float v) { return 20.f * std::log10 (std::max (v, 1.0e-6f)); }

    void designBands()
    {
        const double fc[kBands] = { 150.0, 600.0, 2400.0, 9000.0 };
        for (int k = 0; k < kBands; ++k)
        {
            const double f0 = std::min (fc[k], 0.45 * sr);
            const double w = 2.0 * 3.14159265358979323846 * f0 / sr;
            const double alpha = std::sin (w) / (2.0 * 1.2);
            const double a0 = 1.0 + alpha;
            bq[(size_t) k].b0 = (float) (alpha / a0);
            bq[(size_t) k].a1 = (float) (-2.0 * std::cos (w) / a0);
            bq[(size_t) k].a2 = (float) ((1.0 - alpha) / a0);
        }
    }

    bool hopStep (int& back)
    {
        ++hopIdx;
        const float dB1 = toDb (e1);
        hist[(size_t) histPos] = dB1;
        const float slope = dB1 - hist[(size_t) ((histPos - 3) & 127)];
        histPos = (histPos + 1) & 127;

        // referencia: el minimo reciente (~23 ms) de la propia envolvente. Un ataque es un crecimiento
        // respecto de ese fondo, no respecto de la sustentacion previa: asi se detectan notas cercanas.
        float histMin = 1.0e9f;
        for (float h : hist) histMin = std::min (histMin, h);
        const float rise = dB1 - histMin;
        // subida en una ventana corta (~5.8 ms): un ataque sube rapido; un tremolo o un swell, no
        float fastMin = 1.0e9f;
        for (int i = 0; i < 32; ++i) fastMin = std::min (fastMin, hist[(size_t) ((histPos - 1 - i) & 127)]);
        const float riseFast = dB1 - fastMin;

        if (e1 < floorLvl) floorLvl = e1; else floorLvl += (e1 - floorLvl) * 0.000006f;
        floorLvl = std::max (floorLvl, 1.0e-5f);
        const bool floorOk = e1 > std::max (floorLvl * 3.f, 3.0e-4f);

        if (rise <= 1.0f) lastBaseHop = hopIdx;

        // ---- datos por banda (modelos B y C): cuantas bandas suben respecto de su propio fondo reciente ----
        int risingBands = 0;
        if (model != 0)
        {
            for (int k = 0; k < kBands; ++k)
            {
                const float bd = toDb (be[(size_t) k]);
                bhist[(size_t) k][(size_t) (bPos & 31)] = bd;
                float mn = 1.0e9f;
                for (float v : bhist[(size_t) k]) mn = std::min (mn, v);
                if (bd - mn > 0.6f * Ta && bd - bhist[(size_t) k][(size_t) ((bPos - 3) & 31)] > 0.5f) ++risingBands;
            }
            bPos = (bPos + 1) & 31;
        }

        // ---- criterio por modelo ----
        bool cand;
        if (model == 0)      cand = slope > 0.8f && rise > Ta && riseFast > 0.65f * Ta;
        else if (model == 1) cand = slope > 1.0f && rise > 0.7f * Ta && riseFast > 0.65f * Ta && risingBands >= 3;
        else                 cand = slope > 0.8f && rise > Ta && riseFast > 0.65f * Ta && risingBands >= 2;

        bool fire = false;
        if (armed)
        {
            fire = floorOk && cand;
        }
        else
        {
            ++sinceFire;
            peakDb = std::max (peakDb, dB1);
            // rearme adaptativo: la senal cayo respecto de su pico (nota que decae / hueco) o ya se estabilizo
            if (sinceFire >= refractoryHops && (dB1 < peakDb - 3.f || rise < 1.5f)) armed = true;
        }

        // ---- aprendizaje: cuanto sube un ataque real en esta fuente (sirve para el siguiente) ----
        if (measuring)
        {
            peakRise = std::max (peakRise, rise);
            if (--measureLeft <= 0)
            {
                measuring = false;
                typical = 0.7f * typical + 0.3f * std::clamp (peakRise, 4.f, 30.f);
                Ta = std::clamp (0.3f * typical, 3.f, 6.3f);   // tope: debe poder detectar re-articulaciones sobre una nota que suena
            }
        }

        if (fire)
        {
            back = std::clamp ((hopIdx - lastBaseHop) * kHop, 0, 2048);
            armed = false; sinceFire = 0; peakDb = dB1;
            measuring = true; measureLeft = measureHops; peakRise = rise;
            return true;
        }
        return false;
    }

    double sr = 44100.0;
    int model = 2;
    float aF = 0, rF = 0, aS = 0, rS = 0, aB = 0, rB = 0;
    int refractoryHops = 4, measureHops = 30;

    float xm1 = 0, ym1 = 0, e1 = 0, e3 = 0;
    std::array<float, kBands> be {};
    std::array<Bq, kBands> bq {};
    std::array<float, 128> hist {};
    std::array<std::array<float, 32>, kBands> bhist {};
    int histPos = 0, bPos = 0, hopCounter = 0, hop = 0, hopIdx = 0;
    float floorLvl = 1.0e-4f;

    bool armed = true;
    int sinceFire = 0, lastBaseHop = 0;
    float peakDb = -120.f;
    float typical = 14.f, Ta = 6.3f;
    bool measuring = false;
    int measureLeft = 0;
    float peakRise = 0.f;
};

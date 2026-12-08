#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <vector>

// Un punto de control: posicion x (0..1), valor y (-1..1) y curvatura del tramo que arranca en este punto.
struct LfoPoint { float x = 0.f, y = 0.f, curve = 0.f; };

// Forma de onda dibujable: polilinea de puntos con curvatura por tramo (estilo editor de curvas).
// Se convierte a una tabla de 2048 muestras que usa el motor de audio.
class LfoCurve
{
public:
    static constexpr int   tableSize = 2048;
    static constexpr float minGap    = 0.0005f;

    std::vector<LfoPoint> pts;

    LfoCurve() { setPreset (0); }

    // 0 Sine, 1 Triangle, 2 Saw Up, 3 Saw Down, 4 Square (las formas tradicionales)
    static float presetValue (int preset, float p)
    {
        switch (preset)
        {
            case 0:  return std::sin (juce::MathConstants<float>::twoPi * p);
            case 1:  return p < 0.25f ? 4.f * p : (p < 0.75f ? 2.f - 4.f * p : 4.f * p - 4.f);
            case 2:  return 2.f * p - 1.f;
            case 3:  return 1.f - 2.f * p;
            default: return p < 0.5f ? 1.f : -1.f;
        }
    }

    // Puntos que reproducen un preset, para poder editarlo
    void setPreset (int preset)
    {
        pts.clear();
        switch (preset)
        {
            case 1:  pts = { { 0.f, 0.f, 0.f }, { 0.25f, 1.f, 0.f }, { 0.75f, -1.f, 0.f }, { 1.f, 0.f, 0.f } }; break;
            case 2:  pts = { { 0.f, -1.f, 0.f }, { 1.f, 1.f, 0.f } }; break;
            case 3:  pts = { { 0.f, 1.f, 0.f }, { 1.f, -1.f, 0.f } }; break;
            case 4:  pts = { { 0.f, 1.f, 0.f }, { 0.4995f, 1.f, 0.f }, { 0.5005f, -1.f, 0.f }, { 1.f, -1.f, 0.f } }; break;
            default:
                for (int i = 0; i <= 32; ++i)
                {
                    const float x = (float) i / 32.f;
                    pts.push_back ({ x, presetValue (0, x), 0.f });
                }
                break;
        }
    }

    static float shapeT (float t, float c)
    {
        if (std::abs (c) < 1.0e-3f) return t;
        const float k = c * 5.f;
        return (std::exp (k * t) - 1.f) / (std::exp (k) - 1.f);
    }

    float evaluate (float p) const
    {
        if (pts.size() < 2) return 0.f;
        p = juce::jlimit (0.f, 1.f, p);

        size_t i = 0;
        while (i + 2 < pts.size() && p > pts[i + 1].x) ++i;

        const auto& a = pts[i];
        const auto& b = pts[i + 1];
        const float span = b.x - a.x;
        const float t = span > 1.0e-6f ? (p - a.x) / span : 1.f;
        return a.y + (b.y - a.y) * shapeT (t, a.curve);
    }

    // tableSize + 1 valores (el ultimo es el valor en p = 1)
    void fillTable (float* out) const
    {
        for (int k = 0; k <= tableSize; ++k)
            out[k] = evaluate ((float) k / (float) tableSize);
    }

    void resample (int n)
    {
        std::vector<LfoPoint> v;
        for (int i = 0; i < n; ++i)
        {
            const float x = (float) i / (float) (n - 1);
            v.push_back ({ x, evaluate (x), 0.f });
        }
        pts = v;
    }

    int insertPoint (float x, float y)
    {
        size_t i = 1;
        while (i < pts.size() - 1 && pts[i].x < x) ++i;
        pts.insert (pts.begin() + (std::ptrdiff_t) i, LfoPoint { x, y, 0.f });
        return (int) i;
    }

    void sanitize()
    {
        std::sort (pts.begin(), pts.end(), [] (const LfoPoint& a, const LfoPoint& b) { return a.x < b.x; });
        for (auto& p : pts)
        {
            p.x = juce::jlimit (0.f, 1.f, p.x);
            p.y = juce::jlimit (-1.f, 1.f, p.y);
            p.curve = juce::jlimit (-1.f, 1.f, p.curve);
        }
        pts.front().x = 0.f;
        pts.back().x = 1.f;
        for (size_t i = 1; i + 1 < pts.size(); ++i)
            pts[i].x = juce::jlimit (pts[i - 1].x + minGap, 1.f - minGap * (float) (pts.size() - 1 - i), pts[i].x);
    }

    juce::String toString() const
    {
        juce::String s;
        for (auto& p : pts)
            s << juce::String (p.x, 5) << "," << juce::String (p.y, 5) << "," << juce::String (p.curve, 4) << ";";
        return s;
    }

    bool fromString (const juce::String& s)
    {
        std::vector<LfoPoint> v;
        for (const auto& tok : juce::StringArray::fromTokens (s, ";", ""))
        {
            const auto f = juce::StringArray::fromTokens (tok, ",", "");
            if (f.size() >= 3)
                v.push_back ({ f[0].getFloatValue(), f[1].getFloatValue(), f[2].getFloatValue() });
        }
        if (v.size() < 2 || v.size() > 256) return false;
        pts = v;
        sanitize();
        return true;
    }
};

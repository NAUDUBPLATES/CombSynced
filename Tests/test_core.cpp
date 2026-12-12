// Pruebas independientes de JUCE: g++ -O2 -std=c++17 -I../Source test_core.cpp -o test_core && ./test_core
#include "SeqModel.h"
#include "Ior.h"
#include <cstdio>
#include <random>
#include <vector>
using namespace std;

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("  FALLA: %s\n", msg); ++fails; } } while (0)

// ------------------------------------------------------------------ SECUENCIADOR
static void testSeq()
{
    printf("== BAR SEQUENCER (modelo) ==\n");
    Seq::Model m;
    CHECK(m.loopBars() == 8, "loop inicial = 8 compases");
    CHECK(m.srcBar(3, 0, Seq::sRate) == 0, "todos heredan la base");

    m.setOverride(1, 0, Seq::sRate, 55.f);                       // modifico el cuadro 2 (indice 1)
    CHECK(m.srcBar(1, 0, Seq::sRate) == 1, "cuadro 2 tiene su propio valor");
    CHECK(m.srcBar(2, 0, Seq::sRate) == 1 && m.srcBar(3, 0, Seq::sRate) == 1, "cuadros 3 y 4 heredan del 2");
    CHECK(m.srcBar(0, 0, Seq::sRate) == 0, "no hay propagacion hacia atras");
    CHECK(m.srcBar(2, 0, Seq::sDepth) == 0, "otros parametros siguen heredando de la base (por parametro)");

    m.setOverride(3, 0, Seq::sRate, 77.f);                       // cuadro 4
    CHECK(m.srcBar(3, 0, Seq::sRate) == 3 && m.srcBar(4, 0, Seq::sRate) == 3 && m.srcBar(2, 0, Seq::sRate) == 1, "herencia progresiva desde el ultimo modificado");
    m.clearOverride(3, 0, Seq::sRate);
    CHECK(m.srcBar(4, 0, Seq::sRate) == 1, "restablecer vuelve a heredar del anterior");

    // frases
    CHECK(m.loopBars() == 8, "segunda frase inactiva: vuelve al compas 1 tras el 8");
    m.setOverride(8, 1, Seq::sDepth, 10.f);                      // cuadro 9
    CHECK(m.phraseActive(1) && m.loopBars() == 16, "tocar el cuadro 9 activa la segunda frase");
    CHECK(! m.phraseActive(2) && m.loopBars() == 16, "la tercera sigue inactiva");
    // un compas con valores iguales pero manipulado cuenta como activado
    Seq::Model m2; m2.setOverride(16, 0, Seq::sRate, 40.f);
    CHECK(! m2.phraseActive(2), "no se activa una frase saltandose la anterior");
    m2.setOverride(8, 0, Seq::sRate, 40.f);
    CHECK(m2.loopBars() == 24, "frases contiguas activas -> 24 compases");

    // MIRROR bidireccional y no destructivo
    Seq::Model q;
    q.setOverride(5, 0, Seq::sRate, 11.f);                       // cuadro 6 con MIRROR apagado
    q.mirrorMode = 1;
    CHECK(q.canonical(5) == 1 && q.canonical(1) == 1, "MIRROR: cuadro 6 <-> cuadro 2");
    q.setOverride(1, 0, Seq::sDepth, 33.f);                      // edito el 2
    CHECK(q.srcBar(5, 0, Seq::sDepth) == q.srcBar(1, 0, Seq::sDepth) && q.srcBar(5, 0, Seq::sDepth) == 1, "la pareja (6) refleja el cambio del 2");
    q.setOverride(5, 0, Seq::sPhase, 90.f);                      // edito el 6
    CHECK(q.srcBar(1, 0, Seq::sPhase) == 1, "bidireccional: editar el 6 actualiza el 2");
    q.mirrorMode = 0;
    CHECK(q.bars[5].ovr[0][Seq::sRate] && q.bars[5].val[0][Seq::sRate] == 11.f, "al apagar MIRROR se conserva lo que tenia el cuadro 6");
    CHECK(q.srcBar(5, 0, Seq::sRate) == 5, "y vuelve a usarse");

    Seq::Model r; r.mirrorMode = 2;
    CHECK(r.canonical(7) == 0 && r.canonical(4) == 3 && r.canonical(5) == 2 && r.canonical(6) == 1, "REVERSE: 1<->8, 2<->7, 3<->6, 4<->5");
    r.setOverride(1, 0, Seq::sRate, 9.f);
    CHECK(r.srcBar(6, 0, Seq::sRate) == 1, "REVERSE: editar el 2 actualiza el 7");

    // copiar a un cuadro con MIRROR: la pareja recibe lo mismo
    Seq::Model p; p.mirrorMode = 1;
    p.setOverride(6, 2, Seq::sRate, 5.f);                        // pego en el cuadro 7
    CHECK(p.srcBar(2, 2, Seq::sRate) == 2, "pegar en el 7 actualiza el 3 (pareja)");

    // snapshot y persistencia
    Seq::Model s; s.mirrorMode = 1; s.beatsPerBar = 2; s.maxBars = 32; s.follow = false; s.editBar = 6; s.viewPage = 1;
    s.setOverride(2, 1, Seq::sRate, 12.5f); s.setOverride(2, 1, Seq::sShape, 5.f);
    s.setCurve(2, 1, "0,0,0;0.5,1,0.3;1,0,0;"); s.setCurve(0, 3, "0,1,0;1,-1,0;");
    s.setOverride(9, 0, Seq::sR1Min, 20.f);
    Seq::Model t; CHECK(t.fromString(s.toString()), "parsea lo que guarda");
    CHECK(t.toString() == s.toString(), "ida y vuelta identica");
    CHECK(t.getCurve(2, 1) == "0,0,0;0.5,1,0.3;1,0,0;" && t.getCurve(0, 3) == "0,1,0;1,-1,0;", "curvas persistidas por compas y por LFO");
    CHECK(t.loopBars() == 16 && t.mirrorMode == 1 && t.beatsPerBar == 2 && ! t.follow, "estados de interfaz persistidos");
    Seq::Snapshot a, b; s.build(a); t.build(b);
    CHECK(a.loopBars == b.loopBars && a.src == b.src && a.val == b.val, "snapshots equivalentes tras recargar");
    CHECK(! Seq::Model().fromString("basura"), "rechaza texto invalido");
}

// ------------------------------------------------------------------ IOR
struct Sig { vector<float> x; vector<int> onsets; };
static const double SR = 44100.0;

static float sq (double ph) { return ph - floor(ph) < 0.5 ? 1.f : -1.f; }

// notas de onda cuadrada con ataque lineal y caida exponencial opcional
static Sig notes(double f, double amp, double attackMs, double lenMs, double gapMs, int count, double decayMs = 0)
{
    Sig s; double t0 = 0.05; int N = (int)(SR * (t0 + count * (lenMs + gapMs) * 0.001 + 0.2)); s.x.assign(N, 0.f);
    mt19937 rng(7); normal_distribution<float> nz(0, 1e-5f);
    for (int k = 0; k < count; ++k)
    {
        int start = (int)(SR * (t0 + k * (lenMs + gapMs) * 0.001)); s.onsets.push_back(start);
        int len = (int)(SR * lenMs * 0.001), att = max(1, (int)(SR * attackMs * 0.001));
        for (int n = 0; n < len && start + n < N; ++n)
        {
            double env = n < att ? (double)n / att : 1.0;
            if (decayMs > 0) env *= exp(-n / (SR * decayMs * 0.001));
            s.x[start + n] += (float)(amp * env * sq(f * n / SR));
        }
    }
    for (auto& v : s.x) v += nz(rng);
    return s;
}

struct Res { int hits = 0, misses = 0, falses = 0; vector<double> delayMs, backErrMs; };

static Res run(int model, const Sig& s)
{
    IorDetector d; d.prepare(SR); d.setModel(model);
    Res r; vector<int> det, back;
    for (size_t n = 0; n < s.x.size(); ++n) { int b = 0; if (d.process(s.x[n], b)) { det.push_back((int)n); back.push_back(b); } }
    vector<bool> used(det.size(), false);
    for (int on : s.onsets)
    {
        bool found = false;
        for (size_t i = 0; i < det.size(); ++i)
            if (!used[i] && det[i] >= on - 20 && det[i] < on + (int)(0.03 * SR)) { used[i] = true; found = true; ++r.hits; r.delayMs.push_back((det[i] - on) * 1000.0 / SR); r.backErrMs.push_back((det[i] - back[i] - on) * 1000.0 / SR); break; }
        if (!found) ++r.misses;
    }
    for (size_t i = 0; i < det.size(); ++i) if (!used[i]) ++r.falses;
    return r;
}
static double med(vector<double> v) { if (v.empty()) return 0; sort(v.begin(), v.end()); return v[v.size() / 2]; }

static Sig lead(Sig s) { vector<float> v((size_t)(SR * 0.05), 0.f); v.insert(v.end(), s.x.begin(), s.x.end()); s.x = v; s.onsets = { (int)(SR * 0.05) }; return s; }
static Sig wobble() // nota sostenida con variacion de amplitud +-3 dB a 5 Hz
{ Sig s; int N = (int)(SR * 2); s.x.resize(N); for (int n = 0; n < N; ++n) s.x[n] = (float)(0.3 * pow(10.0, 3.0 * sin(2 * M_PI * 5 * n / SR) / 20.0) * sq(220.0 * n / SR)); return s; }
static Sig glide()  // legato: pitch sube 200 -> 800 Hz con amplitud constante
{ Sig s; int N = (int)(SR * 1.0); s.x.resize(N); double ph = 0; for (int n = 0; n < N; ++n) { double f = 200 + 600 * (double)n / N; ph += f / SR; s.x[n] = 0.3f * sq(ph); } return s; }
static Sig fmIndex() // barrido de INDEX (FM) con nivel casi constante
{ Sig s; int N = (int)(SR * 1.5); s.x.resize(N); for (int n = 0; n < N; ++n) { double t = n / SR, I = 8.0 * (0.5 - 0.5 * cos(2 * M_PI * 2 * t)); s.x[n] = (float)(0.3 * sin(2 * M_PI * 220 * t + I * sin(2 * M_PI * 220 * t))); } return s; }
static Sig tremolo(double depthDb, double hz) // wobble de amplitud fuerte (tipo LFO de volumen / sidechain lento)
{ Sig s; int N = (int)(SR * 2); s.x.resize(N); for (int n = 0; n < N; ++n) s.x[n] = (float)(0.3 * pow(10.0, depthDb * sin(2 * M_PI * hz * n / SR) / 20.0) * sq(220.0 * n / SR)); return s; }
static Sig arpeggio() // 8 saltos de pitch legato, amplitud constante
{ Sig s; int N = (int)(SR * 0.8); s.x.resize(N); double ph = 0; const double fr[8] = { 220, 277, 330, 440, 330, 277, 392, 247 }; for (int n = 0; n < N; ++n) { ph += fr[(n * 8) / N] / SR; s.x[n] = 0.3f * sq(ph); } return s; }
static Sig crescendo() // +20 dB en 500 ms
{ Sig s; int N = (int)(SR * 1.2); s.x.resize(N); for (int n = 0; n < N; ++n) { double t = n / SR; double g = pow(10.0, (-20.0 + 20.0 * min(1.0, t / 0.5)) / 20.0); s.x[n] = (float)(0.4 * g * sq(300.0 * t)); } return s; }
static Sig padPlusNote() // nota sostenida y, encima, una segunda nota que entra +8 dB (re-articulacion sobre colchon)
{ Sig s; int N = (int)(SR * 1.2); s.x.resize(N); for (int n = 0; n < N; ++n) { double t = n / SR; double g = t < 0.5 ? 0.1 : 0.1 + 0.15 * min(1.0, (t - 0.5) / 0.002); s.x[n] = (float)(0.1 * sq(220.0 * t) + (g - 0.1) * sq(330.0 * t) / 0.15 * 0.15 + 0.0); } s.onsets = { (int)(SR * 0.5) }; return s; }
static Sig lowNote() // grave 55 Hz
{ return notes(55, 0.4, 3, 300, 200, 4); }

static void testIor()
{
    printf("== IOR: deteccion sobre senales sinteticas (44.1 kHz) ==\n");
    const char* names[3] = { "A pendiente", "B flujo   ", "C hibrido " };
    struct Case { const char* name; Sig s; bool hasOnsets; };
    vector<Case> cases;
    cases.push_back({ "notas normales  (ataque 3ms, sep 250ms)", notes(440, 0.4, 3, 150, 100, 8), true });
    cases.push_back({ "ataque suave    (ataque 30ms)          ", notes(330, 0.4, 30, 200, 120, 6), true });
    cases.push_back({ "ataque brusco   (ataque 0.3ms)         ", notes(330, 0.7, 0.3, 150, 100, 6), true });
    cases.push_back({ "notas cercanas  (separacion 60ms)      ", notes(440, 0.4, 3, 90, 40, 10, 60), true });
    cases.push_back({ "muy cercanas    (separacion 35ms)      ", notes(440, 0.4, 2, 55, 20, 12, 40), true });
    cases.push_back({ "nivel bajo      (-50 dBFS)             ", notes(440, 0.0032, 3, 150, 100, 6), true });
    cases.push_back({ "nivel alto      (0 dBFS)               ", notes(440, 0.95, 3, 150, 100, 6), true });
    cases.push_back({ "grave 55 Hz                            ", lowNote(), true });
    cases.push_back({ "con decaimiento (pluck, 80 ms)         ", notes(440, 0.5, 1, 200, 100, 8, 80), true });
    cases.push_back({ "SOSTENIDOS: wobble +-3 dB (1 ataque real)  ", lead(wobble()), true });
    cases.push_back({ "SOSTENIDOS: legato 200->800 Hz            ", lead(glide()), true });
    cases.push_back({ "SOSTENIDOS: barrido de INDEX (FM)         ", lead(fmIndex()), true });

    cases.push_back({ "DIFICIL: tremolo +-6 dB a 8 Hz (sin ataques)", lead(tremolo(6, 8)), true });
    cases.push_back({ "DIFICIL: arpegio legato (saltos de pitch)  ", lead(arpeggio()), true });
    cases.push_back({ "DIFICIL: crescendo de +20 dB en 500 ms     ", lead(crescendo()), true });
    { Sig p = padPlusNote(); Sig q = lead(p); q.onsets = { (int)(SR * 0.05), (int)(SR * 0.55) }; cases.push_back({ "DIFICIL: nota nueva sobre colchon sostenido  ", q, true }); }
    double totalScore[3] = { 0, 0, 0 };
    for (auto& c : cases)
    {
        printf("  %s\n", c.name);
        for (int m = 0; m < 3; ++m)
        {
            Res r = run(m, c.s);
            int total = (int)c.s.onsets.size();
            if (c.hasOnsets)
                printf("     %s  aciertos %d/%d  falsos %d  demora mediana %.2f ms  error de retroceso %.2f ms\n", names[m], r.hits, total, r.falses, med(r.delayMs), med(r.backErrMs));
            else
                printf("     %s  disparos falsos: %d\n", names[m], r.falses);
            totalScore[m] += c.hasOnsets ? (r.hits - 0.5 * r.misses - r.falses) : (-3.0 * r.falses);
        }
    }
    printf("  puntaje total (mas alto = mejor):  A %.1f   B %.1f   C %.1f\n", totalScore[0], totalScore[1], totalScore[2]);
}

int main() { testSeq(); testIor(); printf("\n%s (%d fallas)\n", fails ? "HAY FALLAS" : "TODO OK", fails); return fails != 0; }

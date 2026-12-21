// Klang-Check: the vocal-chain engines with their default settings on pink noise and sines.
// Where does each one add or take energy (bands), how much does the level change, what comes out of silence.
//   g++ -O2 -std=c++17 -ISource/Echo -ISource/Zwilling -ISource/Glut -ISource/Biss -ISource/DeEss -ISource/Verb Tests/SoundCheck.cpp
#include "EchoEngine.h"
#include "ZwillingEngine.h"
#include "GlutEngine.h"
#include "BissEngine.h"
#include "DeEssEngine.h"
#include "VerbEngine.h"
#include "SpaceEngine.h"
#include <cstdio>
#include <functional>
#include <random>
#include <vector>
static const double sr = 48000.0;
using Proc = std::function<void (float* const*, int, int)>;

static std::vector<float> pink (size_t n, float rmsDb, unsigned seed)
{   // Voss-McCartney-ish pink noise via filtered white (Paul Kellet)
    std::mt19937 r (seed); std::normal_distribution<float> g; std::vector<float> x (n); double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (auto& v : x) { const double w = g (r); b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520; b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980; v = (float) (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362); b6 = w * 0.115926; }
    double s = 0; for (float v : x) s += (double) v * v; const double k = std::pow (10.0, rmsDb / 20.0) / std::sqrt (s / n); for (auto& v : x) v *= (float) k; return x;
}
static double bandEnergy (const std::vector<float>& x, double lo, double hi, size_t from)
{   // brute-force DFT power in [lo, hi] over a 1 s window (coarse 10 Hz steps)
    double e = 0; const size_t n = 48000;
    for (double f = lo; f <= hi; f += std::max (10.0, f * 0.02)) { double re = 0, im = 0; for (size_t i = 0; i < n; i += 2) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * i / n); re += x[from + i] * w * std::cos (2 * M_PI * f * i / sr); im += x[from + i] * w * std::sin (2 * M_PI * f * i / sr); } e += re * re + im * im; }
    return e;
}
static void report (const char* name, Proc proc)
{
    const size_t n = (size_t) (sr * 4);
    auto inL = pink (n, -18, 1), inR = pink (n, -18, 2); auto L = inL, R = inR;
    for (size_t p = 0; p < n; p += 512) { float* io[2] = { L.data() + p, R.data() + p }; proc (io, 2, (int) std::min<size_t> (512, n - p)); }
    const size_t from = n - 48000;
    const double bands[][2] = { { 60, 150 }, { 150, 400 }, { 400, 1000 }, { 1000, 3000 }, { 3000, 7000 }, { 7000, 14000 } };
    std::printf ("%-18s", name);
    for (auto& b : bands) { const double d = 10 * std::log10 (bandEnergy (L, b[0], b[1], from) / bandEnergy (inL, b[0], b[1], from)); std::printf (" %+6.1f", d); }
    double a = 0, c = 0; for (size_t i = from; i < n; ++i) { a += (double) inL[i] * inL[i]; c += (double) L[i] * L[i]; }
    std::vector<float> z0 ((size_t) sr, 0.0f), z1 = z0; for (size_t p = 0; p < z0.size(); p += 512) { float* io[2] = { z0.data() + p, z1.data() + p }; proc (io, 2, (int) std::min<size_t> (512, z0.size() - p)); }
    double s = 0; for (size_t i = 24000; i < z0.size(); ++i) s += (double) z0[i] * z0[i];
    std::printf ("   level %+5.1f dB   silence out %6.0f dBFS\n", 10 * std::log10 (c / a), 10 * std::log10 (s / 24000 + 1e-30));
}
int main()
{
    std::printf ("change vs dry, pink noise -18 dBFS RMS, default settings\n%-18s %6s %6s %6s %6s %6s %6s\n", "", "60-150", "-400", "-1k", "-3k", "-7k", "-14k");
    { static EchoEngine e; e.prepare (sr); e.setExtras (0, 0, false); e.setParams (60000.0f / 90.0f / 2.0f, 0.3f, 300, 9500, 0.2f, false, 0.4f, 0.2f); report ("Delay (Echo)", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static ZwillingEngine e; e.prepare (sr); e.setParams (-8, 9, 18, 0.4f, 1.0f, false, true); report ("Double (Zwilling)", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static GlutEngine e; e.prepare (sr, 2); e.setExtras (0, 20); e.setParams (0.25f, GlutEngine::Tube, 0, 1, 0); report ("Drive (Glut)", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static BissEngine e; e.prepare (sr, 2); e.setExtras (80, 0.5f, true); e.setParams (0, 0, BissEngine::R4, 0.45f, 0.7f, 1); report ("Fast Comp (Biss)", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static DeEssEngine e; e.prepare (sr, 2); e.setParams (0.5f, 6500, 6, false, false); report ("De-Ess", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static VerbEngine e; e.prepare (sr); e.setParams (VerbEngine::Type (0), 1.6f, 0.5f, 25, 0.35f, 250, 12000, 0.4f, 1.0f, 0.2f); e.snap(); report ("Reverb old", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; e.setParams (p); report ("Reverb new", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    std::printf ("\nwet only (Mix 100 %%), same noise: where the room's energy sits\n");
    { static VerbEngine e; e.prepare (sr); e.setParams (VerbEngine::Type (0), 1.6f, 0.5f, 25, 0.35f, 250, 12000, 0.0f, 1.0f, 1.0f); e.snap(); report ("Reverb old wet", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; p.mix = 1; p.duck = 0; e.setParams (p); report ("Reverb new wet", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
    { static EchoEngine e; e.prepare (sr); e.setExtras (0, 0, false); e.setParams (333, 0.3f, 300, 9500, 0.2f, false, 0.0f, 1.0f); report ("Delay wet", [] (float* const* io, int c, int n) { e.process (io, c, n); }); }
}

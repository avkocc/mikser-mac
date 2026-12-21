// Mikser Reverb 2: decays as long as it says, stays clear in the lows, never blows up.   g++ -O2 -std=c++17 -ISource/Verb Tests/SpaceTest.cpp
#include "SpaceEngine.h"
#include <cstdio>
#include <vector>
#include <random>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 48000.0;
static const char* names[] = { "Room", "Chamber", "Hall", "Plate", "Vocal Plate", "Ambience", "Dark Hall" };

static void impulse (SpaceEngine& e, std::vector<float>& L, std::vector<float>& R)
{
    for (size_t p = 0; p < L.size(); p += 256) { float* io[2] = { L.data() + p, R.data() + p }; e.process (io, 2, (int) std::min<size_t> (256, L.size() - p)); }
}
static std::vector<double> band (const std::vector<float>& x, double f)
{   // 2nd order band-pass around f (one octave)
    const double w = 2 * M_PI * f / sr, cw = std::cos (w), al = std::sin (w) * std::sinh (std::log (2.0) / 2 * 1.0 * w / std::sin (w)), a0 = 1 + al;
    const double b0 = al / a0, b2 = -al / a0, a1 = -2 * cw / a0, a2 = (1 - al) / a0; double z1 = 0, z2 = 0; std::vector<double> y (x.size());
    for (size_t i = 0; i < x.size(); ++i) { const double v = b0 * x[i] + z1; z1 = -a1 * v + z2; z2 = b2 * x[i] - a2 * v; y[i] = v; } return y;
}
static double rt60 (const std::vector<double>& y)
{   // Schroeder integration, T20 (-5 .. -25 dB) * 3
    std::vector<double> edc (y.size()); double acc = 0; for (size_t i = y.size(); i-- > 0;) { acc += y[i] * y[i]; edc[i] = acc; }
    const double e0 = edc[0]; double t5 = -1, t25 = -1;
    for (size_t i = 0; i < edc.size(); ++i) { const double db = 10 * std::log10 (edc[i] / e0 + 1e-30); if (t5 < 0 && db < -5) t5 = i / sr; if (t25 < 0 && db < -25) { t25 = i / sr; break; } }
    return t25 > 0 ? (t25 - t5) * 3.0 : -1;
}
int main()
{
    for (int t = 0; t < SpaceEngine::numTypes; ++t)
        for (float decay : { 1.0f, 2.5f })
        {
            SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; p.type = (SpaceEngine::Type) t; p.decay = decay; p.mix = 1.0f; p.duck = 0; p.preDelayMs = 0; p.lowCut = 20; p.highCut = 20000; p.damping = 0.3f; p.bass = 0.7f;
            e.setParams (p); std::vector<float> L ((size_t) (sr * (decay * 2.0 + 1.0)), 0.0f), R = L; L[0] = R[0] = 1.0f; impulse (e, L, R);
            const double mid = rt60 (band (L, 1000)), low = rt60 (band (L, 100));
            std::printf ("%-11s decay %.1f s: measured %.2f s at 1 kHz, %.2f s at 100 Hz\n", names[t], decay, mid, low);
            check (mid > decay * 0.75 && mid < decay * 1.3, "decays as long as Decay says (mids)");
            check (low < mid * 0.95, "the lows die sooner than the mids (no mud)");
        }
    {   // low cut keeps the wet low end out
        SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; p.mix = 1.0f; p.duck = 0; p.lowCut = 250; e.setParams (p);
        std::vector<float> L ((size_t) (sr * 3), 0.0f), R = L; L[0] = R[0] = 1.0f; impulse (e, L, R);
        auto lo = band (L, 80), mid = band (L, 1000); double el = 0, em = 0; for (size_t i = 0; i < lo.size(); ++i) { el += lo[i] * lo[i]; em += mid[i] * mid[i]; }
        const double d = 10 * std::log10 (el / em); std::printf ("\nwet energy at 80 Hz vs 1 kHz with Low Cut 250 Hz: %.1f dB\n", d); check (d < -12, "Low Cut keeps the 808 range out of the room");
    }
    {   // stability: 10 s decay and freeze, hot noise in, then silence: bounded, finite, freeze holds its level
        SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; p.mix = 1.0f; p.decay = 10.0f; p.duck = 0; p.mod = 1.0f; e.setParams (p);
        std::mt19937 rng (1); std::uniform_real_distribution<float> u (-1, 1); std::vector<float> L ((size_t) sr * 2), R ((size_t) sr * 2);
        for (size_t i = 0; i < L.size(); ++i) { L[i] = i < 48000 ? u (rng) : 0.0f; R[i] = i < 48000 ? u (rng) : 0.0f; }
        impulse (e, L, R); p.freeze = true; e.setParams (p);
        std::vector<float> a ((size_t) sr * 4, 0.0f), b = a; impulse (e, a, b);
        auto rms = [] (const std::vector<float>& x, size_t s, size_t n) { double q = 0; for (size_t i = s; i < s + n; ++i) q += (double) x[i] * x[i]; return std::sqrt (q / n); };
        const double first = rms (a, 0, 48000), last = rms (a, a.size() - 48000, 48000); bool fin = true; float pk = 0; for (float v : a) { fin = fin && std::isfinite (v); pk = std::max (pk, std::abs (v)); }
        std::printf ("freeze: level after 1 s %.3f, after 4 s %.3f, peak %.2f\n", first, last, pk);
        check (fin && pk < 8.0f, "never blows up"); check (last > first * 0.7 && last < first * 1.3, "freeze holds the room");
    }
    {   // mono-safe: L+R of the wet keeps most of its energy
        SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; p.mix = 1.0f; p.duck = 0; e.setParams (p);
        std::vector<float> L ((size_t) (sr * 2), 0.0f), R = L; L[0] = R[0] = 1.0f; impulse (e, L, R);
        double s = 0, m = 0; for (size_t i = 0; i < L.size(); ++i) { s += 0.5 * ((double) L[i] * L[i] + (double) R[i] * R[i]); const double mm = 0.5 * (L[i] + R[i]); m += mm * mm; }
        const double d = 10 * std::log10 (m / s); std::printf ("mono sum of the tail: %.1f dB vs stereo\n", d); check (d > -6, "the tail survives in mono");
    }
    {   // ducking: while a loud voice plays, the wet is quieter than with Duck 0
        auto wetLevel = [] (float duck) { SpaceEngine e; e.prepare (sr); SpaceEngine::Params p; p.mix = 1.0f; p.duck = duck; e.setParams (p);
            std::vector<float> L ((size_t) sr * 2), R; for (size_t i = 0; i < L.size(); ++i) L[i] = 0.4f * (float) std::sin (2 * M_PI * 300 * i / sr); R = L; impulse (e, L, R);
            double q = 0; for (size_t i = 48000; i < L.size(); ++i) q += (double) L[i] * L[i]; return 10 * std::log10 (q); };
        const double d = wetLevel (0.6f) - wetLevel (0.0f); std::printf ("Duck 60 %% while the voice plays: wet %.1f dB\n", d); check (d < -5, "the room steps back while you rap");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

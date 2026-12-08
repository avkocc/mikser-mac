// De-Ess: does it take the S down gently and leave the voice alone?   g++ -O2 -std=c++17 -ISource/DeEss Tests/DeEssTest.cpp
#include "DeEssEngine.h"
#include <cstdio>
#include <random>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 48000.0;
// a "word": 300 ms of vowel (150 Hz buzz, darkened), then 150 ms of S (noise above 5 kHz), then 150 ms pause
struct Sig { std::vector<float> x; std::vector<int> kind; };   // kind 0 pause, 1 vowel, 2 s
static Sig words (float gain, int count = 6, float sLevel = 0.5f)
{
    Sig s; std::mt19937 rng (5); std::uniform_real_distribution<float> u (-1.0f, 1.0f); float lp = 0, hp1 = 0, hpx = 0, hp2 = 0, hpx2 = 0; double ph = 0;
    for (int wd = 0; wd < count; ++wd)
        for (int i = 0; i < (int) (0.6 * sr); ++i)
        {
            const double t = i / sr; float v = 0; int kind = 0;
            if (t < 0.30) { ph += 150.0 / sr; if (ph >= 1) ph -= 1; lp += ((float) (2 * ph - 1) - lp) * 0.12f; const float fade = (float) std::min ({ 1.0, t / 0.02, (0.30 - t) / 0.02 }); v = lp * 0.9f * fade; kind = 1; }
            else if (t < 0.45) { const float nz = u (rng); const float a = 0.55f; const float y1 = a * (hp1 + nz - hpx); hpx = nz; hp1 = y1; const float y2 = a * (hp2 + y1 - hpx2); hpx2 = y1; hp2 = y2; const float fade = (float) std::min ({ 1.0, (t - 0.30) / 0.01, (0.45 - t) / 0.01 }); v = y2 * sLevel * fade; kind = 2; }
            s.x.push_back (v * gain); s.kind.push_back (kind);
        }
    return s;
}
static std::vector<float> run (std::vector<float> x, float amount, float hz, float range, bool wide, bool listen, int* latency = nullptr, float* gr = nullptr)
{ DeEssEngine e; e.prepare (sr, 1); e.setParams (amount, hz, range, wide, listen); e.reset(); if (latency) *latency = e.getLatencySamples(); float mostGr = 0; for (size_t p = 0; p < x.size(); p += 128) { float* io[1] = { x.data() + p }; e.process (io, 1, (int) std::min<size_t> (128, x.size() - p)); mostGr = std::max (mostGr, e.getReductionDb()); } if (gr) *gr = mostGr; return x; }
static std::vector<float> top (const std::vector<float>& x) { std::vector<float> y (x.size()); const float g = std::tan (3.14159265f * 6500.0f / (float) sr), k = 1.41421356f, a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2; float s1 = 0, s2 = 0; for (size_t i = 0; i < x.size(); ++i) { const float v3 = x[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; y[i] = x[i] - k * v1 - v2; } return y; }
static double rmsDb (const std::vector<float>& x, const std::vector<int>& kind, int which, int shift) { double s = 0; long n = 0; for (size_t i = 0; i + (size_t) shift < x.size(); ++i) if (kind[i] == which && (i < 200 || kind[i - 200] == which) && (i + 200 >= kind.size() || kind[i + 200] == which)) { s += (double) x[i + (size_t) shift] * x[i + (size_t) shift]; ++n; } return 10 * std::log10 (s / std::max (1L, n) + 1e-20); }
int main()
{
    int lat = 0; const auto in = words (0.5f);
    const auto out = run (in.x, 0.5f, 6500.0f, 6.0f, false, false, &lat);
    const double sIn = rmsDb (top (in.x), in.kind, 2, 0), sOut = rmsDb (top (out), in.kind, 2, lat), allIn = rmsDb (in.x, in.kind, 2, 0), allOut = rmsDb (out, in.kind, 2, lat), vIn = rmsDb (in.x, in.kind, 1, 0), vOut = rmsDb (out, in.kind, 1, lat);
    std::printf ("default (Amount 50 %%, Range 6 dB): above 6.5 kHz the S goes from %.1f to %.1f dB (%.1f dB less; the whole S %.1f dB less), the vowel changes by %+.2f dB\n", sIn, sOut, sIn - sOut, allIn - allOut, vOut - vIn);
    check (sIn - sOut > 3.5 && sIn - sOut < 6.5, "the S comes down, but never more than Range");
    check (std::abs (vOut - vIn) < 0.15, "the vowel is left alone");
    // the same on a quiet take
    const auto quiet = words (0.05f); const auto qo = run (quiet.x, 0.5f, 6500.0f, 6.0f, false, false);
    const double qd = rmsDb (top (quiet.x), quiet.kind, 2, 0) - rmsDb (top (qo), quiet.kind, 2, lat);
    std::printf ("the same take 20 dB quieter: the S comes down %.1f dB\n", qd); check (std::abs (qd - (sIn - sOut)) < 0.6, "it does not care how loud the take is");
    // Range is a ceiling, Amount 0 is off
    float gr = 0; run (in.x, 1.0f, 6500.0f, 3.0f, false, false, nullptr, &gr); std::printf ("Amount 100 %%, Range 3 dB: most taken %.2f dB\n", gr); check (gr <= 3.01f && gr > 2.5f, "Range caps it");
    const auto offOut = run (in.x, 0.0f, 6500.0f, 6.0f, false, false); double d = 0; for (size_t i = 0; i + (size_t) lat < in.x.size(); ++i) d = std::max (d, (double) std::abs (offOut[i + (size_t) lat] - in.x[i])); check (d < 1e-6, "Amount 0 passes the voice untouched (only the 1.5 ms delay)");
    // gentle: the gain never moves faster than 1 dB per millisecond on the way down... measure the steepest step of the reduction
    { DeEssEngine e; e.prepare (sr, 1); e.setParams (0.7f, 6500.0f, 8.0f, false, false); e.reset(); auto x = in.x; float last = 0, steep = 0; for (size_t p = 0; p < x.size(); p += 8) { float* io[1] = { x.data() + p }; e.process (io, 1, 8); const float g = e.getReductionDb(); steep = std::max (steep, std::abs (g - last)); last = g; }
      std::printf ("fastest change of the dip: %.2f dB per 0.17 ms\n", steep); check (steep < 2.0f, "the dip comes in and goes out without a jump"); }
    // a bright vowel (buzz with lots of top, but with body) is not mistaken for an S
    { std::vector<float> x ((size_t) sr); double ph = 0; float lpv = 0; for (size_t i = 0; i < x.size(); ++i) { ph += 220.0 / sr; if (ph >= 1) ph -= 1; lpv += ((float) (2 * ph - 1) - lpv) * 0.33f; x[i] = lpv * 0.4f * (float) std::min (1.0, (double) i / (0.03 * sr)); } float g2 = 0; run (x, 0.5f, 6500.0f, 6.0f, false, false, nullptr, &g2); std::printf ("a bright buzzy vowel (top rolling off above 3 kHz, like a voice) at default: %.2f dB taken\n", g2); check (g2 < 0.5f, "bright vowels pass"); }
    // listen = exactly what is missing
    { const auto li = run (in.x, 0.5f, 6500.0f, 6.0f, false, true); double e2 = 0; for (size_t i = 0; i + (size_t) lat < in.x.size(); ++i) e2 = std::max (e2, (double) std::abs (in.x[i] - out[i + (size_t) lat] - li[i + (size_t) lat])); check (e2 < 1e-5, "Listen plays exactly what is taken out"); }
    // wide takes the whole voice down during the S
    { const auto wo = run (in.x, 0.5f, 6500.0f, 6.0f, true, false); check (sIn - rmsDb (wo, in.kind, 2, lat) > 3.5, "Wide works too"); }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

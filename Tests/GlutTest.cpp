// Glut offline (run at 192 kHz, the rate the plugin's 4x oversampling gives it): clean at Drive 0, harmonic recipe per type,
// loudness held while Drive goes up, Focus moves where it distorts but not the tone, Mix, bounded.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Glut Tests/GlutTest.cpp
#include "GlutEngine.h"
#include <cstdio>
#include <vector>
static const double sr = 192000.0, pi2 = 6.283185307179586;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }
static std::vector<float> tone (double hz, float amp, double secs = 1.0, double hz2 = 0, float amp2 = 0) { std::vector<float> x ((size_t) (secs * sr)); for (size_t i = 0; i < x.size(); ++i) x[i] = amp * (float) std::sin (pi2 * hz * (double) i / sr) + amp2 * (float) std::sin (pi2 * hz2 * (double) i / sr); return x; }
static void run (GlutEngine& e, std::vector<float>& x) { for (size_t p = 0; p < x.size(); p += 256) { float* io[1] = { x.data() + p }; e.process (io, 1, (int) std::min ((size_t) 256, x.size() - p)); } }
static double bin (const std::vector<float>& x, double hz) { double re = 0, im = 0; const int i0 = (int) (0.5 * sr), n = (int) (0.4 * sr); for (int i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (pi2 * i / n); re += x[(size_t) (i0 + i)] * w * std::cos (pi2 * hz * i / sr); im += x[(size_t) (i0 + i)] * w * std::sin (pi2 * hz * i / sr); } return 10 * std::log10 (re * re + im * im + 1e-30); }
static double rmsDb (const std::vector<float>& x) { double e = 0; const int i0 = (int) (0.5 * sr); for (size_t i = (size_t) i0; i < x.size(); ++i) e += (double) x[i] * x[i]; return 10 * std::log10 (e / (double) (x.size() - (size_t) i0) + 1e-30); }

int main()
{
    const char* names[3] = { "Tube", "Transistor", "Tape" };
    {   // Drive 0 = the input
        GlutEngine e; e.prepare (sr, 1); e.setParams (0, GlutEngine::Tube, 0.5f, 1, 0); e.reset(); auto x = tone (220, 0.5f); const auto ref = x; run (e, x);
        float d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, std::abs (x[i] - ref[i])); check (d == 0.0f, "Drive 0 = bit-identical");
    }
    double h2[3], h3[3];
    for (int t = 0; t < 3; ++t)
    {   // harmonic recipe at a medium setting
        GlutEngine e; e.prepare (sr, 1); e.setParams (0.5f, (GlutEngine::Type) t, 0, 1, 0); e.reset(); auto x = tone (200, 0.22f); run (e, x);
        const double f = bin (x, 200); h2[t] = bin (x, 400) - f; h3[t] = bin (x, 600) - f;
        std::printf ("%-10s Drive 50 %%, 200 Hz at -13 dBFS: 2nd harmonic %.1f dB, 3rd %.1f dB, 5th %.1f dB\n", names[t], h2[t], h3[t], bin (x, 1000) - f);
    }
    check (h2[0] > -45 && h2[0] > h3[0] + 3, "Tube: the 2nd harmonic leads");
    check (h2[1] < -70 && h3[1] > -45, "Transistor: odd harmonics only");
    check (h2[2] < -70 && h3[2] > -55, "Tape: odd harmonics only");
    {   // gentle where it matters: the default setting is a glow (about 1 % or less), and S sounds are not what gets distorted
        std::printf ("how much is added at Drive 25 %% (the default) / 50 %% / 100 %%, 300 Hz at -13 dBFS:");
        bool ok = true; double d25[3];
        for (int t = 0; t < 3; ++t) { std::printf ("  %s", names[t]); int k = 0; for (float d : { 0.25f, 0.5f, 1.0f }) { GlutEngine e; e.prepare (sr, 1); e.setParams (d, (GlutEngine::Type) t, 0, 1, 0); e.reset(); auto x = tone (300, 0.22f); run (e, x); double h = 0; for (int m = 2; m <= 7; ++m) h += std::pow (10.0, bin (x, 300.0 * m) / 10.0); const double thd = 10 * std::log10 (h) - bin (x, 300); std::printf (" %.0f", thd); if (k == 0) d25[t] = thd; ++k; } }
        std::printf (" dB\n"); for (int t = 0; t < 3; ++t) ok &= d25[t] < -36.0 && d25[t] > -75.0;
        check (ok, "the default is subtle: overtones at least 36 dB under the voice (under 2 %)");
        // an S sound: 7 kHz at the same level. What comes out in the audible band next to it (difference tones) must stay far down.
        double worst = -200; for (int t = 0; t < 3; ++t) { GlutEngine e; e.prepare (sr, 1); e.setParams (0.5f, (GlutEngine::Type) t, 0, 1, 0); e.reset(); auto x = tone (7000, 0.16f, 1.0, 7600, 0.16f); run (e, x); const double f = bin (x, 7000); for (double p : { 600.0, 1200.0, 6400.0, 8200.0 }) worst = std::max (worst, bin (x, p) - f); }
        std::printf ("two tones in the S range (7 and 7.6 kHz) at Drive 50 %%: strongest by-product %.1f dB under them\n", -worst);
        check (worst < -38.0, "S sounds stay clean (by-products at least 38 dB down at Drive 50 %)");
    }
    {   // loudness while Drive goes up
        bool ok = true; std::printf ("level of a -13 dBFS tone over Drive 10 / 40 / 70 / 100 %%:");
        for (int t = 0; t < 3; ++t) { std::printf ("  %s", names[t]); for (float d : { 0.1f, 0.4f, 0.7f, 1.0f }) { GlutEngine e; e.prepare (sr, 1); e.setParams (d, (GlutEngine::Type) t, 0, 1, 0); e.reset(); auto x = tone (300, 0.22f); const double in = rmsDb (x); run (e, x); const double diff = rmsDb (x) - in; std::printf (" %+.1f", diff); ok &= std::abs (diff) < 1.0; } }
        std::printf (" dB\n"); check (ok, "more Drive = more colour, not more level (within 1 dB)");
    }
    {   // Focus: two tones, 150 Hz and 5 kHz. Left: the low one distorts more. Right: the high one. The tones themselves keep their level.
        auto meas = [] (float focus) { GlutEngine e; e.prepare (sr, 1); e.setParams (0.45f, GlutEngine::Transistor, focus, 1, 0); e.reset(); auto x = tone (150, 0.12f, 1.0, 5000, 0.12f); run (e, x);
            struct R { double lowH, highH, lowF, highF; }; return R { bin (x, 450) - bin (x, 150), bin (x, 15000) - bin (x, 5000), bin (x, 150), bin (x, 5000) }; };
        const auto l = meas (-1), m = meas (0), r = meas (1);
        std::printf ("Focus left / middle / right: 3rd harmonic of the 150 Hz tone %.1f / %.1f / %.1f dB, of the 5 kHz tone %.1f / %.1f / %.1f dB\n", l.lowH, m.lowH, r.lowH, l.highH, m.highH, r.highH);
        std::printf ("   level of the tones themselves, left vs right: 150 Hz %+.1f dB, 5 kHz %+.1f dB\n", l.lowF - r.lowF, l.highF - r.highF);
        check (l.lowH > r.lowH + 6 && r.highH > l.highH + 6, "Focus moves the distortion between lows and highs");
        check (std::abs (l.lowF - r.lowF) < 4.0 && std::abs (l.highF - r.highF) < 4.0, "Focus shifts the tone only a little (the driven band gets denser, under 4 dB end to end)");
    }
    {   // Mix and bounds
        GlutEngine e; e.prepare (sr, 1); e.setParams (1, GlutEngine::Tube, 1, 0.0f, 0); e.reset(); auto x = tone (220, 0.5f); const auto ref = x; run (e, x);
        float d = 0; for (size_t i = (size_t) (0.3 * sr); i < x.size(); ++i) d = std::max (d, std::abs (x[i] - ref[i])); check (d < 1e-5f, "Mix 0 % = the input");
        bool ok = true; float worst = 0; for (int t = 0; t < 3; ++t) for (float f : { -1.0f, 0.0f, 1.0f }) { GlutEngine g; g.prepare (sr, 1); g.setParams (1, (GlutEngine::Type) t, f, 1, 0); g.reset(); auto y = tone (80, 1.0f, 1.0, 7000, 1.0f); run (g, y); for (float v : y) { ok &= std::isfinite (v); worst = std::max (worst, std::abs (v)); } }
        std::printf ("everything at maximum, input at +6 dBFS: largest sample %.2f\n", worst); check (ok && worst < 6.0f, "bounded");
    }
    std::printf ("\n%s\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED"); return fails ? 1 : 0;
}

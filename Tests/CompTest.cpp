// Mikser Comp: does it compress by the numbers, in time, cleanly – in all four characters?   g++ -O2 -std=c++17 -ISource/Comp Tests/CompTest.cpp
#include "CompEngine.h"
#include <cstdio>
#include <vector>
#include <random>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 48000.0;
static const char* names[] = { "Clean", "Punch", "Opto", "Glue" };

static std::vector<float> run (CompEngine& e, std::vector<float> x, std::vector<float>* grTrace = nullptr)
{
    std::vector<float> r = x;
    for (size_t p = 0; p < x.size(); p += 64) { const int n = (int) std::min<size_t> (64, x.size() - p); float* io[2] = { x.data() + p, r.data() + p }; e.process (io, 2, n); if (grTrace) grTrace->push_back (e.getReductionDb()); }
    return x;
}
static double rmsDb (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return 10 * std::log10 (s / (double) (b - a) + 1e-20); }

int main()
{
    for (int m = 0; m < CompEngine::numModels; ++m)
    {
        std::printf ("\n--- %s ---\n", names[m]);
        CompEngine::Params p; p.model = (CompEngine::Model) m; p.thresholdDb = -20; p.ratio = 4; p.kneeDb = 0; p.attackMs = 5; p.releaseMs = 100; p.autoGain = false; p.color = 0; p.mix = 1;
        {   // static: a steady 1 kHz sine 14 dB over the threshold should come down by about 14 * (1 - 1/4) = 10.5 dB
            CompEngine e; e.prepare (sr); e.setParams (p);
            std::vector<float> x ((size_t) (2 * sr)); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (float) std::sin (2 * M_PI * 1000 * i / sr);
            auto y = run (e, x); const double gr = rmsDb (x, (size_t) sr, x.size()) - rmsDb (y, (size_t) sr, y.size());
            const double want = CompEngine::gainReductionDb (-6.02f, -20, 4, e.effectiveKnee());
            std::printf ("sine 14 dB over, ratio 4: %.1f dB taken off (curve says %.1f)\n", gr, want);
            check (std::abs (gr - want) < (m == 1 ? 2.5 : 1.0), "compresses by the numbers");
        }
        {   // timing: level jumps 20 dB up, then back
            CompEngine e; e.prepare (sr); p.attackMs = 10; p.releaseMs = 200; e.setParams (p);
            std::vector<float> x ((size_t) (6 * sr)); for (size_t i = 0; i < x.size(); ++i) { const double t = i / sr; x[i] = (float) ((t > 1.0 && t < 2.0 ? 0.5 : 0.05) * std::sin (2 * M_PI * 1000 * t)); }
            std::vector<float> gr; run (e, x, &gr); const double blk = 64 / sr;
            const float top = gr[(size_t) (1.9 / blk)];
            int a = -1, r = -1; for (size_t i = (size_t) (1.0 / blk); i < gr.size(); ++i) { if (a < 0 && gr[i] > top * 0.63f) a = (int) i; if (i > (size_t) (2.0 / blk) && r < 0 && gr[i] < top * 0.37f) r = (int) i; }
            const double atkMs = (a * blk - 1.0) * 1000, relMs = (r * blk - 2.0) * 1000;
            std::printf ("attack set 10 ms -> %.1f ms to 63 %%, release set 200 ms -> %.0f ms to 37 %% (top %.1f dB)\n", atkMs, relMs, top);
            check (atkMs > 0.5 && atkMs < 40 && relMs > 30 && relMs < 3000, "attack and release behave like their settings");
        }
        {   // no latency, no change with Mix 0, nothing when bypassed, no NaN on silence and on hot noise
            CompEngine e; e.prepare (sr); p.mix = 0; e.setParams (p);
            std::mt19937 rng (5); std::uniform_real_distribution<float> u (-1, 1); std::vector<float> x (48000); for (auto& v : x) v = u (rng);
            auto y = run (e, x); double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (x[i] - y[i]));
            check (d < 1e-6, "Mix 0 = untouched, zero latency");
            p.mix = 1; p.active = false; e.reset(); e.setParams (p); y = run (e, x); d = 0; for (size_t i = 1000; i < x.size(); ++i) d = std::max (d, (double) std::abs (x[i] - y[i]));
            check (d < 1e-4, "bypass = untouched");
            p.active = true; p.color = 1; p.ratio = 30; p.thresholdDb = -40; e.reset(); e.setParams (p); for (auto& v : x) v *= 4.0f; y = run (e, x); bool fin = true; for (float v : y) fin = fin && std::isfinite (v);
            std::vector<float> z (48000, 0.0f); auto w = run (e, z); for (float v : w) fin = fin && std::isfinite (v) && std::abs (v) < 1e-3f;
            check (fin, "no NaN, silence stays silent");
            p.color = 0; p.ratio = 4; p.thresholdDb = -20;
        }
        {   // clean: with Color at 0 a sine under the threshold leaves no harmonics
            CompEngine e; e.prepare (sr); p.thresholdDb = -10; e.setParams (p);
            std::vector<float> x ((size_t) sr); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.1f * (float) std::sin (2 * M_PI * 1000 * i / sr);
            auto y = run (e, x); double re = 0, im = 0; for (size_t i = 24000; i < 48000; ++i) { re += y[i] * std::cos (2 * M_PI * 3000 * i / sr); im += y[i] * std::sin (2 * M_PI * 3000 * i / sr); }
            const double h3 = 20 * std::log10 (2 * std::sqrt (re * re + im * im) / 24000 / 0.1 + 1e-12);
            std::printf ("under the threshold, Color 0: 3rd harmonic %.0f dB\n", h3); check (h3 < -90, "clean when not working");
            p.thresholdDb = -20;
        }
    }
    {   // sidechain high-pass: an 808-like 50 Hz tone should make far less gain reduction with the filter at 150 Hz
        CompEngine::Params p; p.thresholdDb = -24; p.ratio = 4; p.attackMs = 5; p.releaseMs = 100; p.autoGain = false; p.color = 0;
        std::vector<float> x ((size_t) sr); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (float) std::sin (2 * M_PI * 50 * i / sr);
        CompEngine a; a.prepare (sr); a.setParams (p); std::vector<float> g1; run (a, x, &g1);
        p.scHighPassHz = 150; CompEngine b; b.prepare (sr); b.setParams (p); std::vector<float> g2; run (b, x, &g2);
        std::printf ("\n50 Hz bass: %.1f dB reduction, with sidechain high-pass at 150 Hz %.1f dB\n", g1.back(), g2.back());
        check (g2.back() < g1.back() * 0.5f, "the sidechain filter keeps the low end from pumping");
    }
    {   // auto gain brings a heavily compressed loud signal back near its old level
        CompEngine::Params p; p.thresholdDb = -24; p.ratio = 4; p.autoGain = true; p.color = 0;
        std::vector<float> x ((size_t) sr); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.5f * (float) std::sin (2 * M_PI * 440 * i / sr);
        CompEngine e; e.prepare (sr); e.setParams (p); auto y = run (e, x); const double diff = rmsDb (y, 24000, 48000) - rmsDb (x, 24000, 48000);
        std::printf ("auto gain on a loud signal: %.1f dB level change (without it about -13)\n", diff); check (std::abs (diff) < 7, "Auto Gain keeps the level roughly where it was");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

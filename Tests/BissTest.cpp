// Biss offline: clean when idle, ratios, attack / release times, memory in the release, All mode, stereo link, mix, stability.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Biss Tests/BissTest.cpp
#include "BissEngine.h"
#include <cstdio>
#include <vector>
static const double sr = 48000.0, pi2 = 6.283185307179586;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }
struct St { std::vector<float> l, r; };
static St tone (double hz, double secs, float amp) { St s; const int n = (int) (secs * sr); s.l.resize ((size_t) n); s.r.resize ((size_t) n); for (int i = 0; i < n; ++i) s.l[(size_t) i] = s.r[(size_t) i] = amp * (float) std::sin (pi2 * hz * i / sr); return s; }
static void run (BissEngine& e, St& s, std::vector<float>* gr = nullptr, int blk = 16)
{ for (size_t p = 0; p < s.l.size(); p += (size_t) blk) { const int n = (int) std::min ((size_t) blk, s.l.size() - p); float* io[2] = { s.l.data() + p, s.r.data() + p }; e.process (io, 2, n); if (gr) gr->push_back (e.getReductionDb()); } }
static double rmsDb (const std::vector<float>& x, double a, double z) { double e = 0; const int i0 = (int) (a * sr), i1 = (int) (z * sr); for (int i = i0; i < i1; ++i) e += (double) x[(size_t) i] * x[(size_t) i]; return 10 * std::log10 (e / (i1 - i0) + 1e-20); }
static float db (float g) { return 20 * std::log10 (g); }

int main()
{
    {   // quiet signal: nothing happens
        BissEngine e; e.prepare (sr, 2); e.setParams (0, 0, BissEngine::R4, 0.5f, 0.5f, 1);
        auto s = tone (220, 1, 0.02f); const auto ref = s; run (e, s);
        float d = 0; for (size_t i = 0; i < s.l.size(); ++i) d = std::max (d, std::abs (s.l[i] - ref.l[i]));
        std::printf ("quiet tone (-34 dBFS), Input 0: biggest difference %.2e, reduction %.2f dB\n", d, e.getReductionDb()); check (d < 1e-6f, "clean below the threshold");
    }
    {   // ratios: 10 dB more in → how much more out
        std::printf ("ratio measured between a tone at -8 and -2 dBFS (well above the threshold), slowest release:\n");
        const char* names[5] = { "4", "8", "12", "20", "All" }; double got[5];
        for (int r = 0; r < 5; ++r)
        {
            double out[2];
            for (int k = 0; k < 2; ++k) { BissEngine e; e.prepare (sr, 2); e.setParams (0, 0, (BissEngine::Ratio) r, 0.5f, 0.0f, 1); auto s = tone (1000, 2, std::pow (10.0f, (k ? -2.0f : -8.0f) / 20.0f)); run (e, s); out[k] = rmsDb (s.l, 1.5, 2.0); }
            got[r] = 6.0 / (out[1] - out[0]); std::printf ("   %-3s → %.1f : 1\n", names[r], got[r]);
        }
        check (std::abs (got[0] - 4) < 0.8 && std::abs (got[1] - 8) < 1.8 && std::abs (got[2] - 12) < 3 && got[3] > 14 && got[3] < 26, "ratios 4 / 8 / 12 / 20 are in the right place");
        const float c = BissEngine::curveDb (-6.0f, BissEngine::R4); BissEngine e; e.prepare (sr, 2); e.setParams (0, 0, BissEngine::R4, 1, 0, 1); auto s = tone (1000, 3, 0.5f); std::vector<float> gr; run (e, s, &gr);
        std::printf ("tone at -6 dBFS, ratio 4, slow release: %.1f dB reduction (curve says %.1f)\n", gr.back(), c); check (std::abs (gr.back() - c) < 0.6f, "steady reduction matches the curve");
    }
    {   // attack: time until 2/3 of the reduction is there, after a jump from quiet to loud
        std::printf ("attack (time to 63 %% of the final reduction), ratio 4:\n"); float t[3]; int k = 0;
        for (float knob : { 0.0f, 0.5f, 1.0f })
        {
            BissEngine e; e.prepare (sr, 2); e.setParams (0, 0, BissEngine::R4, knob, 0.0f, 1);
            auto q = tone (5000, 0.2, 0.01f); run (e, q); auto s = tone (5000, 0.2, 0.7f); std::vector<float> gr; run (e, s, &gr, 1);
            const float fin = gr.back(); size_t i = 0; while (i < gr.size() && gr[i] < 0.63f * fin) ++i;
            t[k++] = 1000.0f * (float) i / (float) sr; std::printf ("   knob %.0f %% (%.2f ms nominal) → %.2f ms\n", knob * 100, BissEngine::attackMs (knob), t[k - 1]);
        }
        check (t[0] > t[1] && t[1] > t[2] && t[2] < 0.15f && t[0] < 1.5f, "attack runs from under a millisecond down to a few samples");
    }
    {   // release: after a short hit and after a long loud stretch
        auto rel = [] (double holdSecs, float knob, BissEngine::Ratio r)
        {
            BissEngine e; e.prepare (sr, 2); e.setParams (0, 0, r, 0.7f, knob, 1);
            auto loud = tone (1000, holdSecs, 0.7f); run (e, loud); const float start = e.getReductionDb();
            auto quiet = tone (1000, 3.0, 0.005f); std::vector<float> gr; run (e, quiet, &gr, 1);
            size_t i = 0; while (i < gr.size() && gr[i] > 0.37f * start) ++i; return 1000.0f * (float) i / (float) sr;
        };
        const float shortFast = rel (0.02, 1.0f, BissEngine::R4), longFast = rel (3.0, 1.0f, BissEngine::R4), shortSlow = rel (0.02, 0.0f, BissEngine::R4), longSlow = rel (3.0, 0.0f, BissEngine::R4);
        std::printf ("release (time back to 37 %%): fastest knob %.0f ms after a 20 ms hit, %.0f ms after 3 s of loud; slowest knob %.0f / %.0f ms\n", shortFast, longFast, shortSlow, longSlow);
        check (longFast > shortFast * 1.5f && longSlow > shortSlow * 1.5f, "release remembers: long loud passages let go slower");
        check (shortFast < 60 && longSlow > 400 && longSlow < 1500, "release range roughly 50 ms to 1.1 s");
        const float allRel = rel (3.0, 0.5f, BissEngine::All), r20 = rel (3.0, 0.5f, BissEngine::R20);
        std::printf ("All mode release %.0f ms vs ratio 20 %.0f ms\n", allRel, r20); check (allRel < r20 * 0.7f, "All lets go faster");
    }
    {   // All mode: more harmonics
        double thd[2]; int k = 0;
        for (auto r : { BissEngine::R4, BissEngine::All })
        {
            BissEngine e; e.prepare (sr, 2); e.setParams (12, 0, r, 0.5f, 0.5f, 1); auto s = tone (200, 2, 0.5f); run (e, s);
            double f = 0, h = 0; const int i0 = (int) sr, n = (int) sr;
            auto bin = [&] (double hz) { double re = 0, im = 0; for (int i = 0; i < n; ++i) { re += s.l[(size_t) (i0 + i)] * std::cos (pi2 * hz * i / sr); im += s.l[(size_t) (i0 + i)] * std::sin (pi2 * hz * i / sr); } return re * re + im * im; };
            f = bin (200); for (int m = 2; m <= 6; ++m) h += bin (200.0 * m); thd[k++] = 10 * std::log10 (h / f);
        }
        std::printf ("harmonics on a hot 200 Hz tone: ratio 4 %.1f dB, All %.1f dB (relative to the tone)\n", thd[0], thd[1]); check (thd[1] > thd[0] + 6 && thd[0] < -30, "All is dirtier, ratio 4 stays fairly clean");
    }
    {   // link, mix, input/output, stability with silly settings
        BissEngine e; e.prepare (sr, 2); e.setParams (6, 0, BissEngine::R8, 0.5f, 0.5f, 1);
        St s = tone (500, 1, 0.5f); for (auto& v : s.r) v *= 0.1f; const St in = s; run (e, s);
        const double dl = rmsDb (s.l, 0.5, 1) - rmsDb (in.l, 0.5, 1), dr = rmsDb (s.r, 0.5, 1) - rmsDb (in.r, 0.5, 1);
        std::printf ("loud left, quiet right: left %+.1f dB, right %+.1f dB\n", dl, dr); check (std::abs (dl - dr) < 0.3, "both sides move together (stereo picture stays)");
        BissEngine m; m.prepare (sr, 2); m.setParams (20, -3, BissEngine::R20, 1, 1, 0.0f); St d = tone (500, 0.5, 0.5f); const St ref = d; run (m, d);
        float diff = 0; for (size_t i = 0; i < d.l.size(); ++i) diff = std::max (diff, std::abs (d.l[i] - ref.l[i])); check (diff < 1e-6f, "Mix 0 % = the input");
        bool finite = true; float worst = 0;
        for (double srr : { 44100.0, 96000.0, 192000.0 }) for (int r = 0; r < 5; ++r)
        { BissEngine x; x.prepare (srr, 2); x.setParams (40, 0, (BissEngine::Ratio) r, 1, 1, 1); St t = tone (60, 0.5, 1.0f); for (size_t i = 0; i < t.l.size(); i += 997) t.l[i] = 4.0f; run (x, t, nullptr, 64); for (float v : t.l) { finite &= std::isfinite (v); worst = std::max (worst, std::abs (v)); } }
        std::printf ("Input +40 dB, fastest times, spikes, 44.1 / 96 / 192 kHz, all ratios: largest sample %.2f (%.1f dBFS)\n", worst, db (worst)); check (finite && worst < 8.0f, "stable at any setting");
    }
    std::printf ("\n%s\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED"); return fails ? 1 : 0;
}

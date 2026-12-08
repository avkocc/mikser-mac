// Ton offline: lands on the note, respects key and scale, flattens vibrato when fast and keeps it when slow, leaves noise alone,
// clean hops, follows a slide in steps, low and high voices, cost.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Ton Tests/TonTest.cpp
#include "TonEngine.h"
#include <cstdio>
#include <complex>
#include <chrono>
#include <random>
#if defined (__SSE2__) || defined (_M_X64)
 #include <xmmintrin.h>
#endif
static const double pi2 = 6.283185307179586;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }
static double hzOf (double midi) { return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0); }
static double midiOf (double hz) { return 69.0 + 12.0 * std::log2 (hz / 440.0); }
static const char* nameOf (int midi) { static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; static char b[24]; std::snprintf (b, sizeof b, "%s%d", n[((midi % 12) + 12) % 12], midi / 12 - 1); return b; }

// voice-like: harmonics with two formant bumps; freq(t) given per sample
template <typename F> static std::vector<float> voice (double sr, double secs, F hzAt, bool pureSine = false)
{
    std::vector<float> x ((size_t) (secs * sr)); double ph = 0;
    for (size_t i = 0; i < x.size(); ++i) { const double f = hzAt ((double) i / sr); ph += f / sr; double v = 0; if (pureSine) v = std::sin (pi2 * ph); else for (int h = 1; h <= 14 && f * h < 6000; ++h) { const double fr = f * h, g = 1.0 / h * (1.0 + 2.5 * std::exp (-std::pow ((fr - 650) / 180, 2)) + 2.0 * std::exp (-std::pow ((fr - 1500) / 300, 2))); v += g * std::sin (pi2 * ph * h); } x[i] = (float) (0.15 * v); }
    return x;
}
static std::vector<float> run (double sr, std::vector<float> x, int key, TonEngine::Scale sc, float speed, float amount, int blk = 128, std::vector<float>* targets = nullptr)
{
    TonEngine e; e.prepare (sr, 1); e.setParams (key, sc, speed, amount); e.reset();
    for (size_t p = 0; p < x.size(); p += (size_t) blk) { float* io[1] = { x.data() + p }; e.process (io, 1, (int) std::min ((size_t) blk, x.size() - p)); if (targets) targets->push_back (e.getTargetNote()); }
    return x;
}
// pitch of a stretch, from the spacing of the harmonics' strongest line (long window)
static double pitchHz (const std::vector<float>& x, double sr, double from, double lo, double hi)
{
    const int N = 1 << 16; std::vector<std::complex<double>> a ((size_t) N); const int i0 = (int) (from * sr);
    for (int i = 0; i < N; ++i) { const double wv = 0.35875 - 0.48829 * std::cos (pi2 * i / N) + 0.14128 * std::cos (2 * pi2 * i / N) - 0.01168 * std::cos (3 * pi2 * i / N); a[(size_t) i] = x[(size_t) (i0 + i)] * wv; }
    for (int i = 1, j = 0; i < N; ++i) { int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
    for (int len = 2; len <= N; len <<= 1) { const std::complex<double> wl = std::polar (1.0, -pi2 / len); for (int i = 0; i < N; i += len) { std::complex<double> w = 1; for (int j = 0; j < len / 2; ++j) { const auto u = a[(size_t) (i + j)], v = a[(size_t) (i + j + len / 2)] * w; a[(size_t) (i + j)] = u + v; a[(size_t) (i + j + len / 2)] = u - v; w *= wl; } } }
    int best = (int) (lo * N / sr); for (int k = best; k < (int) (hi * N / sr); ++k) if (std::norm (a[(size_t) k]) > std::norm (a[(size_t) best])) best = k;
    const double p0 = std::log (std::norm (a[(size_t) best - 1])), p1 = std::log (std::norm (a[(size_t) best])), p2 = std::log (std::norm (a[(size_t) best + 1]));
    return (best + 0.5 * (p0 - p2) / (p0 - 2 * p1 + p2)) * sr / N;
}
// pitch track of a sine-like signal from its upward zero crossings, in cents relative to refHz
static std::vector<double> track (const std::vector<float>& x, double sr, double from, double to, double refHz)
{ std::vector<double> c; double last = -1; for (int i = (int) (from * sr); i < (int) (to * sr); ++i) if (x[(size_t) i - 1] < 0 && x[(size_t) i] >= 0) { const double t = i - 1 + (double) -x[(size_t) i - 1] / (x[(size_t) i] - x[(size_t) i - 1]); if (last > 0) c.push_back (1200 * std::log2 (sr / (t - last) / refHz)); last = t; } return c; }

int main()
{
   #if defined (__SSE2__) || defined (_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);
   #endif
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n===== %.0f Hz =====\n", sr);
        {   // lands on the note (chromatic, hard)
            struct C { double in; bool sine; }; bool ok = true; std::printf ("hard, chromatic:");
            for (C c : { C { 225.0, true }, C { 225.0, false }, C { 99.0, false }, C { 151.0, false }, C { 318.0, false }, C { 452.0, false }, C { 610.0, false } })
            {
                auto y = run (sr, voice (sr, 3.0, [&] (double) { return c.in; }, c.sine), 0, TonEngine::Chromatic, 0, 1);
                const int tn = (int) std::lround (midiOf (c.in)); const double out = pitchHz (y, sr, 1.0, hzOf (tn) * 0.94, hzOf (tn) * 1.06), err = 1200 * std::log2 (out / hzOf (tn));
                std::printf ("  %.0f Hz%s → %.2f Hz (%s %+.1f ct)", c.in, c.sine ? " sine" : "", out, nameOf (tn), err); ok &= std::abs (err) < 2.5;
            }
            std::printf ("\n"); check (ok, "sung notes land on the nearest note within 2.5 cents");
        }
        {   // key and scale: 207 Hz is G#3. Not in C major → G3. In A major (G# is the 7th) → stays G#3.
            auto in = voice (sr, 3.0, [] (double) { return 207.0; });
            const double c = pitchHz (run (sr, in, 0, TonEngine::Major, 0, 1), sr, 1.0, 180, 235), a = pitchHz (run (sr, in, 9, TonEngine::Major, 0, 1), sr, 1.0, 180, 235), p = pitchHz (run (sr, in, 9, TonEngine::MinorPenta, 0, 1), sr, 1.0, 180, 235);
            std::printf ("207 Hz: in C major → %.1f Hz, in A major → %.1f Hz, in A minor pentatonic → %.1f Hz\n", c, a, p);
            check (std::abs (c - 196.0) < 0.6 && std::abs (a - 207.65) < 0.6 && (std::abs (p - 196.0) < 0.6 || std::abs (p - 220.0) < 0.6), "only notes of the chosen key and scale");
        }
        {   // vibrato +-40 cents at 5.5 Hz around a slightly flat A3
            auto in = voice (sr, 4.0, [] (double t) { return 218.0 * std::pow (2.0, 40.0 / 1200.0 * std::sin (pi2 * 5.5 * t)); }, true);
            auto spread = [&] (float speed) { const auto tr = track (run (sr, in, 0, TonEngine::Chromatic, speed, 1), sr, 1.5, 3.8, 220.0); double lo = 1e9, hi = -1e9, mean = 0; for (double c : tr) { lo = std::min (lo, c); hi = std::max (hi, c); mean += c; } return std::pair<double, double> { hi - lo, mean / (double) tr.size() }; };
            const auto hard = spread (0), mid = spread (40), slow = spread (250);
            std::printf ("vibrato of 80 cents top to bottom: Speed 0 ms leaves %.0f, 40 ms leaves %.0f, 250 ms leaves %.0f cents; average pitch off by %+.1f / %+.1f / %+.1f cents\n", hard.first, mid.first, slow.first, hard.second, mid.second, slow.second);
            check (hard.first < 30 && slow.first > 55 && mid.first > hard.first, "fast flattens the vibrato, slow keeps it");
            check (std::abs (hard.second) < 3 && std::abs (slow.second) < 6, "the average lands on the note at any speed");
        }
        {   // noise has no pitch → comes out as it went in (only later)
            std::mt19937 rng (5); std::uniform_real_distribution<float> u (-0.3f, 0.3f); std::vector<float> in ((size_t) (2 * sr)); for (auto& v : in) v = u (rng);
            const auto y = run (sr, in, 0, TonEngine::Chromatic, 0, 1); TonEngine e; e.prepare (sr, 1); const int lat = e.getLatencySamples();
            double d = 0, s = 0; for (size_t i = (size_t) sr / 2; i < in.size(); ++i) { d += std::pow ((double) y[i] - in[i - (size_t) lat], 2); s += (double) in[i] * in[i]; }
            std::printf ("noise: difference to the input (shifted by the %d samples = %.1f ms of latency) %.1f dB\n", lat, 1000.0 * lat / sr, 10 * std::log10 (d / s + 1e-30));
            check (10 * std::log10 (d / s + 1e-30) < -60, "noise, breath, S sounds pass untouched");
            const auto z = run (sr, voice (sr, 2.0, [] (double) { return 225.0; }), 0, TonEngine::Chromatic, 0, 0.0f); const auto ref = voice (sr, 2.0, [] (double) { return 225.0; });
            d = 0; s = 0; for (size_t i = (size_t) sr / 2; i < ref.size(); ++i) { d += std::pow ((double) z[i] - ref[i - (size_t) lat], 2); s += (double) ref[i] * ref[i]; }
            check (10 * std::log10 (d / s + 1e-30) < -60, "Amount 0 % = the input, only later");
        }
        {   // hops: a voice moved by about 45 cents must stay a clean set of harmonics
            bool ok = true; std::printf ("noise between the harmonics after a 45 cent move:");
            for (double f : { 107.0, 226.0, 453.0 })
            {
                const auto y = run (sr, voice (sr, 4.0, [&] (double) { return f; }), 0, TonEngine::Chromatic, 0, 1); const double f0 = pitchHz (y, sr, 1.0, f * 0.9, f * 1.1);
                const int N = 1 << 16, i0 = (int) sr; double harm = 0, rest = 0;
                for (double probe = 150; probe < 5000; probe += 7.3) { double re = 0, im = 0; for (int i = 0; i < N; i += 1) { const double wv = 0.5 - 0.5 * std::cos (pi2 * i / N); re += y[(size_t) (i0 + i)] * wv * std::cos (pi2 * probe * i / sr); im += y[(size_t) (i0 + i)] * wv * std::sin (pi2 * probe * i / sr); } const double d = std::abs (probe / f0 - std::round (probe / f0)) * f0; if (d > 12) rest += re * re + im * im; }
                for (int h = 1; f0 * h < 5000; ++h) { double re = 0, im = 0; for (int i = 0; i < N; ++i) { const double wv = 0.5 - 0.5 * std::cos (pi2 * i / N); re += y[(size_t) (i0 + i)] * wv * std::cos (pi2 * f0 * h * i / sr); im += y[(size_t) (i0 + i)] * wv * std::sin (pi2 * f0 * h * i / sr); } harm += re * re + im * im; }
                const double db = 10 * std::log10 (rest / harm + 1e-30); std::printf ("  %.0f Hz %.1f dB", f, db); ok &= db < -30;
                if (sr > 50000) break;
            }
            std::printf ("\n"); check (ok, "hops are clean");
        }
        {   // a slide from G3 to B3 over 3 s, chromatic, hard: comes out as steps
            auto in = voice (sr, 4.0, [] (double t) { return hzOf (55.0 + std::min (1.0, t / 3.0) * 4.0); }, true);
            const auto tr = track (run (sr, in, 0, TonEngine::Chromatic, 0, 1), sr, 0.5, 3.9, hzOf (55)); int onNote = 0; for (double c : tr) { const double off = std::abs (c - 100.0 * std::round (c / 100.0)); if (off < 12) ++onNote; }
            std::printf ("slide G3 → B3: %.0f %% of the cycles are within 12 cents of a note\n", 100.0 * onNote / (double) tr.size()); check (onNote > 0.85 * (double) tr.size(), "a slide comes out in steps");
        }
        {   // 0.3 fine controls
            auto adv = [&] (std::vector<float> x, float speed, float trans, float tolC, float tolMs, float vib, TonEngine::Range rg, float ref, int notes, TonEngine::Scale sc = TonEngine::Chromatic)
            { TonEngine e; e.prepare (sr, 1); e.setAdvanced (trans, tolC, tolMs, vib, rg, ref, notes); e.setParams (0, sc, speed, 1); e.reset(); for (size_t p = 0; p < x.size(); p += 128) { float* io[1] = { x.data() + p }; e.process (io, 1, (int) std::min ((size_t) 128, x.size() - p)); } return x; };
            // reference 432: a voice at 440 Hz is pulled down to 432
            const double r = pitchHz (adv (voice (sr, 3.0, [] (double) { return 440.0; }), 0, 0, 18, 12, 0, TonEngine::Generic, 432.0f, 0), sr, 1.0, 400, 470);
            std::printf ("reference 432 Hz: 440 Hz comes out at %.2f Hz\n", r); check (std::abs (r - 432.0) < 0.8, "the reference pitch moves the notes");
            // own notes: only A and B allowed, the voice sings an A# that leans up → B
            const double cu = pitchHz (adv (voice (sr, 3.0, [] (double) { return hzOf (58.2); }), 0, 0, 18, 12, 0, TonEngine::Generic, 440.0f, (1 << 9) | (1 << 11)), sr, 1.0, 200, 270);
            std::printf ("only A and B allowed: A#3 +20 cents comes out at %.2f Hz (B3 = %.2f)\n", cu, hzOf (59)); check (std::abs (1200 * std::log2 (cu / hzOf (59))) < 3.0, "own note selection is respected");
            // range: every voice type still lands a note from the middle of its range
            bool ok = true; struct V { TonEngine::Range r; double hz; };
            for (V v : { V { TonEngine::Bass, 98.0 }, V { TonEngine::Baritone, 131.0 }, V { TonEngine::Tenor, 175.0 }, V { TonEngine::Alto, 262.0 }, V { TonEngine::Soprano, 392.0 } })
            { const int tn = (int) std::lround (midiOf (v.hz * 1.012)); const double o = pitchHz (adv (voice (sr, 3.0, [&] (double) { return v.hz * 1.012; }), 0, 0, 18, 12, 0, v.r, 440.0f, 0), sr, 1.0, hzOf (tn) * 0.94, hzOf (tn) * 1.06); ok &= std::abs (1200 * std::log2 (o / hzOf (tn))) < 2.5; }
            check (ok, "all five voice ranges land their notes");
            // vibrato keep: +-40 cents at 5.5 Hz around a flat A3, Speed 0
            auto vin = voice (sr, 4.0, [] (double t) { return 218.0 * std::pow (2.0, 40.0 / 1200.0 * std::sin (pi2 * 5.5 * t)); }, true);
            auto spread = [&] (float keep) { const auto tr = track (adv (vin, 0, 0, 18, 12, keep, TonEngine::Generic, 440.0f, 0), sr, 1.5, 3.8, 220.0); double lo = 1e9, hi = -1e9, mean = 0; for (double c : tr) { lo = std::min (lo, c); hi = std::max (hi, c); mean += c; } return std::pair<double, double> { hi - lo, mean / (double) tr.size() }; };
            const auto off = spread (0.0f), full = spread (1.0f);
            std::printf ("vibrato keep (80 cents in, voice 16 cents flat): keep 0 %% leaves %.0f cents, keep 100 %% leaves %.0f cents, centre off by %+.1f / %+.1f cents\n", off.first, full.first, off.second, full.second);
            check (off.first < 25 && full.first > 50 && std::abs (full.second) < 6, "vibrato keep: the wobble stays, the centre is corrected");
            // transition: a jump from A3 to B3 at t = 1 s. Slow transition = still on the way after 60 ms, fast = already there
            auto jin = voice (sr, 3.0, [] (double t) { return t < 1.0 ? 222.0 : 249.0; }, true);
            auto at = [&] (float trans) { const auto tr = track (adv (jin, 0, trans, 18, 12, 0, TonEngine::Generic, 440.0f, 0), sr, 1.0 + 0.02 + 0.07, 1.0 + 0.02 + 0.10, hzOf (59)); double m = 0; for (double c : tr) m += c; return m / (double) std::max<size_t> (1, tr.size()); };
            const double fast = at (0.0f), slow = at (200.0f);
            std::printf ("transition, 80 ms after a jump A3 → B3: 0 ms is %+.0f cents from B3, 200 ms is %+.0f cents\n", fast, slow);
            check (std::abs (fast) < 8 && std::abs (slow) > 6, "Transition sets how fast a note change arrives");
            // tolerance: the voice dips 60 cents towards the lower note for 60 ms. Strict (0 ct / 4 ms) flips the target, tolerant (40 ct / 120 ms) does not
            auto din = voice (sr, 3.0, [] (double t) { return hzOf (57.0 - ((t > 1.5 && t < 1.56) ? 0.62 : 0.0)); }, true);
            auto flips = [&] (float c, float ms) { TonEngine e; e.prepare (sr, 1); e.setAdvanced (0, c, ms, 0, TonEngine::Generic, 440.0f, 0); e.setParams (0, TonEngine::Chromatic, 0, 1); e.reset(); auto x = din; int n = 0; float last = -1; for (size_t p = (size_t) sr; p < x.size(); p += 64) { float* io[1] = { x.data() + p }; e.process (io, 1, (int) std::min ((size_t) 64, x.size() - p)); const float tg = e.getTargetNote(); if (tg >= 0 && last >= 0 && tg != last) ++n; if (tg >= 0) last = tg; } return n; };
            const int strict = flips (0.0f, 4.0f), tolerant = flips (40.0f, 120.0f);
            std::printf ("a 60 ms slip of 62 cents: strict changes the note %d times, tolerant %d times\n", strict, tolerant); check (strict >= 2 && tolerant == 0, "Tolerance ignores short slips");
        }
        {   // cost
            auto in = voice (sr, 10.0, [] (double t) { return 180.0 + 30 * std::sin (t); }); const auto t0 = std::chrono::steady_clock::now(); run (sr, in, 0, TonEngine::Major, 20, 1);
            const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count(); std::printf ("CPU: 10 s in %.2f s (%.1f %% of one core)\n", sec, sec * 10);
        }
    }
    std::printf ("\n%s\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED"); return fails ? 1 : 0;
}

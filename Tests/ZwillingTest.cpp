// Zwilling offline: the twins are at the right pitch and the right distance, no clicks at the jumps, Amount 0 = input, Direct off = twins only, mono sum is fine.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Zwilling Tests/ZwillingTest.cpp
#include "ZwillingEngine.h"
#include <cstdio>
#include <complex>
static const double sr = 48000.0, pi2 = 6.283185307179586;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }
struct St { std::vector<float> l, r; St (double secs) : l ((size_t) (secs * sr), 0.0f), r ((size_t) (secs * sr), 0.0f) {} };
static void run (ZwillingEngine& e, St& s, int blk = 64) { for (size_t p = 0; p < s.l.size(); p += (size_t) blk) { const int n = (int) std::min ((size_t) blk, s.l.size() - p); float* io[2] = { s.l.data() + p, s.r.data() + p }; e.process (io, 2, n); } }
// a voice-like wave: 140 Hz buzz with a few formant-ish harmonics
static void voice (St& s, double hz = 140.0) { for (size_t i = 0; i < s.l.size(); ++i) { double v = 0; for (int h = 1; h <= 12; ++h) v += std::sin (pi2 * hz * h * (double) i / sr) / h * (h == 5 || h == 9 ? 2.5 : 1.0); s.l[i] = s.r[i] = (float) (0.12 * v); } }
static std::vector<double> spectrum (const std::vector<float>& x, int from, int N)
{
    std::vector<std::complex<double>> a ((size_t) N); for (int i = 0; i < N; ++i) { const double wv = 0.35875 - 0.48829 * std::cos (pi2 * i / N) + 0.14128 * std::cos (2 * pi2 * i / N) - 0.01168 * std::cos (3 * pi2 * i / N); a[(size_t) i] = x[(size_t) (from + i)] * wv; }
    for (int i = 1, j = 0; i < N; ++i) { int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
    for (int len = 2; len <= N; len <<= 1) { const std::complex<double> wl = std::polar (1.0, -pi2 / len); for (int i = 0; i < N; i += len) { std::complex<double> w = 1; for (int j = 0; j < len / 2; ++j) { const auto u = a[(size_t) (i + j)], v = a[(size_t) (i + j + len / 2)] * w; a[(size_t) (i + j)] = u + v; a[(size_t) (i + j + len / 2)] = u - v; w *= wl; } } }
    std::vector<double> p ((size_t) N / 2); for (int k = 0; k < N / 2; ++k) p[(size_t) k] = std::norm (a[(size_t) k]); return p;
}
static double peakHz (const std::vector<double>& p, int N, double lo, double hi) { int best = (int) (lo * N / sr); for (int k = best; k < (int) (hi * N / sr); ++k) if (p[(size_t) k] > p[(size_t) best]) best = k; const double a = std::log (p[(size_t) best - 1]), b = std::log (p[(size_t) best]), c = std::log (p[(size_t) best + 1]); return (best + 0.5 * (a - c) / (a - 2 * b + c)) * sr / N; }

int main()
{
    const int N = 1 << 18;   // 5.5 s
    {   // pitch of the twins: left down, right up, by the set cents
        ZwillingEngine e; e.prepare (sr); e.setParams (0, 12, 18, 0, 1, false, false); e.reset();
        St s (8.0); for (size_t i = 0; i < s.l.size(); ++i) s.l[i] = s.r[i] = 0.3f * (float) std::sin (pi2 * 1000.0 * (double) i / sr); run (e, s);
        const double fl = peakHz (spectrum (s.l, (int) sr, N), N, 950, 1050), fr = peakHz (spectrum (s.r, (int) sr, N), N, 950, 1050);
        const double cl = 1200 * std::log2 (fl / 1000), cr = 1200 * std::log2 (fr / 1000);
        std::printf ("Detune 12, Drift 0, 1 kHz tone: left twin %.2f Hz (%+.2f cents), right twin %.2f Hz (%+.2f cents)\n", fl, cl, fr, cr);
        check (std::abs (cl + 12) < 0.3 && std::abs (cr - 12) < 0.3, "twins are detuned by the set amount, one down, one up");
    }
    {   // distance: Detune 0 / Drift 0 → a pure delay, measured with a click
        ZwillingEngine e; e.prepare (sr); e.setParams (0, 0, 20, 0, 1, false, false); e.reset();
        St s (0.5); s.l[4800] = s.r[4800] = 1.0f; run (e, s);
        auto first = [] (const std::vector<float>& x) { size_t b = 0; for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i]) > std::abs (x[b])) b = i; return ((double) b - 4800) / sr * 1000; };
        const double dl = first (s.l), dr = first (s.r); std::printf ("Delay 20 ms: left twin %.1f ms late, right twin %.1f ms late\n", dl, dr);
        check (std::abs (dl - 20) < 0.2 && std::abs (dr - 27) < 0.2, "twins arrive at the set distance (right one a third later)");
    }
    {   // jumps: on a voice-like wave nothing may click. Compare the dirt between the harmonics with the plain delay (Detune 0).
        auto dirt = [&] (float cents, double hz) { ZwillingEngine e; e.prepare (sr); e.setParams (0, cents, 18, 0, 1, false, false); e.reset(); St s (8.0); voice (s, hz); run (e, s);
            const auto p = spectrum (s.l, (int) sr, N); double harm = 0, rest = 0; const double f0 = hz * std::pow (2.0, -cents / 1200.0);
            for (int k = (int) (200.0 * N / sr); k < (int) (8000.0 * N / sr); ++k) { const double f = k * sr / N, d = std::abs (f / f0 - std::round (f / f0)) * f0; (d < 6.0 ? harm : rest) += p[(size_t) k]; } return 10 * std::log10 (rest / harm + 1e-30); };
        const double plain = dirt (0, 140), up = dirt (12, 140), big = dirt (25, 97), high = dirt (9, 310);
        std::printf ("energy between the harmonics (jump noise), relative to the voice: plain delay %.1f dB; Detune 12 on 140 Hz %.1f dB; Detune 25 on 97 Hz %.1f dB; Detune 9 on 310 Hz %.1f dB\n", plain, up, big, high);
        check (up < -38 && big < -34 && high < -38, "jumps are clean (at least 34 dB under the voice)");
    }
    {   // Amount 0 = input; Direct off = no dry; 4 voices louder than 2; mono sum does not cancel
        ZwillingEngine e; e.prepare (sr); e.setParams (-60, 9, 18, 0.4f, 1, true, true); e.reset(); St s (2.0); voice (s); const St ref = s; run (e, s);
        float d = 0; for (size_t i = 0; i < s.l.size(); ++i) d = std::max (d, std::abs (s.l[i] - ref.l[i])); check (d == 0.0f, "Amount all the way down = the input, bit for bit");
        auto rms = [] (const std::vector<float>& x, double a, double z) { double en = 0; for (int i = (int) (a * sr); i < (int) (z * sr); ++i) en += (double) x[(size_t) i] * x[(size_t) i]; return 10 * std::log10 (en / ((z - a) * sr) + 1e-20); };
        auto twins = [&] (bool four) { ZwillingEngine x; x.prepare (sr); x.setParams (0, 9, 18, 0.4f, 1, four, false); x.reset(); St t (6.0); voice (t); run (x, t); std::vector<float> mono (t.l.size()); for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (t.l[i] + t.r[i]); return std::pair<double, double> { rms (t.l, 1, 6), rms (mono, 1, 6) }; };
        const auto two = twins (false), four = twins (true); const double dry = rms (ref.l, 1, 2);
        std::printf ("twins only: 2 voices %.1f dB per side, 4 voices %.1f dB; in mono %.1f / %.1f dB (dry voice %.1f dB)\n", two.first, four.first, two.second, four.second, dry);
        check (four.first > two.first + 0.5 && two.second > two.first - 6.0, "4 voices add level, the mono sum holds up");
        bool finite = true; for (double srr : { 44100.0, 96000.0 }) { ZwillingEngine x; x.prepare (srr); x.setParams (0, 50, 60, 1, 1, true, true); x.reset(); St t (3.0); voice (t); run (x, t, 37); for (float v : t.l) finite &= std::isfinite (v) && std::abs (v) < 4.0f; }
        check (finite, "stable at 44.1 / 96 kHz with everything turned up");
    }
    std::printf ("\n%s\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED"); return fails ? 1 : 0;
}

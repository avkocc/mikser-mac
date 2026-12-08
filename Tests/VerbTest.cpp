// Verb: is the tail as long as the knob says, smooth, stable, and does it stay out of the way of the voice?
// g++ -O2 -std=c++17 -ISource/Verb Tests/VerbTest.cpp
#include "VerbEngine.h"
#include <chrono>
#include <cstdio>
#include <random>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 48000.0;
struct St { std::vector<float> l, r; };
static St run (St x, VerbEngine::Type t, float decay, float size, float pre, float damp, float lc, float hc, float duck, float width, float mix)
{ VerbEngine e; e.prepare (sr); e.setParams (t, decay, size, pre, damp, lc, hc, duck, width, mix); e.snap(); e.reset(); for (size_t p = 0; p < x.l.size(); p += 256) { float* io[2] = { x.l.data() + p, x.r.data() + p }; e.process (io, 2, (int) std::min<size_t> (256, x.l.size() - p)); } return x; }
static St click (double seconds) { St s; s.l.assign ((size_t) (seconds * sr), 0.0f); s.r = s.l; std::mt19937 g (3); std::uniform_real_distribution<float> u (-1, 1); for (int i = 0; i < 480; ++i) { const float v = u (g) * 0.5f * (float) (0.5 - 0.5 * std::cos (6.283185307 * i / 480.0)); s.l[(size_t) i] = v; s.r[(size_t) i] = v; } return s; }
// time for the tail to fall from -5 to -35 dB, doubled (the usual way to read RT60), from the backward-integrated energy
static double rt60 (const std::vector<float>& x)
{
    std::vector<double> e (x.size()); double acc = 0; for (size_t i = x.size(); i-- > 0;) { acc += (double) x[i] * x[i]; e[i] = acc; }
    const double top = e[0]; long a = -1, b = -1; for (size_t i = 0; i < e.size(); ++i) { const double db = 10 * std::log10 (e[i] / top + 1e-30); if (a < 0 && db <= -5) a = (long) i; if (b < 0 && db <= -35) { b = (long) i; break; } }
    return a < 0 || b < 0 ? -1.0 : 2.0 * (double) (b - a) / sr;
}
int main()
{
    std::printf ("Decay: what the knob says against what is measured\n"); bool okDecay = true;
    for (int t = 0; t < 3; ++t) for (float d : { 0.6f, 1.6f, 4.0f })
    { const auto o = run (click (d * 2.5 + 1.0), (VerbEngine::Type) t, d, 0.5f, 0.0f, 0.2f, 20.0f, 20000.0f, 0.0f, 1.0f, 1.0f); const double m = rt60 (o.l); std::printf ("   %s  %.1f s -> %.2f s\n", t == 0 ? "Plate" : t == 1 ? "Room " : "Hall ", d, m); okDecay &= m > d * 0.7 && m < d * 1.3; }
    check (okDecay, "the tail is as long as Decay says (within 30 %)");
    {   // smooth: after the first 150 ms no single echo sticks out of the tail (crest factor of 20 ms blocks stays low)
        const auto o = run (click (3.0), VerbEngine::Plate, 2.0f, 0.5f, 0.0f, 0.3f, 20.0f, 20000.0f, 0.0f, 1.0f, 1.0f); double worst = 0;
        for (size_t p = (size_t) (0.15 * sr); p + 960 < (size_t) (1.2 * sr); p += 960) { double pk = 0, s = 0; for (size_t i = p; i < p + 960; ++i) { pk = std::max (pk, (double) std::abs (o.l[i])); s += (double) o.l[i] * o.l[i]; } worst = std::max (worst, pk / std::sqrt (s / 960 + 1e-30)); }
        std::printf ("Plate tail: highest peak-to-average in any 20 ms piece %.1f (noise would be about 3 to 4)\n", worst); check (worst < 5.5, "the tail is dense, no single echoes");
        double c = 0, a = 0, b = 0; for (size_t i = (size_t) (0.1 * sr); i < (size_t) (1.5 * sr); ++i) { c += (double) o.l[i] * o.r[i]; a += (double) o.l[i] * o.l[i]; b += (double) o.r[i] * o.r[i]; }
        std::printf ("left against right: correlation %.2f\n", c / std::sqrt (a * b)); check (std::abs (c / std::sqrt (a * b)) < 0.35, "left and right are different: it is wide");
    }
    {   // pre-delay: the reverb starts that much later
        auto first = [&] (float pre) { const auto o = run (click (1.0), VerbEngine::Plate, 1.5f, 0.5f, pre, 0.3f, 20.0f, 20000.0f, 0.0f, 1.0f, 1.0f); for (size_t i = 0; i < o.l.size(); ++i) if (std::abs (o.l[i]) > 0.002f) return (double) i / sr * 1000.0; return -1.0; };
        const double a = first (0.0f), b = first (80.0f); std::printf ("Pre-delay 80 ms: the room answers %.0f ms later\n", b - a); check (std::abs (b - a - 80) < 4, "Pre-delay holds the room back");
    }
    {   // filters and damping
        auto tone = [&] (double hz, float lc, float hc) { St s; s.l.resize ((size_t) (2 * sr)); for (size_t i = 0; i < s.l.size(); ++i) s.l[i] = 0.2f * (float) std::sin (6.283185307 * hz * i / sr); s.r = s.l; const auto o = run (s, VerbEngine::Plate, 1.5f, 0.5f, 0.0f, 0.3f, lc, hc, 0.0f, 1.0f, 1.0f); double e = 0; for (size_t i = (size_t) sr; i < o.l.size(); ++i) e += (double) o.l[i] * o.l[i]; return 10 * std::log10 (e / sr + 1e-30); };
        const double lo = tone (80, 300, 20000) - tone (80, 20, 20000), hi = tone (9000, 20, 3000) - tone (9000, 20, 20000), mid = tone (1000, 300, 3000) - tone (1000, 20, 20000);
        std::printf ("Low Cut 300 Hz takes %.1f dB off 80 Hz, High Cut 3 kHz takes %.1f dB off 9 kHz, 1 kHz changes %+.1f dB\n", -lo, -hi, mid); check (lo < -12 && hi < -12 && std::abs (mid) < 3.5, "the reverb can be kept out of the bass and the S range");
    }
    {   // duck: reverb level while a voice-like tone plays, with and without Duck; and it comes back after
        auto wetDuring = [&] (float duck) { VerbEngine e; e.prepare (sr); e.setParams (VerbEngine::Plate, 2.0f, 0.5f, 0.0f, 0.3f, 20.0f, 20000.0f, duck, 1.0f, 1.0f); e.snap(); e.reset(); std::vector<float> l ((size_t) (3 * sr)), r; for (size_t i = 0; i < l.size(); ++i) l[i] = i < (size_t) (1.5 * sr) ? 0.3f * (float) std::sin (6.283185307 * 300.0 * i / sr) : 0.0f; r = l; double during = 0, after = 0; for (size_t p = 0; p < l.size(); p += 256) { float* io[2] = { l.data() + p, r.data() + p }; e.process (io, 2, 256 > l.size() - p ? (int) (l.size() - p) : 256); if (p > (size_t) sr && p < (size_t) (1.4 * sr)) during = std::max (during, (double) e.getWetPeak()); if (p > (size_t) (1.9 * sr) && p < (size_t) (2.1 * sr)) after = std::max (after, (double) e.getDuckGain()); } return std::pair<double, double> (during, after); };
        const auto a = wetDuring (0.0f), b = wetDuring (1.0f); const double d = 20 * std::log10 (b.first / a.first);
        std::printf ("Duck 100 %%: the reverb sits %.1f dB lower while the voice is there, and is back to %.0f %% half a second after\n", -d, b.second * 100); check (d < -9 && b.second > 0.8, "Duck clears the room while you rap and lets it bloom after");
    }
    {   // stable at the extremes, no DC, silent in = silent out
        const auto o = run (click (14.0), VerbEngine::Hall, 10.0f, 1.0f, 0.0f, 0.0f, 20.0f, 20000.0f, 0.0f, 1.5f, 1.0f); bool fin = true; double pk = 0, dc = 0, tail = 0; for (size_t i = 0; i < o.l.size(); ++i) { fin &= std::isfinite (o.l[i]); pk = std::max (pk, (double) std::abs (o.l[i])); dc += o.l[i]; if (i > o.l.size() - 4800) tail = std::max (tail, (double) std::abs (o.l[i])); }
        std::printf ("Hall, Decay 10 s, Size 100 %%: peak %.2f, level after 14 s %.1f dB, DC %.1e\n", pk, 20 * std::log10 (tail + 1e-12), dc / o.l.size()); check (fin && pk < 1.0 && tail < 0.01 && std::abs (dc / o.l.size()) < 1e-4, "stable and clean at the extremes");
    }
    {   // mix 0 = untouched
        auto s = click (0.5); const auto o = run (s, VerbEngine::Plate, 2.0f, 0.5f, 20.0f, 0.3f, 100.0f, 9000.0f, 0.5f, 1.0f, 0.0f); double d = 0; for (size_t i = 0; i < s.l.size(); ++i) d = std::max (d, (double) std::abs (o.l[i] - s.l[i])); check (d < 1e-6, "Mix 0 passes the voice untouched");
    }
    {   // cost
        VerbEngine e; e.prepare (sr); std::vector<float> l ((size_t) (10 * sr), 0.1f), r = l; const auto t0 = std::chrono::steady_clock::now(); for (size_t p = 0; p + 512 <= l.size(); p += 512) { float* io[2] = { l.data() + p, r.data() + p }; e.process (io, 2, 512); }
        const double cpu = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 10.0 * 100.0; std::printf ("CPU: %.2f %% of one core\n", cpu); check (cpu < 3.0, "light on the CPU");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

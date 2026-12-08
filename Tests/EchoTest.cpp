// Echo offline: repeats on time and at the right level, loop filters, 110 % feedback stays bounded, ping pong, duck, tape wobble, time change without clicks.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Echo Tests/EchoTest.cpp
#include "EchoEngine.h"
#include <cstdio>
static const double sr = 48000.0, pi2 = 6.283185307179586;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }
struct St { std::vector<float> l, r; St (double secs) : l ((size_t) (secs * sr), 0.0f), r ((size_t) (secs * sr), 0.0f) {} };
static void run (EchoEngine& e, St& s, int blk = 64) { for (size_t p = 0; p < s.l.size(); p += (size_t) blk) { const int n = (int) std::min ((size_t) blk, s.l.size() - p); float* io[2] = { s.l.data() + p, s.r.data() + p }; e.process (io, 2, n); } }
static void burst (St& s, double at, double hz = 1000.0, float amp = 0.5f, double len = 0.02) { const int a = (int) (at * sr), n = (int) (len * sr); for (int i = 0; i < n; ++i) { const float v = amp * (float) (std::sin (pi2 * hz * i / sr) * std::sin (3.14159265 * i / n)); s.l[(size_t) (a + i)] += v; s.r[(size_t) (a + i)] += v; } }
static double energy (const std::vector<float>& x, double a, double z) { double e = 0; for (int i = (int) (a * sr); i < (int) (z * sr); ++i) e += (double) x[(size_t) i] * x[(size_t) i]; return e; }
static double peakTime (const std::vector<float>& x, double a, double z) { int best = 0; double m = 0, acc = 0; const int win = (int) (0.02 * sr); for (int i = (int) (a * sr); i < (int) (z * sr) - win; i += 4) { acc = 0; for (int j = 0; j < win; j += 4) acc += std::abs (x[(size_t) (i + j)]); if (acc > m) { m = acc; best = i; } } return best / sr; }

int main()
{
    {   // repeats: on time, each one lower by the feedback
        EchoEngine e; e.prepare (sr); e.setParams (250, 0.5f, 20, 20000, 0, false, 0, 1.0f); e.snap();
        St s (2.0); burst (s, 0.1); run (e, s);
        std::printf ("250 ms, feedback 50 %%, clean: repeats at ");
        bool timeOk = true, levelOk = true; double last = 0;
        for (int k = 1; k <= 4; ++k) { const double t = peakTime (s.l, 0.1 + 0.25 * k - 0.05, 0.1 + 0.25 * k + 0.07), en = energy (s.l, 0.1 + 0.25 * k - 0.01, 0.1 + 0.25 * k + 0.04); std::printf ("%.1f ms ", (t - 0.1) * 1000); timeOk &= std::abs (t - 0.1 - 0.25 * k) < 0.0006; if (k > 1) { const double step = 10 * std::log10 (en / last); levelOk &= std::abs (step + 6.02) < 0.4; } last = en; }
        std::printf ("\n"); check (timeOk, "repeats sit on the set time (within half a millisecond)"); check (levelOk, "each repeat is 6 dB lower at 50 % feedback");
        check (energy (s.l, 0.1, 0.13) < 1e-12, "Mix 100 % = no dry signal");
    }
    {   // loop filters: second repeat is thinner and darker than the first
        EchoEngine e; e.prepare (sr); e.setParams (200, 0.7f, 400, 2500, 0, false, 0, 1.0f); e.snap();
        auto ratio = [&] (double hz) { EchoEngine x; x.prepare (sr); x.setParams (200, 0.7f, 400, 2500, 0, false, 0, 1.0f); x.snap(); St s (1.0); burst (s, 0.1, hz, 0.4f, 0.04); run (x, s); return 10 * std::log10 (energy (s.l, 0.5, 0.56) / energy (s.l, 0.3, 0.36)); };
        const double lo = ratio (100), mid = ratio (1000), hi = ratio (8000);
        std::printf ("Low Cut 400 / High Cut 2500, feedback 70 %%: from repeat 1 to 2: 100 Hz %.1f dB, 1 kHz %.1f dB, 8 kHz %.1f dB\n", lo, mid, hi);
        check (std::abs (mid + 3.1) < 1.0 && lo < mid - 10 && hi < mid - 10, "the filters work inside the loop");
    }
    {   // runaway feedback stays bounded and keeps ringing
        for (float tape : { 0.0f, 1.0f })
        {
            EchoEngine e; e.prepare (sr); e.setParams (120, 1.1f, 20, 20000, tape, false, 0, 1.0f); e.snap();
            St s (20.0); burst (s, 0.1, 500, 0.8f, 0.05); run (e, s);
            float worst = 0; bool finite = true; for (float v : s.l) { worst = std::max (worst, std::abs (v)); finite &= std::isfinite (v); }
            const double tail = 10 * std::log10 (energy (s.l, 19, 20) / sr + 1e-20);
            std::printf ("feedback 110 %%, Tape %.0f %%, 20 s: largest sample %.2f, level in the last second %.1f dB\n", tape * 100, worst, tail);
            check (finite && worst <= 1.0f && tail > -40, "builds up, never explodes");
        }
    }
    {   // ping pong
        EchoEngine e; e.prepare (sr); e.setParams (200, 0.6f, 20, 20000, 0, true, 0, 1.0f); e.snap();
        St s (1.2); burst (s, 0.1); run (e, s);
        auto side = [&] (int k) { const double a = 0.1 + 0.2 * k - 0.01, z = a + 0.05; return 10 * std::log10 ((energy (s.l, a, z) + 1e-15) / (energy (s.r, a, z) + 1e-15)); };
        std::printf ("ping pong: repeat 1 L-R %+.0f dB, repeat 2 %+.0f dB, repeat 3 %+.0f dB\n", side (1), side (2), side (3));
        check (side (1) > 40 && side (2) < -40 && side (3) > 40, "repeats alternate left / right");
    }
    {   // duck: echoes are lower while the voice keeps going, back up afterwards
        auto wetDuring = [] (float duck) { EchoEngine e; e.prepare (sr); e.setParams (300, 0.5f, 20, 20000, 0, false, duck, 1.0f); e.snap(); St s (4.0); for (int i = 0; i < (int) (2.0 * sr); ++i) { const float v = 0.4f * (float) std::sin (pi2 * 300.0 * i / sr); s.l[(size_t) i] = s.r[(size_t) i] = v; } run (e, s); return std::pair<double, double> { 10 * std::log10 (energy (s.l, 1.0, 1.9)), 10 * std::log10 (energy (s.l, 2.6, 2.9)) }; };
        const auto off = wetDuring (0.0f), on = wetDuring (1.0f);
        std::printf ("Duck 100 %%: echoes %.1f dB lower while the voice is there, %.1f dB lower 0.6 s after it stopped\n", off.first - on.first, off.second - on.second);
        check (off.first - on.first > 10 && off.second - on.second < 4.0, "ducks under the voice, comes back in the gap");
    }
    {   // tape: the repeat wobbles in pitch; clean does not
        auto wobble = [] (float tape) { EchoEngine e; e.prepare (sr); e.setParams (400, 0.0f, 20, 20000, tape, false, 0, 1.0f); e.snap(); St s (6.0); for (size_t i = 0; i < s.l.size(); ++i) s.l[i] = s.r[i] = 0.3f * (float) std::sin (pi2 * 1000.0 * (double) i / sr); run (e, s);
            double lo = 1e9, hi = 0, lastT = 0; int lastZ = -1; for (int i = (int) sr; i < (int) (5.9 * sr); ++i) if (s.l[(size_t) i - 1] < 0 && s.l[(size_t) i] >= 0) { const double t = i - 1 + (double) (-s.l[(size_t) i - 1]) / (s.l[(size_t) i] - s.l[(size_t) i - 1]); if (lastZ >= 0) { const double f = sr / (t - lastT); lo = std::min (lo, f); hi = std::max (hi, f); } lastT = t; lastZ = i; }
            return 1200.0 * std::log2 (hi / lo); };
        const double clean = wobble (0.0f), worn = wobble (1.0f);
        std::printf ("pitch wobble of a 1 kHz tone in the repeat: Tape 0 %% %.2f cents, Tape 100 %% %.1f cents\n", clean, worn);
        check (clean < 0.5 && worn > 4 && worn < 40, "Tape adds wow and flutter, clean has none");
    }
    {   // changing the time while a tone runs: no click (no energy far above the tone)
        EchoEngine e; e.prepare (sr); e.setParams (300, 0.3f, 20, 20000, 0, false, 0, 1.0f); e.snap();
        St s (3.0); for (size_t i = 0; i < s.l.size(); ++i) s.l[i] = s.r[i] = 0.3f * (float) std::sin (pi2 * 200.0 * (double) i / sr);
        float worstJump = 0, prev = 0; bool first = true;
        for (size_t p = 0; p < s.l.size(); p += 64) { if (p == (size_t) (1.0 * sr)) e.setParams (120, 0.3f, 20, 20000, 0, false, 0, 1.0f); if (p == (size_t) (2.0 * sr) / 64 * 64) e.setParams (700, 0.3f, 20, 20000, 0, false, 0, 1.0f); float* io[2] = { s.l.data() + p, s.r.data() + p }; e.process (io, 2, (int) std::min ((size_t) 64, s.l.size() - p)); for (size_t i = p; i < std::min (p + 64, s.l.size()); ++i) { if (! first) worstJump = std::max (worstJump, std::abs (s.l[i] - prev)); prev = s.l[i]; first = false; } }
        std::printf ("time 300 → 120 → 700 ms on a running 200 Hz tone: largest step between two samples %.3f (the tone alone makes 0.008)\n", worstJump);
        check (worstJump < 0.06f, "time changes glide, no clicks");
    }
    {   // tempo maths
        std::printf ("120 BPM: 1/4 = %.0f ms, 1/8 dotted = %.0f ms, 1/8 triplet = %.1f ms\n", EchoEngine::noteMs (1, 120), EchoEngine::noteMs (4, 120), EchoEngine::noteMs (5, 120));
        check (std::abs (EchoEngine::noteMs (1, 120) - 500) < 0.01f && std::abs (EchoEngine::noteMs (4, 120) - 375) < 0.01f, "note lengths");
    }
    std::printf ("\n%s\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED"); return fails ? 1 : 0;
}

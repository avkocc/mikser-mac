// Pinsel ("Mikser Paint") offline: nothing painted = untouched, each effect only inside its region and doing what it says,
// no clicks at the region edges, a jump in the song starts a region fresh, stays finite, and how much CPU it takes.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Pinsel -ISource/Echo -ISource/Verb Tests/PinselTest.cpp
#include "PinselEngine.h"
#include <chrono>
#include <cstdio>
static const double sr = 48000.0, pi2 = 6.283185307179586, bpm = 120.0, bps = bpm / 60.0 / sr;   // one beat = 0.5 s = 24000 samples
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }
using R = PinselEngine::Region;
struct St { std::vector<float> l, r; explicit St (double secs) : l ((size_t) (secs * sr), 0.0f), r ((size_t) (secs * sr), 0.0f) {} };
// runs the song from beat `from`
static void run (PinselEngine& e, St& s, const std::vector<R>& regs, double from = 0.0, int blk = 128, bool playing = true)
{
    for (size_t p = 0; p < s.l.size(); p += (size_t) blk)
    {
        const int n = (int) std::min ((size_t) blk, s.l.size() - p); float* io[2] = { s.l.data() + p, s.r.data() + p };
        e.process (io, 2, n, from + (double) p * bps, bps, playing, regs.data(), (int) regs.size());
    }
}
static void sine (St& s, double hz, float amp = 0.4f, double a = 0.0, double z = 1.0e9) { for (size_t i = (size_t) (a * sr); i < s.l.size() && (double) i < z * sr; ++i) { const float v = amp * (float) std::sin (pi2 * hz * (double) i / sr); s.l[i] += v; s.r[i] += v; } }
static void noise (St& s, float amp = 0.3f) { uint32_t x = 12345; for (size_t i = 0; i < s.l.size(); ++i) { x = x * 1664525u + 1013904223u; const float v = amp * ((float) (x >> 8) / 8388608.0f - 1.0f); s.l[i] = v; s.r[i] = v; } }
static double rms (const std::vector<float>& x, double a, double z) { double e = 0; const size_t i0 = (size_t) (a * sr), i1 = std::min (x.size(), (size_t) (z * sr)); for (size_t i = i0; i < i1; ++i) e += (double) x[i] * x[i]; return std::sqrt (e / (double) std::max<size_t> (1, i1 - i0)); }
static double db (double v) { return 20.0 * std::log10 (v + 1.0e-12); }
// frequency from upward zero crossings
static double freq (const std::vector<float>& x, double a, double z) { int n = 0; double first = -1, last = -1; for (size_t i = (size_t) (a * sr) + 1; i < (size_t) (z * sr); ++i) if (x[i - 1] < 0.0f && x[i] >= 0.0f) { const double t = (double) i - x[i] / (x[i] - x[i - 1]); if (first < 0) first = t; last = t; ++n; } return n > 1 ? (double) (n - 1) * sr / (last - first) : 0.0; }
static float maxStep (const std::vector<float>& x, double a, double z) { float m = 0; for (size_t i = (size_t) (a * sr) + 1; i < (size_t) (z * sr); ++i) m = std::max (m, std::abs (x[i] - x[i - 1])); return m; }
static double beatS (double beat) { return beat * 0.5; }

int main()
{
    {   // nothing painted, and the song stopped: the track is untouched
        PinselEngine e; e.prepare (sr); St s (2.0), ref (2.0); noise (s); ref = s;
        run (e, s, {}); bool same = s.l == ref.l && s.r == ref.r;
        PinselEngine e2; e2.prepare (sr); St s2 (2.0); noise (s2); run (e2, s2, { { 0.0, 4.0, PinselEngine::Demon }, { 0.0, 4.0, PinselEngine::Throw } }, 0.0, 128, false);
        check (same, "no regions: bit for bit what came in");
        check (s2.l == ref.l, "song stopped: regions do nothing");
    }
    {   // Throw: echoes a quarter note apart for the word in the region, none for the word outside
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); e.setMix (PinselEngine::Throw, 1.0f);
        St s (8.0); sine (s, 800, 0.5f, beatS (2.0), beatS (2.0) + 0.06); sine (s, 800, 0.5f, beatS (0.25), beatS (0.25) + 0.06);
        St dry = s; run (e, s, { { 2.0, 2.5, PinselEngine::Throw } });
        const double e1 = db (rms (s.l, beatS (3.0), beatS (3.0) + 0.08)), e2 = db (rms (s.l, beatS (4.0), beatS (4.0) + 0.08)), quiet = db (rms (s.l, beatS (3.5), beatS (3.5) + 0.1));
        const double other = db (rms (s.l, beatS (1.25), beatS (1.25) + 0.08));
        double diff = 0; for (size_t i = (size_t) (beatS (2.0) * sr); i < (size_t) ((beatS (2.0) + 0.06) * sr); ++i) diff = std::max (diff, (double) std::abs (s.l[i] - dry.l[i]));
        std::printf ("Throw: first echo %.1f dB, second %.1f dB, between them %.1f dB, after the unpainted word %.1f dB\n", e1, e2, quiet, other);
        check (e1 > -22 && e2 < e1 - 3 && e2 > e1 - 12, "echoes on the quarter note, each one lower");
        check (other < -90, "the word outside the region gets no echo");
        check (diff < 1.0e-4, "the word itself stays as it was");
    }
    {   // Delay: eighth notes, left then right
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); e.setMix (PinselEngine::Delay, 1.0f);
        St s (4.0); sine (s, 800, 0.5f, beatS (2.0), beatS (2.0) + 0.05); run (e, s, { { 2.0, 2.4, PinselEngine::Delay } });
        const double l1 = db (rms (s.l, beatS (2.5), beatS (2.5) + 0.06)), r1 = db (rms (s.r, beatS (2.5), beatS (2.5) + 0.06)), l2 = db (rms (s.l, beatS (3.0), beatS (3.0) + 0.06)), r2 = db (rms (s.r, beatS (3.0), beatS (3.0) + 0.06));
        std::printf ("Delay: repeat 1 L %.1f / R %.1f dB, repeat 2 L %.1f / R %.1f dB\n", l1, r1, l2, r2);
        check (l1 > -25 && l1 > r1 + 20 && r2 > l2 + 20, "eighth-note ping pong");
    }
    {   // Reverb: a tail after the region, nothing before it
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); e.setMix (PinselEngine::Reverb, 1.0f);
        St s (8.0); sine (s, 500, 0.4f, 0.0, beatS (5.0)); St dry = s; run (e, s, { { 4.0, 5.0, PinselEngine::Reverb } });
        double before = 0; for (size_t i = 0; i < (size_t) (beatS (4.0) * sr); ++i) before = std::max (before, (double) std::abs (s.l[i] - dry.l[i]));
        const double tail1 = db (rms (s.l, beatS (5.0) + 0.1, beatS (5.0) + 0.6)), tail2 = db (rms (s.l, beatS (5.0) + 2.0, beatS (5.0) + 2.5)), src = db (rms (dry.l, 1.0, 2.0));
        std::printf ("Reverb: source %.1f dB, tail right after %.1f dB, two seconds later %.1f dB\n", src, tail1, tail2);
        check (before < 1.0e-6, "nothing before the region");
        check (tail1 > src - 22 && tail1 < src + 3 && tail2 < tail1 - 15 && tail2 > -90, "a hall that rings out after the region");
    }
    {   // Stutter: the first 1/16 comes again and again
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); St s (3.0); noise (s); St dry = s;
        run (e, s, { { 2.0, 3.0, PinselEngine::Stutter } });
        const size_t a = (size_t) (beatS (2.0) * sr), len = 6000;   // 1/16 at 120 bpm = 125 ms
        double worst = 0; for (int rep = 1; rep < 4; ++rep) for (size_t j = 200; j < len - 200; ++j) worst = std::max (worst, (double) std::abs (s.l[a + (size_t) rep * len + j] - dry.l[a + j]));
        double after = 0; for (size_t i = (size_t) ((beatS (3.0) + 0.01) * sr); i < s.l.size(); ++i) after = std::max (after, (double) std::abs (s.l[i] - dry.l[i]));
        std::printf ("Stutter: repeats differ from the first slice by %.6f, track after the region differs by %.6f\n", worst, after);
        check (worst < 1.0e-5, "slices 2 to 4 are the first 1/16 again");
        check (after < 1.0e-6, "back to the track after the region");
        PinselEngine e2; e2.prepare (sr); e2.setTempo (bpm); e2.setMix (PinselEngine::Stutter, 0.0f); St z (3.0); noise (z); run (e2, z, { { 2.0, 3.0, PinselEngine::Stutter } });
        check (z.l == dry.l, "Mix 0 = untouched");
    }
    {   // Tape: the pitch falls to a stop
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); St s (4.0); sine (s, 1000); St dry = s;
        run (e, s, { { 2.0, 4.0, PinselEngine::Tape } });       // one second long
        const double f0 = freq (s.l, 0.5, 0.9), f1 = freq (s.l, 1.05, 1.15), f2 = freq (s.l, 1.45, 1.55), f3 = freq (s.l, 1.75, 1.85), endLevel = db (rms (s.l, 1.998, 2.0));
        std::printf ("Tape: before %.0f Hz, at 10 %% %.0f Hz, at 50 %% %.0f Hz, at 80 %% %.0f Hz, last 2 ms %.1f dB\n", f0, f1, f2, f3, endLevel);
        check (std::abs (f0 - 1000) < 2 && f1 < 950 && f1 > 700 && f2 < f1 - 200 && f3 < f2 - 150, "the pitch drops steadily");
        check (endLevel < -35, "silent when the tape has stopped");
        double after = 0; for (size_t i = (size_t) (2.01 * sr); i < (size_t) (2.5 * sr); ++i) after = std::max (after, (double) std::abs (s.l[i] - dry.l[i]));
        check (after < 1.0e-6, "the track is back right after the region");
        std::printf ("  largest jump from one sample to the next around the edges: %.3f (the sine itself: %.3f)\n", maxStep (s.l, 0.99, 2.02), maxStep (dry.l, 0.5, 0.6));
        check (maxStep (s.l, 0.99, 2.02) < 0.12, "no click going in or coming out");
    }
    {   // Demon: a fifth down, with an octave under it
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); St s (3.0); sine (s, 600, 0.3f); St dry = s;
        run (e, s, { { 2.0, 5.0, PinselEngine::Demon } });
        // level at 400 Hz (a fifth down) and 300 Hz (octave) against 600 Hz, by correlation
        auto tone = [&] (double hz) { double re = 0, im = 0; const size_t i0 = (size_t) (1.3 * sr), i1 = (size_t) (2.3 * sr); for (size_t i = i0; i < i1; ++i) { re += s.l[i] * std::cos (pi2 * hz * (double) i / sr); im += s.l[i] * std::sin (pi2 * hz * (double) i / sr); } return db (2.0 * std::sqrt (re * re + im * im) / (double) (i1 - i0)); };
        const double fifth = tone (600.0 * std::pow (2.0, -7.0 / 12.0)), oct = tone (300.0), orig = tone (600.0);
        std::printf ("Demon on a 600 Hz tone: %.0f Hz at %.1f dB, 300 Hz at %.1f dB, 600 Hz left at %.1f dB, level %.1f dB (dry %.1f dB)\n", 600.0 * std::pow (2.0, -7.0 / 12.0), fifth, oct, orig, db (rms (s.l, 1.3, 2.3)), db (rms (dry.l, 1.3, 2.3)));
        check (fifth > orig + 12 && oct > orig + 6, "the voice is moved down, the original pitch is gone");
        check (std::abs (db (rms (s.l, 1.3, 2.3)) - db (rms (dry.l, 1.3, 2.3))) < 4.0, "about as loud as the word was");
        check (maxStep (s.l, 0.99, 1.02) < 0.1, "no click going in");
    }
    {   // Spin: what was said just before runs backwards, fast
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); St s (3.0);
        const double mark = 0.9; sine (s, 2000, 0.6f, mark, mark + 0.004);              // a tick 100 ms before the region
        sine (s, 200, 0.2f, 0.0, 3.0);
        St dry = s; run (e, s, { { 2.0, 4.0, PinselEngine::Spin } });                   // 1.0 s .. 2.0 s
        // where the tick should come out: position read = start - integral of the speed
        double pos = 1.0 * sr, expect = -1; for (int i = 0; i < (int) sr; ++i) { const double p = (double) i / sr, q = 1.0 - p; if (pos <= (mark + 0.002) * sr && expect < 0) expect = 1.0 + (double) i / sr; pos -= PinselEngine::spinEndSpeed + (PinselEngine::spinStartSpeed - PinselEngine::spinEndSpeed) * q * q; }
        size_t at = 0; float pk = 0; for (size_t i = (size_t) (1.0 * sr); i < (size_t) (2.0 * sr); ++i) { const float hp = s.l[i] - s.l[i - 6]; if (std::abs (hp) > pk) { pk = std::abs (hp); at = i; } }
        std::printf ("Spin: the tick from %.0f ms before the region comes out %.1f ms into it (expected %.1f ms), last 30 ms %.1f dB\n", (1.0 - mark) * 1000, ((double) at / sr - 1.0) * 1000, (expect - 1.0) * 1000, db (rms (s.l, 1.97, 2.0)));
        check (std::abs ((double) at / sr - expect) < 0.004, "runs backwards at the set speed");
        check (db (rms (s.l, 1.97, 2.0)) < -40, "dies at the end of the region");
        const double fEarly = freq (s.l, 1.25, 1.35), fLate = freq (s.l, 1.7, 1.8);
        std::printf ("  the 200 Hz hum under it: %.0f Hz a quarter in, %.0f Hz three quarters in\n", fEarly, fLate);
        check (fEarly > 300 && fLate < fEarly - 100, "fast first, then slowing down");
    }
    {   // a jump back into the same region starts it again
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); St a (1.0), b (1.0); noise (a); b = a; St dry = a;
        run (e, a, { { 0.5, 2.0, PinselEngine::Stutter } }, 0.0); run (e, b, { { 0.5, 2.0, PinselEngine::Stutter } }, 0.0);     // the song loops: same second twice
        double d = 0; for (size_t i = (size_t) (0.01 * sr); i < a.l.size(); ++i) d = std::max (d, (double) std::abs (a.l[i] - b.l[i]));
        std::printf ("loop: second pass differs from the first by %.6f\n", d);
        check (d < 1.0e-5, "a looped song sounds the same on every pass");
    }
    {   // everything at once, on noise, odd block sizes, mono too: finite and bounded; and what it costs
        std::vector<R> regs; for (int k = 0; k < 40; ++k) for (int f = 0; f < PinselEngine::numFx; ++f) regs.push_back ({ k * 3.0 + f * 0.3, k * 3.0 + f * 0.3 + 1.2, f });
        PinselEngine e; e.prepare (sr); e.setTempo (bpm); St s (60.0); noise (s, 0.5f);
        const auto t0 = std::chrono::steady_clock::now(); run (e, s, regs, 0.0, 441);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        bool finite = true; float pk = 0; for (float v : s.l) { finite &= std::isfinite (v); pk = std::max (pk, std::abs (v)); }
        std::printf ("all seven overlapping for 60 s: peak %.2f, %.0f ms of CPU = %.2f %% of one core\n", pk, ms, ms / 600.0);
        check (finite && pk < 4.0f, "finite and bounded");
        check (ms / 600.0 < 12.0, "light on the CPU");
        PinselEngine m; m.prepare (44100.0); m.setTempo (97.0); std::vector<float> mono (44100 * 4, 0.0f); for (size_t i = 0; i < mono.size(); ++i) mono[i] = 0.3f * (float) std::sin (pi2 * 300.0 * (double) i / 44100.0);
        const double b2 = 97.0 / 60.0 / 44100.0; for (size_t p = 0; p < mono.size(); p += 333) { const int n = (int) std::min<size_t> (333, mono.size() - p); float* io[1] = { mono.data() + p }; m.process (io, 1, n, (double) p * b2, b2, true, regs.data(), (int) regs.size()); }
        bool fm = true; for (float v : mono) fm &= std::isfinite (v); check (fm, "mono at 44.1 kHz, block 333: finite");
    }
    std::printf (fails == 0 ? "\nall checks passed\n" : "\n%d CHECK(S) FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}

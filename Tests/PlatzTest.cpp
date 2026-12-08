// Platz offline: a synthetic beat (noise bed + kick + bass tone) and a synthetic voice (140 Hz buzz through three
// formants, in syllables) on the sidechain. Plain C++, no JUCE needed:  g++ -O2 -std=c++17 -ISource/Platz Tests/PlatzTest.cpp
// Checks: untouched without a voice, cuts where the voice is and only then, low end never moves, sides keep their
// level with Focus, back to exactly flat afterwards, same result at any block size, no zipper noise, listen = what was removed.
#include "PlatzEngine.h"
#include <cstdio>
#include <vector>
#include <random>
#include <chrono>
#include <complex>
#if defined (__SSE2__) || defined (_M_X64)
 #include <xmmintrin.h>
#endif

static const double pi = 3.14159265358979323846;
struct Stereo { std::vector<float> l, r; };

struct Bp   // measuring band-pass
{
    double a1, a2, a3, k, s1 = 0, s2 = 0;
    Bp (double sr, double hz, double q) { const double g = std::tan (pi * hz / sr); k = 1.0 / q; a1 = 1.0 / (1.0 + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    double run (double x) { const double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2 * v1 - s1; s2 = 2 * v2 - s2; return k * v1; }
};
static double bandDb (const std::vector<float>& x, double sr, double hz, double q, int from, int to)
{
    Bp f (sr, hz, q); double e = 0; for (int i = std::max (0, from - (int) sr / 4); i < to; ++i) { const double y = f.run (x[(size_t) i]); if (i >= from) e += y * y; }
    return 10 * std::log10 (e / (to - from) + 1e-20);
}
static std::vector<float> mid (const Stereo& s) { std::vector<float> m (s.l.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (s.l[i] + s.r[i]); return m; }
static std::vector<float> side (const Stereo& s) { std::vector<float> m (s.l.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (s.l[i] - s.r[i]); return m; }

static Stereo makeBeat (double sr, int total)
{
    Stereo b; b.l.resize ((size_t) total); b.r.resize ((size_t) total);
    std::mt19937 rng (7); std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    float pl = 0, pr = 0, pc = 0; const float lp = 1.0f - (float) std::exp (-2 * pi * 2500.0 / sr), lv = (float) std::sqrt (sr / 48000.0);
    for (int i = 0; i < total; ++i)
    {
        const double t = i / sr, beat = std::fmod (t, 0.5);
        pc += (u (rng) * lv - pc) * lp; pl += (u (rng) * lv - pl) * lp; pr += (u (rng) * lv - pr) * lp;   // a bed with centre and wide parts
        float kick = beat < 0.18 ? (float) (std::sin (2 * pi * (50 + 80 * std::exp (-beat * 40)) * beat) * std::exp (-beat * 16)) * 0.7f : 0.0f;
        const float bass = 0.2f * (float) std::sin (2 * pi * 100.0 * t);
        b.l[(size_t) i] = 0.36f * pc + 0.26f * pl + kick + bass;
        b.r[(size_t) i] = 0.36f * pc + 0.26f * pr + kick + bass;
    }
    return b;
}
static std::vector<float> makeVoice (double sr, int total, double fromSec, double toSec)
{
    std::vector<float> v ((size_t) total, 0.0f);
    Bp f1 (sr, 700, 5), f2 (sr, 1300, 6), f3 (sr, 2700, 6); double ph = 0;
    for (int i = 0; i < total; ++i)
    {
        const double t = i / sr;
        ph += 140.0 / sr; if (ph >= 1) ph -= 1;
        const double saw = 2 * ph - 1;
        const double syl = std::fmod (t, 0.25) < 0.17 ? std::sin (pi * std::fmod (t, 0.25) / 0.17) : 0.0;        // four syllables a second
        const double on = (t >= fromSec && t < toSec) ? 1.0 : 0.0;
        v[(size_t) i] = (float) ((f1.run (saw) + 0.7 * f2.run (saw) + 0.5 * f3.run (saw) + 0.15 * saw) * syl * on * 0.5);
    }
    return v;
}

struct Run { float amount = 0.6f, focus = 0.6f; PlatzEngine::Speed speed = PlatzEngine::Speed::Natural; bool listen = false, sidechain = true; int block = 256; };
static Stereo render (const Stereo& beat, const std::vector<float>& voice, double sr, const Run& r, PlatzEngine* keep = nullptr, int channels = 2)
{
    PlatzEngine local; PlatzEngine& e = keep ? *keep : local;
    e.prepare (sr, channels); e.setParams (r.amount, r.focus, r.speed, r.listen, r.sidechain);
    Stereo out = beat; const int total = (int) beat.l.size();
    for (int pos = 0; pos < total; pos += r.block)
    {
        const int n = std::min (r.block, total - pos);
        float* io[2] = { out.l.data() + pos, out.r.data() + pos }; const float* sc[1] = { voice.data() + pos };
        e.process (io, channels, r.sidechain ? sc : nullptr, r.sidechain ? 1 : 0, n);
    }
    return out;
}
static double maxDiffDb (const std::vector<float>& a, const std::vector<float>& b, int from, int to)
{ double m = 0; for (int i = from; i < to; ++i) m = std::max (m, (double) std::abs (a[(size_t) i] - b[(size_t) i])); return 20 * std::log10 (m + 1e-20); }

// power spectrum of a Blackman-Harris windowed stretch (2^17 samples); returns the share of the power between two frequencies, in dB
static double shareDb (const std::vector<float>& x, double sr, int from, double f0, double f1)
{
    const int N = 1 << 17; std::vector<std::complex<double>> a ((size_t) N);
    for (int i = 0; i < N; ++i) { const double w = 0.35875 - 0.48829 * std::cos (2 * pi * i / N) + 0.14128 * std::cos (4 * pi * i / N) - 0.01168 * std::cos (6 * pi * i / N); a[(size_t) i] = x[(size_t) (from + i)] * w; }
    for (int i = 1, j = 0; i < N; ++i) { int bit = N >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap (a[(size_t) i], a[(size_t) j]); }
    for (int len = 2; len <= N; len <<= 1) { const std::complex<double> wl = std::polar (1.0, -2 * pi / len); for (int i = 0; i < N; i += len) { std::complex<double> w = 1; for (int j = 0; j < len / 2; ++j) { const auto u = a[(size_t) (i + j)], v = a[(size_t) (i + j + len / 2)] * w; a[(size_t) (i + j)] = u + v; a[(size_t) (i + j + len / 2)] = u - v; w *= wl; } } }
    double all = 0, part = 0; for (int k = 1; k < N / 2; ++k) { const double p = std::norm (a[(size_t) k]), f = k * sr / N; all += p; if (f >= f0 && f < f1) part += p; }
    return 10 * std::log10 (part / all + 1e-30);
}

static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", what); if (! ok) ++fails; }

int main()
{
   #if defined (__SSE2__) || defined (_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);   // like the plugin: no denormals
   #endif
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        const int total = (int) (sr * 10), a = (int) (sr * 3), b = (int) (sr * 6);     // voice from second 2 to 6, measured 3..6
        const Stereo beat = makeBeat (sr, total); const auto voice = makeVoice (sr, total, 2.0, 6.0);
        std::printf ("\n===== %.0f Hz =====\n", sr);

        // 1. no sidechain / no voice → nothing happens
        { Run r; r.sidechain = false; const auto o = render (beat, voice, sr, r);
          const double d = std::max (maxDiffDb (o.l, beat.l, 0, total), maxDiffDb (o.r, beat.r, 0, total));
          std::printf ("no sidechain: largest difference to the input %.1f dBFS\n", d); check (d < -120, "untouched without a sidechain"); }
        { Run r; const auto o = render (beat, voice, sr, r);
          const double d = maxDiffDb (o.l, beat.l, 0, (int) (sr * 1.9));
          std::printf ("before the voice starts: largest difference %.1f dBFS\n", d); check (d < -120, "untouched while the voice is silent"); }

        // 2. with the voice: cut where the voice is, low end stays
        Run r; PlatzEngine e; const auto o = render (beat, voice, sr, r, &e);
        bool finite = true; for (float x : o.l) finite &= std::isfinite (x);
        check (finite, "output is finite");
        const auto mi = mid (beat), mo = mid (o), si = side (beat), so = side (o);
        std::printf ("centre of the beat while the voice is on (Space 60 %%, Focus 60 %%):\n   ");
        double cut[8]; const double fs[8] = { 60, 100, 300, 700, 1300, 2700, 6000, 11000 };
        for (int k = 0; k < 8; ++k) { cut[k] = bandDb (mo, sr, fs[k], 4, a, b) - bandDb (mi, sr, fs[k], 4, a, b); std::printf ("%g Hz %+.1f dB   ", fs[k], cut[k]); }
        std::printf ("\n");
        check (std::abs (cut[0]) < 0.25 && std::abs (cut[1]) < 0.35, "kick and bass (60 / 100 Hz) do not move");
        check (cut[3] < -2.0 && cut[4] < -2.5 && cut[5] < -2.5, "at least 2 dB of room at the voice's formants (700 / 1300 / 2700 Hz)");
        check (cut[4] > -12.5 && cut[5] > -12.5, "never deeper than the limit");
        check (cut[7] > -2.0, "top end (11 kHz) mostly left alone, the voice has little there");
        const double sideCut = bandDb (so, sr, 1300, 4, a, b) - bandDb (si, sr, 1300, 4, a, b);
        std::printf ("sides at 1300 Hz: %+.1f dB (centre %+.1f dB)\n", sideCut, cut[4]);
        check (sideCut > cut[4] * 0.6 && sideCut < 0.0, "sides are cut less than the centre");

        // 3. afterwards: back to flat
        const double after = maxDiffDb (o.l, beat.l, (int) (sr * 8.5), total);
        std::printf ("2.5 s after the voice stopped: largest difference %.1f dBFS, bells: ", after);
        float worst = 0; for (int k = 0; k < PlatzEngine::numBands; ++k) worst = std::min (worst, e.getBellDb (k));
        std::printf ("%.3f dB\n", worst);
        check (after < -120 && worst == 0.0f, "back to exactly flat after the voice");

        // 4. between syllables the beat must not jump back up (no pumping): cut in the gaps vs. on the syllables
        {
            double on = 0, off = 0; int nOn = 0, nOff = 0; Bp fi (sr, 1300, 4), fo (sr, 1300, 4); double ei = 0, eo = 0; const double c = 1 - std::exp (-1 / (0.01 * sr));
            for (int i = a - (int) sr / 2; i < b; ++i)
            {
                const double x = fi.run (mi[(size_t) i]), y = fo.run (mo[(size_t) i]); ei += (x * x - ei) * c; eo += (y * y - eo) * c;
                if (i < a) continue;
                const double ph = std::fmod (i / sr, 0.25), d = 10 * std::log10 ((eo + 1e-20) / (ei + 1e-20));
                if (ph > 0.05 && ph < 0.12) { on += d; ++nOn; } else if (ph > 0.20 && ph < 0.245) { off += d; ++nOff; }
            }
            std::printf ("1300 Hz: on the syllable %+.1f dB, in the gap between syllables %+.1f dB\n", on / nOn, off / nOff);
            check (off / nOff < 0.35 * (on / nOn), "the cut holds over the gaps between syllables");
        }

        // 5. Focus 100 % → sides untouched; Focus 0 % → sides like the centre
        { Run f1 = r; f1.focus = 1.0f; const auto o1 = render (beat, voice, sr, f1); const double d = maxDiffDb (side (o1), si, 0, total);
          std::printf ("Focus 100 %%: sides differ from the input by %.1f dBFS at most\n", d); check (d < -120, "Focus 100 %: sides untouched"); }
        { Run f0 = r; f0.focus = 0.0f; const auto o0 = render (beat, voice, sr, f0);
          const double c0 = bandDb (mid (o0), sr, 1300, 4, a, b) - bandDb (mi, sr, 1300, 4, a, b), s0 = bandDb (side (o0), sr, 1300, 4, a, b) - bandDb (si, sr, 1300, 4, a, b);
          std::printf ("Focus 0 %%: centre %+.1f dB, sides %+.1f dB\n", c0, s0); check (std::abs (c0 - s0) < 0.6, "Focus 0 %: whole beat moves together"); }

        // 6. Space scales it; 0 % does nothing
        { double last = 0.1; bool mono = true; std::printf ("Space → cut at 1300 Hz: ");
          for (float am : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f }) { Run s = r; s.amount = am; const auto os = render (beat, voice, sr, s); const double c = bandDb (mid (os), sr, 1300, 4, a, b) - bandDb (mi, sr, 1300, 4, a, b); std::printf ("%.0f %% %+.1f   ", am * 100, c); mono &= c < last + 0.05; if (am == 0.0f) mono &= std::abs (c) < 0.01; last = c; }
          std::printf ("dB\n"); check (mono, "more Space = more room, 0 % = nothing"); }

        // 7. block size must not matter
        { Run s = r; s.block = 37; const auto o37 = render (beat, voice, sr, s); s.block = 2048; const auto o2k = render (beat, voice, sr, s);
          const double d = std::max (maxDiffDb (o37.l, o.l, 0, total), maxDiffDb (o2k.l, o.l, 0, total));
          std::printf ("block 37 / 256 / 2048: largest difference %.1f dBFS\n", d); check (d < -140, "same result at any block size"); }

        // 8. listen = exactly what was taken out
        { Run s = r; s.listen = true; const auto ol = render (beat, voice, sr, s); double m = 0;
          for (int i = (int) (sr * 0.1); i < total; ++i) m = std::max (m, (double) std::abs (ol.l[(size_t) i] + o.l[(size_t) i] - beat.l[(size_t) i]));
          std::printf ("listen + normal - input: %.1f dBFS\n", 20 * std::log10 (m + 1e-20)); check (m < 1e-5, "Listen is exactly what was removed"); }

        // 9. mono beat
        { Run s = r; const auto om = render (beat, voice, sr, s, nullptr, 1); const double c = bandDb (om.l, sr, 1300, 4, a, b) - bandDb (beat.l, sr, 1300, 4, a, b);
          std::printf ("mono beat: %+.1f dB at 1300 Hz\n", c); check (c < -2.0 && maxDiffDb (om.r, beat.r, 0, total) < -200, "works on a mono track"); }

        // 10. no zipper noise: a pure 1 kHz tone as the beat, the voice opens and closes the cut. Anything far above 1 kHz would be noise from the moving filters.
        {
            Stereo tone; tone.l.resize ((size_t) total); tone.r.resize ((size_t) total);
            for (int i = 0; i < total; ++i) tone.l[(size_t) i] = tone.r[(size_t) i] = 0.5f * (float) std::sin (2 * pi * 1000.0 * i / sr);
            for (auto sp : { PlatzEngine::Speed::Smooth, PlatzEngine::Speed::Natural, PlatzEngine::Speed::Tight })
            {
                Run s = r; s.amount = 1.0f; s.speed = sp; const auto ot = render (tone, voice, sr, s);
                const double depth = bandDb (ot.l, sr, 1000, 4, a, b) - bandDb (tone.l, sr, 1000, 4, a, b);
                const double hi = shareDb (ot.l, sr, a, 3000, 20000), lo = shareDb (ot.l, sr, a, 20, 330);
                std::printf ("moving filters on a 1 kHz tone (speed %d): tone moves by %.1f dB; share of the power above 3 kHz %.1f dB, below 330 Hz %.1f dB\n", (int) sp, depth, hi, lo);
                check (depth < -1.0 && hi < -90 && lo < -80, "no zipper noise while the cut moves");
            }
        }

        // 11. steady state: what the display says = what really happens
        {
            Stereo white; white.l.resize ((size_t) total); white.r.resize ((size_t) total); std::vector<float> steady ((size_t) total);
            std::mt19937 rng (3); std::uniform_real_distribution<float> u (-0.5f, 0.5f); Bp vf (sr, 1500, 0.8);
            for (int i = 0; i < total; ++i) { white.l[(size_t) i] = white.r[(size_t) i] = u (rng); steady[(size_t) i] = (float) vf.run (u (rng)) * 0.9f; }
            Run s = r; s.amount = 0.8f; s.speed = PlatzEngine::Speed::Smooth; PlatzEngine es; const auto ow = render (white, steady, sr, s, &es);
            double worstErr = 0; std::printf ("steady voice, display vs. measured: ");
            for (double f : { 200.0, 400.0, 800.0, 1500.0, 3000.0, 6000.0 })
            { const double meas = bandDb (ow.l, sr, f, 8, (int) (sr * 4), total) - bandDb (white.l, sr, f, 8, (int) (sr * 4), total), disp = es.responseDb ((float) f); std::printf ("%g Hz %+.1f / %+.1f   ", f, disp, meas); worstErr = std::max (worstErr, std::abs (meas - disp)); }
            std::printf ("dB\n"); check (worstErr < 1.2, "the curve on screen matches the audio within about 1 dB");
        }

        // 12. speed
        { Run s = r; const auto t0 = std::chrono::steady_clock::now(); render (beat, voice, sr, s); const double sec = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
          std::printf ("CPU: %.0f s of stereo audio in %.2f s  (%.1f %% of one core)\n", total / sr, sec, 100 * sec / (total / sr)); }
    }
    std::printf ("\n%s\n", fails == 0 ? "ALL CHECKS PASSED" : "SOME CHECKS FAILED");
    return fails == 0 ? 0 : 1;
}

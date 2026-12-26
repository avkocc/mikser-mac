// Harmony ("Mikser Harmony") offline: a sung line in a known key -> the notes are heard right, the scale is found,
// the chords do not rub against the voice, every voice stays in the key and inside the loop.
// Plain C++:  g++ -O2 -std=c++17 -ISource/Harmony Tests/HarmonyTest.cpp -o HarmonyTest
// With a file: HarmonyTest take.wav 130 8   (prints what it hears in a recording that starts on the 1)
#include "HarmonyBrain.h"
#include <cstdio>
#include <cstring>
#include <random>
#include <fstream>
using namespace Harmony;
static int fails = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; }

static const double sr = 48000.0;
struct Line { std::vector<Sung> notes; int tonic; bool minor; };
/** A voice-like tone: glides into the note, vibrato, a little noise, sung flat or sharp by `detune` semitones. */
static std::vector<float> sing (const std::vector<Sung>& notes, double bpm, double detune, unsigned seed)
{
    const double B = 60.0 / bpm; std::vector<float> y ((size_t) ((34.0 * B) * sr), 0.0f); std::mt19937 rng (seed); std::normal_distribution<float> nz (0.0f, 1.0f);
    for (const auto& s : notes)
    {
        const int n = (int) ((s.b - s.a) * B * sr), at = (int) (s.a * B * sr); double ph = 0;
        for (int i = 0; i < n && at + i < (int) y.size(); ++i)
        {
            const double t = i / sr, f = 440.0 * std::pow (2.0, (s.midi - 69 + detune - 1.2 * std::exp (-t / 0.03) + 0.3 * std::sin (6.2831853 * 5.5 * t) * std::min (1.0, t / 0.15)) / 12.0);
            ph += 6.2831853 * f / sr; double x = 0; for (int h = 1; h < 10; ++h) x += std::sin (h * ph) / std::pow ((double) h, 1.2) * (1.0 + 0.8 * std::exp (-std::pow ((h * f - 700.0) / 300.0, 2.0)));
            const double env = std::min (1.0, t / 0.02) * std::min (1.0, ((n - i) / sr) / 0.03);
            y[(size_t) (at + i)] += (float) (x * env * 0.2 * s.w) + (i < (int) (0.03 * sr) ? nz (rng) * 0.03f : 0.0f);
        }
    }
    for (auto& v : y) v += nz (rng) * 0.002f;
    return y;
}
static Line makeLine (std::mt19937& rng)
{
    static const int scl[2][7] = { { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 } };
    static const int progs[2][3][4] = { { { 0, 4, 5, 3 }, { 5, 3, 0, 4 }, { 0, 5, 3, 4 } }, { { 0, 5, 2, 6 }, { 0, 3, 5, 4 }, { 0, 6, 5, 6 } } };
    static const std::vector<std::vector<double>> rh = { { 0, 1, 2, 3 }, { 0, 0.5, 1, 2, 3 }, { 0, 1.5, 2.5, 3 }, { 0, 0.75, 1.5, 2, 3 }, { 0, 2 } };
    Line L; L.tonic = (int) (rng() % 12); L.minor = rng() % 2; const int* sc = scl[L.minor ? 1 : 0]; const int* pr = progs[L.minor ? 1 : 0][rng() % 3];
    std::vector<int> all; for (int m = 57; m < 74; ++m) for (int i = 0; i < 7; ++i) if (mod12 (m - L.tonic) == sc[i]) all.push_back (m);
    int prev = all[all.size() / 2]; std::uniform_real_distribution<double> u (0.0, 1.0);
    for (int bar = 0; bar < 8; ++bar)
    {
        const int d = pr[bar % 4]; int ct[3] = { mod12 (L.tonic + sc[d % 7]), mod12 (L.tonic + sc[(d + 2) % 7]), mod12 (L.tonic + sc[(d + 4) % 7]) }; const auto& on = rh[rng() % rh.size()];
        for (size_t i = 0; i < on.size(); ++i)
        {
            const double e = i + 1 < on.size() ? on[i + 1] : 4.0; std::vector<int> c;
            const bool tone = std::abs (on[i] - std::floor (on[i])) < 1.0e-9 && u (rng) < 0.75;
            for (int m : all) { const int pc = mod12 (m); if (tone ? (pc == ct[0] || pc == ct[1] || pc == ct[2]) : std::abs (m - prev) <= 4) c.push_back (m); }
            if (c.empty()) c = all;
            int best = c[0]; for (int m : c) if (std::abs (m - prev) < std::abs (best - prev) || (std::abs (m - prev) == std::abs (best - prev) && u (rng) < 0.5)) best = m;
            if (u (rng) < 0.35) best = c[rng() % c.size()];
            prev = best; L.notes.push_back ({ bar * 4 + on[i], bar * 4 + on[i] + (e - on[i]) * (0.6 + 0.4 * u (rng)), best, (float) (0.7 + 0.6 * u (rng)) });
        }
    }
    return L;
}
static bool readWav (const char* path, std::vector<float>& mono, double& rate)
{
    std::ifstream f (path, std::ios::binary); if (! f) return false; std::vector<char> d ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>()); if (d.size() < 44) return false;
    auto u16 = [&] (size_t p) { return (unsigned) (unsigned char) d[p] | ((unsigned) (unsigned char) d[p + 1] << 8); }; auto u32 = [&] (size_t p) { return u16 (p) | (u16 (p + 2) << 16); };
    size_t p = 12; unsigned fmt = 1, ch = 2, bits = 16; rate = 44100;
    while (p + 8 <= d.size())
    {
        const unsigned len = u32 (p + 4);
        if (! std::memcmp (&d[p], "fmt ", 4)) { fmt = u16 (p + 8); ch = u16 (p + 10); rate = u32 (p + 12); bits = u16 (p + 22); }
        if (! std::memcmp (&d[p], "data", 4))
        {
            const size_t bytes = bits / 8, frames = std::min ((size_t) len, d.size() - p - 8) / (bytes * ch); mono.resize (frames);
            for (size_t i = 0; i < frames; ++i) { double s = 0; for (unsigned c = 0; c < ch; ++c) { const size_t q = p + 8 + (i * ch + c) * bytes; double v = 0;
                if (fmt == 3 && bits == 32) { float x; std::memcpy (&x, &d[q], 4); v = x; } else if (bits == 16) v = (short) u16 (q) / 32768.0; else if (bits == 24) { int x = (int) (u16 (q) | ((unsigned) (unsigned char) d[q + 2] << 16)); if (x & 0x800000) x -= 0x1000000; v = x / 8388608.0; } else if (bits == 32) v = (int) u32 (q) / 2147483648.0;
                s += v; } mono[i] = (float) (s / ch); }
            return true;
        }
        p += 8 + len + (len & 1);
    }
    return false;
}
static void show (const Result& R)
{
    static const char* styles[3] = { "Dark", "Emotional", "Simple" };
    std::printf ("  %s  centre %sm  friction %.3f : ", styles[R.style], noteNames[R.centre], R.friction()); for (const auto& c : R.chords) std::printf ("%s ", c.name.c_str()); std::printf ("\n");
}

int main (int argc, char** argv)
{
    if (argc >= 3)
    {
        std::vector<float> x; double rate = 0; if (! readWav (argv[1], x, rate)) { std::printf ("cannot read %s\n", argv[1]); return 1; }
        const double bpm = std::atof (argv[2]); const int bars = argc > 3 ? std::atoi (argv[3]) : 8; float tune = 0;
        const float sure = argc > 4 ? (float) std::atof (argv[4]) : 0.2f, maybe = argc > 5 ? (float) std::atof (argv[5]) : 0.45f;
        const auto nb = toBeats (toNotes (trackPitch (x.data(), (int) x.size(), rate, sure, maybe), &tune), bpm);
        { double tot = 0; const auto H = barHist (nb, bars); std::printf ("  sung per bar:"); for (const auto& h : H) { float v = 0; for (float q : h) v += q; std::printf (" %.1f", v); } for (const auto& s : nb) tot += s.b - s.a; std::printf ("  | total %.1f beats\n", tot); }
        const auto k = findKey (nb); std::printf ("%d notes, tuning %+.0f cents, enough singing: %s\n", (int) nb.size(), tune, k.enough ? "yes" : "no");
        for (int i = 0; i < 3; ++i) std::printf ("  %s %.0f%%\n", k.scales[(size_t) i].name().c_str(), k.scales[(size_t) i].p * 100.0f);
        std::printf ("  fits:"); for (int t : k.fits) std::printf (" %sm/%s", noteNames[mod12 (t + 9)], noteNames[t]); std::printf ("\n");
        for (int s = 0; s < numStyles; ++s) { const auto R = think (nb, bars, s); show (R); if (s == 0) for (const auto& c : R.chords) std::printf ("      bar %d  %s\n", c.bar + 1, explain (c).c_str()); }
        return 0;
    }
    std::mt19937 rng (5); int heard = 0, scaleOk = 0, scaleListed = 0, N = 12; double worstFriction = 0, sumFriction = 0; bool inKey = true, inLoop = true, mono = true, tuneOk = true;
    for (int t = 0; t < N; ++t)
    {
        const auto L = makeLine (rng); const double bpm = 120 + (double) (rng() % 30), detune = ((int) (rng() % 61) - 30) / 100.0; const auto y = sing (L.notes, bpm, detune, (unsigned) t + 1);
        float tune = 0; const auto nb = toBeats (toNotes (trackPitch (y.data(), (int) y.size(), sr), &tune), bpm);
        // heard right: on a fine grid, the note found is the note sung
        int same = 0, all = 0; for (double g = 0; g < 32.0; g += 0.05) { int want = -1, got = -1; for (const auto& s : L.notes) if (g >= s.a + 0.08 && g < s.b - 0.08) want = s.midi; for (const auto& s : nb) if (g >= s.a && g < s.b) got = s.midi; if (want >= 0) { ++all; same += got == want; } }
        heard += same >= all * 0.93; tuneOk = tuneOk && std::abs (tune - detune * 100.0) < 12.0;
        const int major = L.minor ? mod12 (L.tonic + 3) : L.tonic; const auto k = findKey (nb); scaleOk += k.scales[0].majorTonic == major; scaleListed += std::find (k.fits.begin(), k.fits.end(), major) != k.fits.end();
        for (int s = 0; s < numStyles; ++s)
        {
            const auto R = think (nb, 8, s); if (! R.valid) { inLoop = false; continue; }
            worstFriction = std::max (worstFriction, (double) R.friction()); sumFriction += R.friction();
            for (const auto* v : { &R.chordNotes, &R.bass, &R.harmony, &R.melody }) for (const auto& n : *v) { inKey = inKey && inMinor (R.centre, n.pitch); inLoop = inLoop && n.start >= 0.0 && n.start + n.length <= 32.0 + 1.0e-6 && n.length > 0.0; }
            for (size_t i = 1; i < R.melody.size(); ++i) mono = mono && R.melody[i].start >= R.melody[i - 1].start + R.melody[i - 1].length - 1.0e-6;
        }
    }
    std::printf ("heard right %d/%d, scale first %d/%d, scale listed %d/%d, friction mean %.3f worst %.3f\n", heard, N, scaleOk, N, scaleListed, N, sumFriction / (N * 3), worstFriction);
    check (heard == N, "every sung line is heard note for note (vibrato, glides, out of tune by up to 30 cents)");
    check (tuneOk, "how far the singer is off 440 Hz is measured to 12 cents");
    check (scaleListed == N, "the true scale is always among the scales it offers");
    check (scaleOk >= N * 2 / 3, "and it is the first choice for most lines");
    check (sumFriction / (N * 3) < 0.08 && worstFriction < 0.3, "chords do not rub against the voice");
    check (inKey, "chords, 808, harmony and the cleaned line stay in the key");
    check (inLoop, "all notes lie inside the loop");
    check (mono, "the cleaned line is one note at a time");
    {   // a chord the user picked is kept, the others adapt
        const auto L = makeLine (rng); const auto R0 = think (L.notes, 8, Dark); std::vector<int> picks (8, -1); const int want = R0.chords[2].alternatives.back(); picks[2] = want;
        const auto R1 = think (L.notes, 8, Dark, 0, picks); check (R1.chords[2].deg * numVar + R1.chords[2].var == want, "a chord picked by hand is kept");
        const auto R2 = think (L.notes, 8, Dark, 1); check (R2.centre != R0.centre && R2.valid, "another scale can be chosen");
        const auto R3 = think (L.notes, 8, Simple); check (R3.chords.size() == 4 && R3.chords[0].bars == 2, "Simple changes chord every two bars");
        const auto E = think ({}, 8, Dark); check (! E.valid, "nothing sung: no result, no crash");
    }
    std::printf (fails == 0 ? "\nALL OK\n" : "\n%d FAILED\n", fails);
    return fails;
}

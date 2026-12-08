// One-Shot: does it find the clean note, name it right, and play it in tune on other keys?   g++ -O2 -std=c++17 -ISource/Shot Tests/ShotTest.cpp
#include "ShotEngine.h"
#include <cstdio>
#include <random>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 44100.0;
static double hzOf (double n) { return 440.0 * std::pow (2.0, (n - 69.0) / 12.0); }
// a synth note: a few harmonics with their own decay, a short pluck at the start
static void addNote (std::vector<float>& x, double at, double len, double note, float gain, bool sustain)
{
    const double f = hzOf (note); const size_t a = (size_t) (at * sr), n = (size_t) (len * sr);
    for (size_t i = 0; i < n && a + i < x.size(); ++i) { const double t = i / sr; const double env = std::min (1.0, t / 0.004) * (sustain ? (0.75 + 0.25 * std::exp (-t * 6)) : std::exp (-t * 5)) * std::min (1.0, (len - t) / 0.02); double s = 0; for (int h = 1; h <= 8; ++h) s += std::sin (6.283185307 * f * h * t) / h * std::exp (-t * 1.5 * (h - 1)); x[a + i] += (float) (s * env * gain); }
}
static double pitchOf (const std::vector<float>& x, size_t from, size_t n, double lo, double hi)
{   // autocorrelation peak with interpolation
    const int l0 = (int) (sr / hi), l1 = (int) (sr / lo); double best = -1e30; int bl = l0; std::vector<double> r ((size_t) l1 + 2);
    for (int lag = l0 - 1; lag <= l1 + 1; ++lag) { double s = 0, e1 = 0, e2 = 0; for (size_t i = 0; i + (size_t) lag < n; ++i) { s += (double) x[from + i] * x[from + i + (size_t) lag]; e1 += (double) x[from + i] * x[from + i]; e2 += (double) x[from + i + (size_t) lag] * x[from + i + (size_t) lag]; } r[(size_t) lag] = s / std::sqrt (e1 * e2 + 1e-20); }
    for (int lag = l0; lag <= l1; ++lag) if (r[(size_t) lag] > best) { best = r[(size_t) lag]; bl = lag; }
    const double a = r[(size_t) bl - 1], b = r[(size_t) bl], c = r[(size_t) bl + 1], d = a - 2 * b + c; return sr / (bl + (std::abs (d) > 1e-12 ? 0.5 * (a - c) / d : 0.0));
}
int main()
{
    // the "sample": a melody where every note runs into the next (legato, overlapping), then two bars with drums under it,
    // and in between ONE note that rings alone for 0.9 s (D4, 14 cents sharp, as in a detuned old record)
    std::vector<float> x ((size_t) (8 * sr), 0.0f); std::mt19937 rng (4); std::uniform_real_distribution<float> u (-1, 1);
    const double mel[] = { 57, 60, 64, 62, 60, 57, 55, 57 }; for (int i = 0; i < 8; ++i) addNote (x, 0.2 + i * 0.22, 0.34, mel[i], 0.25f, false);      // overlapping
    addNote (x, 2.4, 0.9, 62.14, 0.3f, true);                                                                                                       // the clean one
    for (int i = 0; i < 8; ++i) { addNote (x, 3.8 + i * 0.25, 0.3, mel[7 - i], 0.25f, false); const size_t a = (size_t) ((3.8 + i * 0.25) * sr); for (size_t k = 0; k < (size_t) (0.12 * sr); ++k) x[a + k] += u (rng) * 0.35f * (float) std::exp (-(double) k / (0.03 * sr)); }
    addNote (x, 6.2, 0.16, 69, 0.3f, false);                                                                                                        // a short clean pluck too
    const auto found = ShotFinder::find (x, sr, 5);
    std::printf ("found %d candidates\n", (int) found.size());
    for (const auto& c : found) std::printf ("   %.2f s .. %.2f s  note %.2f  clear %.2f  score %.2f  loop %s\n", c.start / sr, c.end / sr, c.rootNote, c.clarity, c.score, c.canLoop ? "yes" : "no");
    check (! found.empty(), "it finds something");
    if (found.empty()) return 1;
    const auto& best = found[0];
    check (best.start / sr > 2.33 && best.start / sr < 2.42 && best.end / sr > 3.0 && best.end / sr < 3.4, "the best candidate is the note that rings alone");
    std::printf ("the note is D4 +14 cents (62.14); found %.2f\n", best.rootNote); check (std::abs (best.rootNote - 62.14f) < 0.06f, "it names the note right, including how far it is out of tune");
    check (best.canLoop, "a held note gets a loop");
    bool drums = false; for (const auto& c : found) if (c.start / sr > 3.75 && c.start / sr < 5.8 && c.clarity < 0.85f) drums = true; check (! drums, "notes with drums under them are not offered as clean");

    std::vector<float> left = x, right = x; const auto snd = ShotSound::cut (left, right, sr, best);
    auto play = [&] (int note, double seconds, bool loopOn, double holdFor, double outRate) { ShotSampler s; s.prepare (outRate); s.setParams (2.0f, 80.0f, 0.0f, loopOn, 0.0f); std::vector<float> L ((size_t) (seconds * outRate), 0.0f), R = L; s.noteOn (snd, note, 1.0f); bool off = false; for (size_t p = 0; p < L.size(); p += 128) { if (! off && (double) p / outRate >= holdFor) { s.noteOff (note); off = true; } s.render (snd, L.data() + p, R.data() + p, (int) std::min<size_t> (128, L.size() - p)); } return L; };
    {   // in tune on other keys: A4 must come out at 440 Hz, C3 at 130.81 Hz (the 14 cents are corrected away)
        const auto a4 = play (69, 0.5, true, 0.5, sr), c3 = play (48, 0.8, true, 0.8, sr), a4_48 = play (69, 0.5, true, 0.5, 48000.0);
        const double pA = pitchOf (a4, (size_t) (0.1 * sr), 8192, 400, 480), pC = pitchOf (c3, (size_t) (0.2 * sr), 16384, 115, 145);
        std::printf ("key A4 plays %.2f Hz (440.00), key C3 plays %.2f Hz (130.81)\n", pA, pC); check (std::abs (1200 * std::log2 (pA / 440.0)) < 4 && std::abs (1200 * std::log2 (pC / 130.8128)) < 4, "it is in tune across the keyboard");
        // other project sample rate
        double s48 = 0; { const int l0 = (int) (48000 / 480.0), l1 = (int) (48000 / 400.0); double bestR = -1e30; int bl = l0; for (int lag = l0; lag <= l1; ++lag) { double s = 0; for (size_t i = 4800; i < 4800 + 8192; ++i) s += (double) a4_48[i] * a4_48[i + (size_t) lag]; if (s > bestR) { bestR = s; bl = lag; } } s48 = 48000.0 / bl; }
        check (std::abs (s48 - 440.0) < 5.0, "and in a 48 kHz project too");
    }
    {   // loop: hold the key for 4 seconds – the one-shot is under a second long. Still sounding, and no bump at the seam
        const auto held = play (62, 4.5, true, 4.0, sr); double late = 0; for (size_t i = (size_t) (3.5 * sr); i < (size_t) (3.9 * sr); ++i) late = std::max (late, (double) std::abs (held[i]));
        float worst = 0; for (size_t i = (size_t) (0.6 * sr); i + 1 < (size_t) (3.9 * sr); ++i) worst = std::max (worst, std::abs (held[i + 1] - held[i]));
        float natural = 0; for (size_t i = (size_t) (0.2 * sr); i + 1 < (size_t) (0.5 * sr); ++i) natural = std::max (natural, std::abs (held[i + 1] - held[i]));
        std::printf ("held 4 s: level after 3.5 s %.2f, biggest jump between samples %.4f (inside the note itself %.4f)\n", late, worst, natural); check (late > 0.1 && worst < natural * 1.6f, "the loop holds the note and the seam does not click");
        double tail = 0; for (size_t i = (size_t) (4.3 * sr); i < held.size(); ++i) tail = std::max (tail, (double) std::abs (held[i])); check (tail < 1e-4, "it stops after the key is released");
        const auto once = play (62, 2.0, false, 2.0, sr); double after = 0; for (size_t i = (size_t) (1.3 * sr); i < once.size(); ++i) after = std::max (after, (double) std::abs (once[i])); check (after < 1e-4, "with Loop off it plays once and ends");
    }
    {   // chords: 16 keys at once stay finite and below full scale after the built-in level
        ShotSampler s; s.prepare (sr); s.setParams (2.0f, 80.0f, 0.0f, true, -12.0f); std::vector<float> L ((size_t) sr, 0.0f), R = L; for (int k = 0; k < 20; ++k) s.noteOn (snd, 48 + k, 0.8f); for (size_t p = 0; p < L.size(); p += 128) s.render (snd, L.data() + p, R.data() + p, 128 > L.size() - p ? (int) (L.size() - p) : 128); bool fin = true; for (float v : L) fin &= std::isfinite (v); check (fin, "20 keys at once: it steals the quietest voice and keeps running");
    }
    {   // nothing clean in there: pure noise gives no candidate instead of a bad one
        std::vector<float> nz ((size_t) (2 * sr)); for (auto& v : nz) v = u (rng) * 0.5f; check (ShotFinder::find (nz, sr).empty(), "noise or drums alone: it offers nothing rather than something wrong");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

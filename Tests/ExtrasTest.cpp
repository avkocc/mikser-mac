// Drive 0.3 and Delay 0.2 extras.   g++ -O2 -std=c++17 -ISource/Glut -ISource/Echo Tests/ExtrasTest.cpp
#include "GlutEngine.h"
#include "EchoEngine.h"
#include <cstdio>
#include <vector>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static double level (const std::vector<float>& x, double sr, double hz, size_t from) { double re = 0, im = 0; const size_t n = x.size() - from; for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (6.283185307 * i / n); re += x[from + i] * w * std::cos (6.283185307 * hz * i / sr); im += x[from + i] * w * std::sin (6.283185307 * hz * i / sr); } return 20 * std::log10 (2 * std::sqrt (re * re + im * im) / (0.5 * n) + 1e-12); }
int main()
{
    const double sr = 192000;
    auto drive = [&] (double hz, float tone, float clean) { GlutEngine e; e.prepare (sr, 1); e.setExtras (tone, clean); e.setParams (0.8f, GlutEngine::Transistor, 0.0f, 1.0f, 0.0f); e.reset(); std::vector<float> x ((size_t) sr); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.25f * (float) std::sin (6.283185307 * hz * i / sr); for (size_t p = 0; p < x.size(); p += 256) { float* io[1] = { x.data() + p }; e.process (io, 1, 256); } return x; };
    const auto a = drive (60, 0, 20), b = drive (60, 0, 200);
    const double h3a = level (a, sr, 180, a.size() / 2) - level (a, sr, 60, a.size() / 2), h3b = level (b, sr, 180, b.size() / 2) - level (b, sr, 60, b.size() / 2);
    std::printf ("Drive, 60 Hz at Drive 80 %%: 3rd harmonic %.1f dB under the note, with Clean Lows 200 Hz %.1f dB\n", h3a, h3b); check (h3b < h3a - 12, "Clean Lows keeps the bottom out of the circuit");
    const auto m = drive (1000, 0, 20), mc = drive (1000, 0, 200); const double dm = level (mc, sr, 3000, m.size() / 2) - level (m, sr, 3000, m.size() / 2);
    std::printf ("       1 kHz: 3rd harmonic changes by %+.1f dB with Clean Lows\n", dm); check (std::abs (dm) < 3, "the mids still get their colour");
    const auto lo0 = drive (150, 0, 20), loB = drive (150, 1, 20), hi0 = drive (6000, 0, 20), hiB = drive (6000, 1, 20), hiD = drive (6000, -1, 20);
    const double dl = level (loB, sr, 150, lo0.size() / 2) - level (lo0, sr, 150, lo0.size() / 2), dh = level (hiB, sr, 6000, hi0.size() / 2) - level (hi0, sr, 6000, hi0.size() / 2), dd = level (hiD, sr, 6000, hi0.size() / 2) - level (hi0, sr, 6000, hi0.size() / 2);
    std::printf ("       Tone bright: 150 Hz %+.1f dB, 6 kHz %+.1f dB. Tone dark: 6 kHz %+.1f dB\n", dl, dh, dd); check (dl < -3 && dh > 3 && dd < -3, "Tone tilts darker and brighter");

    const double er = 48000;
    auto echo = [&] (float off, float mod, bool lofi) { EchoEngine e; e.prepare (er); e.setExtras (off, mod, lofi); e.setParams (200.0f, 0.0f, 20.0f, 20000.0f, 0.0f, false, 0.0f, 1.0f); e.snap(); e.reset(); std::vector<float> l ((size_t) er, 0.0f), r ((size_t) er, 0.0f); for (int i = 0; i < 2400; ++i) l[(size_t) i] = r[(size_t) i] = 0.5f * (float) std::sin (6.283185307 * 1000.0 * i / er) * (float) (0.5 - 0.5 * std::cos (6.283185307 * i / 2400.0)); for (size_t p = 0; p < l.size(); p += 256) { float* io[2] = { l.data() + p, r.data() + p }; e.process (io, 2, (int) std::min<size_t> (256, l.size() - p)); } return std::pair<std::vector<float>, std::vector<float>> (l, r); };
    auto peakAt = [] (const std::vector<float>& x) { size_t b = 0; for (size_t i = 0; i < x.size(); ++i) if (std::abs (x[i]) > std::abs (x[b])) b = i; return b; };
    const auto w = echo (20.0f, 0.0f, false); const double lMs = peakAt (w.first) / er * 1000.0, rMs = peakAt (w.second) / er * 1000.0;
    std::printf ("Delay, Width 20 ms: the echo arrives left after %.1f ms, right after %.1f ms\n", lMs, rMs); check (std::abs (lMs - 225) < 3 && std::abs (rMs - lMs - 20) < 1.5, "Width delays the right side");
    const auto c = echo (0.0f, 0.0f, false), f = echo (0.0f, 0.0f, true); double diff = 0, ref = 0; for (size_t i = 0; i < c.first.size(); ++i) { diff += std::pow (f.first[i] - c.first[i], 2); ref += std::pow (c.first[i], 2); }
    std::printf ("       Lo-Fi adds grain %.1f dB under the echo\n", 10 * std::log10 (diff / ref)); check (diff / ref > 1e-4 && diff / ref < 0.5, "Lo-Fi roughens the repeats without wrecking them");
    const auto md = echo (0.0f, 1.0f, false); bool fin = true; for (float v : md.first) fin &= std::isfinite (v); check (fin && std::abs ((double) peakAt (md.first) / er * 1000.0 - 225) < 8, "Mod keeps the echo in place");
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

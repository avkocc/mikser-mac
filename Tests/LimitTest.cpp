// Limit: does anything get past the ceiling, and is it clean while it works?   g++ -O2 -std=c++17 -ISource/Limit Tests/LimitTest.cpp
#include "LimitEngine.h"
#include <cstdio>
#include <random>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 48000.0;
static std::vector<float> run (std::vector<float> x, float gain, float ceil, float rel, int* lat = nullptr, float* gr = nullptr)
{ LimitEngine e; e.prepare (sr, 1); e.setParams (gain, ceil, rel); e.reset(); if (lat) *lat = e.getLatencySamples(); float m = 0; for (size_t p = 0; p < x.size(); p += 96) { float* io[1] = { x.data() + p }; e.process (io, 1, (int) std::min<size_t> (96, x.size() - p)); m = std::max (m, e.getReductionDb()); } if (gr) *gr = m; return x; }
int main()
{
    std::mt19937 rng (9); std::uniform_real_distribution<float> u (-1, 1);
    {   // nothing passes: loud noise bursts, a drum-like hit, a square wave, all pushed 12 dB into it
        std::vector<float> x ((size_t) (4 * sr)); for (size_t i = 0; i < x.size(); ++i) { const double t = i / sr; x[i] = t < 1 ? u (rng) : t < 2 ? (float) (std::sin (6.2831853 * 55 * t) * std::exp (-8 * std::fmod (t, 0.25))) : t < 3 ? (std::fmod (t, 0.01) < 0.005 ? 0.9f : -0.9f) : u (rng) * (std::fmod (t, 0.1) < 0.002 ? 1.0f : 0.05f); }
        float gr = 0; const auto y = run (x, 12.0f, -1.0f, 120.0f, nullptr, &gr); float pk = 0; for (float v : y) pk = std::max (pk, std::abs (v));
        std::printf ("pushed 12 dB into a -1 dB ceiling: highest output %.3f dBFS, most reduction %.1f dB\n", 20 * std::log10 (pk), gr); check (pk <= 0.8913f, "nothing gets past the ceiling");
    }
    {   // below the ceiling it does nothing but delay
        std::vector<float> x ((size_t) sr); for (auto& v : x) v = u (rng) * 0.5f; int lat = 0; const auto y = run (x, 0.0f, -1.0f, 120.0f, &lat); double d = 0; for (size_t i = 0; i + (size_t) lat < x.size(); ++i) d = std::max (d, (double) std::abs (y[i + (size_t) lat] - x[i]));
        std::printf ("below the ceiling: difference %.1e (delay %d samples = %.1f ms)\n", d, lat, lat / sr * 1000); check (d < 1e-6, "quiet material passes untouched");
    }
    {   // clean: a 1 kHz tone pushed 6 dB over. Distortion of a hard clipper would be about -17 dB; a limiter should be far below
        std::vector<float> x ((size_t) (2 * sr)); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.89f * (float) std::sin (6.2831853 * 1000.0 * i / sr);
        const auto y = run (x, 6.0f, -1.0f, 120.0f); auto level = [&] (double hz) { double re = 0, im = 0; const size_t a = (size_t) sr, n = (size_t) sr; for (size_t i = 0; i < n; ++i) { const double wv = 0.5 - 0.5 * std::cos (6.2831853 * i / n); re += y[a + i] * wv * std::cos (6.2831853 * hz * i / sr); im += y[a + i] * wv * std::sin (6.2831853 * hz * i / sr); } return 20 * std::log10 (2 * std::sqrt (re * re + im * im) / (0.5 * n) + 1e-12); };
        const double f1 = level (1000), h3 = level (3000), h5 = level (5000); std::printf ("1 kHz pushed 6 dB over: 3rd harmonic %.0f dB, 5th %.0f dB under the tone\n", h3 - f1, h5 - f1); check (h3 - f1 < -45 && h5 - f1 < -45, "a steady tone stays clean (no clipping sound)");
    }
    {   // one peak in a quiet passage: the level is back within a few hundred ms, and the dip starts before the peak (look-ahead)
        std::vector<float> x ((size_t) (2 * sr)); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.3f * (float) std::sin (6.2831853 * 440.0 * i / sr); x[(size_t) sr] = 2.5f; int lat = 0; const auto y = run (x, 0.0f, -1.0f, 120.0f, &lat);
        auto amp = [&] (double t0) { float m = 0; for (size_t i = (size_t) (t0 * sr); i < (size_t) ((t0 + 0.0023) * sr); ++i) m = std::max (m, std::abs (y[i + (size_t) lat])); return m; };
        std::printf ("a single peak: level just before it %.2f, 50 ms after %.2f, 400 ms after %.2f (untouched = 0.30)\n", amp (0.9975), amp (1.05), amp (1.4)); check (amp (0.9975) < 0.29f && amp (1.05) > 0.15f && amp (1.4) > 0.28f && y[(size_t) sr + (size_t) lat] <= 0.8913f, "the dip is there before the peak and gone soon after");
    }
    {   // no steps in the gain: biggest change between two neighbouring samples of a slow sine through heavy limiting
        std::vector<float> x ((size_t) sr); for (size_t i = 0; i < x.size(); ++i) x[i] = (float) std::sin (6.2831853 * 60.0 * i / sr) * (i % 9600 < 400 ? 2.0f : 0.5f); const auto y = run (x, 0.0f, -1.0f, 60.0f); float worst = 0; for (size_t i = 1000; i + 1 < y.size(); ++i) worst = std::max (worst, std::abs (y[i + 1] - y[i]));
        std::printf ("biggest jump between two samples: %.3f\n", worst); check (worst < 0.2f, "the gain moves in ramps, not in steps");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

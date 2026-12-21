// Mikser Multiband: flat when idle, each band compresses only its own range.   g++ -O2 -std=c++17 -ISource/Multi Tests/MultiTest.cpp
#include "MultiEngine.h"
#include <cstdio>
#include <vector>
#include <complex>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
static const double sr = 48000.0;
int main()
{
    {   // the four bands added back: magnitude flat (all-pass), from 20 Hz to 20 kHz
        MultiEngine e; e.prepare (sr); MultiEngine::Params p; e.setParams (p);
        const int N = 1 << 16; std::vector<double> h (N); for (int i = 0; i < N; ++i) { double b[4]; e.splitForTest (i == 0 ? 1.0 : 0.0, b); h[(size_t) i] = b[0] + b[1] + b[2] + b[3]; }
        double worst = 0; for (double f = 20; f <= 20000; f *= 1.05) { std::complex<double> s = 0; for (int i = 0; i < N; ++i) s += h[(size_t) i] * std::polar (1.0, -2 * M_PI * f * i / sr); worst = std::max (worst, std::abs (20 * std::log10 (std::abs (s)))); }
        std::printf ("bands summed, 20 Hz - 20 kHz: worst deviation %.3f dB\n", worst); check (worst < 0.05, "split and sum is flat");
    }
    auto level = [] (const std::vector<float>& y) { double s = 0; for (size_t i = y.size() / 2; i < y.size(); ++i) s += (double) y[i] * y[i]; return 10 * std::log10 (s / (y.size() / 2)); };
    auto tone = [] (double f, float a) { std::vector<float> x ((size_t) sr); for (size_t i = 0; i < x.size(); ++i) x[i] = a * (float) std::sin (2 * M_PI * f * i / sr); return x; };
    auto run = [] (MultiEngine& e, std::vector<float> x) { auto r = x; for (size_t p = 0; p < x.size(); p += 128) { float* io[2] = { x.data() + p, r.data() + p }; e.process (io, 2, (int) std::min<size_t> (128, x.size() - p)); } return x; };
    {   // only the low band works hard: a loud 60 Hz tone is compressed, a loud 3 kHz tone is not
        MultiEngine::Params p; p.band[0].thresholdDb = -30; p.band[0].ratio = 4; for (int b = 1; b < 4; ++b) p.band[(size_t) b].ratio = 1;
        MultiEngine e; e.prepare (sr); e.setParams (p); const auto lo = tone (60, 0.5f), hi = tone (3000, 0.5f);
        const double dLo = level (run (e, lo)) - level (lo); e.reset(); const double dHi = level (run (e, hi)) - level (hi);
        std::printf ("low band at -30 dB, ratio 4: 60 Hz tone %.1f dB, 3 kHz tone %.2f dB\n", dLo, dHi);
        check (dLo < -10 && std::abs (dHi) < 0.3, "each band only touches its own range");
    }
    {   // solo: only that band is heard
        MultiEngine::Params p; for (auto& b : p.band) b.ratio = 1; p.band[3].solo = true;
        MultiEngine e; e.prepare (sr); e.setParams (p); const auto lo = tone (60, 0.5f), hi = tone (12000, 0.5f);
        const double dLo = level (run (e, lo)) - level (lo); e.reset(); const double dHi = level (run (e, hi)) - level (hi);
        std::printf ("top band solo: 60 Hz %.1f dB, 12 kHz %.2f dB\n", dLo, dHi); check (dLo < -40 && std::abs (dHi) < 0.5, "solo lets only its band through");
    }
    {   // band gain is exact
        MultiEngine::Params p; for (auto& b : p.band) b.ratio = 1; p.band[2].gainDb = 4; MultiEngine e; e.prepare (sr); e.setParams (p); const auto x = tone (2000, 0.2f);
        const double d = level (run (e, x)) - level (x); std::printf ("+4 dB on band 3, 2 kHz tone: %.2f dB\n", d); check (std::abs (d - 4.0) < 0.3, "band gain does what it says");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

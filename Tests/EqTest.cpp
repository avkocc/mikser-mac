// Mikser EQ: does each band do what its numbers say, all the way up to 20 kHz?   g++ -O2 -std=c++17 -ISource/Eq Tests/EqTest.cpp
#include "EqEngine.h"
#include <limits>
#include <cstdio>
#include <random>
#include <complex>
#include <vector>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }

// the analog curves the bands should follow (RBJ prototypes)
static double analogDb (EqEngine::Type t, double f0, double g, double q, double hz)
{
    const double A = std::pow (10.0, g / 40.0), r = hz / f0, w2 = r * r; std::complex<double> s (0.0, r), num, den;
    switch (t)
    {
        case EqEngine::bell:      num = s * s + s * (A / q) + 1.0; den = s * s + s / (A * q) + 1.0; break;
        case EqEngine::lowShelf:  num = A * (s * s + std::sqrt (A) / q * s + A); den = A * s * s + std::sqrt (A) / q * s + 1.0; break;
        case EqEngine::highShelf: num = A * (A * s * s + std::sqrt (A) / q * s + 1.0); den = s * s + std::sqrt (A) / q * s + A; break;
        default: return 0.0;
    }
    (void) w2; return 20.0 * std::log10 (std::abs (num / den));
}

static double measure (EqEngine& e, double sr, double hz)
{   // run a sine through and compare levels after it settles
    e.reset(); const int n = (int) sr; std::vector<float> x ((size_t) n); for (int i = 0; i < n; ++i) x[(size_t) i] = 0.25f * (float) std::sin (2 * M_PI * hz * i / sr);
    auto in = x; float* io[1] = { x.data() }; for (int p = 0; p < n; p += 256) { float* b[1] = { x.data() + p }; e.process (b, 1, std::min (256, n - p)); } (void) io;
    double a = 0, b = 0; for (int i = n / 2; i < n; ++i) { a += (double) in[(size_t) i] * in[(size_t) i]; b += (double) x[(size_t) i] * x[(size_t) i]; } return 10 * std::log10 (b / a);
}

int main()
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::printf ("\n--- %g kHz ---\n", sr / 1000);
        // everyday settings (band up to 8 kHz, any Q) and "air" (12-16 kHz, gentle Q): how far from the analog curve, and how far a classic
        // bilinear (RBJ) EQ would be with the same settings
        double worst[2] = { 0, 0 }, worstRbj[2] = { 0, 0 };
        for (int kind = 0; kind < 2; ++kind)
            for (double f0 : kind == 0 ? std::vector<double> { 40.0, 120.0, 400.0, 1000.0, 2500.0, 5000.0, 8000.0 } : std::vector<double> { 12000.0, 14000.0, 16000.0 })
                for (double g : { -12.0, -4.0, 3.0, 9.0, 12.0 })
                    for (double q : kind == 0 ? std::vector<double> { 0.4, 0.71, 2.0, 6.0 } : std::vector<double> { 0.5, 0.71, 1.0 })
                        for (int band : { 1, 2, 6 })
                        {
                            if (band != 2 && q > 2.0) continue;
                            const auto t = EqEngine::typeOf (band); EqEngine::BandParams b; b.on = true; b.freq = f0; b.gainDb = g; b.q = q;
                            const auto r = EqEngine::rbj (t, f0, std::pow (10.0, g / 40.0), q, sr);
                            for (double hz = 20; hz <= std::min (20000.0, sr * 0.45); hz *= 1.06)
                            {
                                const double a = analogDb (t, f0, g, q, hz);
                                worst[kind] = std::max (worst[kind], std::abs (EqEngine::bandDb (band, b, sr, hz) - a));
                                worstRbj[kind] = std::max (worstRbj[kind], std::abs (10 * std::log10 (r.mag2 (2 * M_PI * hz / sr)) - a));
                            }
                        }
        std::printf ("bells & shelves up to 8 kHz: worst %.2f dB off the analog curve (classic bilinear EQ: %.2f dB)\n", worst[0], worstRbj[0]);
        std::printf ("air band 12-16 kHz:          worst %.2f dB off the analog curve (classic bilinear EQ: %.2f dB)\n", worst[1], worstRbj[1]);
        // the extreme corners of these grids (a -12 dB bell two octaves wide at 8 kHz) reach past Nyquist, where no
        // zero-latency filter can follow the analog curve; what counts is being far closer than a classic EQ
        if (sr < 60000)
        {
            check (worst[0] < 1.6 && worst[0] < worstRbj[0] * 0.4, "everyday bands follow the analog curve, far closer than a classic EQ");
            check (worst[1] < 3.2 && worst[1] < worstRbj[1] * 0.6, "air bands are clearly closer to analog than a classic EQ (no squeeze towards Nyquist)");
        }
        else check (worst[0] < 1.0 && worst[1] < 1.1, "at 96 kHz everything stays within 1 dB of the analog curve");
        // typical vocal moves: +-6 dB, Q 0.7..2, anywhere from 60 Hz to 10 kHz
        double typical = 0;
        for (double f0 : { 60.0, 200.0, 800.0, 2000.0, 3500.0, 6000.0 }) for (double g : { -6.0, -3.0, 3.0, 6.0 }) for (double q : { 0.7, 1.0, 2.0 }) for (int band : { 1, 2, 6 })
        { EqEngine::BandParams b; b.on = true; b.freq = f0; b.gainDb = g; b.q = q; const auto t = EqEngine::typeOf (band);
          for (double hz = 20; hz <= std::min (20000.0, sr * 0.45); hz *= 1.06) typical = std::max (typical, std::abs (EqEngine::bandDb (band, b, sr, hz) - analogDb (t, f0, g, q, hz))); }
        std::printf ("typical vocal moves (+-6 dB, Q 0.7-2, 60 Hz-6 kHz): worst %.2f dB off analog\n", typical);
        check (typical < 0.5, "typical moves sound like the analog curve");

        // a 12 kHz +6 dB bell really peaks at 12 kHz with +6 dB
        EqEngine::BandParams air; air.on = true; air.freq = 12000; air.gainDb = 6; air.q = 1.0;
        const double atF = EqEngine::bandDb (2, air, sr, 12000);
        std::printf ("12 kHz bell +6 dB: %.2f dB at 12 kHz\n", atF); check (std::abs (atF - 6.0) < 0.05, "the bell peaks exactly where and how much it says");

        // high/low pass slopes: one octave beyond the corner should be about slope dB down (plus the corner's own 3 dB)
        for (int s = 0; s < EqEngine::numSlopes; ++s)
        {
            EqEngine::BandParams hp; hp.on = true; hp.freq = 200; hp.slope = s; hp.q = 0.7071;
            const double at = EqEngine::bandDb (0, hp, sr, 200), oct2 = EqEngine::bandDb (0, hp, sr, 50), pass = EqEngine::bandDb (0, hp, sr, 2000);
            const double perOct = (EqEngine::bandDb (0, hp, sr, 25) - EqEngine::bandDb (0, hp, sr, 50));
            std::printf ("HP %2d dB/oct: %.1f dB at the corner, %.1f per octave far below, %.2f dB in the pass band\n", EqEngine::slopeDb[s], at, -perOct, pass);
            check (std::abs (at + 3.01) < 0.3 && std::abs (-perOct - EqEngine::slopeDb[s]) < 1.0 && std::abs (pass) < 0.1, "high pass: -3 dB at the corner, the slope it says, flat above");
            (void) oct2;
            EqEngine::BandParams lp = hp; lp.freq = 8000;
            const double lAt = EqEngine::bandDb (7, lp, sr, 8000), lPass = EqEngine::bandDb (7, lp, sr, 500);
            check (std::abs (lAt + 3.01) < 0.4 && std::abs (lPass) < 0.1, "low pass: -3 dB at the corner, flat below");
        }

        // the real engine agrees with the picture
        EqEngine e; e.prepare (sr, 1);
        e.setBand (0, true, 80, 0, 0.7071, 3); e.setBand (2, true, 300, -4, 1.4, 1); e.setBand (4, true, 3000, 3, 0.8, 1); e.setBand (6, true, 10000, 4, 0.7, 1); e.setOutput (-1.0); e.snap();
        double worstE = 0;
        for (double hz : { 50.0, 120.0, 300.0, 1000.0, 3000.0, 7000.0, 12000.0, 17000.0 })
        {
            EqEngine::BandParams b0, b2, b4, b6; b0 = { true, 80, 0, 0.7071, 3 }; b2 = { true, 300, -4, 1.4, 1 }; b4 = { true, 3000, 3, 0.8, 1 }; b6 = { true, 10000, 4, 0.7, 1 };
            const double want = EqEngine::bandDb (0, b0, sr, hz) + EqEngine::bandDb (2, b2, sr, hz) + EqEngine::bandDb (4, b4, sr, hz) + EqEngine::bandDb (6, b6, sr, hz) - 1.0;
            worstE = std::max (worstE, std::abs (measure (e, sr, hz) - want));
        }
        std::printf ("engine vs curve: worst %.2f dB\n", worstE); check (worstE < 0.1, "what you hear is what the curve shows");
    }

    {   // all bands on at 0 dB = untouched
        EqEngine e; e.prepare (48000, 1); for (int i = 1; i < 7; ++i) e.setBand (i, true, 200.0 * (i + 1), 0.0, 1.0, 1); e.snap();
        std::mt19937 rng (3); std::uniform_real_distribution<float> u (-0.5f, 0.5f); std::vector<float> x (48000); for (auto& v : x) v = u (rng); auto y = x; float* io[1] = { y.data() }; e.process (io, 1, (int) y.size());
        double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (x[i] - y[i]));
        std::printf ("\nbands at 0 dB: biggest difference %.1e\n", d); check (d < 1e-5, "a band at 0 dB leaves the sound untouched");
    }
    {   // sweeping a band fast does not click: largest jump between samples on a quiet sine stays small
        EqEngine e; e.prepare (48000, 1); e.setBand (3, true, 200, 12, 4, 1); e.snap();
        std::vector<float> x (96000); for (size_t i = 0; i < x.size(); ++i) x[i] = 0.1f * (float) std::sin (2 * M_PI * 440 * i / 48000.0);
        float worst = 0, last = 0; bool first = true;
        for (size_t p = 0; p < x.size(); p += 128) { const double f = 200 * std::pow (40.0, (double) p / x.size()); e.setBand (3, (p / 9600) % 2 == 0, f, 12, 4, 1); float* io[1] = { x.data() + p }; e.process (io, 1, 128);
            for (size_t i = p; i < p + 128; ++i) { if (! first) worst = std::max (worst, std::abs (x[i] - last)); last = x[i]; first = false; } }
        std::printf ("sweep 200 Hz -> 8 kHz with +12 dB, switching on/off: largest step %.3f (sine alone 0.006)\n", worst); check (worst < 0.12f, "no clicks when you move or switch a band");
        bool finite = true; for (float v : x) finite = finite && std::isfinite (v); check (finite, "no NaN/inf");
    }
    {   // 0.19.1: on Apple Silicon a rounding hair under a square root made "not a number" out of about every third high pass
        // setting, and that silenced the whole mixer. So: every band, everywhere it can be dragged, must give finite numbers.
        // (This only bites when built for a processor that multiplies and adds in one step - the Mac build runs it natively.)
        long total = 0, bad = 0;
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int band : { 0, 1, 2, 6, 7 })
                for (int fi = 0; fi <= 240; ++fi) for (int gi = 0; gi <= 48; ++gi) for (int qi = 0; qi <= 10; ++qi)
                {
                    const bool cut = band == 0 || band == 7; if (cut && gi > 5) break;
                    const double f = 10.0 * std::pow (2000.0, fi / 240.0), g = cut ? 0.0 : -24.0 + gi, q = 0.1 * std::pow (200.0, qi / 10.0);
                    std::array<EqEngine::Biquad, EqEngine::maxSections> c; const int n = EqEngine::design (EqEngine::typeOf (band), f, g, q, cut ? gi : 1, sr, c);
                    ++total; if (! EqEngine::isFinite (c, n)) ++bad;
                }
        std::printf ("\nevery band, every position: %ld settings, %ld not finite\n", total, bad); check (bad == 0, "no setting anywhere gives a filter that is not a number");
    }
    {   // dragging every band across the whole graph while sound runs: finite all the way, at 44.1 kHz in odd block sizes like FL sends them
        EqEngine e; e.prepare (44100, 2); for (int i = 0; i < 8; ++i) e.setBand (i, true, 1000, 0, 1, 3); e.snap();
        std::mt19937 rng (7); std::uniform_real_distribution<float> u (-0.5f, 0.5f); bool finite = true; float peak = 0;
        for (int k = 0; k < 4000; ++k)
        {
            const int n = 1 + (k * 37) % 511; std::vector<float> l ((size_t) n), r ((size_t) n); for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = u (rng);
            const double pos = 0.5 - 0.5 * std::cos (k * 0.013), f = 10.0 * std::pow (2000.0, pos);
            for (int b = 0; b < 8; ++b) e.setBand (b, (k / 300 + b) % 3 != 0, b % 2 ? f : 20000.0 / (f / 10.0), 24.0 * std::sin (k * 0.021 + b), 0.1 * std::pow (200.0, 0.5 + 0.5 * std::sin (k * 0.017 + b)), (k / 150 + b) % 6);
            float* io[2] = { l.data(), r.data() }; e.process (io, 2, n);
            for (int i = 0; i < n; ++i) { finite = finite && std::isfinite (l[(size_t) i]) && std::isfinite (r[(size_t) i]); peak = std::max (peak, std::abs (l[(size_t) i])); }
        }
        std::printf ("all eight bands dragged everywhere at once: peak %.1f\n", peak); check (finite, "the sound stays a number while everything moves");
    }
    {   // a broken value from a plugin in front must not stay: one bad block, then the EQ works again
        EqEngine e; e.prepare (48000, 1); e.setBand (3, true, 1000, 6, 1, 1); e.setBand (0, true, 80, 0, 0.71, 3); e.snap();
        std::vector<float> x (512, 0.1f); x[100] = std::numeric_limits<float>::quiet_NaN(); x[200] = std::numeric_limits<float>::infinity(); float* io[1] = { x.data() }; e.process (io, 1, 512);
        bool clean = true; for (float v : x) clean = clean && std::isfinite (v);
        std::vector<float> y (4800); for (size_t i = 0; i < y.size(); ++i) y[i] = 0.25f * (float) std::sin (2 * M_PI * 1000 * i / 48000.0); float* io2[1] = { y.data() }; e.process (io2, 1, (int) y.size());
        bool finite = true; float pk = 0; for (size_t i = 2400; i < y.size(); ++i) { finite = finite && std::isfinite (y[i]); pk = std::max (pk, std::abs (y[i])); }
        std::printf ("after a broken block from outside: next block peak %.3f (0.25 in, +6 dB bell at 1 kHz -> about 0.5)\n", pk);
        check (clean, "a broken sample from outside does not leave the EQ as one"); check (finite && pk > 0.45f && pk < 0.55f, "and the EQ carries on right after, as if nothing happened");
        e.setBand (3, true, std::numeric_limits<double>::quiet_NaN(), 6, 1, 1); e.setOutput (std::numeric_limits<double>::quiet_NaN());
        std::vector<float> z (2048, 0.1f); float* io3[1] = { z.data() }; e.process (io3, 1, 2048); bool ok = true; for (float v : z) ok = ok && std::isfinite (v);
        check (ok, "a broken setting from outside is ignored");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

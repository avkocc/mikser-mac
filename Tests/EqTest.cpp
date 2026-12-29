// Mikser EQ: does each band do what its numbers say, all the way up to 20 kHz?   g++ -O2 -std=c++17 -ISource/Eq Tests/EqTest.cpp
#include "EqEngine.h"
#include <limits>
#include <ctime>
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

    // ============================== 0.20: dynamic bands ==============================
    std::printf ("\n--- dynamic bands ---\n");
    auto tone = [] (double sr, double hz, double amp, double seconds) { std::vector<float> x ((size_t) (sr * seconds)); for (size_t i = 0; i < x.size(); ++i) x[i] = (float) (amp * std::sin (2 * M_PI * hz * (double) i / sr)); return x; };
    auto run = [] (EqEngine& e, std::vector<float>& l, std::vector<float>* r = nullptr, int block = 256, std::vector<float>* trace = nullptr, int band = 4)
    {   // in blocks like a host; trace: where the band is at the end of every block
        for (size_t p = 0; p < l.size(); p += (size_t) block)
        {
            const int n = (int) std::min ((size_t) block, l.size() - p); float* io[2] = { l.data() + p, r != nullptr ? r->data() + p : nullptr };
            e.process (io, r != nullptr ? 2 : 1, n); if (trace != nullptr) trace->push_back (e.getDynamicDb (band));
        }
    };
    auto levelDb = [] (const std::vector<float>& x, size_t from, size_t to) { double a = 0; for (size_t i = from; i < to; ++i) a += (double) x[i] * x[i]; return 10 * std::log10 (std::max (1e-30, 2 * a / (double) (to - from))); };
    const double sr = 44100.0;

    {   // by hand: the band moves by what the knob says once the band's level is over the threshold - and not below it
        struct Case { double amp, expectDb; const char* what; };
        for (const Case c : { Case { 0.5, -6.0, "10 dB or more over the threshold: the full -6 dB" }, Case { 0.1778, -3.0, "5 dB over: half of it" }, Case { 0.05, 0.0, "6 dB under: nothing" } })
        {
            EqEngine e; e.prepare (sr, 1); e.setBand (4, true, 1000, 0, 1, 1); e.setDynamics (4, -6.0, -20.0, false); e.snap();
            auto x = tone (sr, 1000, c.amp, 2.0); const auto in = x; run (e, x);
            const double got = levelDb (x, x.size() / 2, x.size()) - levelDb (in, in.size() / 2, in.size());
            std::printf ("1 kHz bell, Dynamic -6 dB, threshold -20 dB, sine at %+.1f dB: band at %+.2f dB (display says %+.2f)\n", 20 * std::log10 (c.amp), got, e.getDynamicDb (4));
            check (std::abs (got - c.expectDb) < 0.35 && std::abs (e.getDynamicDb (4) - c.expectDb) < 0.35, c.what);
        }
        EqEngine e; e.prepare (sr, 1); e.setBand (4, true, 1000, 0, 1, 1); e.setDynamics (4, -6.0, -20.0, false); e.snap();
        auto x = tone (sr, 100, 0.5, 2.0); const auto in = x; run (e, x);
        const double far = levelDb (x, x.size() / 2, x.size()) - levelDb (in, in.size() / 2, in.size());
        std::printf ("a loud 100 Hz sine, far from the band: band at %+.2f dB, sine changed by %+.3f dB\n", e.getDynamicDb (4), far);
        check (std::abs (e.getDynamicDb (4)) < 0.2 && std::abs (far) < 0.1, "sound outside the band does not move it");

        EqEngine up; up.prepare (sr, 1); up.setBand (4, true, 1000, -3.0, 1, 1); up.setDynamics (4, 6.0, -20.0, false); up.snap();
        auto y = tone (sr, 1000, 0.5, 2.0); const auto iny = y; run (up, y);
        const double g = levelDb (y, y.size() / 2, y.size()) - levelDb (iny, iny.size() / 2, iny.size());
        std::printf ("gain -3 dB with Dynamic +6 dB, loud: %+.2f dB\n", g); check (std::abs (g - 3.0) < 0.35, "the dynamic part adds to the band's own gain, and can go up as well");

        // a shelf listens to its side of the spectrum
        EqEngine sh; sh.prepare (sr, 1); sh.setBand (6, true, 6000, 0, 0.71, 1); sh.setDynamics (6, -6.0, -20.0, false); sh.snap();
        auto hi = tone (sr, 12000, 0.5, 1.5); run (sh, hi); const float hiDyn = sh.getDynamicDb (6);
        sh.reset(); auto lo = tone (sr, 300, 0.5, 1.5); run (sh, lo);
        std::printf ("high shelf at 6 kHz: 12 kHz sine moves it to %+.2f dB, 300 Hz sine to %+.2f dB\n", hiDyn, sh.getDynamicDb (6));
        check (hiDyn < -5.5 && std::abs (sh.getDynamicDb (6)) < 0.2, "a dynamic high shelf reacts to the top, not to the body");
    }
    {   // how fast: there within a few hundredths of a second, back without a jump
        EqEngine e; e.prepare (sr, 1); e.setBand (4, true, 1000, 0, 1, 1); e.setDynamics (4, -6.0, -30.0, false); e.snap();
        auto x = tone (sr, 1000, 0.5, 2.5); for (size_t i = 0; i < x.size(); ++i) if (i < (size_t) sr || i >= (size_t) (1.5 * sr)) x[i] *= 0.02f;      // quiet, loud for half a second, quiet
        std::vector<float> tr; run (e, x, nullptr, 32, &tr); const double perSec = sr / 32.0;
        auto at = [&] (double sec) { return tr[(size_t) (sec * perSec)]; };
        std::printf ("loud from 1.0 s to 1.5 s: after 10 ms %+.2f, 30 ms %+.2f, 100 ms %+.2f dB | after it ends: 50 ms %+.2f, 300 ms %+.2f, 800 ms %+.2f dB\n", at (1.010), at (1.030), at (1.100), at (1.550), at (1.800), at (2.300));
        check (at (0.9) > -0.05, "quiet before: the band rests");
        check (at (1.030) < -4.5 && at (1.100) < -5.7, "in: most of the way after 30 ms, all the way after 100 ms");
        check (at (1.550) < -3.0 && at (1.800) > -1.5 && at (2.300) > -0.1, "out: slowly (still half way after 50 ms), gone after 0.8 s");
        float step = 0; for (size_t i = 1; i < tr.size(); ++i) step = std::max (step, std::abs (tr[i] - tr[i - 1]));
        std::printf ("largest move in one step of 32 samples: %.2f dB\n", step); check (step < 0.6, "it never jumps");
    }
    {   // auto: the band's share of the whole sound against its usual share. Steady sound stays as it is, a burst in the band is caught,
        // and it does not matter how loud the track is.
        auto make = [&] (double scale)
        {
            std::mt19937 rng (3); std::uniform_real_distribution<float> u (-1.0f, 1.0f); std::vector<float> x ((size_t) (sr * 8.0));
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double tsec = (double) i / sr, in = std::fmod (tsec, 1.0);
                const double burst = tsec > 3.0 && in < 0.25 ? 0.5 - 0.5 * std::cos (2 * M_PI * std::min (1.0, std::min (in, 0.25 - in) / 0.02) * 0.5) : 0.0;     // 250 ms of 3 kHz every second, faded in and out
                x[i] = (float) (scale * (0.1 * u (rng) + 0.35 * burst * std::sin (2 * M_PI * 3000.0 * tsec)));
            }
            return x;
        };
        std::vector<float> trA, trB;
        for (int pass = 0; pass < 2; ++pass)
        {
            EqEngine e; e.prepare (sr, 1); e.setBand (4, true, 3000, 0, 1.4, 1); e.setDynamics (4, -6.0, -30.0, true); e.snap();
            auto x = make (pass == 0 ? 1.0 : 0.1); run (e, x, nullptr, 32, pass == 0 ? &trA : &trB);
        }
        const double perSec = sr / 32.0; auto mean = [&] (const std::vector<float>& t, double a, double b) { double m = 0; int n = 0; for (size_t i = (size_t) (a * perSec); i < (size_t) (b * perSec); ++i) { m += t[i]; ++n; } return m / n; };
        const double steady = mean (trA, 1.0, 3.0), inBurst = mean (trA, 5.08, 5.24), between = mean (trA, 5.7, 5.98);
        double diff = 0; for (size_t i = (size_t) (4.0 * perSec); i < trA.size(); ++i) diff = std::max (diff, (double) std::abs (trA[i] - trB[i]));
        std::printf ("auto, noise with a 3 kHz burst every second: steady noise %+.2f dB, in a burst %+.2f dB, between bursts %+.2f dB; same track 20 dB quieter differs by %.2f dB at most\n", steady, inBurst, between, diff);
        check (steady > -0.5, "auto: steady sound is left alone");
        check (inBurst < -4.0, "auto: what sticks out in the band is taken down");
        check (between > -0.8, "auto: and let go again in between");
        check (diff < 0.3, "auto: the same at any level - nothing to set");

        // one steady note that is nothing but the band: its share never changes, so nothing happens
        EqEngine e; e.prepare (sr, 1); e.setBand (4, true, 1000, 0, 1, 1); e.setDynamics (4, -12.0, -30.0, true); e.snap();
        auto x = tone (sr, 1000, 0.5, 4.0); const auto in = x; std::vector<float> tr; run (e, x, nullptr, 64, &tr);
        float worst = 0; for (float v : tr) worst = std::max (worst, std::abs (v));
        std::printf ("auto on one held sine: band never further than %.2f dB\n", worst); check (worst < 0.3, "auto: a held note is not squashed");
        // after the sound stops the band comes back and the tail is not treated as music
        std::vector<float> zeros ((size_t) sr, 0.0f); run (e, zeros); check (std::abs (e.getDynamicDb (4)) < 0.02, "silence: the band is back at rest");
    }
    {   // auto on something like a voice: syllables on a 140 Hz buzz with formants, every fourth one "harsh" (about 9 dB more around
        // 3 kHz). The harsh ones are taken down, the ordinary ones mostly left - it is not a cut that just sits there.
        const int total = (int) (sr * 12.0); std::vector<float> x ((size_t) total, 0.0f); std::mt19937 rng (4); std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        for (int syl = 0; syl * 0.25 < 12.0; ++syl)
        {
            const bool harsh = syl % 4 == 3; const double f0 = 140.0 * (1.0 + 0.08 * std::sin (syl * 1.7)), h3 = harsh ? 5.0 : 0.6, loud = 0.7 + 0.3 * std::sin (syl * 0.9);
            const int start = (int) (syl * 0.25 * sr), len = (int) (0.19 * sr);
            for (int i = 0; i < len && start + i < total; ++i)
            {
                const double t = (double) i / sr, env = std::pow (std::sin (M_PI * (double) i / len), 0.6); double v = 0;
                for (int k = 1; k * f0 < 8000.0; ++k)
                {
                    const double f = k * f0, form = 0.15 + 3.0 * std::exp (-std::pow ((f - 700.0) / 220.0, 2)) + 2.0 * std::exp (-std::pow ((f - 1300.0) / 260.0, 2)) + h3 * std::exp (-std::pow ((f - 3000.0) / 450.0, 2));
                    v += form / k * std::sin (2 * M_PI * f * t + k);
                }
                x[(size_t) (start + i)] += (float) (0.06 * loud * env * v + (i < (int) (0.03 * sr) ? 0.03 * u (rng) : 0.0));
            }
        }
        EqEngine e; e.prepare (sr, 1); e.setBand (4, true, 3000, 0, 1.4, 1); e.setDynamics (4, -6.0, -30.0, true); e.snap();
        double sumN = 0, sumH = 0; int nN = 0, nH = 0;
        for (int p = 0; p < total; p += 64)
        {
            float* io[1] = { x.data() + p }; e.process (io, 1, std::min (64, total - p));
            const double tsec = (double) p / sr; if (tsec < 2.0) continue; const int syl = (int) (tsec / 0.25); const double in = tsec - syl * 0.25; if (in < 0.03 || in > 0.17) continue;
            if (syl % 4 == 3) { sumH += e.getDynamicDb (4); ++nH; } else { sumN += e.getDynamicDb (4); ++nN; }
        }
        std::printf ("auto on a voice-like signal, 3 kHz bell, Dynamic -6 dB: ordinary syllables %+.2f dB on average, harsh ones %+.2f dB\n", sumN / nN, sumH / nH);
        check (sumH / nH < -3.0 && sumN / nN > -1.6 && sumH / nH < 2.5 * (sumN / nN), "auto: harsh syllables are taken down clearly more than ordinary ones");
    }
    {   // stereo: one detector for both sides, so the picture does not wander
        EqEngine e; e.prepare (sr, 2); e.setBand (4, true, 1000, 0, 1, 1); e.setDynamics (4, -6.0, -30.0, false); e.snap();
        auto l = tone (sr, 1000, 0.8, 1.5), r = tone (sr, 1000, 0.05, 1.5); const auto inL = l, inR = r; run (e, l, &r);
        const double gl = levelDb (l, l.size() / 2, l.size()) - levelDb (inL, inL.size() / 2, inL.size()), gr = levelDb (r, r.size() / 2, r.size()) - levelDb (inR, inR.size() / 2, inR.size());
        std::printf ("loud left, quiet right: left %+.2f dB, right %+.2f dB\n", gl, gr); check (std::abs (gl - gr) < 0.05 && gl < -5.0, "both sides move together");
    }
    {   // smooth: while the band breathes, the sound has no stair steps. A 100 Hz sine swelling up and down through a -12 dB
        // dynamic bell: the curvature of the output stays that of a sine (a step every 32 samples would show as spikes)
        EqEngine e; e.prepare (sr, 1); e.setBand (2, true, 100, 0, 1, 1); e.setDynamics (2, -12.0, -30.0, false); e.snap();
        std::vector<float> x ((size_t) (sr * 2.0)); for (size_t i = 0; i < x.size(); ++i) { const double tsec = (double) i / sr; x[i] = (float) ((0.02 + 0.48 * (0.5 - 0.5 * std::cos (2 * M_PI * tsec / 0.8))) * std::sin (2 * M_PI * 100.0 * tsec)); }
        std::vector<float> tr; run (e, x, nullptr, 512, &tr, 2);
        double worst = 0; for (size_t i = (size_t) (0.2 * sr); i + 1 < x.size(); ++i) worst = std::max (worst, std::abs ((double) x[i + 1] - 2.0 * x[i] + x[i - 1]));
        const double w = 2 * M_PI * 100.0 / sr, sine = 0.5 * w * w; float deepest = 0; for (float v : tr) deepest = std::min (deepest, v);
        std::printf ("breathing 100 Hz bell (down to %+.1f dB): sharpest bend in the output %.2e, a clean sine of that size has %.2e\n", deepest, worst, sine);
        check (deepest < -10.0 && worst < 1.5 * sine, "the moving band leaves no stair steps in the sound");
    }
    {   // a band without Dynamic is exactly the EQ it was; a switched-off band stays out even with Dynamic set
        std::mt19937 rng (11); std::uniform_real_distribution<float> u (-0.5f, 0.5f); std::vector<float> x ((size_t) sr); for (auto& v : x) v = u (rng); auto y = x, z = x; const auto in = x;
        EqEngine a; a.prepare (sr, 1); a.setBand (3, true, 500, -4, 1.6, 1); a.snap(); run (a, x);
        EqEngine b; b.prepare (sr, 1); b.setBand (3, true, 500, -4, 1.6, 1); b.setDynamics (3, 0.0, -10.0, true); b.snap(); run (b, y);
        EqEngine c; c.prepare (sr, 1); c.setBand (3, false, 500, -4, 1.6, 1); c.setDynamics (3, -12.0, -60.0, false); c.snap(); run (c, z);
        check (x == y, "Dynamic at 0: bit for bit the same as before"); check (z == in, "a band that is off does nothing, whatever Dynamic says");
        // the drawing helper says what the sound does
        EqEngine::BandParams p; p.on = true; p.freq = 3000; p.gainDb = 2.0; p.q = 1.4; auto p2 = p; p2.gainDb = -2.5;
        double d = 0; for (double hz : { 100.0, 1000.0, 3000.0, 8000.0 }) d = std::max (d, std::abs (EqEngine::curveOf (4, p, sr, -4.5).db (hz) - EqEngine::bandDb (4, p2, sr, hz)));
        check (d < 1e-9, "the curve drawn for a moving band is the curve of that gain");
    }
    {   // everything at once, as wild as it gets: all six dynamic at full range, settings flying, odd block sizes, both threshold kinds
        EqEngine e; e.prepare (sr, 2); for (int i = 0; i < 8; ++i) e.setBand (i, true, 1000, 0, 1, 3); e.snap();
        std::mt19937 rng (5); std::uniform_real_distribution<float> u (-0.9f, 0.9f); bool finite = true; float peak = 0, deepest = 0, highest = 0;
        for (int k = 0; k < 6000; ++k)
        {
            const int n = 1 + (k * 37) % 511; std::vector<float> l ((size_t) n), r ((size_t) n); const float loud = (k / 40) % 3 == 0 ? 1.0f : 0.05f; for (int i = 0; i < n; ++i) { l[(size_t) i] = loud * u (rng); r[(size_t) i] = loud * u (rng); }
            const double pos = 0.5 - 0.5 * std::cos (k * 0.013), f = 10.0 * std::pow (2000.0, pos);
            for (int b = 0; b < 8; ++b)
            {
                e.setBand (b, (k / 300 + b) % 4 != 0, b % 2 ? f : 20000.0 / (f / 10.0), 24.0 * std::sin (k * 0.021 + b), 0.1 * std::pow (200.0, 0.5 + 0.5 * std::sin (k * 0.017 + b)), (k / 150 + b) % 6);
                e.setDynamics (b, 24.0 * std::sin (k * 0.009 + 2 * b), -60.0 + 50.0 * (0.5 + 0.5 * std::sin (k * 0.004 + b)), (k / 500 + b) % 2 == 0);
            }
            float* io[2] = { l.data(), r.data() }; e.process (io, 2, n);
            for (int i = 0; i < n; ++i) { finite = finite && std::isfinite (l[(size_t) i]) && std::isfinite (r[(size_t) i]); peak = std::max (peak, std::abs (l[(size_t) i])); }
            for (int b = 1; b < 7; ++b) { finite = finite && std::isfinite (e.getDynamicDb (b)); deepest = std::min (deepest, e.getDynamicDb (b)); highest = std::max (highest, e.getDynamicDb (b)); }
        }
        std::printf ("six dynamic bands, everything moving: bands between %+.1f and %+.1f dB, peak %.1f\n", deepest, highest, peak);
        check (finite, "the sound stays a number"); check (deepest >= -24.01f && highest <= 24.01f && deepest < -12.0f && highest > 12.0f, "the bands use their range and never leave it");
    }
    {   // what it costs: six dynamic bands on a busy signal, 10 seconds of stereo at 44.1 kHz in blocks of 512
        EqEngine e; e.prepare (sr, 2); const double fr[6] = { 120, 250, 700, 2500, 5000, 9000 };
        for (int b = 1; b < 7; ++b) { e.setBand (b, true, fr[b - 1], b % 2 ? -2.0 : 2.0, 1.2, 1); e.setDynamics (b, -8.0, -30.0, b % 2 == 0); } e.snap();
        std::mt19937 rng (9); std::uniform_real_distribution<float> u (-0.5f, 0.5f); std::vector<float> l ((size_t) (sr * 10)), r (l.size());
        for (size_t i = 0; i < l.size(); ++i) { const float env = 0.15f + 0.85f * (float) std::pow (0.5 + 0.5 * std::sin (2 * M_PI * 3.0 * (double) i / sr), 4.0); l[i] = env * u (rng); r[i] = env * u (rng); }
        const auto t0 = std::clock(); run (e, l, &r, 512); const double dyn = (double) (std::clock() - t0) / CLOCKS_PER_SEC;
        EqEngine p; p.prepare (sr, 2); for (int b = 1; b < 7; ++b) p.setBand (b, true, fr[b - 1], b % 2 ? -2.0 : 2.0, 1.2, 1); p.snap();
        const auto t1 = std::clock(); run (p, l, &r, 512); const double plain = (double) (std::clock() - t1) / CLOCKS_PER_SEC;
        std::printf ("10 s of stereo: six plain bands %.0f ms (%.2f %% of real time), the same six dynamic %.0f ms (%.2f %%)\n", plain * 1000, plain * 10, dyn * 1000, dyn * 10);
        check (dyn < 1.5, "six dynamic bands stay far below real time (under 15 %, usually around 1-2 %)");
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

// Mikser Loudness: the EBU R128 test cases.   g++ -O2 -std=c++17 -ISource/Loud Tests/LoudTest.cpp
#include "LoudEngine.h"
#include <cstdio>
#include <vector>
static int fails = 0; static void check (bool ok, const char* w) { std::printf ("  [%s] %s\n", ok ? "ok" : "FAIL", w); if (! ok) ++fails; }
struct Seg { double seconds, dbfs, hz; };
static void feed (LoudEngine& e, double sr, std::vector<Seg> segs, double phase = 0.0)
{
    std::vector<float> l (4800), r (4800); double t = 0;
    for (auto& s : segs)
    {
        const long total = (long) (s.seconds * sr); const float a = (float) std::pow (10.0, s.dbfs / 20.0);
        for (long done = 0; done < total; done += 4800)
        {
            const int n = (int) std::min<long> (4800, total - done);
            for (int i = 0; i < n; ++i) { l[(size_t) i] = r[(size_t) i] = a * (float) std::sin (2 * M_PI * s.hz * t + phase); t += 1.0 / sr; }
            const float* in[2] = { l.data(), r.data() }; e.process (in, 2, n);
        }
    }
}
int main()
{
    for (double sr : { 44100.0, 48000.0 })
    {
        std::printf ("\n--- %g kHz ---\n", sr / 1000);
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 20, -23, 1000 } });
          std::printf ("1 kHz stereo at -23 dBFS: integrated %.2f, momentary %.2f, short-term %.2f LUFS\n", e.integrated.load(), e.momentary.load(), e.shortTerm.load());
          check (std::abs (e.integrated.load() + 23) < 0.1 && std::abs (e.momentary.load() + 23) < 0.1 && std::abs (e.shortTerm.load() + 23) < 0.1, "EBU 3341 case 1: -23 dBFS reads -23.0"); }
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 20, -33, 1000 } });
          check (std::abs (e.integrated.load() + 33) < 0.1, "EBU 3341 case 2: -33 dBFS reads -33.0"); }
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 10, -36, 1000 }, { 60, -23, 1000 }, { 10, -36, 1000 } });
          std::printf ("-36 / -23 / -36 dBFS: integrated %.2f LUFS\n", e.integrated.load()); check (std::abs (e.integrated.load() + 23) < 0.1, "EBU 3341 case 3: the relative gate ignores the quiet parts"); }
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 10, -72, 1000 }, { 10, -36, 1000 }, { 60, -23, 1000 }, { 10, -36, 1000 }, { 10, -72, 1000 } });
          check (std::abs (e.integrated.load() + 23) < 0.1, "EBU 3341 case 4: silence-ish passages are gated out"); }
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 20, -20, 1000 }, { 20, -30, 1000 } });
          std::printf ("-20 then -30 LUFS, 20 s each: range %.1f LU\n", e.range.load()); check (std::abs (e.range.load() - 10) < 1, "EBU 3342 case 1: loudness range 10 LU"); }
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 20, -20, 1000 }, { 20, -15, 1000 } });
          std::printf ("-20 then -15 LUFS: range %.1f LU\n", e.range.load()); check (std::abs (e.range.load() - 5) < 1, "EBU 3342 case 2: loudness range 5 LU"); }
        { LoudEngine e; e.prepare (sr, 2); feed (e, sr, { { 2, 0.0, sr / 4 } }, M_PI / 4);
          std::printf ("0 dBFS sine at fs/4, samples only reach -3 dB: true peak %.2f dBTP\n", e.truePeak.load()); check (std::abs (e.truePeak.load()) < 0.4, "true peak sees the peak between the samples"); }
    }
    std::printf (fails ? "\nSOME CHECKS FAILED\n" : "\nALL CHECKS PASSED\n"); return fails;
}

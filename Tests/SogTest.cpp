// Sog offline check. First block: the classic reverse reverb (the default). Second block: Echo, Stutter, Spin, After, Drive.
//  - the swell is exactly Length long at the tempo, for every length
//  - it rises: the last quarter is far louder than the first, the peak sits at the end
//  - Size changes the shape (small = late pull), Tone changes brightness, Width the side signal
//  - Low Cut removes the rumble, Tremolo pulses at the right rate and lands on the end
//  - Level sets the peak, never above -1 dB, everything finite
#include "SogRenderer.h"
#include <cstdio>

static const double sr = 48000.0;
static float rmsDb (const juce::AudioBuffer<float>& b, int a, int z) { double s = 0; for (int i = a; i < z; ++i) for (int ch = 0; ch < 2; ++ch) s += (double) b.getSample (ch, i) * b.getSample (ch, i); return 10.0f * (float) std::log10 (s / (2.0 * (z - a)) + 1e-12); }
static float bandDb (const juce::AudioBuffer<float>& b, float lo, float hi)
{
    using C = juce::dsp::IIR::Coefficients<float>; juce::dsp::IIR::Filter<float> hp, lp; hp.coefficients = C::makeHighPass (sr, lo, 0.707f); lp.coefficients = C::makeLowPass (sr, hi, 0.707f);
    double s = 0; for (int i = 0; i < b.getNumSamples(); ++i) { const float y = lp.processSample (hp.processSample (b.getSample (0, i))); s += (double) y * y; }
    return 10.0f * (float) std::log10 (s / b.getNumSamples() + 1e-12);
}

int main()
{
    int fails = 0;
    // "word": voiced buzz (140 Hz saw-ish + formant noise), 0.7 s
    juce::AudioBuffer<float> src (2, (int) (sr * 0.7)); juce::Random rng (9); double ph = 0; float lp = 0;
    for (int i = 0; i < src.getNumSamples(); ++i)
    {
        ph += 140.0 / sr; if (ph >= 1) ph -= 1; const float w = rng.nextFloat() * 2 - 1; lp += (w - lp) * 0.2f;
        const float env = juce::jmin (1.0f, i / 200.0f) * std::exp (-(float) i / (float) (sr * 0.5));
        const float v = ((float) (2 * ph - 1) * 0.4f + lp * 0.3f + 0.2f * (float) std::sin (2 * juce::MathConstants<double>::pi * 60.0 * i / sr)) * env;
        src.setSample (0, i, v); src.setSample (1, i, v * 0.9f);
    }

    for (float bars : { 0.25f, 0.5f, 1.0f, 2.0f })
    {
        SogParams p; p.soft = 0.0f; p.bpm = 110.0; p.bars = bars;
        auto o = SogRenderer::render (src, sr, p);
        const int n = o.getNumSamples(), want = (int) std::round (bars * 4 * 60.0 / 110.0 * sr);
        int peakAt = 0; float pk = 0; bool bad = false;
        for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) { const float v = o.getSample (ch, i); if (! std::isfinite (v)) bad = true; if (std::abs (v) > pk) { pk = std::abs (v); peakAt = i; } }
        const float rise = rmsDb (o, n * 3 / 4, n) - rmsDb (o, 0, n / 4);
        std::printf ("%4.2f bar: %d samples (want %d)  rise %.1f dB  peak %.2f at %.0f %% of the length\n", bars, n, want, rise, pk, 100.0 * peakAt / n);
        if (n != want) { ++fails; std::printf ("  FAIL: wrong length\n"); }
        if (bad || pk > 0.891f) { ++fails; std::printf ("  FAIL: not finite / too hot\n"); }
        if (rise < 12.0f) { ++fails; std::printf ("  FAIL: does not rise\n"); }
        if (peakAt < n * 0.8) { ++fails; std::printf ("  FAIL: peak not at the end\n"); }
    }

    SogParams base; base.soft = 0.0f; base.bpm = 140.0; base.bars = 1.0f;
    {
        auto small = base, big = base; small.size = 0.0f; big.size = 1.0f;
        auto a = SogRenderer::render (src, sr, small), b = SogRenderer::render (src, sr, big); const int n = a.getNumSamples();
        const float ma = rmsDb (a, n / 4, n / 2) - rmsDb (a, n * 7 / 8, n), mb = rmsDb (b, n / 4, n / 2) - rmsDb (b, n * 7 / 8, n);
        std::printf ("size: second quarter vs. end  small %.1f dB, big %.1f dB\n", ma, mb);
        if (! (mb > ma + 6.0f)) { ++fails; std::printf ("  FAIL: Size does not change the shape\n"); }
    }
    {
        auto dark = base, bright = base; dark.tone = 0.0f; bright.tone = 1.0f;
        auto a = SogRenderer::render (src, sr, dark), b = SogRenderer::render (src, sr, bright);
        const float da = bandDb (a, 5000, 12000) - bandDb (a, 300, 1500), db = bandDb (b, 5000, 12000) - bandDb (b, 300, 1500);
        std::printf ("tone: top vs. mid  dark %.1f dB, bright %.1f dB\n", da, db);
        if (! (db > da + 6.0f)) { ++fails; std::printf ("  FAIL: Tone does nothing\n"); }
    }
    {
        auto mono = base, wide = base; mono.width = 0.0f; wide.width = 1.0f;
        auto a = SogRenderer::render (src, sr, mono), b = SogRenderer::render (src, sr, wide);
        auto side = [] (const juce::AudioBuffer<float>& x) { double s = 0, m = 0; for (int i = 0; i < x.getNumSamples(); ++i) { const double l = x.getSample (0, i), r = x.getSample (1, i); s += (l - r) * (l - r); m += (l + r) * (l + r); } return 10.0 * std::log10 (s / (m + 1e-12) + 1e-12); };
        std::printf ("width: side vs. mid  0 %% %.1f dB, 100 %% %.1f dB\n", side (a), side (b));
        if (! (side (a) < -60.0 && side (b) > -12.0)) { ++fails; std::printf ("  FAIL: Width\n"); }
    }
    {
        auto on = base, off = base; on.lowCut = true; off.lowCut = false;
        auto a = SogRenderer::render (src, sr, on), b = SogRenderer::render (src, sr, off);
        std::printf ("low cut: 40-100 Hz vs. mid  on %.1f dB, off %.1f dB\n", bandDb (a, 40, 100) - bandDb (a, 300, 1500), bandDb (b, 40, 100) - bandDb (b, 300, 1500));
        if (! (bandDb (a, 40, 100) - bandDb (a, 300, 1500) < bandDb (b, 40, 100) - bandDb (b, 300, 1500) - 8.0f)) { ++fails; std::printf ("  FAIL: Low Cut\n"); }
    }
    {
        auto t = base; t.tremolo = 1.0f; t.tremDiv = 2; t.bars = 2.0f; t.size = 1.0f;      // 1/16 on 2 bars: no length lock
        auto o = SogRenderer::render (src, sr, t); const int n = o.getNumSamples(); const double step = 60.0 / 140.0 * sr * 0.25;
        // loud at multiples of a 16th counted from the end, quiet half way between
        double onP = 0, offP = 0; int cnt = 0;
        for (int k = 1; k < 12; ++k) { const int c = n - 1 - (int) (k * step), h = n - 1 - (int) ((k - 0.5) * step); if (h - 60 < 0) break; onP += std::pow (10.0, rmsDb (o, c - 60, c + 60) / 10.0) / std::exp (-2.0 * 1.5 * (double) (n - c) / n); offP += std::pow (10.0, rmsDb (o, h - 60, h + 60) / 10.0) / std::exp (-2.0 * 1.5 * (double) (n - h) / n); ++cnt; }
        std::printf ("tremolo 1/16 on 2 bars: on-beat vs. between %.1f dB (%d pulses checked)\n", 10 * std::log10 (onP / offP), cnt);
        if (10 * std::log10 (onP / offP) < 10.0) { ++fails; std::printf ("  FAIL: tremolo not on the grid\n"); }
    }
    {
        auto q = base; q.level = 0.5f; auto o = SogRenderer::render (src, sr, q);
        const float pk = juce::jmax (o.getMagnitude (0, 0, o.getNumSamples()), o.getMagnitude (1, 0, o.getNumSamples()));
        std::printf ("level 50 %%: peak %.3f (want %.3f)\n", pk, 0.89f * 0.5f);
        if (std::abs (pk - 0.445f) > 0.01f) { ++fails; std::printf ("  FAIL: level\n"); }
        juce::AudioBuffer<float> silent (2, 4000); silent.clear(); auto z = SogRenderer::render (silent, sr, base);
        if (z.getMagnitude (0, 0, z.getNumSamples()) != 0.0f) { ++fails; std::printf ("  FAIL: silence in, noise out\n"); }
    }

    // ---- the other moves, both directions ----
    {
        static const char* tn[4] = { "reverb", "echo", "stutter", "spin" };
        auto zc = [] (const juce::AudioBuffer<float>& b, int a, int z) { int c = 0, used = 0; for (int i = a + 1; i < z; ++i) { const float u = b.getSample (0, i - 1), v = b.getSample (0, i); if (std::abs (u) + std::abs (v) < 1.0e-4f) continue; ++used; if ((u < 0) != (v < 0)) ++c; } return used > 200 ? (double) c / used : 0.0; };
        for (int dir = 0; dir < 2; ++dir) for (int type = 0; type < 4; ++type) for (float bars : { 0.5f, 2.0f })
        {
            SogParams p; p.soft = 0.0f; p.bpm = 140.0; p.bars = bars; p.type = type; p.dir = dir;
            auto o = SogRenderer::render (src, sr, p);
            const int n = o.getNumSamples(), want = (int) std::round (bars * 4 * 60.0 / 140.0 * sr);
            float pk = 0; bool bad = false;
            for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) { const float v = o.getSample (ch, i); if (! std::isfinite (v)) bad = true; pk = juce::jmax (pk, std::abs (v)); }
            const float first = rmsDb (o, 0, n / 4), last = rmsDb (o, n * 3 / 4, n), edge = dir == 0 ? rmsDb (o, 0, 64) : rmsDb (o, n - 64, n);
            std::printf ("%-7s %-6s %3.1f bar: peak %.2f  first quarter %.1f dB, last quarter %.1f dB, far edge %.1f dB\n", tn[type], dir == 0 ? "before" : "after", bars, pk, first, last, edge);
            if (n != want || bad || pk > 0.891f || pk < 0.3f) { ++fails; std::printf ("  FAIL: length / finite / level\n"); }
            if (dir == 0 && ! (last > first + 3.0f)) { ++fails; std::printf ("  FAIL: does not build towards the word\n"); }
            // a clip shorter than the word still carries the word at its end, so "dies away" only holds for the long one
            if (dir == 1 && bars > 1.0f && ! (first > last + 3.0f)) { ++fails; std::printf ("  FAIL: does not die away after the word\n"); }
            if (edge > -45.0f) { ++fails; std::printf ("  FAIL: the far edge of the clip is not silent (click)\n"); }
        }
        // Stutter: the same slice every 1/16, so the clip matches itself one slice later
        {
            SogParams p; p.soft = 0.0f; p.bpm = 140.0; p.bars = 1.0f; p.type = SogRenderer::Stutter; p.size = 1.0f;
            auto o = SogRenderer::render (src, sr, p); const int n = o.getNumSamples(), d = SogRenderer::rateSamples (p, sr, 2);
            double xy = 0, xx = 0, yy = 0; for (int i = n / 2; i < n - d; ++i) { const double a = o.getSample (0, i), b = o.getSample (0, i + d); xy += a * b; xx += a * a; yy += b * b; }
            const double corr = xy / std::sqrt (xx * yy + 1e-20);
            std::printf ("stutter: match with itself one 1/16 later %.2f\n", corr);
            if (corr < 0.9) { ++fails; std::printf ("  FAIL: slices are not repeats\n"); }
        }
        // Echo: Size = more repeats, so more of the clip is filled
        {
            SogParams a; a.soft = 0.0f; a.bpm = 140.0; a.bars = 2.0f; a.type = SogRenderer::Echo; auto b = a; a.size = 0.0f; b.size = 1.0f;
            auto oa = SogRenderer::render (src, sr, a), ob = SogRenderer::render (src, sr, b); const int n = oa.getNumSamples();
            const float da = rmsDb (oa, 0, n / 2) - rmsDb (oa, n * 3 / 4, n), db = rmsDb (ob, 0, n / 2) - rmsDb (ob, n * 3 / 4, n);
            std::printf ("echo: first half vs. end  size 0 %.1f dB, size 100 %.1f dB\n", da, db);
            if (! (db > da + 6.0f)) { ++fails; std::printf ("  FAIL: Size does not add repeats\n"); }
        }
        // Spin: pitch climbs into the word (before), falls after it
        {
            SogParams p; p.soft = 0.0f; p.bpm = 140.0; p.bars = 1.0f; p.type = SogRenderer::Spin; p.tone = 1.0f; p.lowCut = false;
            auto o = SogRenderer::render (src, sr, p); const int n = o.getNumSamples();
            const double up0 = zc (o, n / 8, n * 3 / 8), up1 = zc (o, n * 5 / 8, n * 7 / 8);
            p.dir = SogRenderer::After; auto q = SogRenderer::render (src, sr, p);
            const double dn0 = zc (q, n / 16, n * 4 / 16), dn1 = zc (q, n * 8 / 16, n * 11 / 16);
            std::printf ("spin: zero crossings  before %.4f -> %.4f   after %.4f -> %.4f\n", up0, up1, dn0, dn1);
            if (! (up1 > up0 * 1.5)) { ++fails; std::printf ("  FAIL: spin before does not speed up\n"); }
            if (! (dn1 < dn0 * 0.75)) { ++fails; std::printf ("  FAIL: spin after does not slow down\n"); }
        }
        // Drive: same peak, clearly more body. Drive 0 leaves the clip alone.
        for (int type = 0; type < 4; ++type)
        {
            SogParams a; a.soft = 0.0f; a.bpm = 140.0; a.bars = 1.0f; a.type = type; auto b = a; b.drive = 1.0f; auto c = a; c.drive = 0.5f;
            auto oa = SogRenderer::render (src, sr, a), ob = SogRenderer::render (src, sr, b), oc = SogRenderer::render (src, sr, c); const int n = oa.getNumSamples();
            const float pa = juce::jmax (oa.getMagnitude (0, 0, n), oa.getMagnitude (1, 0, n)), pb = juce::jmax (ob.getMagnitude (0, 0, n), ob.getMagnitude (1, 0, n));
            const float gain = rmsDb (ob, 0, n) - rmsDb (oa, 0, n), half = rmsDb (oc, 0, n) - rmsDb (oa, 0, n);
            std::printf ("drive on %-7s: body +%.1f dB at 50 %%, +%.1f dB at 100 %%  (peak %.2f -> %.2f)\n", tn[type], half, gain, pa, pb);
            if (! (gain > 2.0f && half > 0.5f && half < gain) || pb > 0.891f) { ++fails; std::printf ("  FAIL: Drive\n"); }
        }
    }
    {   // ---- 0.3: hall, Sweep, Rise, Freeze, the new lengths ----
        std::printf ("\n0.3 additions\n");
        // the hall must not ring: an impulse through it should leave a tail without strong single tones (flat spectrum = low crest between neighbouring bands)
        {
            juce::AudioBuffer<float> imp (2, (int) (sr * 2.0)); imp.clear(); imp.setSample (0, 0, 1.0f); imp.setSample (1, 0, 1.0f);
            SogRenderer::detail::hall (imp, sr, 2.0f, 0.6f, 0.5f);
            const float early = rmsDb (imp, (int) (sr * 0.2), (int) (sr * 0.4)), late = rmsDb (imp, (int) (sr * 1.2), (int) (sr * 1.4));
            double corr = 0, a = 0, b = 0; for (int i = (int) (sr * 0.2); i < (int) (sr * 1.0); ++i) { corr += (double) imp.getSample (0, i) * imp.getSample (1, i); a += std::pow ((double) imp.getSample (0, i), 2); b += std::pow ((double) imp.getSample (1, i), 2); }
            std::printf ("hall, 2 s decay: level drops %.1f dB per second (wanted 30), left-right likeness %.2f\n", early - late, corr / std::sqrt (a * b + 1e-30));
            if (std::abs ((early - late) - 30.0f) > 6.0f) { ++fails; std::printf ("  FAIL: hall decay time is off\n"); }
            if (std::abs (corr / std::sqrt (a * b + 1e-30)) > 0.35) { ++fails; std::printf ("  FAIL: hall is not wide\n"); }
        }
        for (float bars : { 0.125f, 4.0f })
        {
            SogParams p; p.soft = 0.0f; p.bpm = 140.0; p.bars = bars; const auto o = SogRenderer::render (src, sr, p); const int want = (int) std::round (bars * 4.0 * 60.0 / 140.0 * sr);
            std::printf ("length %.3g bars: %d samples (wanted %d)\n", bars, o.getNumSamples(), want); if (o.getNumSamples() != want) { ++fails; std::printf ("  FAIL: length\n"); }
        }
        {   // Sweep: the first half is much darker than without, the end keeps its brightness
            SogParams a; a.soft = 0.0f; a.bpm = 140.0; a.bars = 1.0f; a.tone = 1.0f; a.size = 1.0f; auto b = a; b.sweep = 1.0f; const auto x = SogRenderer::render (src, sr, a), y = SogRenderer::render (src, sr, b); const int n = x.getNumSamples();
            auto hi = [&] (const juce::AudioBuffer<float>& q, int from, int to) { juce::AudioBuffer<float> part (2, to - from); for (int ch = 0; ch < 2; ++ch) part.copyFrom (ch, 0, q, ch, from, to - from); return bandDb (part, 3000.0f, 16000.0f) - bandDb (part, 200.0f, 1000.0f); };
            const float early0 = hi (x, 0, n / 3), early1 = hi (y, 0, n / 3), late0 = hi (x, n * 5 / 6, n), late1 = hi (y, n * 5 / 6, n);
            std::printf ("Sweep: highs against lows in the first third %.1f → %.1f dB, in the last sixth %.1f → %.1f dB\n", early0, early1, late0, late1);
            if (! (early1 < early0 - 12.0f && late1 > late0 - 6.0f)) { ++fails; std::printf ("  FAIL: Sweep does not open towards the word\n"); }
        }
        {   // Rise on a steady tone: the pitch at the start is an octave under the pitch at the end; the end is untouched
            juce::AudioBuffer<float> tone (2, (int) (sr * 0.8)); for (int i = 0; i < tone.getNumSamples(); ++i) { const float v = 0.5f * (float) std::sin (2 * juce::MathConstants<double>::pi * 880.0 * i / sr); tone.setSample (0, i, v); tone.setSample (1, i, v); }
            SogParams p; p.soft = 0.0f; p.bpm = 140.0; p.bars = 1.0f; p.type = SogRenderer::Freeze; p.size = 0.0f; p.tone = 1.0f; p.lowCut = false; p.width = 0.0f; p.rise = 1.0f; const auto o = SogRenderer::render (tone, sr, p); const int n = o.getNumSamples();
            auto freq = [&] (int from, int to) { int z = 0; for (int i = from + 1; i < to; ++i) if (o.getSample (0, i - 1) < 0 && o.getSample (0, i) >= 0) ++z; return (double) z * sr / (to - from); };
            const double f0 = freq (n / 20, n / 8), f1 = freq (n - n / 12, n - n / 200);
            std::printf ("Rise 100 %% on an 880 Hz tone: about %.0f Hz near the start, %.0f Hz just before the word (880 on it)\n", f0, f1);
            if (! (f0 > 400 && f0 < 600 && f1 > 780 && f1 < 900)) { ++fails; std::printf ("  FAIL: Rise is not an octave up into the word\n"); }
        }
        for (int dir = 0; dir < 2; ++dir)
        {   // Freeze: fills the clip, rises (Before) / falls (After), finite, peak on Level
            SogParams p; p.soft = 0.0f; p.bpm = 140.0; p.bars = 2.0f; p.type = SogRenderer::Freeze; p.dir = dir; const auto o = SogRenderer::render (src, sr, p); const int n = o.getNumSamples();
            const float a = rmsDb (o, n / 10, n * 3 / 10), b = rmsDb (o, n * 7 / 10, n * 9 / 10), pk = juce::Decibels::gainToDecibels (o.getMagnitude (0, n));
            bool finite = true; for (int i = 0; i < n; ++i) finite = finite && std::isfinite (o.getSample (0, i));
            std::printf ("Freeze %s: early %.1f dB, late %.1f dB, peak %.1f dB\n", dir ? "after " : "before", a, b, pk);
            if (! finite || a < -70.0f || b < -70.0f || (dir == 0 ? b < a + 3.0f : a < b + 3.0f) || pk > -0.9f) { ++fails; std::printf ("  FAIL: Freeze shape\n"); }
        }
    }
    {   // ---- 0.4: Soft ----
        std::printf ("\n0.4 Soft\n");
        // a word that starts with a hard click (a T or K): how spiky is the swell? crest = peak against average of the middle half
        juce::AudioBuffer<float> hard (src); for (int i = 0; i < 96; ++i) { hard.setSample (0, 300 + i, hard.getSample (0, 300 + i) + (i % 2 ? 0.9f : -0.9f) * (1.0f - i / 96.0f)); hard.setSample (1, 300 + i, hard.getSample (0, 300 + i)); }
        auto look = [&] (float soft, float& endDb, float& lastStep, float& bright)
        {
            SogParams p; p.bpm = 140.0; p.bars = 1.0f; p.soft = soft; const auto o = SogRenderer::render (hard, sr, p); const int n = o.getNumSamples();
            // level right at the end against the loudest 30 ms before it
            float pk = -200.0f; for (int a = n / 2; a + 1440 < n; a += 480) pk = juce::jmax (pk, rmsDb (o, a, a + 1440));
            endDb = rmsDb (o, n - 240, n) - pk; lastStep = juce::jmax (std::abs (o.getSample (0, n - 1)), std::abs (o.getSample (1, n - 1)));
            juce::AudioBuffer<float> part (2, n / 2); for (int ch = 0; ch < 2; ++ch) part.copyFrom (ch, 0, o, ch, n / 2, n / 2); bright = bandDb (part, 4000.0f, 16000.0f) - bandDb (part, 300.0f, 2000.0f);
        };
        float e0, s0, b0, e1, s1, b1, e2, s2, b2; look (0.0f, e0, s0, b0); look (0.6f, e1, s1, b1); look (1.0f, e2, s2, b2);
        std::printf ("the last 5 ms against the loudest part before: Soft 0 %% %.1f dB, 60 %% %.1f dB, 100 %% %.1f dB\n", e0, e1, e2);
        std::printf ("size of the last sample (the edge the word has to cover): %.3f / %.3f / %.3f\n", s0, s1, s2);
        std::printf ("highs against mids in the second half: %.1f / %.1f / %.1f dB\n", b0, b1, b2);
        if (! (e1 < e0 - 6.0f && e2 < e1 - 3.0f)) { ++fails; std::printf ("  FAIL: Soft does not tuck the end under the word\n"); }
        if (! (s2 < 0.01f && s1 < s0)) { ++fails; std::printf ("  FAIL: Soft leaves a hard edge\n"); }
        if (! (b1 < b0 - 2.0f && b2 < b1 - 1.0f)) { ++fails; std::printf ("  FAIL: Soft does not darken\n"); }
        for (int type = 0; type < 5; ++type) for (int dir = 0; dir < 2; ++dir)
        { SogParams p; p.bpm = 140.0; p.bars = 0.5f; p.type = type; p.dir = dir; p.soft = 1.0f; const auto o = SogRenderer::render (hard, sr, p); bool fin = true; for (int i = 0; i < o.getNumSamples(); ++i) fin = fin && std::isfinite (o.getSample (0, i)); if (! fin || o.getMagnitude (0, o.getNumSamples()) < 0.05f) { ++fails; std::printf ("  FAIL: Soft 100 %% breaks move %d dir %d\n", type, dir); } }
    }
    std::printf (fails == 0 ? "\nALL OK\n" : "\n%d FAILED\n", fails);
    return fails;
}

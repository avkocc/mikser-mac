// ============================================================================
//  Pinsel ("Mikser Paint") – effects you paint onto single words               v0.1
//
//  The plugin sits on the vocal track and knows where the song is (in quarter notes).
//  A region says: from beat A to beat B, this effect. While the song is inside a region the
//  effect plays, live, on what comes in. Outside every region the track passes untouched.
//
//  Seven effects, two kinds:
//   Sends (the word stays, the effect is added and rings out after the region):
//     Throw    a quarter-note echo that keeps repeating after the word
//     Delay    an eighth-note ping pong, shorter and brighter
//     Reverb   a long hall on the word only
//   Replacements (the word itself is changed, the track is back to normal after the region):
//     Stutter  the first 1/16 of the region is repeated until the region ends
//     Tape     the tape slows down to a stop over the region
//     Demon    pitched down a fifth with an octave underneath, driven and dark
//     Spin     the record is thrown backwards: what was just said runs in reverse, fast, then dies
//
//  Everything works on the past (a running history of the input), so there is no latency.
//  Sends are fed after the replacements: a Throw on a Demon word echoes the demon.
//
//  Plain C++, no JUCE.   g++ -O2 -std=c++17 -ISource/Pinsel -ISource/Echo -ISource/Verb Tests/PinselTest.cpp
// ============================================================================
#pragma once
#include "EchoEngine.h"
#include "VerbEngine.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

class PinselEngine
{
public:
    enum Fx { Throw = 0, Delay, Reverb, Stutter, Tape, Demon, Spin, numFx };
    static constexpr int numSends = 3;                              // Throw, Delay, Reverb come first in the enum
    struct Region { double start = 0.0, end = 0.0; int fx = 0; };   // in quarter notes from the start of the song

    // TUNE
    static constexpr float historySeconds = 16.0f;      // how far back Spin can reach
    static constexpr float fadeMs = 4.0f;               // into and out of every region
    static constexpr float stutterBeats = 0.25f;        // slice length: a 1/16 note
    static constexpr float stutterMinMs = 20.0f;        // halved for short regions, never shorter than this
    static constexpr float stutterEdgeMs = 2.0f;        // each repeat is rounded off by this much
    static constexpr float tapeCurve = 1.3f;            // > 1: holds the speed a little, then drops
    static constexpr float tapeEndFade = 0.06f;         // share of the region over which the stopped tape goes silent
    static constexpr float demonSemis = -7.0f, demonLowSemis = -12.0f, demonLowLevel = 0.45f;
    static constexpr float demonWindowMs = 60.0f, demonDrive = 1.3f, demonTopHz = 5200.0f, demonGain = 1.05f;
    static constexpr float spinStartSpeed = 3.4f, spinEndSpeed = 0.2f, spinEndFade = 0.08f;
    static constexpr float throwFeedback = 0.5f, delayFeedback = 0.38f;
    static constexpr float reverbSeconds = 3.2f, reverbTrim = 1.5f;
    static constexpr int   chunk = 512, maxCand = 8;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        size = 1; while ((double) size < historySeconds * sr) size <<= 1; mask = size - 1;
        for (auto& h : hist) h.assign ((size_t) size, 0.0f);
        for (auto& b : sendBuf) for (auto& c : b) c.assign ((size_t) chunk, 0.0f);
        for (auto& e : echo) e.prepare (sr);
        verb.prepare (sr);
        verb.setParams (VerbEngine::Hall, reverbSeconds, 0.8f, 20.0f, 0.35f, 250.0f, 9000.0f, 0.0f, 1.2f, 1.0f); verb.snap();
        gStep = 1.0f / std::max (1.0f, fadeMs * 0.001f * (float) sr);
        demonW = demonWindowMs * 0.001 * sr;
        demonLp = 1.0f - std::exp (-6.2831853f * demonTopHz / (float) sr);
        tempo = 0.0; setTempo (120.0); for (auto& e : echo) e.snap();
        reset();
    }

    void reset()
    {
        for (auto& h : hist) std::fill (h.begin(), h.end(), 0.0f);
        for (auto& e : echo) e.reset();
        verb.reset();
        for (auto& s : st) s = {};
        for (auto& a : alive) a = 0;
        w = 0; expected = -1.0e9; stA = 0; stLen = 16; tpPos = spPos = 0.0; phA = 0.0; phB = 0.5; lp[0] = lp[1] = 0.0f;
        for (auto& a : act) a.store (0.0f);
    }

    /** How much of an effect you hear, 0..1. Sends: the level of the echo / reverb. Replacements: how far the word is swapped. */
    void setMix (int fx, float amount) { if (fx >= 0 && fx < numFx) mix[fx] = std::clamp (amount, 0.0f, 1.0f); }

    /** The echoes and the stutter follow the song tempo. */
    void setTempo (double bpm)
    {
        bpm = std::clamp (bpm, 30.0, 300.0); if (std::abs (bpm - tempo) < 0.01) return; tempo = bpm;
        echo[0].setParams (EchoEngine::noteMs (1, bpm), throwFeedback, 250.0f, 6000.0f, 0.35f, false, 0.0f, 1.0f); echo[0].setExtras (14.0f, 0.15f, false);
        echo[1].setParams (EchoEngine::noteMs (3, bpm), delayFeedback, 200.0f, 9000.0f, 0.1f, true, 0.0f, 1.0f);   echo[1].setExtras (0.0f, 0.0f, false);
    }

    /** How open each effect is right now, 0..1 (for the display). */
    float getActivity (int fx) const { return act[fx].load(); }

    /** beat: where the first sample of the block is in the song. beatsPerSample: tempo. playing: false = everything passes. */
    void process (float* const* io, int numCh, int n, double beat, double beatsPerSample, bool playing, const Region* regs, int numRegs)
    {
        if (numCh < 1 || n < 1 || size < 16) return;
        // the song jumped (loop, click in the timeline, stop/start): every region starts fresh
        if (! playing || std::abs (beat - expected) > 64.0 * beatsPerSample + 1.0e-6) for (auto& s : st) s.on = false;
        expected = beat + (double) n * beatsPerSample;
        for (int done = 0; done < n; done += chunk)
        {
            const int m = std::min (chunk, n - done);
            float* p[2] = { io[0] + done, numCh > 1 ? io[1] + done : nullptr };
            block (p, numCh > 1, m, beat + (double) done * beatsPerSample, beatsPerSample, playing, regs, numRegs);
        }
        for (int f = 0; f < numFx; ++f) act[f].store (st[f].g);
    }

private:
    struct State { bool on = false; float g = 0.0f; double start = 0.0, end = 0.0; };

    float past (int c, double pos) const
    {
        if (pos < 0.0 || pos < (double) (w - size + 4)) return 0.0f;
        const int64_t i0 = (int64_t) pos; const float f = (float) (pos - (double) i0);
        const float a = hist[c][(size_t) (i0 & mask)], b = i0 + 1 <= w ? hist[c][(size_t) ((i0 + 1) & mask)] : a;
        return a + (b - a) * f;
    }

    void trigger (int fx, const Region& r, double bps)
    {
        auto& s = st[fx]; s.start = r.start; s.end = r.end;
        if (fx == Stutter)
        {
            double len = stutterBeats / bps; const double regionLen = (r.end - r.start) / bps, shortest = stutterMinMs * 0.001 * sr;
            while (len * 2.0 > regionLen && len * 0.5 >= shortest) len *= 0.5;
            stA = w; stLen = std::max (16, (int) std::lround (len));
        }
        else if (fx == Tape) tpPos = (double) w;
        else if (fx == Spin) spPos = (double) w;
    }

    void block (float* const* io, bool stereo, int m, double beat, double bps, bool playing, const Region* regs, int numRegs)
    {
        // which regions touch this block
        const Region* cand[numFx][maxCand]; int nc[numFx] = {};
        if (playing)
        {
            const double bEnd = beat + (double) m * bps;
            for (int k = 0; k < numRegs; ++k)
            {
                const auto& r = regs[k];
                if (r.fx >= 0 && r.fx < numFx && r.end > r.start && r.end > beat && r.start < bEnd && nc[r.fx] < maxCand) cand[r.fx][nc[r.fx]++] = &r;
            }
        }
        bool fed[numSends] = {};
        const float edge = std::max (1.0f, stutterEdgeMs * 0.001f * (float) sr);
        const double rA = std::pow (2.0, demonSemis / 12.0), rB = std::pow (2.0, demonLowSemis / 12.0);
        const float driveNorm = demonGain / demonDrive;          // quiet parts keep their level, loud ones are pressed

        for (int i = 0; i < m; ++i)
        {
            const double b = beat + (double) i * bps;
            const float inL = io[0][i], inR = stereo ? io[1][i] : inL;
            hist[0][(size_t) (w & mask)] = inL; hist[1][(size_t) (w & mask)] = inR;
            float x0 = inL, x1 = inR;

            // ---- replacements, one after the other
            for (int fx = Stutter; fx < numFx; ++fx)
            {
                auto& s = st[fx];
                const Region* cur = nullptr;
                for (int k = 0; k < nc[fx]; ++k) if (b >= cand[fx][k]->start && b < cand[fx][k]->end) { cur = cand[fx][k]; break; }
                if (cur != nullptr && (! s.on || std::abs (cur->start - s.start) > 1.0e-9 || std::abs (cur->end - s.end) > 1.0e-9)) trigger (fx, *cur, bps);   // a new region, also one that follows directly
                s.on = cur != nullptr;
                s.g = std::clamp (s.g + (s.on ? gStep : -gStep), 0.0f, 1.0f);
                if (s.g <= 0.0f) continue;

                const float p = (float) std::clamp ((b - s.start) / std::max (1.0e-9, s.end - s.start), 0.0, 1.0);
                float y0 = 0.0f, y1 = 0.0f;
                if (fx == Stutter)
                {
                    const int64_t k = w - stA;
                    if (k < (int64_t) stLen) { const float e = std::min (1.0f, (float) (stLen - 1 - k) / edge); y0 = inL * e; y1 = inR * e; }
                    else
                    {
                        const int j = (int) (k % (int64_t) stLen); const float e = std::min (1.0f, std::min ((float) j, (float) (stLen - 1 - j)) / edge);
                        const size_t at = (size_t) ((stA + j) & mask); y0 = hist[0][at] * e; y1 = hist[1][at] * e;
                    }
                }
                else if (fx == Tape)
                {
                    const float e = std::clamp ((1.0f - p) / tapeEndFade, 0.0f, 1.0f);
                    y0 = past (0, tpPos) * e; y1 = past (1, tpPos) * e;
                    tpPos += std::pow ((double) (1.0f - p), (double) tapeCurve);
                }
                else if (fx == Demon)
                {
                    float v[2] = { 0.0f, 0.0f };
                    for (int voice = 0; voice < 2; ++voice)
                    {
                        const double ph = voice == 0 ? phA : phB; const float level = voice == 0 ? 1.0f : demonLowLevel;
                        const double ph2 = ph + 0.5 - std::floor (ph + 0.5);
                        const float g1 = 0.5f - 0.5f * std::cos (6.2831853f * (float) ph), g2 = 1.0f - g1;
                        for (int c = 0; c < 2; ++c) v[c] += level * (g1 * past (c, (double) w - ph * demonW) + g2 * past (c, (double) w - ph2 * demonW));
                    }
                    phA += (1.0 - rA) / demonW; if (phA >= 1.0) phA -= 1.0;
                    phB += (1.0 - rB) / demonW; if (phB >= 1.0) phB -= 1.0;
                    for (int c = 0; c < 2; ++c) { lp[c] += (std::tanh (demonDrive * v[c]) * driveNorm - lp[c]) * demonLp; }
                    y0 = lp[0]; y1 = lp[1];
                }
                else   // Spin
                {
                    const float e = std::clamp ((1.0f - p) / spinEndFade, 0.0f, 1.0f);
                    y0 = past (0, spPos) * e; y1 = past (1, spPos) * e;
                    const float q = 1.0f - p; spPos -= (double) (spinEndSpeed + (spinStartSpeed - spinEndSpeed) * q * q);
                }
                const float a = s.g * mix[fx];
                x0 += (y0 - x0) * a; x1 += (y1 - x1) * a;
            }

            // ---- sends: fed only inside their regions
            for (int fx = 0; fx < numSends; ++fx)
            {
                auto& s = st[fx];
                bool in = false;
                for (int k = 0; k < nc[fx]; ++k) if (b >= cand[fx][k]->start && b < cand[fx][k]->end) { in = true; break; }
                s.on = in; s.g = std::clamp (s.g + (in ? gStep : -gStep), 0.0f, 1.0f);
                sendBuf[fx][0][(size_t) i] = x0 * s.g; sendBuf[fx][1][(size_t) i] = x1 * s.g;
                fed[fx] |= s.g > 0.0f;
            }
            io[0][i] = x0; if (stereo) io[1][i] = x1;
            ++w;
        }

        // ---- the echoes and the hall, and their tails
        static constexpr float tailSeconds[numSends] = { 14.0f, 10.0f, 10.0f };
        for (int fx = 0; fx < numSends; ++fx)
        {
            if (fed[fx]) alive[fx] = (int64_t) (tailSeconds[fx] * sr);
            if (alive[fx] <= 0) continue;
            alive[fx] -= m;
            float* p[2] = { sendBuf[fx][0].data(), sendBuf[fx][1].data() };
            if (fx == Reverb) verb.process (p, 2, m); else echo[fx].process (p, 2, m);
            const float level = mix[fx] * (fx == Reverb ? reverbTrim : 1.0f);
            if (stereo) for (int i = 0; i < m; ++i) { io[0][i] += p[0][i] * level; io[1][i] += p[1][i] * level; }
            else        for (int i = 0; i < m; ++i) io[0][i] += 0.5f * (p[0][i] + p[1][i]) * level;
        }
    }

    double sr = 48000.0, tempo = 0.0, expected = -1.0e9, demonW = 2880.0;
    int64_t size = 0, mask = 0, w = 0;
    std::vector<float> hist[2];
    std::vector<float> sendBuf[numSends][2];
    EchoEngine echo[2]; VerbEngine verb;
    State st[numFx]; int64_t alive[numSends] = {};
    float mix[numFx] = { 0.6f, 0.5f, 0.6f, 1.0f, 1.0f, 1.0f, 1.0f };
    float gStep = 0.005f, demonLp = 0.5f, lp[2] = {};
    int64_t stA = 0; int stLen = 16; double tpPos = 0.0, spPos = 0.0, phA = 0.0, phB = 0.5;
    std::atomic<float> act[numFx] {};
};

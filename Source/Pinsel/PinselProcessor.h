// Pinsel ("Mikser Paint") – the processor: follows the song position, turns an effect held down while the song runs into a mark
// that plays by itself from then on, holds the vocal files that were dropped in
// (their picture is there at once, and the plugin can play them by itself), draws along with whatever else runs
// through the track, and hands the painted regions to the engine. Engine: PinselEngine.h.
#pragma once
#include "FatboardKit.h"
#include "PinselEngine.h"
#include "PinselAlign.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

class PinselProcessor : public FatboardProcessorBase
{
public:
    using Region = PinselEngine::Region;
    static constexpr int colsPerBeat = 32, finePerCol = PinselAlign::finePerCol, maxBeats = 2048, numCols = colsPerBeat * maxBeats;   // the picture of the vocal: 32 columns per quarter note
    static constexpr int maxRegions = 256, maxClips = 8;
    static constexpr int syncBeats = 8, minSyncBeats = 4;               // how much of the running song is compared with a file to find its place
    static constexpr double maxClipSeconds = 900.0, previewTailBeats = 4.0;
    static const char* mixId (int fx) { static const char* ids[PinselEngine::numFx] = { "throw", "delay", "reverb", "stutter", "tape", "demon", "spin" }; return ids[fx]; }

    /** A vocal file that was dropped in. */
    struct Clip
    {
        juce::File file; juce::String name;
        double start = 0.0;             // where its first sample sits in the song, in quarter notes
        bool placed = false;            // found its place in the song (by itself or by hand). false = still looking
        bool carry = false;             // regions painted on it travel with it when it finds its place
        juce::AudioBuffer<float> audio; double rate = 48000.0;
        std::vector<float> fine; double fineBpm = 0.0; float loudest = 1.0f;       // its outline at the song tempo
        double beats (double bpm) const { return (double) audio.getNumSamples() / rate * bpm / 60.0; }
    };
    struct Moved { double oldStart, newStart, beats; bool carry; };

    PinselProcessor() : FatboardProcessorBase ("Pinsel", makeLayout()), peaks (new std::atomic<float>[(size_t) numCols])
    {
        for (int i = 0; i < numCols; ++i) peaks[(size_t) i].store (0.0f);
        juce::WeakReference<PinselProcessor> first (this);          // so later ones can be made from any thread
    }
    ~PinselProcessor() override { masterReference.clear(); }

    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, "throw",   "Throw Mix",   0.0f, 1.0f, 0.6f, pct);
        addFloat (l, "delay",   "Delay Mix",   0.0f, 1.0f, 0.5f, pct);
        addFloat (l, "reverb",  "Reverb Mix",  0.0f, 1.0f, 0.6f, pct);
        addFloat (l, "stutter", "Stutter Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, "tape",    "Tape Stop Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, "demon",   "Demon Mix",   0.0f, 1.0f, 1.0f, pct);
        addFloat (l, "spin",    "DJ Spin Mix", 0.0f, 1.0f, 1.0f, pct);
        addBool (l, kActive, "In", true);
        return l;
    }

    void prepareToPlay (double sampleRate, int) override { sr = sampleRate; engine.prepare (sr); curCol = -1; curMax = 0.0f; wasPlaying = false; }
    double getTailLengthSeconds() const override { return 10.0; }

    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        const int n = b.getNumSamples(), ch = juce::jmin (2, b.getNumChannels()); if (n < 1 || ch < 1) return;
        double tempo = bpm.load(), ppq = 0.0; bool play = false, known = false;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                if (auto t = pos->getBpm()) tempo = *t;
                if (auto q = pos->getPpqPosition()) { ppq = *q; known = true; }
                if (auto ts = pos->getTimeSignature()) if (ts->numerator > 0 && ts->denominator > 0) beatsPerBar.store ((float) ts->numerator * 4.0f / (float) ts->denominator);
                play = pos->getIsPlaying() && known;
            }
        tempo = juce::jlimit (30.0, 300.0, tempo); bpm.store (tempo); playing.store (play);
        const double bps = tempo / 60.0 / sr;

        if (dirty.exchange (false))
        {
            const juce::SpinLock::ScopedTryLockType l (lock);
            if (l.isLocked()) { audioCount = juce::jmin (maxRegions, (int) regions.size()); for (int i = 0; i < audioCount; ++i) audioRegs[(size_t) i] = regions[(size_t) i]; }
            else dirty.store (true);
        }
        engine.setTempo (tempo);
        for (int f = 0; f < PinselEngine::numFx; ++f) engine.setMix (f, value (mixId (f)));

        const bool jumped = play && wasPlaying && std::abs (ppq - expected) > 0.05; const double lastEnd = expected;
        if (play)
        {
            previewOn.store (false);                                                                  // the song runs: the DAW decides where
            if (! wasPlaying || jumped) runStart.store (ppq);
            expected = ppq + (double) n * bps;
            record (b, ch, n, ppq, bps);
        }
        // an effect held down while the song runs: it sounds now, and where it was held becomes a mark
        for (int f = 0; f < PinselEngine::numFx; ++f)
        {
            const bool down = held[f].load(), shot = oneShotBeats (f) > 0.0;
            if (! down) spent[f] = false;
            if (liveOn[f])
            {
                if (jumped || ! play)                                     finishTap (f, shot ? liveStart[f] + oneShotBeats (f) : lastEnd);
                else if (shot && ppq >= liveStart[f] + oneShotBeats (f))  finishTap (f, liveStart[f] + oneShotBeats (f));
                else if (! shot && ! down)                                finishTap (f, ppq);
            }
            if (play && down && ! liveOn[f] && ! spent[f]) { liveOn[f] = true; spent[f] = shot; liveStart[f] = ppq; liveShown[f].store (ppq); }
        }
        wasPlaying = play;

        if (! play && previewOn.load())
        {   // the DAW stands still and the plugin plays the vocal itself
            const int serial = previewSerial.load(); if (serial != previewSeen) { previewSeen = serial; previewBeat = previewFrom.load(); }
            for (int c = 0; c < b.getNumChannels(); ++c) b.clear (c, 0, n);
            double end = previewTo.load();
            {
                const juce::SpinLock::ScopedTryLockType l (clipLock);
                if (l.isLocked()) { const double last = renderClips (b, ch, n, previewBeat, tempo); if (end < 0.0) end = last + previewTailBeats; }
                else if (end < 0.0) end = previewBeat + 1.0;
            }
            engine.process (b.getArrayOfWritePointers(), ch, n, previewBeat, bps, isOn (kActive), audioRegs.data(), audioCount);
            previewBeat += (double) n * bps; beatNow.store (previewBeat);
            if (previewBeat >= end) previewOn.store (false);
            return;
        }
        int count = 0;
        for (int i = 0; i < audioCount; ++i) if (! liveOn[audioRegs[(size_t) i].fx]) scratch[(size_t) count++] = audioRegs[(size_t) i];      // a held effect takes over from its own marks
        for (int f = 0; f < PinselEngine::numFx; ++f) if (liveOn[f]) scratch[(size_t) count++] = { liveStart[f], oneShotBeats (f) > 0.0 ? liveStart[f] + oneShotBeats (f) : 1.0e12, f };
        engine.process (b.getArrayOfWritePointers(), ch, n, ppq, bps, play && isOn (kActive), scratch.data(), count);
        if (known) beatNow.store (ppq + (play ? (double) n * bps : 0.0));                              // also while stopped: click in the DAW's timeline and the plugin shows it
    }

    // ---- holding an effect while the song runs (any thread) ----
    /** Tape Stop and DJ Spin need to know how long they last: one tap is one beat. The others last as long as they are held. */
    static double oneShotBeats (int fx) { return fx == PinselEngine::Tape || fx == PinselEngine::Spin ? 1.0 : 0.0; }
    void press (int fx)        { if (fx >= 0 && fx < PinselEngine::numFx) held[fx].store (true); }
    void release (int fx)      { if (fx >= 0 && fx < PinselEngine::numFx) held[fx].store (false); }
    bool isHeld (int fx) const { return held[fx].load(); }
    /** Where the mark that is being made right now began, or a negative number. */
    double liveFrom (int fx) const { return liveShown[fx].load(); }
    /** The marks finished since the last call, as they were held (message thread). */
    std::vector<Region> collectTaps()
    {
        std::vector<Region> out; int s1, n1, s2, n2; tapFifo.prepareToRead (tapFifo.getNumReady(), s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) out.push_back (tapBuf[(size_t) (s1 + i)]);
        for (int i = 0; i < n2; ++i) out.push_back (tapBuf[(size_t) (s2 + i)]);
        tapFifo.finishedRead (n1 + n2); return out;
    }

    // ---- regions (message thread) ----
    std::vector<Region> getRegions() const { const juce::SpinLock::ScopedLockType l (lock); return regions; }
    void setRegions (std::vector<Region> r)
    {
        if ((int) r.size() > maxRegions) r.resize ((size_t) maxRegions);
        { const juce::SpinLock::ScopedLockType l (lock); regions = std::move (r); }
        dirty.store (true); changed();
    }

    // ---- vocal files (message thread) ----
    int numClips() const { return (int) clips.size(); }
    const Clip& clip (int i) const { return *clips[(size_t) i]; }
    static bool canRead (const juce::File& f) { juce::AudioFormatManager fm; fm.registerBasicFormats(); return fm.findFormatForFileExtension (f.getFileExtension()) != nullptr; }
    static juce::String wildcard() { juce::AudioFormatManager fm; fm.registerBasicFormats(); return fm.getWildcardForAllFormats(); }

    /** Returns an empty string, or what went wrong. carry: regions painted on it move along when it finds its place. */
    juce::String addClip (const juce::File& f, bool carry, double start = 0.0, bool placed = false, bool tellHost = true)
    {
        if ((int) clips.size() >= maxClips) return "That is as many vocals as I hold. Remove one first.";
        auto c = readClip (f); if (c == nullptr) return "Could not read " + f.getFileName();
        c->carry = carry; c->start = start; c->placed = placed; buildFine (*c, bpm.load());
        { const juce::SpinLock::ScopedLockType l (clipLock); clips.push_back (std::move (c)); }
        if (! placed && tellHost) trySync (true);
        if (tellHost) changed();
        return {};
    }
    void removeClip (int i)
    {
        if (i < 0 || i >= numClips()) return;
        std::unique_ptr<Clip> gone;
        { const juce::SpinLock::ScopedLockType l (clipLock); gone = std::move (clips[(size_t) i]); clips.erase (clips.begin() + i); }
        if (clips.empty()) previewOn.store (false);
        changed();
    }
    void moveClip (int i, double start, bool nowPlaced = true)
    {
        if (i < 0 || i >= numClips()) return;
        { const juce::SpinLock::ScopedLockType l (clipLock); clips[(size_t) i]->start = start; clips[(size_t) i]->placed = nowPlaced; }
        changed();
    }
    /** The song tempo changed: the outlines are drawn again. */
    void refreshClips() { const double t = bpm.load(); for (auto& c : clips) if (std::abs (c->fineBpm - t) > 0.01) buildFine (*c, t); }

    /** Looks for the place of every file that has none yet. fromStored: compare with what was drawn earlier,
        otherwise with the last beats of the running song. Returns the files that found their place. */
    std::vector<Moved> trySync (bool fromStored)
    {
        std::vector<Moved> out; bool any = false; for (auto& c : clips) any |= ! c->placed; if (! any) return out;
        int c0 = 0, c1 = 0; const int w = syncBeats * colsPerBeat;
        if (! fromStored)
        {
            if (! playing.load()) return out;
            c1 = (int) (beatNow.load() * colsPerBeat); c0 = juce::jmax ((int) std::ceil (runStart.load() * colsPerBeat) + 1, c1 - w);
        }
        else
        {   // the stretch with the most signal in it
            const int last = juce::jmin (numCols - 1, lastCol.load()); if (last + 1 < minSyncBeats * colsPerBeat) return out;
            double sum = 0.0, best = -1.0; c0 = 0;
            for (int c = 0; c <= last; ++c) { sum += livePeak (c); if (c >= w) sum -= livePeak (c - w); if (sum > best) { best = sum; c0 = juce::jmax (0, c - w + 1); } }
            c1 = juce::jmin (last + 1, c0 + w);
        }
        c0 = juce::jmax (0, c0); c1 = juce::jmin (numCols, c1); if (c1 - c0 < minSyncBeats * colsPerBeat) return out;
        std::vector<float> live ((size_t) (c1 - c0)); for (int c = c0; c < c1; ++c) live[(size_t) (c - c0)] = livePeak (c);
        refreshClips();
        for (auto& c : clips)
        {
            if (c->placed) continue;
            const auto r = PinselAlign::find (live.data(), (int) live.size(), c0, c->fine, colsPerBeat); if (! r.found) continue;
            out.push_back ({ c->start, r.startBeat, c->beats (bpm.load()), c->carry });
            const juce::SpinLock::ScopedLockType l (clipLock); c->start = r.startBeat; c->placed = true;
        }
        if (! out.empty()) changed();
        return out;
    }

    // ---- playing from the plugin while the DAW stands still ----
    void startPreview (double fromBeat, double toBeat = -1.0) { if (clips.empty()) return; previewFrom.store (juce::jmax (0.0, fromBeat)); previewTo.store (toBeat); previewSerial.fetch_add (1); previewOn.store (true); }
    void stopPreview()       { previewOn.store (false); }
    bool isPreviewing() const { return previewOn.load(); }

    // ---- the picture (message thread) ----
    /** 0..1 at this column: a placed file where there is one, else what ran through the track, else a file still looking for its place. */
    float shapeAt (int col) const
    {
        float v = -1.0f; for (const auto& c : clips) if (c->placed) v = juce::jmax (v, clipShape (*c, col));
        if (v >= 0.0f) return v;
        const float l = livePeak (col); if (l > 0.0f) return juce::jmin (1.0f, l / juce::jmax (0.05f, loudest.load()));
        for (const auto& c : clips) if (! c->placed) v = juce::jmax (v, clipShape (*c, col));
        return juce::jmax (0.0f, v);
    }
    int lastShownCol() const { int last = lastCol.load(); const double t = bpm.load(); for (const auto& c : clips) last = juce::jmax (last, (int) ((c->start + c->beats (t)) * colsPerBeat)); return juce::jmin (numCols - 1, last); }
    bool hasPicture() const  { return lastCol.load() >= 0 || ! clips.empty(); }
    float livePeak (int col) const { return col >= 0 && col < numCols ? peaks[(size_t) col].load (std::memory_order_relaxed) : 0.0f; }
    int   getLastCol() const     { return lastCol.load(); }
    double getBeat() const       { return beatNow.load(); }
    bool  isPlaying() const      { return playing.load(); }
    double getBpm() const        { return bpm.load(); }
    float getBeatsPerBar() const { return beatsPerBar.load(); }
    void clearWave() { for (int i = 0; i < numCols; ++i) peaks[(size_t) i].store (0.0f); lastCol.store (-1); loudest.store (0.0f); }

    /** What the editor wants to find again when it is reopened. */
    struct View { double start = 0.0, length = 16.0; bool snap = true, follow = true, audition = true; int brush = 0; } view;

    void getStateInformation (juce::MemoryBlock& d) override
    {
        auto state = apvts.copyState();
        state.removeChild (state.getChildWithName ("Regions"), nullptr); state.removeChild (state.getChildWithName ("Clips"), nullptr);
        juce::ValueTree rs ("Regions");
        for (const auto& r : getRegions()) { juce::ValueTree c ("R"); c.setProperty ("s", r.start, nullptr); c.setProperty ("e", r.end, nullptr); c.setProperty ("f", r.fx, nullptr); rs.appendChild (c, nullptr); }
        state.appendChild (rs, nullptr);
        juce::ValueTree cs ("Clips");
        {
            const juce::SpinLock::ScopedLockType l (clipLock);
            for (const auto& c : clips)   { juce::ValueTree t ("C"); t.setProperty ("path", c->file.getFullPathName(), nullptr); t.setProperty ("start", c->start, nullptr); t.setProperty ("placed", c->placed, nullptr); cs.appendChild (t, nullptr); }
            for (const auto& p : pending) { juce::ValueTree t ("C"); t.setProperty ("path", p.path, nullptr); t.setProperty ("start", p.start, nullptr); t.setProperty ("placed", p.placed, nullptr); cs.appendChild (t, nullptr); }
        }
        state.appendChild (cs, nullptr);
        const int cols = juce::jlimit (0, numCols, lastCol.load() + 1); juce::MemoryBlock wave ((size_t) cols);
        for (int i = 0; i < cols; ++i) static_cast<juce::uint8*> (wave.getData())[i] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (std::sqrt (juce::jlimit (0.0f, 1.0f, livePeak (i))) * 255.0f));
        state.setProperty ("wave", wave.toBase64Encoding(), nullptr);
        state.setProperty ("viewStart", view.start, nullptr); state.setProperty ("viewLength", view.length, nullptr);
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
        auto state = juce::ValueTree::fromXml (*xml);
        std::vector<Region> rs;
        for (const auto& c : state.getChildWithName ("Regions"))
        {
            Region r; r.start = (double) c.getProperty ("s", 0.0); r.end = (double) c.getProperty ("e", 0.0); r.fx = juce::jlimit (0, PinselEngine::numFx - 1, (int) c.getProperty ("f", 0));
            if (std::isfinite (r.start) && std::isfinite (r.end) && r.end > r.start && r.start >= 0.0) rs.push_back (r);
        }
        std::vector<Pending> ps;
        for (const auto& c : state.getChildWithName ("Clips")) { Pending p { c.getProperty ("path").toString(), (double) c.getProperty ("start", 0.0), (bool) c.getProperty ("placed", false) }; if (p.path.isNotEmpty() && std::isfinite (p.start)) ps.push_back (p); }
        clearWave(); juce::MemoryBlock wave;
        if (wave.fromBase64Encoding (state.getProperty ("wave").toString()))
        {
            const int cols = juce::jmin (numCols, (int) wave.getSize()); float most = 0.0f;
            for (int i = 0; i < cols; ++i) { const float v = (float) static_cast<const juce::uint8*> (wave.getData())[i] / 255.0f; peaks[(size_t) i].store (v * v); most = juce::jmax (most, v * v); }
            lastCol.store (cols - 1); loudest.store (most);
        }
        view.start = juce::jmax (0.0, (double) state.getProperty ("viewStart", 0.0)); view.length = juce::jlimit (1.0, 512.0, (double) state.getProperty ("viewLength", 16.0));
        state.removeProperty ("wave", nullptr); state.removeChild (state.getChildWithName ("Regions"), nullptr); state.removeChild (state.getChildWithName ("Clips"), nullptr);
        apvts.replaceState (state);
        { const juce::SpinLock::ScopedLockType l (lock); regions = std::move (rs); }
        { const juce::SpinLock::ScopedLockType l (clipLock); pending = std::move (ps); }
        dirty.store (true); stateStamp.fetch_add (1);
        // the files themselves are read on the message thread
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) loadPending();
        else juce::MessageManager::callAsync ([weak = juce::WeakReference<PinselProcessor> (this)] { if (auto* p = weak.get()) p->loadPending(); });
    }
    int getStateStamp() const { return stateStamp.load(); }

    juce::AudioProcessorEditor* createEditor() override;
    PinselEngine engine;

private:
    struct Pending { juce::String path; double start; bool placed; };
    /** Audio thread: the held effect ends here. */
    void finishTap (int f, double end)
    {
        liveOn[f] = false; liveShown[f].store (-1.0); if (end - liveStart[f] < 1.0e-3) return;
        int s1, n1, s2, n2; tapFifo.prepareToWrite (1, s1, n1, s2, n2); if (n1 + n2 < 1) return;
        tapBuf[(size_t) (n1 > 0 ? s1 : s2)] = { liveStart[f], end, f }; tapFifo.finishedWrite (1);
    }
    void changed() { updateHostDisplay (juce::AudioProcessor::ChangeDetails().withNonParameterStateChanged (true)); }

    void loadPending()
    {
        std::vector<Pending> ps; std::vector<std::unique_ptr<Clip>> old;
        { const juce::SpinLock::ScopedLockType l (clipLock); ps.swap (pending); old.swap (clips); }
        previewOn.store (false);
        for (const auto& p : ps) { const juce::File f (p.path); if (f.existsAsFile()) addClip (f, false, p.start, p.placed, false); }
        stateStamp.fetch_add (1);
    }
    static std::unique_ptr<Clip> readClip (const juce::File& f)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); if (r == nullptr || r->sampleRate <= 0.0 || r->lengthInSamples < 2 || r->numChannels < 1) return nullptr;
        const int len = (int) juce::jmin<juce::int64> (r->lengthInSamples, (juce::int64) (maxClipSeconds * r->sampleRate));
        auto c = std::make_unique<Clip>(); c->file = f; c->name = f.getFileNameWithoutExtension(); c->rate = r->sampleRate;
        c->audio.setSize (juce::jmin (2, (int) r->numChannels), len);
        if (! r->read (&c->audio, 0, len, 0, true, true)) return nullptr;
        return c;
    }
    /** The file's outline: its loudest sample per 1/128 of a beat at this tempo. */
    static void buildFine (Clip& c, double tempo)
    {
        const double perBin = c.rate * 60.0 / tempo / (double) (colsPerBeat * finePerCol), inv = 1.0 / perBin; const int len = c.audio.getNumSamples();
        const int n = juce::jmin (numCols * finePerCol, (int) std::ceil ((double) len * inv)); std::vector<float> fine ((size_t) juce::jmax (0, n), 0.0f); float most = 0.0f;
        for (int ch = 0; ch < c.audio.getNumChannels(); ++ch)
        {
            const float* d = c.audio.getReadPointer (ch);
            for (int i = 0; i < len; ++i) { const int k = (int) ((double) i * inv); if (k >= n) break; const float v = std::abs (d[i]); if (v > fine[(size_t) k]) fine[(size_t) k] = v; }
        }
        for (float v : fine) most = juce::jmax (most, v);
        c.fine.swap (fine); c.loudest = juce::jmax (1.0e-4f, most); c.fineBpm = tempo;
    }
    /** -1 = the file does not reach this column. */
    static float clipShape (const Clip& c, int col)
    {
        const int f0 = (int) std::floor (((double) col / (double) colsPerBeat - c.start) * (double) (colsPerBeat * finePerCol)), size = (int) c.fine.size();
        if (f0 + finePerCol <= 0 || f0 >= size) return -1.0f;
        float v = 0.0f; for (int k = juce::jmax (0, f0); k < juce::jmin (size, f0 + finePerCol); ++k) v = juce::jmax (v, c.fine[(size_t) k]);
        return juce::jmin (1.0f, v / c.loudest);
    }
    /** Audio thread, clipLock held. Adds every file where it sits in the song; returns the beat at which the last one ends. */
    double renderClips (juce::AudioBuffer<float>& b, int ch, int n, double beat0, double tempo) const
    {
        double last = 0.0; float* o0 = b.getWritePointer (0); float* o1 = ch > 1 ? b.getWritePointer (1) : nullptr;
        for (const auto& c : clips)
        {
            const int len = c->audio.getNumSamples(); if (len < 2) continue;
            const double perBeat = c->rate * 60.0 / tempo, step = c->rate / sr; double pos = (beat0 - c->start) * perBeat;
            last = juce::jmax (last, c->start + (double) len / perBeat);
            const float* l = c->audio.getReadPointer (0); const float* r = c->audio.getReadPointer (c->audio.getNumChannels() > 1 ? 1 : 0);
            for (int i = 0; i < n; ++i, pos += step)
            {
                if (pos < 0.0 || pos >= (double) (len - 1)) continue;
                const int k = (int) pos; const float f = (float) (pos - (double) k), vl = l[k] + (l[k + 1] - l[k]) * f, vr = r[k] + (r[k + 1] - r[k]) * f;
                if (o1 != nullptr) { o0[i] += vl; o1[i] += vr; } else o0[i] += 0.5f * (vl + vr);
            }
        }
        return last;
    }
    /** The picture of what runs through the track: the loudest sample of every 1/32 of a beat, written where the song is. */
    void record (const juce::AudioBuffer<float>& b, int ch, int n, double ppq, double bps)
    {
        const float* l = b.getReadPointer (0); const float* r = ch > 1 ? b.getReadPointer (1) : l;
        float most = loudest.load();
        for (int i = 0; i < n; ++i)
        {
            const double beat = ppq + (double) i * bps; if (beat < 0.0) continue;
            const int col = (int) (beat * (double) colsPerBeat); if (col >= numCols) break;
            if (col != curCol) { if (curCol >= 0) { peaks[(size_t) curCol].store (curMax, std::memory_order_relaxed); most = juce::jmax (most, curMax); } curCol = col; curMax = 0.0f; }
            curMax = juce::jmax (curMax, std::abs (l[i]), std::abs (r[i]));
        }
        if (curCol >= 0) { peaks[(size_t) curCol].store (curMax, std::memory_order_relaxed); most = juce::jmax (most, curMax); if (curCol > lastCol.load()) lastCol.store (curCol); }
        loudest.store (most);
    }

    double sr = 48000.0;
    std::unique_ptr<std::atomic<float>[]> peaks;
    std::atomic<int> lastCol { -1 }, stateStamp { 0 }; std::atomic<float> loudest { 0.0f }, beatsPerBar { 4.0f };
    std::atomic<double> bpm { 120.0 }, beatNow { 0.0 }, runStart { 0.0 }; std::atomic<bool> playing { false }, dirty { false };
    int curCol = -1; float curMax = 0.0f; bool wasPlaying = false; double expected = 0.0;

    mutable juce::SpinLock lock;
    std::vector<Region> regions;                                   // the painted regions (guarded by lock)
    std::array<Region, (size_t) maxRegions> audioRegs {}; int audioCount = 0;   // the audio thread's own copy

    std::array<Region, (size_t) (maxRegions + PinselEngine::numFx)> scratch {};
    std::atomic<bool> held[PinselEngine::numFx] {}; std::atomic<double> liveShown[PinselEngine::numFx] { -1.0, -1.0, -1.0, -1.0, -1.0, -1.0, -1.0 };
    bool liveOn[PinselEngine::numFx] = {}, spent[PinselEngine::numFx] = {}; double liveStart[PinselEngine::numFx] = {};
    juce::AbstractFifo tapFifo { 64 }; std::array<Region, 64> tapBuf {};

    mutable juce::SpinLock clipLock;                               // changes on the message thread take it; the audio thread only tries
    std::vector<std::unique_ptr<Clip>> clips; std::vector<Pending> pending;
    std::atomic<bool> previewOn { false }; std::atomic<double> previewFrom { 0.0 }, previewTo { -1.0 }; std::atomic<int> previewSerial { 0 };
    int previewSeen = 0; double previewBeat = 0.0;

    JUCE_DECLARE_WEAK_REFERENCEABLE (PinselProcessor)
};

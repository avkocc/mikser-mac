// Rummelo – drums in, music out. It hears a drum loop and writes chords, an 808 line and a melody for it. Brain: RummeloBrain.h.
//
// It sits on the mixer track (or bus) the drums run through. "Hear my drums" waits for the next bar line of the running song,
// listens for 4 or 8 bars, and shows what it heard and what it made of it. Every lane can be dragged into the piano roll.
// It decides mood and key itself (the key from an 808 in the loop, if there is one); mood, key and a few words can steer it.
#include "FatboardKit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include "RummeloBrain.h"

class RummeloProcessor : public FatboardProcessorBase, private juce::Timer
{
public:
    enum Stage { Idle = 0, Armed, Recording, Thinking, Ready };
    enum Lane { Chords = 0, Melody, Bass, numLanes, All = numLanes };
    static constexpr const char* kMood = "mood"; static constexpr const char* kKey = "key"; static constexpr const char* kBars = "bars"; static constexpr const char* kListen = "listen"; static constexpr const char* kLevel = "level";

    RummeloProcessor() : FatboardProcessorBase ("Rummelo", makeLayout())
    {
        startTimerHz (20);
        // dev hook: RUMMELO_FILE=/path/to/drums.wav (RUMMELO_BPM, RUMMELO_TEXT) loads a loop right away (screenshots, tests)
        const auto f = juce::SystemStats::getEnvironmentVariable ("RUMMELO_FILE", {});
        if (f.isNotEmpty())
        {
            const auto b = juce::SystemStats::getEnvironmentVariable ("RUMMELO_BPM", "0").getDoubleValue(); if (b > 0) hostBpm.store (b);
            text = juce::SystemStats::getEnvironmentVariable ("RUMMELO_TEXT", {}); loadFile (juce::File (f));
        }
    }
    ~RummeloProcessor() override { stopTimer(); }
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kMood, "Mood", { "Auto", "Dark", "Hard", "Sad", "Dreamy", "Soul", "Bounce" }, 0);
        addChoice (l, kKey, "Key", { "Auto", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0);
        addChoice (l, kBars, "Length", { "4 bars", "8 bars" }, 0);
        addBool (l, kListen, "Listen", true);
        addFloat (l, kLevel, "Level", 0.0f, 1.0f, 0.6f, pct);
        addBool (l, kActive, "In", true);
        return l;
    }

    void prepareToPlay (double sampleRate, int) override
    {
        sr = sampleRate; cap.assign ((size_t) (sr * maxSeconds), 0.0f); for (auto& v : voices) v.on = false; lastBeat = -1.0;
        if (stage.load() == Armed || stage.load() == Recording) stage.store (haveTake.load() ? Ready : Idle);
    }

    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        const int n = b.getNumSamples(), chans = juce::jmin (2, b.getNumChannels()); if (n <= 0 || chans <= 0) return;
        double tempo = hostBpm.load(), ppq = 0.0; bool play = false, known = false;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                if (auto t = pos->getBpm()) tempo = *t;
                if (auto q = pos->getPpqPosition()) { ppq = *q; known = true; }
                play = pos->getIsPlaying() && known;
            }
        tempo = juce::jlimit (40.0, 300.0, tempo); hostBpm.store (tempo); playing.store (play);
        const double bps = tempo / 60.0 / sr;
        auto in = [&] (int i) { float x = 0; for (int ch = 0; ch < chans; ++ch) x += b.getReadPointer (ch)[i]; return x / (float) chans; };

        int st = stage.load(), from = 0;
        if (st == Armed)
        {
            int startAt = -1;
            if (play)
            {
                const double toNext = std::ceil (ppq / 4.0 - 1.0e-9) * 4.0 - ppq; const auto s = (juce::int64) std::llround (toNext / bps);
                countIn.store ((float) toNext);
                if (s < n) { startAt = (int) juce::jmax ((juce::int64) 0, s); capOrigin = ppq + toNext; }
            }
            else
            {
                countIn.store (-1.0f);
                for (int i = 0; i < n; ++i) if (std::abs (in (i)) > 0.02f) { startAt = i; capOrigin = 0.0; break; }
            }
            if (startAt >= 0)
            {
                capBpm = tempo; capBars = isOn (kBars) ? 8 : 4; capPos = 0; finishNow.store (false);
                capTarget = (int) juce::jmin ((double) cap.size(), capBars * 4.0 / bps);
                from = startAt; st = Recording; stage.store (Recording);
            }
        }
        if (st == Recording)
        {
            for (int i = from; i < n && capPos < capTarget; ++i) cap[(size_t) capPos++] = in (i);
            progress.store (capTarget > 0 ? (float) capPos / (float) capTarget : 0.0f);
            if (capPos >= capTarget || finishNow.exchange (false)) stage.store (capPos > (int) (3.5 / bps) ? Thinking : (haveTake.load() ? Ready : Idle));
        }

        // ---- the built-in sound: chords, 808 and melody in time with the song
        if (changed.exchange (false)) { const juce::SpinLock::ScopedTryLockType l (lock); if (l.isLocked()) audioResult = result; else changed.store (true); }
        const auto* R = audioResult.get(); const bool ready = st == Ready && R != nullptr && R->valid, sound = isOn (kListen) && isOn (kActive) && play && ready;
        if (! sound) { for (auto& v : voices) if (v.on) v.hold = juce::jmin (v.hold, 0); lastBeat = -1.0; playBeat.store (ready && play ? wrap (ppq - origin.load(), R->beats()) : -1.0); }
        else
        {
            const double loop = R->beats(), beat = wrap (ppq - origin.load(), loop); playBeat.store (beat);
            if (lastBeat < 0.0 || std::abs (beat - lastBeat) > 0.05) for (auto& v : voices) if (v.on) v.hold = juce::jmin (v.hold, 0);
            auto fire = [&] (const std::vector<Harmony::Note>& notes, int kind)
            {
                for (const auto& nt : notes)
                {
                    double at = nt.start - beat; if (at < 0.0) at += loop;
                    if (at >= 0.0 && at < n * bps) trigger (kind, nt, (int) (at / bps), 1.0 / bps);
                }
            };
            fire (R->chordNotes, 0); fire (R->bass, 1); fire (R->melody, 2);
            lastBeat = wrap (beat + n * bps, loop);
        }
        const float level = value (kLevel);
        for (auto& v : voices)
        {
            if (! v.on) continue;
            for (int i = 0; i < n; ++i)
            {
                if (v.delay > 0) { --v.delay; continue; }
                const float target = v.hold > 0 ? 1.0f : 0.0f; v.env += (target - v.env) * (v.hold > 0 ? v.attack : v.release); --v.hold;
                if (v.hold <= 0 && v.env < 1.0e-4f) { v.on = false; break; }
                v.phase += v.inc; if (v.phase > 1.0) v.phase -= 1.0;
                const float ph = (float) (v.phase * juce::MathConstants<double>::twoPi); v.decay *= v.decayRate;
                float s;
                if (v.kind == 0) s = 0.5f * std::sin (ph) + 0.16f * std::sin (2.0f * ph) + 0.07f * std::sin (3.0f * ph);
                else if (v.kind == 1) s = std::tanh (2.4f * std::sin (ph)) * v.decay;
                else s = (0.6f * std::sin (ph) + 0.25f * std::sin (2.0f * ph) + 0.1f * std::sin (4.0f * ph)) * v.decay;
                s *= v.env * v.amp * level;
                for (int ch = 0; ch < chans; ++ch) b.getWritePointer (ch)[i] += s;
            }
        }
    }

    // ---- UI (message thread)
    int getStage() const { return stage.load(); }
    float getProgress() const { return progress.load(); }
    float getCountIn() const { return countIn.load(); }
    bool isPlaying() const { return playing.load(); }
    double getBpm() const { return hostBpm.load(); }
    double getPlayBeat() const { return playBeat.load(); }
    int getVersion() const { return version.load(); }
    int getRecBars() const { return capBars; }
    double getTakeBpm() const { return takeBpm; }
    juce::String getMessage() const { return message; }
    juce::String getText() const { return text; }
    std::shared_ptr<const Rummelo::Result> getResult() const { const juce::SpinLock::ScopedLockType l (lock); return result; }

    /** The big button: start listening, or finish a running recording early. */
    void hear()
    {
        const int st = stage.load();
        if (st == Idle || st == Ready) { message.clear(); progress.store (0.0f); stage.store (Armed); }
        else if (st == Armed) stage.store (haveTake.load() ? Ready : Idle);
        else if (st == Recording) finishNow.store (true);
    }
    void another() { if (haveTake.load()) { ++variation; compute(); } }
    void setText (const juce::String& t) { if (t != text) { text = t; if (haveTake.load()) compute(); } }

    /** A drum loop that starts on the 1, at the tempo of the project. */
    juce::String loadFile (const juce::File& f)
    {
        const int st = stage.load(); if (st == Armed || st == Recording || st == Thinking) return "Finish the recording first.";
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->lengthInSamples < 2000) return "Cannot read " + f.getFileName() + ".";
        const int n = (int) juce::jmin ((juce::int64) (reader->sampleRate * maxSeconds), reader->lengthInSamples);
        juce::AudioBuffer<float> buf (juce::jlimit (1, 2, (int) reader->numChannels), n); reader->read (&buf, 0, n, 0, true, true);
        std::vector<float> mono ((size_t) n); for (int i = 0; i < n; ++i) { float x = 0; for (int ch = 0; ch < buf.getNumChannels(); ++ch) x += buf.getSample (ch, i); mono[(size_t) i] = x / (float) buf.getNumChannels(); }
        const double bpm = hostBpm.load(); const int want = isOn (kBars) ? 8 : 4, have = (int) std::floor (n / reader->sampleRate * bpm / 240.0 + 0.1);
        analyse (mono.data(), n, reader->sampleRate, bpm, juce::jlimit (1, want, juce::jmax (1, have)), 0.0);
        return message;
    }

    juce::File writeMidi (int lane)
    {
        const auto R = getResult(); if (R == nullptr || ! R->valid) return {};
        static const char* names[4] = { "chords", "melody", "808", "all" }; static const char* keys[12] = { "C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B" };
        const std::vector<Harmony::Note>* layers[numLanes] = { &R->chordNotes, &R->melody, &R->bass };
        juce::MidiFile mf; mf.setTicksPerQuarterNote (480); const double ticks = 480.0;
        for (int i = 0; i < numLanes; ++i)
        {
            if (lane != All && lane != i) continue;
            juce::MidiMessageSequence seq;
            if (mf.getNumTracks() == 0) { seq.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / takeBpm)), 0.0); seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0); }
            for (const auto& nt : *layers[i])
            {
                const auto vel = (juce::uint8) juce::jlimit (1, 127, juce::roundToInt (nt.vel * 127.0f));
                seq.addEvent (juce::MidiMessage::noteOn (1, nt.pitch, vel), nt.start * ticks);
                seq.addEvent (juce::MidiMessage::noteOff (1, nt.pitch), (nt.start + nt.length) * ticks - 1.0);
            }
            seq.updateMatchedPairs(); seq.addEvent (juce::MidiMessage::endOfTrack(), R->beats() * ticks); mf.addTrack (seq);
        }
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Mikser Rummelo"); dir.createDirectory();
        const auto file = dir.getChildFile (juce::String ("Rummelo ") + keys[R->centre] + "m " + names[juce::jlimit (0, 3, lane)] + " " + juce::String (++fileCounter) + ".mid");
        file.deleteFile();
        if (auto out = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream())) if (mf.writeTo (*out)) { out->flush(); return file; }
        return {};
    }

    void getStateInformation (juce::MemoryBlock& d) override
    {
        auto state = apvts.copyState(); state.removeChild (state.getChildWithName ("Take"), nullptr);
        juce::ValueTree t ("Take"); t.setProperty ("text", text, nullptr);
        if (haveTake.load())
        {
            juce::String low; for (const auto& s : groove.low) low << juce::String (s.a, 3) << "," << juce::String (s.b, 3) << "," << s.midi << "," << juce::String (s.w, 2) << ";";
            for (int dr = 0; dr < Rummelo::numDrums; ++dr) { juce::String h; for (float v : groove.hit[dr]) h << juce::String::charToString ((juce::juce_wchar) ('a' + juce::jlimit (0, 25, juce::roundToInt (v * 25.0f)))); t.setProperty ("hit" + juce::String (dr), h, nullptr); }
            t.setProperty ("bars", groove.bars, nullptr); t.setProperty ("swing", groove.swing, nullptr); t.setProperty ("hats", groove.hatsPerBeat, nullptr); t.setProperty ("kicks", groove.kicksPerBar, nullptr);
            t.setProperty ("flags", (groove.rolls ? 1 : 0) | (groove.halfTime ? 2 : 0) | (groove.fourOnFloor ? 4 : 0) | (groove.bassHeard ? 8 : 0), nullptr); t.setProperty ("bassNote", groove.bassNote, nullptr);
            t.setProperty ("low", low, nullptr); t.setProperty ("bpm", takeBpm, nullptr); t.setProperty ("origin", origin.load(), nullptr); t.setProperty ("variation", variation, nullptr);
        }
        state.appendChild (t, nullptr);
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
        auto state = juce::ValueTree::fromXml (*xml); const auto t = state.getChildWithName ("Take"); state.removeChild (t, nullptr); apvts.replaceState (state);
        if (! t.isValid()) return;
        text = t["text"].toString(); if (! t.hasProperty ("bars")) return;
        Rummelo::Groove g; g.bars = juce::jlimit (1, 8, (int) t["bars"]);
        for (int dr = 0; dr < Rummelo::numDrums; ++dr) { const auto h = t["hit" + juce::String (dr)].toString(); g.hit[dr].assign ((size_t) (g.bars * 16), 0.0f); for (int i = 0; i < juce::jmin (h.length(), g.bars * 16); ++i) g.hit[dr][(size_t) i] = (float) juce::jlimit (0, 25, (int) h[i] - 'a') / 25.0f; }
        g.swing = (float) (double) t["swing"]; g.hatsPerBeat = (float) (double) t["hats"]; g.kicksPerBar = (float) (double) t["kicks"]; const int flags = (int) t["flags"];
        g.rolls = (flags & 1) != 0; g.halfTime = (flags & 2) != 0; g.fourOnFloor = (flags & 4) != 0; g.bassHeard = (flags & 8) != 0; g.bassNote = (int) t["bassNote"];
        for (const auto& part : juce::StringArray::fromTokens (t["low"].toString(), ";", "")) { const auto v = juce::StringArray::fromTokens (part, ",", ""); if (v.size() == 4) g.low.push_back ({ v[0].getDoubleValue(), v[1].getDoubleValue(), v[2].getIntValue(), v[3].getFloatValue() }); }
        groove = g; takeBpm = juce::jlimit (40.0, 300.0, (double) t["bpm"]); origin.store ((double) t["origin"]); variation = (int) t["variation"];
        if (! groove.empty()) { haveTake.store (true); compute(); if (stage.load() == Idle) stage.store (Ready); }
    }

    juce::AudioProcessorEditor* createEditor() override;

private:
    static constexpr double maxSeconds = 40.0;
    static double wrap (double v, double len) { if (len <= 0.0) return 0.0; v = std::fmod (v, len); return v < 0.0 ? v + len : v; }

    void timerCallback() override
    {
        if (stage.load() == Thinking)
        {
            const double secPerBar = 240.0 / capBpm; const int bars = juce::jlimit (1, capBars, (int) std::floor (capPos / sr / secPerBar + 0.1));
            analyse (cap.data(), capPos, sr, capBpm, bars, capOrigin);
        }
        const int key = (int) value (kMood) * 100 + (int) value (kKey);
        if (key != shownAsk && haveTake.load()) compute();
    }
    /** x: the drums, starting on the 1. */
    void analyse (const float* x, int n, double rate, double bpm, int bars, double originPpq)
    {
        auto g = Rummelo::hearDrums (x, n, rate, bpm, bars);
        if (g.empty())
        {
            message = "I heard no drums. Is the plugin on the mixer track your drums run through, and was the beat playing?";
            stage.store (haveTake.load() ? Ready : Idle); return;
        }
        groove = std::move (g); takeBpm = bpm; origin.store (originPpq); variation = 0; message.clear();
        haveTake.store (true); compute(); stage.store (Ready);
    }
    void compute()
    {
        const int mood = (int) value (kMood), key = (int) value (kKey); shownAsk = mood * 100 + key;
        auto ask = Rummelo::understand (text.toStdString()); ask.variation = variation;
        if (mood > 0) ask.mood = mood - 1;
        if (key > 0) ask.key = key - 1;
        auto p = std::make_shared<Rummelo::Result> (Rummelo::make (groove, ask));
        {
            const juce::SpinLock::ScopedLockType l (lock);
            if (result != nullptr) retired.push_back (result);
            if (retired.size() > 8) retired.erase (retired.begin());
            result = p;
        }
        changed.store (true); version.fetch_add (1);
    }

    struct Voice { bool on = false; int kind = 0, delay = 0, hold = 0; double phase = 0, inc = 0; float amp = 0, env = 0, attack = 0, release = 0, decay = 1, decayRate = 1; };
    void trigger (int kind, const Harmony::Note& nt, int delaySamples, double samplesPerBeat)
    {
        Voice* v = nullptr; for (auto& x : voices) if (! x.on) { v = &x; break; }
        if (v == nullptr) return;
        v->on = true; v->kind = kind; v->delay = delaySamples; v->hold = (int) (nt.length * samplesPerBeat * (kind == 0 ? 0.98 : 1.0)); v->phase = 0.0; v->env = 0.0f;
        v->inc = 440.0 * std::pow (2.0, (nt.pitch - 69) / 12.0) / sr; v->amp = nt.vel * (kind == 0 ? 0.17f : (kind == 1 ? 0.5f : 0.3f));
        v->attack = 1.0f - std::exp (-1.0f / (float) (sr * (kind == 0 ? 0.012 : 0.003))); v->release = 1.0f - std::exp (-1.0f / (float) (sr * (kind == 0 ? 0.06 : 0.03)));
        v->decay = 1.0f; v->decayRate = std::exp (-1.0f / (float) (sr * (kind == 2 ? 0.45 : 0.9)));
    }

    double sr = 48000.0;
    std::atomic<int> stage { Idle }, version { 0 };
    std::atomic<float> progress { 0.0f }, countIn { 0.0f };
    std::atomic<double> hostBpm { 120.0 }, playBeat { -1.0 }, origin { 0.0 };
    std::atomic<bool> playing { false }, finishNow { false }, changed { false }, haveTake { false };

    std::vector<float> cap; int capPos = 0, capTarget = 0, capBars = 4; double capBpm = 120.0, capOrigin = 0.0;       // audio thread writes while Recording, message thread reads while Thinking

    Rummelo::Groove groove; juce::String text, message; int variation = 0, shownAsk = -1, fileCounter = 0; double takeBpm = 120.0;       // message thread
    mutable juce::SpinLock lock;
    std::shared_ptr<const Rummelo::Result> result, audioResult; std::vector<std::shared_ptr<const Rummelo::Result>> retired;

    Voice voices[48]; double lastBeat = -1.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RummeloProcessor)
};

// ============================================================================ editor
using namespace FatboardColours;

/** One voice as a small piano roll. Drag it into the piano roll or onto a channel: it leaves as a MIDI file. */
class RummeloLane : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<juce::File()> makeFile;
    void set (const std::vector<Harmony::Note>& n, double beats, const juce::String& title, const juce::String& side) { notes = n; loopBeats = juce::jmax (1.0, beats); name = title; note = side; repaint(); }
    void setPlayBeat (double b) { if (std::abs (b - playBeat) > 1.0e-3) { playBeat = b; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); const auto accent = FatboardLookAndFeel::accentOf (*this);
        FatboardLookAndFeel::drawInlay (g, r, 10.0f);
        auto in = r.reduced (12.0f, 7.0f); auto top = in.removeFromTop (14.0f);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (10.0f)); g.drawText (name.toUpperCase(), top, juce::Justification::centredLeft, false);
        g.setColour (dim); g.setFont (FatboardLookAndFeel::body (10.5f)); g.drawText (notes.empty() ? juce::String() : note, top, juce::Justification::centredRight, false);
        in.removeFromTop (3.0f);
        const int bars = juce::jmax (1, (int) (loopBeats / 4.0));
        for (int b = 0; b <= bars; ++b) { g.setColour (line); g.fillRect (juce::Rectangle<float> (in.getX() + in.getWidth() * (float) b / (float) bars, in.getY(), 1.0f, in.getHeight())); }
        if (notes.empty()) return;
        int lo = 127, hi = 0; for (const auto& n : notes) { lo = juce::jmin (lo, n.pitch); hi = juce::jmax (hi, n.pitch); }
        const float span = (float) juce::jmax (7, hi - lo + 1), h = juce::jlimit (2.5f, 8.0f, in.getHeight() / span);
        for (const auto& n : notes)
        {
            const float x = in.getX() + (float) (n.start / loopBeats) * in.getWidth(), w = juce::jmax (2.5f, (float) (n.length / loopBeats) * in.getWidth() - 1.0f);
            const float y = in.getBottom() - ((float) (n.pitch - lo) + 1.0f) / span * in.getHeight();
            const bool on = playBeat >= n.start && playBeat < n.start + n.length;
            g.setColour (on ? bone : accent.withAlpha (0.5f + 0.5f * n.vel)); g.fillRoundedRectangle (juce::Rectangle<float> (x, y, w, h), 1.5f);
        }
        if (playBeat >= 0.0) { g.setColour (bone.withAlpha (0.7f)); g.fillRect (juce::Rectangle<float> (in.getX() + (float) (playBeat / loopBeats) * in.getWidth(), in.getY(), 1.5f, in.getHeight())); }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragStarted || notes.empty() || ! makeFile || e.getDistanceFromDragStart() < 8) return;
        dragStarted = true; const auto f = makeFile();
        if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void mouseUp (const juce::MouseEvent&) override { dragStarted = false; }
private:
    std::vector<Harmony::Note> notes; double loopBeats = 16, playBeat = -1; juce::String name, note; bool dragStarted = false;
};

/** What it heard: kick, snare and hats on the sixteenth grid, and above them the chords where they start (a chord that
    comes early with the kick is drawn early). */
class DrumView : public juce::Component
{
public:
    void set (std::shared_ptr<const Rummelo::Result> r) { R = std::move (r); repaint(); }
    void setPlayBeat (double b) { if (std::abs (b - playBeat) > 1.0e-3) { playBeat = b; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); const auto accent = FatboardLookAndFeel::accentOf (*this);
        FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        if (R == nullptr || ! R->valid) { g.setColour (grey); g.setFont (FatboardLookAndFeel::body (13.0f)); g.drawText ("What I hear in your drums shows up here.", r, juce::Justification::centred, false); return; }
        auto in = r.reduced (12.0f, 8.0f); auto names = in.removeFromLeft (46.0f); auto chordRow = in.removeFromTop (30.0f); names.removeFromTop (30.0f);
        const auto& gr = R->groove; const int steps = gr.steps(); const float sw = in.getWidth() / (float) steps, rh = in.getHeight() / 3.0f;
        static const char* rows[3] = { "HATS", "SNARE", "KICK" }; static const int order[3] = { Rummelo::Hat, Rummelo::Snare, Rummelo::Kick };
        for (int b = 0; b <= gr.bars; ++b) { g.setColour (b % 4 == 0 ? grey.withAlpha (0.5f) : line); g.fillRect (juce::Rectangle<float> (in.getX() + sw * 16.0f * (float) b, chordRow.getY() + 4.0f, 1.0f, chordRow.getHeight() + in.getHeight() - 4.0f)); }
        for (int row = 0; row < 3; ++row)
        {
            const float y = in.getY() + rh * (float) row;
            g.setColour (dim); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText (rows[row], juce::Rectangle<float> (names.getX(), y, names.getWidth(), rh), juce::Justification::centredLeft, false);
            for (int s = 0; s < steps; ++s)
            {
                const float v = gr.at (order[row], s), cx = in.getX() + sw * ((float) s + 0.5f), cy = y + rh * 0.5f;
                if (v <= 0.0f) { if (s % 4 == 0) { g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillEllipse (cx - 1.0f, cy - 1.0f, 2.0f, 2.0f); } continue; }
                const float d = juce::jmin (sw * 0.82f, rh * 0.7f) * (0.55f + 0.45f * v); const bool on = playBeat >= s * 0.25 && playBeat < (s + 1) * 0.25;
                g.setColour (on ? bone : (row == 2 ? accent : (row == 1 ? bone.withAlpha (0.75f) : grey)).withAlpha (0.45f + 0.55f * v));
                if (row == 0) g.fillRect (juce::Rectangle<float> (cx - d * 0.18f, cy - d * 0.5f, d * 0.36f, d)); else g.fillEllipse (cx - d * 0.5f, cy - d * 0.5f, d, d);
            }
        }
        for (size_t i = 0; i < R->chords.size(); ++i)
        {
            const auto& c = R->chords[i]; const float x = in.getX() + (float) (c.start * 4.0) * sw, w = (float) (c.length * 4.0) * sw;
            auto cell = juce::Rectangle<float> (x + 2.0f, chordRow.getY(), w - 4.0f, chordRow.getHeight() - 5.0f); const bool on = playBeat >= c.start && playBeat < c.start + c.length;
            g.setColour (on ? accent.withAlpha (0.35f) : juce::Colours::white.withAlpha (c.pushed ? 0.11f : 0.06f)); g.fillRoundedRectangle (cell, 5.0f);
            g.setColour (bone); g.setFont (FatboardLookAndFeel::display (c.name.size() > 7 || R->bars > 4 ? 12.0f : 15.0f)); g.drawText (juce::String (c.name), cell.reduced (5.0f, 0.0f), juce::Justification::centredLeft, false);
        }
        if (playBeat >= 0.0) { g.setColour (bone.withAlpha (0.6f)); g.fillRect (juce::Rectangle<float> (in.getX() + (float) (playBeat * 4.0) * sw, chordRow.getY(), 1.5f, chordRow.getHeight() + in.getHeight())); }
    }
private:
    std::shared_ptr<const Rummelo::Result> R; double playBeat = -1;
};

class RummeloEditor : public FatboardEditorBase, public juce::FileDragAndDropTarget
{
public:
    explicit RummeloEditor (RummeloProcessor& p)
        : FatboardEditorBase (p, FatboardColours::amber, "Rummelo", "DRUMS IN.", "MUSIC OUT.",
                              "Drag a lane into the piano roll. Mood and Key on Auto: Rummelo decides from your drums."),
          proc (p), mood (addPills (RummeloProcessor::kMood, "Mood")), key (addPills (RummeloProcessor::kKey, "Key")), bars (addPills (RummeloProcessor::kBars, "How long I listen")),
          level (addKnob (RummeloProcessor::kLevel, "Level")),
          listen (addToggle (RummeloProcessor::kListen, "Listen", "Plays chords, 808 and melody with a simple built-in sound, in time with the song. Turn it off once the MIDI is on your own instruments."))
    {
        for (auto* c : std::initializer_list<juce::Component*> { &hearButton, &anotherButton, &words, &view, &dragAll }) addAndMakeVisible (c);
        static const char* names[RummeloProcessor::numLanes] = { "Chords", "Melody", "808" };
        for (int i = 0; i < RummeloProcessor::numLanes; ++i) { addAndMakeVisible (lanes[i]); lanes[i].makeFile = [this, i] { return proc.writeMidi (i); }; lanes[i].setTooltip (juce::String ("Drag into the piano roll: ") + names[i]); }
        hearButton.onClick = [this] { proc.hear(); };
        hearButton.setTooltip ("Song running: starts on the next bar line. Song stopped: starts with the first hit. Click again to finish early.");
        anotherButton.onClick = [this] { proc.another(); }; anotherButton.setTooltip ("The same drums, another idea. The first idea always comes back for the same drums.");
        words.setMultiLine (false); words.setTextToShowWhenEmpty ("Describe it if you like: dark, wide, simple, tension at the end, F# minor", grey);
        words.setFont (FatboardLookAndFeel::body (13.5f)); words.setIndents (12, 0); words.setJustification (juce::Justification::centredLeft);
        words.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff17181b)); words.setColour (juce::TextEditor::textColourId, bone); words.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        words.setColour (juce::TextEditor::focusedOutlineColourId, FatboardColours::amber.withAlpha (0.8f)); words.setColour (juce::CaretComponent::caretColourId, bone); words.setColour (juce::TextEditor::highlightColourId, FatboardColours::amber.withAlpha (0.35f));
        words.setText (proc.getText(), false);
        words.onTextChange = [this] { proc.setText (words.getText()); }; words.onReturnKey = [this] { proc.setText (words.getText()); words.giveAwayKeyboardFocus(); };
        dragAll.setTooltip ("Drag from here: all three lanes in one MIDI file"); dragAll.addMouseListener (this, false);
        start (780, 900);
        tick();
    }
    ~RummeloEditor() override { dragAll.removeMouseListener (this); }

    void layout (juce::Rectangle<int> r) override
    {
        mood.setBounds (r.removeFromTop (62)); r.removeFromTop (6); key.setBounds (r.removeFromTop (62)); r.removeFromTop (8);
        auto row = r.removeFromTop (58); bars.setBounds (row.removeFromRight (200)); row.removeFromRight (12);
        auto buttons = row.withTrimmedTop (14); hearButton.setBounds (buttons.removeFromLeft (buttons.getWidth() * 3 / 5)); buttons.removeFromLeft (8); anotherButton.setBounds (buttons);
        r.removeFromTop (8); words.setBounds (r.removeFromTop (36));
        r.removeFromTop (8); view.setBounds (r.removeFromTop (132));
        r.removeFromTop (4); story = r.removeFromTop (34).reduced (6, 0);
        r.removeFromTop (4);
        auto bottom = r.removeFromBottom (92);
        const int gap = 6, h = (r.getHeight() - gap * (RummeloProcessor::numLanes - 1)) / RummeloProcessor::numLanes;
        for (int i = 0; i < RummeloProcessor::numLanes; ++i) { lanes[i].setBounds (r.removeFromTop (h)); r.removeFromTop (gap); }
        bottom.removeFromTop (8);
        level.setBounds (bottom.removeFromRight (96).withSizeKeepingCentre (84, 84)); bottom.removeFromRight (10);
        auto b2 = bottom.removeFromLeft (300).withSizeKeepingCentre (300, 42);
        listen.setBounds (b2.removeFromLeft (146)); b2.removeFromLeft (8); dragAll.setBounds (b2);
        notice = bottom.reduced (12, 6);
    }
    void paintContent (juce::Graphics& g, juce::Rectangle<int>) override
    {
        g.setColour (ink); g.setFont (FatboardLookAndFeel::body (12.5f)); g.drawFittedText (storyText, story, juce::Justification::centredLeft, 2);
        g.setColour (inkSoft); g.setFont (FatboardLookAndFeel::body (12.0f)); g.drawFittedText (noticeText, notice, juce::Justification::centredLeft, 4);
    }
    void tick() override
    {
        const int st = proc.getStage(); juce::String text;
        switch (st)
        {
            case RummeloProcessor::Armed:     text = proc.getCountIn() < 0.0f ? juce::String ("Waiting for the first hit") : "Starts in " + juce::String (juce::jmax (0.0f, proc.getCountIn()), 1) + " beats"; break;
            case RummeloProcessor::Recording: text = "Listening  bar " + juce::String (juce::jmin (proc.getRecBars(), 1 + (int) (proc.getProgress() * (float) proc.getRecBars()))) + " / " + juce::String (proc.getRecBars()); break;
            case RummeloProcessor::Thinking:  text = "Thinking"; break;
            case RummeloProcessor::Ready:     text = "Hear my drums again"; break;
            default:                          text = "Hear my drums"; break;
        }
        if (text != hearButton.getButtonText()) hearButton.setButtonText (text);
        hearButton.setToggleState (st == RummeloProcessor::Armed || st == RummeloProcessor::Recording, juce::dontSendNotification);
        const auto R = proc.getResult(); anotherButton.setEnabled (R != nullptr && R->valid);

        if (proc.getVersion() != shown)
        {
            shown = proc.getVersion(); view.set (R);
            if (R != nullptr && R->valid)
            {
                lanes[0].set (R->chordNotes, R->beats(), "Chords", R->stabs ? "hits with your kick" : "held");
                lanes[1].set (R->melody, R->beats(), "Melody", "in the gaps your drums leave");
                lanes[2].set (R->bass, R->beats(), "808", "on every kick");
            }
        }
        const double beat = proc.getPlayBeat(); for (auto& l : lanes) l.setPlayBeat (beat); view.setPlayBeat (beat);

        juce::String n = proc.getMessage(), s = R != nullptr && R->valid ? juce::String (R->story) : juce::String();
        if (n.isEmpty())
        {
            if (st == RummeloProcessor::Armed) n = proc.isPlaying() ? "Get ready. I start listening on the next bar line." : "The song is stopped: I start with the first hit and take it as the 1. For exact timing press play first.";
            else if (st == RummeloProcessor::Recording) n = "Let the drums run. Click the button again to finish early.";
            else if (R != nullptr && R->valid) n = juce::String (R->bars) + " bars at " + juce::String (proc.getTakeBpm(), 1) + " bpm." + (proc.isPlaying() ? "" : "\nPress play to hear it with your drums.");
            else n = "Put me on the mixer track your drums run through. Press play and hit the button. Or drop a drum loop here.";
        }
        if (n != noticeText || s != storyText) { noticeText = n; storyText = s; repaint(); }
        setStatus (R != nullptr && R->valid ? juce::String (Harmony::noteNames[R->centre]) + " Minor, " + Rummelo::moodNames[R->mood] + "\n" + juce::String (R->bars) + " bars, " + juce::String (proc.getTakeBpm(), 1) + " BPM" : juce::String (proc.getBpm(), 1) + " BPM", st == RummeloProcessor::Recording);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.eventComponent != &dragAll || allDragStarted || e.getDistanceFromDragStart() < 8) return;
        allDragStarted = true; const auto f = proc.writeMidi (RummeloProcessor::All);
        if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void mouseUp (const juce::MouseEvent&) override { allDragStarted = false; }
    bool isInterestedInFileDrag (const juce::StringArray& files) override { for (const auto& f : files) if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) return true; return false; }
    void filesDropped (const juce::StringArray& files, int, int) override { for (const auto& f : files) if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) { proc.loadFile (juce::File (f)); return; } }

private:
    RummeloProcessor& proc; PillGroup& mood; PillGroup& key; PillGroup& bars; BigKnob& level; juce::TextButton& listen;
    juce::TextButton hearButton { "Hear my drums" }, anotherButton { "Another idea" }, dragAll { "Drag all" };
    juce::TextEditor words; DrumView view; RummeloLane lanes[RummeloProcessor::numLanes];
    juce::Rectangle<int> notice, story; juce::String noticeText, storyText; int shown = -1; bool allDragStarted = false;
};

juce::AudioProcessorEditor* RummeloProcessor::createEditor() { return new RummeloEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new RummeloProcessor(); }

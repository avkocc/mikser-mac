// Harmony – sing an idea into the mic, get chords, an 808 line and harmony voices that fit, as MIDI. Brain: HarmonyBrain.h.
//
// It sits on the mixer track of the microphone. "Sing" waits for the next bar line of the running song, records 4 or 8 bars,
// works out the key and a chord for every bar, and shows them. Every lane can be dragged into the piano roll.
// With the song stopped it starts with the first sound instead (the first note is then taken as the 1).
#include "FatboardKit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <memory>
#include "HarmonyBrain.h"

class HarmonyProcessor : public FatboardProcessorBase, private juce::Timer
{
public:
    enum Stage { Idle = 0, Armed, Recording, Thinking, Ready };
    enum Lane { Chords = 0, Voices, Melody, Bass, numLanes, All = numLanes };
    static constexpr const char* kStyle = "style"; static constexpr const char* kBars = "bars"; static constexpr const char* kListen = "listen"; static constexpr const char* kLevel = "level";

    HarmonyProcessor() : FatboardProcessorBase ("Harmony", makeLayout())
    {
        startTimerHz (20);
        // dev hook: HARMONY_FILE=/path/to/take.wav (and HARMONY_BPM) loads a take right away (screenshots, tests)
        const auto f = juce::SystemStats::getEnvironmentVariable ("HARMONY_FILE", {});
        if (f.isNotEmpty()) { const auto b = juce::SystemStats::getEnvironmentVariable ("HARMONY_BPM", "0").getDoubleValue(); if (b > 0) hostBpm.store (b); loadFile (juce::File (f)); }
    }
    ~HarmonyProcessor() override { stopTimer(); }
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kStyle, "Style", { "Dark", "Emotional", "Simple" }, 0);
        addChoice (l, kBars, "Length", { "4 bars", "8 bars" }, 1);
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
        const double bps = tempo / 60.0 / sr;                         // beats per sample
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
            if (capPos >= capTarget || finishNow.exchange (false)) stage.store (capPos > (int) (2.0 / bps) ? Thinking : (haveTake.load() ? Ready : Idle));
        }

        // ---- the little built-in sound: chords and 808 in time with the song
        if (changed.exchange (false)) { const juce::SpinLock::ScopedTryLockType l (lock); if (l.isLocked()) audioResult = result; else changed.store (true); }
        const auto* R = audioResult.get(); const bool sound = isOn (kListen) && isOn (kActive) && play && st == Ready && R != nullptr && R->valid;
        if (! sound) { for (auto& v : voices) if (v.on) v.hold = juce::jmin (v.hold, 0); lastBeat = -1.0; playBeat.store (st == Ready && play && R != nullptr && R->valid ? wrap (ppq - origin.load(), R->beats()) : -1.0); }
        else
        {
            const double loop = R->beats(), beat = wrap (ppq - origin.load(), loop), next = beat + n * bps; playBeat.store (beat);
            if (lastBeat < 0.0 || std::abs (beat - lastBeat) > 0.05) for (auto& v : voices) if (v.on) v.hold = juce::jmin (v.hold, 0);      // the song jumped
            auto fire = [&] (const std::vector<Harmony::Note>& notes, int kind)
            {
                for (const auto& nt : notes)
                {
                    double at = nt.start - beat; if (at < 0.0) at += loop;
                    if (at >= 0.0 && at < n * bps) trigger (kind, nt, (int) (at / bps), 1.0 / bps);
                }
            };
            fire (R->chordNotes, 0); fire (R->bass, 1);
            lastBeat = wrap (next, loop);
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
                const float ph = (float) (v.phase * juce::MathConstants<double>::twoPi);
                float s;
                if (v.kind == 0) s = 0.5f * std::sin (ph) + 0.16f * std::sin (2.0f * ph) + 0.07f * std::sin (3.0f * ph);
                else { v.decay *= v.decayRate; s = std::tanh (2.4f * std::sin (ph)) * v.decay; }
                s *= v.env * v.amp * level;
                for (int ch = 0; ch < chans; ++ch) b.getWritePointer (ch)[i] += s;
            }
        }
    }

    // ---- UI (message thread)
    int getStage() const { return stage.load(); }
    float getProgress() const { return progress.load(); }
    float getCountIn() const { return countIn.load(); }                // beats until the recording starts, < 0: waiting for the first sound
    bool isPlaying() const { return playing.load(); }
    double getBpm() const { return hostBpm.load(); }
    double getPlayBeat() const { return playBeat.load(); }
    int getVersion() const { return version.load(); }
    int getRecBars() const { return capBars; }
    juce::String getMessage() const { return message; }
    std::shared_ptr<const Harmony::Result> getResult() const { const juce::SpinLock::ScopedLockType l (lock); return result; }

    /** The Sing button: start listening, or finish a running recording early. */
    void sing()
    {
        const int st = stage.load();
        if (st == Idle || st == Ready) { message.clear(); progress.store (0.0f); stage.store (Armed); }
        else if (st == Armed) stage.store (haveTake.load() ? Ready : Idle);
        else if (st == Recording) finishNow.store (true);
    }
    void setScale (int index) { if (index != scalePick) { scalePick = index; picks.clear(); compute(); } }
    int getScale() const { return scalePick; }
    /** Another chord for this slot: the next one that fits. reset: let Harmony decide again. */
    void nextChord (int slot, bool reset)
    {
        const auto R = getResult(); if (R == nullptr || slot < 0 || slot >= (int) R->chords.size()) return;
        picks.resize (R->chords.size(), -1);
        if (reset) picks[(size_t) slot] = -1;
        else
        {
            const auto& c = R->chords[(size_t) slot]; if (c.alternatives.empty()) return;
            const int now = c.deg * Harmony::numVar + c.var; int idx = -1; for (int i = 0; i < (int) c.alternatives.size(); ++i) if (c.alternatives[(size_t) i] == now) idx = i;
            picks[(size_t) slot] = c.alternatives[(size_t) ((idx + 1) % (int) c.alternatives.size())];
        }
        compute();
    }
    bool isPicked (int slot) const { return slot >= 0 && slot < (int) picks.size() && picks[(size_t) slot] >= 0; }

    /** A recording that starts on the 1, at the tempo of the project. */
    juce::String loadFile (const juce::File& f)
    {
        const int st = stage.load(); if (st == Armed || st == Recording || st == Thinking) return "Finish the recording first.";
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
        if (reader == nullptr || reader->lengthInSamples < 2000) return "Cannot read " + f.getFileName() + ".";
        const int n = (int) juce::jmin ((juce::int64) (reader->sampleRate * maxSeconds), reader->lengthInSamples);
        juce::AudioBuffer<float> buf (juce::jlimit (1, 2, (int) reader->numChannels), n); reader->read (&buf, 0, n, 0, true, true);
        std::vector<float> mono ((size_t) n); for (int i = 0; i < n; ++i) { float x = 0; for (int ch = 0; ch < buf.getNumChannels(); ++ch) x += buf.getSample (ch, i); mono[(size_t) i] = x / (float) buf.getNumChannels(); }
        const double bpm = hostBpm.load(); const int want = isOn (kBars) ? 8 : 4, have = (int) std::ceil (n / reader->sampleRate * bpm / 240.0 - 0.1);
        analyse (mono.data(), n, reader->sampleRate, bpm, juce::jlimit (1, want, have), 0.0);
        return message;
    }

    juce::File writeMidi (int lane)
    {
        const auto R = getResult(); if (R == nullptr || ! R->valid) return {};
        static const char* names[5] = { "chords", "harmony", "melody", "808", "all" }; static const char* keys[12] = { "C", "Cs", "D", "Ds", "E", "F", "Fs", "G", "Gs", "A", "As", "B" };
        const std::vector<Harmony::Note>* layers[4] = { &R->chordNotes, &R->harmony, &R->melody, &R->bass };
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
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Mikser Harmony"); dir.createDirectory();
        const auto file = dir.getChildFile (juce::String ("Harmony ") + keys[R->centre] + "m " + names[juce::jlimit (0, 4, lane)] + " " + juce::String (++fileCounter) + ".mid");
        file.deleteFile();
        if (auto out = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream())) if (mf.writeTo (*out)) { out->flush(); return file; }
        return {};
    }

    void getStateInformation (juce::MemoryBlock& d) override
    {
        auto state = apvts.copyState(); state.removeChild (state.getChildWithName ("Take"), nullptr);
        if (! sung.empty())
        {
            juce::ValueTree t ("Take"); juce::String notes, pk;
            for (const auto& s : sung) notes << juce::String (s.a, 4) << "," << juce::String (s.b, 4) << "," << s.midi << "," << juce::String (s.w, 3) << ";";
            for (int p : picks) pk << p << ",";
            t.setProperty ("notes", notes, nullptr); t.setProperty ("picks", pk, nullptr); t.setProperty ("bpm", takeBpm, nullptr); t.setProperty ("bars", takeBars, nullptr);
            t.setProperty ("origin", origin.load(), nullptr); t.setProperty ("scale", scalePick, nullptr); t.setProperty ("tune", tune, nullptr);
            state.appendChild (t, nullptr);
        }
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
        auto state = juce::ValueTree::fromXml (*xml); const auto t = state.getChildWithName ("Take"); state.removeChild (t, nullptr); apvts.replaceState (state);
        if (! t.isValid()) return;
        sung.clear(); picks.clear();
        for (const auto& part : juce::StringArray::fromTokens (t["notes"].toString(), ";", "")) { const auto v = juce::StringArray::fromTokens (part, ",", ""); if (v.size() == 4) sung.push_back ({ v[0].getDoubleValue(), v[1].getDoubleValue(), v[2].getIntValue(), v[3].getFloatValue() }); }
        for (const auto& part : juce::StringArray::fromTokens (t["picks"].toString(), ",", "")) if (part.isNotEmpty()) picks.push_back (part.getIntValue());
        takeBpm = juce::jlimit (40.0, 300.0, (double) t["bpm"]); takeBars = juce::jlimit (1, 8, (int) t["bars"]); origin.store ((double) t["origin"]); scalePick = (int) t["scale"]; tune = (float) (double) t["tune"];
        if (! sung.empty()) { haveTake.store (true); compute(); if (stage.load() == Idle) stage.store (Ready); }
    }
    float getTune() const { return tune; }
    double getTakeBpm() const { return takeBpm; }

    juce::AudioProcessorEditor* createEditor() override;

private:
    static constexpr double maxSeconds = 40.0;
    static double wrap (double v, double len) { if (len <= 0.0) return 0.0; v = std::fmod (v, len); return v < 0.0 ? v + len : v; }

    void timerCallback() override
    {
        if (stage.load() == Thinking)
        {
            const double secPerBar = 240.0 / capBpm; const int bars = juce::jlimit (1, capBars, (int) std::ceil (capPos / sr / secPerBar - 0.1));
            analyse (cap.data(), capPos, sr, capBpm, bars, capOrigin);
        }
        const int style = (int) value (kStyle);
        if (style != shownStyle && haveTake.load()) { picks.clear(); compute(); }
    }
    /** x: the recording, starting on the 1. */
    void analyse (const float* x, int n, double rate, double bpm, int bars, double originPpq)
    {
        float t = 0; auto notes = Harmony::toBeats (Harmony::toNotes (Harmony::trackPitch (x, n, rate), &t), bpm);
        double total = 0; for (const auto& s : notes) total += s.b - s.a;
        if (notes.empty() || total < 1.0)
        {
            message = "I heard no singing. Is the plugin on the mixer track of your mic, and is the mic coming through?";
            stage.store (haveTake.load() ? Ready : Idle); return;
        }
        sung = std::move (notes); tune = t; takeBpm = bpm; takeBars = bars; origin.store (originPpq); scalePick = 0; picks.clear(); message.clear();
        haveTake.store (true); compute(); stage.store (Ready);
    }
    void compute()
    {
        shownStyle = (int) value (kStyle);
        auto p = std::make_shared<Harmony::Result> (Harmony::think (sung, takeBars, shownStyle, scalePick, picks)); p->tuneCents = tune;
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
        v->inc = 440.0 * std::pow (2.0, (nt.pitch - 69) / 12.0) / sr; v->amp = nt.vel * (kind == 0 ? 0.22f : 0.5f);
        v->attack = 1.0f - std::exp (-1.0f / (float) (sr * (kind == 0 ? 0.03 : 0.003))); v->release = 1.0f - std::exp (-1.0f / (float) (sr * (kind == 0 ? 0.06 : 0.02)));
        v->decay = 1.0f; v->decayRate = std::exp (-1.0f / (float) (sr * 0.9));
    }

    double sr = 48000.0;
    std::atomic<int> stage { Idle }, version { 0 };
    std::atomic<float> progress { 0.0f }, countIn { 0.0f };
    std::atomic<double> hostBpm { 120.0 }, playBeat { -1.0 }, origin { 0.0 };
    std::atomic<bool> playing { false }, finishNow { false }, changed { false }, haveTake { false };

    // the recording (audio thread writes while Recording, message thread reads while Thinking)
    std::vector<float> cap; int capPos = 0, capTarget = 0, capBars = 8; double capBpm = 120.0, capOrigin = 0.0;

    // the take and what was made of it (message thread)
    std::vector<Harmony::Sung> sung; std::vector<int> picks; int takeBars = 8, scalePick = 0, shownStyle = -1, fileCounter = 0; double takeBpm = 120.0; float tune = 0.0f; juce::String message;
    mutable juce::SpinLock lock;
    std::shared_ptr<const Harmony::Result> result, audioResult; std::vector<std::shared_ptr<const Harmony::Result>> retired;

    Voice voices[32]; double lastBeat = -1.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonyProcessor)
};

// ============================================================================ editor
using namespace FatboardColours;

/** One voice as a small piano roll. Drag it into the piano roll or onto a channel: it leaves as a MIDI file. */
class HarmonyLane : public juce::Component, public juce::SettableTooltipClient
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

/** The chord of every bar: its name, what you sing against it, how well it covers the voice. Click: the next chord that fits. */
class ChordStrip : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int slot, bool reset)> onClick; std::function<bool (int)> isPicked;
    void set (std::vector<Harmony::Chord> c, int totalBars) { chords = std::move (c); bars = juce::jmax (1, totalBars); repaint(); }
    void setPlayBeat (double b) { const int s = b < 0 ? -1 : slotAt (b / 4.0); if (s != playing) { playing = s; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); const auto accent = FatboardLookAndFeel::accentOf (*this);
        FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        if (chords.empty()) { g.setColour (grey); g.setFont (FatboardLookAndFeel::body (13.0f)); g.drawText ("Your chords show up here, one for every bar.", r, juce::Justification::centred, false); return; }
        auto in = r.reduced (8.0f, 8.0f);
        for (int i = 0; i < (int) chords.size(); ++i)
        {
            const auto& c = chords[(size_t) i]; auto cell = cellOf (in, i).reduced (3.0f, 0.0f);
            g.setColour (i == playing ? accent.withAlpha (0.28f) : juce::Colours::white.withAlpha (i == hover ? 0.09f : 0.045f)); g.fillRoundedRectangle (cell, 7.0f);
            auto t = cell.reduced (8.0f, 6.0f);
            g.setColour (dim); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText (c.bars > 1 ? "BAR " + juce::String (c.bar + 1) + "-" + juce::String (c.bar + c.bars) : "BAR " + juce::String (c.bar + 1), t.removeFromTop (11.0f), juce::Justification::centredLeft, false);
            if (isPicked && isPicked (i)) { g.setColour (accent); g.fillEllipse (cell.getRight() - 13.0f, cell.getY() + 7.0f, 6.0f, 6.0f); }
            auto bar = t.removeFromBottom (4.0f); t.removeFromBottom (4.0f); auto sub = t.removeFromBottom (13.0f);
            g.setColour (bone); g.setFont (FatboardLookAndFeel::display (c.name.size() > 5 ? 17.0f : 22.0f)); g.drawText (juce::String (c.name), t, juce::Justification::centredLeft, false);
            const juce::String s = c.sung ? "you: " + sungNames (c) : juce::String ("no voice");
            g.setColour (grey); g.setFont (FatboardLookAndFeel::body (10.5f)); g.drawText (s, sub, juce::Justification::centredLeft, false);
            g.setColour (juce::Colours::white.withAlpha (0.08f)); g.fillRoundedRectangle (bar, 2.0f);
            if (c.sung) { g.setColour (c.friction > 0.25f ? red : accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * juce::jlimit (0.04f, 1.0f, c.cover)), 2.0f); }
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { const int s = slotUnder (e.position); if (s != hover) { hover = s; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { if (hover != -1) { hover = -1; repaint(); } }
    void mouseUp (const juce::MouseEvent& e) override { const int s = slotUnder (e.position); if (s >= 0 && onClick) onClick (s, e.mods.isPopupMenu()); }
private:
    static juce::String sungNames (const Harmony::Chord& c)
    {
        int idx[12]; std::iota (idx, idx + 12, 0); std::sort (idx, idx + 12, [&c] (int a, int b) { return c.h[(size_t) a] > c.h[(size_t) b]; });
        float sum = 0; for (float v : c.h) sum += v;
        juce::String s; for (int k = 0; k < 3; ++k) if (sum > 0 && c.h[(size_t) idx[k]] / sum > 0.15f) s << (k ? " " : "") << Harmony::noteNames[idx[k]];
        return s;
    }
    juce::Rectangle<float> cellOf (juce::Rectangle<float> in, int i) const { const auto& c = chords[(size_t) i]; const float w = in.getWidth() / (float) bars; return { in.getX() + w * (float) c.bar, in.getY(), w * (float) c.bars, in.getHeight() }; }
    int slotUnder (juce::Point<float> p) const { auto in = getLocalBounds().toFloat().reduced (8.0f, 8.0f); for (int i = 0; i < (int) chords.size(); ++i) if (cellOf (in, i).contains (p)) return i; return -1; }
    int slotAt (double bar) const { for (int i = 0; i < (int) chords.size(); ++i) if (bar >= chords[(size_t) i].bar && bar < chords[(size_t) i].bar + chords[(size_t) i].bars) return i; return -1; }
    std::vector<Harmony::Chord> chords; int bars = 8, playing = -1, hover = -1;
};

/** The key it heard, how sure it is, and the other keys that hold the same notes. Click one to hear the idea in that key. */
class KeyPanel : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (int)> onPick;
    void set (const Harmony::Result* R)
    {
        chips.clear(); title = "No take yet"; sub = "Sing something and the key shows up here.";
        if (R != nullptr && R->valid)
        {
            const auto& k = R->key; const auto& now = k.scales[(size_t) R->scaleIndex];
            title = juce::String (Harmony::noteNames[now.minorTonic()]) + " Minor";
            sub = juce::String ("same notes as ") + Harmony::noteNames[now.majorTonic] + " Major   " + juce::String (juce::roundToInt (now.p * 100.0f)) + " % sure" + (k.enough ? "" : "   (little singing: a guess)");
            for (int i = 0; i < (int) k.scales.size() && chips.size() < 3; ++i)
            {
                if (i == R->scaleIndex) continue;
                const auto& s = k.scales[(size_t) i];
                const bool listed = std::find (k.fits.begin(), k.fits.end(), s.majorTonic) != k.fits.end();
                if (listed || i < 2) chips.push_back ({ juce::String (Harmony::noteNames[s.minorTonic()]) + "m", i, {} });
            }
        }
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); const auto accent = FatboardLookAndFeel::accentOf (*this);
        FatboardLookAndFeel::drawInlay (g, r, 12.0f); auto in = r.reduced (16.0f, 9.0f);
        auto right = in.removeFromRight (juce::jmin (190.0f, in.getWidth() * 0.42f));
        g.setColour (bone); g.setFont (FatboardLookAndFeel::display (24.0f)); g.drawText (title, in.removeFromTop (in.getHeight() * 0.6f), juce::Justification::centredLeft, false);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::body (11.0f)); g.drawText (sub, in, juce::Justification::centredLeft, false);
        if (chips.empty()) return;
        g.setColour (dim); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText ("ALSO FITS", right.removeFromTop (13.0f), juce::Justification::centredLeft, false);
        right.removeFromTop (3.0f); const float w = (right.getWidth() - 6.0f * 2.0f) / 3.0f;
        for (size_t i = 0; i < chips.size(); ++i)
        {
            auto c = juce::Rectangle<float> (right.getX() + (float) i * (w + 6.0f), right.getY(), w, juce::jmin (26.0f, right.getHeight())); chips[i].area = c;
            g.setColour (juce::Colours::white.withAlpha ((int) i == hover ? 0.16f : 0.08f)); g.fillRoundedRectangle (c, 13.0f);
            g.setColour ((int) i == hover ? accent : bone); g.setFont (FatboardLookAndFeel::bodyBold (12.0f)); g.drawText (chips[i].text, c, juce::Justification::centred, false);
        }
    }
    void mouseMove (const juce::MouseEvent& e) override { int h = -1; for (size_t i = 0; i < chips.size(); ++i) if (chips[i].area.contains (e.position)) h = (int) i; if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { if (hover != -1) { hover = -1; repaint(); } }
    void mouseUp (const juce::MouseEvent& e) override { for (const auto& c : chips) if (c.area.contains (e.position) && onPick) { onPick (c.index); return; } }
private:
    struct Chip { juce::String text; int index; juce::Rectangle<float> area; };
    std::vector<Chip> chips; juce::String title, sub; int hover = -1;
};

class HarmonyEditor : public FatboardEditorBase, public juce::FileDragAndDropTarget
{
public:
    explicit HarmonyEditor (HarmonyProcessor& p)
        : FatboardEditorBase (p, FatboardColours::ice, "Harmony", "SING IT.", "GET THE CHORDS.",
                              "Drag a lane into the piano roll. Click a chord: the next one that fits. Right-click: let Harmony decide again."),
          proc (p), style (addPills (HarmonyProcessor::kStyle, "Style")), bars (addPills (HarmonyProcessor::kBars, "How long you sing")),
          level (addKnob (HarmonyProcessor::kLevel, "Level")),
          listen (addToggle (HarmonyProcessor::kListen, "Listen", "Plays chords and 808 with a simple built-in sound, in time with the song. Turn it off once the MIDI is on your own instruments."))
    {
        for (auto* c : std::initializer_list<juce::Component*> { &singButton, &keyPanel, &strip, &dragAll }) addAndMakeVisible (c);
        static const char* names[HarmonyProcessor::numLanes] = { "Chords", "Harmony voices", "Your melody, cleaned", "808" };
        for (int i = 0; i < HarmonyProcessor::numLanes; ++i) { addAndMakeVisible (lanes[i]); lanes[i].makeFile = [this, i] { return proc.writeMidi (i); }; lanes[i].setTooltip (juce::String ("Drag into the piano roll: ") + names[i]); }
        singButton.onClick = [this] { proc.sing(); };
        singButton.setTooltip ("Song running: starts on the next bar line. Song stopped: starts with your first note. Click again to finish early.");
        keyPanel.onPick = [this] (int i) { proc.setScale (i); }; keyPanel.setTooltip ("A voice often fits more than one key. Click another one to get the chords in that key.");
        strip.onClick = [this] (int slot, bool reset) { proc.nextChord (slot, reset); }; strip.isPicked = [this] (int slot) { return proc.isPicked (slot); };
        dragAll.setTooltip ("Drag from here: all four lanes in one MIDI file"); dragAll.addMouseListener (this, false);
        start (760, 860);
        tick();
    }
    ~HarmonyEditor() override { dragAll.removeMouseListener (this); }

    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (62); bars.setBounds (top.removeFromRight (220)); top.removeFromRight (14); style.setBounds (top);
        r.removeFromTop (8);
        auto row = r.removeFromTop (64); singButton.setBounds (row.removeFromLeft (250).reduced (0, 2)); row.removeFromLeft (12); keyPanel.setBounds (row);
        r.removeFromTop (8); strip.setBounds (r.removeFromTop (92));
        r.removeFromTop (8);
        auto bottom = r.removeFromBottom (92);
        const int gap = 6, h = (r.getHeight() - gap * (HarmonyProcessor::numLanes - 1)) / HarmonyProcessor::numLanes;
        for (int i = 0; i < HarmonyProcessor::numLanes; ++i) { lanes[i].setBounds (r.removeFromTop (h)); r.removeFromTop (gap); }
        bottom.removeFromTop (8);
        level.setBounds (bottom.removeFromRight (96).withSizeKeepingCentre (84, 84)); bottom.removeFromRight (10);
        auto buttons = bottom.removeFromLeft (300).withSizeKeepingCentre (300, 42);
        listen.setBounds (buttons.removeFromLeft (146)); buttons.removeFromLeft (8); dragAll.setBounds (buttons);
        notice = bottom.reduced (12, 6);
    }
    void paintContent (juce::Graphics& g, juce::Rectangle<int>) override
    {
        g.setColour (inkSoft); g.setFont (FatboardLookAndFeel::body (12.0f)); g.drawFittedText (noticeText, notice, juce::Justification::centredLeft, 4);
    }
    void tick() override
    {
        const int st = proc.getStage(); juce::String text;
        switch (st)
        {
            case HarmonyProcessor::Armed:     text = proc.getCountIn() < 0.0f ? juce::String ("Listening: start singing") : "Starts in " + juce::String (juce::jmax (0.0f, proc.getCountIn()), 1) + " beats"; break;
            case HarmonyProcessor::Recording: text = "Recording  bar " + juce::String (juce::jmin (proc.getRecBars(), 1 + (int) (proc.getProgress() * (float) proc.getRecBars()))) + " / " + juce::String (proc.getRecBars()); break;
            case HarmonyProcessor::Thinking:  text = "Thinking"; break;
            case HarmonyProcessor::Ready:     text = "Sing again"; break;
            default:                          text = "Sing"; break;
        }
        if (text != singButton.getButtonText()) singButton.setButtonText (text);
        singButton.setToggleState (st == HarmonyProcessor::Armed || st == HarmonyProcessor::Recording, juce::dontSendNotification);

        if (proc.getVersion() != shown)
        {
            shown = proc.getVersion(); const auto R = proc.getResult(); keyPanel.set (R.get());
            if (R != nullptr && R->valid)
            {
                strip.set (R->chords, R->bars);
                lanes[0].set (R->chordNotes, R->beats(), "Chords", "drag me");
                lanes[1].set (R->harmony, R->beats(), "Harmony voices", "a third under and over your line");
                lanes[2].set (R->melody, R->beats(), "Your melody, cleaned", "on the grid, in the key");
                lanes[3].set (R->bass, R->beats(), "808", "the root of every chord");
            }
        }
        const double beat = proc.getPlayBeat(); for (auto& l : lanes) l.setPlayBeat (beat); strip.setPlayBeat (beat);

        const auto R = proc.getResult(); juce::String n = proc.getMessage();
        if (n.isEmpty())
        {
            if (st == HarmonyProcessor::Armed) n = proc.isPlaying() ? "Get ready. The recording starts on the next bar line." : "The song is stopped: I start with your first note and take it as the 1. For exact timing press play first.";
            else if (st == HarmonyProcessor::Recording) n = "Sing your idea. Click the button again when you are done early.";
            else if (R != nullptr && R->valid) n = juce::String (R->bars) + " bars at " + juce::String (proc.getTakeBpm(), 1) + " bpm.  Your voice sits " + (std::abs (proc.getTune()) < 8.0f ? juce::String ("on pitch") : juce::String (juce::roundToInt (std::abs (proc.getTune()))) + (proc.getTune() > 0 ? " cents sharp" : " cents flat")) + ".\n" + (proc.isPlaying() ? "" : "Press play to hear the chords under your loop.");
            else n = "Put me on the mixer track of your mic. Press play, hit Sing, and sing 4 or 8 bars over your beat. Or drop a recording of your voice here.";
        }
        if (n != noticeText) { noticeText = n; repaint(); }
        setStatus (R != nullptr && R->valid ? juce::String (Harmony::noteNames[R->centre]) + " Minor\n" + juce::String (R->bars) + " bars, " + juce::String (proc.getTakeBpm(), 1) + " BPM" : juce::String (proc.getBpm(), 1) + " BPM", st == HarmonyProcessor::Recording);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.eventComponent != &dragAll || allDragStarted || e.getDistanceFromDragStart() < 8) return;
        allDragStarted = true; const auto f = proc.writeMidi (HarmonyProcessor::All);
        if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
    }
    void mouseUp (const juce::MouseEvent&) override { allDragStarted = false; }
    bool isInterestedInFileDrag (const juce::StringArray& files) override { for (const auto& f : files) if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) return true; return false; }
    void filesDropped (const juce::StringArray& files, int, int) override { for (const auto& f : files) if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) { proc.loadFile (juce::File (f)); return; } }

private:
    HarmonyProcessor& proc; PillGroup& style; PillGroup& bars; BigKnob& level; juce::TextButton& listen;
    juce::TextButton singButton { "Sing" }, dragAll { "Drag all" };
    KeyPanel keyPanel; ChordStrip strip; HarmonyLane lanes[HarmonyProcessor::numLanes];
    juce::Rectangle<int> notice; juce::String noticeText; int shown = -1; bool allDragStarted = false;
};

juce::AudioProcessorEditor* HarmonyProcessor::createEditor() { return new HarmonyEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new HarmonyProcessor(); }

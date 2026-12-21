// One-Shot – pull one clean note out of a sample and play it on the keys. Engine: ShotEngine.h
#include "FatboardKit.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "ShotEngine.h"

class ShotProcessor : public FatboardProcessorBase, private juce::AsyncUpdater, private juce::AudioProcessorValueTreeState::Listener
{
public:
    static constexpr const char* kPick = "pick"; static constexpr const char* kLoop = "loop"; static constexpr const char* kAttack = "attack"; static constexpr const char* kRelease = "release";
    static constexpr const char* kTune = "tune"; static constexpr const char* kFine = "fine"; static constexpr const char* kGain = "gain";
    static constexpr double maxSeconds = 120.0;                       // of a file; a one-shot is in the first two minutes or nowhere
    ShotProcessor() : FatboardProcessorBase ("Shot", makeLayout(), true) { formats.registerBasicFormats(); apvts.addParameterListener (kPick, this); }
    ~ShotProcessor() override { apvts.removeParameterListener (kPick, this); cancelPendingUpdate(); }
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kPick, "Pick", { "1", "2", "3", "4", "5" }, 0);
        addBool (l, kLoop, "Loop", true);
        addFloat (l, kAttack, "Attack", 0.0f, 500.0f, 2.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, 40.0f);
        addFloat (l, kRelease, "Release", 5.0f, 3000.0f, 180.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, 300.0f);
        addFloat (l, kTune, "Tune", -24.0f, 24.0f, 0.0f, [] (float v) { const int s = juce::roundToInt (v); return (s > 0 ? "+" : "") + juce::String (s) + " st"; });
        addFloat (l, kFine, "Fine", -50.0f, 50.0f, 0.0f, [] (float v) { const int c = juce::roundToInt (v); return (c > 0 ? "+" : "") + juce::String (c) + " ct"; });
        addFloat (l, kGain, "Level", -24.0f, 6.0f, -6.0f, db);
        addBool (l, kActive, "In", true);
        return l;
    }

    // ---- message thread ---------------------------------------------------------------------------------------------
    /** Reads the file, looks for clean notes, and makes the best one playable. Returns a line for the status. */
    juce::String loadFile (const juce::File& f)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
        if (reader == nullptr) return "Cannot read " + f.getFileName() + ". WAV, AIFF, FLAC, OGG and MP3 work.";
        const int n = (int) juce::jmin ((juce::int64) (maxSeconds * reader->sampleRate), reader->lengthInSamples); if (n < 4096) return "That file is too short.";
        juce::AudioBuffer<float> buf (2, n); reader->read (&buf, 0, n, 0, true, true);
        if (reader->numChannels < 2) buf.copyFrom (1, 0, buf, 0, 0, n);
        srcL.assign (buf.getReadPointer (0), buf.getReadPointer (0) + n); srcR.assign (buf.getReadPointer (1), buf.getReadPointer (1) + n); srcRate = reader->sampleRate; fileName = f.getFileName();
        std::vector<float> mono ((size_t) n); for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (srcL[(size_t) i] + srcR[(size_t) i]);
        candidates = ShotFinder::find (mono, srcRate, 5);
        peaks.assign (600, 0.0f); for (int i = 0; i < n; ++i) { auto& p = peaks[(size_t) ((juce::int64) i * 600 / n)]; p = juce::jmax (p, std::abs (mono[(size_t) i])); }
        if (auto* p = apvts.getParameter (kPick)) p->setValueNotifyingHost (0.0f);
        if (candidates.empty()) { ++revision; return "No note rings on its own in this file. Try a part where the instrument plays alone."; }
        choose (0); return {};
    }
    void choose (int index)
    {
        if (candidates.empty() || srcL.empty()) return; index = juce::jlimit (0, (int) candidates.size() - 1, index);
        auto s = std::make_shared<ShotSound> (ShotSound::cut (srcL, srcR, srcRate, candidates[(size_t) index])); chosen = index; install (std::move (s));
    }
    void audition() { auditionNote.store (-2); }                       // the audio thread plays the note at its own pitch for a moment
    const std::vector<ShotCandidate>& getCandidates() const { return candidates; }
    const std::vector<float>& getPeaks() const { return peaks; }
    int getChosen() const { return chosen; }   int getRevision() const { return revision; }   double getSourceSeconds() const { return srcRate > 0 ? (double) srcL.size() / srcRate : 0.0; }
    juce::String getFileName() const { return fileName; }
    std::shared_ptr<const ShotSound> getSound() const { const juce::SpinLock::ScopedLockType sl (lock); return sound; }

    // ---- audio thread -----------------------------------------------------------------------------------------------
    void prepareToPlay (double sr, int) override { sampler.prepare (sr); }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals nd; b.clear();
        { const juce::SpinLock::ScopedTryLockType sl (lock); if (sl.isLocked() && sound.get() != playing) { sampler.allOff(); sampler.prepare (getSampleRate()); playing = sound.get(); } }   // a new one-shot: the old one stays alive in "kept"
        if (playing == nullptr) return;
        sampler.setParams (value (kAttack), value (kRelease), std::round (value (kTune)) + value (kFine) * 0.01f, isOn (kLoop), isOn (kActive) ? value (kGain) : -120.0f);
        const int n = b.getNumSamples(); float* L = b.getWritePointer (0); float* R = b.getNumChannels() > 1 ? b.getWritePointer (1) : scratch (n);
        if (auditionNote.exchange (-1) == -2) { auditionLeft = (int) (0.9 * getSampleRate()); auditionKey = juce::roundToInt (playing->rootNote); sampler.noteOn (*playing, auditionKey, 0.9f); }
        int done = 0;
        for (const auto meta : midi)
        {
            const int at = juce::jlimit (0, n, meta.samplePosition); if (at > done) { sampler.render (*playing, L + done, R + done, at - done); done = at; }
            const auto m = meta.getMessage();
            if (m.isNoteOn()) sampler.noteOn (*playing, m.getNoteNumber(), m.getFloatVelocity()); else if (m.isNoteOff()) sampler.noteOff (m.getNoteNumber()); else if (m.isAllNotesOff() || m.isAllSoundOff()) sampler.allOff();
        }
        if (n > done) sampler.render (*playing, L + done, R + done, n - done);
        if (auditionLeft > 0) { auditionLeft -= n; if (auditionLeft <= 0) sampler.noteOff (auditionKey); }
        if (b.getNumChannels() == 1) for (int i = 0; i < n; ++i) L[i] = 0.5f * (L[i] + R[i]);
        float pk = 0.0f; for (int i = 0; i < n; ++i) pk = juce::jmax (pk, std::abs (L[i])); outPeak.store (pk);
    }
    double getTailLengthSeconds() const override { return 3.0; }
    float getOutputPeak() const { return outPeak.load(); }

    // ---- the one-shot travels with the project, so a song opens without the original sample file ---------------------
    void getStateInformation (juce::MemoryBlock& d) override
    {
        auto state = apvts.copyState(); state.removeChild (state.getChildWithName ("OneShot"), nullptr);
        if (const auto s = getSound(); s != nullptr && ! s->l.empty())
        {
            juce::ValueTree t ("OneShot"); t.setProperty ("rate", s->sr, nullptr); t.setProperty ("root", s->rootNote, nullptr); t.setProperty ("canLoop", s->canLoop, nullptr);
            t.setProperty ("loopStart", s->loopStart, nullptr); t.setProperty ("loopEnd", s->loopEnd, nullptr); t.setProperty ("file", fileName, nullptr);
            juce::MemoryBlock raw (s->l.size() * 4); auto* p = static_cast<juce::int16*> (raw.getData());
            for (size_t i = 0; i < s->l.size(); ++i) { p[i * 2] = (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, s->l[i]) * 32767.0f); p[i * 2 + 1] = (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, s->r[i]) * 32767.0f); }
            t.setProperty ("audio", raw.toBase64Encoding(), nullptr); state.appendChild (t, nullptr);
        }
        if (auto xml = state.createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* data, int size) override
    {
        auto xml = getXmlFromBinary (data, size); if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
        auto state = juce::ValueTree::fromXml (*xml); const auto t = state.getChildWithName ("OneShot");
        if (t.isValid())
        {
            juce::MemoryBlock raw; auto s = std::make_shared<ShotSound>();
            if (raw.fromBase64Encoding (t["audio"].toString()) && raw.getSize() >= 64)
            {
                const size_t n = raw.getSize() / 4; const auto* p = static_cast<const juce::int16*> (raw.getData()); s->l.resize (n); s->r.resize (n);
                for (size_t i = 0; i < n; ++i) { s->l[i] = (float) p[i * 2] / 32767.0f; s->r[i] = (float) p[i * 2 + 1] / 32767.0f; }
                s->sr = juce::jlimit (8000.0, 384000.0, (double) t["rate"]); s->rootNote = juce::jlimit (0.0f, 127.0f, (float) t["root"]);
                s->loopStart = juce::jlimit (0, (int) n - 1, (int) t["loopStart"]); s->loopEnd = juce::jlimit (0, (int) n - 1, (int) t["loopEnd"]); s->canLoop = (bool) t["canLoop"] && s->loopEnd > s->loopStart + 8;
                fileName = t["file"].toString(); srcL.clear(); srcR.clear(); candidates.clear(); peaks.assign (600, 0.0f);
                for (size_t i = 0; i < n; ++i) { auto& q = peaks[i * 600 / n]; q = juce::jmax (q, std::abs (s->l[i])); }
                restored = true; install (std::move (s));
            }
            state.removeChild (t, nullptr);
        }
        apvts.replaceState (state);
    }
    bool isRestored() const { return restored && srcL.empty(); }
    juce::AudioProcessorEditor* createEditor() override;

private:
    void install (std::shared_ptr<ShotSound> s)
    {
        const juce::SpinLock::ScopedLockType sl (lock);
        kept.push_back (sound); if (kept.size() > 6) kept.erase (kept.begin());          // the audio thread may still be reading the previous one
        sound = std::move (s); ++revision;
    }
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }          // may come from the audio thread: do the work on the message thread
    void handleAsyncUpdate() override { const int want = (int) value (kPick); if (want != chosen && ! candidates.empty()) choose (want); }
    float* scratch (int n) { if ((int) spare.size() < n) spare.resize ((size_t) n); std::fill (spare.begin(), spare.begin() + n, 0.0f); return spare.data(); }

    juce::AudioFormatManager formats; std::vector<float> srcL, srcR, peaks, spare; double srcRate = 44100.0; juce::String fileName;
    std::vector<ShotCandidate> candidates; int chosen = 0, revision = 0; bool restored = false;
    juce::SpinLock lock; std::shared_ptr<const ShotSound> sound; std::vector<std::shared_ptr<const ShotSound>> kept; const ShotSound* playing = nullptr;
    ShotSampler sampler; std::atomic<int> auditionNote { -1 }; int auditionLeft = 0, auditionKey = 60; std::atomic<float> outPeak { 0.0f };
};

static juce::String shotNoteName (float note)
{
    static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; const int m = juce::roundToInt (note), cents = juce::roundToInt ((note - (float) m) * 100.0f);
    return juce::String (n[((m % 12) + 12) % 12]) + juce::String (m / 12 - 1) + (cents == 0 ? juce::String() : " " + juce::String (cents > 0 ? "+" : "") + juce::String (cents) + " ct");
}

/** The sample as a wave, with the clean notes it found marked on it. The bright one is the one you are playing. Click a mark to take it. */
class ShotView : public juce::Component
{
public:
    explicit ShotView (ShotProcessor& p) : proc (p) {}
    std::function<void (int)> onPick; std::function<void()> onClickEmpty;
    void refresh() { repaint(); }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f); const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (16.0f, 12.0f);
        const auto& peaks = proc.getPeaks(); const auto& cands = proc.getCandidates(); const auto snd = proc.getSound();
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        if (peaks.empty() || snd == nullptr)
        {
            g.setColour (over ? acc : grey); g.setFont (FatboardLookAndFeel::display (20.0f)); g.drawText ("Drop a WAV or MP3 here", r, juce::Justification::centred, false);
            g.setColour (dim); g.setFont (FatboardLookAndFeel::body (12.0f)); g.drawText ("or click to pick a file", r.translated (0.0f, 26.0f), juce::Justification::centred, false); return;
        }
        g.setColour (grey); g.drawText (proc.isRestored() ? "YOUR ONE-SHOT (SAVED WITH THE PROJECT)" : proc.getFileName().toUpperCase(), cap, juce::Justification::centredLeft, true);
        g.setColour (acc); g.drawText (shotNoteName (snd->rootNote) + "   " + juce::String ((double) snd->l.size() / snd->sr, 2) + " s   " + (snd->canLoop ? "LOOPS" : "PLAYS ONCE"), cap, juce::Justification::centredRight, false);
        in.removeFromTop (6.0f); const float mid = in.getCentreY(), half = in.getHeight() * 0.5f - 2.0f; const double total = proc.getSourceSeconds();
        float top = 1.0e-6f; for (float v : peaks) top = juce::jmax (top, v);
        marks.clear();
        if (! proc.isRestored() && total > 0.0)
            for (int i = 0; i < (int) cands.size(); ++i)
            {
                const auto& c = cands[(size_t) i]; const float x0 = in.getX() + in.getWidth() * (float) (c.start / (total * snd->sr)), x1 = in.getX() + in.getWidth() * (float) (c.end / (total * snd->sr));
                auto m = juce::Rectangle<float> (x0, in.getY(), juce::jmax (6.0f, x1 - x0), in.getHeight()); marks.push_back (m); const bool mine = i == proc.getChosen();
                g.setColour (acc.withAlpha (mine ? 0.30f : 0.12f)); g.fillRoundedRectangle (m, 3.0f); g.setColour (acc.withAlpha (mine ? 1.0f : 0.5f)); g.fillRect (m.withWidth (1.5f));
                g.setColour (mine ? bone : grey); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText (juce::String (i + 1), m.withHeight (12.0f).translated (4.0f, 1.0f).withWidth (14.0f), juce::Justification::centredLeft, false);
            }
        const int n = (int) peaks.size(); const float bw = in.getWidth() / (float) n;
        for (int i = 0; i < n; ++i)
        {
            const float h = juce::jmax (0.6f, half * peaks[(size_t) i] / top), x = in.getX() + (float) i * bw; bool inside = proc.isRestored();
            for (size_t k = 0; k < marks.size() && ! inside; ++k) inside = (int) k == proc.getChosen() && x >= marks[k].getX() && x <= marks[k].getRight();
            g.setColour (inside ? acc : grey.withAlpha (0.55f)); g.fillRect (x, mid - h, juce::jmax (1.0f, bw - 0.4f), h * 2.0f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int i = 0; i < (int) marks.size(); ++i) if (marks[(size_t) i].expanded (3.0f, 0.0f).contains (e.position)) { if (onPick) onPick (i); return; }
        if (proc.getPeaks().empty() || proc.getSound() == nullptr) { if (onClickEmpty) onClickEmpty(); }
    }
    bool over = false;
private:
    ShotProcessor& proc; std::vector<juce::Rectangle<float>> marks;
};

class ShotEditor : public FatboardEditorBase, public juce::FileDragAndDropTarget
{
public:
    explicit ShotEditor (ShotProcessor& p)
        : FatboardEditorBase (p, FatboardColours::magenta, "One-Shot", "THEIR SOUND.", "YOUR MELODY.", "Drop a sample. I find the notes that ring alone; pick one (1-5) and play your own melody on the keys."),
          proc (p), view (p), level (addKnob (ShotProcessor::kGain, "Level")), attack (addKnob (ShotProcessor::kAttack, "Attack")), release (addKnob (ShotProcessor::kRelease, "Release")),
          tune (addKnob (ShotProcessor::kTune, "Tune")), fine (addKnob (ShotProcessor::kFine, "Fine")), pick (addPills (ShotProcessor::kPick, "Found notes")),
          loop (addToggle (ShotProcessor::kLoop, "Loop", "Hold a key and the note keeps ringing. Off: it plays once, like a pluck."))
    {
        addAndMakeVisible (view); addAndMakeVisible (bars);
        view.onPick = [this] (int i) { if (auto* q = proc.apvts.getParameter (ShotProcessor::kPick)) { q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 ((float) i)); q->endChangeGesture(); } proc.choose (i); proc.audition(); };
        view.onClickEmpty = [this] { browse(); };
        load.setButtonText ("Load sample"); load.onClick = [this] { browse(); }; addAndMakeVisible (load);
        hear.setButtonText ("Play it"); hear.setTooltip ("Plays the one-shot at its own pitch"); hear.onClick = [this] { proc.audition(); }; addAndMakeVisible (hear);
        start (800, 800);
    }
    bool isInterestedInFileDrag (const juce::StringArray& f) override { return f.size() == 1; }
    void fileDragEnter (const juce::StringArray&, int, int) override { view.over = true; view.repaint(); }
    void fileDragExit (const juce::StringArray&) override { view.over = false; view.repaint(); }
    void filesDropped (const juce::StringArray& f, int, int) override { view.over = false; open (juce::File (f[0])); }
private:
    void browse()
    {
        chooser = std::make_unique<juce::FileChooser> ("Pick a sample", juce::File::getSpecialLocation (juce::File::userMusicDirectory), "*.wav;*.mp3;*.flac;*.aif;*.aiff;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) { const auto f = fc.getResult(); if (f.existsAsFile()) open (f); });
    }
    void open (const juce::File& f) { message = proc.loadFile (f); view.repaint(); if (message.isEmpty()) proc.audition(); }
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (190); bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10); view.setBounds (top); r.removeFromTop (8);
        auto row = r.removeFromBottom (62); pick.setBounds (row.removeFromLeft (330)); row.removeFromLeft (16);
        auto btn = row.withTrimmedTop (18).withHeight (38); loop.setBounds (btn.removeFromLeft (100)); btn.removeFromLeft (8); hear.setBounds (btn.removeFromLeft (100)); btn.removeFromLeft (8); load.setBounds (btn.removeFromLeft (130));
        r.removeFromBottom (8);
        auto left = r.removeFromLeft (r.getHeight()); r.removeFromLeft (10);
        const int big = juce::jmin (left.getWidth(), left.getHeight()); level.setBounds (left.withSizeKeepingCentre (big, big));
        grid (r, { &attack, &release, &tune, &fine }, 2);
    }
    void tick() override
    {
        if (proc.getRevision() != seen) { seen = proc.getRevision(); view.repaint(); }
        bars.set (0.0f, proc.getOutputPeak());
        const auto s = proc.getSound(); const int found = (int) proc.getCandidates().size();
        setStatus (message.isNotEmpty() ? message : s == nullptr ? "No sample yet." : proc.isRestored() ? "Playing the one-shot saved with this project. Drop the sample again to pick another note."
                   : "Found " + juce::String (found) + (found == 1 ? " clean note." : " clean notes.") + " Playing number " + juce::String (proc.getChosen() + 1) + ": " + shotNoteName (s->rootNote) + ".", message.isNotEmpty());
        pick.setAlpha (found > 1 ? 1.0f : 0.4f); loop.setAlpha (s != nullptr && s->canLoop ? 1.0f : 0.4f);
    }
    ShotProcessor& proc; ShotView view; BigKnob& level; BigKnob& attack; BigKnob& release; BigKnob& tune; BigKnob& fine; PillGroup& pick; juce::TextButton& loop;
    juce::TextButton load, hear; LevelBars bars; std::unique_ptr<juce::FileChooser> chooser; juce::String message; int seen = -1;
};
juce::AudioProcessorEditor* ShotProcessor::createEditor() { return new ShotEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ShotProcessor(); }

// Harmony inside a (fake) host: the Sing button waits for the bar line of the running song, records exactly the bars,
// and ends with the same chords as the take analysed from a file. Also: stopped song, saved project, MIDI files, the built-in sound.
// Built with -DFATBOARD_BUILD_TESTS=ON:  HarmonyHostTest take.wav 130
#define JucePlugin_Name "Mikser Harmony"
#define JucePlugin_VersionString "test"
#include "../Source/Harmony/HarmonyPlugin.cpp"

static int fails = 0;
static void check (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (! ok) ++fails; }
struct Head : juce::AudioPlayHead
{
    double bpm = 130.0, ppq = 0.0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing); p.setTimeSignature (TimeSignature { 4, 4 }); return p; }
};
static juce::String chordsOf (HarmonyProcessor& p) { juce::String s; if (const auto R = p.getResult()) for (const auto& c : R->chords) s << c.name << " "; return s.trim(); }
static void pump (HarmonyProcessor& p) { for (int i = 0; i < 100 && p.getStage() == HarmonyProcessor::Thinking; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50); juce::MessageManager::getInstance()->runDispatchLoopUntil (120); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 3) { std::printf ("HarmonyHostTest take.wav bpm\n"); return 1; }
    const juce::File file (juce::String::fromUTF8 (argv[1])); const double bpm = std::atof (argv[2]), sr = 48000.0; const int block = 512;
    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || std::abs (reader->sampleRate - sr) > 1.0) { std::printf ("need a 48 kHz wav\n"); return 1; }
    juce::AudioBuffer<float> take (1, (int) reader->lengthInSamples); reader->read (&take, 0, take.getNumSamples(), 0, true, false);

    // what the brain says about the take when it gets it as a file
    juce::String want; { HarmonyProcessor ref; Head h; h.bpm = bpm; h.playing = false; ref.setPlayHead (&h); ref.prepareToPlay (sr, block); juce::AudioBuffer<float> b (2, block); b.clear(); juce::MidiBuffer m; ref.processBlock (b, m);
                         check (ref.loadFile (file).isEmpty(), "a recording dropped onto it is read"); want = chordsOf (ref); std::printf ("      file: %s\n", want.toRawUTF8()); }
    check (want.isNotEmpty(), "and gives chords");

    juce::int64 clock = 0;        // samples since the test began: the take is placed on this clock
    auto run = [&] (HarmonyProcessor& p, Head& h, double seconds, juce::int64 takeAt, bool advance, double* added = nullptr)
    {
        juce::MidiBuffer m; juce::AudioBuffer<float> b (2, block); const int total = (int) (seconds * sr);
        for (int pos = 0; pos < total; pos += block, clock += block)
        {
            for (int i = 0; i < block; ++i) { const juce::int64 k = clock + i - takeAt; const float v = k >= 0 && k < take.getNumSamples() ? take.getSample (0, (int) k) : 0.0f; b.setSample (0, i, v); b.setSample (1, i, v); }
            juce::AudioBuffer<float> dry; dry.makeCopyOf (b); p.processBlock (b, m);
            if (added != nullptr) for (int i = 0; i < block; ++i) *added += std::abs (b.getSample (0, i) - dry.getSample (0, i));
            if (advance) h.ppq += block * bpm / 60.0 / sr;
        }
    };
    {   // the song runs, Sing is pressed in the middle of a bar: the take sits exactly from the next bar line on
        HarmonyProcessor p; Head h; h.bpm = bpm; h.ppq = 5.37; p.setPlayHead (&h); p.prepareToPlay (sr, block);
        clock = 0; const juce::int64 lineAt = std::llround ((8.0 - h.ppq) * 60.0 / bpm * sr);
        p.sing(); check (p.getStage() == HarmonyProcessor::Armed, "Sing: it waits");
        run (p, h, 0.5, lineAt, true); check (p.getStage() == HarmonyProcessor::Armed && p.getCountIn() > 0.0f && p.getCountIn() < 2.7f, "counts the beats down to the bar line");
        run (p, h, 1.0, lineAt, true); check (p.getStage() == HarmonyProcessor::Recording, "starts recording on the bar line");
        run (p, h, 8.0 * 240.0 / bpm, lineAt, true); check (p.getStage() == HarmonyProcessor::Thinking || p.getStage() == HarmonyProcessor::Ready, "stops by itself after 8 bars");
        pump (p); check (p.getStage() == HarmonyProcessor::Ready, "then it has a result");
        std::printf ("      live: %s\n", chordsOf (p).toRawUTF8()); check (chordsOf (p) == want, "the same chords as from the file: the take was cut on the bar line to the sample");
        // the built-in sound: only with Listen on, only while the song runs, and in time
        double added = 0; take.clear(); run (p, h, 2.0, 0, true, &added); check (added > 1.0, "Listen: chords and 808 sound while the song runs");
        check (p.getPlayBeat() >= 0.0 && p.getPlayBeat() < 32.0, "the playhead runs through the loop");
        { const double beat = p.getPlayBeat(), expect = std::fmod (h.ppq - 8.0, 32.0); check (std::abs (beat - expect) < 0.05 || std::abs (beat - expect) > 31.9, "bar 1 of the idea is the bar line the recording started on"); }
        added = 0; h.playing = false; run (p, h, 1.0, 0, false, &added); added = 0; run (p, h, 0.5, 0, false, &added); check (added < 1.0e-3, "song stopped: silent");
        h.playing = true;
        if (auto* q = p.apvts.getParameter (HarmonyProcessor::kListen)) q->setValueNotifyingHost (0.0f);
        added = 0; run (p, h, 1.0, 0, true, &added); added = 0; run (p, h, 0.5, 0, true, &added); check (added < 1.0e-3, "Listen off: silent, the mic passes untouched");
        // MIDI
        for (int lane = 0; lane <= HarmonyProcessor::All; ++lane)
        {
            const auto f = p.writeMidi (lane); juce::MidiFile mf; juce::FileInputStream in (f); const bool ok = f.existsAsFile() && mf.readFrom (in); int notes = 0;
            for (int t = 0; ok && t < mf.getNumTracks(); ++t) for (const auto* e : *mf.getTrack (t)) notes += e->message.isNoteOn();
            const auto R = p.getResult(); const int expect[5] = { (int) R->chordNotes.size(), (int) R->harmony.size(), (int) R->melody.size(), (int) R->bass.size(), (int) (R->chordNotes.size() + R->harmony.size() + R->melody.size() + R->bass.size()) };
            check (ok && notes == expect[lane] && notes > 0 && mf.getTimeFormat() == 480 && mf.getNumTracks() == (lane == HarmonyProcessor::All ? 4 : 1), "MIDI file " + f.getFileName() + ": " + juce::String (notes) + " notes");
        }
        // a chord picked by hand, another key, another style
        const auto before = chordsOf (p); p.nextChord (2, false); pump (p); check (chordsOf (p) != before && p.isPicked (2), "click on a chord: another one that fits");
        p.nextChord (2, true); check (chordsOf (p) == before, "right-click: back to its own choice");
        p.setScale (1); check (chordsOf (p) != before, "another key: other chords"); p.setScale (0);
        if (auto* q = p.apvts.getParameter (HarmonyProcessor::kStyle)) q->setValueNotifyingHost (1.0f);
        pump (p); check (p.getResult()->chords.size() == 4, "style Simple: a chord every two bars");
        // saved with the project
        juce::MemoryBlock mb; p.getStateInformation (mb); const auto saved = chordsOf (p);
        HarmonyProcessor p2; p2.setStateInformation (mb.getData(), (int) mb.getSize()); check (chordsOf (p2) == saved && p2.getStage() == HarmonyProcessor::Ready, "the idea comes back with the project");
    }
    reader->read (&take, 0, take.getNumSamples(), 0, true, false);
    {   // the song is stopped: it starts with the first sound
        HarmonyProcessor p; Head h; h.bpm = bpm; h.playing = false; p.setPlayHead (&h); p.prepareToPlay (sr, block);
        clock = 0; p.sing(); run (p, h, 1.0, (juce::int64) (3.0 * sr), false); check (p.getStage() == HarmonyProcessor::Armed && p.getCountIn() < 0.0f, "song stopped: it waits for the first sound");
        run (p, h, 2.0 + 8.0 * 240.0 / bpm + 1.0, (juce::int64) (3.0 * sr), false); pump (p); check (p.getStage() == HarmonyProcessor::Ready && chordsOf (p).isNotEmpty(), "and gives chords for what was sung");
        std::printf ("      free: %s\n", chordsOf (p).toRawUTF8());
    }
    {   // Sing, then nothing but silence: it says so and keeps what it had
        HarmonyProcessor p; Head h; h.bpm = bpm; h.ppq = 0.0; p.setPlayHead (&h); p.prepareToPlay (sr, block); take.clear();
        p.sing(); run (p, h, 8.0 * 240.0 / bpm + 1.0, 0, true); pump (p); check (p.getStage() == HarmonyProcessor::Idle && p.getMessage().isNotEmpty(), "nothing sung: it says that it heard nothing");
        p.sing(); run (p, h, 0.2, 0, true); p.sing(); check (p.getStage() == HarmonyProcessor::Idle || p.getStage() == HarmonyProcessor::Recording, "the button can be taken back");
    }
    std::printf (fails == 0 ? "\nALL OK\n" : "\n%d FAILED\n", fails);
    return fails;
}

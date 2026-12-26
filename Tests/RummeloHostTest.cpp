// Rummelo inside a (fake) host: the button waits for the bar line of the running song, listens for exactly the bars,
// and ends with the same idea as from the file. Also: stopped song, words, another idea, saved project, MIDI files, the built-in sound.
// Built with -DFATBOARD_BUILD_TESTS=ON:  RummeloTest loop.wav && RummeloHostTest loop.wav 140
#define JucePlugin_Name "Mikser Rummelo"
#define JucePlugin_VersionString "test"
#include "../Source/Rummelo/RummeloPlugin.cpp"

static int fails = 0;
static void check (bool ok, const juce::String& what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8()); if (! ok) ++fails; }
struct Head : juce::AudioPlayHead
{
    double bpm = 140.0, ppq = 0.0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing); p.setTimeSignature (TimeSignature { 4, 4 }); return p; }
};
static juce::String ideaOf (RummeloProcessor& p) { juce::String s; if (const auto R = p.getResult()) { for (const auto& c : R->chords) s << c.name << " "; s << "| " << (int) R->melody.size() << " melody, " << (int) R->bass.size() << " 808"; } return s.trim(); }
static void pump (RummeloProcessor& p) { for (int i = 0; i < 100 && p.getStage() == RummeloProcessor::Thinking; ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil (50); juce::MessageManager::getInstance()->runDispatchLoopUntil (120); }
static void setParam (RummeloProcessor& p, const char* id, float index, float count) { if (auto* q = p.apvts.getParameter (id)) q->setValueNotifyingHost (index / (count - 1.0f)); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 3) { std::printf ("RummeloHostTest loop.wav bpm\n"); return 1; }
    const juce::File file (juce::String::fromUTF8 (argv[1])); const double bpm = std::atof (argv[2]), sr = 48000.0; const int block = 512;
    juce::AudioFormatManager fm; fm.registerBasicFormats(); std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || std::abs (reader->sampleRate - sr) > 1.0) { std::printf ("need a 48 kHz wav\n"); return 1; }
    juce::AudioBuffer<float> take (1, (int) reader->lengthInSamples); reader->read (&take, 0, take.getNumSamples(), 0, true, false);

    juce::String want; { RummeloProcessor ref; Head h; h.bpm = bpm; h.playing = false; ref.setPlayHead (&h); ref.prepareToPlay (sr, block); juce::AudioBuffer<float> b (2, block); b.clear(); juce::MidiBuffer m; ref.processBlock (b, m);
                         check (ref.loadFile (file).isEmpty(), "a drum loop dropped onto it is read"); want = ideaOf (ref); std::printf ("      file: %s\n      %s\n", want.toRawUTF8(), ref.getResult()->story.c_str()); }
    check (want.isNotEmpty(), "and gives an idea");

    juce::int64 clock = 0;
    auto run = [&] (RummeloProcessor& p, Head& h, double seconds, juce::int64 takeAt, bool advance, double* added = nullptr)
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
    {
        RummeloProcessor p; Head h; h.bpm = bpm; h.ppq = 5.37; p.setPlayHead (&h); p.prepareToPlay (sr, block);
        clock = 0; const juce::int64 lineAt = std::llround ((8.0 - h.ppq) * 60.0 / bpm * sr);
        p.hear(); check (p.getStage() == RummeloProcessor::Armed, "the button: it waits");
        run (p, h, 0.4, lineAt, true); check (p.getStage() == RummeloProcessor::Armed && p.getCountIn() > 0.0f, "counts the beats down to the bar line");
        run (p, h, 1.0, lineAt, true); check (p.getStage() == RummeloProcessor::Recording, "starts listening on the bar line");
        run (p, h, 4.0 * 240.0 / bpm, lineAt, true); check (p.getStage() == RummeloProcessor::Thinking || p.getStage() == RummeloProcessor::Ready, "stops by itself after 4 bars");
        pump (p); check (p.getStage() == RummeloProcessor::Ready, "then it has an idea");
        std::printf ("      live: %s\n", ideaOf (p).toRawUTF8()); check (ideaOf (p) == want, "the same idea as from the file: the loop was cut on the bar line");
        double added = 0; take.clear(); run (p, h, 2.0, 0, true, &added); check (added > 1.0, "Listen: chords, 808 and melody sound while the song runs");
        { const double beat = p.getPlayBeat(), expect = std::fmod (h.ppq - 8.0, 16.0); check (std::abs (beat - expect) < 0.05 || std::abs (beat - expect) > 15.9, "bar 1 of the idea is the bar line it started listening on"); }
        added = 0; h.playing = false; run (p, h, 1.0, 0, false, &added); added = 0; run (p, h, 0.5, 0, false, &added); check (added < 1.0e-3, "song stopped: silent");
        for (int lane = 0; lane <= RummeloProcessor::All; ++lane)
        {
            const auto f = p.writeMidi (lane); juce::MidiFile mf; juce::FileInputStream in (f); const bool ok = f.existsAsFile() && mf.readFrom (in); int notes = 0;
            for (int t = 0; ok && t < mf.getNumTracks(); ++t) for (const auto* e : *mf.getTrack (t)) notes += e->message.isNoteOn();
            const auto R = p.getResult(); const int expect[4] = { (int) R->chordNotes.size(), (int) R->melody.size(), (int) R->bass.size(), (int) (R->chordNotes.size() + R->melody.size() + R->bass.size()) };
            check (ok && notes == expect[lane] && notes > 0 && mf.getNumTracks() == (lane == RummeloProcessor::All ? 3 : 1), "MIDI file " + f.getFileName() + ": " + juce::String (notes) + " notes");
        }
        const auto first = ideaOf (p); p.another(); const auto second = ideaOf (p); check (second != first || p.getResult()->melody[0].pitch != 0, "another idea: " + second);
        setParam (p, RummeloProcessor::kMood, 4.0f, 7.0f); pump (p); check (p.getResult()->mood == Rummelo::Dreamy && ! p.getResult()->moodFromDrums, "mood picked by hand: " + ideaOf (p));
        setParam (p, RummeloProcessor::kMood, 0.0f, 7.0f); setParam (p, RummeloProcessor::kKey, 3.0f, 13.0f); pump (p); check (p.getResult()->centre == 2, "key picked by hand: D minor");
        setParam (p, RummeloProcessor::kKey, 0.0f, 13.0f); pump (p); p.setText (juce::String::fromUTF8 ("düster und weit, a moll")); check (p.getResult()->mood == Rummelo::Dark && p.getResult()->centre == 9, "a few words steer it: " + ideaOf (p));
        juce::MemoryBlock mb; p.getStateInformation (mb); const auto saved = ideaOf (p);
        RummeloProcessor p2; p2.setStateInformation (mb.getData(), (int) mb.getSize()); check (ideaOf (p2) == saved && p2.getStage() == RummeloProcessor::Ready && p2.getText() == p.getText(), "the idea and the words come back with the project");
    }
    reader->read (&take, 0, take.getNumSamples(), 0, true, false);
    {
        RummeloProcessor p; Head h; h.bpm = bpm; h.playing = false; p.setPlayHead (&h); p.prepareToPlay (sr, block);
        clock = 0; p.hear(); run (p, h, 1.0, (juce::int64) (3.0 * sr), false); check (p.getStage() == RummeloProcessor::Armed && p.getCountIn() < 0.0f, "song stopped: it waits for the first hit");
        run (p, h, 2.0 + 4.0 * 240.0 / bpm + 1.0, (juce::int64) (3.0 * sr), false); pump (p); check (p.getStage() == RummeloProcessor::Ready && ideaOf (p) == want, "and hears the same loop from there: " + ideaOf (p));
    }
    {
        RummeloProcessor p; Head h; h.bpm = bpm; h.ppq = 0.0; p.setPlayHead (&h); p.prepareToPlay (sr, block); take.clear();
        clock = 0; p.hear(); run (p, h, 4.0 * 240.0 / bpm + 1.0, 0, true); pump (p); check (p.getStage() == RummeloProcessor::Idle && p.getMessage().isNotEmpty(), "no drums: it says that it heard nothing");
    }
    std::printf (fails == 0 ? "\nALL OK\n" : "\n%d FAILED\n", fails);
    return fails;
}

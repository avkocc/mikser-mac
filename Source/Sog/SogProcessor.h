#pragma once
#include "FatboardWidgets.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include "LicenseClient.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include "SogRenderer.h"

/** Passes the track through untouched. On Capture it waits for the next sound, grabs it,
    renders the clip (reverse swell, echo, stutter or spin) and can play it back (Preview) or hand it over as a WAV. */
class SogProcessor : public juce::AudioProcessor, public FatboardMetered, private juce::Timer
{
public:
    enum class State { Empty, Armed, Recording, Ready, Holding, Tail };      // Holding / Tail: the pad is held down / just let go, the sound may still ring out

    SogProcessor();
    ~SogProcessor() override { stopTimer(); }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override { meterTap.pre (b); processMain (b, m); meterTap.post (b); }
    void processMain (juce::AudioBuffer<float>&, juce::MidiBuffer&);

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    LicenseClient license { "sog", JucePlugin_VersionString };   // plugin <-> fat-board.com account

    // ---- UI (message thread) ----
    void arm()                 { state.store (State::Armed); }
    void cancel()              { if (state.load() == State::Armed || state.load() == State::Recording) state.store (hasCapture ? State::Ready : State::Empty); }
    void preview()             { previewPos.store (0); }
    /** The big pad: held down while the part plays = exactly that part is captured. */
    void holdDown()            { holdWanted.store (true); }
    void holdUp()              { holdWanted.store (false); }
    bool isHolding() const     { const auto s = state.load(); return s == State::Holding || s == State::Tail; }
    /** Length of the captured part in seconds (from where the sound begins). */
    double getCaptureSeconds() const { return (double) juce::jmax (0, capturedSamples.load() - wordStart.load()) / sr; }
    /** One of the eight moves, with settings that were tuned for it (Soft and Level stay as they are). */
    void applyMove (int type);
    int  getMove() const       { return (int) apvts.getRawParameterValue (kType)->load(); }
    /** After the clip was dragged into the playlist it must not be played a second time by Auto. */
    void setAuto (bool on)     { if (auto* a = apvts.getParameter (kAuto)) a->setValueNotifyingHost (on ? 1.0f : 0.0f); }
    State getState() const     { return state.load(); }
    double getBpm() const      { return bpm.load(); }
    float getInputLevel() const { return inLevel.load(); }
    int  getRenderCount() const { return renderCount.load(); }
    bool isAfter() const       { return clipAfter.load(); }
    bool replacesWord() const  { return clipReplaces.load(); }
    /** True when the capture was made while the song was running, so Sog knows where the word sits in the song. */
    bool knowsPosition() const { return hasPos.load(); }
    /** Bar number of the word (1-based, assuming 4/4), or 0 when unknown. */
    double getWordBar() const  { return hasPos.load() ? (wordPpq.load() + (double) leadInMs * 0.001 * bpm.load() / 60.0) / 4.0 + 1.0 : 0.0; }
    bool isAutoPlaying() const { return autoNow.load(); }
    bool isSongPlaying() const { return songPlaying.load(); }
    /** A copy of the current swell (empty if nothing captured yet). */
    juce::AudioBuffer<float> getSwell() const;
    /** Writes the swell as a 24-bit WAV into the temp folder and returns it (invalid file if nothing to write). */
    juce::File writeWav();

    static constexpr const char* kLength  = "length";
    static constexpr const char* kSize    = "size";
    static constexpr const char* kTone    = "tone";
    static constexpr const char* kWidth   = "width";
    static constexpr const char* kTremolo = "tremolo";
    static constexpr const char* kTremDiv = "tremDiv";
    static constexpr const char* kLowCut  = "lowCut";
    static constexpr const char* kLevel   = "level";
    static constexpr const char* kType    = "type";
    static constexpr const char* kDir     = "dir";
    static constexpr const char* kDrive   = "drive";
    static constexpr const char* kSweep   = "sweep";
    static constexpr const char* kRise    = "rise";
    static constexpr const char* kAuto    = "auto";
    static constexpr const char* kNudge   = "nudge";
    static constexpr const char* kSoft    = "soft";

    // TUNE
    static constexpr float startThreshold = 0.02f;      // -34 dB: louder than this = "the sound started"
    static constexpr float preRollMs = 250.0f;          // kept at all times, so a capture can begin a little before the trigger
    static constexpr float leadInMs = 3.0f;             // kept in front of that point
    static constexpr float onsetFloor = 0.2f;           // "really begins" = last moment the level was under this share of the threshold
    static constexpr float maxCaptureSec = 6.0f;        // a whole phrase
    static constexpr float holdLookBackMs = 120.0f;     // pad pressed while the sound is already running: how far back the last quiet moment is looked for

private:
    void timerCallback() override;
    SogParams currentParams() const;

    double sr = 48000.0;
    std::atomic<State> state { State::Empty };
    std::atomic<double> bpm { 120.0 };
    std::atomic<float> inLevel { 0.0f };

    // capture (audio thread writes while Armed/Recording; message thread reads once it is Ready)
    juce::AudioBuffer<float> pre, capture;
    int prePos = 0, capLen = 0, quietRun = 0;
    std::atomic<bool> holdWanted { false }, songPlaying { false }; int holdAt = 0, tailLeft = 0; double holdPpq = 0.0; bool holdHasPos = false;
    void finishHold();
    std::atomic<int> wordStart { 0 };                   // index in `capture` where the word begins
    // where the word sits in the song (quarter notes from the start), known when captured while the song was running
    std::atomic<double> wordPpq { 0.0 }; std::atomic<bool> hasPos { false }, autoNow { false };
    // a capture loaded from the project before the audio engine was ready
    juce::AudioBuffer<float> pendingCapture; double pendingSr = 0.0; int pendingStart = 0;
    void installPending();
    std::atomic<int> capturedSamples { 0 };
    std::atomic<bool> captureFresh { false };
    bool hasCapture = false;

    // swell: rendered on the message thread, played by the audio thread
    mutable juce::SpinLock swellLock;
    std::shared_ptr<const juce::AudioBuffer<float>> swell, audioSwell;
    std::vector<std::shared_ptr<const juce::AudioBuffer<float>>> retired;
    std::atomic<bool> swellChanged { false };
    std::atomic<int> previewPos { -1 }, renderCount { 0 };
    std::atomic<bool> clipAfter { false }, clipReplaces { false };      // how the current clip sits against the word
    int playPos = -1;
    juce::String lastKey;
    int wavCounter = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SogProcessor)
};

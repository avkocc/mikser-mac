// Mikser Comp – one compressor with four characters (Clean, Punch, Opto, Glue), like Logic's Compressor circuit types. Engine: CompEngine.h
#include "FatboardKit.h"
#include "CompEngine.h"

class CompProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kModel = "model"; static constexpr const char* kThreshold = "threshold"; static constexpr const char* kRatio = "ratio";
    static constexpr const char* kKnee = "knee"; static constexpr const char* kAttack = "attack"; static constexpr const char* kRelease = "release";
    static constexpr const char* kAutoRelease = "autorelease"; static constexpr const char* kMakeup = "makeup"; static constexpr const char* kAutoGain = "autogain";
    static constexpr const char* kMix = "mix"; static constexpr const char* kScHpf = "schpf"; static constexpr const char* kColor = "color";

    CompProcessor() : FatboardProcessorBase ("MikserComp", makeLayout()) {}

    static juce::String ratioText (float v) { return v >= 29.5f ? juce::String ("Limit") : juce::String (v, v < 10.0f ? 1 : 0) + " : 1"; }
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kModel, "Character", { "Clean", "Punch", "Opto", "Glue" }, 0);
        addFloat (l, kThreshold, "Threshold", -60.0f, 0.0f, -18.0f, db);
        addFloat (l, kRatio, "Ratio", 1.0f, 30.0f, 4.0f, ratioText, 4.0f);
        addFloat (l, kKnee, "Knee", 0.0f, 24.0f, 6.0f, [] (float v) { return juce::String (v, 1) + " dB"; });
        addFloat (l, kAttack, "Attack", 0.05f, 200.0f, 10.0f, ms, 10.0f);
        addFloat (l, kRelease, "Release", 5.0f, 3000.0f, 150.0f, ms, 200.0f);
        addBool (l, kAutoRelease, "Auto Release", false);
        addFloat (l, kMakeup, "Make-up", -12.0f, 24.0f, 0.0f, db);
        addBool (l, kAutoGain, "Auto Gain", true);
        addFloat (l, kMix, "Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, kScHpf, "Sidechain HPF", 0.0f, 500.0f, 0.0f, [] (float v) { return v < 20.0f ? juce::String ("Off") : hz (v); }, 100.0f);
        addFloat (l, kColor, "Color", 0.0f, 1.0f, 0.3f, pct);
        addBool (l, kActive, "In", true);
        return l;
    }

    CompEngine::Params params() const
    {
        CompEngine::Params p;
        p.model = (CompEngine::Model) juce::jlimit (0, 3, (int) value (kModel));
        p.thresholdDb = value (kThreshold); p.ratio = value (kRatio); p.kneeDb = value (kKnee); p.attackMs = value (kAttack); p.releaseMs = value (kRelease);
        p.autoRelease = isOn (kAutoRelease); p.makeupDb = value (kMakeup); p.autoGain = isOn (kAutoGain); p.mix = value (kMix);
        p.scHighPassHz = value (kScHpf); p.color = value (kColor); p.active = isOn (kActive);
        return p;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr); engine.setParams (params()); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd; engine.setParams (params());
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override;
    CompEngine engine;
};

//==============================================================================
/** In → out: the compressor's curve, the threshold, and a dot where the signal is right now. */
class TransferView : public juce::Component
{
public:
    void set (float thresholdDb, float ratio, float kneeDb, float inputDb, float grDb, bool on)
    {
        dot += ((inputDb) - dot) * (inputDb > dot ? 0.6f : 0.15f);
        if (std::abs (thresholdDb - thr) > 0.01f || std::abs (ratio - rat) > 0.01f || std::abs (kneeDb - knee) > 0.01f || std::abs (dot - shownDot) > 0.2f || std::abs (grDb - gr) > 0.1f || on != isOn)
        { thr = thresholdDb; rat = ratio; knee = kneeDb; shownDot = dot; gr = grDb; isOn = on; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f); const auto acc = FatboardLookAndFeel::accentOf (*this);
        auto in = r.reduced (14.0f, 12.0f); auto cap = in.removeFromTop (14.0f);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText ("IN  >  OUT", cap, juce::Justification::centredLeft, false);
        in.removeFromTop (4.0f); in = in.withSizeKeepingCentre (juce::jmin (in.getWidth(), in.getHeight()), juce::jmin (in.getWidth(), in.getHeight()));
        auto P = [&] (float x, float y) { return juce::Point<float> (in.getX() + in.getWidth() * (x + 60.0f) / 60.0f, in.getBottom() - in.getHeight() * (y + 60.0f) / 60.0f); };
        g.setColour (line); for (int d = -48; d < 0; d += 12) { g.fillRect (P ((float) d, -60).x, in.getY(), 1.0f, in.getHeight()); g.fillRect (in.getX(), P (-60, (float) d).y, in.getWidth(), 1.0f); }
        g.setColour (line.brighter (0.3f)); g.drawLine ({ P (-60, -60), P (0, 0) }, 1.0f);
        g.setColour (acc.withAlpha (0.35f)); g.fillRect (P (thr, -60).x, in.getY(), 1.0f, in.getHeight());
        juce::Path c; for (int i = 0; i <= 120; ++i) { const float x = -60.0f + 60.0f * (float) i / 120.0f, y = x - CompEngine::gainReductionDb (x, thr, rat, knee); if (i == 0) c.startNewSubPath (P (x, y)); else c.lineTo (P (x, y)); }
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (in.toNearestInt());
        FatboardLookAndFeel::glowStroke (g, c, isOn ? acc : dim, 2.0f, 0.7f);
        if (isOn && shownDot > -60.0f)
        {
            const float x = juce::jlimit (-60.0f, 0.0f, shownDot), y = x - CompEngine::gainReductionDb (x, thr, rat, knee);
            g.setColour (bone); g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (P (x, y)));
        }
    }
private:
    float thr = -18, rat = 4, knee = 6, dot = -100, shownDot = -100, gr = 0; bool isOn = true;
};

class CompEditor : public FatboardEditorBase
{
public:
    explicit CompEditor (CompProcessor& p)
        : FatboardEditorBase (p, FatboardColours::lime, "Comp", "CONTROL.", "FOUR CHARACTERS.", "Clean does what it says, Punch bites, Opto smooths, Glue holds a beat together. Sidechain HPF stops the 808 from pumping."),
          proc (p),
          threshold (addKnob (CompProcessor::kThreshold, "Threshold")), ratio (addKnob (CompProcessor::kRatio, "Ratio")), attack (addKnob (CompProcessor::kAttack, "Attack")),
          release (addKnob (CompProcessor::kRelease, "Release")), makeup (addKnob (CompProcessor::kMakeup, "Make-up")), knee (addKnob (CompProcessor::kKnee, "Knee")),
          mix (addKnob (CompProcessor::kMix, "Mix")), schpf (addKnob (CompProcessor::kScHpf, "SC HPF")), color (addKnob (CompProcessor::kColor, "Color")),
          model (addPills (CompProcessor::kModel, "Character")),
          autoRel (addToggle (CompProcessor::kAutoRelease, "Auto Release", "Release follows the music: fast for single peaks, slow when it keeps working")),
          autoGain (addToggle (CompProcessor::kAutoGain, "Auto Gain", "Gives back about what the compression takes, so louder never fools you"))
    {
        addAndMakeVisible (vu); addAndMakeVisible (transfer); addAndMakeVisible (bars);
        setPresets ({
            { "Vocal: Smooth Opto", { { "model", 2 }, { "threshold", -26.0f }, { "ratio", 3.0f }, { "attack", 10.0f }, { "release", 300.0f }, { "color", 0.35f } } },
            { "Vocal: Punchy Rap", { { "model", 1 }, { "threshold", -24.0f }, { "ratio", 6.0f }, { "attack", 2.0f }, { "release", 80.0f }, { "color", 0.45f } } },
            { "Vocal: Clean Control", { { "model", 0 }, { "threshold", -20.0f }, { "ratio", 3.0f }, { "knee", 8.0f }, { "attack", 8.0f }, { "release", 120.0f }, { "color", 0.0f } } },
            { "Vocal: Opto + Punch Stack (2nd)", { { "model", 1 }, { "threshold", -14.0f }, { "ratio", 4.0f }, { "attack", 5.0f }, { "release", 60.0f }, { "color", 0.3f } } },
            { "Beat Glue", { { "model", 3 }, { "threshold", -16.0f }, { "ratio", 2.0f }, { "attack", 30.0f }, { "release", 200.0f }, { "autorelease", 1 }, { "schpf", 90.0f } } },
            { "808 Tight", { { "model", 0 }, { "threshold", -18.0f }, { "ratio", 4.0f }, { "attack", 15.0f }, { "release", 120.0f }, { "knee", 3.0f } } },
            { "Parallel Smash", { { "model", 1 }, { "threshold", -38.0f }, { "ratio", 20.0f }, { "attack", 1.0f }, { "release", 60.0f }, { "mix", 0.35f }, { "color", 0.6f } } },
            { "Adlibs: Squash", { { "model", 1 }, { "threshold", -32.0f }, { "ratio", 12.0f }, { "attack", 1.0f }, { "release", 70.0f }, { "color", 0.5f } } } });
        start (900, 860);
    }

private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (190);
        vu.setBounds (top.removeFromLeft (300)); top.removeFromLeft (10);
        bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10);
        transfer.setBounds (top);
        r.removeFromTop (10);
        auto row = r.removeFromTop (62); model.setBounds (row.removeFromLeft (row.getWidth() - 300)); row.removeFromLeft (16);
        autoRel.setBounds (row.removeFromLeft (138).withTrimmedTop (18).withHeight (38)); row.removeFromLeft (8);
        autoGain.setBounds (row.withTrimmedTop (18).withHeight (38));
        r.removeFromTop (8);
        grid (r.removeFromTop (r.getHeight() * 56 / 100), { &threshold, &ratio, &attack, &release, &makeup }, 5);
        grid (r.reduced (60, 0), { &knee, &mix, &schpf, &color }, 4);
    }
    void tick() override
    {
        const bool on = active(); const float gr = on ? proc.engine.getReductionDb() : 0.0f;
        vu.set (gr, proc.engine.getOutputPeak()); bars.set (proc.engine.getInputPeak(), proc.engine.getOutputPeak());
        auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        transfer.set (raw (CompProcessor::kThreshold), raw (CompProcessor::kRatio), proc.engine.effectiveKnee(), 20.0f * std::log10 (proc.engine.getInputPeak() + 1.0e-6f), gr, on);
        makeup.setEnabled (true);
        static const char* what[4] = { "Clean: modern VCA, exactly by the numbers.", "Punch: FET, fast and biting. Great on rap vocals.", "Opto: slow and smooth, releases like a real leveller.", "Glue: bus compressor, holds a beat or a mix together." };
        const int m = juce::jlimit (0, 3, (int) raw (CompProcessor::kModel));
        setStatus (! on ? "Bypassed." : gr > 12.0f ? "Working very hard (" + juce::String (gr, 1) + " dB). Fine for parallel, a lot for a vocal." : what[m], on && gr > 12.0f);
    }

    CompProcessor& proc;
    BigKnob& threshold; BigKnob& ratio; BigKnob& attack; BigKnob& release; BigKnob& makeup; BigKnob& knee; BigKnob& mix; BigKnob& schpf; BigKnob& color;
    PillGroup& model; juce::TextButton& autoRel; juce::TextButton& autoGain;
    VuMeter vu; TransferView transfer; LevelBars bars;
};

juce::AudioProcessorEditor* CompProcessor::createEditor() { return new CompEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new CompProcessor(); }

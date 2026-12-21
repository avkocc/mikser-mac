// Verb – Mikser Reverb 2: a vocal-first algorithmic reverb in the spirit of Logic's ChromaVerb. Engine: SpaceEngine.h
// (The first engine, VerbEngine.h, stays for Mikser Paint.)
#include "FatboardKit.h"
#include "SpaceEngine.h"

class VerbProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kType = "type"; static constexpr const char* kDecay = "decay"; static constexpr const char* kSize = "size"; static constexpr const char* kPre = "predelay";
    static constexpr const char* kDamp = "damping"; static constexpr const char* kLowCut = "lowcut"; static constexpr const char* kHighCut = "highcut"; static constexpr const char* kDuck = "duck";
    static constexpr const char* kWidth = "width"; static constexpr const char* kMix = "mix";
    static constexpr const char* kBass = "bass"; static constexpr const char* kMod = "mod"; static constexpr const char* kDiffusion = "diffusion"; static constexpr const char* kFreeze = "freeze";

    // the first three keep their old place, so old sessions open with the room they had
    static constexpr SpaceEngine::Type typeMap[7] = { SpaceEngine::plate, SpaceEngine::room, SpaceEngine::hall, SpaceEngine::vocalPlate, SpaceEngine::chamber, SpaceEngine::ambience, SpaceEngine::darkHall };

    VerbProcessor() : FatboardProcessorBase ("Verb", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kType, "Room", { "Plate", "Room", "Hall", "Vocal Plate", "Chamber", "Ambience", "Dark Hall" }, 3);
        addFloat (l, kDecay, "Decay", 0.2f, 10.0f, 1.6f, [] (float v) { return juce::String (v, v < 3.0f ? 2 : 1) + " s"; }, 1.8f);
        addFloat (l, kSize, "Size", 0.0f, 1.0f, 0.5f, pct);
        addFloat (l, kPre, "Pre-Delay", 0.0f, 250.0f, 25.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, 50.0f);
        addFloat (l, kDamp, "Damp", 0.0f, 1.0f, 0.35f, pct);
        addFloat (l, kLowCut, "Low Cut", 20.0f, 1000.0f, 250.0f, hz, 200.0f);
        addFloat (l, kHighCut, "High Cut", 1000.0f, 20000.0f, 12000.0f, hz, 6000.0f);
        addFloat (l, kDuck, "Duck", 0.0f, 1.0f, 0.4f, pct);
        addFloat (l, kWidth, "Width", 0.0f, 1.5f, 1.0f, pct);
        addFloat (l, kMix, "Mix", 0.0f, 1.0f, 0.2f, pct);
        addFloat (l, kBass, "Bass Decay", 0.3f, 1.5f, 0.7f, [] (float v) { return juce::String (v, 2) + "x"; });
        addFloat (l, kMod, "Movement", 0.0f, 1.0f, 0.4f, pct);
        addFloat (l, kDiffusion, "Density", 0.0f, 1.0f, 0.75f, pct);
        addBool (l, kFreeze, "Freeze", false);
        addBool (l, kActive, "In", true);
        return l;
    }
    SpaceEngine::Params params() const
    {
        SpaceEngine::Params p;
        p.type = typeMap[juce::jlimit (0, 6, (int) value (kType))];
        p.decay = value (kDecay); p.size = value (kSize); p.preDelayMs = value (kPre); p.damping = value (kDamp); p.bass = value (kBass);
        p.lowCut = value (kLowCut); p.highCut = value (kHighCut); p.duck = value (kDuck); p.width = value (kWidth); p.mix = value (kMix);
        p.mod = value (kMod); p.diffusion = value (kDiffusion); p.freeze = isOn (kFreeze);
        p.active = isOn (kActive);       // bypass = Mix 0: the tail that is already ringing dies away instead of being cut
        return p;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr); engine.setParams (params()); }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd; engine.setParams (params());
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    double getTailLengthSeconds() const override { return 12.0; }
    juce::AudioProcessorEditor* createEditor() override;
    SpaceEngine engine;
};

/** ChromaVerb-style picture: how long the room rings at each frequency (the decay map), the parts the wet EQ takes away,
    and the pre-delay / tail shape underneath. Lights up while the room is sounding. */
class DecayMap : public juce::Component
{
public:
    void set (const SpaceEngine::Params& np, float wetPeak, float duckGain)
    {
        live += (juce::jlimit (0.0f, 1.0f, wetPeak * 5.0f) - live) * 0.3f;
        const bool changed = np.decay != p.decay || np.damping != p.damping || np.bass != p.bass || np.lowCut != p.lowCut || np.highCut != p.highCut || np.type != p.type || np.freeze != p.freeze || np.preDelayMs != p.preDelayMs || np.active != p.active || np.mix != p.mix;
        if (changed || std::abs (live - shownLive) > 0.02f || std::abs (duckGain - duck) > 0.01f) { p = np; shownLive = live; duck = duckGain; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 14.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (16.0f, 12.0f);
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        g.setColour (grey); g.drawText ("DECAY ACROSS THE SPECTRUM", cap, juce::Justification::centredLeft, false);
        g.setColour (p.freeze ? acc : duck < 0.9f ? acc : dim);
        g.drawText (p.freeze ? "FROZEN" : duck < 0.9f ? "DUCKED WHILE YOU RAP" : juce::String (p.decay, 1) + " S IN THE MIDS", cap, juce::Justification::centredRight, false);
        in.removeFromTop (6.0f);
        auto plot = in.withTrimmedLeft (26.0f).withTrimmedBottom (14.0f);
        const float maxT = juce::jmax (2.0f, std::ceil (p.decay * 1.25f));
        auto xOf = [&] (float hz) { return plot.getX() + plot.getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); };
        auto yOf = [&] (float t) { return plot.getBottom() - plot.getHeight() * juce::jlimit (0.0f, 1.0f, t / maxT); };
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        { g.setColour (line); g.fillRect (xOf (f), plot.getY(), 1.0f, plot.getHeight()); g.setColour (grey.withAlpha (0.7f));
          g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), juce::Rectangle<float> (xOf (f) - 16, plot.getBottom() + 2, 32, 12), juce::Justification::centred, false); }
        for (float t = 1.0f; t < maxT; t += maxT > 6 ? 2.0f : 1.0f)
        { g.setColour (line); g.fillRect (plot.getX(), yOf (t), plot.getWidth(), 1.0f); g.setColour (grey.withAlpha (0.7f));
          g.drawText (juce::String ((int) t) + "s", juce::Rectangle<float> (in.getX(), yOf (t) - 6, 22, 12), juce::Justification::centredRight, false); }

        // what the wet EQ takes away, greyed out
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (plot.withRight (xOf (juce::jmax (20.0f, p.lowCut))));
        g.fillRect (plot.withLeft (xOf (juce::jmin (20000.0f, p.highCut))));

        juce::Path curve, fill; const int n = 100;
        for (int i = 0; i <= n; ++i)
        {
            const float hz = 20.0f * std::pow (1000.0f, (float) i / n), t = p.freeze ? maxT : SpaceEngine::decayAt (p, hz);
            const float x = xOf (hz), y = yOf (t);
            if (i == 0) { curve.startNewSubPath (x, y); fill.startNewSubPath (x, plot.getBottom()); fill.lineTo (x, y); } else { curve.lineTo (x, y); fill.lineTo (x, y); }
        }
        fill.lineTo (plot.getRight(), plot.getBottom()); fill.closeSubPath();
        const bool on = p.active && p.mix > 0.005f;
        g.setGradientFill (juce::ColourGradient (acc.withAlpha (on ? 0.30f + 0.3f * shownLive : 0.06f), 0, plot.getY(), acc.withAlpha (0.03f), 0, plot.getBottom(), false)); g.fillPath (fill);
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (plot.expanded (2.0f).toNearestInt());
        FatboardLookAndFeel::glowStroke (g, curve, on ? acc : dim, 2.2f, 0.4f + 0.6f * shownLive);
    }
private:
    SpaceEngine::Params p; float live = 0, shownLive = 0, duck = 1;
};

class VerbEditor : public FatboardEditorBase
{
public:
    explicit VerbEditor (VerbProcessor& p)
        : FatboardEditorBase (p, FatboardColours::violet, "Reverb", "DRY WORD.", "WIDE ROOM.", "Pre-Delay keeps the word clear, Duck keeps the room out of the way while you rap. On a send, set Mix to 100 %."),
          proc (p), decay (addKnob (VerbProcessor::kDecay, "Decay")), mix (addKnob (VerbProcessor::kMix, "Mix")), pre (addKnob (VerbProcessor::kPre, "Pre-Delay")), duck (addKnob (VerbProcessor::kDuck, "Duck")),
          size (addKnob (VerbProcessor::kSize, "Size")), damp (addKnob (VerbProcessor::kDamp, "Damp")), bass (addKnob (VerbProcessor::kBass, "Bass")), lowCut (addKnob (VerbProcessor::kLowCut, "Low Cut")),
          highCut (addKnob (VerbProcessor::kHighCut, "High Cut")), width (addKnob (VerbProcessor::kWidth, "Width")), mod (addKnob (VerbProcessor::kMod, "Movement")), density (addKnob (VerbProcessor::kDiffusion, "Density")),
          type (addPills (VerbProcessor::kType, "Room")),
          freeze (addToggle (VerbProcessor::kFreeze, "Freeze", "Hold the room as it is: endless, nothing new comes in. Great for a hook ending."))
    {
        addAndMakeVisible (view); addAndMakeVisible (bars);
        setPresets ({ { "Rap Vocal Plate", { { "type", 3 }, { "decay", 1.4f }, { "predelay", 40.0f }, { "duck", 0.55f }, { "lowcut", 280.0f }, { "highcut", 11000.0f }, { "mix", 0.16f } } },
                      { "Tight Room", { { "type", 1 }, { "decay", 0.6f }, { "predelay", 10.0f }, { "duck", 0.2f }, { "lowcut", 260.0f }, { "highcut", 12000.0f }, { "mix", 0.14f } } },
                      { "Hook Hall", { { "type", 2 }, { "decay", 2.8f }, { "predelay", 60.0f }, { "duck", 0.6f }, { "size", 0.7f }, { "lowcut", 300.0f }, { "highcut", 10000.0f }, { "width", 1.2f }, { "mix", 0.22f } } },
                      { "Dark And Long", { { "type", 6 }, { "decay", 4.5f }, { "predelay", 80.0f }, { "damping", 0.8f }, { "duck", 0.7f }, { "highcut", 4500.0f }, { "mix", 0.2f } } },
                      { "Classic Plate", { { "type", 0 }, { "decay", 2.0f }, { "predelay", 20.0f }, { "duck", 0.3f }, { "mix", 0.2f } } },
                      { "Chamber Warmth", { { "type", 4 }, { "decay", 1.8f }, { "predelay", 25.0f }, { "damping", 0.5f }, { "bass", 0.8f }, { "mix", 0.18f } } },
                      { "Ambience: Just Air", { { "type", 5 }, { "decay", 0.5f }, { "predelay", 5.0f }, { "duck", 0.1f }, { "lowcut", 350.0f }, { "mix", 0.18f } } },
                      { "Adlib Wash", { { "type", 3 }, { "decay", 3.2f }, { "predelay", 20.0f }, { "duck", 0.3f }, { "width", 1.4f }, { "mod", 0.7f }, { "mix", 0.35f } } },
                      { "Send 100 %", { { "type", 3 }, { "decay", 1.8f }, { "predelay", 35.0f }, { "duck", 0.5f }, { "mix", 1.0f } } } });
        start (900, 940);
    }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (170); bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10); view.setBounds (top); r.removeFromTop (8);
        auto pills = r.removeFromTop (62); freeze.setBounds (pills.removeFromRight (110).withTrimmedTop (18).withHeight (38)); pills.removeFromRight (12); type.setBounds (pills);
        r.removeFromTop (6);
        grid (r.removeFromBottom (128), { &size, &damp, &bass, &lowCut, &highCut, &width, &mod, &density }, 8); r.removeFromBottom (4);
        auto right = r.removeFromRight (r.getWidth() * 58 / 100); r.removeFromRight (10);
        const int big = juce::jmin (r.getWidth(), r.getHeight()); decay.setBounds (r.withSizeKeepingCentre (big, big));
        grid (right, { &pre, &duck, &mix }, 3);
    }
    void tick() override
    {
        const bool on = active(); const auto p = proc.params();
        view.set (p, on ? proc.engine.getWetPeak() : 0.0f, on ? proc.engine.getDuckGain() : 1.0f);
        bars.set (proc.engine.getInputPeak(), proc.engine.getOutputPeak());
        static const char* what[7] = { "Plate: dense and bright, the classic studio reverb.", "Room: short and close, like a good booth.", "Hall: long and wide, for hooks and adlibs.",
                                       "Vocal Plate: tight, dense, made for rap vocals.", "Chamber: warm and round, between room and hall.", "Ambience: just air around the voice, almost no tail.", "Dark Hall: big and soft, highs fade fast." };
        setStatus (! on ? "Bypassed." : p.freeze ? "Frozen: the room holds forever, nothing new comes in." : what[juce::jlimit (0, 6, (int) proc.apvts.getRawParameterValue (VerbProcessor::kType)->load())]);
    }
    VerbProcessor& proc; BigKnob& decay; BigKnob& mix; BigKnob& pre; BigKnob& duck; BigKnob& size; BigKnob& damp; BigKnob& bass; BigKnob& lowCut; BigKnob& highCut; BigKnob& width; BigKnob& mod; BigKnob& density;
    PillGroup& type; juce::TextButton& freeze;
    DecayMap view; LevelBars bars;
};
juce::AudioProcessorEditor* VerbProcessor::createEditor() { return new VerbEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VerbProcessor(); }

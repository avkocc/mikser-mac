// Verb – a reverb made for vocals. Engine: VerbEngine.h
#include "FatboardKit.h"
#include "VerbEngine.h"

class VerbProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kType = "type"; static constexpr const char* kDecay = "decay"; static constexpr const char* kSize = "size"; static constexpr const char* kPre = "predelay";
    static constexpr const char* kDamp = "damping"; static constexpr const char* kLowCut = "lowcut"; static constexpr const char* kHighCut = "highcut"; static constexpr const char* kDuck = "duck";
    static constexpr const char* kWidth = "width"; static constexpr const char* kMix = "mix";
    VerbProcessor() : FatboardProcessorBase ("Verb", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addChoice (l, kType, "Room", { "Plate", "Room", "Hall" }, 0);
        addFloat (l, kDecay, "Decay", 0.2f, 10.0f, 1.6f, [] (float v) { return juce::String (v, v < 3.0f ? 2 : 1) + " s"; }, 1.8f);
        addFloat (l, kSize, "Size", 0.0f, 1.0f, 0.5f, pct);
        addFloat (l, kPre, "Pre-Delay", 0.0f, 250.0f, 25.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, 50.0f);
        addFloat (l, kDamp, "Damp", 0.0f, 1.0f, 0.35f, pct);
        addFloat (l, kLowCut, "Low Cut", 20.0f, 1000.0f, 250.0f, hz, 200.0f);
        addFloat (l, kHighCut, "High Cut", 1000.0f, 20000.0f, 12000.0f, hz, 6000.0f);
        addFloat (l, kDuck, "Duck", 0.0f, 1.0f, 0.4f, pct);
        addFloat (l, kWidth, "Width", 0.0f, 1.5f, 1.0f, pct);
        addFloat (l, kMix, "Mix", 0.0f, 1.0f, 0.2f, pct);
        addBool (l, kActive, "In", true);
        return l;
    }
    void push() { engine.setParams ((VerbEngine::Type) juce::jlimit (0, (int) VerbEngine::numTypes - 1, (int) value (kType)), value (kDecay), value (kSize), value (kPre), value (kDamp), value (kLowCut), value (kHighCut), value (kDuck), value (kWidth), isOn (kActive) ? value (kMix) : 0.0f); }
    void prepareToPlay (double sr, int) override { engine.prepare (sr); push(); engine.snap(); engine.reset(); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd; push();          // bypass = Mix 0: the tail that is already ringing dies away instead of being cut
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    double getTailLengthSeconds() const override { return 10.0; }
    juce::AudioProcessorEditor* createEditor() override;
    VerbEngine engine;
};

/** The tail as a picture: the word, the gap of the pre-delay, then how the room dies away – the bright part (thin line) faster than the body. */
class TailView : public juce::Component
{
public:
    void set (float decaySeconds, float preMs, float damping, float mix, float wetPeak, float duckGain, bool on)
    {
        live += (juce::jlimit (0.0f, 1.0f, wetPeak * 5.0f) - live) * 0.3f;
        if (std::abs (decaySeconds - decay) > 0.005f || std::abs (preMs - pre) > 0.5f || std::abs (damping - damp) > 0.004f || std::abs (mix - mx) > 0.004f || std::abs (live - shownLive) > 0.02f || std::abs (duckGain - duck) > 0.01f || on != isOn)
        { decay = decaySeconds; pre = preMs; damp = damping; mx = mix; shownLive = live; duck = duckGain; isOn = on; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (16.0f, 10.0f);
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        const float span = juce::jlimit (1.0f, 12.0f, decay * 1.25f + pre * 0.001f);                 // seconds across the picture
        g.setColour (grey); g.drawText ("THE TAIL", cap, juce::Justification::centredLeft, false);
        g.setColour (duck < 0.9f ? acc : dim); g.drawText (duck < 0.9f ? "DUCKED WHILE YOU RAP" : juce::String (span, 1) + " SECONDS", cap, juce::Justification::centredRight, false);
        in.removeFromTop (4.0f); const float base = in.getBottom() - 1.0f, full = in.getHeight() - 2.0f;
        g.setColour (line); g.fillRect (in.getX(), base, in.getWidth(), 1.0f);
        for (int s = 1; (float) s < span; ++s) g.fillRect (in.getX() + in.getWidth() * (float) s / span, in.getY(), 1.0f, in.getHeight());
        g.setColour (bone); g.fillRoundedRectangle (in.getX(), base - full, 5.0f, full, 2.0f);        // the word
        if (! isOn || mx < 0.005f) return;
        auto X = [&] (float sec) { return in.getX() + in.getWidth() * sec / span; };
        const float t0 = pre * 0.001f, level = (0.35f + 0.65f * std::sqrt (mx)) * (0.45f + 0.55f * duck);
        // 60 dB down after Decay seconds; the picture shows the top 40 dB
        auto curve = [&] (float speed) { juce::Path p; bool first = true; for (int i = 0; i <= 120; ++i) { const float t = (span - t0) * (float) i / 120.0f, db = -60.0f * t / decay * speed, h = juce::jlimit (0.0f, 1.0f, 1.0f + db / 40.0f) * full * level; const float x = X (t0 + t), y = base - h; if (first) { p.startNewSubPath (x, y); first = false; } else p.lineTo (x, y); if (h <= 0.0f) break; } return p; };
        auto body = curve (1.0f); juce::Path fill (body); fill.lineTo (fill.getCurrentPosition().x, base); fill.lineTo (X (t0), base); fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (acc.withAlpha (0.38f + 0.25f * shownLive), 0.0f, in.getY(), acc.withAlpha (0.04f), 0.0f, base, false)); g.fillPath (fill);
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (in.expanded (2.0f).toNearestInt());
        g.setColour (bone.withAlpha (0.55f)); g.strokePath (curve (1.6f + 3.0f * damp), juce::PathStrokeType (1.2f));     // the top of the sound
        FatboardLookAndFeel::glowStroke (g, body, acc, 2.0f, 0.4f + 0.6f * shownLive);
    }
private:
    float decay = 1.6f, pre = 0, damp = 0.5f, mx = 0.2f, live = 0, shownLive = 0, duck = 1; bool isOn = true;
};

class VerbEditor : public FatboardEditorBase
{
public:
    explicit VerbEditor (VerbProcessor& p)
        : FatboardEditorBase (p, FatboardColours::violet, "Reverb", "DRY WORD.", "WIDE ROOM.", "Pre-Delay keeps the word clear, Duck keeps the room out of the way while you rap. On a send, set Mix to 100 %."),
          proc (p), decay (addKnob (VerbProcessor::kDecay, "Decay")), mix (addKnob (VerbProcessor::kMix, "Mix")), pre (addKnob (VerbProcessor::kPre, "Pre-Delay")), duck (addKnob (VerbProcessor::kDuck, "Duck")),
          size (addKnob (VerbProcessor::kSize, "Size")), damp (addKnob (VerbProcessor::kDamp, "Damp")), lowCut (addKnob (VerbProcessor::kLowCut, "Low Cut")), highCut (addKnob (VerbProcessor::kHighCut, "High Cut")),
          width (addKnob (VerbProcessor::kWidth, "Width")), type (addPills (VerbProcessor::kType, "Room"))
    {
        addAndMakeVisible (view); addAndMakeVisible (bars);
        setPresets ({ { "Rap Vocal Plate", { { "type", 0 }, { "decay", 1.4f }, { "predelay", 40.0f }, { "duck", 0.55f }, { "lowcut", 280.0f }, { "highcut", 11000.0f }, { "mix", 0.16f } } },
                      { "Tight Room", { { "type", 1 }, { "decay", 0.6f }, { "predelay", 10.0f }, { "duck", 0.2f }, { "lowcut", 260.0f }, { "highcut", 12000.0f }, { "mix", 0.14f } } },
                      { "Hook Hall", { { "type", 2 }, { "decay", 2.8f }, { "predelay", 60.0f }, { "duck", 0.6f }, { "size", 0.7f }, { "lowcut", 300.0f }, { "highcut", 10000.0f }, { "width", 1.2f }, { "mix", 0.22f } } },
                      { "Dark And Long", { { "type", 2 }, { "decay", 4.5f }, { "predelay", 80.0f }, { "damping", 0.8f }, { "duck", 0.7f }, { "highcut", 4500.0f }, { "mix", 0.2f } } },
                      { "Adlib Wash", { { "type", 0 }, { "decay", 3.2f }, { "predelay", 20.0f }, { "duck", 0.3f }, { "width", 1.4f }, { "mix", 0.35f } } },
                      { "Send 100 %", { { "type", 0 }, { "decay", 1.8f }, { "predelay", 35.0f }, { "duck", 0.5f }, { "mix", 1.0f } } } });
        start (800, 860);
    }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (130); bars.setBounds (top.removeFromRight (64)); top.removeFromRight (10); view.setBounds (top); r.removeFromTop (6);
        type.setBounds (r.removeFromBottom (62).removeFromLeft (420)); r.removeFromBottom (6);
        grid (r.removeFromBottom (150), { &size, &damp, &lowCut, &highCut, &width }, 5); r.removeFromBottom (4);
        auto right = r.removeFromRight (r.getWidth() * 58 / 100); r.removeFromRight (10);
        const int big = juce::jmin (r.getWidth(), r.getHeight()); decay.setBounds (r.withSizeKeepingCentre (big, big));
        grid (right, { &pre, &duck, &mix }, 3);
    }
    void tick() override
    {
        const bool on = active(); auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        view.set (raw (VerbProcessor::kDecay), raw (VerbProcessor::kPre), raw (VerbProcessor::kDamp), raw (VerbProcessor::kMix), on ? proc.engine.getWetPeak() : 0.0f, on ? proc.engine.getDuckGain() : 1.0f, on);
        bars.set (proc.engine.getInputPeak(), proc.engine.getOutputPeak());
        static const char* what[3] = { "Plate: dense and bright, the classic vocal reverb.", "Room: short and close, like a good booth.", "Hall: long and wide, for hooks and adlibs." };
        setStatus (! on ? "Bypassed." : what[juce::jlimit (0, 2, (int) raw (VerbProcessor::kType))]);
    }
    VerbProcessor& proc; BigKnob& decay; BigKnob& mix; BigKnob& pre; BigKnob& duck; BigKnob& size; BigKnob& damp; BigKnob& lowCut; BigKnob& highCut; BigKnob& width; PillGroup& type;
    TailView view; LevelBars bars;
};
juce::AudioProcessorEditor* VerbProcessor::createEditor() { return new VerbEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VerbProcessor(); }

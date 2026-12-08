// Zwilling – makes the double you did not record. Engine: ZwillingEngine.h.
#include "FatboardKit.h"
#include "ZwillingEngine.h"

class ZwillingProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kAmount = "amount"; static constexpr const char* kDetune = "detune"; static constexpr const char* kDelay = "delay"; static constexpr const char* kDrift = "drift";
    static constexpr const char* kWidth = "width"; static constexpr const char* kVoices = "voices"; static constexpr const char* kDirect = "direct";
    ZwillingProcessor() : FatboardProcessorBase ("Zwilling", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, kAmount, "Amount", -60.0f, 3.0f, -8.0f, [] (float v) { return v <= -59.5f ? juce::String ("off") : db (v); }, -14.0f);
        addFloat (l, kDetune, "Detune", 0.0f, 25.0f, 9.0f, [] (float v) { return juce::String (v, 1) + " ct"; });
        addFloat (l, kDelay, "Delay", 8.0f, 45.0f, 18.0f, ms);
        addFloat (l, kDrift, "Drift", 0.0f, 1.0f, 0.4f, pct);
        addFloat (l, kWidth, "Width", 0.0f, 1.0f, 1.0f, pct);
        addChoice (l, kVoices, "Twins", { "2", "4" }, 0);
        addBool (l, kDirect, "Direct", true);
        addBool (l, kActive, "In", true);
        return l;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr); push(); engine.reset(); }
    double getTailLengthSeconds() const override { return 0.2; }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        if (! isOn (kActive)) { if (wasOn) engine.reset(); wasOn = false; return; }
        wasOn = true; push();
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override;
    ZwillingEngine engine;
private:
    void push() { engine.setParams (value (kAmount), value (kDetune), value (kDelay), value (kDrift), value (kWidth), (int) value (kVoices) == 1, isOn (kDirect)); }
    bool wasOn = true;
};

/** The stage from above: you in the middle, the twins left and right. Higher = tuned up, lower = tuned down, bigger = louder. */
class TwinStage : public juce::Component
{
public:
    void set (float amountDb, float detune, float delayMs, float width, bool four, bool direct, float twinPeak, bool on)
    {
        live += (juce::jlimit (0.0f, 1.0f, twinPeak * 4.0f) - live) * 0.35f;
        if (std::abs (amountDb - amt) > 0.05f || std::abs (detune - det) > 0.05f || std::abs (delayMs - del) > 0.2f || std::abs (width - wid) > 0.004f || four != quad || direct != dir || on != isOn || std::abs (live - shownLive) > 0.02f)
        { amt = amountDb; det = detune; del = delayMs; wid = width; quad = four; dir = direct; isOn = on; shownLive = live; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (16.0f, 10.0f);
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        g.setColour (grey); g.drawText ("L", cap, juce::Justification::centredLeft, false); g.drawText ("R", cap, juce::Justification::centredRight, false);
        g.setColour (dim); g.drawText (isOn ? juce::String (juce::roundToInt (del)) + " MS BEHIND YOU" : juce::String ("BYPASSED"), cap, juce::Justification::centred, false);
        in.removeFromTop (4.0f); g.setColour (line); g.fillRect (in.getX(), in.getCentreY(), in.getWidth(), 1.0f); g.fillRect (in.getCentreX(), in.getY(), 1.0f, in.getHeight());
        const float half = in.getWidth() * 0.5f - 22.0f, loud = juce::jlimit (0.0f, 1.0f, (amt + 30.0f) / 33.0f);
        if (isOn && amt > -59.5f)
            for (int v = 0; v < (quad ? 4 : 2); ++v)
            {
                const auto& d = ZwillingEngine::voices[v]; const float lv = loud * d.level;
                const juce::Point<float> pt (in.getCentreX() + d.pan * wid * half, in.getCentreY() - d.detune * det / 25.0f * (in.getHeight() * 0.5f - 12.0f));
                const float size = 9.0f + 15.0f * lv;
                g.setColour (acc.withAlpha (0.10f + 0.30f * shownLive)); g.fillEllipse (juce::Rectangle<float> (size + 12.0f, size + 12.0f).withCentre (pt));
                g.setColour (acc.withAlpha (0.45f + 0.55f * lv)); g.fillEllipse (juce::Rectangle<float> (size, size).withCentre (pt));
                g.setColour (acc.withAlpha (0.35f)); g.drawLine (in.getCentreX(), in.getCentreY(), pt.x, pt.y, 1.0f);
            }
        const juce::Point<float> me (in.getCentreX(), in.getCentreY());
        if (dir || ! isOn) { g.setColour (bone); g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (me)); }
        else { g.setColour (dim); g.drawEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (me), 1.5f); }
    }
private:
    float amt = 0, det = 0, del = 0, wid = 0, live = 0, shownLive = 0; bool quad = false, dir = true, isOn = true;
};

class ZwillingEditor : public FatboardEditorBase
{
public:
    explicit ZwillingEditor (ZwillingProcessor& p)
        : FatboardEditorBase (p, FatboardColours::rose, "Double", "ONE TAKE.", "SOUNDS LIKE TWO.", "Works best on a mono vocal in a stereo track. Direct off = twins only, for a send. Double-click resets."),
          proc (p), amount (addKnob (ZwillingProcessor::kAmount, "Amount")), detune (addKnob (ZwillingProcessor::kDetune, "Detune")), delay (addKnob (ZwillingProcessor::kDelay, "Delay")),
          drift (addKnob (ZwillingProcessor::kDrift, "Drift")), width (addKnob (ZwillingProcessor::kWidth, "Width")), voices (addPills (ZwillingProcessor::kVoices, "Twins")),
          direct (addToggle (ZwillingProcessor::kDirect, "Direct", "The original voice passes through. Off = twins only"))
    { addAndMakeVisible (mark); addAndMakeVisible (stage); setPresets ({ { "Subtle Thicken", { { "amount", -14.0f }, { "detune", 6.0f }, { "delay", 14.0f }, { "drift", 0.3f } } },
                      { "Classic Double", { { "amount", -8.0f }, { "detune", 9.0f }, { "delay", 18.0f }, { "drift", 0.4f } } },
                      { "Wide Hook", { { "amount", -5.0f }, { "detune", 12.0f }, { "delay", 24.0f }, { "drift", 0.5f }, { "voices", 1.0f } } },
                      { "Adlib Spread", { { "amount", -3.0f }, { "detune", 16.0f }, { "delay", 30.0f }, { "drift", 0.7f }, { "voices", 1.0f } } },
                      { "Send Twins Only", { { "direct", 0.0f }, { "amount", 0.0f }, { "detune", 10.0f }, { "delay", 20.0f } } } });
        start (640, 820); }
private:
    void layout (juce::Rectangle<int> r) override
    {
        stage.setBounds (r.removeFromTop (104)); r.removeFromTop (6);
        auto low = r.removeFromBottom (62); voices.setBounds (low.removeFromLeft (200)); mark.setBounds (low.removeFromRight (40).withTrimmedTop (18).withSizeKeepingCentre (30, 30)); low.removeFromRight (14);
        direct.setBounds (low.removeFromRight (120).withTrimmedTop (18).withHeight (38)); r.removeFromBottom (10);
        auto right = r.removeFromRight (270); r.removeFromRight (10);
        const int big = juce::jmin (r.getWidth(), r.getHeight()); amount.setBounds (r.withSizeKeepingCentre (big, big));
        grid (right, { &detune, &delay, &drift, &width }, 2);
    }
    void tick() override
    {
        mark.setActivity (active() ? juce::jlimit (0.0f, 1.0f, proc.engine.getTwinPeak() * 4.0f) : 0.0f);
        const bool d = proc.apvts.getRawParameterValue (ZwillingProcessor::kDirect)->load() > 0.5f;
        auto raw = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        stage.set (raw (ZwillingProcessor::kAmount), raw (ZwillingProcessor::kDetune), raw (ZwillingProcessor::kDelay), raw (ZwillingProcessor::kWidth), (int) raw (ZwillingProcessor::kVoices) == 1, d, active() ? proc.engine.getTwinPeak() : 0.0f, active());
        setStatus (! active() ? "Bypassed." : d ? "Left twin tuned down, right twin tuned up, both a little late." : "Twins only: the original voice is not passing through.", ! d && active());
    }
    ZwillingProcessor& proc; BigKnob& amount; BigKnob& detune; BigKnob& delay; BigKnob& drift; BigKnob& width; PillGroup& voices; juce::TextButton& direct; ActivityMark mark; TwinStage stage;
};
juce::AudioProcessorEditor* ZwillingProcessor::createEditor() { return new ZwillingEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ZwillingProcessor(); }

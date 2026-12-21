// Glut – saturation with a focus. Engine: GlutEngine.h, run at 4x the project rate.
#include "FatboardKit.h"
#include "GlutEngine.h"
#include <juce_dsp/juce_dsp.h>

class GlutProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kTone = "tone"; static constexpr const char* kCleanLows = "cleanLows";
    static constexpr const char* kDrive = "drive"; static constexpr const char* kType = "type"; static constexpr const char* kFocus = "focus"; static constexpr const char* kMix = "mix"; static constexpr const char* kOutput = "output";
    GlutProcessor() : FatboardProcessorBase ("Glut", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        addFloat (l, kDrive, "Drive", 0.0f, 1.0f, 0.25f, pct);
        addChoice (l, kType, "Type", { "Tube", "Transistor", "Tape" }, 0);
        addFloat (l, kFocus, "Focus", -1.0f, 1.0f, 0.0f, [] (float v) { const int p = juce::roundToInt (std::abs (v) * 100.0f); return p < 3 ? juce::String ("even") : (v < 0 ? "low " : "high ") + juce::String (p) + " %"; });
        addFloat (l, kMix, "Mix", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, kOutput, "Output", -18.0f, 12.0f, 0.0f, db);
        addFloat (l, kTone, "Tone", -1.0f, 1.0f, 0.0f, [] (float v) { const int p = juce::roundToInt (std::abs (v) * 100.0f); return p < 3 ? juce::String ("flat") : (v < 0 ? "dark " : "bright ") + juce::String (p) + " %"; });
        addFloat (l, kCleanLows, "Clean Lows", 20.0f, 400.0f, 20.0f, [] (float v) { return v < 20.5f ? juce::String ("off") : hz (v); }, 110.0f);
        addBool (l, kActive, "In", true);
        return l;
    }
    void prepareToPlay (double sr, int block) override
    {
        const int ch = juce::jmax (1, getMainBusNumOutputChannels());
        os = std::make_unique<juce::dsp::Oversampling<float>> ((size_t) ch, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
        os->initProcessing ((size_t) block); setLatencySamples ((int) std::lround (os->getLatencyInSamples()));
        engine.prepare (sr * 4.0, ch); push(); engine.reset();
    }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        if (! os) return;
        juce::dsp::AudioBlock<float> block (b.getArrayOfWritePointers(), (size_t) juce::jmin (2, b.getNumChannels()), (size_t) b.getNumSamples());
        auto up = os->processSamplesUp (block);                                    // always running, so bypass keeps the same latency and never clicks
        if (isOn (kActive))
        {
            push(); float* ch[2] = { up.getChannelPointer (0), up.getNumChannels() > 1 ? up.getChannelPointer (1) : nullptr };
            engine.process (ch, (int) up.getNumChannels(), (int) up.getNumSamples());
        }
        os->processSamplesDown (block);
    }
    juce::AudioProcessorEditor* createEditor() override;
    GlutEngine engine;
private:
    void push() { engine.setExtras (value (kTone), value (kCleanLows)); engine.setParams (value (kDrive), (GlutEngine::Type) juce::jlimit (0, 2, (int) value (kType)), value (kFocus), value (kMix), value (kOutput)); }
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
};

/** The bend of the circuit: level in (left to right) against level out, and a dot where the voice is right now. */
class CurveGlow : public juce::Component
{
public:
    void set (int typeIndex, float driveAmount, float inPeak, float colour)
    {
        level = juce::jmax (inPeak, level * 0.86f); heat += (juce::jlimit (0.0f, 1.0f, colour * 5.0f) - heat) * 0.3f;
        if (typeIndex != type || std::abs (driveAmount - drive) > 0.002f || std::abs (level - shownLevel) > 0.004f || std::abs (heat - shownHeat) > 0.02f) { type = typeIndex; drive = driveAmount; shownLevel = level; shownHeat = heat; repaint(); }
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (14.0f, 12.0f);
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        g.setColour (grey); g.drawText ("THE BEND", cap, juce::Justification::centredLeft, false);
        g.setColour (dim); g.drawText ("IN  >", cap, juce::Justification::centredRight, false); in.removeFromTop (6.0f);
        const float top = 1.0f;                                                   // full scale at the right / top edge
        auto X = [&] (float v) { return in.getX() + in.getWidth() * (0.5f + 0.5f * v / top); };
        auto Y = [&] (float v) { return in.getCentreY() - in.getHeight() * 0.5f * juce::jlimit (-1.0f, 1.0f, v / top); };
        g.setColour (line); g.fillRect (in.getX(), in.getCentreY(), in.getWidth(), 1.0f); g.fillRect (in.getCentreX(), in.getY(), 1.0f, in.getHeight());
        juce::Path straight; straight.startNewSubPath (X (-top), Y (-top)); straight.lineTo (X (top), Y (top));
        const float dash[2] = { 3.0f, 4.0f }; juce::Path dashed; juce::PathStrokeType (1.0f).createDashedStroke (dashed, straight, dash, 2); g.setColour (dim.withAlpha (0.7f)); g.fillPath (dashed);
        const auto t = (GlutEngine::Type) juce::jlimit (0, 2, type); juce::Path curve;
        for (int i = 0; i <= 96; ++i) { const float x = -top + 2.0f * top * (float) i / 96.0f, y = GlutEngine::curveAt (x, t, drive); if (i == 0) curve.startNewSubPath (X (x), Y (y)); else curve.lineTo (X (x), Y (y)); }
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (in.expanded (2.0f).toNearestInt());
        FatboardLookAndFeel::glowStroke (g, curve, acc, 2.2f, 0.35f + 0.65f * shownHeat);
        // what the bend adds at the level the voice has right now: 2nd to 6th harmonic, in dB under the note itself
        {
            const float amp = juce::jlimit (0.02f, 1.0f, shownLevel > 0.003f ? shownLevel : 0.25f); float re[7] {}, im[7] {};
            for (int j = 0; j < 64; ++j) { const float ph = 6.2831853f * ((float) j + 0.5f) / 64.0f, y = GlutEngine::curveAt (amp * std::sin (ph), t, drive); for (int h = 1; h <= 6; ++h) { re[h] += y * std::cos ((float) h * ph); im[h] += y * std::sin ((float) h * ph); } }
            const float base = std::sqrt (re[1] * re[1] + im[1] * im[1]) + 1.0e-9f; const float bw = 7.0f, x0 = in.getRight() - 5.0f * (bw + 4.0f);
            g.setFont (FatboardLookAndFeel::body (8.5f));
            for (int h = 2; h <= 6; ++h)
            {
                const float db = 20.0f * std::log10 (std::sqrt (re[h] * re[h] + im[h] * im[h]) / base + 1.0e-6f), f = juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 60.0f), x = x0 + (float) (h - 2) * (bw + 4.0f), hMax = in.getHeight() * 0.36f;
                g.setColour (line); g.fillRoundedRectangle (x, in.getBottom() - hMax - 12.0f, bw, hMax, 3.0f);
                g.setColour (acc.withAlpha (0.45f + 0.55f * f)); g.fillRoundedRectangle (x, in.getBottom() - 12.0f - hMax * f, bw, hMax * f, 3.0f);
                g.setColour (dim); g.drawText (juce::String (h), juce::Rectangle<float> (x - 3.0f, in.getBottom() - 11.0f, bw + 6.0f, 11.0f), juce::Justification::centred, false);
            }
        }
        if (shownLevel > 0.003f)
            for (float sgn : { -1.0f, 1.0f })
            {
                const float x = sgn * juce::jmin (top, shownLevel), y = GlutEngine::curveAt (x, t, drive); const juce::Point<float> pt (X (x), Y (y));
                g.setColour (acc.withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (pt));
                g.setColour (bone); g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (pt));
            }
    }
private:
    int type = 0; float drive = -1.0f, level = 0.0f, shownLevel = 0.0f, heat = 0.0f, shownHeat = 0.0f;
};

class GlutEditor : public FatboardEditorBase
{
public:
    explicit GlutEditor (GlutProcessor& p)
        : FatboardEditorBase (p, FatboardColours::red, "Drive", "CLEAN IN.", "GLOWING OUT.", "The level stays put while you turn Drive: what you hear is colour, not volume. Double-click resets."),
          proc (p), drive (addKnob (GlutProcessor::kDrive, "Drive")), focus (addKnob (GlutProcessor::kFocus, "Focus")), mix (addKnob (GlutProcessor::kMix, "Mix")), output (addKnob (GlutProcessor::kOutput, "Output")),
          tone (addKnob (GlutProcessor::kTone, "Tone")), cleanLows (addKnob (GlutProcessor::kCleanLows, "Clean Lows")),
          type (addPills (GlutProcessor::kType, "Type"))
    { addAndMakeVisible (mark); addAndMakeVisible (curve); addAndMakeVisible (bars); setPresets ({ { "Vocal Warmth", { { "drive", 0.2f }, { "type", 0.0f } } },
                      { "Presence Bite", { { "drive", 0.35f }, { "type", 1.0f }, { "focus", 0.5f }, { "tone", 0.15f }, { "cleanLows", 150.0f } } },
                      { "Tape Smooth", { { "drive", 0.4f }, { "type", 2.0f }, { "focus", -0.2f }, { "tone", -0.15f } } },
                      { "808 Growl", { { "drive", 0.6f }, { "type", 1.0f }, { "focus", -0.6f }, { "cleanLows", 60.0f } } },
                      { "Parallel Dirt", { { "drive", 0.85f }, { "type", 1.0f }, { "mix", 0.3f }, { "cleanLows", 200.0f } } } });
        start (800, 800); }
private:
    void layout (juce::Rectangle<int> r) override
    {
        auto low = r.removeFromBottom (62); mark.setBounds (low.removeFromRight (40).withTrimmedTop (18).withSizeKeepingCentre (30, 30)); low.removeFromRight (14); type.setBounds (low.removeFromLeft (400)); r.removeFromBottom (10);
        grid (r.removeFromBottom (150), { &focus, &tone, &cleanLows, &mix, &output }, 5); r.removeFromBottom (6);
        bars.setBounds (r.removeFromRight (64)); r.removeFromRight (10);
        curve.setBounds (r.removeFromRight (juce::jmin (330, r.getHeight() + 40))); r.removeFromRight (14);
        const int big = juce::jmin (r.getWidth(), r.getHeight()); drive.setBounds (r.withSizeKeepingCentre (big, big));
    }
    void tick() override
    {
        bars.set (proc.engine.getInputPeak(), proc.engine.getOutputPeak());
        mark.setActivity (active() ? juce::jlimit (0.0f, 1.0f, proc.engine.getColourPeak() * 5.0f) : 0.0f);
        curve.set ((int) proc.apvts.getRawParameterValue (GlutProcessor::kType)->load(), active() ? proc.apvts.getRawParameterValue (GlutProcessor::kDrive)->load() : 0.0f, active() ? proc.engine.getInputPeak() : 0.0f, active() ? proc.engine.getColourPeak() : 0.0f);
        static const char* what[3] = { "Tube: warm and thick, the octave above gets added.", "Transistor: forward and gritty, bites in the mids.", "Tape: round and smooth, loud highs get squeezed." };
        setStatus (! active() ? "Bypassed." : what[juce::jlimit (0, 2, (int) proc.apvts.getRawParameterValue (GlutProcessor::kType)->load())]);
    }
    GlutProcessor& proc; BigKnob& drive; BigKnob& focus; BigKnob& mix; BigKnob& output; BigKnob& tone; BigKnob& cleanLows; PillGroup& type; ActivityMark mark; CurveGlow curve; LevelBars bars;
};
juce::AudioProcessorEditor* GlutProcessor::createEditor() { return new GlutEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GlutProcessor(); }

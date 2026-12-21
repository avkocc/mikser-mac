// Mikser Multiband – four band compressor (like Logic's Multipressor) for the master, a beat or an 808. Engine: MultiEngine.h
#include "FatboardKit.h"
#include "MultiEngine.h"

namespace MultiIds
{
    inline juce::String x (int k)       { return "x" + juce::String (k + 1); }
    inline juce::String id (int b, const char* what) { return "b" + juce::String (b + 1) + "_" + what; }
    static constexpr const char* output = "output";
    static constexpr const char* bandName[MultiEngine::numBands] = { "Low", "Low Mid", "High Mid", "High" };
    inline juce::Colour colour (int b) { static const juce::uint32 c[4] = { 0xFFFF6B6B, 0xFFFFC145, 0xFF4DD4AC, 0xFF5AA9FF }; return juce::Colour (c[b]); }
}

class MultiProcessor : public FatboardProcessorBase
{
public:
    MultiProcessor() : FatboardProcessorBase ("MikserMulti", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l;
        const float xDef[3] = { 120.0f, 800.0f, 5000.0f }, xLo[3] = { 30.0f, 150.0f, 1500.0f }, xHi[3] = { 500.0f, 4000.0f, 16000.0f }, xMid[3] = { 120.0f, 800.0f, 5000.0f };
        const char* xName[3] = { "Split Low", "Split Mid", "Split High" };
        for (int k = 0; k < 3; ++k) addFloat (l, MultiIds::x (k).toRawUTF8(), xName[k], xLo[k], xHi[k], xDef[k], hz, xMid[k]);
        for (int b = 0; b < MultiEngine::numBands; ++b)
        {
            const auto n = juce::String (MultiIds::bandName[b]) + " ";
            auto add = [&] (const char* what, const juce::String& name, float lo, float hi, float def, std::function<juce::String (float)> txt, float centre = 0.0f)
            { juce::NormalisableRange<float> r (lo, hi, 0.0f); if (centre > lo && centre < hi) r.setSkewForCentre (centre);
              l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { MultiIds::id (b, what), 1 }, n + name, r, def, juce::AudioParameterFloatAttributes().withStringFromValueFunction ([txt] (float v, int) { return txt (v); }))); };
            add ("thr", "Threshold", -60.0f, 0.0f, -18.0f, db);
            add ("ratio", "Ratio", 1.0f, 10.0f, 1.0f, [] (float v) { return juce::String (v, 1) + " : 1"; }, 2.5f);
            add ("gain", "Gain", -12.0f, 12.0f, 0.0f, db);
            add ("att", "Attack", 0.5f, 200.0f, b == 0 ? 30.0f : b == 1 ? 20.0f : 10.0f, ms, 20.0f);
            add ("rel", "Release", 10.0f, 2000.0f, b == 0 ? 250.0f : b == 1 ? 180.0f : 120.0f, ms, 200.0f);
            l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { MultiIds::id (b, "solo"), 1 }, n + "Solo", false));
            l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { MultiIds::id (b, "byp"), 1 }, n + "Bypass", false));
        }
        addFloat (l, MultiIds::output, "Output", -12.0f, 12.0f, 0.0f, db);
        addBool (l, kActive, "In", true);
        return l;
    }
    float raw (const juce::String& id) const { return apvts.getRawParameterValue (id)->load(); }
    MultiEngine::Params params() const
    {
        MultiEngine::Params p;
        for (int k = 0; k < 3; ++k) p.xover[(size_t) k] = raw (MultiIds::x (k));
        for (int b = 0; b < MultiEngine::numBands; ++b)
        {
            auto& bp = p.band[(size_t) b];
            bp.thresholdDb = raw (MultiIds::id (b, "thr")); bp.ratio = raw (MultiIds::id (b, "ratio")); bp.gainDb = raw (MultiIds::id (b, "gain"));
            bp.attackMs = raw (MultiIds::id (b, "att")); bp.releaseMs = raw (MultiIds::id (b, "rel"));
            bp.solo = raw (MultiIds::id (b, "solo")) > 0.5f; bp.bypass = raw (MultiIds::id (b, "byp")) > 0.5f;
        }
        p.outputDb = raw (MultiIds::output); p.active = isOn (kActive);
        return p;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr); engine.setParams (params()); }
    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd; engine.setParams (params());
        const int ch = juce::jmin (2, b.getNumChannels()), n = b.getNumSamples();
        inPeak.store (b.getMagnitude (0, n));
        engine.process (b.getArrayOfWritePointers(), ch, n);
        outPeak.store (b.getMagnitude (0, n));
    }
    juce::AudioProcessorEditor* createEditor() override;
    MultiEngine engine; std::atomic<float> inPeak { 0 }, outPeak { 0 };
};

//==============================================================================
/** The four bands over the frequency range: drag the split lines; each band shows how hard it works right now. */
class BandsView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit BandsView (MultiProcessor& p) : proc (p) { setTooltip ("Drag the lines between the bands to move the splits. Click a band: solo it while you hold the mouse."); }
    void tick()
    {
        for (int b = 0; b < 4; ++b) { const float g = proc.engine.getReductionDb (b); gr[b] = juce::jmax (g, gr[b] - 0.4f); const float lv = proc.engine.getBandLevel (b); lvl[b] = juce::jmax (lv, lvl[b] * 0.9f); }
        repaint();
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 14.0f);
        plot = r.reduced (16.0f, 14.0f).withTrimmedBottom (14.0f);
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        { const float x = xOf (f); g.setColour (line); g.fillRect (x, plot.getY(), 1.0f, plot.getHeight()); g.setColour (grey.withAlpha (0.7f));
          g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 18, plot.getBottom() + 2, 36, 12), juce::Justification::centred, false); }
        const bool on = proc.apvts.getRawParameterValue (FatboardProcessorBase::kActive)->load() > 0.5f;
        float edges[5] = { plot.getX(), xOf (proc.raw (MultiIds::x (0))), xOf (proc.raw (MultiIds::x (1))), xOf (proc.raw (MultiIds::x (2))), plot.getRight() };
        for (int b = 0; b < 4; ++b)
        {
            auto col = juce::Rectangle<float> (edges[b], plot.getY(), edges[b + 1] - edges[b], plot.getHeight()); const auto c = MultiIds::colour (b);
            const bool byp = proc.raw (MultiIds::id (b, "byp")) > 0.5f, solo = proc.raw (MultiIds::id (b, "solo")) > 0.5f;
            g.setColour (c.withAlpha (byp ? 0.03f : 0.08f)); g.fillRect (col.reduced (1.0f, 0));
            // level from the bottom, gain reduction hanging from the top
            const float lvDb = 20.0f * std::log10 (lvl[b] + 1.0e-6f), lf = juce::jlimit (0.0f, 1.0f, (lvDb + 60.0f) / 60.0f);
            g.setColour (c.withAlpha (0.20f)); g.fillRect (col.reduced (col.getWidth() * 0.3f, 0).withTop (col.getBottom() - col.getHeight() * 0.75f * lf));
            const float gf = juce::jlimit (0.0f, 1.0f, gr[b] / 18.0f);
            if (on && ! byp && gf > 0.002f) { auto bar = col.reduced (col.getWidth() * 0.22f, 0).withHeight (col.getHeight() * gf); g.setColour (c.withAlpha (0.85f)); g.fillRoundedRectangle (bar, 3.0f); }
            g.setColour (byp ? dim : c); g.setFont (FatboardLookAndFeel::displayBold (10.0f));
            g.drawText (juce::String (MultiIds::bandName[b]).toUpperCase() + (solo ? "  S" : byp ? "  OFF" : ""), col.withTop (col.getBottom() - 34.0f).withHeight (14.0f), juce::Justification::centred, false);
            g.setColour (bone); g.setFont (FatboardLookAndFeel::display (14.0f));
            g.drawText (gr[b] > 0.05f && on && ! byp ? "-" + juce::String (gr[b], 1) + " dB" : juce::String ("0.0 dB"), col.withTop (col.getBottom() - 20.0f), juce::Justification::centred, false);
        }
        for (int k = 1; k <= 3; ++k)
        {
            juce::Path p; p.startNewSubPath (edges[k], plot.getY()); p.lineTo (edges[k], plot.getBottom());
            FatboardLookAndFeel::glowStroke (g, p, k - 1 == dragging ? bone : FatboardLookAndFeel::accentOf (*this), 1.6f, 0.6f);
            g.setColour (bone); g.fillRoundedRectangle (juce::Rectangle<float> (8.0f, 22.0f).withCentre ({ edges[k], plot.getY() + 14.0f }), 3.0f);
        }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragging = -1;
        for (int k = 0; k < 3; ++k) if (std::abs (e.position.x - xOf (proc.raw (MultiIds::x (k)))) < 8.0f) dragging = k;
        if (dragging >= 0) { proc.apvts.getParameter (MultiIds::x (dragging))->beginChangeGesture(); return; }
        // hold to solo a band
        for (int b = 0; b < 4; ++b) if (bandAt (e.position.x) == b) { soloing = b; setBool (MultiIds::id (b, "solo"), true); }
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0) return;
        auto* p = proc.apvts.getParameter (MultiIds::x (dragging));
        p->setValueNotifyingHost (p->convertTo0to1 (hzOfX (juce::jlimit (plot.getX(), plot.getRight(), e.position.x))));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (dragging >= 0) proc.apvts.getParameter (MultiIds::x (dragging))->endChangeGesture();
        if (soloing >= 0) setBool (MultiIds::id (soloing, "solo"), false);
        dragging = soloing = -1;
    }
    void mouseMove (const juce::MouseEvent& e) override
    {
        bool near = false; for (int k = 0; k < 3; ++k) near = near || std::abs (e.position.x - xOf (proc.raw (MultiIds::x (k)))) < 8.0f;
        setMouseCursor (near ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor);
    }
private:
    MultiProcessor& proc; juce::Rectangle<float> plot; float gr[4] {}, lvl[4] {}; int dragging = -1, soloing = -1;
    float xOf (float hz) const { return plot.getX() + plot.getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); }
    float hzOfX (float x) const { return 20.0f * std::pow (1000.0f, (x - plot.getX()) / plot.getWidth()); }
    int bandAt (float x) const { int b = 0; for (int k = 0; k < 3; ++k) if (x > xOf (proc.raw (MultiIds::x (k)))) b = k + 1; return b; }
    void setBool (const juce::String& id, bool v) { auto* p = proc.apvts.getParameter (id); p->beginChangeGesture(); p->setValueNotifyingHost (v ? 1.0f : 0.0f); p->endChangeGesture(); }
};

class MultiEditor : public FatboardEditorBase
{
public:
    explicit MultiEditor (MultiProcessor& p)
        : FatboardEditorBase (p, FatboardColours::mint, "Multiband", "FOUR BANDS.", "ONE MIX.", "Hold a band in the picture to hear it alone. Drag the lines to move the splits. Start with Ratio 2 and small moves."),
          proc (p), bands (p), output (addKnob (MultiIds::output, "Output"))
    {
        addAndMakeVisible (bands); addAndMakeVisible (bars);
        for (int b = 0; b < MultiEngine::numBands; ++b)
        {
            auto& c = cols[(size_t) b];
            c.thr = &addKnob (MultiIds::id (b, "thr").toRawUTF8(), "Thresh"); c.ratio = &addKnob (MultiIds::id (b, "ratio").toRawUTF8(), "Ratio");
            c.gain = &addKnob (MultiIds::id (b, "gain").toRawUTF8(), "Gain"); c.att = &addKnob (MultiIds::id (b, "att").toRawUTF8(), "Attack"); c.rel = &addKnob (MultiIds::id (b, "rel").toRawUTF8(), "Release");
            c.solo = &addToggle (MultiIds::id (b, "solo").toRawUTF8(), "Solo", "Hear only this band");
            c.byp = &addToggle (MultiIds::id (b, "byp").toRawUTF8(), "Off", "Band passes untouched");
        }
        setPresets ({
            { "Master: Gentle Glue", { { "b1_thr", -24.0f }, { "b1_ratio", 1.6f }, { "b2_thr", -22.0f }, { "b2_ratio", 1.5f }, { "b3_thr", -24.0f }, { "b3_ratio", 1.5f }, { "b4_thr", -26.0f }, { "b4_ratio", 1.6f } } },
            { "Master: Tame The Low End", { { "x1", 110.0f }, { "b1_thr", -26.0f }, { "b1_ratio", 3.0f }, { "b1_att", 30.0f }, { "b1_rel", 200.0f } } },
            { "Beat: Hold The 808", { { "x1", 90.0f }, { "b1_thr", -22.0f }, { "b1_ratio", 4.0f }, { "b1_att", 15.0f }, { "b1_rel", 150.0f }, { "b1_gain", 1.0f } } },
            { "De-Harsh The Top", { { "x3", 6000.0f }, { "b4_thr", -32.0f }, { "b4_ratio", 3.0f }, { "b4_att", 2.0f }, { "b4_rel", 80.0f } } },
            { "Vocal: Smooth Multiband", { { "x1", 200.0f }, { "x2", 1200.0f }, { "x3", 6500.0f }, { "b1_thr", -28.0f }, { "b1_ratio", 2.5f }, { "b2_thr", -24.0f }, { "b2_ratio", 2.0f }, { "b4_thr", -30.0f }, { "b4_ratio", 3.0f }, { "b4_att", 1.5f } } },
            { "Loud And Even", { { "b1_thr", -30.0f }, { "b1_ratio", 3.0f }, { "b2_thr", -28.0f }, { "b2_ratio", 3.0f }, { "b3_thr", -28.0f }, { "b3_ratio", 3.0f }, { "b4_thr", -30.0f }, { "b4_ratio", 3.0f }, { "output", 3.0f } } } });
        start (1100, 840);
    }
private:
    struct Col { BigKnob* thr = nullptr; BigKnob* ratio = nullptr; BigKnob* gain = nullptr; BigKnob* att = nullptr; BigKnob* rel = nullptr; juce::TextButton* solo = nullptr; juce::TextButton* byp = nullptr; };
    void layout (juce::Rectangle<int> r) override
    {
        auto top = r.removeFromTop (230);
        auto side = top.removeFromRight (200); bars.setBounds (side.removeFromRight (64)); side.removeFromRight (6); output.setBounds (side.withSizeKeepingCentre (side.getWidth(), side.getWidth()));
        top.removeFromRight (10); bands.setBounds (top);
        r.removeFromTop (12);
        const int w = r.getWidth() / MultiEngine::numBands;
        for (int b = 0; b < MultiEngine::numBands; ++b)
        {
            auto col = r.removeFromLeft (w).reduced (8, 0); auto& c = cols[(size_t) b];
            auto buttons = col.removeFromTop (34); c.solo->setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (3, 0)); c.byp->setBounds (buttons.reduced (3, 0));
            col.removeFromTop (6);
            auto big = col.removeFromTop (col.getHeight() * 55 / 100); grid (big, { c.thr, c.ratio }, 2);
            grid (col, { c.gain, c.att, c.rel }, 3);
        }
    }
    void paintContent (juce::Graphics& g, juce::Rectangle<int> r) override
    {
        // a coloured line on top of each band's column
        r.removeFromTop (242); const int w = r.getWidth() / MultiEngine::numBands;
        for (int b = 0; b < MultiEngine::numBands; ++b) { auto col = r.removeFromLeft (w).reduced (14, 0); g.setColour (MultiIds::colour (b).withAlpha (0.9f)); g.fillRoundedRectangle (col.toFloat().withHeight (3.0f).translated (0, -6), 1.5f); }
    }
    void tick() override
    {
        bands.tick(); bars.set (proc.inPeak.load(), proc.outPeak.load());
        if (! active()) { setStatus ("Bypassed."); return; }
        float most = 0; int which = 0; for (int b = 0; b < 4; ++b) if (proc.engine.getReductionDb (b) > most) { most = proc.engine.getReductionDb (b); which = b; }
        setStatus (most < 0.1f ? "All bands relaxed." : juce::String (MultiIds::bandName[which]) + " is working most: " + juce::String (most, 1) + " dB.", most > 8.0f);
    }
    MultiProcessor& proc; BandsView bands; BigKnob& output; LevelBars bars; std::array<Col, MultiEngine::numBands> cols {};
};

juce::AudioProcessorEditor* MultiProcessor::createEditor() { return new MultiEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new MultiProcessor(); }

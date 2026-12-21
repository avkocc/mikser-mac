#pragma once
#include <array>
#include <juce_audio_processors/juce_audio_processors.h>
#include "FatboardLookAndFeel.h"
#include "FatboardWidgets.h"
#include <functional>

// ============================================================================
//  The parts every simple Fatboard effect shares: a processor that only has to
//  describe its knobs and process audio, and an editor that only has to place them.
// ============================================================================
namespace FatboardColours
{
    const juce::Colour red   { 0xFFFF4D4D };   // Glut
    const juce::Colour amber { 0xFFFFB020 };   // Echo
    const juce::Colour sky   { 0xFF5AA9FF };   // Ton
    const juce::Colour rose  { 0xFFFF8FB1 };   // Zwilling
}

class FatboardProcessorBase : public juce::AudioProcessor
{
public:
    FatboardProcessorBase (const juce::String& stateId, juce::AudioProcessorValueTreeState::ParameterLayout layout)
        : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, stateId, std::move (layout)) {}
    /** For an instrument: no audio input, MIDI in. */
    FatboardProcessorBase (const juce::String& stateId, juce::AudioProcessorValueTreeState::ParameterLayout layout, bool isInstrument)
        : AudioProcessor (isInstrument ? BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                       : BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, stateId, std::move (layout)), instrument (isInstrument) {}

    juce::AudioProcessorValueTreeState apvts;
    static constexpr const char* kActive = "active";

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        const auto& out = l.getMainOutputChannelSet();
        if (instrument) return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
        return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo()) && l.getMainInputChannelSet() == out;
    }
    void releaseResources() override {}
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return instrument; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock& d) override { if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, d); }
    void setStateInformation (const void* data, int size) override { if (auto xml = getXmlFromBinary (data, size)) if (xml->hasTagName (apvts.state.getType())) apvts.replaceState (juce::ValueTree::fromXml (*xml)); stateLoaded(); }

protected:
    bool instrument = false;
    virtual void stateLoaded() {}
    float value (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    bool  isOn (const char* id) const { return value (id) > 0.5f; }

    // parameter helpers
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;
    static void addFloat (Layout& l, const char* id, const char* name, float lo, float hi, float def, std::function<juce::String (float)> text, float skewCentre = 0.0f)
    {
        juce::NormalisableRange<float> range (lo, hi, 0.0f); if (skewCentre > lo && skewCentre < hi) range.setSkewForCentre (skewCentre);
        l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def,
                 juce::AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    }
    static void addChoice (Layout& l, const char* id, const char* name, juce::StringArray items, int def) { l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, std::move (items), def)); }
    static void addBool (Layout& l, const char* id, const char* name, bool def) { l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def)); }
    static juce::String pct (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
    static juce::String db (float v)  { if (std::abs (v) < 0.05f) v = 0.0f; return (v > 0.05f ? "+" : "") + juce::String (v, 1) + " dB"; }
    static juce::String ms (float v)  { return v < 10.0f ? juce::String (v, 2) + " ms" : juce::String (juce::roundToInt (v)) + " ms"; }
    static juce::String hz (float v)  { return v >= 1000.0f ? juce::String (v / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }
};

/** Window size for Mikser plugins, remembered per plugin (like Logic's "View" menu in the plugin header). */
struct FatboardZoom
{
    static juce::PropertiesFile& settings()
    {
        static std::unique_ptr<juce::PropertiesFile> f;
        if (f == nullptr)
        {
            juce::PropertiesFile::Options o; o.applicationName = "MikserUI"; o.filenameSuffix = ".settings"; o.folderName = "Mikser"; o.osxLibrarySubFolder = "Application Support";
            f = std::make_unique<juce::PropertiesFile> (o);
        }
        return *f;
    }
    static float get (const juce::String& plugin)            { return (float) juce::jlimit (0.5, 2.0, settings().getDoubleValue ("zoom_" + plugin, 1.0)); }
    static void set (const juce::String& plugin, float z)    { settings().setValue ("zoom_" + plugin, (double) z); settings().saveIfNeeded(); }
};

/** Editor frame: header with bypass, two claim lines, a status text, a hint line and the footer. Subclasses add controls and place them.
    Everything is drawn on an inner surface at the designed size and scaled as a whole, so the window can be made bigger or
    smaller (menu in the header or the corner) and stays sharp. */
class FatboardEditorBase : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    ~FatboardEditorBase() override { setLookAndFeel (nullptr); }

    void paint (juce::Graphics& g) final { g.fillAll (FatboardColours::walnut); }
    void resized() final
    {
        if (designW <= 0) return;
        zoom = (float) getWidth() / (float) designW;
        surface.setTransform (juce::AffineTransform::scale (zoom));
        surface.setBounds (0, 0, designW, designH);
        header.setZoomText (juce::String (juce::roundToInt (zoom * 100.0f)) + " %");
    }
    void childrenChanged() override
    {
        // whatever a subclass adds to the editor goes onto the scaled surface (the resize corner stays on the window)
        if (moving) return;
        const juce::ScopedValueSetter<bool> guard (moving, true);
        juce::Array<juce::Component*> move;
        for (auto* c : getChildren()) if (c != &surface && dynamic_cast<juce::ResizableCornerComponent*> (c) == nullptr) move.add (c);
        for (auto* c : move) { const bool vis = c->isVisible(); removeChildComponent (c); surface.addChildComponent (c); c->setVisible (vis); }
        header.toFront (false); footer.toFront (false);
    }

protected:
    FatboardEditorBase (FatboardProcessorBase& p, juce::Colour accent, const juce::String& product, const char* line1, const char* line2, const char* hintText)
        : AudioProcessorEditor (&p), base (p), lnf (accent), header (product), claim1 (line1), claim2 (line2), hint (hintText)
    {
        setLookAndFeel (&lnf);
        surface.painter = [this] (juce::Graphics& g) { paintSurface (g); };
        surface.onResize = [this] { layoutSurface(); };
        { const juce::ScopedValueSetter<bool> guard (moving, true); addAndMakeVisible (surface); }
        addAndMakeVisible (header); addAndMakeVisible (footer);
        activeAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, FatboardProcessorBase::kActive, header.power);
        header.onZoom = [this] (float z) { setZoom (z); };
    }
    void start (int w = 640, int h = 720)
    {
        designW = w; designH = h;
        setResizable (true, true);
        setResizeLimits (juce::roundToInt (w * 0.5f), juce::roundToInt (h * 0.5f), w * 2, h * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) w / (double) h);
        const float z = FatboardZoom::get (JucePlugin_Name);
        setSize (juce::roundToInt (w * z), juce::roundToInt (h * z));
        startTimerHz (30);
    }
    /** Run layout() again (after showing or hiding controls). */
    void relayout() { layoutSurface(); }
    void setZoom (float z)
    {
        z = juce::jlimit (0.5f, 2.0f, z); FatboardZoom::set (JucePlugin_Name, z);
        setSize (juce::roundToInt (designW * z), juce::roundToInt (designH * z));
    }
    /** Presets and A/B in the header. skip: parameters a preset never touches (a song's key, for instance). */
    void setPresets (std::vector<FatboardPreset> factory, juce::StringArray skip = {}) { header.attachPresets (base.apvts, JucePlugin_Name, std::move (factory), std::move (skip)); }

    virtual void layout (juce::Rectangle<int> area) = 0;
    virtual void paintContent (juce::Graphics&, juce::Rectangle<int>) {}
    virtual void tick() {}

    BigKnob& addKnob (const char* id, const juce::String& name)
    {
        auto* k = knobs.add (new Knob { std::make_unique<BigKnob> (name), nullptr, name, base.apvts.getParameter (id) });
        k->att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (base.apvts, id, k->knob->slider);
        k->knob->slider.setDoubleClickReturnValue (true, (double) k->param->convertFrom0to1 (k->param->getDefaultValue()));
        addAndMakeVisible (*k->knob); return *k->knob;
    }
    PillGroup& addPills (const char* id, const juce::String& label) { auto* g = pills.add (new PillGroup (*base.apvts.getParameter (id), label)); addAndMakeVisible (g); return *g; }
    juce::TextButton& addToggle (const char* id, const juce::String& text, const juce::String& tip)
    {
        auto* b = toggles.add (new juce::TextButton (text)); b->setClickingTogglesState (true); b->setTooltip (tip);
        toggleAtts.add (new juce::AudioProcessorValueTreeState::ButtonAttachment (base.apvts, id, *b)); addAndMakeVisible (b); return *b;
    }
    void setStatus (const juce::String& text, bool loud = false) { if (text != status || loud != statusLoud) { status = text; statusLoud = loud; repaint(); } }
    bool active() const { return base.apvts.getRawParameterValue (FatboardProcessorBase::kActive)->load() > 0.5f; }

    /** Places n knobs in a grid inside r (row by row). */
    static void grid (juce::Rectangle<int> r, std::initializer_list<juce::Component*> items, int columns)
    {
        const int rows = ((int) items.size() + columns - 1) / columns, cw = r.getWidth() / columns, ch = r.getHeight() / juce::jmax (1, rows); int i = 0;
        for (auto* c : items) { const auto cell = juce::Rectangle<int> (r.getX() + (i % columns) * cw, r.getY() + (i / columns) * ch, cw, ch); const int s = juce::jmin (cw - 6, ch - 4); c->setBounds (cell.withSizeKeepingCentre (s, s)); ++i; }
    }

    FatboardProcessorBase& base;
    FatboardLookAndFeel lnf;

private:
    struct Knob { std::unique_ptr<BigKnob> knob; std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att; juce::String name; juce::RangedAudioParameter* param; };
    void timerCallback() override { for (auto* k : knobs) k->knob->setLabel (k->name + "  " + k->param->getCurrentValueAsText()); tick(); }

    struct Surface : juce::Component
    {
        std::function<void (juce::Graphics&)> painter; std::function<void()> onResize;
        void paint (juce::Graphics& g) override { if (painter) painter (g); }
        void resized() override { if (onResize) onResize(); }
    } surface;
    int designW = 0, designH = 0; float zoom = 1.0f; bool moving = false;

    void paintSurface (juce::Graphics& g)
    {
        using namespace FatboardColours;
        FatboardLookAndFeel::paintBoard (g, surface.getLocalBounds());
        auto r = surface.getLocalBounds().reduced (28); r.removeFromTop (56); r.removeFromBottom (28);
        auto claim = r.removeFromTop (74); auto left = claim.removeFromLeft (claim.getWidth() * 56 / 100);
        g.setColour (ink); g.setFont (FatboardLookAndFeel::display (30.0f)); g.drawText (claim1, left.removeFromTop (37), juce::Justification::centredLeft, false);
        g.setColour (lnf.accentInk); g.drawText (claim2, left, juce::Justification::centredLeft, false);
        g.setColour (statusLoud ? lnf.accentInk : inkSoft); g.setFont (FatboardLookAndFeel::body (12.5f));
        g.drawFittedText (status, claim.reduced (0, 8), juce::Justification::centredRight, 3);
        g.setColour (inkSoft); g.drawText (hint, r.removeFromBottom (24), juce::Justification::centred, false);
        paintContent (g, r);
    }
    void layoutSurface()
    {
        auto r = surface.getLocalBounds().reduced (28);
        header.setBounds (r.removeFromTop (56)); footer.setBounds (r.removeFromBottom (28));
        r.removeFromTop (74); r.removeFromBottom (24);
        layout (r);
    }

    FatboardHeader header; FatboardFooter footer { JucePlugin_VersionString };
    juce::String claim1, claim2, hint, status; bool statusLoud = false;
    juce::OwnedArray<Knob> knobs; juce::OwnedArray<PillGroup> pills; juce::OwnedArray<juce::TextButton> toggles;
    juce::OwnedArray<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAtts;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> activeAtt;
};

/** A bar that fills from the left: how many dB are being held back (or any 0..max amount), with the number. */
class AmountBar : public juce::Component
{
public:
    AmountBar (juce::String captionText, float maxValue, juce::String unitText) : caption (std::move (captionText)), unit (std::move (unitText)), maxV (maxValue) {}
    void set (float v) { v = juce::jlimit (0.0f, maxV * 2.0f, v); peak = juce::jmax (v, peak - maxV * 0.004f); if (std::abs (v - shown) > maxV * 0.003f || peak > shownPeak + 0.01f || peak < shownPeak - maxV * 0.01f) { shown = v; shownPeak = peak; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 10.0f);
        auto in = r.reduced (14.0f, 10.0f); auto top = in.removeFromTop (16.0f);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (10.0f)); g.drawText (caption.toUpperCase(), top, juce::Justification::centredLeft, false);
        g.setColour (bone); g.setFont (FatboardLookAndFeel::displayBold (12.0f)); g.drawText (juce::String (shown, 1) + " " + unit, top, juce::Justification::centredRight, false);
        auto bar = in.removeFromBottom (10.0f); g.setColour (ring); g.fillRoundedRectangle (bar, 5.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this);
        g.setColour (acc); g.fillRoundedRectangle (bar.withWidth (juce::jmax (0.0f, bar.getWidth() * juce::jmin (1.0f, shown / maxV))), 5.0f);
        g.setColour (bone); const float px = bar.getX() + bar.getWidth() * juce::jmin (1.0f, shownPeak / maxV); g.fillRect (px - 1.0f, bar.getY() - 2.0f, 2.0f, bar.getHeight() + 4.0f);
    }
private:
    juce::String caption, unit; float maxV, shown = 0.0f, peak = 0.0f, shownPeak = 0.0f;
};

/** A strip that scrolls right to left: the last few seconds of one value (0..max), drawn hanging from the top
    like a gain-reduction meter (down = more), with the current number beside it. */
class HistoryScope : public juce::Component
{
public:
    HistoryScope (juce::String captionText, float maxValue, juce::String unitText) : caption (std::move (captionText)), unit (std::move (unitText)), maxV (maxValue) { hist.fill (0.0f); }
    void push (float v)
    {
        v = juce::jlimit (0.0f, maxV * 1.5f, v); hist[(size_t) pos] = v; pos = (pos + 1) % (int) hist.size();
        most = juce::jmax (v, most - maxV * 0.003f); const bool moving = v > 0.02f || wasMoving > 0;
        wasMoving = v > 0.02f ? 45 : juce::jmax (0, wasMoving - 1); if (moving) repaint();
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (16.0f, 12.0f);
        auto num = in.removeFromRight (118.0f); in.removeFromRight (12.0f);
        const float now = hist[(size_t) ((pos + (int) hist.size() - 1) % (int) hist.size())];
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (9.5f)); g.drawText (caption.toUpperCase(), num.removeFromTop (14.0f), juce::Justification::centredRight, false);
        g.setColour (dim); g.setFont (FatboardLookAndFeel::body (11.0f)); g.drawText ("most " + juce::String (most, 1), num.removeFromBottom (14.0f), juce::Justification::centredRight, false);
        g.setColour (now > 0.05f ? bone : dim); g.setFont (FatboardLookAndFeel::display (30.0f)); g.drawText (juce::String (now, 1), num.withTrimmedRight (26.0f), juce::Justification::centredRight, false);
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (10.0f)); g.drawText (unit, num.removeFromRight (24.0f), juce::Justification::centredRight, false);
        // grid: quarter lines with their numbers
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (int i = 0; i <= 4; ++i)
        {
            const float y = in.getY() + in.getHeight() * (float) i / 4.0f; g.setColour (line); g.fillRect (in.getX() + 22.0f, y, in.getWidth() - 22.0f, 1.0f);
            if (i % 2 == 0) { g.setColour (dim); g.drawText (juce::String (juce::roundToInt (maxV * (float) i / 4.0f)), juce::Rectangle<float> (in.getX(), y - 6.0f, 18.0f, 12.0f), juce::Justification::centredRight, false); }
        }
        auto plot = in.withTrimmedLeft (22.0f); const int n = (int) hist.size(); juce::Path top;
        for (int i = 0; i < n; ++i)
        {
            const float v = hist[(size_t) ((pos + i) % n)], x = plot.getX() + plot.getWidth() * (float) i / (float) (n - 1), y = plot.getY() + plot.getHeight() * juce::jmin (1.0f, v / maxV);
            if (i == 0) top.startNewSubPath (x, y); else top.lineTo (x, y);
        }
        juce::Path fill (top); fill.lineTo (plot.getRight(), plot.getY()); fill.lineTo (plot.getX(), plot.getY()); fill.closeSubPath();
        g.setGradientFill (juce::ColourGradient (acc.withAlpha (0.10f), 0.0f, plot.getY(), acc.withAlpha (0.42f), 0.0f, plot.getBottom(), false)); g.fillPath (fill);
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (plot.expanded (0.0f, 3.0f).toNearestInt());
        FatboardLookAndFeel::glowStroke (g, top, acc, 2.0f, 0.7f);
    }
private:
    juce::String caption, unit; float maxV, most = 0.0f; std::array<float, 180> hist {}; int pos = 0, wasMoving = 0;   // 180 points at 30 per second = 6 seconds
};

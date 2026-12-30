#pragma once
#include <map>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "FatboardLookAndFeel.h"
#include <array>
#include <atomic>
#include <cmath>

// ============================================================================
//  Small reusable pieces shared by Cleanup and Pro editors
// ============================================================================

/** A starting point shipped with a plugin: parameter id -> value in the parameter's own unit. Anything not listed goes to its default. */
struct FatboardPreset { juce::String name; std::vector<std::pair<juce::String, float>> values; };

/** Input and output level of a plugin for the little meter in the header. The audio thread keeps the loudest peak,
    the meter takes it (and resets it) about 25 times a second. */
struct FatboardMeterTap
{
    std::atomic<float> in { 0.0f }, out { 0.0f };
    static void keep (std::atomic<float>& a, float v) { float cur = a.load (std::memory_order_relaxed); while (v > cur && ! a.compare_exchange_weak (cur, v, std::memory_order_relaxed)) {} }
    void pre (const juce::AudioBuffer<float>& b)  { if (b.getNumSamples() > 0) keep (in,  b.getMagnitude (0, b.getNumSamples())); }
    void post (const juce::AudioBuffer<float>& b) { if (b.getNumSamples() > 0) keep (out, b.getMagnitude (0, b.getNumSamples())); }
};
/** Every Mikser processor has one, so any editor (or the zoom frame around it) can show the levels. */
struct FatboardMetered { FatboardMeterTap meterTap; virtual ~FatboardMetered() = default; };

/** Two slim bars in the header: what comes in, what goes out. */
class HeaderMeter : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    HeaderMeter() { setTooltip ("Level in / out. Red = over 0 dB."); }
    void setSource (FatboardMeterTap* t) { tap = t; setVisible (t != nullptr); if (t != nullptr) startTimerHz (25); else stopTimer(); }
    void setCompact (bool c) { if (c != compact) { compact = c; repaint(); } }
    bool isCompact() const { return compact; }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        const auto acc = FatboardLookAndFeel::accentOf (*this);
        const float v[2] = { shown[0], shown[1] }; const char* names[2] = { "IN", "OUT" };
        auto fillOf = [] (float x) { const float db = 20.0f * std::log10 (x + 1.0e-6f); return std::make_pair (db, juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f)); };
        if (compact)
        {   // two upright bars: left in, right out
            auto r = getLocalBounds().toFloat().reduced (1.0f, 7.0f);
            for (int k = 0; k < 2; ++k)
            {
                auto bar = juce::Rectangle<float> (r.getX() + (float) k * (r.getWidth() * 0.5f + 1.0f), r.getY(), r.getWidth() * 0.5f - 1.0f, r.getHeight());
                g.setColour (FatboardColours::groove); g.fillRoundedRectangle (bar, 2.0f);
                const auto [db, f] = fillOf (v[k]);
                if (f > 0.01f) { g.setColour (db > -0.5f ? juce::Colour (0xFFFF4D4D) : FatboardLookAndFeel::inkFor (acc)); g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * f), 2.0f); }
            }
            return;
        }
        auto r = getLocalBounds().toFloat().reduced (0.0f, 9.0f);
        for (int k = 0; k < 2; ++k)
        {
            auto row = r.removeFromTop (r.getHeight() / (float) (2 - k));
            g.setColour (inkSoft); g.setFont (FatboardLookAndFeel::displayBold (8.0f)); g.drawText (names[k], row.removeFromLeft (24.0f), juce::Justification::centredLeft, false);
            auto bar = row.withSizeKeepingCentre (row.getWidth(), 5.0f); g.setColour (FatboardColours::groove); g.fillRoundedRectangle (bar, 2.5f);
            const auto [db, f] = fillOf (v[k]);
            if (f > 0.01f) { g.setColour (db > -0.5f ? juce::Colour (0xFFFF4D4D) : FatboardLookAndFeel::inkFor (acc)); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * f), 2.5f); }
        }
    }
private:
    FatboardMeterTap* tap = nullptr; float shown[2] { 0, 0 }; bool compact = false;
    void timerCallback() override
    {
        if (tap == nullptr) return;
        const float a = tap->in.exchange (0.0f), b = tap->out.exchange (0.0f);
        const float n0 = juce::jmax (a, shown[0] * 0.82f), n1 = juce::jmax (b, shown[1] * 0.82f);
        if (std::abs (n0 - shown[0]) > 0.001f || std::abs (n1 - shown[1]) > 0.001f) { shown[0] = n0; shown[1] = n1; repaint(); }
    }
};

/** A small round button with a drawn symbol (undo, redo, size). */
class HeaderIconButton : public juce::Button
{
public:
    enum Kind { undo, redo };
    HeaderIconButton (Kind k) : juce::Button ({}), kind (k) {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const float rad = juce::jmin (7.0f, r.getHeight() * 0.5f);
        g.setColour (down ? raised.darker (0.20f) : over ? raised.brighter (0.12f) : raised); g.fillRoundedRectangle (r, rad);
        g.setColour (rim); g.drawRoundedRectangle (r.reduced (0.5f), rad, 1.0f);
        const auto c = isEnabled() ? ink : ink.withAlpha (0.25f); g.setColour (c);
        auto a = r.withSizeKeepingCentre (14.0f, 12.0f); const bool flip = kind == redo;
        juce::Path p; const float x0 = flip ? a.getRight() - 3.0f : a.getX() + 3.0f, x1 = flip ? a.getX() + 2.0f : a.getRight() - 2.0f;
        p.startNewSubPath (x0, a.getY() + 3.0f);
        p.lineTo ((x0 + x1) * 0.5f, a.getY() + 3.0f);
        p.quadraticTo (x1, a.getY() + 3.0f, x1, a.getCentreY() + 1.5f);
        p.quadraticTo (x1, a.getBottom(), (x0 + x1) * 0.5f, a.getBottom());
        g.strokePath (p, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path head; const float d = flip ? 1.0f : -1.0f;
        head.addTriangle (x0 + d * 3.5f, a.getY() + 3.0f, x0 - d * 0.5f, a.getY() - 0.5f, x0 - d * 0.5f, a.getY() + 6.5f);
        g.fillPath (head);
    }
private:
    Kind kind;
};

/** Mark + wordmark + product name on the left; size, undo/redo, presets, A/B compare and the bypass toggle on the right. */
class FatboardHeader : public juce::Component
{
public:
    explicit FatboardHeader (juce::String productName) : product (std::move (productName))
    {
        power.setButtonText ("IN");
        power.setClickingTogglesState (true);
        power.setToggleState (true, juce::dontSendNotification);
        power.setTooltip ("Bypass");
        addAndMakeVisible (power);
        presets.setButtonText ("Presets"); presets.setTooltip ("Starting points, your own presets, save"); presets.onClick = [this] { showMenu(); }; addChildComponent (presets);
        ab.setButtonText ("A"); ab.setTooltip ("Compare two settings: click to switch between A and B. What you change is kept in the one that is showing."); ab.onClick = [this] { flipAB(); }; addChildComponent (ab);
        undoButton.setTooltip ("Undo"); undoButton.onClick = [this] { stepHistory (true); }; addChildComponent (undoButton);
        redoButton.setTooltip ("Redo"); redoButton.onClick = [this] { stepHistory (false); }; addChildComponent (redoButton);
        zoomButton.setButtonText ("100 %"); zoomButton.setTooltip ("Window size"); zoomButton.onClick = [this] { showZoomMenu(); }; addChildComponent (zoomButton);
        addChildComponent (meter);
    }
    ~FatboardHeader() override { detachHistory(); }

    /** Show the in/out meter fed by this tap. */
    void setLevelSource (FatboardMeterTap* tapToShow) { meter.setSource (tapToShow); resized(); }

    /** Set by the editor frame: a size was picked from the menu. */
    std::function<void (float)> onZoom;
    void setZoomText (const juce::String& t) { zoomButton.setButtonText (t); zoomButton.setVisible (onZoom != nullptr); resized(); }

    juce::TextButton power;

    /** Switches presets and A/B on. skip: parameter ids a preset never touches (the bypass is always left alone). */
    void attachPresets (juce::AudioProcessorValueTreeState& state, const juce::String& folderName, std::vector<FatboardPreset> factoryPresets, juce::StringArray skip = {})
    {
        apvts = &state; folder = folderName; factory = std::move (factoryPresets); skipIds = std::move (skip); skipIds.addIfNotAlreadyThere ("active");
        presets.setVisible (true); ab.setVisible (true); undoButton.setVisible (true); redoButton.setVisible (true);
        attachHistory(); resized();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        power.setBounds (r.removeFromRight (64).withSizeKeepingCentre (56, 32));
        if (apvts != nullptr)
        {
            r.removeFromRight (6); ab.setBounds (r.removeFromRight (42).withSizeKeepingCentre (40, 32));
            // The name comes first. In a narrow window (Mikser Clean is 420 wide) the buttons give way to it, least needed
            // first: undo/redo (Cmd-Z still works in the host), then the size button (the corner still drags).
            const int nameNeed = 42 + juce::roundToInt (juce::GlyphArrangement::getStringWidth (FatboardLookAndFeel::display (22.0f), product.toUpperCase())) + 14;
            const int pw = juce::jlimit (100, 180, getWidth() - 470);
            r.removeFromRight (6); presets.setBounds (r.removeFromRight (pw).withSizeKeepingCentre (pw, 32));
            const bool roomForUndo = r.getWidth() - 70 - (zoomButton.isVisible() ? 70 : 0) >= nameNeed;
            if (roomForUndo)
            {
                r.removeFromRight (8); redoButton.setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 30));
                r.removeFromRight (2); undoButton.setBounds (r.removeFromRight (30).withSizeKeepingCentre (30, 30));
            }
            else { redoButton.setBounds ({}); undoButton.setBounds ({}); }
            if (zoomButton.isVisible())
            {
                if (r.getWidth() - 70 >= nameNeed) { r.removeFromRight (8); zoomButton.setBounds (r.removeFromRight (62).withSizeKeepingCentre (60, 28)); }
                else zoomButton.setBounds ({});
            }
        }
        else if (zoomButton.isVisible()) { r.removeFromRight (8); zoomButton.setBounds (r.removeFromRight (62).withSizeKeepingCentre (60, 28)); }
        if (meter.isVisible())
        {   // wide bars with IN/OUT where the product name still fits next to them, two slim upright bars otherwise
            const int nameW = 42 + juce::roundToInt (juce::jmax (juce::GlyphArrangement::getStringWidth (FatboardLookAndFeel::display (22.0f), product.toUpperCase()), 100.0f)) + 10;
            const int mw = juce::jlimit (60, 110, getWidth() - 640);
            meter.setCompact (r.getWidth() - 12 - mw < nameW);
            if (! meter.isCompact()) { r.removeFromRight (12); meter.setBounds (r.removeFromRight (mw)); }
            else if (r.getWidth() - 26 >= nameW - 20) { r.removeFromRight (10); meter.setBounds (r.removeFromRight (16)); }
            else meter.setBounds ({});
        }
    }
    void parentHierarchyChanged() override
    {
        if (tips == nullptr && getParentComponent() != nullptr) tips = std::make_unique<juce::TooltipWindow> (getParentComponent(), 700);
        chooseRenderer();
    }
    /** Windows: JUCE 8 draws through Direct2D by default, which makes a plugin window slow to open (the graphics device is
        set up per window) and can stutter with several windows open. The classic software renderer opens at once, and this
        interface is light enough for it. To try the GPU path anyway, create the empty file Documents\Fatboard\gpu.txt. */
    void chooseRenderer()
    {
       #if JUCE_WINDOWS
        if (rendererChosen) return;
        if (auto* peer = getPeer())
        {
            rendererChosen = true;
            static const bool wantGpu = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Mikser").getChildFile ("gpu.txt").existsAsFile();
            if (! wantGpu && peer->getAvailableRenderingEngines().size() > 1 && peer->getCurrentRenderingEngine() != 0) peer->setCurrentRenderingEngine (0);
        }
       #endif
    }
    void visibilityChanged() override { chooseRenderer(); }

    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat();
        const float markSize = 30.0f;
        auto markArea = juce::Rectangle<float> (markSize, markSize).withCentre ({ r.getX() + markSize * 0.5f, r.getCentreY() });
        FatboardLookAndFeel::drawMark (g, markArea, FatboardLookAndFeel::inkOf (*this), 1.0f);

        const int leftMost = (meter.isVisible() && meter.getWidth() > 0) ? meter.getX()
                           : (zoomButton.isVisible() && zoomButton.getWidth() > 0) ? zoomButton.getX()
                           : apvts == nullptr ? power.getX() : undoButton.getWidth() > 0 ? undoButton.getX() : presets.getX();
        auto text = r.withTrimmedLeft (markSize + 12.0f).withTrimmedRight ((float) (getWidth() - leftMost) + 8.0f);

        // brand small on top, product name big underneath
        g.setColour (inkSoft);
        g.setFont (FatboardLookAndFeel::displayBold (10.0f));
        g.drawText ("MIKSER BY AVKO", text.removeFromTop (r.getHeight() * 0.40f), juce::Justification::bottomLeft, false);

        g.setColour (ink);
        g.setFont (FatboardLookAndFeel::display (22.0f));
        g.drawFittedText (product.toUpperCase(), text.toNearestInt(), juce::Justification::topLeft, 1, 0.7f);
    }

    // ---- presets -------------------------------------------------------------
    using Snapshot = std::map<juce::String, float>;                                 // parameter id -> 0..1
    Snapshot capture() const
    {
        Snapshot m; if (apvts == nullptr) return m;
        for (auto* p : apvts->processor.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p)) if (! skipIds.contains (r->paramID)) m[r->paramID] = r->getValue();
        return m;
    }
    void apply (const Snapshot& m)
    {
        if (apvts == nullptr) return;
        const juce::ScopedValueSetter<bool> quiet (applying, true);
        for (auto* p : apvts->processor.getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            {
                if (skipIds.contains (r->paramID)) continue;
                const auto it = m.find (r->paramID); const float v = it != m.end() ? it->second : r->getDefaultValue();
                if (std::abs (v - r->getValue()) > 1.0e-6f) { r->beginChangeGesture(); r->setValueNotifyingHost (v); r->endChangeGesture(); }
            }
    }
    void loadFactory (int index)
    {
        if (apvts == nullptr || index < 0 || index >= (int) factory.size()) return;
        Snapshot m; for (const auto& [id, value] : factory[(size_t) index].values) if (auto* r = apvts->getParameter (id)) m[id] = r->convertTo0to1 (value);
        pushUndoPoint(); apply (m); presets.setButtonText (factory[(size_t) index].name);
    }
    juce::File userFolder() const { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Mikser").getChildFile ("Presets").getChildFile (folder); }
    bool saveUser (const juce::String& name)
    {
        const auto clean = juce::File::createLegalFileName (name.trim()); if (clean.isEmpty()) return false;
        juce::XmlElement xml ("MikserPreset"); xml.setAttribute ("plugin", folder);
        for (const auto& [id, v] : capture()) { auto* e = xml.createNewChildElement ("P"); e->setAttribute ("id", id); e->setAttribute ("v", (double) v); }
        const auto dir = userFolder(); if (! dir.createDirectory()) return false;
        if (! xml.writeTo (dir.getChildFile (clean + ".fbpreset"))) return false;
        presets.setButtonText (clean); return true;
    }
    bool loadUser (const juce::File& f)
    {
        auto xml = juce::parseXML (f); if (xml == nullptr || ! (xml->hasTagName ("MikserPreset") || xml->hasTagName ("FatboardPreset"))) return false;
        Snapshot m; for (auto* e : xml->getChildWithTagNameIterator ("P")) m[e->getStringAttribute ("id")] = juce::jlimit (0.0f, 1.0f, (float) e->getDoubleAttribute ("v"));
        pushUndoPoint(); apply (m); presets.setButtonText (f.getFileNameWithoutExtension()); return true;
    }

private:
    void showMenu()
    {
        juce::PopupMenu m; m.setLookAndFeel (&getLookAndFeel());
        m.addItem (1, "Default");
        if (! factory.empty()) { m.addSeparator(); m.addSectionHeader ("Starting points"); for (int i = 0; i < (int) factory.size(); ++i) m.addItem (100 + i, factory[(size_t) i].name); }
        userFiles = userFolder().findChildFiles (juce::File::findFiles, false, "*.fbpreset"); userFiles.sort();
        if (! userFiles.isEmpty()) { m.addSeparator(); m.addSectionHeader ("Yours"); for (int i = 0; i < juce::jmin (200, userFiles.size()); ++i) m.addItem (1000 + i, userFiles[i].getFileNameWithoutExtension()); }
        m.addSeparator(); m.addItem (2, "Save as..."); m.addItem (3, "Show preset folder", userFolder().isDirectory());
        m.addSeparator(); m.addItem (4, "Copy settings"); m.addItem (5, "Paste settings", canPaste());
        juce::Component::SafePointer<FatboardHeader> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presets), [safe] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r == 1) { safe->pushUndoPoint(); safe->apply ({}); safe->presets.setButtonText ("Default"); }
            else if (r == 4) safe->copySettings();
            else if (r == 5) safe->pasteSettings();
            else if (r == 2) safe->askName();
            else if (r == 3) safe->userFolder().revealToUser();
            else if (r >= 1000) { if (r - 1000 < safe->userFiles.size()) safe->loadUser (safe->userFiles[r - 1000]); }
            else if (r >= 100) safe->loadFactory (r - 100);
        });
    }
    void askName()
    {
        auto* w = new juce::AlertWindow ("Save preset", "Name of the preset:", juce::MessageBoxIconType::NoIcon, getTopLevelComponent());
        w->setLookAndFeel (&getLookAndFeel()); w->addTextEditor ("name", presets.getButtonText() == "Presets" || presets.getButtonText() == "Default" ? juce::String ("My preset") : presets.getButtonText());
        w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<FatboardHeader> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int r) { if (r == 1 && safe != nullptr) safe->saveUser (w->getTextEditorContents ("name")); }), true);
    }
    void flipAB()
    {
        slot[current] = capture(); current ^= 1;
        if (slot[current].empty()) slot[current] = slot[current ^ 1];                // first visit: B starts as a copy of A
        pushUndoPoint(); apply (slot[current]); ab.setButtonText (current == 0 ? "A" : "B"); ab.setToggleState (current == 1, juce::dontSendNotification);
    }

    // ---- undo / redo: one step per knob move, preset, A/B switch or paste --------
    struct GestureWatch : juce::AudioProcessorParameter::Listener
    {
        FatboardHeader& h; explicit GestureWatch (FatboardHeader& o) : h (o) {}
        void parameterValueChanged (int, float) override {}
        void parameterGestureChanged (int, bool starting) override
        {
            if (! juce::MessageManager::existsAndIsCurrentThread() || h.applying) return;
            if (starting) { if (h.gestureDepth++ == 0) h.before = h.capture(); }
            else if (h.gestureDepth > 0 && --h.gestureDepth == 0)
            {
                if (h.capture() != h.before) { h.undoStack.push_back (h.before); if (h.undoStack.size() > 100) h.undoStack.erase (h.undoStack.begin()); h.redoStack.clear(); h.updateHistoryButtons(); }
            }
        }
    };
    void attachHistory()
    {
        detachHistory(); if (apvts == nullptr) return;
        watch = std::make_unique<GestureWatch> (*this);
        for (auto* p : apvts->processor.getParameters()) p->addListener (watch.get());
        updateHistoryButtons();
    }
    void detachHistory()
    {
        if (watch != nullptr && apvts != nullptr) for (auto* p : apvts->processor.getParameters()) p->removeListener (watch.get());
        watch.reset();
    }
    void pushUndoPoint() { undoStack.push_back (capture()); if (undoStack.size() > 100) undoStack.erase (undoStack.begin()); redoStack.clear(); updateHistoryButtons(); }
    void stepHistory (bool back)
    {
        auto& from = back ? undoStack : redoStack; auto& to = back ? redoStack : undoStack;
        if (from.empty()) return;
        to.push_back (capture()); const auto target = from.back(); from.pop_back(); apply (target); updateHistoryButtons();
    }
    void updateHistoryButtons() { undoButton.setEnabled (! undoStack.empty()); redoButton.setEnabled (! redoStack.empty()); }

    // ---- copy / paste settings between instances (through the clipboard) --------
    void copySettings()
    {
        juce::XmlElement xml ("MikserSettings"); xml.setAttribute ("plugin", folder);
        for (const auto& [id, v] : capture()) { auto* e = xml.createNewChildElement ("P"); e->setAttribute ("id", id); e->setAttribute ("v", (double) v); }
        juce::SystemClipboard::copyTextToClipboard (xml.toString());
    }
    std::unique_ptr<juce::XmlElement> clipboardSettings() const
    {
        auto xml = juce::parseXML (juce::SystemClipboard::getTextFromClipboard());
        if (xml == nullptr || ! xml->hasTagName ("MikserSettings") || xml->getStringAttribute ("plugin") != folder) return nullptr;
        return xml;
    }
    bool canPaste() const { return clipboardSettings() != nullptr; }
    void pasteSettings()
    {
        auto xml = clipboardSettings(); if (xml == nullptr) return;
        Snapshot m; for (auto* e : xml->getChildWithTagNameIterator ("P")) m[e->getStringAttribute ("id")] = juce::jlimit (0.0f, 1.0f, (float) e->getDoubleAttribute ("v"));
        pushUndoPoint(); apply (m);
    }

    void showZoomMenu()
    {
        juce::PopupMenu m; m.setLookAndFeel (&getLookAndFeel());
        const int sizes[] = { 50, 75, 100, 125, 150, 175, 200 };
        for (int z : sizes) m.addItem (z, juce::String (z) + " %", true, zoomButton.getButtonText() == juce::String (z) + " %");
        juce::Component::SafePointer<FatboardHeader> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&zoomButton), [safe] (int r) { if (safe != nullptr && r > 0 && safe->onZoom) safe->onZoom ((float) r / 100.0f); });
    }

    juce::String product, folder;
    juce::TextButton presets, ab, zoomButton;
    HeaderIconButton undoButton { HeaderIconButton::undo }, redoButton { HeaderIconButton::redo };
    std::unique_ptr<GestureWatch> watch;
    HeaderMeter meter;
    std::vector<Snapshot> undoStack, redoStack; Snapshot before; int gestureDepth = 0; bool applying = false;
    juce::AudioProcessorValueTreeState* apvts = nullptr;
    std::vector<FatboardPreset> factory; juce::StringArray skipIds; juce::Array<juce::File> userFiles;
    Snapshot slot[2]; int current = 0;
    std::unique_ptr<juce::TooltipWindow> tips; bool rendererChosen = false;
};

/** The big knob with a label underneath. Shift = fine. Click the label to type a value. Double-click the knob = back to default. */
class BigKnob : public juce::Component
{
public:
    explicit BigKnob (juce::String labelText) : label (std::move (labelText))
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
        slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                    juce::MathConstants<float>::pi * 2.75f, true);
        slider.setDoubleClickReturnValue (true, 0.5);
        slider.setMouseDragSensitivity (220);
        slider.setVelocityModeParameters (0.25, 1, 0.0, true, juce::ModifierKeys::shiftModifier);      // hold Shift while dragging: fine steps
        slider.setTooltip ("Drag to turn. Shift = fine. Mouse wheel works. Double-click = default. Click the name underneath to type a value.");
        addAndMakeVisible (slider);
        entry.setJustificationType (juce::Justification::centred); entry.setEditable (false, false, true);
        entry.setColour (juce::Label::backgroundWhenEditingColourId, FatboardColours::panel); entry.setColour (juce::Label::textWhenEditingColourId, FatboardColours::bone);
        entry.setColour (juce::Label::outlineWhenEditingColourId, juce::Colours::transparentBlack);
        entry.onEditorHide = [this] { commit (entry.getText()); entry.setVisible (false); };
        addChildComponent (entry);
    }

    juce::Slider slider;

    void setLabel (const juce::String& text) { if (text != label) { label = text; repaint(); } }

    void resized() override
    {
        auto r = getLocalBounds();
        entry.setBounds (r.removeFromBottom (34).withTrimmedBottom (10).reduced (juce::jmax (0, (getWidth() - 120) / 2), 0));
        slider.setBounds (r);
    }

    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds();
        auto l = r.removeFromBottom (34);
        if (entry.isVisible()) return;
        g.setColour (inkSoft);
        g.setFont (FatboardLookAndFeel::displayBold (12.0f));
        g.drawText (label.toUpperCase(), l, juce::Justification::centredTop, false);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.y < getHeight() - 34 || ! slider.isEnabled()) return;
        entry.setFont (FatboardLookAndFeel::bodyBold (13.0f)); entry.setText (number (slider.getTextFromValue (slider.getValue())), juce::dontSendNotification);
        entry.setVisible (true); entry.showEditor(); repaint();
    }

private:
    /** The first number in a text ("R +20 ms" -> "20", "low 40 %" -> "40"). */
    static juce::String number (const juce::String& t)
    {
        juce::String out; bool started = false;
        for (auto c : t) { const bool digit = (c >= '0' && c <= '9') || c == '.' || c == ','; if (digit) { out << (c == ',' ? juce::juce_wchar ('.') : c); started = true; } else if (started) break; else if (c == '-') out = "-"; else if (c != '+') out = {}; }
        return out == "-" ? juce::String() : out;
    }
    void commit (const juce::String& typed)
    {
        const auto n = number (typed); repaint(); if (n.isEmpty()) return;
        double v = n.getDoubleValue();
        // a knob that runs 0..1 (or -1..1) and shows per cent is typed in per cent
        if (slider.getMaximum() <= 1.0001 && slider.getTextFromValue (slider.getMaximum()).containsChar ('%')) v *= 0.01;
        slider.setValue (juce::jlimit (slider.getMinimum(), slider.getMaximum(), v), juce::sendNotificationSync);
    }
    juce::String label; juce::Label entry;
};

/** The mark, lit up by how much the engine is working. */
class ActivityMark : public juce::Component
{
public:
    float getActivity() const { return activity; }
    void setActivity (float a)
    {
        a = juce::jlimit (0.0f, 1.0f, a);
        if (std::abs (a - activity) > 0.005f) { activity = a; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        const float s = juce::jmin (r.getWidth(), r.getHeight());
        FatboardLookAndFeel::drawMark (g, juce::Rectangle<float> (s, s).withCentre (r.getCentre()), FatboardLookAndFeel::inkOf (*this), activity);
    }

private:
    float activity = 0.0f;
};

/** The picture of what the plugin is doing right now: one line over 20 Hz – 20 kHz.
    Below the middle = taken out, above = added. Not an analyzer: it shows the plugin, not the audio. */
class CurveView : public juce::Component
{
public:
    static constexpr int points = 128;
    static constexpr float minHz = 30.0f, maxHz = 20000.0f, topDb = 9.0f, bottomDb = -15.0f;

    static float hzAt (int i) { return minHz * std::pow (maxHz / minHz, (float) i / (float) (points - 1)); }

    /** fn (hz) → dB. Repaints only when the picture changed. */
    template <typename Fn>
    void update (Fn&& fn)
    {
        bool changed = false;
        for (int i = 0; i < points; ++i)
        {
            const float v = juce::jlimit (bottomDb, topDb, fn (hzAt (i)));
            if (std::abs (v - db[(size_t) i]) > 0.03f) { db[(size_t) i] = v; changed = true; }
        }
        if (changed) repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat();
        FatboardLookAndFeel::drawInlay (g, r, 10.0f);
        auto in = r.reduced (12.0f, 10.0f);
        auto yOf = [in] (float d) { return in.getY() + in.getHeight() * (topDb - d) / (topDb - bottomDb); };
        auto xOf = [in] (float hz) { return in.getX() + in.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz); };

        // frequency marks
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (auto [hz, name] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        {
            g.setColour (line);
            g.fillRect (juce::Rectangle<float> (xOf (hz), in.getY(), 1.0f, in.getHeight()));
            g.setColour (grey.withAlpha (0.7f));
            g.drawText (name, juce::Rectangle<float> (xOf (hz) + 4.0f, in.getBottom() - 11.0f, 30.0f, 11.0f), juce::Justification::centredLeft, false);
        }
        g.setColour (line);
        g.fillRect (juce::Rectangle<float> (in.getX(), yOf (0.0f), in.getWidth(), 1.0f));

        juce::Path curve, fill;
        const float zero = yOf (0.0f);
        for (int i = 0; i < points; ++i)
        {
            const float x = in.getX() + in.getWidth() * (float) i / (float) (points - 1), y = yOf (db[(size_t) i]);
            if (i == 0) { curve.startNewSubPath (x, y); fill.startNewSubPath (x, zero); fill.lineTo (x, y); }
            else        { curve.lineTo (x, y); fill.lineTo (x, y); }
        }
        fill.lineTo (in.getRight(), zero); fill.closeSubPath();
        const auto accent = FatboardLookAndFeel::accentOf (*this);
        g.setColour (accent.withAlpha (0.16f));
        g.fillPath (fill);
        FatboardLookAndFeel::glowStroke (g, curve, accent, 2.2f, 0.8f);
    }

private:
    std::array<float, points> db {};
};

/** Footer line: claim on the left, url + version on the right. */
class FatboardFooter : public juce::Component
{
public:
    explicit FatboardFooter (juce::String versionText) : version (std::move (versionText)) {}

    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat();
        g.setColour (FatboardColours::groove);
        g.fillRect (r.removeFromTop (1.0f));
        g.setColour (FatboardLookAndFeel::inkOf (*this));
        g.setFont (FatboardLookAndFeel::displayBold (11.0f));
        g.drawText ("MIKSER BY AVKO", r, juce::Justification::centredLeft, false);
        g.setColour (inkSoft);
        g.setFont (FatboardLookAndFeel::body (11.0f));
        g.drawText (juce::String (juce::CharPointer_UTF8 ("mikser.app  \xc2\xb7  v")) + version, r, juce::Justification::centredRight, false);
    }

private:
    juce::String version;
};

/** A row of pill buttons bound to an AudioParameterChoice. */
class PillGroup : public juce::Component
{
public:
    PillGroup (juce::RangedAudioParameter& param, juce::String labelText)
        : label (std::move (labelText)),
          attachment (param, [this] (float v) { select ((int) v, false); }, nullptr)
    {
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&param))
        {
            for (int i = 0; i < choice->choices.size(); ++i)
            {
                auto* b = buttons.add (new juce::TextButton (choice->choices[i]));
                b->setClickingTogglesState (false);
                b->onClick = [this, i] { select (i, true); };
                addAndMakeVisible (b);
            }
        }
        attachment.sendInitialUpdate();
    }

    void resized() override
    {
        auto r = getLocalBounds();
        r.removeFromTop (18);
        const int gap = 8;
        const int w = (r.getWidth() - gap * (buttons.size() - 1)) / juce::jmax (1, buttons.size());
        for (auto* b : buttons) { b->setBounds (r.removeFromLeft (w).withHeight (38)); r.removeFromLeft (gap); }
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (FatboardColours::inkSoft);
        g.setFont (FatboardLookAndFeel::displayBold (10.0f));
        g.drawText (label.toUpperCase(), getLocalBounds().removeFromTop (14), juce::Justification::centredLeft, false);
    }

private:
    void select (int index, bool fromUser)
    {
        for (int i = 0; i < buttons.size(); ++i) buttons[i]->setToggleState (i == index, juce::dontSendNotification);
        if (fromUser) attachment.setValueAsCompleteGesture ((float) index);
    }

    juce::String label;
    juce::OwnedArray<juce::TextButton> buttons;
    juce::ParameterAttachment attachment;
};

/** A needle meter set into the board. Shows how much is being held back (needle rests right at 0 and swings left)
    or the output level. Click it to switch between the two. */
class VuMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    VuMeter() { setTooltip ("Click: held back / output level"); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void set (float reductionDb, float outPeak)
    {
        const float outDb = 20.0f * std::log10 (outPeak + 1.0e-6f);
        const float want = showOut ? juce::jlimit (0.0f, 1.0f, (outDb + 30.0f) / 33.0f) : 1.0f - juce::jlimit (0.0f, 1.0f, reductionDb / 20.0f);
        needle += (want - needle) * (want < needle && ! showOut ? 0.55f : (want > needle && showOut ? 0.55f : 0.16f));        // quick to the reading, slow back, like a real needle
        value = showOut ? outDb : reductionDb;
        if (std::abs (needle - shown) > 0.002f || std::abs (value - shownValue) > 0.05f) { shown = needle; shownValue = value; repaint(); }
    }
    void mouseDown (const juce::MouseEvent&) override { showOut = ! showOut; repaint(); }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto in = r.reduced (12.0f, 10.0f);
        auto cap = in.removeFromTop (14.0f); g.setFont (FatboardLookAndFeel::displayBold (9.0f));
        g.setColour (showOut ? dim : grey); g.drawText ("HELD BACK", cap, juce::Justification::centredLeft, false);
        g.setColour (showOut ? grey : dim); g.drawText ("OUT", cap, juce::Justification::centredRight, false);
        // a warm glow behind the scale, like a lamp in the meter
        const juce::Point<float> pivot (in.getCentreX(), in.getBottom() + in.getHeight() * 0.30f); const float len = in.getHeight() * 1.18f, half = 0.80f;
        g.setGradientFill (juce::ColourGradient (acc.withAlpha (0.16f), pivot.x, in.getY() + in.getHeight() * 0.35f, juce::Colours::transparentBlack, pivot.x, in.getBottom() + 20.0f, true)); g.fillRoundedRectangle (in, 8.0f);
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (in.toNearestInt());
        auto at = [&] (float f, float radius) { const float a = (f * 2.0f - 1.0f) * half; return juce::Point<float> (pivot.x + std::sin (a) * radius, pivot.y - std::cos (a) * radius); };
        juce::Path arc; arc.addCentredArc (pivot.x, pivot.y, len, len, 0.0f, -half, half, true); g.setColour (line.brighter (0.4f)); g.strokePath (arc, juce::PathStrokeType (1.2f));
        g.setFont (FatboardLookAndFeel::body (9.5f));
        const int marks = showOut ? 6 : 5;
        for (int i = 0; i < marks; ++i)
        {
            const float db = showOut ? -30.0f + 6.0f * (float) i : 20.0f - 5.0f * (float) i, f = showOut ? (db + 30.0f) / 33.0f : 1.0f - db / 20.0f; const bool hot = showOut && db >= 0.0f;
            g.setColour (hot ? bone : grey); g.drawLine ({ at (f, len), at (f, len - 9.0f) }, 1.4f);
            const auto tp = at (f, len - 20.0f); g.drawText (juce::String (juce::roundToInt (showOut ? db : -db)), juce::Rectangle<float> (28.0f, 12.0f).withCentre (tp), juce::Justification::centred, false);
        }
        for (int i = 0; i <= 40; ++i) { const float f = (float) i / 40.0f; g.setColour (dim.withAlpha (0.6f)); g.drawLine ({ at (f, len), at (f, len - 4.0f) }, 0.8f); }
        juce::Path n; n.startNewSubPath (at (shown, len * 0.30f)); n.lineTo (at (shown, len - 3.0f));
        FatboardLookAndFeel::glowStroke (g, n, acc, 2.0f, 0.8f);
        g.setColour (bone); g.setFont (FatboardLookAndFeel::display (15.0f));
        g.drawText ((showOut ? juce::String (juce::jmax (-60.0f, shownValue), 1) : (shownValue > 0.05f ? "-" + juce::String (shownValue, 1) : juce::String ("0.0"))) + " dB", in.removeFromBottom (18.0f), juce::Justification::centred, false);
    }
private:
    bool showOut = false; float needle = 1.0f, shown = -1.0f, value = 0.0f, shownValue = -999.0f;
};

/** Two slim level bars, in and out, for the side of a display. */
class LevelBars : public juce::Component
{
public:
    void set (float inPeak, float outPeak) { in = juce::jmax (inPeak, in * 0.88f); out = juce::jmax (outPeak, out * 0.88f); if (std::abs (in - sIn) > 0.002f || std::abs (out - sOut) > 0.002f) { sIn = in; sOut = out; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f); const auto acc = FatboardLookAndFeel::accentOf (*this);
        auto a = r.reduced (8.0f, 10.0f); const char* names[2] = { "IN", "OUT" }; const float v[2] = { sIn, sOut };
        for (int k = 0; k < 2; ++k)
        {
            auto m = a.removeFromLeft (a.getWidth() / (float) (2 - k));
            g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (8.5f)); g.drawText (names[k], m.removeFromTop (13.0f), juce::Justification::centred, false);
            auto bar = m.withSizeKeepingCentre (7.0f, m.getHeight() - 4.0f); g.setColour (line); g.fillRoundedRectangle (bar, 3.5f);
            const float db = 20.0f * std::log10 (v[k] + 1.0e-6f), f = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f); if (f < 0.01f) continue;
            auto lit = bar.withTop (bar.getBottom() - bar.getHeight() * f); const auto c = db > -0.5f ? bone : acc;
            g.setColour (c.withAlpha (0.25f)); g.fillRoundedRectangle (lit.expanded (3.0f, 0.0f), 5.0f); g.setColour (c); g.fillRoundedRectangle (lit, 3.5f);
        }
    }
private:
    float in = 0, out = 0, sIn = -1, sOut = -1;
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

/** True if the editor already has its own in/out bars or a VU (then the header meter stays off). */
inline bool fatboardHasLevelMeter (juce::Component& c)
{
    for (auto* k : c.getChildren())
        if (dynamic_cast<LevelBars*> (k) != nullptr || dynamic_cast<VuMeter*> (k) != nullptr || fatboardHasLevelMeter (*k)) return true;
    return false;
}

/** Makes any Mikser editor scalable (50-200 %, header menu or the corner) without touching it: the editor is drawn
    at its designed size inside a holder that is scaled as a whole. Used for the plugins with their own editor frame. */
class FatboardZoomEditor : public juce::AudioProcessorEditor, private juce::ComponentListener
{
public:
    FatboardZoomEditor (juce::AudioProcessor& p, juce::AudioProcessorEditor* innerEditor, juce::String pluginName)
        : AudioProcessorEditor (&p), inner (innerEditor), name (std::move (pluginName))
    {
        holder.addAndMakeVisible (*inner);
        addAndMakeVisible (holder);
        designW = juce::jmax (100, inner->getWidth()); designH = juce::jmax (100, inner->getHeight());
        inner->addComponentListener (this);
        header = findHeader (inner.get());
        if (header != nullptr) header->onZoom = [this] (float z) { setZoom (z); };
        if (header != nullptr && ! fatboardHasLevelMeter (*inner)) if (auto* m = dynamic_cast<FatboardMetered*> (&p)) header->setLevelSource (&m->meterTap);
        applyLimits();
        const float z = FatboardZoom::get (name);
        setSize (juce::roundToInt (designW * z), juce::roundToInt (designH * z));
    }
    ~FatboardZoomEditor() override { inner->removeComponentListener (this); if (header != nullptr) header->onZoom = nullptr; inner.reset(); }

    void resized() override
    {
        const float z = (float) getWidth() / (float) designW;
        holder.setTransform (juce::AffineTransform::scale (z));
        holder.setBounds (0, 0, designW, designH);
        inner->setBounds (0, 0, designW, designH);
        if (header != nullptr) header->setZoomText (juce::String (juce::roundToInt (z * 100.0f)) + " %");
    }
    void setZoom (float z)
    {
        z = juce::jlimit (0.5f, 2.0f, z); FatboardZoom::set (name, z);
        setSize (juce::roundToInt (designW * z), juce::roundToInt (designH * z));
    }

private:
    juce::Component holder;
    std::unique_ptr<juce::AudioProcessorEditor> inner;
    juce::String name; int designW = 600, designH = 600; bool adopting = false;
    FatboardHeader* header = nullptr;

    void applyLimits()
    {
        setResizable (true, true);
        setResizeLimits (juce::roundToInt (designW * 0.5f), juce::roundToInt (designH * 0.5f), designW * 2, designH * 2);
        if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) designW / (double) designH);
    }
    /** The editor changed its own size (some do when a panel opens): take that as the new design size. */
    void componentMovedOrResized (juce::Component& c, bool, bool wasResized) override
    {
        if (adopting || ! wasResized || &c != inner.get()) return;
        if (c.getWidth() == designW && c.getHeight() == designH) return;
        const juce::ScopedValueSetter<bool> guard (adopting, true);
        const float z = (float) getWidth() / (float) juce::jmax (1, designW);
        designW = c.getWidth(); designH = c.getHeight(); applyLimits();
        setSize (juce::roundToInt (designW * z), juce::roundToInt (designH * z)); resized();
    }
    static FatboardHeader* findHeader (juce::Component* c)
    {
        if (auto* h = dynamic_cast<FatboardHeader*> (c)) return h;
        for (auto* k : c->getChildren()) if (auto* h = findHeader (k)) return h;
        return nullptr;
    }
};

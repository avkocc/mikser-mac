// Pinsel ("Mikser Paint") – effects you paint onto single words. Engine: PinselEngine.h, processor: PinselProcessor.h.
#include "PinselProcessor.h"

namespace
{
    struct FxInfo { const char* name; juce::Colour colour; bool rings; };
    const FxInfo fxInfo[PinselEngine::numFx] = {
        { "Throw",     FatboardColours::amber,   true  },
        { "Delay",     FatboardColours::sky,     true  },
        { "Reverb",    FatboardColours::mint,    true  },
        { "Stutter",   FatboardColours::yellow,  false },
        { "Tape Stop", FatboardColours::ember,   false },
        { "Demon",     FatboardColours::violet,  false },
        { "DJ Spin",   FatboardColours::magenta, false } };
}

/** The song as a strip: the vocal as a waveform, bar numbers on top, the painted regions in their colours.
    Drag on an empty spot = paint the chosen effect. Drag a region = move it, its edges = resize. Right-click or double-click = delete. */
class PaintView : public juce::Component
{
public:
    using Region = PinselProcessor::Region;
    explicit PaintView (PinselProcessor& p) : proc (p)
    {
        regions = proc.getRegions(); stamp = proc.getStateStamp();
        setWantsKeyboardFocus (true); setMouseClickGrabsKeyboardFocus (true);
    }
    std::function<void()> onChange;                     // regions or selection changed

    int  countOf (int fx) const { int n = 0; for (const auto& r : regions) n += r.fx == fx ? 1 : 0; return n; }
    int  total() const          { return (int) regions.size(); }
    bool hasSelection() const   { return selected >= 0 && selected < (int) regions.size(); }
    bool canUndo() const        { return ! undoStack.empty(); }

    /** A brush was clicked: it becomes the effect you paint with, and a selected region changes to it. */
    void setBrush (int fx)
    {
        proc.view.brush = fx;
        if (hasSelection() && regions[(size_t) selected].fx != fx) { remember(); regions[(size_t) selected].fx = fx; commit(); }
        repaint();
    }
    void undo()        { if (undoStack.empty()) return; regions = undoStack.back(); undoStack.pop_back(); selected = -1; commit(); }
    void clearAll()    { if (regions.empty()) return; remember(); regions.clear(); selected = -1; commit(); }
    void removeSelected() { if (! hasSelection()) return; remember(); regions.erase (regions.begin() + selected); selected = -1; commit(); }
    void zoom (double factor, double aroundBeat)
    {
        auto& v = proc.view; const double len = juce::jlimit (1.0, 512.0, v.length * factor), rel = (aroundBeat - v.start) / v.length;
        v.start = juce::jmax (0.0, aroundBeat - rel * len); v.length = len; repaint();
    }
    void zoomButton (double factor) { zoom (factor, proc.view.start + proc.view.length * 0.5); }
    void fit()
    {
        double end = (double) (proc.getLastCol() + 1) / (double) PinselProcessor::colsPerBeat; for (const auto& r : regions) end = juce::jmax (end, r.end);
        const double bar = (double) proc.getBeatsPerBar(); proc.view.start = 0.0; proc.view.length = juce::jlimit (bar * 2.0, 512.0, std::ceil (juce::jmax (bar, end) / bar) * bar); repaint();
    }

    /** 30 times a second. */
    void tick()
    {
        if (proc.getStateStamp() != stamp) { stamp = proc.getStateStamp(); regions = proc.getRegions(); selected = -1; undoStack.clear(); if (onChange) onChange(); repaint(); }
        const bool play = proc.isPlaying(); const double beat = proc.getBeat();
        auto& v = proc.view;
        if (play && v.follow && mode == Mode::None && (beat < v.start || beat >= v.start + v.length)) v.start = juce::jmax (0.0, std::floor (beat / v.length) * v.length);
        bool lit = false; for (int f = 0; f < PinselEngine::numFx; ++f) lit |= proc.engine.getActivity (f) > 0.0f;
        if (play || play != wasPlaying || std::abs (beat - shownBeat) > 1.0e-6 || lit != wasLit) { wasPlaying = play; shownBeat = beat; wasLit = lit; repaint(); }
    }

    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        FatboardLookAndFeel::drawInlay (g, getLocalBounds().toFloat(), 12.0f);
        layoutAreas();
        const auto& v = proc.view; const double bar = (double) proc.getBeatsPerBar();
        const float pxPerBeat = main.getWidth() / (float) v.length;

        // ---- grid and bar numbers
        g.setFont (FatboardLookAndFeel::displayBold (9.5f));
        const int barStep = juce::jmax (1, (int) std::ceil (34.0 / (double) (pxPerBeat * (float) bar)));
        {
            juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (juce::Rectangle<float> (main.getX(), ruler.getY(), main.getWidth(), main.getBottom() - ruler.getY()).toNearestInt());
            if (pxPerBeat * 0.25f >= 9.0f) { g.setColour (line.withAlpha (0.45f)); for (double b = std::floor (v.start * 4.0) / 4.0; b < v.start + v.length; b += 0.25) g.fillRect (x (b), main.getY(), 1.0f, main.getHeight()); }
            if (pxPerBeat >= 9.0f)         { g.setColour (line); for (double b = std::floor (v.start); b < v.start + v.length; b += 1.0) g.fillRect (x (b), main.getY(), 1.0f, main.getHeight()); }
            for (int k = (int) std::floor (v.start / bar); (double) k * bar < v.start + v.length; ++k)
            {
                if (k % barStep != 0) continue;
                const float bx = x ((double) k * bar);
                g.setColour (dim.withAlpha (0.8f)); g.fillRect (bx, ruler.getY() + 4.0f, 1.0f, main.getBottom() - ruler.getY() - 4.0f);
                g.setColour (grey); g.drawText (juce::String (k + 1), juce::Rectangle<float> (bx + 5.0f, ruler.getY(), 60.0f, ruler.getHeight()), juce::Justification::centredLeft, false);
            }

            // ---- regions: a wash of colour, and for echo and reverb a fading tail that says "this rings on"
            for (size_t i = 0; i < regions.size(); ++i)
            {
                const auto& r = regions[i]; const auto& fx = fxInfo[r.fx]; const auto box = boxOf (r);
                if (box.getRight() < main.getX() - 200.0f || box.getX() > main.getRight()) continue;
                const bool sel = (int) i == selected; const float live = proc.engine.getActivity (r.fx) * (proc.getBeat() >= r.start && proc.getBeat() < r.end + 0.05 ? 1.0f : 0.0f);
                if (fx.rings) { const float tail = pxPerBeat * 2.0f; g.setGradientFill (juce::ColourGradient (fx.colour.withAlpha (0.16f), box.getRight(), 0.0f, fx.colour.withAlpha (0.0f), box.getRight() + tail, 0.0f, false)); g.fillRect (box.getRight(), box.getY(), tail, box.getHeight()); }
                g.setColour (fx.colour.withAlpha (0.16f + 0.10f * (sel ? 1.0f : 0.0f) + 0.16f * live)); g.fillRoundedRectangle (box, 3.0f);
            }

            // ---- the vocal
            const int last = proc.getLastCol(); const float norm = 1.0f / juce::jmax (0.05f, proc.getLoudest()), mid = main.getCentreY(), half = main.getHeight() * 0.5f - 3.0f;
            const float step = 3.0f; const double beatsPerPx = v.length / (double) main.getWidth();
            for (float px = main.getX(); px < main.getRight(); px += step)
            {
                const double b0 = v.start + (double) (px - main.getX()) * beatsPerPx, b1 = b0 + (double) step * beatsPerPx;
                int c0 = (int) (b0 * PinselProcessor::colsPerBeat), c1 = juce::jmax (c0 + 1, (int) (b1 * PinselProcessor::colsPerBeat)); if (c0 > last) break;
                float pk = 0.0f; for (int c = juce::jmax (0, c0); c < c1 && c <= last; ++c) pk = juce::jmax (pk, proc.peak (c));
                const float h = juce::jmax (1.0f, half * std::sqrt (juce::jmin (1.0f, pk * norm)));
                const int owner = regionAt ((b0 + b1) * 0.5);
                g.setColour (owner >= 0 ? fxInfo[regions[(size_t) owner].fx].colour : bone.withAlpha (0.78f));
                g.fillRect (px, mid - h, step - 1.0f, h * 2.0f);
            }
            if (last < 0)
            {
                g.setColour (grey); g.setFont (FatboardLookAndFeel::body (13.0f));
                g.drawText (proc.isPlaying() ? "Listening..." : "Press play in your DAW once. I draw the vocal here while the song runs.", main, juce::Justification::centred, false);
            }

            // ---- region frames and name tags on top
            for (size_t i = 0; i < regions.size(); ++i)
            {
                const auto& r = regions[i]; const auto& fx = fxInfo[r.fx]; const auto box = boxOf (r);
                if (box.getRight() < main.getX() || box.getX() > main.getRight()) continue;
                const bool sel = (int) i == selected;
                g.setColour (fx.colour.withAlpha (sel ? 1.0f : 0.75f)); g.fillRect (box.getX(), box.getY(), 2.0f, box.getHeight()); g.fillRect (box.getRight() - 2.0f, box.getY(), 2.0f, box.getHeight());
                if (sel) g.drawRoundedRectangle (box, 3.0f, 1.5f);
                g.setFont (FatboardLookAndFeel::displayBold (9.5f)); const juce::String name = juce::String (fx.name).toUpperCase();
                const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name) + 12.0f;
                if (box.getWidth() >= tw + 2.0f) { const auto tag = juce::Rectangle<float> (box.getX() + 2.0f, box.getY(), tw, 15.0f); g.setColour (fx.colour); g.fillRect (tag); g.setColour (black); g.drawText (name, tag, juce::Justification::centred, false); }
            }

            // ---- where the song is
            const float px = x (proc.getBeat());
            if (px >= main.getX() - 1.0f && px <= main.getRight() + 1.0f) { g.setColour (bone); g.fillRect (px - 0.75f, ruler.getY() + 2.0f, 1.5f, main.getBottom() - ruler.getY() - 2.0f); juce::Path t; t.addTriangle (px - 5.0f, ruler.getY(), px + 5.0f, ruler.getY(), px, ruler.getY() + 7.0f); g.fillPath (t); }
        }

        // ---- the whole song in one line: where the regions are, and which part you are looking at
        const double all = songLength();
        g.setColour (line); g.fillRoundedRectangle (overview, 3.0f);
        for (const auto& r : regions) { g.setColour (fxInfo[r.fx].colour); g.fillRect (overview.getX() + (float) (r.start / all) * overview.getWidth(), overview.getY() + 2.0f, juce::jmax (2.0f, (float) ((r.end - r.start) / all) * overview.getWidth()), overview.getHeight() - 4.0f); }
        const auto win = juce::Rectangle<float> (overview.getX() + (float) (v.start / all) * overview.getWidth(), overview.getY(), juce::jmax (8.0f, (float) (v.length / all) * overview.getWidth()), overview.getHeight()).getIntersection (overview);
        g.setColour (bone.withAlpha (0.16f)); g.fillRoundedRectangle (win, 3.0f); g.setColour (bone.withAlpha (0.7f)); g.drawRoundedRectangle (win.reduced (0.5f), 3.0f, 1.0f);
        const float sx = overview.getX() + (float) (proc.getBeat() / all) * overview.getWidth(); if (sx <= overview.getRight()) { g.setColour (bone); g.fillRect (sx - 0.5f, overview.getY(), 1.0f, overview.getHeight()); }
    }

    void resized() override { layoutAreas(); }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto hit = hitTest (e.position);
        setMouseCursor (hit.part == Part::Left || hit.part == Part::Right ? juce::MouseCursor::LeftRightResizeCursor
                        : hit.part == Part::Body ? juce::MouseCursor::DraggingHandCursor
                        : main.contains (e.position) ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        layoutAreas(); moved = false; before = regions;
        if (overview.expanded (0.0f, 4.0f).contains (e.position)) { mode = Mode::Scroll; scrollTo (e.position.x); return; }
        if (! main.expanded (0.0f, ruler.getHeight()).contains (e.position)) return;
        const auto hit = hitTest (e.position);
        if (hit.index >= 0 && (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)) { selected = hit.index; removeSelected(); return; }
        if (e.mods.isPopupMenu()) return;
        if (hit.index >= 0)
        {
            selected = hit.index; grabbed = regions[(size_t) selected]; grabBeat = beatAt (e.position.x);
            mode = hit.part == Part::Left ? Mode::Left : hit.part == Part::Right ? Mode::Right : Mode::Move;
            if (proc.view.brush != grabbed.fx) { proc.view.brush = grabbed.fx; }
            if (onChange) onChange();
            repaint(); return;
        }
        if ((int) regions.size() >= PinselProcessor::maxRegions) return;
        anchor = snap (beatAt (e.position.x), e); regions.push_back ({ anchor, anchor, proc.view.brush }); selected = (int) regions.size() - 1; mode = Mode::Create; repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == Mode::Scroll) { scrollTo (e.position.x); return; }
        if (mode == Mode::None || ! hasSelection()) return;
        auto& r = regions[(size_t) selected]; const double b = beatAt (e.position.x), shortest = 1.0 / 32.0;
        if (mode == Mode::Create) { const double c = juce::jmax (0.0, snap (b, e)); r.start = juce::jmin (anchor, c); r.end = juce::jmax (anchor, c); }
        else if (mode == Mode::Move) { const double len = grabbed.end - grabbed.start, s = juce::jmax (0.0, snap (grabbed.start + (b - grabBeat), e)); r.start = s; r.end = s + len; }
        else if (mode == Mode::Left)  r.start = juce::jlimit (0.0, r.end - shortest, snap (b, e));
        else if (mode == Mode::Right) r.end = juce::jmax (r.start + shortest, snap (b, e));
        moved = true; repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        const auto was = mode; mode = Mode::None;
        if (was == Mode::Scroll || was == Mode::None) return;
        if (was == Mode::Create && hasSelection() && regions[(size_t) selected].end - regions[(size_t) selected].start < 1.0 / 32.0)
        { regions.pop_back(); selected = -1; if (onChange) onChange(); repaint(); return; }          // a click on an empty spot: nothing painted, nothing selected
        if (was == Mode::Create || moved) { undoStack.push_back (before); if (undoStack.size() > 40) undoStack.erase (undoStack.begin()); commit(); }
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        layoutAreas(); auto& v = proc.view;
        if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY)) { const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY; v.start = juce::jmax (0.0, v.start - (double) d * v.length * 0.6); repaint(); }
        else zoom (std::pow (0.5, (double) w.deltaY * 2.0), beatAt (e.position.x));
    }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { removeSelected(); return true; }
        if (k == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)) { undo(); return true; }
        return false;
    }

private:
    enum class Mode { None, Create, Move, Left, Right, Scroll };
    enum class Part { None, Body, Left, Right };
    struct Hit { int index = -1; Part part = Part::None; };

    void layoutAreas()
    {
        auto in = getLocalBounds().toFloat().reduced (14.0f, 10.0f);
        ruler = in.removeFromTop (18.0f); overview = in.removeFromBottom (12.0f); in.removeFromBottom (8.0f); main = in;
    }
    float  x (double beat) const       { return main.getX() + (float) ((beat - proc.view.start) / proc.view.length) * main.getWidth(); }
    double beatAt (float px) const     { return proc.view.start + (double) (px - main.getX()) / (double) main.getWidth() * proc.view.length; }
    double snap (double beat, const juce::MouseEvent& e) const { return proc.view.snap && ! e.mods.isAltDown() ? std::round (beat * 4.0) / 4.0 : beat; }      // 1/16 notes
    juce::Rectangle<float> boxOf (const Region& r) const { const float a = x (r.start), b = x (r.end); return { a, main.getY(), juce::jmax (2.0f, b - a), main.getHeight() }; }
    int regionAt (double beat) const   { for (int i = (int) regions.size() - 1; i >= 0; --i) if (beat >= regions[(size_t) i].start && beat < regions[(size_t) i].end) return i; return -1; }
    Hit hitTest (juce::Point<float> p) const
    {
        if (p.y < main.getY() || p.y > main.getBottom()) return {};
        for (int i = (int) regions.size() - 1; i >= 0; --i)
        {
            const auto box = boxOf (regions[(size_t) i]); if (p.x < box.getX() - 4.0f || p.x > box.getRight() + 4.0f) continue;
            const float grip = juce::jmin (7.0f, box.getWidth() * 0.3f);
            return { i, p.x <= box.getX() + grip ? Part::Left : p.x >= box.getRight() - grip ? Part::Right : Part::Body };
        }
        return {};
    }
    double songLength() const
    {
        double end = (double) (proc.getLastCol() + 1) / (double) PinselProcessor::colsPerBeat; for (const auto& r : regions) end = juce::jmax (end, r.end);
        return juce::jmax (16.0, end, proc.view.start + proc.view.length);
    }
    void scrollTo (float px) { auto& v = proc.view; const double all = songLength(); v.start = juce::jlimit (0.0, juce::jmax (0.0, all - v.length), (double) ((px - overview.getX()) / overview.getWidth()) * all - v.length * 0.5); repaint(); }
    void remember() { undoStack.push_back (regions); if (undoStack.size() > 40) undoStack.erase (undoStack.begin()); }
    void commit()   { proc.setRegions (regions); stamp = proc.getStateStamp(); if (onChange) onChange(); repaint(); }

    PinselProcessor& proc;
    std::vector<Region> regions, before; std::vector<std::vector<Region>> undoStack;
    int selected = -1, stamp = 0; Mode mode = Mode::None; bool moved = false, wasPlaying = false, wasLit = false;
    double anchor = 0.0, grabBeat = 0.0, shownBeat = -1.0; Region grabbed;
    juce::Rectangle<float> ruler, main, overview;
};

class PinselEditor : public FatboardEditorBase
{
public:
    explicit PinselEditor (PinselProcessor& p)
        : FatboardEditorBase (p, FatboardColours::ice, "Paint", "PAINT IT", "ON THE WORD.",
                              "Pick an effect, drag over a word. Drag a region to move it, its edges to resize, right-click deletes. Wheel zooms, Shift + wheel scrolls."),
          proc (p), view (p)
    {
        for (int f = 0; f < PinselEngine::numFx; ++f)
        {
            looks.add (new FatboardLookAndFeel (fxInfo[f].colour));
            auto* b = brushes.add (new juce::TextButton (fxInfo[f].name)); b->setLookAndFeel (looks[f]); b->setClickingTogglesState (true); b->setRadioGroupId (71);
            b->onClick = [this, f] { if (brushes[f]->getToggleState()) view.setBrush (f); };
            addAndMakeVisible (b);
        }
        brushes[0]->setTooltip ("A quarter-note echo that keeps repeating after the word");
        brushes[1]->setTooltip ("An eighth-note echo that jumps left and right");
        brushes[2]->setTooltip ("A long hall on this word only");
        brushes[3]->setTooltip ("Repeats the first 1/16 of the region until it ends");
        brushes[4]->setTooltip ("The tape slows down to a stop over the region");
        brushes[5]->setTooltip ("Pitched down, dark and driven");
        brushes[6]->setTooltip ("Throws the record backwards: what was just said runs in reverse");

        snapButton.setClickingTogglesState (true); snapButton.setToggleState (proc.view.snap, juce::dontSendNotification); snapButton.setTooltip ("Regions land on 1/16 notes. Hold Alt while dragging to place them freely.");
        snapButton.onClick = [this] { proc.view.snap = snapButton.getToggleState(); };
        followButton.setClickingTogglesState (true); followButton.setToggleState (proc.view.follow, juce::dontSendNotification); followButton.setTooltip ("The view turns the page when the song runs out of it");
        followButton.onClick = [this] { proc.view.follow = followButton.getToggleState(); };
        zoomOut.onClick = [this] { view.zoomButton (2.0); }; zoomIn.onClick = [this] { view.zoomButton (0.5); }; fitButton.onClick = [this] { view.fit(); };
        fitButton.setTooltip ("Show the whole song");
        undoButton.onClick = [this] { view.undo(); }; deleteButton.onClick = [this] { view.removeSelected(); }; clearButton.onClick = [this] { view.clearAll(); };
        deleteButton.setTooltip ("Remove the selected region (or right-click it)"); clearButton.setTooltip ("Remove every region. Undo brings them back.");
        for (auto* b : { &snapButton, &followButton, &zoomOut, &zoomIn, &fitButton, &undoButton, &deleteButton, &clearButton }) addAndMakeVisible (b);
        addAndMakeVisible (view); view.onChange = [this] { refresh(); };
        refresh(); start (1040, 620);
    }
    ~PinselEditor() override { for (auto* b : brushes) b->setLookAndFeel (nullptr); }

private:
    void layout (juce::Rectangle<int> r) override
    {
        auto bar = r.removeFromTop (38);
        snapButton.setBounds (bar.removeFromLeft (112)); bar.removeFromLeft (8); followButton.setBounds (bar.removeFromLeft (96)); bar.removeFromLeft (20);
        zoomOut.setBounds (bar.removeFromLeft (48)); bar.removeFromLeft (6); zoomIn.setBounds (bar.removeFromLeft (48)); bar.removeFromLeft (6); fitButton.setBounds (bar.removeFromLeft (64));
        clearButton.setBounds (bar.removeFromRight (104)); bar.removeFromRight (8); deleteButton.setBounds (bar.removeFromRight (86)); bar.removeFromRight (8); undoButton.setBounds (bar.removeFromRight (80));
        r.removeFromTop (8);
        auto cards = r.removeFromBottom (54); r.removeFromBottom (12);
        view.setBounds (r);
        const int w = cards.getWidth() / PinselEngine::numFx;
        for (int f = 0; f < PinselEngine::numFx; ++f)
        {
            auto c = cards.removeFromLeft (w).reduced (4, 0);
            brushes[f]->setBounds (c.removeFromTop (40)); stripes[(size_t) f] = c.removeFromTop (12).withSizeKeepingCentre (c.getWidth() - 44, 4);
        }
    }
    void paintContent (juce::Graphics& g, juce::Rectangle<int>) override
    {
        // under each brush: a line in its colour, lit while that effect is sounding
        for (int f = 0; f < PinselEngine::numFx; ++f)
        {
            const float live = shown[(size_t) f]; const auto s = stripes[(size_t) f].toFloat();
            if (live > 0.02f) { g.setColour (fxInfo[f].colour.withAlpha (0.35f * live)); g.fillRoundedRectangle (s.expanded (3.0f), 5.0f); }
            g.setColour (FatboardLookAndFeel::inkFor (fxInfo[f].colour).withAlpha (0.55f + 0.45f * live)); g.fillRoundedRectangle (s, 2.0f);
        }
    }
    void tick() override
    {
        view.tick();
        bool change = false;
        for (int f = 0; f < PinselEngine::numFx; ++f) { const float a = active() ? proc.engine.getActivity (f) : 0.0f; if (std::abs (a - shown[(size_t) f]) > 0.02f) { shown[(size_t) f] = a; change = true; } }
        if (change) for (const auto& s : stripes) repaint (s.expanded (4));
        if (brushes[proc.view.brush] != nullptr && ! brushes[proc.view.brush]->getToggleState()) brushes[proc.view.brush]->setToggleState (true, juce::dontSendNotification);
        setStatus (! active() ? juce::String ("Bypassed.")
                   : juce::String (view.total()) + (view.total() == 1 ? " region" : " regions") + "   " + juce::String (proc.getBpm(), 1) + " BPM" + (proc.isPlaying() ? "   playing" : ""));
    }
    void refresh()
    {
        for (int f = 0; f < PinselEngine::numFx; ++f) { const int n = view.countOf (f); brushes[f]->setButtonText (juce::String (fxInfo[f].name) + (n > 0 ? "  " + juce::String (n) : juce::String())); }
        undoButton.setEnabled (view.canUndo()); deleteButton.setEnabled (view.hasSelection()); clearButton.setEnabled (view.total() > 0);
    }

    PinselProcessor& proc; PaintView view;
    juce::OwnedArray<FatboardLookAndFeel> looks; juce::OwnedArray<juce::TextButton> brushes;
    juce::TextButton snapButton { "Snap 1/16" }, followButton { "Follow" }, zoomOut { "-" }, zoomIn { "+" }, fitButton { "Fit" }, undoButton { "Undo" }, deleteButton { "Delete" }, clearButton { "Clear all" };
    std::array<juce::Rectangle<int>, (size_t) PinselEngine::numFx> stripes {}; std::array<float, (size_t) PinselEngine::numFx> shown {};
};

juce::AudioProcessorEditor* PinselProcessor::createEditor() { return new PinselEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PinselProcessor(); }

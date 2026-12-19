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

/** The song as a strip, a mirror of the DAW's timeline: what runs through the track draws itself, the marks sit on it in their colours.
    Marks are made by holding an effect while the song runs. Here they can be corrected: drag = move, edges = resize, right-click or double-click = remove. */
class PaintView : public juce::Component
{
public:
    using Region = PinselProcessor::Region;
    explicit PaintView (PinselProcessor& p) : proc (p)
    {
        regions = proc.getRegions(); stamp = proc.getStateStamp();
        setWantsKeyboardFocus (true); setMouseClickGrabsKeyboardFocus (true);
    }
    std::function<void()> onChange;                             // regions, files or selection changed
    std::function<void (const juce::String&)> onMessage;        // something worth telling

    int  countOf (int fx) const { int n = 0; for (const auto& r : regions) n += r.fx == fx ? 1 : 0; return n; }
    int  total() const          { return (int) regions.size(); }
    bool hasSelection() const   { return selected >= 0 && selected < (int) regions.size(); }
    bool canUndo() const        { return ! undoStack.empty(); }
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
        double end = (double) (proc.lastShownCol() + 1) / (double) PinselProcessor::colsPerBeat; for (const auto& r : regions) end = juce::jmax (end, r.end);
        const double bar = (double) proc.getBeatsPerBar(); proc.view.start = 0.0; proc.view.length = juce::jlimit (bar * 2.0, 512.0, std::ceil (juce::jmax (bar, end) / bar) * bar); repaint();
    }

    /** 30 times a second. */
    void tick()
    {
        if (proc.getStateStamp() != stamp) { stamp = proc.getStateStamp(); regions = proc.getRegions(); selected = -1; undoStack.clear(); if (onChange) onChange(); repaint(); }
        // what was held since the last look becomes a mark: on the 1/16 grid, and it replaces older marks of the same effect under it
        const auto taps = proc.collectTaps();
        if (! taps.empty())
        {
            remember();
            for (auto t : taps)
            {
                const double len = PinselProcessor::oneShotBeats (t.fx);
                t.start = juce::jmax (0.0, std::round (t.start * 4.0) / 4.0); t.end = len > 0.0 ? t.start + len : juce::jmax (t.start + 0.25, std::round (t.end * 4.0) / 4.0);
                regions.erase (std::remove_if (regions.begin(), regions.end(), [&] (const Region& r) { return r.fx == t.fx && r.start < t.end && r.end > t.start; }), regions.end());
                if ((int) regions.size() < PinselProcessor::maxRegions) regions.push_back (t);
            }
            selected = -1; commit();
        }
        if (++syncTick >= 15)
        {   // twice a second: a file without a place is compared with the running song
            syncTick = 0; proc.refreshClips();
            const auto found = proc.trySync (false);
            if (! found.empty())
            {
                bool carried = false;
                for (const auto& m : found) if (m.carry) { shift (regions, m.oldStart, m.oldStart + m.beats, m.newStart - m.oldStart); carried = true; }
                if (carried) commit();
                if (onMessage) onMessage ("The vocal found its place in the song.");
                if (onChange) onChange();
                repaint();
            }
        }
        const bool play = proc.isPlaying() || proc.isPreviewing(); const double beat = proc.getBeat(); const bool went = std::abs (beat - shownBeat) > 1.0e-6;
        auto& v = proc.view;
        if (went && mode == Mode::None && (beat < v.start || beat >= v.start + v.length)) v.start = juce::jmax (0.0, std::floor (beat / v.length) * v.length);
        bool lit = false; for (int f = 0; f < PinselEngine::numFx; ++f) lit |= proc.engine.getActivity (f) > 0.0f;
        if (play || play != wasPlaying || went || lit != wasLit) { wasPlaying = play; shownBeat = beat; wasLit = lit; repaint(); }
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
            const int last = proc.lastShownCol(); const float mid = main.getCentreY(), half = main.getHeight() * 0.5f - 3.0f;
            const float step = 3.0f; const double beatsPerPx = v.length / (double) main.getWidth();
            for (float px = main.getX(); px < main.getRight(); px += step)
            {
                const double b0 = v.start + (double) (px - main.getX()) * beatsPerPx, b1 = b0 + (double) step * beatsPerPx;
                int c0 = (int) std::floor (b0 * PinselProcessor::colsPerBeat), c1 = juce::jmax (c0 + 1, (int) std::floor (b1 * PinselProcessor::colsPerBeat)); if (c0 > last) break;
                float pk = 0.0f; for (int c = juce::jmax (0, c0); c < c1 && c <= last; ++c) pk = juce::jmax (pk, proc.shapeAt (c));
                const float h = juce::jmax (1.0f, half * std::sqrt (pk));
                const int owner = regionAt ((b0 + b1) * 0.5);
                g.setColour (owner >= 0 ? fxInfo[regions[(size_t) owner].fx].colour : bone.withAlpha (0.78f));
                g.fillRect (px, mid - h, step - 1.0f, h * 2.0f);
            }
            if (! proc.hasPicture())
            {
                auto text = main.withSizeKeepingCentre (main.getWidth(), 64.0f);
                g.setColour (bone); g.setFont (FatboardLookAndFeel::display (19.0f)); g.drawText ("Press play in your DAW", text.removeFromTop (30.0f), juce::Justification::centred, false);
                g.setColour (grey); g.setFont (FatboardLookAndFeel::body (12.5f));
                g.drawText ("Hold an effect down while the word plays. From then on it is there by itself.", text, juce::Justification::centred, false);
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

            // ---- the mark that is being held right now grows with the song
            for (int f = 0; f < PinselEngine::numFx; ++f)
            {
                const double from = proc.liveFrom (f); if (from < 0.0) continue;
                const double len = PinselProcessor::oneShotBeats (f), to = len > 0.0 ? from + len : juce::jmax (from, proc.getBeat());
                const auto box = juce::Rectangle<float> (x (from), main.getY(), juce::jmax (2.0f, x (to) - x (from)), main.getHeight());
                g.setColour (fxInfo[f].colour.withAlpha (0.4f)); g.fillRoundedRectangle (box, 3.0f); g.setColour (fxInfo[f].colour); g.drawRoundedRectangle (box, 3.0f, 1.5f);
            }

            // ---- the vocal files: a line under each one and its name, which is also its handle
            for (int i = 0; i < proc.numClips(); ++i)
            {
                const auto& c = proc.clip (i); const float a = x (c.start), b = x (c.start + c.beats (proc.getBpm())); const auto tag = tagOf (i);
                g.setColour (bone.withAlpha (c.placed ? 0.35f : 0.2f)); g.fillRect (juce::jmax (main.getX(), a), main.getBottom() - 2.0f, juce::jmax (0.0f, juce::jmin (main.getRight(), b) - juce::jmax (main.getX(), a)), 2.0f);
                if (tag.isEmpty()) continue;
                g.setColour (black.withAlpha (0.85f)); g.fillRoundedRectangle (tag, 3.0f);
                g.setColour (c.placed ? bone.withAlpha (0.7f) : amber); g.drawRoundedRectangle (tag.reduced (0.5f), 3.0f, 1.0f);
                g.setFont (FatboardLookAndFeel::displayBold (9.5f)); g.drawText (tagText (c), tag, juce::Justification::centred, false);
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
        layoutAreas();
        if (tagAt (e.position) >= 0) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); return; }
        const auto hit = hitTest (e.position);
        setMouseCursor (hit.part == Part::Left || hit.part == Part::Right ? juce::MouseCursor::LeftRightResizeCursor
                        : hit.part == Part::Body ? juce::MouseCursor::DraggingHandCursor
                        : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        layoutAreas(); moved = false; before = regions; mode = Mode::None;
        if (overview.expanded (0.0f, 4.0f).contains (e.position)) { mode = Mode::Scroll; scrollTo (e.position.x); return; }
        if (const int tag = tagAt (e.position); tag >= 0)
        {
            if (e.mods.isPopupMenu()) { clipMenu (tag); return; }
            mode = Mode::Clip; clipIndex = tag; clipGrabStart = proc.clip (tag).start; grabBeat = beatAt (e.position.x); return;
        }
        if (! main.contains (e.position)) return;
        const auto hit = hitTest (e.position);
        if (hit.index >= 0 && (e.mods.isPopupMenu() || e.getNumberOfClicks() > 1)) { selected = hit.index; removeSelected(); return; }
        if (e.mods.isPopupMenu()) return;
        if (hit.index >= 0)
        {
            selected = hit.index; grabbed = regions[(size_t) selected]; grabBeat = beatAt (e.position.x);
            mode = hit.part == Part::Left ? Mode::Left : hit.part == Part::Right ? Mode::Right : Mode::Move;
            if (onChange) onChange();
            repaint(); return;
        }
        if (selected >= 0) { selected = -1; if (onChange) onChange(); repaint(); }          // empty ground: nothing is made here, marks come from holding an effect
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (mode == Mode::Scroll) { scrollTo (e.position.x); return; }
        if (mode == Mode::Clip)
        {
            if (clipIndex >= proc.numClips() || std::abs (e.position.x - e.mouseDownPosition.x) < 2.0f) return;
            const auto& c = proc.clip (clipIndex); double d = beatAt (e.position.x) - grabBeat; if (proc.view.snap && ! e.mods.isAltDown()) d = std::round (d * 4.0) / 4.0;
            const bool carry = c.placed || c.carry; const double beats = c.beats (proc.getBpm());
            proc.moveClip (clipIndex, clipGrabStart + d);
            if (carry) { regions = before; shift (regions, clipGrabStart, clipGrabStart + beats, d); }
            moved = true; repaint(); return;
        }
        if (mode == Mode::None || ! hasSelection()) return;
        auto& r = regions[(size_t) selected]; const double b = beatAt (e.position.x), shortest = 1.0 / 32.0;
        if (mode == Mode::Move) { const double len = grabbed.end - grabbed.start, s = juce::jmax (0.0, snap (grabbed.start + (b - grabBeat), e)); r.start = s; r.end = s + len; }
        else if (mode == Mode::Left)  r.start = juce::jlimit (0.0, r.end - shortest, snap (b, e));
        else if (mode == Mode::Right) r.end = juce::jmax (r.start + shortest, snap (b, e));
        moved = true; repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        const auto was = mode; mode = Mode::None;
        if (was == Mode::Scroll || was == Mode::None) return;
        if (was == Mode::Clip) { if (moved) { commit(); if (onMessage) onMessage ("Moved the vocal by hand. Right-click its name to let it find its place by itself again."); } return; }
        if (moved) { undoStack.push_back (before); if (undoStack.size() > 40) undoStack.erase (undoStack.begin()); commit(); }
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
    enum class Mode { None, Move, Left, Right, Scroll, Clip };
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
    static juce::String tagText (const PinselProcessor::Clip& c) { return (c.name.length() > 26 ? c.name.substring (0, 25) + "..." : c.name) + (c.placed ? "" : "   press play in the DAW to sync"); }
    /** The name tag of a vocal file: at its start, kept inside the view while any of the file shows. Empty = out of sight. */
    juce::Rectangle<float> tagOf (int i) const
    {
        const auto& c = proc.clip (i); const float a = x (c.start), b = x (c.start + c.beats (proc.getBpm()));
        if (b < main.getX() || a > main.getRight()) return {};
        const float tw = juce::GlyphArrangement::getStringWidth (FatboardLookAndFeel::displayBold (9.5f), tagText (c)) + 16.0f;
        return { juce::jlimit (main.getX(), juce::jmax (main.getX(), main.getRight() - tw), a), main.getBottom() - 5.0f - 17.0f * (float) (i + 1), tw, 15.0f };
    }
    int tagAt (juce::Point<float> p) const { for (int i = proc.numClips() - 1; i >= 0; --i) if (tagOf (i).expanded (2.0f).contains (p)) return i; return -1; }
    void clipMenu (int i)
    {
        juce::PopupMenu m; m.addItem (1, "Find its place in the song again", true, false); m.addItem (2, "Remove this vocal");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe = juce::Component::SafePointer<PaintView> (this), i] (int choice)
        {
            if (safe == nullptr || i >= safe->proc.numClips()) return;
            if (choice == 1) { safe->proc.moveClip (i, safe->proc.clip (i).start, false); if (safe->onMessage) safe->onMessage ("Press play in your DAW for a few beats and the vocal snaps to the song."); }
            if (choice == 2) safe->proc.removeClip (i);
            if (safe->onChange) safe->onChange();
            safe->repaint();
        });
    }
    /** Regions that start inside [from, to) travel by delta. */
    static void shift (std::vector<Region>& rs, double from, double to, double delta)
    {
        for (auto& r : rs) if (r.start >= from - 1.0e-9 && r.start < to) { const double d = juce::jmax (delta, -r.start); r.start += d; r.end += d; }
    }
    double songLength() const
    {
        double end = (double) (proc.lastShownCol() + 1) / (double) PinselProcessor::colsPerBeat; for (const auto& r : regions) end = juce::jmax (end, r.end);
        return juce::jmax (16.0, end, proc.view.start + proc.view.length);
    }
    void scrollTo (float px) { auto& v = proc.view; const double all = songLength(); v.start = juce::jlimit (0.0, juce::jmax (0.0, all - v.length), (double) ((px - overview.getX()) / overview.getWidth()) * all - v.length * 0.5); repaint(); }
    void remember() { undoStack.push_back (regions); if (undoStack.size() > 40) undoStack.erase (undoStack.begin()); }
    void commit()   { proc.setRegions (regions); stamp = proc.getStateStamp(); if (onChange) onChange(); repaint(); }

    PinselProcessor& proc;
    std::vector<Region> regions, before; std::vector<std::vector<Region>> undoStack;
    int selected = -1, stamp = 0, clipIndex = 0, syncTick = 0; Mode mode = Mode::None; bool moved = false, wasPlaying = false, wasLit = false;
    double grabBeat = 0.0, shownBeat = -1.0, clipGrabStart = 0.0; Region grabbed;
    juce::Rectangle<float> ruler, main, overview;
};

/** One effect, big enough to hit without looking: held down = the effect sounds for as long as it is held. */
class Pad : public juce::Component, public juce::SettableTooltipClient
{
public:
    Pad (int number, const FxInfo& fx) : index (number), info (fx) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void (bool)> onHold;
    void set (float litNow, int marksNow, bool downNow) { if (std::abs (litNow - lit) > 0.02f || marksNow != marks || downNow != down) { lit = litNow; marks = marksNow; down = downNow; repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu() && onHold) onHold (true); }
    void mouseUp (const juce::MouseEvent&) override     { if (onHold) onHold (false); }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        const auto r = getLocalBounds().toFloat(); const float on = juce::jmax (lit, down ? 1.0f : 0.0f);
        FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto face = r.reduced (4.0f);
        g.setColour (info.colour.withAlpha (0.14f + 0.78f * on)); g.fillRoundedRectangle (face, 9.0f);
        g.setColour (info.colour.withAlpha (0.55f + 0.45f * on)); g.drawRoundedRectangle (face.reduced (0.75f), 9.0f, 1.5f);
        g.setColour (on > 0.5f ? black : bone); g.setFont (FatboardLookAndFeel::display (17.0f)); g.drawText (info.name, face, juce::Justification::centred, false);
        g.setFont (FatboardLookAndFeel::displayBold (9.5f)); g.setColour ((on > 0.5f ? black : bone).withAlpha (0.7f));
        g.drawText (juce::String (index + 1), face.reduced (10.0f, 7.0f), juce::Justification::topLeft, false);
        if (marks > 0) g.drawText (juce::String (marks) + (marks == 1 ? " mark" : " marks"), face.reduced (10.0f, 7.0f), juce::Justification::bottomRight, false);
        g.drawText (PinselProcessor::oneShotBeats (index) > 0.0 ? "tap" : "hold", face.reduced (10.0f, 7.0f), juce::Justification::bottomLeft, false);
    }
private:
    int index; FxInfo info; float lit = 0.0f; int marks = 0; bool down = false;
};

class PinselEditor : public FatboardEditorBase
{
public:
    explicit PinselEditor (PinselProcessor& p)
        : FatboardEditorBase (p, FatboardColours::ice, "Paint", "HOLD IT", "ON THE WORD.",
                              "Let the song run in your DAW and hold an effect while the word plays. Keys 1 to 7 work too. Wrong spot? Drag the mark or right-click it."),
          proc (p), view (p)
    {
        static const char* tips[PinselEngine::numFx] = {
            "A quarter-note echo that keeps repeating after the word", "An eighth-note echo that jumps left and right", "A long hall on this word only",
            "Repeats the first 1/16 for as long as you hold", "One tap: the tape slows down to a stop over one beat", "Pitched down, dark and driven",
            "One tap: the record is thrown backwards for one beat" };
        for (int f = 0; f < PinselEngine::numFx; ++f)
        {
            auto* pad = pads.add (new Pad (f, fxInfo[f])); pad->setTooltip (tips[f]);
            pad->onHold = [this, f] (bool down) { hold (f, down); };
            addAndMakeVisible (pad);
        }
        undoButton.onClick = [this] { view.undo(); }; clearButton.onClick = [this] { view.clearAll(); };
        undoButton.setTooltip ("Takes back the last mark or change"); clearButton.setTooltip ("Removes every mark. Undo brings them back.");
        addAndMakeVisible (undoButton); addAndMakeVisible (clearButton);
        addAndMakeVisible (view);
        view.onChange = [this] { refresh(); };
        view.onMessage = [this] (const juce::String& text) { say (text); };
        setWantsKeyboardFocus (true);
        refresh(); start (1040, 620);
    }
    ~PinselEditor() override { for (int f = 0; f < PinselEngine::numFx; ++f) proc.release (f); }

    // keys 1 to 7 are the seven effects
    bool keyPressed (const juce::KeyPress& k) override { const int c = k.getKeyCode(); return c >= '1' && c < '1' + PinselEngine::numFx; }
    bool keyStateChanged (bool) override
    {
        bool mine = false;
        for (int f = 0; f < PinselEngine::numFx; ++f)
        {
            const bool down = juce::KeyPress::isKeyCurrentlyDown ('1' + f);
            if (down != keyDown[(size_t) f]) { keyDown[(size_t) f] = down; hold (f, down); mine = true; }
        }
        return mine;
    }

private:
    void hold (int f, bool down)
    {
        if (down) { proc.press (f); proc.view.brush = f; if (! proc.isPlaying()) say ("The song is not running. Press play in your DAW, then hold the effect on the word."); }
        else proc.release (f);
    }
    void say (const juce::String& text) { message = text; messageUntil = juce::Time::getMillisecondCounter() + 7000u; }

    void layout (juce::Rectangle<int> r) override
    {
        auto row = r.removeFromBottom (30); r.removeFromBottom (10);
        clearButton.setBounds (row.removeFromRight (96)); row.removeFromRight (8); undoButton.setBounds (row.removeFromRight (72));
        auto tiles = r.removeFromBottom (104); r.removeFromBottom (12);
        view.setBounds (r);
        const int w = tiles.getWidth() / PinselEngine::numFx;
        for (int f = 0; f < PinselEngine::numFx; ++f) pads[f]->setBounds (tiles.removeFromLeft (w).reduced (3, 0));
    }
    void tick() override
    {
        view.tick();
        for (int f = 0; f < PinselEngine::numFx; ++f) pads[f]->set (active() ? proc.engine.getActivity (f) : 0.0f, view.countOf (f), proc.isHeld (f));
        const bool talking = message.isNotEmpty() && juce::Time::getMillisecondCounter() < messageUntil && ! proc.isPlaying();
        const int n = view.total();
        setStatus (! active() ? juce::String ("Bypassed.")
                   : talking ? message
                   : (proc.isPlaying() ? juce::String ("Song is running. Hold an effect on the word.") : juce::String ("Press play in your DAW."))
                       + "\n" + juce::String (n) + (n == 1 ? " mark" : " marks") + "   " + juce::String (proc.getBpm(), 1) + " BPM", talking);
    }
    void refresh() { undoButton.setEnabled (view.canUndo()); clearButton.setEnabled (view.total() > 0); }

    PinselProcessor& proc; PaintView view;
    juce::OwnedArray<Pad> pads;
    juce::TextButton undoButton { "Undo" }, clearButton { "Clear all" };
    std::array<bool, (size_t) PinselEngine::numFx> keyDown {};
    juce::String message; juce::uint32 messageUntil = 0;
};

juce::AudioProcessorEditor* PinselProcessor::createEditor() { return new PinselEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PinselProcessor(); }

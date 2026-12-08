// Ton – pitch correction in real time. Engine: TonEngine.h.
#include "FatboardKit.h"
#include <array>
#include <functional>
#include "TonEngine.h"

class TonProcessor : public FatboardProcessorBase
{
public:
    static constexpr const char* kKey = "key"; static constexpr const char* kScale = "scale"; static constexpr const char* kSpeed = "speed"; static constexpr const char* kAmount = "amount";
    static constexpr const char* kTransition = "transition"; static constexpr const char* kTolCents = "tolCents"; static constexpr const char* kTolTime = "tolTime";
    static constexpr const char* kVibrato = "vibrato"; static constexpr const char* kRange = "range"; static constexpr const char* kReference = "reference";
    static constexpr int customScale = 5;
    static juce::String noteId (int pc) { return "note" + juce::String (pc); }
    TonProcessor() : FatboardProcessorBase ("Ton", makeLayout()) {}
    static Layout makeLayout()
    {
        Layout l; static const char* names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        addChoice (l, kKey, "Key", { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, 0);
        addChoice (l, kScale, "Scale", { "Chromatic", "Major", "Minor", "Maj Penta", "Min Penta", "Own notes" }, 1);
        auto time = [] (float v) { return v < 0.5f ? juce::String ("hard") : juce::String (juce::roundToInt (v)) + " ms"; };
        addFloat (l, kSpeed, "Speed", 0.0f, 400.0f, 25.0f, time, 60.0f);
        addFloat (l, kTransition, "Transition", 0.0f, 400.0f, 25.0f, time, 60.0f);
        addFloat (l, kTolCents, "Tolerance", 0.0f, 50.0f, 18.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ct"; });
        addFloat (l, kTolTime, "Tol. Time", 4.0f, 200.0f, 12.0f, [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }, 40.0f);
        addFloat (l, kVibrato, "Vibrato", 0.0f, 1.0f, 0.0f, [] (float v) { return v < 0.005f ? juce::String ("flat") : "keep " + pct (v); });
        addFloat (l, kAmount, "Amount", 0.0f, 1.0f, 1.0f, pct);
        addFloat (l, kReference, "A4", 415.0f, 466.0f, 440.0f, [] (float v) { return juce::String (v, 1) + " Hz"; });
        addChoice (l, kRange, "Range", { "Generic", "Bass", "Baritone", "Tenor", "Alto", "Soprano" }, 0);
        for (int pc = 0; pc < 12; ++pc) l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { noteId (pc), 1 }, juce::String ("Note ") + names[pc], true));
        addBool (l, kActive, "In", true);
        return l;
    }
    /** The 12 notes that are allowed right now (bit 0 = C), from key + scale or from the own selection. */
    int allowedMask() const
    {
        const int sc = (int) value (kScale);
        if (sc != customScale) return TonEngine::scaleMask ((int) value (kKey), (TonEngine::Scale) juce::jlimit (0, (int) TonEngine::numScales - 1, sc));
        int m = 0; for (int pc = 0; pc < 12; ++pc) if (apvts.getRawParameterValue (noteId (pc))->load() > 0.5f) m |= 1 << pc;
        return m == 0 ? 0xFFF : m;
    }
    void prepareToPlay (double sr, int) override { engine.prepare (sr, getMainBusNumOutputChannels()); setLatencySamples (engine.getLatencySamples()); }
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd;
        const int sc = (int) value (kScale);
        engine.setAdvanced (value (kTransition), value (kTolCents), value (kTolTime), value (kVibrato), (TonEngine::Range) juce::jlimit (0, (int) TonEngine::numRanges - 1, (int) value (kRange)), value (kReference), sc == customScale ? allowedMask() : 0);
        // bypass = Amount 0: the audio keeps running through the same short delay, so nothing jumps in time
        engine.setParams ((int) value (kKey), (TonEngine::Scale) juce::jlimit (0, (int) TonEngine::numScales - 1, sc), value (kSpeed), isOn (kActive) ? value (kAmount) : 0.0f);
        engine.process (b.getArrayOfWritePointers(), juce::jmin (2, b.getNumChannels()), b.getNumSamples());
    }
    juce::AudioProcessorEditor* createEditor() override;
    TonEngine engine;
};

static juce::String tonNoteName (int midi) { static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; return juce::String (n[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1); }

/** The tuner: level in, a wheel that shows how far off the voice is, the note, a lane with the last five seconds, level out. */
class TunerView : public juce::Component
{
public:
    TunerView() { sungH.fill (-1.0f); outH.fill (-1.0f); }
    void set (float sung, float target, float cents, float inPeak, float outPeak)
    {
        const bool has = sung >= 0.0f && target >= 0.0f;
        sungH[(size_t) pos] = has ? sung : -1.0f; outH[(size_t) pos] = has ? sung + cents * 0.01f : -1.0f; pos = (pos + 1) % (int) sungH.size();
        if (has) centre = centre < 0.0f ? target : centre + (target - centre) * 0.08f;
        s = sung; t = target; c = cents; in = inPeak; out = outPeak; repaint();
    }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 12.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this); auto area = r.reduced (18.0f, 14.0f); const bool has = s >= 0.0f && t >= 0.0f;
        auto meter = [&] (juce::Rectangle<float> m, float peak, const char* name)
        {
            g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (9.0f)); g.drawText (name, m.removeFromTop (14.0f), juce::Justification::centred, false);
            auto bar = m.withSizeKeepingCentre (8.0f, m.getHeight() - 4.0f); g.setColour (line); g.fillRoundedRectangle (bar, 4.0f);
            const float db = 20.0f * std::log10 (peak + 1.0e-6f), f = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);
            if (f > 0.01f) { auto lit = bar.withTop (bar.getBottom() - bar.getHeight() * f); g.setColour ((db > -1.0f ? bone : acc).withAlpha (0.25f)); g.fillRoundedRectangle (lit.expanded (3.0f, 0.0f), 6.0f); g.setColour (db > -1.0f ? bone : acc); g.fillRoundedRectangle (lit, 4.0f); }
        };
        meter (area.removeFromLeft (30.0f), in, "IN"); meter (area.removeFromRight (30.0f), out, "OUT"); area.removeFromLeft (14.0f); area.removeFromRight (14.0f);

        // the wheel: 25 segments over 240 degrees, the middle one = exactly on the note, the outer ones = 50 cents off
        auto wheel = area.removeFromLeft (area.getHeight() * 1.25f); const juce::Point<float> mid (wheel.getCentreX(), wheel.getCentreY() + wheel.getHeight() * 0.10f);
        const float rOut = wheel.getHeight() * 0.58f, rIn = rOut * 0.70f, sweep = 2.1f, off = has ? juce::jlimit (-50.0f, 50.0f, (s - t) * 100.0f) : 0.0f; const int segs = 25, lit = juce::roundToInt (off / 50.0f * 12.0f);
        for (int i = 0; i < segs; ++i)
        {
            const int k = i - 12; const float a0 = (float) k / 12.0f * sweep - 0.062f, a1 = a0 + 0.124f;
            juce::Path seg; seg.addCentredArc (mid.x, mid.y, (rOut + rIn) * 0.5f, (rOut + rIn) * 0.5f, 0.0f, a0, a1, true);
            const bool on = has && ((lit >= 0 && k >= 0 && k <= lit) || (lit < 0 && k <= 0 && k >= lit));
            if (on) { g.setColour (acc.withAlpha (0.20f)); g.strokePath (seg, juce::PathStrokeType (rOut - rIn + 6.0f)); }
            g.setColour (on ? (k == 0 ? bone : acc) : (k == 0 ? dim : line)); g.strokePath (seg, juce::PathStrokeType (rOut - rIn));
        }
        g.setColour (has ? acc : dim); g.setFont (FatboardLookAndFeel::display (rIn * 0.62f));
        g.drawText (has ? tonNoteName ((int) std::lround (t)) : juce::String ("--"), juce::Rectangle<float> (rIn * 2.0f, rIn * 0.9f).withCentre ({ mid.x, mid.y - rIn * 0.05f }), juce::Justification::centred, false);
        g.setColour (has ? bone : dim); g.setFont (FatboardLookAndFeel::body (11.0f));
        g.drawText (has ? juce::String (off > 0 ? "+" : "") + juce::String (juce::roundToInt ((s - t) * 100.0f)) + " ct  ·  moved " + juce::String (juce::roundToInt (c)) : juce::String ("no note"), juce::Rectangle<float> (wheel.getX(), mid.y + rIn * 0.42f, wheel.getWidth(), 14.0f), juce::Justification::centred, false);
        g.setColour (dim); g.setFont (FatboardLookAndFeel::displayBold (8.5f)); g.drawText ("-50", juce::Rectangle<float> (wheel.getX(), wheel.getBottom() - 12.0f, 30.0f, 12.0f), juce::Justification::centredLeft, false); g.drawText ("+50", juce::Rectangle<float> (wheel.getRight() - 30.0f, wheel.getBottom() - 12.0f, 30.0f, 12.0f), juce::Justification::centredRight, false);

        // the lane: 2.5 semitones up and down around where the voice is
        area.removeFromLeft (16.0f); const float span = 2.5f, m0 = centre < 0.0f ? 60.0f : centre;
        auto Y = [&] (float note) { return area.getCentreY() - (note - m0) / span * area.getHeight() * 0.5f; };
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (area.toNearestInt());
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (int n = (int) std::floor (m0 - span); n <= (int) std::ceil (m0 + span); ++n)
        {
            const bool isTarget = has && n == (int) std::lround (t), ok = (allowed >> (((n % 12) + 12) % 12)) & 1; const float y = Y ((float) n);
            if (! ok) { g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (area.getX() + 26.0f, Y ((float) n + 0.5f), area.getWidth() - 26.0f, Y ((float) n - 0.5f) - Y ((float) n + 0.5f)); }
            g.setColour (isTarget ? acc.withAlpha (0.45f) : line); g.fillRect (area.getX() + 26.0f, y - (isTarget ? 1.0f : 0.5f), area.getWidth() - 26.0f, isTarget ? 2.0f : 1.0f);
            g.setColour (isTarget ? acc : (ok ? grey.withAlpha (0.7f) : dim.withAlpha (0.5f))); g.drawText (tonNoteName (n), juce::Rectangle<float> (area.getX(), y - 6.0f, 24.0f, 12.0f), juce::Justification::centredLeft, false);
        }
        auto plot = area.withTrimmedLeft (28.0f); const int n = (int) sungH.size();
        auto trace = [&] (const std::array<float, 150>& h) { juce::Path p; bool open = false; for (int i = 0; i < n; ++i) { const float v = h[(size_t) ((pos + i) % n)]; if (v < 0.0f) { open = false; continue; } const float x = plot.getX() + plot.getWidth() * (float) i / (float) (n - 1), y = Y (v); if (open) p.lineTo (x, y); else p.startNewSubPath (x, y); open = true; } return p; };
        g.setColour (bone.withAlpha (0.45f)); g.strokePath (trace (sungH), juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        FatboardLookAndFeel::glowStroke (g, trace (outH), acc, 2.2f, 0.75f);
    }
    int allowed = 0xFFF;
private:
    float s = -1.0f, t = -1.0f, c = 0.0f, centre = -1.0f, in = 0.0f, out = 0.0f; std::array<float, 150> sungH {}, outH {}; int pos = 0;   // 150 points at 30 per second = 5 seconds
};

/** One octave of piano keys: lit = the note it is pulling to, dark with a bar = not allowed. Click a key to allow or forbid it. */
class KeysView : public juce::Component
{
public:
    std::function<void (int)> onToggle;
    void set (int allowedMask, int targetPc) { if (allowedMask != allowed || targetPc != target) { allowed = allowedMask; target = targetPc; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours; const auto acc = FatboardLookAndFeel::accentOf (*this);
        g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRoundedRectangle (getLocalBounds().toFloat().translated (0.0f, 3.0f), 10.0f);
        for (int pass = 0; pass < 2; ++pass)
            for (int pc = 0; pc < 12; ++pc)
            {
                if (isBlack (pc) != (pass == 1)) continue;
                const auto k = keyRect (pc); const bool ok = (allowed >> pc) & 1, hit = pc == target; const float rad = pass == 1 ? 5.0f : 8.0f;
                juce::Colour top = pass == 1 ? juce::Colour (0xFF2B2927) : juce::Colour (0xFFFFFFFF), low = pass == 1 ? juce::Colour (0xFF0C0B0A) : juce::Colour (0xFFDADBE0);
                if (! ok) { top = pass == 1 ? juce::Colour (0xFF191817) : juce::Colour (0xFFB4B6BD); low = pass == 1 ? juce::Colour (0xFF0A0909) : juce::Colour (0xFF9EA0A8); }
                if (hit) { top = FatboardLookAndFeel::inkOf (*this).brighter (0.3f); low = FatboardLookAndFeel::inkOf (*this); g.setColour (acc.withAlpha (0.28f)); g.fillRoundedRectangle (k.expanded (4.0f), rad + 4.0f); }
                g.setGradientFill (juce::ColourGradient (top, 0.0f, k.getY(), low, 0.0f, k.getBottom(), false)); g.fillRoundedRectangle (k, rad);
                g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawRoundedRectangle (k, rad, 1.0f);
                static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
                g.setFont (FatboardLookAndFeel::displayBold (pass == 1 ? 8.5f : 10.0f));
                g.setColour (hit ? juce::Colours::white : pass == 1 ? (ok ? grey : dim) : (ok ? juce::Colour (0xFF3A3A3F) : juce::Colour (0xFF5C5C62))); g.drawText (n[pc], k.withTrimmedBottom (6.0f), juce::Justification::centredBottom, false);
                if (! ok) { g.setColour (pass == 1 ? dim : juce::Colour (0xFF5C5C62)); g.fillRoundedRectangle (juce::Rectangle<float> (k.getWidth() * 0.5f, 3.0f).withCentre ({ k.getCentreX(), k.getY() + 12.0f }), 1.5f); }
            }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        for (int pass = 1; pass >= 0; --pass) for (int pc = 0; pc < 12; ++pc) if (isBlack (pc) == (pass == 1) && keyRect (pc).contains (e.position)) { if (onToggle) onToggle (pc); return; }
    }
private:
    static bool isBlack (int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
    juce::Rectangle<float> keyRect (int pc) const
    {
        static const int whiteIndex[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 }; const float ww = (float) getWidth() / 7.0f, h = (float) getHeight();
        if (! isBlack (pc)) return { (float) whiteIndex[pc] * ww + 1.5f, 0.0f, ww - 3.0f, h };
        return { ((float) whiteIndex[pc] + 1.0f) * ww - ww * 0.29f, 0.0f, ww * 0.58f, h * 0.60f };
    }
    int allowed = 0xFFF, target = -1;
};

class TonEditor : public FatboardEditorBase
{
public:
    explicit TonEditor (TonProcessor& p)
        : FatboardEditorBase (p, FatboardColours::sky, "Tune", "SING IT.", "IT LANDS.", "Speed holds the note, Transition is the slide between notes. Click a piano key to forbid or allow that note. Double-click a knob resets it."),
          proc (p), speed (addKnob (TonProcessor::kSpeed, "Speed")), transition (addKnob (TonProcessor::kTransition, "Transition")), tolerance (addKnob (TonProcessor::kTolCents, "Tolerance")), tolTime (addKnob (TonProcessor::kTolTime, "Tol. Time")),
          vibrato (addKnob (TonProcessor::kVibrato, "Vibrato")), amount (addKnob (TonProcessor::kAmount, "Amount")), reference (addKnob (TonProcessor::kReference, "A4")),
          key (addPills (TonProcessor::kKey, "Key")), scale (addPills (TonProcessor::kScale, "Scale")), range (addPills (TonProcessor::kRange, "Voice range"))
    {
        addAndMakeVisible (view); addAndMakeVisible (keys);
        keys.onToggle = [this] (int pc)
        {
            auto setP = [this] (const juce::String& id, float v) { if (auto* q = proc.apvts.getParameter (id)) { q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture(); } };
            const int mask = proc.allowedMask();
            if ((mask & ~(1 << pc)) == 0) return;                                             // the last allowed note stays
            if ((int) proc.apvts.getRawParameterValue (TonProcessor::kScale)->load() != TonProcessor::customScale)
            {   // first click: take over the notes of the current scale as the own selection
                for (int n = 0; n < 12; ++n) setP (TonProcessor::noteId (n), (float) ((mask >> n) & 1));
                setP (TonProcessor::kScale, (float) TonProcessor::customScale);
            }
            setP (TonProcessor::noteId (pc), ((mask >> pc) & 1) ? 0.0f : 1.0f);
        };
        setPresets ({ { "Natural Lead", { { "speed", 60.0f }, { "transition", 80.0f }, { "tolCents", 25.0f }, { "tolTime", 30.0f }, { "vibrato", 0.6f }, { "amount", 0.85f } } },
                      { "Tight Rap Melody", { { "speed", 20.0f }, { "transition", 25.0f }, { "tolCents", 18.0f }, { "tolTime", 12.0f }, { "vibrato", 0.2f }, { "amount", 1.0f } } },
                      { "Hard Tune", { { "speed", 0.0f }, { "transition", 0.0f }, { "tolCents", 5.0f }, { "tolTime", 4.0f }, { "vibrato", 0.0f }, { "amount", 1.0f } } },
                      { "Soft Help", { { "speed", 150.0f }, { "transition", 150.0f }, { "tolCents", 30.0f }, { "tolTime", 40.0f }, { "vibrato", 1.0f }, { "amount", 0.6f } } },
                      { "Adlibs Robot", { { "speed", 0.0f }, { "transition", 10.0f }, { "tolCents", 0.0f }, { "tolTime", 4.0f }, { "vibrato", 0.0f }, { "amount", 1.0f } } } }, juce::StringArray { "key", "scale", "reference", "range", "note0", "note1", "note2", "note3", "note4", "note5", "note6", "note7", "note8", "note9", "note10", "note11" });
        start (980, 870);
    }
private:
    void layout (juce::Rectangle<int> r) override
    {
        view.setBounds (r.removeFromTop (164)); r.removeFromTop (10);
        auto low = r.removeFromBottom (62); scale.setBounds (low.removeFromLeft (500)); low.removeFromLeft (20); range.setBounds (low); r.removeFromBottom (6);
        auto mid = r.removeFromBottom (62); keys.setBounds (mid.removeFromRight (300).withTrimmedTop (2)); mid.removeFromRight (20); key.setBounds (mid); r.removeFromBottom (8);
        auto big = r.removeFromLeft (r.getHeight() + 10); speed.setBounds (big.withSizeKeepingCentre (juce::jmin (big.getWidth(), big.getHeight()), juce::jmin (big.getWidth(), big.getHeight())));
        r.removeFromLeft (10); grid (r, { &transition, &tolerance, &tolTime, &vibrato, &amount, &reference }, 3);
    }
    void tick() override
    {
        const auto& e = proc.engine; const bool on = active(); const float tg = on ? e.getTargetNote() : -1.0f;
        view.allowed = proc.allowedMask(); view.set (on ? e.getSungNote() : -1.0f, tg, e.getShiftCents(), e.getInputPeak(), e.getOutputPeak());
        keys.set (view.allowed, tg >= 0.0f ? (((int) std::lround (tg) % 12) + 12) % 12 : -1);
        const bool own = (int) proc.apvts.getRawParameterValue (TonProcessor::kScale)->load() == TonProcessor::customScale; key.setAlpha (own ? 0.35f : 1.0f);
        setStatus (! on ? "Bypassed." : e.getSungNote() < 0.0f ? "Waiting for a note. Breath and S sounds pass untouched." : own ? "Pulling the voice onto your own notes." : "Pulling the voice onto the note.");
    }
    TonProcessor& proc; BigKnob& speed; BigKnob& transition; BigKnob& tolerance; BigKnob& tolTime; BigKnob& vibrato; BigKnob& amount; BigKnob& reference; PillGroup& key; PillGroup& scale; PillGroup& range; TunerView view; KeysView keys;
};
juce::AudioProcessorEditor* TonProcessor::createEditor() { return new TonEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TonProcessor(); }

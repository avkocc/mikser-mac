// Mikser EQ – eight band channel EQ with analyzer, in the spirit of Logic's Channel EQ. Engine: EqEngine.h
// Drag a point on the curve: left/right = frequency, up/down = gain. Mouse wheel = width (Q), on the high/low pass = slope.
// Double-click a point: band on/off. Double-click on an empty spot: a free bell band appears there.
// 0.20: bands 2-7 can be dynamic - they only move while their range sticks out (Dynamic and Threshold knobs, or Cmd-drag a point).
#include "FatboardKit.h"
#include "EqEngine.h"
#include <juce_dsp/juce_dsp.h>

namespace EqIds
{
    inline juce::String on (int b)    { return "b" + juce::String (b + 1) + "_on"; }
    inline juce::String freq (int b)  { return "b" + juce::String (b + 1) + "_freq"; }
    inline juce::String gain (int b)  { return "b" + juce::String (b + 1) + "_gain"; }
    inline juce::String q (int b)     { return "b" + juce::String (b + 1) + "_q"; }
    inline juce::String slope (int b) { return "b" + juce::String (b + 1) + "_slope"; }
    inline juce::String dyn (int b)   { return "b" + juce::String (b + 1) + "_dyn"; }
    inline juce::String thr (int b)   { return "b" + juce::String (b + 1) + "_thr"; }
    inline juce::String autoThr (int b) { return "b" + juce::String (b + 1) + "_auto"; }
    static constexpr const char* output = "output";
    static constexpr const char* analyzer = "analyzer";
    static constexpr float defaultFreq[EqEngine::numBands] = { 30.0f, 80.0f, 200.0f, 600.0f, 2000.0f, 5000.0f, 10000.0f, 18000.0f };
    static constexpr const char* bandName[EqEngine::numBands] = { "High Pass", "Low Shelf", "Bell", "Bell", "Bell", "Bell", "High Shelf", "Low Pass" };
    inline bool hasGain (int b) { return b != 0 && b != EqEngine::numBands - 1; }
    inline juce::Colour colour (int b)
    {
        static const juce::uint32 c[EqEngine::numBands] = { 0xFFB8BEC8, 0xFFFF6B6B, 0xFFFFA94D, 0xFFFFD43B, 0xFF69DB7C, 0xFF4DABF7, 0xFF9775FA, 0xFFF783AC };
        return juce::Colour (c[b]);
    }
}

class EqProcessor : public FatboardProcessorBase
{
public:
    EqProcessor() : FatboardProcessorBase ("MikserEq", makeLayout()) { fifoBuffer.resize ((size_t) fifo.getTotalSize()); }

    static Layout makeLayout()
    {
        Layout l;
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            const auto n = juce::String (b + 1) + " ";
            l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { EqIds::on (b), 1 }, n + "On", false));
            {
                juce::NormalisableRange<float> r (10.0f, 20000.0f, 0.0f); r.setSkewForCentre (1000.0f);
                l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { EqIds::freq (b), 1 }, n + "Freq", r, EqIds::defaultFreq[b],
                         juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return hz (v); })));
            }
            if (EqIds::hasGain (b))
                l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { EqIds::gain (b), 1 }, n + "Gain", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.0f), 0.0f,
                         juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return db (v); })));
            {
                juce::NormalisableRange<float> r (0.1f, 20.0f, 0.0f); r.setSkewForCentre (1.0f);
                const float def = EqIds::hasGain (b) ? (b == 1 || b == 6 ? 0.71f : 1.0f) : 0.71f;
                l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { EqIds::q (b), 1 }, n + "Q", r, def,
                         juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return juce::String (v, v < 10.0f ? 2 : 1); })));
            }
            if (! EqIds::hasGain (b))
                l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { EqIds::slope (b), 1 }, n + "Slope", juce::StringArray { "6 dB", "12 dB", "18 dB", "24 dB", "36 dB", "48 dB" }, b == 0 ? 3 : 1));
        }
        addFloat (l, EqIds::output, "Output", -24.0f, 24.0f, 0.0f, db);
        addChoice (l, EqIds::analyzer, "Analyzer", { "Off", "Pre", "Post" }, 2);
        addBool (l, kActive, "In", true);
        // 0.20, added at the end so every older parameter keeps its place in the host: the dynamic part of bands 2-7
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            if (! EqIds::hasGain (b)) continue;
            const auto n = juce::String (b + 1) + " ";
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { EqIds::dyn (b), 1 }, n + "Dynamic", juce::NormalisableRange<float> (-18.0f, 18.0f, 0.0f), 0.0f,
                     juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return std::abs (v) < 0.05f ? juce::String ("off") : db (v); })));
            l.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { EqIds::thr (b), 1 }, n + "Threshold", juce::NormalisableRange<float> (-60.0f, 0.0f, 0.0f), -30.0f,
                     juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return db (v); })));
            l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { EqIds::autoThr (b), 1 }, n + "Auto Threshold", true));
        }
        return l;
    }

    EqEngine::BandParams bandParams (int b) const
    {
        EqEngine::BandParams p;
        p.on = apvts.getRawParameterValue (EqIds::on (b))->load() > 0.5f;
        p.freq = apvts.getRawParameterValue (EqIds::freq (b))->load();
        p.gainDb = EqIds::hasGain (b) ? apvts.getRawParameterValue (EqIds::gain (b))->load() : 0.0f;
        p.q = apvts.getRawParameterValue (EqIds::q (b))->load();
        p.slope = EqIds::hasGain (b) ? 1 : (int) apvts.getRawParameterValue (EqIds::slope (b))->load();
        if (EqIds::hasGain (b))
        {
            p.dynDb = apvts.getRawParameterValue (EqIds::dyn (b))->load(); p.thrDb = apvts.getRawParameterValue (EqIds::thr (b))->load();
            p.autoThr = apvts.getRawParameterValue (EqIds::autoThr (b))->load() > 0.5f;
        }
        return p;
    }

    void push()
    {
        const bool active = isOn (kActive);
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            const auto p = bandParams (b);
            engine.setBand (b, active && p.on, p.freq, p.gainDb, p.q, p.slope);
            engine.setDynamics (b, p.dynDb, p.thrDb, p.autoThr);
        }
        engine.setOutput (active ? value (EqIds::output) : 0.0f);
    }

    void prepareToPlay (double sr, int) override { engine.prepare (sr, juce::jmax (1, getMainBusNumOutputChannels())); push(); engine.snap(); engine.reset(); }

    void processAudio (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals nd; push();
        const int ch = juce::jmin (2, b.getNumChannels()), n = b.getNumSamples();
        const int mode = (int) value (EqIds::analyzer);
        inPeak.store (b.getMagnitude (0, n));
        if (mode == 1) feedAnalyzer (b, ch, n);
        engine.process (b.getArrayOfWritePointers(), ch, n);
        if (mode == 2) feedAnalyzer (b, ch, n);
        outPeak.store (b.getMagnitude (0, n));
    }

    /** UI side: take everything the audio thread wrote since last time. */
    int readAnalyzer (float* dest, int max)
    {
        int s1, n1, s2, n2; fifo.prepareToRead (juce::jmin (max, fifo.getNumReady()), s1, n1, s2, n2);
        if (n1 > 0) std::copy_n (fifoBuffer.data() + s1, n1, dest);
        if (n2 > 0) std::copy_n (fifoBuffer.data() + s2, n2, dest + n1);
        fifo.finishedRead (n1 + n2); return n1 + n2;
    }

    juce::AudioProcessorEditor* createEditor() override;
    EqEngine engine;
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f };

private:
    juce::AbstractFifo fifo { 1 << 15 };
    std::vector<float> fifoBuffer;

    void feedAnalyzer (const juce::AudioBuffer<float>& b, int ch, int n)
    {
        int s1, n1, s2, n2; fifo.prepareToWrite (n, s1, n1, s2, n2);
        auto put = [&] (int dst, int count, int srcOffset)
        {
            for (int i = 0; i < count; ++i)
            {
                float v = 0.0f; for (int c = 0; c < ch; ++c) v += b.getSample (c, srcOffset + i);
                fifoBuffer[(size_t) (dst + i)] = v / (float) juce::jmax (1, ch);
            }
        };
        if (n1 > 0) put (s1, n1, 0);
        if (n2 > 0) put (s2, n2, n1);
        fifo.finishedWrite (n1 + n2);
    }
};

//==============================================================================
/** The big picture: analyzer behind, each band's own curve in its colour, the sum on top, and a handle per band. */
class EqGraph : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit EqGraph (EqProcessor& p) : proc (p)
    {
        spectrum.fill (-120.0f); ring.fill (0.0f);
        setTooltip ("Drag a point: frequency and gain. Mouse wheel: width (or slope on the high/low pass). Double-click a point: on/off. Double-click empty space: new band there. Alt-click: gain back to 0. Cmd-drag a point up or down: make it dynamic (how far it moves while it sticks out).");
    }

    std::function<void (int)> onSelect;
    int selected = 3;
    float rangeDb = 12.0f;

    static constexpr float minHz = 20.0f, maxHz = 20000.0f;

    void tick()
    {
        // analyzer: newest 4096 samples, Hann window, magnitudes, quick up / slow down
        const int mode = (int) proc.apvts.getRawParameterValue (EqIds::analyzer)->load();
        std::array<float, 8192> fresh {}; const int got = proc.readAnalyzer (fresh.data(), (int) fresh.size());
        for (int i = 0; i < got; ++i) { ring[(size_t) ringPos] = fresh[(size_t) i]; ringPos = (ringPos + 1) % fftSize; }
        if (mode > 0)
        {
            std::array<float, fftSize * 2> buf {};
            for (int i = 0; i < fftSize; ++i) buf[(size_t) i] = ring[(size_t) ((ringPos + i) % fftSize)] * window[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            for (int i = 0; i < fftSize / 2; ++i)
            {
                const float db = juce::Decibels::gainToDecibels (buf[(size_t) i] * 4.0f / (float) fftSize, -120.0f);
                spectrum[(size_t) i] = db > spectrum[(size_t) i] ? db : spectrum[(size_t) i] - 1.2f;
            }
        }
        else spectrum.fill (-120.0f);
        sampleRate = proc.getSampleRate() > 0 ? proc.getSampleRate() : 48000.0;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace FatboardColours;
        auto r = getLocalBounds().toFloat(); FatboardLookAndFeel::drawInlay (g, r, 14.0f);
        plot = r.reduced (16.0f, 14.0f).withTrimmedLeft (22.0f).withTrimmedBottom (14.0f);
        const auto acc = FatboardLookAndFeel::accentOf (*this);

        // grid
        g.setFont (FatboardLookAndFeel::body (9.5f));
        for (float f : { 30.0f, 50.0f, 100.0f, 200.0f, 300.0f, 500.0f, 1000.0f, 2000.0f, 3000.0f, 5000.0f, 10000.0f, 20000.0f })
        {
            const float x = xOf (f); const bool major = f == 100.0f || f == 1000.0f || f == 10000.0f;
            g.setColour (major ? line.brighter (0.25f) : line); g.fillRect (x, plot.getY(), 1.0f, plot.getHeight());
            g.setColour (grey.withAlpha (0.75f));
            g.drawText (f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 20.0f, plot.getBottom() + 2.0f, 40.0f, 12.0f), juce::Justification::centred, false);
        }
        const float step = rangeDb >= 24.0f ? 6.0f : rangeDb >= 12.0f ? 3.0f : 2.0f;
        for (float d = -rangeDb; d <= rangeDb + 0.01f; d += step)
        {
            const float y = yOf (d); g.setColour (std::abs (d) < 0.01f ? line.brighter (0.5f) : line); g.fillRect (plot.getX(), y, plot.getWidth(), 1.0f);
            g.setColour (grey.withAlpha (0.75f)); g.drawText ((d > 0 ? "+" : "") + juce::String ((int) d), juce::Rectangle<float> (r.getX() + 6.0f, y - 6.0f, 26.0f, 12.0f), juce::Justification::centredRight, false);
        }

        // analyzer
        const int mode = (int) proc.apvts.getRawParameterValue (EqIds::analyzer)->load();
        if (mode > 0)
        {
            juce::Path a; bool started = false; const int cols = (int) plot.getWidth();
            for (int px = 0; px <= cols; px += 2)
            {
                const float f0 = hzOfX (plot.getX() + (float) px - 1.0f), f1 = hzOfX (plot.getX() + (float) px + 1.0f);
                const int b0 = juce::jlimit (1, fftSize / 2 - 1, (int) (f0 * fftSize / sampleRate)), b1 = juce::jlimit (b0, fftSize / 2 - 1, (int) (f1 * fftSize / sampleRate));
                float m = -120.0f; for (int k = b0; k <= b1; ++k) m = juce::jmax (m, spectrum[(size_t) k]);
                // +3 dB per octave around 1 kHz so music reads flat (like most analyzers)
                const float db = m + 3.0f * std::log2 (juce::jmax (20.0f, (f0 + f1) * 0.5f) / 1000.0f);
                const float y = plot.getBottom() - plot.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 84.0f) / 84.0f);
                const float x = plot.getX() + (float) px;
                if (! started) { a.startNewSubPath (x, plot.getBottom()); a.lineTo (x, y); started = true; } else a.lineTo (x, y);
            }
            a.lineTo (plot.getRight(), plot.getBottom()); a.closeSubPath();
            g.setColour (grey.withAlpha (0.13f)); g.fillPath (a);
            g.setColour (grey.withAlpha (0.28f)); g.strokePath (a, juce::PathStrokeType (1.0f));
        }

        // each band's own curve, then the sum
        juce::Graphics::ScopedSaveState save (g); g.reduceClipRegion (plot.toNearestInt());
        std::array<EqEngine::BandParams, EqEngine::numBands> bands; for (int b = 0; b < EqEngine::numBands; ++b) bands[(size_t) b] = proc.bandParams (b);
        const int cols = (int) plot.getWidth() / 2 + 1; std::vector<float> total ((size_t) cols, 0.0f);
        const float out = proc.apvts.getRawParameterValue (EqIds::output)->load();
        const bool running = proc.apvts.getRawParameterValue (FatboardProcessorBase::kActive)->load() > 0.5f;
        std::array<float, EqEngine::numBands> live {};      // where each dynamic band is right now - the curves breathe with the sound
        for (int b = 0; b < EqEngine::numBands; ++b)
            if (running && bands[(size_t) b].on && isDynamic (b, bands[(size_t) b])) live[(size_t) b] = proc.engine.getDynamicDb (b);
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            if (! bands[(size_t) b].on) continue;
            juce::Path p, fill; const float zero = yOf (0.0f);
            const auto curve = EqEngine::curveOf (b, bands[(size_t) b], sampleRate, live[(size_t) b]);     // designed once per band, not once per pixel
            for (int i = 0; i < cols; ++i)
            {
                const float x = plot.getX() + (float) i * 2.0f, d = (float) curve.db (hzOfX (x));
                total[(size_t) i] += d; const float y = yOf (juce::jmax (d, -rangeDb * 1.5f));
                if (i == 0) { p.startNewSubPath (x, y); fill.startNewSubPath (x, zero); fill.lineTo (x, y); } else { p.lineTo (x, y); fill.lineTo (x, y); }
            }
            fill.lineTo (plot.getRight(), zero); fill.closeSubPath();
            const auto c = EqIds::colour (b);
            g.setColour (c.withAlpha (b == selected ? 0.22f : 0.10f)); g.fillPath (fill);
            g.setColour (c.withAlpha (b == selected ? 0.9f : 0.5f)); g.strokePath (p, juce::PathStrokeType (b == selected ? 1.6f : 1.1f));
        }
        juce::Path sum;
        for (int i = 0; i < cols; ++i) { const float x = plot.getX() + (float) i * 2.0f, y = yOf (juce::jmax (total[(size_t) i] + out, -rangeDb * 1.5f)); if (i == 0) sum.startNewSubPath (x, y); else sum.lineTo (x, y); }
        FatboardLookAndFeel::glowStroke (g, sum, running ? acc : dim, 2.4f, 0.8f);

        // a dynamic band shows its reach: a stem from the point to where it can go, and a small bead where it is right now
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            const auto& bp = bands[(size_t) b]; if (! isDynamic (b, bp)) continue;
            const auto pos = handlePos (b, bp); const auto c = EqIds::colour (b); const float k = b == 1 || b == 6 ? 0.5f : 1.0f;
            auto yAt = [&] (float d) { return juce::jlimit (plot.getY() + 3.0f, plot.getBottom() - 3.0f, yOf (juce::jlimit (-rangeDb, rangeDb, ((float) bp.gainDb + d) * k))); };
            const float yEnd = yAt ((float) bp.dynDb), yNow = yAt (live[(size_t) b]);
            g.setColour (c.withAlpha (bp.on ? 0.75f : 0.35f));
            g.fillRect (juce::Rectangle<float> (pos.x - 1.0f, juce::jmin (pos.y, yEnd), 2.0f, std::abs (yEnd - pos.y)));
            g.fillRoundedRectangle (juce::Rectangle<float> (14.0f, 3.0f).withCentre ({ pos.x, yEnd }), 1.5f);
            if (bp.on && running) { g.setColour (c.brighter (0.6f)); g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ pos.x, yNow })); }
        }

        // handles
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            const auto pos = handlePos (b, bands[(size_t) b]); const bool on = bands[(size_t) b].on; const auto c = EqIds::colour (b);
            const float rad = b == selected ? 9.0f : 7.0f;
            if (b == selected) { g.setColour (c.withAlpha (0.25f)); g.fillEllipse (juce::Rectangle<float> (rad * 3.2f, rad * 3.2f).withCentre (pos)); }
            g.setColour (on ? c : panel.brighter (0.15f)); g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (pos));
            g.setColour (on ? c.brighter (0.5f) : c.withAlpha (0.8f)); g.drawEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (pos), 1.5f);
            g.setColour (on ? black : c); g.setFont (FatboardLookAndFeel::displayBold (10.0f));
            g.drawText (juce::String (b + 1), juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (pos), juce::Justification::centred, false);
        }

        // range switch in the corner
        g.setColour (grey); g.setFont (FatboardLookAndFeel::displayBold (9.0f));
        g.drawText (juce::String::fromUTF8 ("\xc2\xb1") + juce::String ((int) rangeDb) + " DB", rangeArea(), juce::Justification::centredRight, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (rangeArea().contains (e.position)) { rangeDb = rangeDb >= 24.0f ? 6.0f : rangeDb * 2.0f; repaint(); return; }
        dragging = hit (e.position);
        if (dragging < 0) return;
        select (dragging);
        if (e.mods.isAltDown() && EqIds::hasGain (dragging)) { setValue (EqIds::gain (dragging), 0.0f); dragging = -1; return; }
        if (e.mods.isPopupMenu()) { showMenu (dragging); dragging = -1; return; }
        begin (dragging);
        if (proc.apvts.getRawParameterValue (EqIds::on (dragging))->load() < 0.5f) setValue (EqIds::on (dragging), 1.0f);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging < 0) return;
        if (e.mods.isCommandDown() && EqIds::hasGain (dragging))
        {   // Cmd-drag: the point stays, you pull out how far the band moves while it sticks out
            auto* gp = proc.apvts.getParameter (EqIds::gain (dragging)); auto* dp = proc.apvts.getParameter (EqIds::dyn (dragging));
            const float k = dragging == 1 || dragging == 6 ? 0.5f : 1.0f, gain = gp->convertFrom0to1 (gp->getValue());
            const float want = dbOfY (juce::jlimit (plot.getY(), plot.getBottom(), e.position.y)) / k - gain;
            dp->setValueNotifyingHost (dp->convertTo0to1 (juce::jlimit (-18.0f, 18.0f, std::abs (want) < 0.4f ? 0.0f : want)));
            return;
        }
        const float fine = e.mods.isShiftDown() ? 0.15f : 1.0f;
        auto* fp = proc.apvts.getParameter (EqIds::freq (dragging));
        const float hzNow = hzOfX (juce::jlimit (plot.getX(), plot.getRight(), e.position.x));
        const float oldHz = fp->convertFrom0to1 (fp->getValue());
        const float hzSet = fine < 1.0f ? oldHz * std::pow (hzNow / oldHz, fine) : hzNow;
        fp->setValueNotifyingHost (fp->convertTo0to1 (juce::jlimit (10.0f, 20000.0f, hzSet)));
        if (EqIds::hasGain (dragging))
        {
            auto* gp = proc.apvts.getParameter (EqIds::gain (dragging));
            const float dbNow = dbOfY (juce::jlimit (plot.getY(), plot.getBottom(), e.position.y)), oldDb = gp->convertFrom0to1 (gp->getValue());
            gp->setValueNotifyingHost (gp->convertTo0to1 (juce::jlimit (-24.0f, 24.0f, fine < 1.0f ? oldDb + (dbNow - oldDb) * fine : dbNow)));
        }
    }
    void mouseUp (const juce::MouseEvent&) override { if (dragging >= 0) end (dragging); dragging = -1; }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        const int b = hit (e.position);
        if (b >= 0) { const bool on = proc.apvts.getRawParameterValue (EqIds::on (b))->load() > 0.5f; setValue (EqIds::on (b), on ? 0.0f : 1.0f); return; }
        if (! plot.contains (e.position)) return;
        // a free bell (3-6), the one whose home is closest to where you clicked
        const float hzAt = hzOfX (e.position.x); int best = -1; float bestDist = 1e9f;
        for (int k = 2; k <= 5; ++k)
            if (proc.apvts.getRawParameterValue (EqIds::on (k))->load() < 0.5f)
            { const float d = std::abs (std::log (EqIds::defaultFreq[k] / hzAt)); if (d < bestDist) { bestDist = d; best = k; } }
        if (best < 0) return;
        setValue (EqIds::freq (best), hzAt); setValue (EqIds::gain (best), juce::jlimit (-24.0f, 24.0f, dbOfY (e.position.y))); setValue (EqIds::on (best), 1.0f); select (best);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        int b = hit (e.position); if (b < 0) b = selected;
        if (EqIds::hasGain (b))
        {
            auto* qp = proc.apvts.getParameter (EqIds::q (b)); const float q = qp->convertFrom0to1 (qp->getValue());
            qp->beginChangeGesture(); qp->setValueNotifyingHost (qp->convertTo0to1 (juce::jlimit (0.1f, 20.0f, q * std::pow (1.25f, w.deltaY * 4.0f)))); qp->endChangeGesture();
        }
        else
        {
            auto* sp = proc.apvts.getParameter (EqIds::slope (b)); const int s = (int) sp->convertFrom0to1 (sp->getValue());
            const int ns = juce::jlimit (0, EqEngine::numSlopes - 1, s + (w.deltaY > 0 ? 1 : -1));
            sp->beginChangeGesture(); sp->setValueNotifyingHost (sp->convertTo0to1 ((float) ns)); sp->endChangeGesture();
        }
        select (b);
    }

    void select (int b) { if (b != selected) { selected = b; if (onSelect) onSelect (b); repaint(); } }

private:
    static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
    EqProcessor& proc;
    juce::dsp::FFT fft { fftOrder };
    std::array<float, fftSize> window = [] { std::array<float, fftSize> w {}; for (int i = 0; i < fftSize; ++i) w[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) (fftSize - 1)); return w; }();
    std::array<float, fftSize> ring {}; int ringPos = 0;
    std::array<float, fftSize / 2> spectrum {};
    double sampleRate = 48000.0;
    juce::Rectangle<float> plot;
    int dragging = -1;

    juce::Rectangle<float> rangeArea() const { return juce::Rectangle<float> (plot.getRight() - 60.0f, plot.getY() + 2.0f, 58.0f, 14.0f); }
    float xOf (float hz) const { return plot.getX() + plot.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz); }
    float hzOfX (float x) const { return minHz * std::pow (maxHz / minHz, (x - plot.getX()) / juce::jmax (1.0f, plot.getWidth())); }
    float yOf (float d) const { return plot.getCentreY() - plot.getHeight() * 0.5f * d / rangeDb; }
    float dbOfY (float y) const { return (plot.getCentreY() - y) / (plot.getHeight() * 0.5f) * rangeDb; }

    juce::Point<float> handlePos (int b, const EqEngine::BandParams& p) const
    {
        const float x = xOf ((float) juce::jlimit ((double) minHz, (double) maxHz, p.freq));
        const float d = EqIds::hasGain (b) ? (float) p.gainDb * (b == 1 || b == 6 ? 0.5f : 1.0f) : 0.0f;    // shelves: the point sits at the half-way gain, where the curve turns
        return { x, juce::jlimit (plot.getY() + 6.0f, plot.getBottom() - 6.0f, yOf (juce::jlimit (-rangeDb, rangeDb, d))) };
    }
    int hit (juce::Point<float> pt) const
    {
        int best = -1; float bestD = 14.0f;
        for (int b = 0; b < EqEngine::numBands; ++b) { const float d = handlePos (b, proc.bandParams (b)).getDistanceFrom (pt); if (d < bestD) { bestD = d; best = b; } }
        return best;
    }
    void setValue (const juce::String& id, float v)
    {
        if (auto* p = proc.apvts.getParameter (id)) { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (v)); p->endChangeGesture(); }
    }
    void begin (int b)
    {
        for (auto id : { EqIds::freq (b), EqIds::gain (b), EqIds::dyn (b) }) if (auto* p = proc.apvts.getParameter (id)) p->beginChangeGesture();
    }
    void end (int b)
    {
        for (auto id : { EqIds::freq (b), EqIds::gain (b), EqIds::dyn (b) }) if (auto* p = proc.apvts.getParameter (id)) p->endChangeGesture();
    }
    static bool isDynamic (int b, const EqEngine::BandParams& p) { return EqIds::hasGain (b) && std::abs (p.dynDb) > 0.05; }
    void showMenu (int b)
    {
        juce::PopupMenu m; m.setLookAndFeel (&getLookAndFeel());
        const bool on = proc.apvts.getRawParameterValue (EqIds::on (b))->load() > 0.5f;
        m.addSectionHeader (juce::String (b + 1) + "  " + EqIds::bandName[b]);
        m.addItem (1, on ? "Switch off" : "Switch on");
        if (EqIds::hasGain (b)) m.addItem (2, "Gain to 0 dB");
        if (isDynamic (b, proc.bandParams (b))) m.addItem (4, "Dynamic off");
        m.addItem (3, "Back to default");
        juce::Component::SafePointer<EqGraph> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, b, on] (int r)
        {
            if (safe == nullptr) return;
            if (r == 1) safe->setValue (EqIds::on (b), on ? 0.0f : 1.0f);
            if (r == 2) safe->setValue (EqIds::gain (b), 0.0f);
            if (r == 4) safe->setValue (EqIds::dyn (b), 0.0f);
            if (r == 3) for (auto id : { EqIds::freq (b), EqIds::gain (b), EqIds::q (b), EqIds::slope (b), EqIds::dyn (b), EqIds::thr (b), EqIds::autoThr (b) })
                if (auto* p = safe->proc.apvts.getParameter (id)) { p->beginChangeGesture(); p->setValueNotifyingHost (p->getDefaultValue()); p->endChangeGesture(); }
        });
    }
};

//==============================================================================
/** One button per band: the filter shape as a little drawing, lit in the band's colour when on. Click = on/off and select. */
class BandButton : public juce::Button
{
public:
    BandButton (EqProcessor& p, int bandIndex) : juce::Button (juce::String (bandIndex + 1)), proc (p), band (bandIndex) { setTooltip ("Band " + juce::String (bandIndex + 1) + ": " + EqIds::bandName[bandIndex] + ". Click: on/off."); }
    bool selected = false;
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        using namespace FatboardColours;
        const bool on = proc.apvts.getRawParameterValue (EqIds::on (band))->load() > 0.5f; const auto c = EqIds::colour (band);
        auto r = getLocalBounds().toFloat().reduced (2.0f); FatboardLookAndFeel::drawInlay (g, r, 8.0f);
        if (selected) { g.setColour (c.withAlpha (0.9f)); g.drawRoundedRectangle (r.reduced (1.0f), 7.0f, 1.6f); }
        auto ic = r.reduced (10.0f, 9.0f).withTrimmedBottom (2.0f); juce::Path p; const float l = ic.getX(), rr = ic.getRight(), t = ic.getY(), bt = ic.getBottom(), m = ic.getCentreY();
        switch (EqEngine::typeOf (band))
        {
            case EqEngine::highPass:  p.startNewSubPath (l, bt); p.quadraticTo (l + ic.getWidth() * 0.35f, m - 2.0f, l + ic.getWidth() * 0.55f, m - 3.0f); p.lineTo (rr, m - 3.0f); break;
            case EqEngine::lowPass:   p.startNewSubPath (l, m - 3.0f); p.lineTo (l + ic.getWidth() * 0.45f, m - 3.0f); p.quadraticTo (l + ic.getWidth() * 0.65f, m - 2.0f, rr, bt); break;
            case EqEngine::lowShelf:  p.startNewSubPath (l, t + 2.0f); p.lineTo (l + ic.getWidth() * 0.3f, t + 2.0f); p.cubicTo (l + ic.getWidth() * 0.5f, t + 2.0f, l + ic.getWidth() * 0.5f, m + 3.0f, l + ic.getWidth() * 0.7f, m + 3.0f); p.lineTo (rr, m + 3.0f); break;
            case EqEngine::highShelf: p.startNewSubPath (l, m + 3.0f); p.lineTo (l + ic.getWidth() * 0.3f, m + 3.0f); p.cubicTo (l + ic.getWidth() * 0.5f, m + 3.0f, l + ic.getWidth() * 0.5f, t + 2.0f, l + ic.getWidth() * 0.7f, t + 2.0f); p.lineTo (rr, t + 2.0f); break;
            case EqEngine::bell:      p.startNewSubPath (l, m + 3.0f); p.lineTo (l + ic.getWidth() * 0.25f, m + 3.0f); p.quadraticTo (ic.getCentreX(), t - 6.0f, l + ic.getWidth() * 0.75f, m + 3.0f); p.lineTo (rr, m + 3.0f); break;
        }
        if (on) FatboardLookAndFeel::glowStroke (g, p, c, 1.8f, 0.6f); else { g.setColour (dim.withAlpha (over ? 1.0f : 0.8f)); g.strokePath (p, juce::PathStrokeType (1.6f)); }
        g.setColour (on ? bone : grey); g.setFont (FatboardLookAndFeel::displayBold (9.0f));
        g.drawText (juce::String (band + 1), r.removeFromBottom (13.0f), juce::Justification::centred, false);
    }
private:
    EqProcessor& proc; int band;
};

//==============================================================================
class EqEditor : public FatboardEditorBase
{
public:
    explicit EqEditor (EqProcessor& p)
        : FatboardEditorBase (p, FatboardColours::ice, "EQ", "SHAPE IT.", "SEE IT.", "Drag the points. Wheel = width. Double-click empty space for a new band. Dynamic: the band only moves while its range sticks out."),
          proc (p), graph (p), output (addKnob (EqIds::output, "Output")), analyzer (addPills (EqIds::analyzer, "Analyzer"))
    {
        addAndMakeVisible (graph); addAndMakeVisible (bars);
        for (int b = 0; b < EqEngine::numBands; ++b)
        {
            auto* bb = bandButtons.add (new BandButton (p, b));
            bb->onClick = [this, b]
            {
                auto* op = proc.apvts.getParameter (EqIds::on (b));
                if (graph.selected == b || op->getValue() < 0.5f) { op->beginChangeGesture(); op->setValueNotifyingHost (op->getValue() > 0.5f ? 0.0f : 1.0f); op->endChangeGesture(); }
                graph.select (b);
            };
            addAndMakeVisible (bb);
        }
        for (auto* k : { &freqKnob, &gainKnob, &qKnob, &dynKnob, &thrKnob }) addAndMakeVisible (k);
        dynKnob.slider.setTooltip ("Dynamic: how far this band moves while its range sticks out. -6 dB: up to 6 dB lower in those moments, untouched otherwise. 0 = a plain band. Also: Cmd-drag the point.");
        thrKnob.slider.setTooltip ("Threshold: from which level of this band it starts to move. With AUTO there is nothing to set.");
        autoButton.setClickingTogglesState (true);
        autoButton.setTooltip ("Auto threshold: the band compares its share of the sound with its usual share. Works at any level, leaves steady sound alone. Off: you set the level yourself.");
        addAndMakeVisible (autoButton);
        graph.onSelect = [this] (int b) { attachBand (b); };
        attachBand (graph.selected);

        setPresets ({
            { "Vocal: Clean & Present", { { "b1_on", 1 }, { "b1_freq", 90.0f }, { "b1_slope", 3 }, { "b3_on", 1 }, { "b3_freq", 280.0f }, { "b3_gain", -3.0f }, { "b3_q", 1.2f },
                                          { "b5_on", 1 }, { "b5_freq", 3500.0f }, { "b5_gain", 2.0f }, { "b5_q", 0.9f }, { "b7_on", 1 }, { "b7_freq", 11000.0f }, { "b7_gain", 3.0f } } },
            { "Vocal: Less Boxy", { { "b1_on", 1 }, { "b1_freq", 80.0f }, { "b1_slope", 3 }, { "b4_on", 1 }, { "b4_freq", 500.0f }, { "b4_gain", -4.0f }, { "b4_q", 1.6f } } },
            { "Vocal: Air", { { "b7_on", 1 }, { "b7_freq", 12000.0f }, { "b7_gain", 4.0f }, { "b7_q", 0.6f } } },
            { "Vocal: Tame Harsh (dynamic)", { { "b1_on", 1 }, { "b1_freq", 90.0f }, { "b1_slope", 3 }, { "b5_on", 1 }, { "b5_freq", 3200.0f }, { "b5_gain", 0.0f }, { "b5_q", 1.4f }, { "b5_dyn", -6.0f }, { "b5_auto", 1 } } },
            { "Vocal: De-Mud (dynamic)", { { "b1_on", 1 }, { "b1_freq", 90.0f }, { "b1_slope", 3 }, { "b3_on", 1 }, { "b3_freq", 260.0f }, { "b3_gain", 0.0f }, { "b3_q", 1.2f }, { "b3_dyn", -5.0f }, { "b3_auto", 1 } } },
            { "Vocal: Soft & Round (dynamic)", { { "b1_on", 1 }, { "b1_freq", 80.0f }, { "b1_slope", 3 }, { "b3_on", 1 }, { "b3_freq", 220.0f }, { "b3_gain", 1.5f }, { "b3_q", 0.9f },
                                                 { "b5_on", 1 }, { "b5_freq", 3200.0f }, { "b5_gain", 0.0f }, { "b5_q", 1.2f }, { "b5_dyn", -5.0f }, { "b5_auto", 1 },
                                                 { "b7_on", 1 }, { "b7_freq", 8000.0f }, { "b7_gain", 0.0f }, { "b7_q", 0.71f }, { "b7_dyn", -3.0f }, { "b7_auto", 1 } } },
            { "Beat: Room For The Vocal", { { "b5_on", 1 }, { "b5_freq", 2500.0f }, { "b5_gain", -2.5f }, { "b5_q", 0.8f } } },
            { "808: Clean The Mud", { { "b1_on", 1 }, { "b1_freq", 28.0f }, { "b1_slope", 3 }, { "b3_on", 1 }, { "b3_freq", 250.0f }, { "b3_gain", -3.5f }, { "b3_q", 1.0f } } },
            { "Telephone", { { "b1_on", 1 }, { "b1_freq", 450.0f }, { "b1_slope", 3 }, { "b8_on", 1 }, { "b8_freq", 3200.0f }, { "b8_slope", 3 }, { "b5_on", 1 }, { "b5_freq", 1500.0f }, { "b5_gain", 6.0f }, { "b5_q", 1.0f } } },
            { "Low Cut Only", { { "b1_on", 1 }, { "b1_freq", 80.0f }, { "b1_slope", 3 } } } });
        start (1000, 820);
    }

private:
    void attachBand (int b)
    {
        freqAtt.reset(); gainAtt.reset(); qAtt.reset(); dynAtt.reset(); thrAtt.reset(); autoAtt.reset(); slopePills.reset();
        freqAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, EqIds::freq (b), freqKnob.slider);
        qAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, EqIds::q (b), qKnob.slider);
        const bool dynamic = EqIds::hasGain (b);
        dynKnob.setVisible (dynamic); thrKnob.setVisible (dynamic); autoButton.setVisible (dynamic);
        if (dynamic)
        {
            gainAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, EqIds::gain (b), gainKnob.slider); gainKnob.setVisible (true);
            dynAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, EqIds::dyn (b), dynKnob.slider);
            thrAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, EqIds::thr (b), thrKnob.slider);
            autoAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, EqIds::autoThr (b), autoButton);
            dynKnob.slider.setDoubleClickReturnValue (true, 0.0); thrKnob.slider.setDoubleClickReturnValue (true, -30.0);
        }
        else
        {
            gainKnob.setVisible (false);
            slopePills = std::make_unique<PillGroup> (*proc.apvts.getParameter (EqIds::slope (b)), "Slope per octave"); addAndMakeVisible (*slopePills);
        }
        for (auto* k : { &freqKnob, &gainKnob, &qKnob })
            if (auto* prm = proc.apvts.getParameter (k == &freqKnob ? EqIds::freq (b) : k == &gainKnob ? (EqIds::hasGain (b) ? EqIds::gain (b) : EqIds::freq (b)) : EqIds::q (b)))
                k->slider.setDoubleClickReturnValue (true, (double) prm->convertFrom0to1 (prm->getDefaultValue()));
        for (int i = 0; i < bandButtons.size(); ++i) { bandButtons[i]->selected = i == b; bandButtons[i]->repaint(); }
        relayout();
    }

    void layout (juce::Rectangle<int> r) override
    {
        auto graphArea = r.removeFromTop (r.getHeight() - 200);
        bars.setBounds (graphArea.removeFromRight (64)); graphArea.removeFromRight (10); graph.setBounds (graphArea);
        r.removeFromTop (8);
        auto row = r.removeFromTop (46); const int bw = row.getWidth() / EqEngine::numBands;
        for (auto* b : bandButtons) b->setBounds (row.removeFromLeft (bw).reduced (3, 0));
        r.removeFromTop (6);
        auto controls = r;
        const int kw = controls.getHeight();
        auto right = controls.removeFromRight (kw + 16 + 190);
        output.setBounds (right.removeFromRight (kw).withSizeKeepingCentre (kw, kw)); right.removeFromRight (16);
        analyzer.setBounds (right.withSizeKeepingCentre (right.getWidth(), 62).translated (0, -10));
        auto knobs = controls; knobs.removeFromRight (8);
        if (gainKnob.isVisible())
        {   // a shelf or bell: five knobs side by side - where, how much, how wide | how far it moves, from when
            const int cw = knobs.getWidth() / 5;
            for (auto* k : { &freqKnob, &gainKnob, &qKnob, &dynKnob, &thrKnob }) k->setBounds (knobs.removeFromLeft (cw).reduced (1, 0));
            autoButton.setBounds (thrKnob.getRight() - 50, thrKnob.getY(), 50, 22);
        }
        else
        {
            freqKnob.setBounds (knobs.removeFromLeft (kw + 20).withSizeKeepingCentre (kw, kw));
            qKnob.setBounds (knobs.removeFromLeft (kw + 20).withSizeKeepingCentre (kw, kw));
            if (slopePills != nullptr) slopePills->setBounds (knobs.reduced (6, 0).withTrimmedTop (kw / 2 - 30).withHeight (62));
        }
    }

    void tick() override
    {
        graph.tick();
        bars.set (proc.inPeak.load(), proc.outPeak.load());
        const int b = graph.selected; const auto p = proc.bandParams (b);
        freqKnob.setLabel ("Freq  " + proc.apvts.getParameter (EqIds::freq (b))->getCurrentValueAsText());
        if (EqIds::hasGain (b)) gainKnob.setLabel ("Gain  " + proc.apvts.getParameter (EqIds::gain (b))->getCurrentValueAsText());
        qKnob.setLabel (juce::String (EqIds::hasGain (b) ? "Q  " : "Resonance  ") + juce::String (p.q, 2));
        const bool dynamic = EqIds::hasGain (b) && std::abs (p.dynDb) > 0.05; const float liveDyn = dynamic && p.on ? proc.engine.getDynamicDb (b) : 0.0f;
        if (EqIds::hasGain (b))
        {
            dynKnob.setLabel ("Dynamic  " + proc.apvts.getParameter (EqIds::dyn (b))->getCurrentValueAsText());
            thrKnob.setLabel (p.autoThr ? juce::String ("Threshold  auto") : "Thresh  " + proc.apvts.getParameter (EqIds::thr (b))->getCurrentValueAsText());
            // the threshold only matters once the band is dynamic, and its knob only when you set it by hand
            thrKnob.slider.setEnabled (! p.autoThr); thrKnob.setAlpha (dynamic && ! p.autoThr ? 1.0f : 0.45f); autoButton.setAlpha (dynamic ? 1.0f : 0.55f);
        }
        for (auto* bb : bandButtons) bb->repaint();
        if (! active()) { setStatus ("Bypassed."); return; }
        juce::String s; s << "Band " << (b + 1) << ": " << EqIds::bandName[b] << (p.on ? "" : " (off)") << "  " << juce::String::fromUTF8 ("\xc2\xb7") << "  " << hzText ((float) p.freq);
        if (EqIds::hasGain (b)) s << "  " << (p.gainDb > 0.05 ? "+" : "") << juce::String (p.gainDb, 1) << " dB  Q " << juce::String (p.q, 2);
        if (dynamic)
        {
            s << "\nDynamic: now " << (liveDyn > 0.05f ? "+" : "") << juce::String (liveDyn, 1) << " dB of " << (p.dynDb > 0 ? "+" : "") << juce::String (p.dynDb, 1);
            if (! p.autoThr) { const float lv = proc.engine.getDetectorDb (b); s << "  " << juce::String::fromUTF8 ("\xc2\xb7") << "  band level " << (lv < -90.0f ? juce::String ("-") : juce::String (lv, 0) + " dB"); }
        }
        else s << "  " << EqEngine::slopeDb[juce::jlimit (0, 5, p.slope)] << " dB/oct";
        setStatus (s);
    }
    static juce::String hzText (float v) { return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }

    EqProcessor& proc; EqGraph graph; BigKnob& output; PillGroup& analyzer; LevelBars bars;
    juce::OwnedArray<BandButton> bandButtons;
    BigKnob freqKnob { "Freq" }, gainKnob { "Gain" }, qKnob { "Q" }, dynKnob { "Dynamic" }, thrKnob { "Threshold" };
    juce::TextButton autoButton { "AUTO" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> freqAtt, gainAtt, qAtt, dynAtt, thrAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAtt;
    std::unique_ptr<PillGroup> slopePills;
};

juce::AudioProcessorEditor* EqProcessor::createEditor() { return new EqEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new EqProcessor(); }

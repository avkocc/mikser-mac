#include "SogProcessor.h"
#include "SogEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto pct = juce::AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; });
    auto knob = [&] (const char* id, const char* name, float def)
    { layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f), def, pct)); };
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { SogProcessor::kType, 1 }, "Type",
        juce::StringArray { "Reverb", "Echo", "Stutter", "Spin", "Freeze" }, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { SogProcessor::kDir, 1 }, "Direction",
        juce::StringArray { "Before", "After" }, 0));
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { SogProcessor::kLength, 1 }, "Length",
        juce::StringArray { "1/8", "1/4", "1/2", "1", "2", "4" }, 3));
    knob (SogProcessor::kSize, "Size", 0.5f);
    knob (SogProcessor::kTone, "Tone", 0.5f);
    knob (SogProcessor::kWidth, "Width", 0.6f);
    knob (SogProcessor::kTremolo, "Tremolo", 0.6f);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { SogProcessor::kTremDiv, 1 }, "Rate",
        juce::StringArray { "Off", "1/8", "1/16", "1/32" }, 0));
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { SogProcessor::kLowCut, 1 }, "Low Cut", true));
    knob (SogProcessor::kDrive, "Drive", 0.0f);
    knob (SogProcessor::kLevel, "Level", 0.7f);
    knob (SogProcessor::kSweep, "Sweep", 0.0f);
    knob (SogProcessor::kRise, "Rise", 0.0f);
    knob (SogProcessor::kSoft, "Soft", 0.6f);
    layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { SogProcessor::kAuto, 1 }, "Auto", false));
    layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { SogProcessor::kNudge, 1 }, "Nudge", juce::NormalisableRange<float> (-60.0f, 60.0f, 0.5f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v > 0.2f ? "+" : "") + juce::String (juce::roundToInt (v)) + " ms"; })));
    return layout;
}

SogProcessor::SogProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Sog", makeLayout())
{
    startTimerHz (12);
}

bool SogProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void SogProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    pre.setSize (2, juce::jmax (16, (int) (preRollMs * 0.001 * sr))); pre.clear(); prePos = 0;
    if (capture.getNumSamples() != (int) (maxCaptureSec * sr)) { capture.setSize (2, (int) (maxCaptureSec * sr)); capture.clear(); hasCapture = false; capturedSamples.store (0); if (state.load() == State::Ready) state.store (State::Empty); }
    installPending();
    lastKey.clear();
}

SogParams SogProcessor::currentParams() const
{
    static const float bars[6] = { 0.125f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };
    SogParams p;
    p.bpm = bpm.load();
    p.bars = bars[juce::jlimit (0, 5, (int) apvts.getRawParameterValue (kLength)->load())];
    p.size = apvts.getRawParameterValue (kSize)->load();   p.tone = apvts.getRawParameterValue (kTone)->load();
    p.width = apvts.getRawParameterValue (kWidth)->load(); p.tremolo = apvts.getRawParameterValue (kTremolo)->load();
    p.tremDiv = (int) apvts.getRawParameterValue (kTremDiv)->load();
    p.lowCut = apvts.getRawParameterValue (kLowCut)->load() > 0.5f;
    p.level = apvts.getRawParameterValue (kLevel)->load();
    p.type = (int) apvts.getRawParameterValue (kType)->load();
    p.dir = (int) apvts.getRawParameterValue (kDir)->load();
    p.drive = apvts.getRawParameterValue (kDrive)->load();
    p.sweep = apvts.getRawParameterValue (kSweep)->load(); p.rise = apvts.getRawParameterValue (kRise)->load(); p.soft = apvts.getRawParameterValue (kSoft)->load();
    return p;
}

// message thread: (re)render whenever there is a new capture or a setting / the tempo changed
void SogProcessor::timerCallback()
{
    if (state.load() != State::Ready) return;
    const int n = capturedSamples.load();
    if (n < 64) return;
    const auto p = currentParams();
    const juce::String key = juce::String (n) + "|" + juce::String (p.bpm, 2) + "|" + juce::String (p.bars) + "|" + juce::String (p.size, 3) + "|" + juce::String (p.tone, 3) + "|"
                           + juce::String (p.width, 3) + "|" + juce::String (p.tremolo, 3) + "|" + juce::String (p.tremDiv) + "|" + juce::String ((int) p.lowCut) + "|" + juce::String (p.level, 3)
                           + "|" + juce::String (p.type) + "|" + juce::String (p.dir) + "|" + juce::String (p.drive, 3) + "|" + juce::String (p.sweep, 3) + "|" + juce::String (p.rise, 3) + "|" + juce::String (p.soft, 3) + "|" + juce::String (wordStart.load());
    if (key == lastKey && ! captureFresh.load()) return;
    captureFresh.store (false); lastKey = key;

    const int ws = juce::jlimit (0, juce::jmax (0, n - 64), wordStart.load());
    juce::AudioBuffer<float> src (capture.getArrayOfWritePointers(), 2, ws, n - ws);      // from where the word begins; the audio thread does not write while Ready
    auto out = std::make_shared<juce::AudioBuffer<float>> (SogRenderer::render (src, sr, p));
    {
        const juce::SpinLock::ScopedLockType l (swellLock);
        if (swell != nullptr) retired.push_back (swell);
        if (retired.size() > 6) retired.erase (retired.begin());
        swell = out;
    }
    clipAfter.store (p.dir == SogRenderer::After); clipReplaces.store (SogRenderer::replacesWord (p));
    swellChanged.store (true);
    renderCount.fetch_add (1);
}

juce::AudioBuffer<float> SogProcessor::getSwell() const
{
    std::shared_ptr<const juce::AudioBuffer<float>> s;
    { const juce::SpinLock::ScopedLockType l (swellLock); s = swell; }
    juce::AudioBuffer<float> copy; if (s != nullptr) copy.makeCopyOf (*s);
    return copy;
}

juce::File SogProcessor::writeWav()
{
    if (! license.isLicensed()) return {};          // demo: capture and preview work, the file needs a login
    const auto buf = getSwell();
    if (buf.getNumSamples() < 64) return {};
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Mikser Sog");
    dir.createDirectory();
    static const char* len[6] = { "eighth bar", "quarter bar", "half bar", "1 bar", "2 bars", "4 bars" };
    static const char* kind[5] = { "reverb", "echo", "stutter", "spin", "freeze" };
    const juce::String what = juce::String (kind[juce::jlimit (0, 4, (int) apvts.getRawParameterValue (kType)->load())]) + (clipAfter.load() ? " after " : " before ");
    const auto file = dir.getChildFile ("Sog " + what + juce::String (juce::roundToInt (bpm.load())) + " bpm " + len[juce::jlimit (0, 5, (int) apvts.getRawParameterValue (kLength)->load())]
                                         + " " + juce::String (++wavCounter) + ".wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    if (auto stream = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
        if (auto* writer = wav.createWriterFor (stream.get(), sr, 2, 24, {}, 0))
        {
            stream.release();
            std::unique_ptr<juce::AudioFormatWriter> w (writer);
            w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
            w.reset();
            return file;
        }
    return {};
}

void SogProcessor::processMain (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nCh = juce::jmin (2, buffer.getNumChannels());
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch) buffer.clear (ch, 0, n);
    bool playing = false; double blockPpq = 0.0; bool ppqKnown = false;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition())
    {
        if (auto b = pos->getBpm()) if (*b > 20.0) bpm.store (*b);
        playing = pos->getIsPlaying(); if (auto q = pos->getPpqPosition()) { blockPpq = *q; ppqKnown = true; }
    }
    const double samplesPerBeat = sr * 60.0 / juce::jlimit (20.0, 400.0, bpm.load());

    // ---- capture: wait for the sound, then take it from a few ms before its start ----
    const State st = state.load();
    float peak = 0.0f;
    const int preLen = pre.getNumSamples(), capMax = capture.getNumSamples();
    for (int i = 0; i < n; ++i)
    {
        const float l = buffer.getSample (0, i), r = nCh > 1 ? buffer.getSample (1, i) : l;
        const float a = juce::jmax (std::abs (l), std::abs (r)); peak = juce::jmax (peak, a);
        if (st == State::Armed && state.load() == State::Armed)
        {
            if (a > startThreshold)
            {
                // the pre-roll becomes the start of the capture
                for (int k = 0; k < preLen; ++k) { const int rp = (prePos + k) % preLen; capture.setSample (0, k, pre.getSample (0, rp)); capture.setSample (1, k, pre.getSample (1, rp)); }
                capLen = preLen; quietRun = 0;
                // soft starts (S, H, M, a breath) cross the threshold late: walk back to the last quiet moment, that is where the word begins
                int onset = 0; const int quietNeed = juce::jmax (8, (int) (0.002 * sr)); int run = 0;
                for (int k = preLen - 1; k >= 0; --k)
                {
                    const float v = juce::jmax (std::abs (capture.getSample (0, k)), std::abs (capture.getSample (1, k)));
                    run = v < startThreshold * onsetFloor ? run + 1 : 0;
                    if (run >= quietNeed) { onset = k + quietNeed; break; }
                }
                const int ws = juce::jmax (0, onset - (int) (leadInMs * 0.001 * sr));
                wordStart.store (ws);
                // where that is in the song: this sample is `i` into the block, the word began (preLen - ws) samples earlier
                if (playing && ppqKnown) { wordPpq.store (blockPpq + ((double) i - (double) (preLen - ws)) / samplesPerBeat); hasPos.store (true); }
                else hasPos.store (false);
                state.store (State::Recording);
            }
        }
        if (state.load() == State::Recording)
        {
            if (capLen < capMax) { capture.setSample (0, capLen, l); capture.setSample (1, capLen, r); ++capLen; }
            quietRun = a < startThreshold * 0.5f ? quietRun + 1 : 0;
            const bool longEnough = capLen > (int) (0.15 * sr);
            if (capLen >= capMax || (longEnough && quietRun > (int) (0.35 * sr)))
            {
                capturedSamples.store (capLen); hasCapture = true; captureFresh.store (true);
                state.store (State::Ready);
            }
        }
        pre.setSample (0, prePos, l); pre.setSample (1, prePos, r); prePos = (prePos + 1) % preLen;
    }
    inLevel.store (inLevel.load() + (peak - inLevel.load()) * (peak > inLevel.load() ? 0.7f : 0.15f));

    // ---- preview: swell, then the captured sound, on top of the track ----
    if (swellChanged.load())
    {
        const juce::SpinLock::ScopedTryLockType l (swellLock);
        if (l.isLocked()) { audioSwell = swell; swellChanged.store (false); }
    }
    const int req = previewPos.exchange (-1);
    if (req >= 0) playPos = 0;
    if (playPos >= 0 && audioSwell != nullptr && state.load() == State::Ready)
    {
        const int sLen = audioSwell->getNumSamples(), cLen = capturedSamples.load(), skip = wordStart.load();       // the word starts here in the capture
        const bool after = clipAfter.load(), replaces = clipReplaces.load();
        for (int i = 0; i < n; ++i)
        {
            if (! after)
            {
                // Before: the clip, then the word
                if (playPos < sLen) { for (int ch = 0; ch < nCh; ++ch) buffer.addSample (ch, i, audioSwell->getSample (ch, playPos)); }
                else if (playPos - sLen + skip < cLen) { for (int ch = 0; ch < nCh; ++ch) buffer.addSample (ch, i, capture.getSample (ch, playPos - sLen + skip)); }
                else { playPos = -1; break; }
            }
            else
            {
                // After: the clip starts with the word (or stands in for it)
                const bool clipOn = playPos < sLen, wordOn = ! replaces && playPos + skip < cLen;
                if (! clipOn && ! wordOn) { playPos = -1; break; }
                if (clipOn) for (int ch = 0; ch < nCh; ++ch) buffer.addSample (ch, i, audioSwell->getSample (ch, playPos));
                if (wordOn) for (int ch = 0; ch < nCh; ++ch) buffer.addSample (ch, i, capture.getSample (ch, playPos + skip));
            }
            ++playPos;
        }
    }
    else if (playPos >= 0 && state.load() != State::Ready) playPos = -1;

    // ---- Auto: Sog plays the clip itself, at the spot in the song where the word was captured.
    //      Worked out fresh for every block from the song position, so loops and jumping around just work.
    bool playedAuto = false;
    if (apvts.getRawParameterValue (kAuto)->load() > 0.5f && playing && ppqKnown && hasPos.load() && audioSwell != nullptr && state.load() == State::Ready && playPos < 0)
    {
        const int sLen = audioSwell->getNumSamples(); const bool after = clipAfter.load();
        const double nudge = (double) apvts.getRawParameterValue (kNudge)->load() * 0.001 * sr;
        // clip sample that belongs to the first sample of this block
        const double wordSample = (wordPpq.load() - blockPpq) * samplesPerBeat + nudge;                // samples from the block start to the word
        // Before: the clip ends where the sound really begins (a few ms after the start of the capture). After: it starts with the capture.
        const double leadIn = (double) leadInMs * 0.001 * sr;
        const juce::int64 first = (juce::int64) std::llround (after ? -wordSample : (double) sLen - (wordSample + leadIn));
        if (first < sLen && first + n > 0)
        {
            for (int i = 0; i < n; ++i)
            {
                const juce::int64 c = first + i; if (c < 0 || c >= sLen) continue;
                for (int ch = 0; ch < nCh; ++ch) buffer.addSample (ch, i, audioSwell->getSample (ch, (int) c));
            }
            playedAuto = true;
        }
    }
    autoNow.store (playedAuto);
}

// Moves a capture that came with the project into place. Only when the buffer exists and nobody is recording.
void SogProcessor::installPending()
{
    if (pendingCapture.getNumSamples() < 64 || capture.getNumSamples() < 64) return;
    if (std::abs (pendingSr - sr) > 1.0) { pendingCapture.setSize (0, 0); return; }                  // other sample rate: the old capture no longer fits, capture again
    const auto st = state.load(); if (st == State::Armed || st == State::Recording) return;
    const int n = juce::jmin (pendingCapture.getNumSamples(), capture.getNumSamples());
    state.store (State::Empty);
    for (int ch = 0; ch < 2; ++ch) capture.copyFrom (ch, 0, pendingCapture, ch, 0, n);
    wordStart.store (juce::jlimit (0, n - 1, pendingStart)); capLen = n; capturedSamples.store (n); hasCapture = true; captureFresh.store (true);
    pendingCapture.setSize (0, 0); lastKey.clear();
    state.store (State::Ready);
}

juce::AudioProcessorEditor* SogProcessor::createEditor() { return new FatboardZoomEditor (*this, new SogEditor (*this), JucePlugin_Name); }

// The captured word travels with the project (16 bit), together with where it sits in the song, so Auto still works after reopening.
void SogProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto tree = apvts.copyState(); tree.setProperty ("sogVersion", 4, nullptr);
    auto xml = tree.createXml(); if (xml == nullptr) return;
    const int n = capturedSamples.load();
    if (state.load() == State::Ready && n >= 64 && capture.getNumSamples() >= n)
    {
        juce::MemoryBlock pcm ((size_t) n * 2 * sizeof (juce::int16)); auto* d = static_cast<juce::int16*> (pcm.getData());
        for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) d[i * 2 + ch] = (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, capture.getSample (ch, i)) * 32767.0f);
        auto* c = xml->createNewChildElement ("Capture");
        c->setAttribute ("rate", sr); c->setAttribute ("samples", n); c->setAttribute ("wordStart", wordStart.load());
        c->setAttribute ("hasPos", hasPos.load() ? 1 : 0); c->setAttribute ("wordPpq", wordPpq.load());
        c->addTextElement (pcm.toBase64Encoding());
    }
    copyXmlToBinary (*xml, destData);
}
void SogProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    std::unique_ptr<juce::XmlElement> cap; if (auto* c = xml->getChildByName ("Capture")) { cap = std::make_unique<juce::XmlElement> (*c); xml->removeChildElement (c, true); }
    auto tree = juce::ValueTree::fromXml (*xml);
    const bool old = ! tree.hasProperty ("sogVersion");
    apvts.replaceState (tree);
    // projects saved before 0.3 had four lengths starting at 1/4 bar; there is now a 1/8 in front
    if (old) if (auto* len = apvts.getParameter (kLength)) { const int was = juce::jlimit (0, 3, (int) apvts.getRawParameterValue (kLength)->load()); len->setValueNotifyingHost (len->convertTo0to1 ((float) (was + 1))); }
    if (cap != nullptr)
    {
        const int n = cap->getIntAttribute ("samples"); juce::MemoryBlock pcm;
        if (n >= 64 && pcm.fromBase64Encoding (cap->getAllSubText().trim()) && pcm.getSize() >= (size_t) n * 2 * sizeof (juce::int16))
        {
            const auto* d = static_cast<const juce::int16*> (pcm.getData());
            pendingCapture.setSize (2, n); for (int i = 0; i < n; ++i) for (int ch = 0; ch < 2; ++ch) pendingCapture.setSample (ch, i, (float) d[i * 2 + ch] / 32767.0f);
            pendingSr = cap->getDoubleAttribute ("rate"); pendingStart = cap->getIntAttribute ("wordStart");
            wordPpq.store (cap->getDoubleAttribute ("wordPpq")); hasPos.store (cap->getIntAttribute ("hasPos") != 0);
            installPending();
        }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SogProcessor(); }

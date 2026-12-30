// Draws a plugin's window into a PNG without a host and without a screen:  Snap_Eq out.png
// Built once per plugin with -DFATBOARD_SNAPSHOTS=ON (target "Snapshots"). Used to look at every window after a design change.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
    p->enableAllBuses(); p->setRateAndBufferSizeDetails (44100.0, 512); p->prepareToPlay (44100.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    if (ed == nullptr) { std::printf ("no editor\n"); return 1; }

    // a little sound, so meters and curves have something to show: a note with overtones, swelling, and some noise on top
    juce::AudioBuffer<float> b (juce::jmax (2, p->getTotalNumInputChannels(), p->getTotalNumOutputChannels()), 512); juce::MidiBuffer midi; juce::Random r (7); double ph = 0.0; bool finite = true;
    for (int k = 0; k < 260; ++k)
    {
        for (int i = 0; i < 512; ++i)
        {
            ph += 2.0 * juce::MathConstants<double>::pi * 196.0 / 44100.0; const float env = 0.25f + 0.2f * (float) std::sin (k * 0.11);
            const float v = env * (float) (std::sin (ph) + 0.4 * std::sin (2.0 * ph) + 0.25 * std::sin (5.0 * ph) + 0.12 * std::sin (16.0 * ph)) + 0.03f * (r.nextFloat() - 0.5f);
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, v);
        }
        midi.clear(); p->processBlock (b, midi);
        for (int i = 0; i < 512; ++i) finite = finite && std::isfinite (b.getSample (0, i));
    }

    int result = finite ? 0 : 2;
    juce::Timer::callAfterDelay (600, [&]
    {
        const auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, argc > 2 ? (float) juce::String (argv[2]).getDoubleValue() : 1.0f);
        if (argc > 1) { juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (juce::String::fromUTF8 (argv[1]))); out.deleteFile(); juce::FileOutputStream os (out); if (! (os.openedOk() && juce::PNGImageFormat().writeImageToStream (img, os))) result = 3; }
        std::printf ("%s  %d x %d%s\n", p->getName().toRawUTF8(), ed->getWidth(), ed->getHeight(), finite ? "" : "  (sound not finite!)");
        juce::MessageManager::getInstance()->stopDispatchLoop();
    });
    juce::MessageManager::getInstance()->runDispatchLoop();
    ed.reset(); p->releaseResources(); return result;
}

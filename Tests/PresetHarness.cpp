#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "FatboardLookAndFeel.h"
#include "FatboardWidgets.h"
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
static FatboardHeader* find (juce::Component* c) { if (auto* h = dynamic_cast<FatboardHeader*> (c)) return h; for (auto* k : c->getChildren()) if (auto* h = find (k)) return h; return nullptr; }
int main (int, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; int fails = 0;
    std::unique_ptr<juce::AudioProcessor> p (createPluginFilter()); p->enableAllBuses(); p->setRateAndBufferSizeDetails (48000.0, 512); p->prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor()); auto* h = find (ed.get());
    if (h == nullptr) { std::printf ("%s: no header\n", p->getName().toRawUTF8()); return 1; }
    auto text = [&] { juce::String s; for (auto* q : p->getParameters()) s << q->getName (20) << "=" << q->getCurrentValueAsText() << "  "; return s; };
    const auto def = h->capture(); int n = 0;
    for (int i = 0; i < 12; ++i) { const auto before = h->capture(); h->apply ({}); h->loadFactory (i); const auto now = h->capture(); if (now == def && i > 0 && before == def) break; if (now != def) { ++n; if (argv[1] != nullptr) std::printf ("   %d: %s\n", i, text().toRawUTF8()); } }
    // A/B: change something in B, go back to A, A is as it was; back to B, the change is there
    h->apply ({}); auto a = h->capture(); auto* btnAB = dynamic_cast<juce::TextButton*> (h->getChildComponent (2)); 
    if (btnAB != nullptr && ! a.empty())
    {
        btnAB->onClick(); auto first = a.begin(); auto changed = a; changed[first->first] = first->second > 0.5f ? 0.0f : 1.0f; h->apply (changed); const auto b = h->capture();
        btnAB->onClick(); if (h->capture() != a) { ++fails; std::printf ("  A not restored\n"); }
        btnAB->onClick(); if (h->capture() != b) { ++fails; std::printf ("  B not restored\n"); }
        // user preset round trip
        if (! h->saveUser ("Round Trip Test")) { ++fails; std::printf ("  save failed\n"); }
        h->apply ({}); const auto f = h->userFolder().getChildFile ("Round Trip Test.fbpreset");
        if (! h->loadUser (f) || h->capture() != b) { ++fails; std::printf ("  user preset did not come back the same\n"); } f.deleteFile();
    }
    std::printf ("%-16s %d factory presets, A/B and save/load %s\n", p->getName().toRawUTF8(), n, fails ? "FAILED" : "ok");
    return fails;
}

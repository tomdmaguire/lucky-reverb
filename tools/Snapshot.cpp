#include "PluginProcessor.h"
#include "ui/SoundMapView.h"
#include <CoreFoundation/CoreFoundation.h>
#include <iostream>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

namespace
{
/** Lets queued JUCE messages run (catalogue updates, async repaints) for the given time. */
void pumpMessages (double seconds)
{
    CFRunLoopRunInMode (kCFRunLoopDefaultMode, seconds, false);
}

juce::Component* findById (juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id)
            return child;
        if (auto* found = findById (*child, id))
            return found;
    }
    return nullptr;
}

juce::RangedAudioParameter& parameter (LuckyReverbProcessor& processor, const juce::String& id)
{
    return *processor.getParameters().getParameter (id);
}

juce::String describe (LuckyReverbProcessor& processor)
{
    const auto& state = processor.getParameters().state;
    return "ir=" + processor.getSelectedIrId() + "  decay=" + parameter (processor, LuckyReverbProcessor::decayId).getCurrentValueAsText()
         + "  mix=" + parameter (processor, LuckyReverbProcessor::mixId).getCurrentValueAsText()
         + "  damping=" + parameter (processor, LuckyReverbProcessor::dampingId).getCurrentValueAsText()
         + "  slot=" + juce::String (processor.getActiveSlot())
         + "  filter=" + state.getProperty (LuckyReverbProcessor::mapFilterProperty).toString();
}

void setValue (LuckyReverbProcessor& processor, const juce::String& id, float value)
{
    auto& target = parameter (processor, id);
    target.setValueNotifyingHost (target.convertTo0to1 (value));
}

/** Exercises A/B switching and a full save/restore into a fresh instance, printing each step. */
int checkState()
{
    std::unique_ptr<juce::AudioProcessor> owner (createPluginFilter());
    auto& processor = dynamic_cast<LuckyReverbProcessor&> (*owner);

    setValue (processor, LuckyReverbProcessor::decayId, 50.0f);
    processor.getParameters().state.setProperty (LuckyReverbProcessor::mapFilterProperty, "1,3", nullptr);
    std::cout << "A edited:       " << describe (processor) << "\n";

    processor.switchToSlot (1);
    std::cout << "B (copy of A):  " << describe (processor) << "\n";

    setValue (processor, LuckyReverbProcessor::mixId, 80.0f);
    setValue (processor, LuckyReverbProcessor::dampingId, 3000.0f);
    processor.selectIr ("Plates/06 Vocal Plate");
    std::cout << "B edited:       " << describe (processor) << "\n";

    processor.switchToSlot (0);
    std::cout << "back to A:      " << describe (processor) << "\n";

    juce::MemoryBlock blob;
    processor.getStateInformation (blob);
    std::unique_ptr<juce::AudioProcessor> restoredOwner (createPluginFilter());
    auto& restored = dynamic_cast<LuckyReverbProcessor&> (*restoredOwner);
    restored.setStateInformation (blob.getData(), static_cast<int> (blob.getSize()));
    std::cout << "restored copy:  " << describe (restored) << "\n";

    restored.switchToSlot (1);
    std::cout << "restored, B:    " << describe (restored) << "\n";

    for (const auto* savedHighCut : { "4000", "20000" })
    {
        auto xml = processor.getParameters().copyState().createXml();
        for (auto* param : xml->getChildWithTagNameIterator ("PARAM"))
            if (param->getStringAttribute ("id") == "highCut")
                param->setAttribute ("value", savedHighCut);

        xml->removeAttribute ("stateVersion");
        xml->deleteAllChildElementsWithTagName ("Slot");
        auto* legacySlot = xml->createNewChildElement ("Slot");
        legacySlot->setAttribute ("index", 1);
        legacySlot->setAttribute ("irId", "Plates/19 Crystal Plate");
        legacySlot->setAttribute ("highCut", std::log (juce::String (savedHighCut).getDoubleValue() / 1000.0) / std::log (20.0));

        juce::MemoryBlock legacyBlob;
        juce::AudioProcessor::copyXmlToBinary (*xml, legacyBlob);
        std::unique_ptr<juce::AudioProcessor> legacyOwner (createPluginFilter());
        auto& legacy = dynamic_cast<LuckyReverbProcessor&> (*legacyOwner);
        legacy.setStateInformation (legacyBlob.getData(), static_cast<int> (legacyBlob.getSize()));
        std::cout << ("high cut " + juce::String (savedHighCut) + ":").paddedRight (' ', 16) << describe (legacy) << "\n";
        legacy.switchToSlot (1);
        std::cout << "  its old B:     " << describe (legacy) << "\n";
    }
    return 0;
}

/** Presses Right twice, Left, Up and Down on the map, printing the program after each step. */
int checkKeys()
{
    std::unique_ptr<juce::AudioProcessor> owner (createPluginFilter());
    auto& processor = dynamic_cast<LuckyReverbProcessor&> (*owner);
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditorAndMakeActive());
    pumpMessages (1.5);

    auto* map = findById (*editor, "soundMap");
    std::cout << "start:        " << processor.getSelectedIrId() << "\n";
    for (const auto& [name, key] : { std::pair { "right", juce::KeyPress::rightKey }, std::pair { "right", juce::KeyPress::rightKey },
                                     std::pair { "left", juce::KeyPress::leftKey }, std::pair { "up", juce::KeyPress::upKey },
                                     std::pair { "down", juce::KeyPress::downKey } })
    {
        map->keyPressed (juce::KeyPress (key));
        pumpMessages (0.1);
        std::cout << juce::String (name).paddedRight (' ', 14) << processor.getSelectedIrId() << "\n";
    }

    owner->editorBeingDeleted (editor.get());
    return 0;
}

/** Renders the editor to a PNG. Modes: "list", "search:<text>" (list view), "mapsearch:<text>", "active" (plays test hits first), "timing",
    "download-failed" (an empty IR folder after a failed download), or a scale such as "150%".
    Set LUCKY_REVERB_SNAPSHOT_IR to a program id to choose the program shown (an unknown id shows the missing-IR state). */
int snapshot (const juce::String& path, const juce::String& mode)
{
    const auto emptyRoot = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("lucky-reverb-snapshot-empty");
    if (mode == "download-failed")
    {
        emptyRoot.deleteRecursively();
        emptyRoot.createDirectory();
        setenv ("LUCKY_REVERB_IR_ROOT_OVERRIDE", emptyRoot.getFullPathName().toRawUTF8(), 1);
    }

    std::unique_ptr<juce::AudioProcessor> processor (createPluginFilter());
    processor->prepareToPlay (48000.0, 512);

    if (const auto program = juce::SystemStats::getEnvironmentVariable ("LUCKY_REVERB_SNAPSHOT_IR", {}); program.isNotEmpty())
        dynamic_cast<LuckyReverbProcessor&> (*processor).selectIr (program);

    std::unique_ptr<juce::AudioProcessorEditor> editor (processor->createEditorAndMakeActive());
    pumpMessages (juce::SystemStats::getEnvironmentVariable ("LUCKY_REVERB_SNAPSHOT_WAIT", "1.5").getDoubleValue());

    if (mode == "download-failed")
    {
        dynamic_cast<LuckyReverbProcessor&> (*processor).getCatalogue().getDownloader().start (juce::URL (emptyRoot.getChildFile ("missing.zip")), emptyRoot);
        pumpMessages (1.0);
    }

    if (mode.startsWith ("search:") || mode.startsWith ("mapsearch:"))
    {
        if (mode.startsWith ("search:"))
            if (auto* listTab = dynamic_cast<juce::Button*> (findById (*editor, "listTab")))
                listTab->triggerClick();
        pumpMessages (0.2);
        if (auto* search = dynamic_cast<juce::TextEditor*> (findById (*editor, "search")))
            search->setText (mode.fromFirstOccurrenceOf (":", false, false), true);
    }

    if (mode.startsWith ("hover:"))
    {
        auto* map = dynamic_cast<lucky::SoundMapView*> (findById (*editor, "soundMap"));
        if (const auto position = map != nullptr ? map->positionOf (mode.fromFirstOccurrenceOf (":", false, false)) : std::nullopt)
        {
            auto source = juce::Desktop::getInstance().getMainMouseSource();
            const juce::MouseEvent event (source, *position, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, map, map,
                                          juce::Time::getCurrentTime(), *position, juce::Time::getCurrentTime(), 0, false);
            map->mouseMove (event);
        }
    }

    if (mode == "active")
    {
        juce::AudioBuffer<float> block (2, 512);
        juce::MidiBuffer midi;
        juce::Random random (5);
        for (int step = 0; step < 50; ++step)
        {
            block.clear();
            if (step % 12 == 0 || step == 47)
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i)
                        block.setSample (ch, i, (random.nextFloat() - 0.5f) * std::exp (-static_cast<float> (i) / 120.0f));
            processor->processBlock (block, midi);
            pumpMessages (0.033);
        }
    }

    if (mode == "timing")
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        constexpr int frames = 100;
        for (int frame = 0; frame < frames; ++frame)
            editor->createComponentSnapshot (editor->getLocalBounds().withTrimmedTop (48).withTrimmedBottom (156), true, 2.0f);
        std::cout << "map frame at 2x: " << (juce::Time::getMillisecondCounterHiRes() - start) / frames << " ms\n";
    }

    if (mode.endsWithChar ('%'))
        editor->setSize (juce::roundToInt (900 * mode.getFloatValue() / 100.0f), juce::roundToInt (600 * mode.getFloatValue() / 100.0f));

    if (mode == "list")
        if (auto* listTab = dynamic_cast<juce::Button*> (findById (*editor, "listTab")))
            listTab->triggerClick();

    pumpMessages (0.3);
    const auto pixelScale = mode.endsWithChar ('%') ? 2.0f : 1800.0f / static_cast<float> (editor->getWidth());
    const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, pixelScale);
    const auto output = juce::File::getCurrentWorkingDirectory().getChildFile (path);
    output.deleteFile();
    juce::FileOutputStream stream (output);
    juce::PNGImageFormat().writeImageToStream (image, stream);
    std::cout << "wrote " << output.getFullPathName() << "\n";

    processor->editorBeingDeleted (editor.get());
    editor.reset();
    processor->releaseResources();
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: LuckyReverbSnapshot <out.png> [list|active|timing|download-failed|search:<text>|mapsearch:<text>|hover:<id>|150%]\n"
                     "       LuckyReverbSnapshot --check-state | --check-keys\n";
        return 1;
    }

    juce::ScopedJuceInitialiser_GUI juce;
    const juce::String first (argv[1]);
    if (first == "--check-state")
        return checkState();
    if (first == "--check-keys")
        return checkKeys();
    return snapshot (first, argc > 2 ? argv[2] : "");
}

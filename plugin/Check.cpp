#include <iostream>
#include <juce_audio_processors/juce_audio_processors.h>
using namespace juce;
int main(int argc, char **argv) {
    if (argc < 2)
        return 1;
    ScopedJuceInitialiser_GUI gui;
    VST3PluginFormat format;
    OwnedArray<PluginDescription> desc;
    format.findAllTypesForFile(desc,
                               File::getCurrentWorkingDirectory().getChildFile(argv[1]).getFullPathName());
    if (desc.size() != 1 || !desc[0]->isInstrument)
        return 2;
    String error;
    auto p = format.createInstanceFromDescription(*desc[0], 48000, 512, error);
    if (!p) {
        std::cerr << error;
        return 3;
    }
    std::cout << p->getName() << " params=" << p->getParameters().size() << "\n";
    for (double sr : {44100., 48000., 96000.}) {
        p->setRateAndBufferSizeDetails(sr, 512);
        p->prepareToPlay(sr, 512);
        AudioBuffer<float> b(2, 512);
        MidiBuffer m;
        m.addEvent(MidiMessage::noteOn(1, 36, 1.f), 73);
        p->processBlock(b, m);
        std::cout << sr << " Hz peak " << b.getMagnitude(0, 512) << std::endl;
        if (b.getMagnitude(0, 73) > 0 || b.getMagnitude(73, 439) < 0.05f)
            return 4;
        for (int i = 0; i < 512; i++)
            if (b.getSample(0, i) != b.getSample(1, i) || !std::isfinite(b.getSample(0, i)))
                return 5;
        for (int i = 0; i < 160; i++) {
            m.clear();
            p->processBlock(b, m);
        }
        if (b.getMagnitude(0, 512) != 0)
            return 6;
        p->releaseResources();
    }
    p->prepareToPlay(48000, 512);
    auto *param = p->getParameters()[0];
    auto old = param->getValue();
    MemoryBlock data;
    p->getStateInformation(data);
    param->setValueNotifyingHost(.83f);
    p->setStateInformation(data.getData(), (int)data.getSize());
    if (std::abs(param->getValue() - old) > 0.001f)
        return 7;
    std::cout << "State roundtrip OK" << std::endl;
    if (argc == 4) {
        File f = File::getCurrentWorkingDirectory().getChildFile(argv[3]);
        auto read = String(argv[2]) == "--read";
        if (!read && String(argv[2]) != "--write")
            return 15;
        if (read) {
            MemoryBlock saved;
            if (!f.loadFileAsData(saved))
                return 10;
            p->setStateInformation(saved.getData(), (int)saved.getSize());
        } else {
            param->setValueNotifyingHost(.67f);
            MemoryBlock saved;
            p->getStateInformation(saved);
            if (!f.replaceWithData(saved.getData(), saved.getSize()))
                return 11;
        }
        if (std::abs(param->getValue() - .67f) > .002f)
            return 12;
        AudioBuffer<float> block(2, 512);
        MidiBuffer notes;
        notes.addEvent(MidiMessage::noteOn(1, 36, 1.f), 0);
        p->processBlock(block, notes);
        MemoryBlock sound(block.getReadPointer(0), 512 * sizeof(float));
        File ref = f.withFileExtension("pcm");
        if (read) {
            MemoryBlock previous;
            if (!ref.loadFileAsData(previous) || previous != sound)
                return 13;
        } else if (!ref.replaceWithData(sound.getData(), sound.getSize()))
            return 14;
        std::cout << "Cross-version state and audio OK" << std::endl;
    } else if (argc > 2) {
        std::unique_ptr<AudioProcessorEditor> editor(p->createEditorIfNeeded());
        if (!editor)
            return 8;
        std::cout << editor->getWidth() << "x" << editor->getHeight() << std::endl;
        auto image = editor->createComponentSnapshot(editor->getLocalBounds());
        FileOutputStream out(File::getCurrentWorkingDirectory().getChildFile(argv[2]));
        out.setPosition(0);
        out.truncate();
        if (!PNGImageFormat().writeImageToStream(image, out))
            return 9;
    }
    p->releaseResources();
}

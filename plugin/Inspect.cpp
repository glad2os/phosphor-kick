#include "Bank.h"
#include "TestPanel.h"
#include <iostream>
#include <juce_audio_processors/juce_audio_processors.h>
using namespace juce;
int main(int argc, char **argv) {
    ScopedJuceInitialiser_GUI gui;
    if (argc == 3 && String(argv[1]) == "--bank")
        return makeBank(File::getCurrentWorkingDirectory().getChildFile(argv[2])) ? 0 : 12;
    bool screenshots = argc == 2 && String(argv[1]) == "--screenshots";
    if (!testPanel(screenshots))
        return 11;
    std::unique_ptr<AudioProcessor> p(createPluginFilter());
    p->prepareToPlay(48000, 512);
    std::unique_ptr<AudioProcessorEditor> ui(p->createEditorIfNeeded());
    auto &panel = dynamic_cast<Panel &>(*ui);
    panel.library.use(File::getCurrentWorkingDirectory().getChildFile("presets/Vol1"));
    while (panel.library.pending.valid()) {
        panel.library.pending.wait();
        panel.timerCallback();
    }
    auto snap = ui->createComponentSnapshot(ui->getLocalBounds());
    FileOutputStream out(File::getCurrentWorkingDirectory().getChildFile(screenshots ? "plugin/Preview.png"
                                                                                     : "target/Preview.png"));
    out.setPosition(0);
    out.truncate();
    if (!PNGImageFormat().writeImageToStream(snap, out))
        return 1;
    auto render = [&]() {
        AudioBuffer<float> b(2, 512);
        MidiBuffer m;
        m.addEvent(MidiMessage::noteOn(1, 36, 1.f), 0);
        p->reset();
        MidiBuffer empty;
        p->processBlock(b, empty); // Drain the 1 ms reset ramp before comparing isolated hits.
        p->processBlock(b, m);
        return MemoryBlock(b.getReadPointer(0), 512 * sizeof(float));
    };
    auto dry = render();
    if (argc > 1 && !screenshots) {
        auto *drop = dynamic_cast<FileDragAndDropTarget *>(ui.get());
        if (!drop)
            return 2;
        drop->filesDropped({File::getCurrentWorkingDirectory().getChildFile(argv[1]).getFullPathName()}, 10,
                           200);
        auto wet = render();
        if (dry == wet)
            return 3;
        MemoryBlock bytes;
        p->getStateInformation(bytes);
        if (panel.library.files.empty() || !panel.loadPreset(panel.library.files.front()) ||
            panel.notice != "WAV REPLACED")
            return 15;
        ui.reset();
        p.reset(createPluginFilter());
        p->prepareToPlay(48000, 512);
        p->setStateInformation(bytes.getData(), (int)bytes.getSize());
        if (render() != wet)
            return 4;
        std::cout << "Embedded source roundtrip OK\n";
    }
    for (int i = 0; i < factoryCount; i++) {
        p->setCurrentProgram(i);
        if (render() == MemoryBlock(512 * sizeof(float), true))
            return 5;
    }
}

#pragma once
#include "Editor.h"
#include <iostream>
#define REQUIRE(x)                                                                                           \
    if (!(x)) {                                                                                              \
        std::cerr << "Test failed: " #x << " at " << __LINE__ << std::endl;                                  \
        return false;                                                                                        \
    }
static bool testPanel(bool screenshots) {
    using namespace juce;
    {
        Kick state;
        MemoryBlock bytes;
        state.getStateInformation(bytes);
        auto t = StateReader::read(bytes.getData(), bytes.getSize());
        REQUIRE(int(t["formatVersion"]) == Kick::formatVersion);
        REQUIRE(!t.hasProperty("zoom") && !t.hasProperty("pitchView"));
        REQUIRE(!StateReader::read(bytes.getData(), bytes.getSize() - 1).isValid());
        t.removeChild(t.getChildWithProperty("id", "Start"), nullptr);
        t.appendChild(ValueTree("PARAM", {{"id", "Future"}, {"value", 123}}), nullptr);
        t.getChildWithProperty("id", "End").setProperty("value", 48.f, nullptr);
        state.setCurrentProgram(1);
        REQUIRE(state.restore(t));
        auto before = state.values();
        REQUIRE(before[param::start] == presets[0].v[param::start] && before[param::end] == 48.f);
        auto end = t.getChildWithProperty("id", "End");
        end.setProperty("value", 800.f, nullptr);
        REQUIRE(!state.restore(t) && state.values() == before);
        end.appendChild(ValueTree("deep"), nullptr);
        MemoryOutputStream nested;
        t.writeToStream(nested);
        REQUIRE(!StateReader::read(nested.getData(), nested.getDataSize()).isValid());
        MemoryOutputStream many;
        many.writeString("PhosphorKick");
        many.writeCompressedInt(0);
        many.writeCompressedInt(99999999);
        REQUIRE(!StateReader::read(many.getData(), many.getDataSize()).isValid());
        state.setStateInformation(many.getData(), (int)many.getDataSize());
        REQUIRE(state.values() == before);
    }
    Kick p;
    p.prepareToPlay(48000, 512);
    Panel ui(p);
    {
        Image glyphs(Image::RGB, 12, 11, true);
        Graphics g(glyphs);
        ui.label(g, 0, 0, String::fromUTF8("БЖ"));
        bool different = false;
        for (int x = 0; x < 6; ++x)
            for (int y = 0; y < 11; ++y)
                different |= glyphs.getPixelAt(x, y) != glyphs.getPixelAt(x + 6, y);
        REQUIRE(different);
    }
    auto picture = [&](String path) {
        FileOutputStream out(File::getCurrentWorkingDirectory().getChildFile(path));
        out.setPosition(0);
        out.truncate();
        return PNGImageFormat().writeImageToStream(ui.createComponentSnapshot(ui.getLocalBounds()), out);
    };
    auto mouse = [&](int x, int y, int flags = ModifierKeys::leftButtonModifier) {
        auto pos = Point<float>(x * ui.getWidth() / 500.f, y * ui.getHeight() / 344.f);
        return MouseEvent(Desktop::getInstance().getMainMouseSource(), pos, ModifierKeys(flags), 1, 0, 0, 0,
                          0, &ui, &ui, Time(), pos, Time(), 1, false);
    };
    auto click = [&](int x, int y, int flags = ModifierKeys::leftButtonModifier) {
        auto ev = mouse(x, y, flags);
        ui.mouseDown(ev);
        ui.mouseUp(ev);
    };
    auto key = [&](int code, int modifiers = 0) {
        ui.input.keyPressed(KeyPress(code, ModifierKeys(modifiers), 0));
    };
    // No OS dialogs or writes to the user's remembered folder in these tests.
    auto root = File::getCurrentWorkingDirectory().getChildFile("presets/Vol1");
    auto waitScan = [&] {
        while (ui.library.pending.valid()) {
            ui.library.pending.wait();
            ui.timerCallback();
        }
    };
    ui.library.use(root);
    waitScan();
    std::atomic<bool> stop{true};
    REQUIRE(Library::scan(root, stop).empty());
    auto &files = ui.library.files;
    REQUIRE(files.size() == 24);
    REQUIRE(files.front().getFileName() == "01 Razor Wire.pkick");
    REQUIRE(files.back().getFileName() == "24 Deep Space.pkick");
    REQUIRE(ui.isInterestedInFileDrag({root.getFullPathName()}));
    REQUIRE(ui.isInterestedInFileDrag({files.front().getFullPathName()}));
    {
        auto menu = ui.presetMenu(files);
        int count = 0, ticks = 0;
        for (PopupMenu::MenuItemIterator it(menu); it.next();) {
            auto &item = it.getItem();
            if (item.itemID >= 10) {
                count++;
                if (item.isTicked)
                    ticks++;
            }
        }
        REQUIRE(count == 30 && ticks == 1);
    }
    for (int i = 1; i <= 30; i++) {
        click(372, 22);
        REQUIRE(ui.selectedIndex(files) == i % 30);
    }
    click(210, 22);
    REQUIRE(p.custom && p.patchName == "24 Deep Space");
    click(372, 22);
    REQUIRE(!p.custom && p.program == 0);
    {
        auto dir = File::getCurrentWorkingDirectory().getChildFile("target");
        TemporaryFile pref(dir.getChildFile("Library.txt"));
        REQUIRE(ui.library.remember(pref.getFile()));
        ui.library.init(pref.getFile(), dir);
        waitScan();
        REQUIRE(ui.library.folder == root && files.size() == 24);
        TemporaryFile tmp(dir.getChildFile("test-folder"));
        auto folder = tmp.getFile();
        REQUIRE(folder.createDirectory().wasOk());
        ui.library.use(folder);
        waitScan();
        REQUIRE(files.empty());
        auto a = folder.getChildFile("A/Example.pkick"), b = folder.getChildFile("B/Example.pkick");
        REQUIRE(a.getParentDirectory().createDirectory().wasOk());
        REQUIRE(b.getParentDirectory().createDirectory().wasOk());
        REQUIRE(p.savePatch(a));
        p.setCurrentProgram(1);
        REQUIRE(p.savePatch(b));
        REQUIRE(folder.getChildFile("Invalid.pkick").replaceWithText("not a preset"));
        ui.library.refresh();
        waitScan();
        REQUIRE(files.size() == 3);
        REQUIRE(ui.selectedIndex(files) == 2 + 6);
        REQUIRE(ui.selectPatch(7, files) && ui.selectedIndex(files) == 7);
        auto unchanged = p.values();
        REQUIRE(!ui.selectPatch(6, files) && p.values() == unchanged);
        REQUIRE(ui.selectPatch(8, files) && ui.selectedIndex(files) == 8);
        REQUIRE(a.deleteFile() && b.deleteFile() && a.getParentDirectory().deleteFile() &&
                b.getParentDirectory().deleteFile() && folder.getChildFile("Invalid.pkick").deleteFile());
        ui.library.use(root);
        waitScan();
        p.setCurrentProgram(0);
        ui.timerCallback();
    }
    std::cout << "Preset library: all 30 entries, navigation, duplicate names, invalid files and recall OK\n";
    click(210, 55);
    REQUIRE(p.pitchView);
    REQUIRE(picture(screenshots ? "plugin/Pitch.png" : "target/Pitch.png"));
    auto node = ui.handleAt(1);
    ui.mouseDown(mouse(node.x, node.y));
    ui.mouseDrag(mouse(node.x + 12, node.y - 6));
    ui.mouseUp(mouse(node.x + 12, node.y - 6));
    REQUIRE(p.values()[1] > 142 && p.values()[14] > 10);
    for (int z : {75, 100, 125, 150}) {
        p.zoom = z;
        ui.timerCallback();
        REQUIRE(ui.getWidth() == z * 10);
        click(220, 272);
        REQUIRE(ui.editing == 3);
        ui.input.setText("52,7 Hz", false);
        key(KeyPress::returnKey);
        REQUIRE(ui.editing == -1 && std::abs(p.values()[3] - 52.7f) < .001f);
        click(220, 272);
        ui.input.setText("300", false);
        key(KeyPress::returnKey);
        REQUIRE(ui.invalid && ui.editing == 3);
        ui.input.setText("58", false);
        key(KeyPress::escapeKey);
        REQUIRE(ui.editing == -1 && std::abs(p.values()[3] - 52.7f) < .001f);
    }
    for (auto raw : {"M33", "A0", "55,0", "55 Hz"}) {
        ui.startEntry(3);
        ui.input.setText(raw, false);
        key(KeyPress::returnKey);
        REQUIRE(ui.editing == -1 && std::abs(p.values()[3] - 55.f) < .001f);
    }
    ui.startEntry(11);
    ui.input.setText("0", false);
    key(KeyPress::returnKey);
    p.zoom = 100;
    ui.timerCallback();
    click(45, 190);
    click(460, 272);
    ui.input.setText("-6.5", false);
    REQUIRE(picture("target/Entry.png"));
    key(KeyPress::tabKey);
    REQUIRE(ui.editing == 8 && ui.page == 1 && p.values()[7] == -6.5f);
    key(KeyPress::tabKey, ModifierKeys::shiftModifier);
    REQUIRE(ui.editing == 7 && ui.page == 0);
    key(KeyPress::escapeKey);
    for (int i = 0; i < paramCount; i++) {
        ui.startEntry(i);
        key(KeyPress::returnKey);
        REQUIRE(ui.editing == -1);
    }
    click(45, 190);
    click(40, 245, ModifierKeys::rightButtonModifier);
    auto before = p.values();
    click(40, 324);
    REQUIRE(before != p.values() && p.values()[0] == before[0] && p.values()[7] == before[7]);
    auto base = p.values();
    auto dir = File::getCurrentWorkingDirectory().getChildFile("target");
    TemporaryFile preset(dir.getChildFile("check.pkick")), audio(dir.getChildFile("check.wav"));
    REQUIRE(p.savePatch(preset.getFile()));
    ui.mutate();
    REQUIRE(p.values() != base);
    REQUIRE(p.openPatch(preset.getFile()));
    REQUIRE(p.values() == base);
    REQUIRE(ui.writeWav(audio.getFile()));
    WavAudioFormat format;
    std::unique_ptr<AudioFormatReader> reader(
        format.createReaderFor(audio.getFile().createInputStream().release(), true));
    REQUIRE(reader && reader->sampleRate == 48000 && reader->numChannels == 1 &&
            reader->bitsPerSample == 32 && reader->usesFloatingPointData);
    int n = (int)reader->lengthInSamples;
    AudioBuffer<float> rendered(1, n), midi(2, n);
    REQUIRE(reader->read(&rendered, 0, n, 0, true, false));
    MidiBuffer buf;
    buf.addEvent(MidiMessage::noteOn(1, 36, 1.f), 0);
    p.processBlock(midi, buf);
    REQUIRE(n > 0 && n == (int)ui.wave.size() &&
            !memcmp(rendered.getReadPointer(0), midi.getReadPointer(0), n * sizeof(float)));
    std::cout << "Editor, locks, preset, keyboard, zoom, pitch and float WAV OK\n";
    return true;
}

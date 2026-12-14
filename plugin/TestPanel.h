#include "Kick.h"
#define REQUIRE(x)                                                                                           \
    if (!(x)) {                                                                                              \
        std::cerr << "Test failed: " #x << " at " << __LINE__ << std::endl;                                  \
        return false;                                                                                        \
    }
static bool testPanel() {
    Kick p;
    p.prepareToPlay(48000, 512);
    Panel ui(p);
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
    click(210, 55);
    REQUIRE(p.pitchView);
    REQUIRE(picture("plugin/Pitch.png"));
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
    click(45,190);
    click(460, 272);
    ui.input.setText("-6.5", false);
    REQUIRE(picture("target/Entry.png"));
    key(KeyPress::tabKey);
    REQUIRE(ui.editing == 8 && ui.page == 1 && p.values()[7] == -6.5f);
    key(KeyPress::tabKey, ModifierKeys::shiftModifier);
    REQUIRE(ui.editing == 7 && ui.page == 0);
    key(KeyPress::escapeKey);
    for (int i = 0; i < 24; i++) {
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

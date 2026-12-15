#include "Editor.h"
using namespace juce;
int Panel::gx(int x) const { return roundToInt(500.f * x / getWidth()); }
int Panel::gy(int y) const { return roundToInt(float(H) * y / getHeight()); }
void Panel::resizePanel() {
    scale = k.zoom.load();
    setSize(10 * scale, H * scale / 50);
}
void Panel::zoomMenu() {
    PopupMenu menu;
    for (int z : {75, 100, 125, 150})
        menu.addItem(z, String(z) + "%", true, z == scale);
    menu.showMenuAsync(PopupMenu::Options().withTargetComponent(this).withTargetScreenArea(
                           localAreaToGlobal(Rectangle<int>(getWidth() - 100, getHeight() - 60, 100, 40))),
                       [safe = Component::SafePointer<Panel>(this)](int id) {
                           if (safe && id) {
                               safe->k.zoom = id;
                               safe->resizePanel();
                           }
                       });
}
void Panel::setActual(int i, float value) {
    auto *p = k.state.getParameter(specs[i].id);
    p->setValueNotifyingHost(p->convertTo0to1(jlimit(specs[i].min, specs[i].max, value)));
}
void Panel::mutate() {
    Random rng;
    const float widths[] = {65, 38, 26, 8,  14, 65, .32f, 3,    60,   35, 3, 48,
                            30, 3,  5,  12, 2,  4,  50,   .22f, .13f, 1,  1, .12f};
    auto base = k.values();
    for (int i = 0; i < paramCount; i++) {
        if (k.locks.load() & (1 << i))
            continue;
        float value = base[i] + (rng.nextFloat() * 2 - 1) * widths[i];
        if (i == param::quality)
            value = rng.nextInt(3);
        if (i == param::sync)
            value = rng.nextInt(2);
        if (i == param::cut && base[i] == 0)
            value = base[param::length] * (.55f + .3f * rng.nextFloat());
        auto *p = k.state.getParameter(specs[i].id);
        p->beginChangeGesture();
        setActual(i, value);
        p->endChangeGesture();
    }
    timerCallback();
}
File Panel::home(const String &name) {
    return File::getSpecialLocation(File::userMusicDirectory)
        .getChildFile("Phosphor Kick")
        .getChildFile(name);
}
bool Panel::writeWav(const File &file) {
    timerCallback();
    if (wave.empty())
        return false;
    MemoryBlock data;
    auto stream = std::make_unique<MemoryOutputStream>(data, false);
    std::unique_ptr<AudioFormatWriter> writer(
        WavAudioFormat().createWriterFor(stream.get(), rate, 1, 32, {}, 0));
    if (!writer)
        return false;
    stream.release();
    const float *chans[] = {wave.data(), nullptr};
    if (!writer->writeFromFloatArrays(chans, 1, (int)wave.size()))
        return false;
    writer.reset();
    return file.replaceWithData(data.getData(), data.getSize());
}
String Panel::fileStem() const {
    return File::createLegalFileName("Phosphor Kick " + (custom ? userName : String(presets[current].name)) +
                                     " " + displayValue(param::end, v[param::end]));
}
void Panel::fileDialog(bool save, bool audio) {
    File dir = audio ? home("Renders") : library.folder;
    if (dir.createDirectory().failed()) {
        notice = "FOLDER ERROR";
        repaint();
        return;
    }
    String ext = audio ? ".wav" : ".pkick";
    picker =
        std::make_unique<FileChooser>(audio  ? "Export WAV"
                                      : save ? "Save preset"
                                             : "Load preset",
                                      save ? dir.getNonexistentChildFile(fileStem(), ext) : dir, "*" + ext);
    int flags = FileBrowserComponent::canSelectFiles |
                (save ? FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting
                      : FileBrowserComponent::openMode);
    picker->launchAsync(
        flags, [safe = Component::SafePointer<Panel>(this), save, audio, ext](const FileChooser &fc) {
            if (!safe || fc.getResult() == File())
                return;
            auto f = fc.getResult();
            if (save && !f.hasFileExtension(ext)) {
                f = File(f.getFullPathName() + ext);
                if (f.exists()) {
                    safe->notice = "FILE EXISTS";
                    safe->repaint();
                    return;
                }
            }
            bool ok = audio ? safe->writeWav(f) : save ? safe->k.savePatch(f) : safe->loadPreset(f);
            if (ok && save && !audio)
                safe->library.refresh();
            if (save || audio)
                safe->notice = ok ? String() : "FILE ERROR";
            safe->timerCallback();
            safe->repaint();
        });
}
void Panel::dragOut() {
    auto dir = home("Renders");
    auto f = dir.getNonexistentChildFile(fileStem(), ".wav", false);
    if (dir.createDirectory().failed() || !writeWav(f)) {
        notice = "WAV ERROR";
        repaint();
        return;
    }
    notice = String();
    if (!DragAndDropContainer::performExternalDragDropOfFiles({f.getFullPathName()}, false, this))
        notice = "DRAG FAILED";
    repaint();
}
float Panel::timeAt(int i) const {
    return i == param::start ? 0.f
           : i == param::end ? v[param::sweep]
                             : v[param::sweep] * v[param::point_a + i - 1] / 100.f;
}
Point<int> Panel::handleAt(int i) const {
    return {162 + roundToInt(314 * timeAt(i) / span),
            159 - roundToInt(83 * std::log(v[i] / 20.f) / std::log(35.f))};
}
void Panel::drawPitch(Graphics &g) {
    auto prev = handleAt(0);
    for (int i = 1; i <= 3; i++) {
        auto pt = handleAt(i);
        int left = prev.x;
        for (int x = left; x <= pt.x; x++) {
            float u = float(x - left) / jmax(1, pt.x - left);
            float hz = v[i - 1] + u * (v[i] - v[i - 1]);
            int y = 159 - roundToInt(83 * std::log(hz / 20.f) / std::log(35.f));
            g.drawLine(float(prev.x), float(prev.y), float(x), float(y), 1.5f);
            prev.y = y;
            prev.x = x;
        }
        prev = pt;
    }
    g.fillRect(prev.x, prev.y, 481 - prev.x, 1);
    for (int i = 0; i < 4; i++) {
        auto p = handleAt(i);
        g.setColour(paper);
        g.fillRect(p.x - 4, p.y - 4, 9, 9);
        g.setColour(ink);
        g.drawRect(p.x - 4, p.y - 4, 9, 9);
        if (i == node)
            g.fillRect(p.x - 2, p.y - 2, 5, 5);
    }
}
void Panel::startNode(int x, int y) {
    int best = 121;
    for (int i = 0; i < 4; i++) {
        auto d = handleAt(i).getDistanceSquaredFrom({x, y});
        if (d < best) {
            best = d;
            node = i;
        }
    }
    if (node < 0)
        return;
    side = node == 0 ? -1 : node == 3 ? 4 : 13 + node;
    for (int i : {node, side})
        if (i >= 0)
            k.state.getParameter(specs[i].id)->beginChangeGesture();
    repaint();
}
void Panel::moveNode(int x, int y) {
    setActual(node, 20.f * std::pow(35.f, (159 - jlimit(76, 159, y)) / 83.f));
    if (side != -1) {
        float t = span * (x - 162) / 314.f;
        setActual(side, side == 4 ? t : 100.f * t / v[param::sweep]);
    }
    timerCallback();
    repaint();
}
void Panel::drawTools(Graphics &g) {
    const String labels[toolCount] = {"RANDOMIZE",
                                      "SAVE",
                                      "LOAD",
                                      library.pending.valid() ? String("SCAN...")
                                                              : "FOLDER " + String((int)library.files.size()),
                                      "DRAG WAV >>",
                                      "EXPORT WAV",
                                      String(scale) + "%"};
    for (int i = 0; i < toolCount; i++) {
        auto r = tools[i];
        box(g, r.getX(), r.getY(), r.getWidth(), r.getHeight(), labels[i], i == dragTool);
    }
}

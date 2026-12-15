#pragma once
#include "Kick.h"
#include "Library.h"
#include "BinaryData.h"
#include "Font.h"
// The LCD is drawn on a 500 x 344 pixel grid; only changes invalidate the display.
struct Panel final : juce::AudioProcessorEditor, private juce::Timer, juce::FileDragAndDropTarget {
    Kick &k;
    const juce::Colour ink{0xff5fe37a}, paper{0xff0b1a10};
    juce::Image plate{juce::ImageFileFormat::loadFrom(BinaryData::Plate_png, BinaryData::Plate_pngSize)};
    juce::Image screen{juce::Image::RGB, 500, H, true};
    Values v{};
    int failures = 0;
    bool lastLegacy = false;
    bool lastCustom = false;
    int page = 0, active = -1, current = -1, rev = -1, rate = 48000, hit = -1, flash = 0;
    float tempo = 120, from = 0;
    Handle scope{nullptr, pk_free};
    std::vector<float> wave;
    juce::String names[2], notice;
    std::unique_ptr<juce::FileChooser> picker;
    // Take keyboard focus only during a numeric edit. The parameter stays unchanged
    // until the entire input has passed validation.
    struct Entry final : juce::TextEditor {
        std::function<bool(const juce::KeyPress &)> special;
        bool keyPressed(const juce::KeyPress &key) override {
            if (special && special(key))
                return true;
            return juce::TextEditor::keyPressed(key);
        }
    } input;
    int editing = -1;
    bool invalid = false;
    void initEntry();
    void cancelEntry();
    void startEntry(int i);
    bool parseEntry(int i, juce::String raw, float &value);
    bool commit();
    void drawEntryHelp(juce::Graphics &g);

    Library library;
    juce::File libraryPref();
    void chooseFolder();
    void useFolder(const juce::File &dir);
    int selectedIndex(const Library::List &files) const;
    bool loadPreset(const juce::File &file);
    bool selectPatch(int index, const Library::List &files);
    void stepPatch(int direction);
    juce::PopupMenu presetMenu(const Library::List &files);
    void showPresets();

    enum Tool { randomTool, saveTool, loadTool, folderTool, dragTool, exportTool, zoomTool, toolCount };
    inline static const juce::Rectangle<int> tools[toolCount] = {
        {10, 316, 77, 19},  {92, 316, 45, 19},  {142, 316, 45, 19}, {192, 316, 71, 19},
        {268, 316, 83, 19}, {356, 316, 77, 19}, {438, 316, 52, 19}};
    static constexpr int H = 344;
    int node = -1, side = -1, scale = 0;
    float span = 60;
    bool draggingWav = false, custom = false;
    juce::String userName;
    Values defaults{};
    int gx(int x) const;
    int gy(int y) const;
    void resizePanel();
    void zoomMenu();
    void setActual(int i, float value);
    void mutate();
    juce::File home(const juce::String &name);
    bool writeWav(const juce::File &file);
    juce::String fileStem() const;
    void fileDialog(bool save, bool audio = false);
    void dragOut();
    float timeAt(int i) const;
    juce::Point<int> handleAt(int i) const;
    void drawPitch(juce::Graphics &g);
    void startNode(int x, int y);
    void moveNode(int x, int y);
    void drawTools(juce::Graphics &g);

    Panel(Kick &processor) : juce::AudioProcessorEditor(processor), k(processor) {
        setOpaque(true);
        initEntry();
        library.init(libraryPref(), home("Presets"));
        resizePanel();
        timerCallback();
        startTimerHz(20);
    }
    ~Panel() override {
        input.onFocusLost = nullptr;
        finish();
    }
    void timerCallback() override {
        bool dirty = false;
        if (failures != k.failures) {
            failures = k.failures;
            notice = "HIT FAILED";
            dirty = true;
        }
        if (lastLegacy != k.legacyCut) {
            lastLegacy = k.legacyCut;
            dirty = true;
        }
        if (library.poll()) {
            if (notice == "SCANNING...")
                notice = library.files.empty() ? "NO PRESETS" : juce::String();
            repaint();
        }
        if (scale != k.zoom) {
            resizePanel();
            dirty = true;
        }
        if (current != k.program || custom != k.custom || rev != k.revision || custom) {
            const juce::ScopedLock l(k.assetLock);
            if (current != k.program)
                dirty = true;
            current = k.program;
            custom = k.custom;
            if (userName != k.patchName || custom != lastCustom)
                dirty = true;
            lastCustom = custom;
            userName = k.patchName;
            defaults = custom ? k.reference : presets[current].v;
        }
        if (rev != k.revision) {
            const juce::ScopedLock l(k.assetLock);
            rev = k.revision;
            rate = k.rate;
            scope = k.assets.make(rate);
            for (int i = 0; i < 2; i++)
                names[i] = k.assets.label[i];
            dirty = true;
        }
        auto next = k.values();
        auto t = k.bpm.load();
        if (dirty || v != next || tempo != t) {
            tempo = t;
            v = next;
            if (node < 0)
                span = juce::jmin(160.f, v[param::sweep] * 1.35f);
            dirty = true;
            if (scope) {
                pk_reset(scope.get());
                auto settings = makeHit(v);
                wave.resize(pk_hit(scope.get(), &settings, tempo, 1, lastLegacy));
                if (wave.empty())
                    notice = "HIT FAILED";
                if (!wave.empty())
                    pk_render(scope.get(), wave.data(), wave.size());
            }
        }
        if (hit != k.hits) {
            if (hit != -1)
                flash = 3;
            hit = k.hits;
            dirty = true;
        } else if (flash > 0 && --flash == 0)
            dirty = true;

        if (dirty)
            repaint();
    }
    void label(juce::Graphics &g, int x, int y, juce::String str, int scale = 1, bool invert = false) {
        g.setColour(invert ? paper : ink);
        for (auto c : str) {
            if (c < 32 || c > 126) {
                g.setFont(juce::FontOptions(11.f * scale));
                g.drawFittedText(juce::String::charToString(c), x, y, 6 * scale, 11 * scale,
                                 juce::Justification::centred, 1);
                x += scale * 6;
                continue;
            }
            auto &rows = font6[c - 32];
            for (int r = 0; r < 11; r++)
                for (int col = 0; col < 6; col++)
                    if (rows[r] & (32 >> col))
                        g.fillRect(x + col * scale, y + r * scale, scale, scale);
            x += scale * 6;
        }
    }
    void centered(juce::Graphics &g, int cx, int y, const juce::String &str, bool inv = false) {
        label(g, cx - str.length() * 3, y, str, 1, inv);
    }
    void box(juce::Graphics &g, int x, int y, int w, int h, juce::String str, bool on = false) {
        g.setColour(ink);
        if (on)
            g.fillRect(x, y, w, h);
        else
            g.drawRect(x, y, w, h);
        centered(g, x + w / 2, y + (h - 11) / 2, str, on);
    }
    void drawScope(juce::Graphics &g) {
        g.setColour(ink);
        g.drawRect(151, 47, 339, 124);
        box(g, 152, 48, 42, 16, "WAVE", !k.pitchView);
        box(g, 195, 48, 44, 16, "PITCH", k.pitchView);
        label(g, 248, 50, displayValue(node < 0 ? 3 : node, v[node < 0 ? 3 : node]));
        label(g, 318, 50,
              k.pitchView ? juce::String(timeAt(node < 0 ? 3 : node), 1) + "MS"
                          : juce::String(juce::roundToInt(1000. * wave.size() / rate)) + "MS");
        label(g, 393, 50, juce::String(tempo, 1) + " BPM");
        g.setColour(ink);
        g.fillRect(151, 64, 339, 1);
        for (int x = 160; x <= 480; x += 8)
            for (int y = 76; y < 162; y += 8)
                if (x % 40 == 0 || y == 116)
                    g.fillRect(x, y, 1, 1);
        if (k.pitchView) {
            drawPitch(g);
            return;
        }
        for (int x = 0; x < 320 && !wave.empty(); x++) {
            size_t start = x * wave.size() / 320, end = (x + 1) * wave.size() / 320;
            auto mm = std::minmax_element(wave.begin() + start, wave.begin() + end);
            int top = 116 - juce::roundToInt(*mm.second * 48),
                bottom = 116 - juce::roundToInt(*mm.first * 48);
            g.fillRect(x + 160, top, 1, bottom - top + 1);
            if ((x & 1) == 0)
                for (int y = top + ((top + x / 2) & 3); y < 116; y += 4)
                    g.fillRect(x + 160, y, 1, 1);
        }
    }
    void dial(juce::Graphics &g, int i, int cx) {
        const int cy = 245;
        centered(g, cx, 208, juce::String(specs[i].id).toUpperCase());
        if (k.locks.load() & (1 << i)) {
            g.setColour(ink);
            g.fillRect(cx + 20, 213, 6, 5);
            g.drawRect(cx + 21, 210, 4, 5);
        }
        float value = k.state.getParameter(specs[i].id)->convertTo0to1(v[i]);
        auto point = [&](float a, float r) {
            float angle = (a - .5f) * 4.71f;
            return juce::Point<int>(cx + juce::roundToInt(r * std::sin(angle)),
                                    cy - juce::roundToInt(r * std::cos(angle)));
        };
        g.setColour(ink);
        for (int j = 0; j <= 32; j++) {
            auto p = point(j / 32.f, 22);
            g.fillRect(p.x, p.y, 1, 1);
            if (j % 4 == 0) {
                auto q = point(j / 32.f, 23);
                g.fillRect(q.x, q.y, 1, 1);
            }
        }
        for (int j = 0; j <= 180; j++) {
            float a = j / 180.f;
            for (int r = 16; r <= (a <= value ? 19 : 16); r++) {
                auto p = point(a, (float)r);
                g.fillRect(p.x, p.y, 1, 1);
            }
        }
        for (int r = 4; r < 14; r++) {
            auto p = point(value, (float)r);
            g.fillRect(p.x - 1, p.y - 1, 2, 2);
        }
        g.fillRect(cx - 1, cy - 1, 3, 3);
        bool invert = i == active;
        if (invert)
            g.fillRect(cx - 26, 266, 52, 14);
        centered(g, cx, 267, displayValue(i, v[i]), invert);
    }
    void paint(juce::Graphics &dest) override {
        juce::Graphics g(screen);
        g.fillAll(paper);
        label(g, 10, 7, "PHOSPHOR KICK", 2);
        const auto pitch = 69. + 12. * std::log2(v[param::end] / 440.);
        int midi = juce::roundToInt(pitch), cents = juce::roundToInt((pitch - midi) * 100.);
        label(g, 11, 28,
              "GLAD2OS / " + juce::MidiMessage::getMidiNoteName(midi, true, true, 3) + "  M" +
                  juce::String(midi) + "  " + (cents >= 0 ? "+" : "") + juce::String(cents) + " CT");
        bool edited = false;
        for (int i = 0; i < paramCount; i++)
            edited |= std::abs(v[i] - defaults[i]) > specs[i].step * .51f;
        box(g, 202, 12, 22, 22, "<");
        box(g, 227, 12, 132, 22,
            (custom ? userName.substring(0, 16).toUpperCase()
                    : juce::String(current + 1).paddedLeft('0', 2) + " / " + presets[current].name) +
                (edited ? " *" : ""));
        g.setColour(ink);
        for (int i = 0; i < 3; i++)
            g.fillRect(350 + i, 22 + i, 5 - 2 * i, 1);
        box(g, 362, 12, 22, 22, ">");
        box(g, 398, 12, 92, 22, flash ? "*  HIT  *" : "> TRIGGER", !flash);
        g.setColour(ink);
        g.fillRect(10, 41, 480, 1);
        // Left-hand botanical plate from the Phosphor LCD gallery.
        g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
        g.drawImage(plate, 11, 48, 131, 123, 18, 168, 690, 690);
        drawScope(g);
        const char *tabs[] = {"01  /  OSCILLATOR", "02  /  SHAPE", "03  /  DRIVE + SYNC"};
        for (int j = 0; j < 3; j++)
            box(g, 10 + j * 161, 180, 158, 20, tabs[j], page == j);
        for (int j = 0; j < 8; j++)
            dial(g, page * 8 + j, 40 + j * 60);
        g.setColour(ink);
        g.fillRect(10, 284, 480, 1);
        for (int i = 0; i < 2; i++) {
            int x = 10 + i * 188;
            box(g, x, 292, 157, 19, (i ? "LAYER + " : "SOURCE + ") + names[i].substring(0, 15).toUpperCase());
            box(g, x + 160, 292, 21, 19, "X");
        }
        if (notice.isNotEmpty())
            label(g, 388, 296, notice);
        else {
            label(g, 391, 290, juce::String(rate / 1000., 1) + " KHZ");
            label(g, 391, 302, "MONO  /  " + displayValue(param::quality, v[param::quality]));
        }
        if (editing >= 0)
            drawEntryHelp(g);
        else
            drawTools(g);
        // Subtle 4-neighbour phosphor spill. Use a copy so bright strokes stay sharp.
        juce::Image lit = screen.createCopy();
        {
            juce::Image::BitmapData src(screen, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData dst(lit, juce::Image::BitmapData::readWrite);
            for (int y = 1; y < H - 1; y++)
                for (int x = 1; x < 499; x++) {
                    auto c = src.getPixelColour(x, y);
                    if (c.getGreen() > 40)
                        continue;
                    int light = src.getPixelColour(x - 1, y).getGreen() +
                                src.getPixelColour(x + 1, y).getGreen() +
                                src.getPixelColour(x, y - 1).getGreen() +
                                src.getPixelColour(x, y + 1).getGreen() - 104;
                    if (light > 0)
                        dst.setPixelColour(x, y, paper.interpolatedWith(ink, light * .00032f));
                }
        }
        dest.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        dest.drawImage(lit, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
        dest.setColour(juce::Colours::black.withAlpha(.13f));
        for (int y = 1; y < getHeight(); y += 2)
            dest.fillRect(0, y, getWidth(), 1);
    }
    void import(int slot, const juce::File &f) {
        notice = k.change(slot, f) ? juce::String() : "BAD WAV / SIZE";
        timerCallback();
        repaint();
    }
    bool isInterestedInFileDrag(const juce::StringArray &a) override {
        return a.size() == 1 && (juce::File(a[0]).isDirectory() || a[0].endsWithIgnoreCase(".pkick") ||
                                 a[0].endsWithIgnoreCase(".wav"));
    }
    void filesDropped(const juce::StringArray &a, int x, int y) override {
        if (!isInterestedInFileDrag(a))
            return;
        juce::File f(a[0]);
        if (f.isDirectory()) {
            useFolder(f);
            return;
        }
        if (f.hasFileExtension("pkick")) {
            loadPreset(f);
            timerCallback();
            repaint();
            return;
        }
        import(gy(y) >= 286 && gy(y) < 315 && gx(x) >= 198 && gx(x) < 386 ? 1 : 0, juce::File(a[0]));
    }
    void choose(int slot) {
        picker = std::make_unique<juce::FileChooser>("Choose a WAV", juce::File(), "*.wav");
        picker->launchAsync(
            juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<Panel>(this), slot](const juce::FileChooser &fc) {
                if (safe && fc.getResult() != juce::File())
                    safe->import(slot, fc.getResult());
            });
    }
    int knob(int x, int y) const {
        return y >= 204 && y <= 282 && x >= 10 && x < 490 ? page * 8 + (x - 10) / 60 : -1;
    }
    void mouseDown(const juce::MouseEvent &e) override {
        if (editing >= 0 && !commit())
            cancelEntry();
        int x = gx(e.x), y = gy(e.y);
        notice = juce::String();
        for (int i = 0; i < toolCount; i++) {
            if (!tools[i].contains(x, y))
                continue;
            switch (i) {
            case randomTool:
                mutate();
                break;
            case saveTool:
                fileDialog(true);
                break;
            case loadTool:
                fileDialog(false);
                break;
            case folderTool:
                chooseFolder();
                break;
            case dragTool:
                draggingWav = true;
                break;
            case exportTool:
                fileDialog(true, true);
                break;
            case zoomTool:
                zoomMenu();
                break;
            }
            return;
        }
        if (y >= 47 && y < 65 && x >= 151 && x < 239) {
            k.pitchView = x >= 195;
            repaint();
            return;
        }
        if (k.pitchView && y >= 65 && y < 172 && x >= 151 && x < 490) {
            startNode(x, y);
            return;
        }
        if (knob(x, y) >= 0 && (e.mods.isPopupMenu() || e.mods.isAltDown())) {
            k.locks.fetch_xor(1 << knob(x, y));
            k.changed();
            repaint();
            return;
        }
        if (y >= 12 && y < 34) {
            if (x >= 398 && x < 490)
                k.preview = true;
            if (x >= 227 && x < 359)
                showPresets();
            else if (x >= 202 && x < 384)
                stepPatch(x < 225 ? -1 : 1);
        }
        if (y >= 180 && y < 200 && x >= 10 && x < 490) {
            page = (x - 10) / 161;
            repaint();
        }
        if (y >= 292 && y < 311 && x >= 10 && x < 386) {
            int slot = (x - 10) / 188;
            if ((x - 10) % 188 >= 160)
                import(slot, juce::File());
            else
                choose(slot);
        }
        if (knob(x, y) >= 0 && y >= 264) {
            startEntry(knob(x, y));
            return;
        }
        active = knob(x, y);
        if (active >= 0) {
            auto *p = k.state.getParameter(specs[active].id);
            from = p->getValue();
            p->beginChangeGesture();
            if (e.getNumberOfClicks() > 1)
                p->setValueNotifyingHost(p->convertTo0to1(defaults[active]));
            else if (active == 21 || active == 22)
                p->setValueNotifyingHost(from >= .99f ? 0.f : from + (active == 21 ? .5f : 1.f));
            repaint();
        }
        timerCallback();
    }
    void mouseDrag(const juce::MouseEvent &e) override {
        if (draggingWav && e.getDistanceFromDragStart() > 5) {
            draggingWav = false;
            dragOut();
            return;
        }
        if (node >= 0) {
            moveNode(gx(e.x), gy(e.y));
            return;
        }
        if (active < 0 || active == 21 || active == 22)
            return;
        auto *p = k.state.getParameter(specs[active].id);
        p->setValueNotifyingHost(juce::jlimit(
            0.f, 1.f, from - e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 1600.f : 190.f)));
    }
    void finish() {
        draggingWav = false;
        if (node >= 0) {
            for (int i : {node, side})
                if (i >= 0)
                    k.state.getParameter(specs[i].id)->endChangeGesture();
            node = side = -1;
            span = juce::jmin(160.f, v[param::sweep] * 1.35f);
            repaint();
        }
        if (active >= 0) {
            k.state.getParameter(specs[active].id)->endChangeGesture();
            active = -1;
            repaint();
        }
    }
    void mouseUp(const juce::MouseEvent &) override { finish(); }
};

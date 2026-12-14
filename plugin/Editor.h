// The LCD is drawn on a 500 x 344 pixel grid; only changes invalidate the display.
struct Panel final : AudioProcessorEditor, private Timer, FileDragAndDropTarget {
    Kick &k;
    const Colour ink{0xff5fe37a}, paper{0xff0b1a10};
    Image plate{ImageFileFormat::loadFrom(BinaryData::Plate_png, BinaryData::Plate_pngSize)};
    Image screen{Image::RGB, 500, H, true};
    Values v{};
    bool lastCustom = false;
    int page = 0, active = -1, current = -1, rev = -1, rate = 48000, hit = -1, flash = 0;
    float tempo = 120, from = 0;
    Handle scope{nullptr, pk_free};
    std::vector<float> wave;
    String names[2], notice;
    std::unique_ptr<FileChooser> picker;
#include "Entry.h"
#include "Library.h"
#include "Tools.h"
    Panel(Kick &processor) : AudioProcessorEditor(processor), k(processor) {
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
        if (library.poll()) {
            if (notice == "SCANNING...")
                notice = library.files.empty() ? "NO PRESETS" : String();
            repaint();
        }
        if (scale != k.zoom) {
            resizePanel();
            dirty = true;
        }
        if (current != k.program || custom != k.custom || rev != k.revision || custom) {
            const ScopedLock l(k.assetLock);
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
            const ScopedLock l(k.assetLock);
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
                span = jmin(160.f, v[4] * 1.35f);
            dirty = true;
            if (scope) {
                pk_reset(scope.get());
                wave.resize(pk_hit(scope.get(), v.data(), tempo, 1));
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
    void label(Graphics &g, int x, int y, String str, int scale = 1, bool invert = false) {
        g.setColour(invert ? paper : ink);
        for (auto c : str) {
            auto &rows = font6[(c >= 32 && c <= 126 ? c : 63) - 32];
            for (int r = 0; r < 11; r++)
                for (int col = 0; col < 6; col++)
                    if (rows[r] & (32 >> col))
                        g.fillRect(x + col * scale, y + r * scale, scale, scale);
            x += scale * 6;
        }
    }
    void centered(Graphics &g, int cx, int y, const String &str, bool inv = false) {
        label(g, cx - str.length() * 3, y, str, 1, inv);
    }
    void box(Graphics &g, int x, int y, int w, int h, String str, bool on = false) {
        g.setColour(ink);
        if (on)
            g.fillRect(x, y, w, h);
        else
            g.drawRect(x, y, w, h);
        centered(g, x + w / 2, y + (h - 11) / 2, str, on);
    }
    void drawScope(Graphics &g) {
        g.setColour(ink);
        g.drawRect(151, 47, 339, 124);
        box(g, 152, 48, 42, 16, "WAVE", !k.pitchView);
        box(g, 195, 48, 44, 16, "PITCH", k.pitchView);
        label(g, 248, 50, displayValue(node < 0 ? 3 : node, v[node < 0 ? 3 : node]));
        label(g, 318, 50,
              k.pitchView ? String(timeAt(node < 0 ? 3 : node), 1) + "MS"
                          : String(roundToInt(1000. * wave.size() / rate)) + "MS");
        label(g, 393, 50, String(tempo, 1) + " BPM");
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
            int top = 116 - roundToInt(*mm.second * 48), bottom = 116 - roundToInt(*mm.first * 48);
            g.fillRect(x + 160, top, 1, bottom - top + 1);
            if ((x & 1) == 0)
                for (int y = top + ((top + x / 2) & 3); y < 116; y += 4)
                    g.fillRect(x + 160, y, 1, 1);
        }
    }
    void dial(Graphics &g, int i, int cx) {
        const int cy = 245;
        centered(g, cx, 208, String(specs[i].id).toUpperCase());
        if (k.locks.load() & (1 << i)) {
            g.setColour(ink);
            g.fillRect(cx + 20, 213, 6, 5);
            g.drawRect(cx + 21, 210, 4, 5);
        }
        float value = k.state.getParameter(specs[i].id)->convertTo0to1(v[i]);
        auto point = [&](float a, float r) {
            float angle = (a - .5f) * 4.71f;
            return Point<int>(cx + roundToInt(r * std::sin(angle)), cy - roundToInt(r * std::cos(angle)));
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
    void paint(Graphics &dest) override {
        Graphics g(screen);
        g.fillAll(paper);
        label(g, 10, 7, "PHOSPHOR KICK", 2);
        const auto pitch = 69. + 12. * std::log2(v[3] / 440.);
        int midi = roundToInt(pitch), cents = roundToInt((pitch - midi) * 100.);
        label(g, 11, 28,
              "GLAD2OS / " + MidiMessage::getMidiNoteName(midi, true, true, 3) + "  M" + String(midi) + "  " +
                  (cents >= 0 ? "+" : "") + String(cents) + " CT");
        bool edited = false;
        for (int i = 0; i < 24; i++)
            edited |= std::abs(v[i] - defaults[i]) > specs[i].step * .51f;
        box(g, 202, 12, 22, 22, "<");
        box(g, 227, 12, 132, 22,
            (custom ? userName.substring(0, 16).toUpperCase()
                    : String(current + 1).paddedLeft('0', 2) + " / " + presets[current].name) +
                (edited ? " *" : ""));
        g.setColour(ink);
        for (int i = 0; i < 3; i++)
            g.fillRect(350 + i, 22 + i, 5 - 2 * i, 1);
        box(g, 362, 12, 22, 22, ">");
        box(g, 398, 12, 92, 22, flash ? "*  HIT  *" : "> TRIGGER", !flash);
        g.setColour(ink);
        g.fillRect(10, 41, 480, 1);
        // Left-hand botanical plate from the Phosphor LCD gallery.
        g.setImageResamplingQuality(Graphics::mediumResamplingQuality);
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
            label(g, 391, 290, String(rate / 1000., 1) + " KHZ");
            label(g, 391, 302, "MONO  /  " + displayValue(21, v[21]));
        }
        if (editing >= 0)
            drawEntryHelp(g);
        else
            drawTools(g);
        // Subtle 4-neighbour phosphor spill. Use a copy so bright strokes stay sharp.
        Image lit = screen.createCopy();
        {
            Image::BitmapData src(screen, Image::BitmapData::readOnly);
            Image::BitmapData dst(lit, Image::BitmapData::readWrite);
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
        dest.setImageResamplingQuality(Graphics::lowResamplingQuality);
        dest.drawImage(lit, getLocalBounds().toFloat(), RectanglePlacement::stretchToFit);
        dest.setColour(Colours::black.withAlpha(.13f));
        for (int y = 1; y < getHeight(); y += 2)
            dest.fillRect(0, y, getWidth(), 1);
    }
    void import(int slot, const File &f) {
        notice = k.change(slot, f) ? String() : "BAD WAV / SIZE";
        timerCallback();
        repaint();
    }
    bool isInterestedInFileDrag(const StringArray &a) override {
        return a.size() == 1 && (File(a[0]).isDirectory() || a[0].endsWithIgnoreCase(".pkick") ||
                                 a[0].endsWithIgnoreCase(".wav"));
    }
    void filesDropped(const StringArray &a, int x, int y) override {
        if (!isInterestedInFileDrag(a))
            return;
        File f(a[0]);
        if (f.isDirectory()) {
            useFolder(f);
            return;
        }
        if (f.hasFileExtension("pkick")) {
            notice = k.openPatch(f) ? String() : "BAD PRESET";
            timerCallback();
            repaint();
            return;
        }
        import(gy(y) >= 286 && gy(y) < 315 && gx(x) >= 198 && gx(x) < 386 ? 1 : 0, File(a[0]));
    }
    void choose(int slot) {
        picker = std::make_unique<FileChooser>("Choose a WAV", File(), "*.wav");
        picker->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                            [safe = Component::SafePointer<Panel>(this), slot](const FileChooser &fc) {
                                if (safe && fc.getResult() != File())
                                    safe->import(slot, fc.getResult());
                            });
    }
    int knob(int x, int y) const {
        return y >= 204 && y <= 282 && x >= 10 && x < 490 ? page * 8 + (x - 10) / 60 : -1;
    }
    void mouseDown(const MouseEvent &e) override {
        if (editing >= 0 && !commit())
            cancelEntry();
        int x = gx(e.x), y = gy(e.y);
        notice = String();
        if (y >= 316 && y < 335) {
            if (x >= 10 && x < 87)
                mutate();
            if (x >= 92 && x < 137)
                fileDialog(true);
            if (x >= 142 && x < 187)
                fileDialog(false);
            if (x >= 192 && x < 263)
                chooseFolder();
            if (x >= 268 && x < 351)
                draggingWav = true;
            if (x >= 356 && x < 433)
                fileDialog(true, true);
            if (x >= 438 && x < 490)
                zoomMenu();
            return;
        }
        if (y >= 47 && y < 65 && x >= 151 && x < 239) {
            k.pitchView = x >= 195;
            k.changed();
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
                import(slot, File());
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
    void mouseDrag(const MouseEvent &e) override {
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
        p->setValueNotifyingHost(
            jlimit(0.f, 1.f, from - e.getDistanceFromDragStartY() / (e.mods.isShiftDown() ? 1600.f : 190.f)));
    }
    void finish() {
        draggingWav = false;
        if (node >= 0) {
            for (int i : {node, side})
                if (i >= 0)
                    k.state.getParameter(specs[i].id)->endChangeGesture();
            node = side = -1;
            span = jmin(160.f, v[4] * 1.35f);
            repaint();
        }
        if (active >= 0) {
            k.state.getParameter(specs[active].id)->endChangeGesture();
            active = -1;
            repaint();
        }
    }
    void mouseUp(const MouseEvent &) override { finish(); }
};
inline AudioProcessorEditor *Kick::createEditor() { return new Panel(*this); }

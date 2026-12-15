#include "Editor.h"
using namespace juce;
File Panel::libraryPref() { return home("PresetFolder.txt"); }
void Panel::chooseFolder() {
    picker = std::make_unique<FileChooser>("Choose a folder of .pkick presets", library.folder);
    picker->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                        [safe = Component::SafePointer<Panel>(this)](const FileChooser &fc) {
                            if (safe && fc.getResult().isDirectory())
                                safe->useFolder(fc.getResult());
                        });
}
void Panel::useFolder(const File &dir) {
    library.use(dir);
    notice = library.remember(libraryPref()) ? "SCANNING..." : "NOT SAVED";
    repaint();
}
int Panel::selectedIndex(const Library::List &files) const {
    if (!k.custom)
        return k.program.load();
    int match = -1;
    const ScopedLock l(k.assetLock);
    for (size_t i = 0; i < files.size(); ++i) {
        if (k.patchFile == files[i])
            return factoryCount + (int)i;
        if (files[i].getFileNameWithoutExtension() == k.patchName)
            match = match == -1 ? factoryCount + (int)i : -2;
    }
    return match >= 0 && k.patchFile == File() ? match : -1;
}
bool Panel::loadPreset(const File &file) {
    bool replaced = false;
    bool ok = k.openPatch(file, &replaced);
    notice = !ok ? "BAD PRESET" : replaced ? "WAV REPLACED" : "";
    return ok;
}
bool Panel::selectPatch(int index, const Library::List &files) {
    bool ok = false;
    if (isPositiveAndBelow(index, factoryCount)) {
        k.setCurrentProgram(index);
        ok = true;
        notice = String();
    } else if (isPositiveAndBelow(index - factoryCount, (int)files.size())) {
        ok = loadPreset(files[(size_t)(index - factoryCount)]);
    }
    timerCallback();
    repaint();
    return ok;
}
void Panel::stepPatch(int direction) {
    int n = factoryCount + (int)library.files.size();
    int currentIndex = selectedIndex(library.files);
    if (currentIndex < 0)
        currentIndex = direction > 0 ? factoryCount - 1 : 0;
    for (int count = 0; count < n; ++count) {
        currentIndex = (currentIndex + direction + n) % n;
        if (selectPatch(currentIndex, library.files))
            break;
    }
}
PopupMenu Panel::presetMenu(const Library::List &files) {
    PopupMenu menu;
    int selected = selectedIndex(files);
    menu.addItem(1, "Choose preset folder...");
    menu.addItem(2, "Refresh  /  " + library.folder.getFileName() + "  (" + String((int)files.size()) + ")");
    menu.addItem(3, "Use default folder");
    menu.addSeparator();
    menu.addSectionHeader("FACTORY");
    for (int i = 0; i < factoryCount; i++)
        menu.addItem(10 + i, presets[i].name, true, selected == i);
    if (files.empty())
        menu.addItem(4, library.pending.valid() ? "Scanning..." : "No .pkick files found", false);
    File previous;
    for (size_t i = 0; i < files.size(); i++) {
        auto parent = files[i].getParentDirectory();
        if (parent != previous) {
            menu.addSeparator();
            menu.addSectionHeader(parent == library.folder ? parent.getFileName()
                                                           : parent.getRelativePathFrom(library.folder));
            previous = parent;
        }
        menu.addItem(10 + factoryCount + (int)i, files[i].getFileNameWithoutExtension(), true,
                     selected == factoryCount + (int)i);
    }
    return menu;
}
void Panel::showPresets() {
    auto files = library.files;
    auto menu = presetMenu(files);
    auto theme = std::make_shared<LookAndFeel_V4>();
    theme->setColour(PopupMenu::backgroundColourId, paper);
    theme->setColour(PopupMenu::textColourId, ink);
    theme->setColour(PopupMenu::headerTextColourId, ink.brighter(.5f));
    theme->setColour(PopupMenu::highlightedBackgroundColourId, ink);
    theme->setColour(PopupMenu::highlightedTextColourId, paper);
    menu.setLookAndFeel(theme.get());
    auto options =
        PopupMenu::Options()
            .withTargetComponent(this)
            .withTargetScreenArea(localAreaToGlobal(Rectangle<int>{454, 24, 264, 44} * (scale / 100.f)))
            .withMinimumWidth(roundToInt(300.f * scale / 100))
            .withMaximumNumColumns(1)
            .withItemThatMustBeVisible(10 + jmax(0, selectedIndex(files)));
    menu.showMenuAsync(options,
                       [safe = Component::SafePointer<Panel>(this), files = std::move(files), theme](int id) {
                           if (!safe || !id)
                               return;
                           if (id == 1)
                               safe->chooseFolder();
                           else if (id == 2) {
                               safe->library.refresh();
                               safe->notice = "SCANNING...";
                               safe->repaint();
                           } else if (id == 3)
                               safe->useFolder(safe->home("Presets"));
                           else if (id >= 10)
                               safe->selectPatch(id - 10, files);
                       });
}

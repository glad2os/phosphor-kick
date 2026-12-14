// The folder is a local editor preference, never a path supplied by a project.
struct Library {
    using List = std::vector<File>;
    File folder;
    List files;
    std::future<List> pending;
    std::shared_ptr<std::atomic<bool>> cancel;
    bool again = false;
    ~Library() {
        if (cancel)
            *cancel = true;
    }
    static List scan(const File &root, const std::atomic<bool> &stop) {
        List result;
        for (auto item : RangedDirectoryIterator(root, true, "*", File::findFiles | File::ignoreHiddenFiles,
                                                 File::FollowSymlinks::no)) {
            if (stop)
                return {};
            auto f = item.getFile();
            if (f.hasFileExtension("pkick") && !f.isSymbolicLink())
                result.push_back(f);
        }
        std::sort(result.begin(), result.end(), [](const File &a, const File &b) {
            auto order = a.getParentDirectory().getFullPathName().compareNatural(
                b.getParentDirectory().getFullPathName());
            if (!order)
                order = a.getFileName().compareNatural(b.getFileName());
            return order ? order < 0 : a.getFullPathName() < b.getFullPathName();
        });
        return result;
    }
    void refresh() {
        if (pending.valid()) {
            again = true;
            *cancel = true;
            return;
        }
        cancel = std::make_shared<std::atomic<bool>>(false);
        pending =
            std::async(std::launch::async, [root = folder, stop = cancel] { return scan(root, *stop); });
    }
    bool poll() {
        if (!pending.valid() || pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return false;
        auto found = pending.get();
        if (again) {
            again = false;
            refresh();
            return false;
        }
        files = std::move(found);
        return true;
    }
    void use(const File &f) {
        if (f != folder)
            files.clear();
        folder = f;
        refresh();
    }
    void init(const File &pref, const File &fallback) {
        auto path = pref.getSize() < 16384 ? pref.loadFileAsString() : String();
        File chosen = File::isAbsolutePath(path) ? File(path) : File();
        use(chosen.isDirectory() ? chosen : fallback);
    }
    bool remember(const File &pref) {
        return pref.getParentDirectory().createDirectory().wasOk() &&
               pref.replaceWithText(folder.getFullPathName());
    }
} library;
File libraryPref() { return home("PresetFolder.txt"); }
void chooseFolder() {
    picker = std::make_unique<FileChooser>("Choose a folder of .pkick presets", library.folder);
    picker->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                        [safe = Component::SafePointer<Panel>(this)](const FileChooser &fc) {
                            if (safe && fc.getResult().isDirectory())
                                safe->useFolder(fc.getResult());
                        });
}
void useFolder(const File &dir) {
    library.use(dir);
    notice = library.remember(libraryPref()) ? "SCANNING..." : "NOT SAVED";
    repaint();
}
int selectedIndex(const Library::List &files) const {
    if (!k.custom)
        return k.program.load();
    int match = -1;
    const ScopedLock l(k.assetLock);
    for (size_t i = 0; i < files.size(); ++i) {
        if (k.patchFile == files[i])
            return 6 + (int)i;
        if (files[i].getFileNameWithoutExtension() == k.patchName)
            match = match == -1 ? 6 + (int)i : -2;
    }
    return match >= 0 && k.patchFile == File() ? match : -1;
}
bool selectPatch(int index, const Library::List &files) {
    bool ok = false;
    if (isPositiveAndBelow(index, 6)) {
        k.setCurrentProgram(index);
        ok = true;
    } else if (isPositiveAndBelow(index - 6, (int)files.size())) {
        ok = k.openPatch(files[(size_t)(index - 6)]);
    }
    notice = ok ? String() : "BAD PRESET";
    timerCallback();
    repaint();
    return ok;
}
void stepPatch(int direction) {
    int n = 6 + (int)library.files.size();
    int currentIndex = selectedIndex(library.files);
    if (currentIndex < 0)
        currentIndex = direction > 0 ? 5 : 0;
    for (int count = 0; count < n; ++count) {
        currentIndex = (currentIndex + direction + n) % n;
        if (selectPatch(currentIndex, library.files))
            break;
    }
}
PopupMenu presetMenu(const Library::List &files) {
    PopupMenu menu;
    int selected = selectedIndex(files);
    menu.addItem(1, "Choose preset folder...");
    menu.addItem(2, "Refresh  /  " + library.folder.getFileName() + "  (" + String((int)files.size()) + ")");
    menu.addItem(3, "Use default folder");
    menu.addSeparator();
    menu.addSectionHeader("FACTORY");
    for (int i = 0; i < 6; i++)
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
        menu.addItem(16 + (int)i, files[i].getFileNameWithoutExtension(), true, selected == 6 + (int)i);
    }
    return menu;
}
void showPresets() {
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

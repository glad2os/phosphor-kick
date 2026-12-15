#pragma once
#include <future>
#include <juce_core/juce_core.h>
// The folder is a local editor preference, never a path supplied by a project.
struct Library {
    using List = std::vector<juce::File>;
    juce::File folder;
    List files;
    std::future<List> pending;
    std::shared_ptr<std::atomic<bool>> cancel;
    bool again = false;
    ~Library() {
        if (cancel)
            *cancel = true;
    }
    static List scan(const juce::File &root, const std::atomic<bool> &stop) {
        List result;
        constexpr int maxDepth = 8;
        constexpr size_t maxFiles = 2048;
        int remaining = 20000;
        auto visit = [&](auto &self, const juce::File &dir, int depth) -> void {
            if (stop || remaining <= 0 || result.size() >= maxFiles)
                return;
            for (auto item : juce::RangedDirectoryIterator(
                     dir, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles,
                     juce::File::FollowSymlinks::no)) {
                if (stop || --remaining < 0 || result.size() >= maxFiles)
                    return;
                auto f = item.getFile();
                if (f.isSymbolicLink())
                    continue;
                if (f.isDirectory()) {
                    if (depth < maxDepth)
                        self(self, f, depth + 1);
                } else if (f.hasFileExtension("pkick"))
                    result.push_back(f);
            }
        };
        visit(visit, root, 0);
        if (stop)
            return {};
        std::sort(result.begin(), result.end(), [](const juce::File &a, const juce::File &b) {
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
        // The module owns workers, so closing the editor never joins a scan.
        // No detached thread can execute plug-in code after module unload.
        static juce::ThreadPool workers(2);
        auto job = std::make_shared<std::packaged_task<List()>>(
            [root = folder, stop = cancel] { return scan(root, *stop); });
        pending = job->get_future();
        workers.addJob([job] { (*job)(); });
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
    void use(const juce::File &f) {
        if (f != folder)
            files.clear();
        folder = f;
        refresh();
    }
    void init(const juce::File &pref, const juce::File &fallback) {
        auto path = pref.getSize() < 16384 ? pref.loadFileAsString() : juce::String();
        juce::File chosen = juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File();
        use(chosen.isDirectory() ? chosen : fallback);
    }
    bool remember(const juce::File &pref) {
        return pref.getParentDirectory().createDirectory().wasOk() &&
               pref.replaceWithText(folder.getFullPathName());
    }
};

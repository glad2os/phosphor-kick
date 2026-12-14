// Named snapshots are self-contained. Keep the DAW's state layout unchanged.
static constexpr int defaultLocks = (1 << 7) | (1 << 21) | (1 << 22) | (1 << 23);
std::atomic<int> locks{defaultLocks}, zoom{100};
std::atomic<bool> custom{false}, pitchView{false};
String patchName;
File patchFile;
Values reference{};

void changed() { updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true)); }
void writeUi(ValueTree &t) {
    t.setProperty("locks", locks.load(), nullptr);
    t.setProperty("zoom", zoom.load(), nullptr);
    t.setProperty("pitchView", pitchView.load(), nullptr);
    if (custom)
        t.setProperty("custom", patchName, nullptr);
    else
        t.removeProperty("custom", nullptr);
    if (custom)
        for (int i = 0; i < 24; i++)
            t.setProperty("base" + String(i), reference[i], nullptr);
}
void readUi(const ValueTree &t) {
    locks = int(t.getProperty("locks", defaultLocks)) & 0xffffff;
    zoom = jlimit(3, 6, roundToInt(float(t.getProperty("zoom", 100)) / 25.f)) * 25;
    pitchView = bool(t.getProperty("pitchView", false));
    patchName = t["custom"].toString().substring(0, 128);
    for (int i = 0; i < 24; i++)
        reference[i] = float(t.getProperty("base" + String(i), presets[program.load()].v[i]));
    custom = patchName.isNotEmpty();
}
bool savePatch(const File &file) {
    MemoryBlock data;
    getStateInformation(data);
    auto t = ValueTree::readFromData(data.getData(), data.getSize());
    auto name = file.getFileNameWithoutExtension().substring(0, 128);
    t.setProperty("custom", name, nullptr);
    auto snap = values();
    for (int i = 0; i < 24; i++)
        t.setProperty("base" + String(i), snap[i], nullptr);
    MemoryOutputStream buf;
    buf.write("PK11", 4);
    t.writeToStream(buf);
    if (!file.replaceWithData(buf.getData(), buf.getDataSize()))
        return false;
    {
        const ScopedLock guard(assetLock);
        patchName = name;
        patchFile = file;
        reference = snap;
        custom = true;
    }
    changed();
    return true;
}
bool openPatch(const File &file) {
    MemoryBlock bytes;
    if (file.getSize() < 8 || file.getSize() > 34 * 1024 * 1024 || !file.loadFileAsData(bytes) ||
        memcmp(bytes.getData(), "PK11", 4))
        return false;
    auto t = ValueTree::readFromData((const char *)bytes.getData() + 4, bytes.getSize() - 4);
    if (!t.hasType("PhosphorKick") || t.getNumChildren() != 24)
        return false;
    for (auto &spec : specs) {
        auto param = t.getChildWithProperty("id", spec.id);
        float x = param["value"];
        if (!param.hasProperty("value") || !std::isfinite(x) || x < spec.min - .001f || x > spec.max + .001f)
            return false;
    }
    // Browser preferences belong to the current session.
    t.setProperty("zoom", zoom.load(), nullptr);
    t.setProperty("pitchView", pitchView.load(), nullptr);
    t.setProperty("custom", file.getFileNameWithoutExtension(), nullptr);
    if (!restore(t))
        return false;
    {
        const ScopedLock guard(assetLock);
        patchFile = file;
    }
    changed();
    return true;
}

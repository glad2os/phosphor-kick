#include "Kick.h"
using namespace juce;
void Kick::changed() { updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true)); }
void Kick::writeUi(ValueTree &t) {
    t.setProperty("formatVersion", formatVersion, nullptr);
    t.setProperty("legacyCut", legacyCut.load(), nullptr);
    t.setProperty("locks", locks.load(), nullptr);
    if (custom)
        t.setProperty("custom", patchName, nullptr);
    else
        t.removeProperty("custom", nullptr);
    if (custom)
        for (int i = 0; i < paramCount; i++)
            t.setProperty("base" + String(i), reference[i], nullptr);
}
void Kick::readUi(const ValueTree &t) {
    legacyCut = bool(t.getProperty("legacyCut", !t.hasProperty("formatVersion")));
    locks = int(t.getProperty("locks", defaultLocks)) & ((1 << paramCount) - 1);
    patchName = t["custom"].toString().substring(0, 128);
    for (int i = 0; i < paramCount; i++)
        reference[i] = float(t.getProperty("base" + String(i), presets[program.load()].v[i]));
    custom = patchName.isNotEmpty();
}
bool Kick::savePatch(const File &file) {
    MemoryBlock data;
    getStateInformation(data);
    auto t = ValueTree::readFromData(data.getData(), data.getSize());
    auto name = file.getFileNameWithoutExtension().substring(0, 128);
    t.setProperty("custom", name, nullptr);
    auto snap = values();
    for (int i = 0; i < paramCount; i++)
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
bool Kick::openPatch(const File &file, bool *replaced) {
    MemoryBlock bytes;
    if (file.getSize() < 8 || file.getSize() > 34 * 1024 * 1024 || !file.loadFileAsData(bytes) ||
        bytes.getSize() < 8 || memcmp(bytes.getData(), "PK11", 4))
        return false;
    auto t = StateReader::read((const char *)bytes.getData() + 4, bytes.getSize() - 4);
    if (!t.isValid())
        return false;
    t.setProperty("custom", file.getFileNameWithoutExtension(), nullptr);
    if (!restore(t, replaced))
        return false;
    {
        const ScopedLock guard(assetLock);
        patchFile = file;
    }
    changed();
    return true;
}

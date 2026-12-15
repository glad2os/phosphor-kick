#pragma once
#include "Editor.h"
#include <iostream>

// Groups of four. Columns match specs[] in Kick.h. Each row has an independent
// four-point sweep. Sync is enabled only for the tempo-relative club patches.
constexpr Patch bank[] = {
    // Drum & bass
    {"01 Razor Wire", {485, 211, 132, 69.3, 22, 126, 1.52, -5,   67, 142, 4, 91,
                       165, 6,   9,   38,   1,  14,  205,  -.32, 0,  2,   0, .365}},
    {"02 Ghost Step", {196, 115, 74, 51.9, 45, 232, .33, -4,  342, 83, 2.4, 177,
                       106, 1,   14, 55,   .5, 3,   118, .05, 0,   1,  0,   .67}},
    {"03 Pressure", {298, 172, 89, 58.3, 36, 195, .92, -5,  20, 118, 5.5, 124,
                     149, 3.8, 7,  32,   3,  9,   164, .23, 0,  1,   0,   .565}},
    {"04 Jungle Wood", {435, 230, 149, 73.4, 33, 164, .62, -4,   311, 172, 6, 115,
                        178, 4,   8,   63,   0,  6,   231, -.16, 0,   1,   0, .475}},
    // Techno and Schranz
    {"05 Forge",
     {345, 172, 90, 46.2, 54, 368, 1.22, -6, 9, 113, 4, 0, 130, 3, 6, 34, 4, 18, 142, .43, .48, 2, 1, .95}},
    {"06 Tunnel", {190, 132, 72, 43.7, 66, 417, .32, -5,   315, 93, 1.7, 0,
                   110, -1,  18, 54,   1,  8,   153, -.18, .75, 1,  1,   .97}},
    {"07 Rivet", {512, 253, 141, 55, 29, 260, 1.72, -6,   85,  157, 6, 218,
                  122, 5,   11,  45, 2,  21,  192,  -.52, .08, 2,   1, .68}},
    {"08 Furnace",
     {283, 197, 101, 49, 84, 345, .85, -6, 184, 121, 3, 0, 140, 1.5, 7, 53, 7, 24, 125, .65, .34, 2, 1, .9}},
    // House and garage
    {"09 Velvet",
     {152, 106, 68, 49, 49, 380, .21, -3, 15, 91, 2, 0, 110, -2, 21, 52, 1, 2, 173, .03, 0, 1, 0, .78}},
    {"10 Jack", {371, 162, 100, 61.7, 35, 275, 1.15, -4,   38, 126, 4.2, 212,
                 118, 4,   6,   34,   1,  6,   165,  -.08, 0,  1,   0,   .57}},
    {"11 Shuffle", {265, 186, 92, 55, 31, 190, .73, -4,  120, 146, 3.3, 140,
                    130, 2.5, 14, 48, 0,  4,   210, .16, 0,   1,   0,   .41}},
    {"12 Sundown",
     {210, 140, 84, 46.2, 70, 435, .5, -4, 349, 77, 2.3, 0, 95, 1.5, 9, 46, 2, 5, 136, .1, .15, 1, 1, .88}},
    // Hip-hop and trap
    {"13 Long Wave",
     {108, 73, 48, 36.7, 105, 1440, .06, -4, 0, 56, 1, 0, 100, -3, 15, 46, 1, 1, 130, 0, 0, 1, 0, 1.8}},
    {"14 Charcoal",
     {155, 94, 58, 41.2, 82, 980, .45, -5, 14, 76, 3, 0, 90, 2, 12, 43, 9, 11, 118, .35, 0, 2, 0, 1.3}},
    {"15 Dust Break", {243, 177, 104, 65.4, 59, 228, .89, -4,   291, 149, 5.3, 175,
                       145, 2,   23,  52,   1,  7,   198, -.25, 0,   1,   0,   .34}},
    {"16 Pocket",
     {295, 145, 76, 51.9, 38, 324, .65, -4, 85, 103, 3, 257, 103, 3.5, 7, 27, 3, 5, 152, .08, 0, 1, 0, .5}},
    // Trance, psy and hard dance
    {"17 Orbit",
     {390, 160, 79, 49, 40, 321, .98, -4, 12, 95, 2.5, 236, 105, 4, 5, 26, 1, 5, 172, .04, 0, 1, 1, .76}},
    {"18 Acid Pulse",
     {545, 197, 127, 58.3, 52, 267, 1.46, -5, 44, 138, 4, 185, 158, 5, 5, 48, 2, 9, 190, -.2, 0, 2, 0, .65}},
    {"19 Redline", {335, 194, 81, 43.7, 64, 373, .96, -6,  172, 97, 5, 0,
                    125, 2.8, 12, 42,   11, 19,  114, .47, .23, 2,  1, .94}},
    {"20 Reverse Arc",
     {430, 94, 48, 65.4, 116, 366, 1.14, -6, 60, 131, 3.8, 0, 150, 4, 6, 41, 5, 16, 151, -.41, .2, 2, 1, .9}},
    // Downtempo and experimental
    {"21 Felt",
     {124, 92, 69, 55, 73, 483, .03, -3, 0, 76, 1.4, 0, 120, -6, 21, 63, 0, 0, 178, 0, 0, 1, 0, .73}},
    {"22 Water Drop", {627, 298, 143, 82.4, 132, 363, .09, -4,   318, 202, 2.5, 0,
                       140, -2,  22,  68,   0,   1,   216, -.07, 0,   1,   0,   .56}},
    {"23 Hollow Log",
     {294, 236, 157, 98, 91, 205, .57, -4, 211, 185, 7, 135, 190, 2, 17, 56, 1, 4, 215, .15, 0, 1, 0, .33}},
    {"24 Deep Space",
     {175, 84, 41, 32.7, 152, 1390, .18, -6, 0, 67, 2.5, 0, 100, -4, 14, 62, 3, 6, 132, -.13, .53, 2, 0, 2}}};
static bool makeBank(juce::File dir) {
    using namespace juce;
    if (dir.createDirectory().failed())
        return false;
    Kick k;
    k.prepareToPlay(48000, 512);
    Panel panel(k);
    auto root = File::getCurrentWorkingDirectory().getChildFile("presets/Vol1");
    auto committed = root.findChildFiles(File::findFiles, true, "*.pkick");
    if (committed.size() != (int)std::size(bank))
        return false;
    int index = 0;
    for (const auto &patch : bank) {
        k.bpm = std::array<float, 6>{174, 155, 126, 90, 145, 96}[index++ / 4];
        for (int i = 0; i < paramCount; i++) {
            if (patch.v[i] < specs[i].min || patch.v[i] > specs[i].max)
                return false;
            panel.setActual(i, patch.v[i]);
        }
        k.locks = Kick::defaultLocks | (1 << param::end);
        k.legacyCut = true; // Vol. 1 uses the original Cut envelope.
        auto settings = k.values();
        auto file = dir.getChildFile(String(patch.name) + ".pkick");
        auto wav = dir.getChildFile(String(patch.name) + ".wav");
        if (file.exists() || wav.exists() || !k.savePatch(file))
            return false;
        k.setCurrentProgram(0);
        if (!k.openPatch(file) || k.values() != settings)
            return false;
        auto found = std::find_if(committed.begin(), committed.end(),
                                  [&](const File &f) { return f.getFileName() == file.getFileName(); });
        if (found == committed.end() || !k.openPatch(*found) || k.values() != settings || !k.legacyCut ||
            k.locks != (Kick::defaultLocks | (1 << param::end)) || k.assets.audio[0].getSize() ||
            k.assets.audio[1].getSize())
            return false;
        if (!panel.writeWav(wav))
            return false;
        std::cout << patch.name << "  " << settings[param::end] << " Hz\n";
    }
    return true;
}

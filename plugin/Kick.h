#pragma once
#include "BinaryData.h"
#include "Font.h"
#include <future>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
using namespace juce;
extern "C" {
struct Engine;
Engine *pk_new(uint32_t, const void *, size_t, const void *, size_t);
void pk_free(Engine *);
void pk_reset(Engine *);
size_t pk_hit(Engine *, const float *, float, float);
void pk_render(Engine *, float *, size_t);
}
using Handle = std::unique_ptr<Engine, decltype(&pk_free)>;
struct Spec {
    const char *id;
    const char *unit;
    float min, max, step;
};
inline constexpr Spec specs[] = {
    {"Start", "HZ", 80, 700, 1},  {"Punch", "HZ", 40, 380, 1},   {"Bend", "HZ", 25, 240, 1},
    {"End", "HZ", 20, 160, .1},   {"Sweep", "MS", 5, 160, 1},    {"Length", "MS", 35, 1500, 1},
    {"Click", "", 0, 2, .01},     {"Output", "DB", -48, 0, .5},  {"Phase", "DEG", 0, 360, 1},
    {"Body", "HZ", 40, 400, 1},   {"Boost", "DB", -18, 18, .1},  {"Cut", "MS", 0, 750, 1},
    {"Lowcut", "HZ", 50, 500, 1}, {"Attack", "DB", -18, 18, .1}, {"Point A", "%", 3, 24, 1},
    {"Point B", "%", 25, 95, 1},  {"Sub", "DB", 0, 30, .1},      {"Drive", "DB", 0, 30, .1},
    {"Split", "HZ", 60, 500, 1},  {"Bias", "", -1, 1, .01},      {"Rumble", "", 0, 1, .01},
    {"Quality", "", 0, 2, 1},     {"Sync", "", 0, 1, 1},         {"Beats", "", .125, 2, .005}};
using Values = std::array<float, 24>;
struct Patch {
    const char *name;
    Values v;
};
inline constexpr Patch presets[] = {
    {"ROLLER",
     {250, 142, 98, 55, 42, 217, .78, -4, 28, 105, 3, 145, 125, 3, 10, 36, 1, 5, 155, .08, 0, 1, 0, .63}},
    {"NEURO",
     {375, 165, 118, 65.4, 26, 155, 1.4, -5, 50, 130, 4, 94, 160, 5, 12, 42, 2, 12, 185, -.28, 0, 1, 0, .45}},
    {"LIQUID",
     {180, 122, 82, 49, 57, 262, .43, -3, 12, 88, 1.8, 195, 108, 1, 12, 42, 0, 3, 135, 0, 0, 1, 0, .76}},
    {"SCHRANZ",
     {290, 165, 81, 49, 46, 348, 1.15, -5, 0, 110, 0, 0, 125, 3, 9, 34, 2, 14, 145, .32, .38, 1, 1, .9}},
    {"GRIND",
     {255, 151, 72, 46.2, 64, 379, 1.3, -5, 0, 110, 0, 0, 125, 2, 9, 32, 3, 19, 125, .55, .62, 1, 1, .98}},
    {"SUB 808",
     {118, 90, 54, 41.2, 81, 1050, .1, -4, 0, 85, 0, 0, 125, 0, 10, 38, 1, 2, 130, 0, 0, 0, 0, 1}}};
inline String displayValue(int i, float v) {
    if (i == 21)
        return String(1 << jlimit(0, 2, roundToInt(v))) + "X";
    if (i == 22)
        return v > .5f ? "ON" : "OFF";
    if (i == 11 && v == 0)
        return "OFF";
    return String(v, i == 23 ? 3 : specs[i].step < .1f ? 2 : specs[i].step < 1 ? 1 : 0) + specs[i].unit;
}
struct Assets {
    MemoryBlock audio[2];
    String label[2] = {"SINE", "NONE"};
    Handle make(int rate) const {
        return Handle(
            pk_new(rate, audio[0].getData(), audio[0].getSize(), audio[1].getData(), audio[1].getSize()),
            pk_free);
    }
};
struct Kick final : AudioProcessor {
    static AudioProcessorValueTreeState::ParameterLayout layout() {
        AudioProcessorValueTreeState::ParameterLayout l;
        for (int i = 0; i < 24; i++) {
            auto s = specs[i];
            auto attr = AudioParameterFloatAttributes().withStringFromValueFunction(
                [i](float x, int) { return displayValue(i, x); });
            l.add(std::make_unique<AudioParameterFloat>(ParameterID{s.id, 1}, s.id,
                                                        NormalisableRange<float>(s.min, s.max, s.step),
                                                        presets[0].v[i], attr));
        }
        return l;
    }
    AudioProcessorValueTreeState state{*this, nullptr, "PhosphorKick", layout()};
    std::array<std::atomic<float> *, 24> params;
    std::atomic<int> program{0}, hits{0}, revision{0}, rate{48000};
    std::atomic<bool> preview{false};
    std::atomic<float> bpm{120};
    CriticalSection assetLock;
    Assets assets;
    Handle engine{nullptr, pk_free};
    Kick() : AudioProcessor(BusesProperties().withOutput("Out", AudioChannelSet::stereo(), true)) {
        for (int i = 0; i < 24; i++)
            params[i] = state.getRawParameterValue(specs[i].id);
    }
    Values values() const {
        Values v;
        for (int i = 0; i < 24; i++)
            v[i] = params[i]->load();
        return v;
    }
    bool load(Assets next, int sr) {
        const ScopedLock l(assetLock);
        auto fresh = next.make(sr);
        if (!fresh)
            return false;
        assets = std::move(next);
        {
            const ScopedLock guard(getCallbackLock());
            engine.swap(fresh);
        }
        rate = sr;
        revision++;
        return true;
    }
    bool change(int slot, const File &f) {
        const ScopedLock l(assetLock);
        Assets next = assets;
        next.audio[slot].reset();
        if (f != File()) {
            if (f.getSize() <= 0 || f.getSize() > 16 * 1024 * 1024 || !f.loadFileAsData(next.audio[slot]))
                return false;
            next.label[slot] = f.getFileNameWithoutExtension();
        } else
            next.label[slot] = slot ? "NONE" : "SINE";
        if (!load(std::move(next), rate))
            return false;
        updateHostDisplay(ChangeDetails().withNonParameterStateChanged(true));
        return true;
    }
    void prepareToPlay(double sr, int) override {
        const ScopedLock l(assetLock);
        load(assets, jlimit(8000, 384000, roundToInt(sr)));
    }
    void releaseResources() override { reset(); }
    void reset() override {
        if (engine)
            pk_reset(engine.get());
        preview = false;
    }
    bool isBusesLayoutSupported(const BusesLayout &l) const override {
        return l.getMainInputChannelSet().isDisabled() &&
               (l.getMainOutputChannelSet() == AudioChannelSet::stereo() ||
                l.getMainOutputChannelSet() == AudioChannelSet::mono());
    }
    void processBlock(AudioBuffer<float> &buffer, MidiBuffer &midi) override {
        ScopedNoDenormals noDenormals;
        buffer.clear();
        int n = buffer.getNumSamples();
        if (!engine || !n || buffer.getNumChannels() == 0) {
            midi.clear();
            return;
        }
        if (auto *ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto t = pos->getBpm())
                    bpm = jlimit(30.f, 400.f, (float)*t);
        int cursor = 0;
        auto render = [&](int end) {
            if (end > cursor) {
                pk_render(engine.get(), buffer.getWritePointer(0, cursor), end - cursor);
                cursor = end;
            }
        };
        auto hit = [&](float v) {
            pk_hit(engine.get(), values().data(), bpm, v);
            hits++;
        };
        if (preview.exchange(false))
            hit(1);
        for (auto ev : midi) {
            if (ev.numBytes != 3)
                continue;
            int kind = ev.data[0] & 240;
            if (kind == 144 && ev.data[2]) {
                render(jlimit(cursor, n, ev.samplePosition));
                hit(ev.data[2] / 127.f);
            }
            if (kind == 176 && (ev.data[1] == 120 || ev.data[1] == 123)) {
                render(jlimit(cursor, n, ev.samplePosition));
                pk_reset(engine.get());
            }
        }
        render(n);
        if (buffer.getNumChannels() > 1)
            buffer.copyFrom(1, 0, buffer, 0, 0, n);
        midi.clear();
    }
#include "Storage.h"
    void getStateInformation(MemoryBlock &dest) override {
        auto t = state.copyState();
        t.setProperty("patch", program.load(), nullptr);
        const ScopedLock lock(assetLock);
        writeUi(t);
        for (int i = 0; i < 2; i++) {
            t.setProperty(i ? "extra" : "wave", var(assets.audio[i]), nullptr);
            t.setProperty(i ? "extraName" : "waveName", assets.label[i], nullptr);
        }
        MemoryOutputStream stream(dest, false);
        t.writeToStream(stream);
    }
    void setStateInformation(const void *ptr, int bytes) override {
        if (bytes <= 0)
            return;
        auto t = ValueTree::readFromData(ptr, (size_t)bytes);
        restore(t);
    }
    bool restore(ValueTree t) {
        const ScopedLock guard(assetLock);
        if (!t.hasType("PhosphorKick"))
            return false;
        Assets a;
        for (int i = 0; i < 2; i++) {
            auto key = i ? "extra" : "wave";
            auto data = t.getProperty(key);
            if (auto *block = data.getBinaryData()) {
                if (block->getSize() > 16 * 1024 * 1024)
                    return false;
                a.audio[i] = *block;
            }
            a.label[i] = t.getProperty(i ? "extraName" : "waveName", a.label[i]).toString();
            t.removeProperty(key, nullptr);
        }
        if (!load(std::move(a), rate))
            return false;
        program = jlimit(0, 5, int(t["patch"]));
        patchFile = File();
        readUi(t);
        state.replaceState(t);
        return true;
    }
    const String getName() const override { return "Phosphor Kick"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4; }
    bool hasEditor() const override { return true; }
    AudioProcessorEditor *createEditor() override;
    int getNumPrograms() override { return 6; }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram(int i) override {
        if (!isPositiveAndBelow(i, 6))
            return;
        custom = false;
        program = i;
        for (int j = 0; j < 24; j++) {
            auto *p = state.getParameter(specs[j].id);
            p->setValueNotifyingHost(p->convertTo0to1(presets[i].v[j]));
        }
    }
    const String getProgramName(int i) override { return isPositiveAndBelow(i, 6) ? presets[i].name : ""; }
    void changeProgramName(int, const String &) override {}
};
#include "Editor.h"

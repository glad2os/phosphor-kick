#pragma once
#include "StateReader.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
struct Hit;
extern "C" {
struct Engine;
Engine *pk_new(uint32_t, const void *, size_t, const void *, size_t);
void pk_free(Engine *);
void pk_transfer(Engine *, const Engine *);
void pk_reset(Engine *);
size_t pk_hit(Engine *, const Hit *, float, float, bool);
void pk_render(Engine *, float *, size_t);
}
using Handle = std::unique_ptr<Engine, decltype(&pk_free)>;
struct Spec {
    const char *id;
    const char *unit;
    float min, max, step;
};
// Host IDs, UI indices and both sides of the Rust ABI share one field list.
namespace param {
enum Index {
#define PK_PARAM(field, ...) field,
#include "Parameters.def"
#undef PK_PARAM
    count
};
} // namespace param
inline constexpr int paramCount = param::count;
inline constexpr Spec specs[] = {
#define PK_PARAM(field, ...) {__VA_ARGS__},
#include "Parameters.def"
#undef PK_PARAM
};
using Values = std::array<float, paramCount>;
struct Hit {
#define PK_PARAM(field, ...) float field;
#include "Parameters.def"
#undef PK_PARAM
};
static_assert(sizeof(Hit) == sizeof(float) * paramCount);
inline Hit makeHit(const Values &v) {
    return {
#define PK_PARAM(field, ...) v[param::field],
#include "Parameters.def"
#undef PK_PARAM
    };
}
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
inline constexpr int factoryCount = (int)std::size(presets);
inline juce::String displayValue(int i, float v) {
    if (i == param::quality)
        return juce::String(1 << juce::jlimit(0, 2, juce::roundToInt(v))) + "X";
    if (i == param::sync)
        return v > .5f ? "ON" : "OFF";
    if (i == param::cut && v == 0)
        return "OFF";
    return juce::String(v, i == param::beats     ? 3
                           : specs[i].step < .1f ? 2
                           : specs[i].step < 1   ? 1
                                                 : 0) +
           specs[i].unit;
}
struct Assets {
    juce::MemoryBlock audio[2];
    juce::String label[2] = {"SINE", "NONE"};
    Handle make(int rate) const {
        return Handle(
            pk_new(rate, audio[0].getData(), audio[0].getSize(), audio[1].getData(), audio[1].getSize()),
            pk_free);
    }
};
struct Kick final : juce::AudioProcessor {
    static juce::AudioProcessorValueTreeState::ParameterLayout layout() {
        juce::AudioProcessorValueTreeState::ParameterLayout l;
        for (int i = 0; i < paramCount; i++) {
            auto s = specs[i];
            auto attr = juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                [i](float x, int) { return displayValue(i, x); });
            l.add(std::make_unique<juce::AudioParameterFloat>(
                juce::ParameterID{s.id, 1}, s.id, juce::NormalisableRange<float>(s.min, s.max, s.step),
                presets[0].v[i], attr));
        }
        return l;
    }
    juce::AudioProcessorValueTreeState state{*this, nullptr, "PhosphorKick", layout()};
    std::array<std::atomic<float> *, paramCount> params;
    std::atomic<int> program{0}, hits{0}, revision{0}, rate{48000};
    std::atomic<bool> preview{false}, legacyCut{false};
    std::atomic<int> failures{0};
    std::atomic<float> bpm{120};
    juce::CriticalSection assetLock;
    Assets assets;
    Handle engine{nullptr, pk_free};
    Kick()
        : juce::AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {
        for (int i = 0; i < paramCount; i++)
            params[i] = state.getRawParameterValue(specs[i].id);
    }
    Values values() const {
        Values v;
        for (int i = 0; i < paramCount; i++)
            v[i] = params[i]->load();
        return v;
    }
    bool load(Assets next, int sr) {
        const juce::ScopedLock l(assetLock);
        auto fresh = next.make(sr);
        if (!fresh)
            return false;
        assets = std::move(next);
        {
            const juce::ScopedLock guard(getCallbackLock());
            if (engine)
                pk_transfer(fresh.get(), engine.get());
            engine.swap(fresh);
        }
        rate = sr;
        revision++;
        return true;
    }
    bool change(int slot, const juce::File &f) {
        const juce::ScopedLock l(assetLock);
        Assets next = assets;
        next.audio[slot].reset();
        if (f != juce::File()) {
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
        const juce::ScopedLock l(assetLock);
        const int requested = juce::jlimit(8000, 384000, juce::roundToInt(sr));
        if (!load(assets, requested)) {
            Handle old(nullptr, pk_free);
            const juce::ScopedLock guard(getCallbackLock());
            engine.swap(old);
            rate = requested;
            revision++;
        }
    }
    void releaseResources() override { reset(); }
    void reset() override {
        const juce::ScopedLock guard(getCallbackLock());
        if (engine)
            pk_reset(engine.get());
        preview = false;
    }
    bool isBusesLayoutSupported(const BusesLayout &l) const override {
        return l.getMainInputChannelSet().isDisabled() &&
               (l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo() ||
                l.getMainOutputChannelSet() == juce::AudioChannelSet::mono());
    }
    void processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &midi) override {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        int n = buffer.getNumSamples();
        if (!engine || !n || buffer.getNumChannels() == 0) {
            midi.clear();
            return;
        }
        if (auto *ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto t = pos->getBpm())
                    bpm = juce::jlimit(30.f, 400.f, (float)*t);
        int cursor = 0;
        auto render = [&](int end) {
            if (end > cursor) {
                pk_render(engine.get(), buffer.getWritePointer(0, cursor), end - cursor);
                cursor = end;
            }
        };
        auto hit = [&](float v) {
            auto settings = makeHit(values());
            if (pk_hit(engine.get(), &settings, bpm, v, legacyCut))
                hits++;
            else
                failures++;
        };
        if (preview.exchange(false))
            hit(1);
        for (auto ev : midi) {
            if (ev.numBytes != 3)
                continue;
            int kind = ev.data[0] & 240;
            if (kind == 144 && ev.data[2]) {
                render(juce::jlimit(cursor, n, ev.samplePosition));
                hit(ev.data[2] / 127.f);
            }
            if (kind == 176 && (ev.data[1] == 120 || ev.data[1] == 123)) {
                render(juce::jlimit(cursor, n, ev.samplePosition));
                pk_reset(engine.get());
            }
        }
        render(n);
        if (buffer.getNumChannels() > 1)
            buffer.copyFrom(1, 0, buffer, 0, 0, n);
        midi.clear();
    }
    static constexpr int formatVersion = 2;
    static_assert(paramCount < 31);
    static constexpr int defaultLocks =
        (1 << param::output) | (1 << param::quality) | (1 << param::sync) | (1 << param::beats);
    std::atomic<int> locks{defaultLocks}, zoom{100};
    std::atomic<bool> custom{false}, pitchView{false};
    juce::String patchName;
    juce::File patchFile;
    Values reference{};

    void changed();
    void writeUi(juce::ValueTree &t);
    void readUi(const juce::ValueTree &t);
    bool savePatch(const juce::File &file);
    bool openPatch(const juce::File &file, bool *replaced = nullptr);

    void getStateInformation(juce::MemoryBlock &dest) override {
        auto t = state.copyState();
        t.setProperty("patch", program.load(), nullptr);
        const juce::ScopedLock lock(assetLock);
        writeUi(t);
        for (int i = 0; i < 2; i++) {
            t.setProperty(i ? "extra" : "wave", juce::var(assets.audio[i]), nullptr);
            t.setProperty(i ? "extraName" : "waveName", assets.label[i], nullptr);
        }
        juce::MemoryOutputStream stream(dest, false);
        t.writeToStream(stream);
    }
    void setStateInformation(const void *ptr, int bytes) override {
        if (bytes <= 0)
            return;
        auto t = StateReader::read(ptr, (size_t)bytes);
        restore(t);
    }
    bool restore(juce::ValueTree t, bool *replaced = nullptr) {
        const juce::ScopedLock guard(assetLock);
        if (!t.hasType("PhosphorKick"))
            return false;
        // Rebuild by stable host ID. Unknown fields never reach APVTS.
        Values known = presets[0].v;
        std::array<bool, paramCount> seen{};
        for (auto child : t) {
            if (!child.hasType("PARAM") || !child["id"].isString())
                return false;
            for (int i = 0; i < paramCount; ++i) {
                if (child["id"].toString() != specs[i].id)
                    continue;
                auto value = child["value"];
                if (seen[i] || !(value.isDouble() || value.isInt() || value.isInt64()))
                    return false;
                float x = value;
                if (!std::isfinite(x) || x < specs[i].min - .001f || x > specs[i].max + .001f)
                    return false;
                known[i] = x;
                seen[i] = true;
                break;
            }
        }
        if (std::none_of(seen.begin(), seen.end(), [](bool b) { return b; }))
            return false;
        juce::ValueTree clean("PhosphorKick");
        for (int i = 0; i < paramCount; ++i)
            clean.appendChild(juce::ValueTree("PARAM", {{"id", specs[i].id}, {"value", known[i]}}), nullptr);
        Assets a;
        bool swapped = false;
        for (int i = 0; i < 2; i++) {
            auto key = i ? "extra" : "wave";
            auto data = t.getProperty(key);
            if (!data.isVoid() && !data.isBinaryData())
                return false;
            if (auto *block = data.getBinaryData()) {
                if (block->getSize() > 16 * 1024 * 1024)
                    return false;
                a.audio[i] = *block;
            }
            a.label[i] = t.getProperty(i ? "extraName" : "waveName", a.label[i]).toString();
            swapped |= assets.audio[i].getSize() != 0 && assets.audio[i] != a.audio[i];
        }
        if (!load(std::move(a), rate))
            return false;
        program = juce::jlimit(0, factoryCount - 1, int(t["patch"]));
        patchFile = juce::File();
        readUi(t);
        state.replaceState(clean);
        if (replaced)
            *replaced = swapped;
        return true;
    }
    const juce::String getName() const override { return "Phosphor Kick"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 4; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor *createEditor() override;
    int getNumPrograms() override { return factoryCount; }
    int getCurrentProgram() override { return program; }
    void setCurrentProgram(int i) override {
        if (!juce::isPositiveAndBelow(i, factoryCount))
            return;
        custom = false;
        legacyCut = false;
        program = i;
        for (int j = 0; j < paramCount; j++) {
            auto *p = state.getParameter(specs[j].id);
            p->setValueNotifyingHost(p->convertTo0to1(presets[i].v[j]));
        }
    }
    const juce::String getProgramName(int i) override {
        return juce::isPositiveAndBelow(i, factoryCount) ? presets[i].name : "";
    }
    void changeProgramName(int, const juce::String &) override {}
};

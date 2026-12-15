#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// Validate the small subset of JUCE's ValueTree wire format used by PK11.
// Never let the recursive reader see arrays or unbounded allocation counts.
class StateReader {
    const unsigned char *p, *end;
    int count() {
        if (p == end)
            return -1;
        int n = *p++;
        if (n > 4 || end - p < n)
            return -1;
        unsigned value = 0;
        for (int i = 0; i < n; ++i)
            value |= unsigned(*p++) << (8 * i);
        return value <= INT_MAX ? int(value) : -1;
    }
    bool name() {
        auto z = static_cast<const unsigned char *>(std::memchr(p, 0, std::min<ptrdiff_t>(128, end - p)));
        if (!z || z == p)
            return false;
        while (p < z) {
            auto c = *p++;
            if (c < 32 || c > 126)
                return false;
        }
        ++p;
        return true;
    }
    bool property() {
        if (!name())
            return false;
        int n = count();
        if (n < 1 || n > end - p)
            return false;
        auto data = p;
        p += n;
        switch (*data) {
        case 1:
            return n == 5;
        case 2:
        case 3:
            return n == 1;
        case 4:
        case 6:
            return n == 9;
        case 5:
            return n >= 2 && n <= 4097 && data[n - 1] == 0 &&
                   juce::CharPointer_UTF8::isValidString(reinterpret_cast<const char *>(data + 1), n - 1);
        case 8:
            return n <= 16 * 1024 * 1024 + 1;
        default:
            return false;
        }
    }
    bool node(bool root) {
        if (!name())
            return false;
        int props = count();
        if (props < 0 || props > (root ? 96 : 8))
            return false;
        while (props--)
            if (!property())
                return false;
        int children = count();
        if (!root)
            return children == 0;
        if (children < 1 || children > 96)
            return false;
        while (children--)
            if (!node(false))
                return false;
        return true;
    }

  public:
    static juce::ValueTree read(const void *data, size_t size) {
        if (!data || !size || size > 34 * 1024 * 1024)
            return {};
        auto bytes = static_cast<const unsigned char *>(data);
        StateReader reader(bytes, bytes + size);
        if (!reader.node(true) || reader.p != reader.end)
            return {};
        return juce::ValueTree::readFromData(data, size);
    }

  private:
    StateReader(const unsigned char *start, const unsigned char *stop) : p(start), end(stop) {}
};

#pragma once
#include <stddef.h>
#include <stdint.h>

// Only publish bands for which this Apple80211 adapter has an encoding.
struct ChannelPlan {
    static constexpr unsigned capacity = 256;
    uint16_t mhz[capacity];
    unsigned count = 0, bands = 0;

    static unsigned number(unsigned f) {
        if (f == 2484) return 14;
        if (f >= 2412 && f <= 2472 && (f - 2407) % 5 == 0) return (f - 2407) / 5;
        if (f >= 5005 && f <= 5895 && f % 5 == 0) return (f - 5000) / 5;
        return 0;
    }
    template<class Backend> bool read() {
        count = bands = 0;
        int n = Backend::channels(mhz, capacity);
        if (n < 0 || unsigned(n) > capacity) return false;
        uint32_t seen[7] = {};
        for (int i = 0; i < n; ++i) {
            const unsigned f = mhz[i];
            const unsigned channel = number(f);
            if (!channel) continue;
            // Separate the two channel number spaces (14 + 179 slots).
            const unsigned slot = channel + (f < 2500 ? 0 : 14);
            const uint32_t bit = 1u << (slot % 32);
            if (seen[slot / 32] & bit) continue;
            seen[slot / 32] |= bit;
            mhz[count++] = f;
            bands |= f < 2500 ? 1u : 2u;
        }
        return true;
    }
    const uint16_t *begin() const { return mhz; }
    const uint16_t *end() const { return mhz + count; }
};

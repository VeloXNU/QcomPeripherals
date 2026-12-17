#include "../../iokit/apple80211/ChannelPlan.h"
#include "RadioBackend.h"
#include <cassert>
#include <cstring>
#include <initializer_list>

struct Fixture {
    static inline int result;
    static inline uint16_t values[256];
    static int channels(uint16_t *dest, size_t capacity) {
        if (result > 0 && unsigned(result) <= capacity)
            std::memcpy(dest, values, result * sizeof(*dest));
        return result;
    }
};
using Backend = Station<Fixture>;

int main() {
    ChannelPlan p;
    auto check = [&](std::initializer_list<uint16_t> input,
                     std::initializer_list<uint16_t> expected, unsigned bands) {
        Fixture::result = input.size();
        unsigned i = 0;
        for (auto f : input) Fixture::values[i++] = f;
        assert(p.read<Backend>());
        assert(p.bands == bands && p.count == expected.size());
        i = 0;
        for (auto f : expected) assert(p.mhz[i++] == f);
    };
    check({}, {}, 0);
    check({2412, 5005, 5895, 5895}, {2412, 5005, 5895}, 3);
    check({2412, 2467, 2472, 2484}, {2412, 2467, 2472, 2484}, 1);
    check({5180, 5260, 5765, 5765}, {5180, 5260, 5765}, 2);
    check({5955, 2412, 2412, 5180, 7115, 5180}, {2412, 5180}, 3);
    check({0, 2407, 2413, 4900, 4995, 5000, 5935, 5955, 7115}, {}, 0);
    for (int result : {-1, 257}) {
        Fixture::result = result;
        assert(!p.read<Backend>() && !p.count && !p.bands);
    }
    assert(Backend::channels(nullptr, 1) < 0);
    assert(Backend::channels(p.mhz, 0) < 0);
    assert(ChannelPlan::number(2484) == 14 && ChannelPlan::number(2472) == 13);
    assert(ChannelPlan::number(5765) == 153);
}

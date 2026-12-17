// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "../../chips/ath12k/Firmware.h"
#include "../../chips/qcn9274/Identity.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <vector>

static_assert(WirelessChip::matches(0x110917cb));
static_assert(!WirelessChip::matches(0x110717cb));
using namespace ath12k;

int main(int argc, char **argv) {
    uint8_t storage[41]{};
    auto *bytes = storage + 1;
    memcpy(bytes, "QCOM-ATH12K-FW", 15);
    bytes[16] = 2;
    bytes[20] = 3;
    auto get = [&](size_t length) { return image({bytes, length}, Image::Amss); };
    for (size_t n = 0; n < 28; ++n) assert(!get(n).data);
    assert(get(28).data == bytes + 24 && get(28).size == 3);
    assert(!image({bytes, 28}, Image::M3).data);
    bytes[28] = 2;
    bytes[32] = 3;
    assert(!get(40).data);
    bytes[28] = 99;
    assert(get(40).size == 3);
    memset(bytes+32, 255, 4);
    assert(!get(40).data);
    bytes[0] = 0;
    assert(!get(28).data);
    assert(!image({}, Image::Amss).data);

    if (argc == 2) {
        std::ifstream input(argv[1], std::ios::binary);
        assert(input);
        std::vector<uint8_t> data(std::istreambuf_iterator<char>{input}, {});
        for (auto kind : {Image::Amss, Image::M3, Image::DualMac}) {
            auto v = image({data.data(), data.size()}, kind);
            assert(v.size >= 4 && !memcmp(v.data, "\177ELF", 4));
            std::ofstream out(std::string(argv[1]) + "." + std::to_string(uint32_t(kind)),
                              std::ios::binary);
            out.write(reinterpret_cast<const char *>(v.data), v.size);
            assert(out);
        }
    }
}

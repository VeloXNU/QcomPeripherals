// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>
template<uint16_t Device> struct Ath12kPci {
    static constexpr uint16_t vendor = 0x17cb, device = Device;
    static constexpr bool matches(uint32_t pci) {
        return pci == (uint32_t(device) << 16 | vendor);
    }
};

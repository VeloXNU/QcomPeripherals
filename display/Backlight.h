// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"

namespace peripherals {
// Panel-specific brightness curves and minimum drive belong to the backend.
template<class Panel> struct Backlight {
    static Result set(uint32_t level) {
        if (level > fullScale) return Result::invalid;
        return Panel::setBrightness(static_cast<uint16_t>(level));
    }
};
}

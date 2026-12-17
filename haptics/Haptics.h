// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"

namespace peripherals {
template<class Motor> struct Haptics {
    static Result pulse(uint32_t amplitude, uint32_t durationMs) {
        if (!amplitude || amplitude > fullScale || !durationMs ||
            durationMs > Motor::maxPulseMs) return Result::invalid;
        return Motor::pulse(static_cast<uint16_t>(amplitude), durationMs);
    }
    static Result stop() { return Motor::stop(); }
};
}

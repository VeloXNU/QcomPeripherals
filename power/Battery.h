// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"

namespace peripherals {
enum class ChargeState { unknown, discharging, charging, full, idle };
struct BatteryStatus {
    uint16_t charge; // 0..fullScale
    uint32_t millivolts;
    ChargeState state;
};
template<class Gauge> struct Battery {
    static Result read(BatteryStatus& status) {
        BatteryStatus next{};
        auto result = Gauge::read(next);
        if (result != Result::ok) return result;
        if (next.charge > fullScale) return Result::ioError;
        status = next;
        return Result::ok;
    }
};
}

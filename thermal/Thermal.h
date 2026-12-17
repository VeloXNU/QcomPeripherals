// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"

namespace peripherals {

enum class ThermalZone : uint8_t {
    cpu = 0,
    cpuss = 1,
    gpu = 2,
    ddr = 3,
    nsp = 4,
    aoss = 5,
    modem = 6,
    other = 7,
    count = 8
};

struct ThermalReading {
    int32_t millicelsius;
    bool valid;
};

struct ThermalSummary {
    uint32_t activeSensors;
    int32_t peakMillicelsius;
    int32_t zoneMaxMillicelsius[static_cast<size_t>(ThermalZone::count)];
};

template<class Hardware>
struct ThermalController {
    static Result readSummary(ThermalSummary &summary) {
        ThermalSummary next{};
        Result r = Hardware::sample(next);
        if (r != Result::ok) return r;
        if (!next.activeSensors) return Result::ioError;
        summary = next;
        return Result::ok;
    }
};

} // namespace peripherals

// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"

namespace peripherals {
struct Acceleration { int32_t x, y, z; }; // micrometers/s²
struct AngularVelocity { int32_t x, y, z; }; // microradians/s
struct AmbientLight { uint32_t millilux; };
struct Proximity { bool near; };

template<class Value> struct Sample {
    uint64_t monotonicNs;
    Value value;
};
template<class Chip, class Value> struct Sensor {
    static Result enable(uint32_t periodUs) {
        if (!periodUs) return Result::invalid;
        return Chip::enable(periodUs);
    }
    static Result read(Sample<Value>& sample) { return Chip::read(sample); }
    static Result disable() { return Chip::disable(); }
};
}

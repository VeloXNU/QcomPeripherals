// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"
#include <stddef.h>

namespace peripherals {

enum class PeripheralKind : uint8_t {
    wifi,
    bluetooth,
    audio,
    sensor,
    battery,
    backlight,
    haptics,
    thermal,
    fingerprint
};

enum class PeripheralState : uint8_t {
    uninitialized,
    probing,
    ready,
    degraded,
    failed,
    disabled
};

struct PeripheralStatus {
    PeripheralKind kind;
    PeripheralState state;
    Result lastResult;
    const char *name;
    const char *chip;
    int32_t detail;
};

template<size_t Capacity>
class PeripheralRegistry {
    static_assert(Capacity > 0, "PeripheralRegistry requires non-zero capacity");

    PeripheralStatus entries_[Capacity]{};
    size_t count_ = 0;

    int indexOf(PeripheralKind kind) const {
        for (size_t i = 0; i < count_; ++i) {
            if (entries_[i].kind == kind) return static_cast<int>(i);
        }
        return -1;
    }

public:
    constexpr size_t capacity() const { return Capacity; }
    size_t count() const { return count_; }

    const PeripheralStatus *at(size_t index) const {
        if (index >= count_) return nullptr;
        return &entries_[index];
    }

    const PeripheralStatus *find(PeripheralKind kind) const {
        int idx = indexOf(kind);
        return idx >= 0 ? &entries_[idx] : nullptr;
    }

    Result registerSlot(PeripheralKind kind, const char *name, const char *chip) {
        if (!name || !name[0] || !chip || !chip[0]) return Result::invalid;
        if (indexOf(kind) >= 0) return Result::busy;
        if (count_ >= Capacity) return Result::unavailable;
        entries_[count_++] = PeripheralStatus{
            kind,
            PeripheralState::uninitialized,
            Result::ok,
            name,
            chip,
            0,
        };
        return Result::ok;
    }

    Result update(PeripheralKind kind, PeripheralState state, Result result, int32_t detail = 0) {
        int idx = indexOf(kind);
        if (idx < 0) return Result::unavailable;
        entries_[idx].state = state;
        entries_[idx].lastResult = result;
        entries_[idx].detail = detail;
        return Result::ok;
    }
};

} // namespace peripherals

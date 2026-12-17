// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>
namespace radio {
struct PciePins { unsigned enable, status, reset; };
struct UartPins { unsigned base, rx, enable, status; };
struct Model {
    PciePins wlan;
    UartPins bluetooth;
    uint32_t pllEnable;
    constexpr bool valid() const {
        return bluetooth.rx == bluetooth.base + 3 &&
               bluetooth.enable != wlan.enable && bluetooth.status != wlan.status &&
               wlan.enable != wlan.reset && bluetooth.enable != bluetooth.status;
    }
};
}

// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>

namespace peripherals {
// Translate to the target OS error domain only at the adapter boundary.
enum class Result { ok, invalid, unsupported, busy, unavailable, ioError };
constexpr uint16_t fullScale = 10000; // hundredths of one percent
}

// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>

// Mach ticks per PCM frame in Q32.32. XNU does not link compiler-rt's
// 128-bit division routine. Split the quotient before scaling the remainder.
static inline uint64_t qp_ticks_q32(uint32_t numer, uint32_t denom, uint32_t rate) {
    if (!numer || !denom || !rate) return 0;
    const uint64_t ticks = UINT64_C(1000000000) * denom;
    const uint64_t divisor = (uint64_t)rate * numer;
    uint64_t result = ticks / divisor;
    if (result > UINT32_MAX) return 0;
    uint64_t rem = ticks % divisor;
    for (unsigned i = 0; i < 32; ++i) {
        result <<= 1;
        if (rem >= divisor - rem) {
            rem -= divisor - rem;
            ++result;
        } else rem += rem;
    }
    return result;
}

static inline uint64_t qp_elapsed_frames(uint64_t ns, uint32_t rate) {
    const uint64_t second = 1000000000;
    return ns / second * rate + (ns % second) * rate / second;
}

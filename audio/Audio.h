// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include "Peripheral.h"
#include <stddef.h>

namespace peripherals {
struct PcmFormat {
    uint32_t sampleRateHz;
    uint16_t channels;
    uint16_t bytesPerSample; // packed or padded storage
    constexpr bool validBuffer(size_t bytes) const {
        return sampleRateHz && channels && bytesPerSample && bytes &&
               bytes % (size_t(channels) * bytesPerSample) == 0;
    }
};
enum class AudioPath { microphone, speaker };

// Codec owns route and clock arbitration. DMA backends own data movement.
// Buffers contain complete interleaved frames and are borrowed during the call.
template<class Chip> struct Codec {
    static Result start(AudioPath path, PcmFormat format) {
        if (!format.sampleRateHz || !format.channels || !format.bytesPerSample)
            return Result::invalid;
        return Chip::start(path, format);
    }
    static Result stop(AudioPath path) { return Chip::stop(path); }
};
template<class Input> struct Microphone {
    static Result capture(PcmFormat format, void *dst, size_t bytes) {
        if (!dst || !format.validBuffer(bytes)) return Result::invalid;
        return Input::capture(format, dst, bytes);
    }
};
template<class Output> struct Speaker {
    static Result play(PcmFormat format, const void *src, size_t bytes) {
        if (!src || !format.validBuffer(bytes)) return Result::invalid;
        return Output::play(format, src, bytes);
    }
};
}

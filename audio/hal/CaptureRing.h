#pragma once
#include "QcomAudioAbi.h"

static inline int readCapture(float *dst, const int16_t *ring, uint64_t t,
                              uint32_t frames, uint64_t written) {
    int miss = 0;
    for (uint32_t i = 0; i < frames; ++i) {
        if (t < written && written - t <= QCOM_AUDIO_RING_FRAMES)
            dst[i] = ring[t % QCOM_AUDIO_RING_FRAMES] / 32768.0f;
        else {
            dst[i] = 0;
            miss = 1;
        }
        if (t != UINT64_MAX) ++t;
    }
    return miss;
}

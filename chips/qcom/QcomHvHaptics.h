/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Qualcomm PMIC SPMI HV-Haptics (qcom,hv-haptics) register codec and Motor adapter.
 * Boards without a physical LRA/ERM motor (e.g., qvanise tablet) configure haptics="none". */
#ifndef QCOM_HV_HAPTICS_H
#define QCOM_HV_HAPTICS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    QCOM_HAP_REG_STATUS1 = 0x0au,
    QCOM_HAP_REG_FIFO_STATUS = 0x0bu,
    QCOM_HAP_REG_AUTO_RES_CFG = 0x45u,
    QCOM_HAP_REG_VMAX_CFG = 0x48u,
    QCOM_HAP_REG_VMAX_HDRM_CFG = 0x4cu,
    QCOM_HAP_REG_PLAY_CFG = 0x50u,
    QCOM_HAP_REG_PLAY_EN = 0x52u,
    QCOM_HAP_REG_FIFO_DATA = 0x56u,

    QCOM_HAP_MAX_AMPLITUDE_MV = 10000u,
    QCOM_HAP_STEP_MV = 32u, /* ~31.25 mV per LSB; integer 32 mV step ceiling */
    QCOM_HAP_MAX_PULSE_MS = 1000u,
    QCOM_HAP_PLAY_EN_BIT = 1u << 7,
    QCOM_HAP_MODE_FIFO = 1u << 0
};

typedef struct {
    uint16_t reg;
    uint8_t val;
} QcomHapticsWrite;

/* Encode a bounded single-shot pulse write sequence (up to 4 SPMI writes).
 * Returns number of writes encoded, or 0 on invalid arguments / disabled board. */
static inline unsigned qcom_haptics_encode_pulse(
    uint16_t amplitude_scale,
    uint32_t duration_ms,
    uint16_t vmax_limit_mv,
    QcomHapticsWrite out[4]) {
    if (!out || !amplitude_scale || !duration_ms || duration_ms > QCOM_HAP_MAX_PULSE_MS || !vmax_limit_mv) {
        return 0u;
    }
    const uint16_t limit = vmax_limit_mv > QCOM_HAP_MAX_AMPLITUDE_MV ? QCOM_HAP_MAX_AMPLITUDE_MV : vmax_limit_mv;
    const uint32_t mv = ((uint32_t)amplitude_scale * limit) / 65535u;
    uint32_t reg_mv = mv / QCOM_HAP_STEP_MV;
    if (reg_mv == 0u) reg_mv = 1u;
    if (reg_mv > 0xffu) reg_mv = 0xffu;

    const uint8_t cycles = (uint8_t)(duration_ms > 255u ? 255u : duration_ms);
    out[0] = (QcomHapticsWrite){QCOM_HAP_REG_VMAX_CFG, (uint8_t)reg_mv};
    out[1] = (QcomHapticsWrite){QCOM_HAP_REG_PLAY_CFG, QCOM_HAP_MODE_FIFO};
    out[2] = (QcomHapticsWrite){QCOM_HAP_REG_FIFO_DATA, cycles};
    out[3] = (QcomHapticsWrite){QCOM_HAP_REG_PLAY_EN, QCOM_HAP_PLAY_EN_BIT};
    return 4u;
}

static inline QcomHapticsWrite qcom_haptics_encode_stop(void) {
    return (QcomHapticsWrite){QCOM_HAP_REG_PLAY_EN, 0u};
}

#ifdef __cplusplus
}

#include "Haptics.h"

namespace peripherals {

template<class SpmiBus, uint16_t MaxMv = 3600u>
struct QcomHvHapticsMotor {
    static constexpr unsigned maxPulseMs = QCOM_HAP_MAX_PULSE_MS;

    static Result pulse(uint16_t amplitude, uint32_t durationMs) {
        QcomHapticsWrite writes[4]{};
        const unsigned count = qcom_haptics_encode_pulse(amplitude, durationMs, MaxMv, writes);
        if (!count) return Result::invalid;
        for (unsigned i = 0; i < count; ++i) {
            Result r = SpmiBus::write8(writes[i].reg, writes[i].val);
            if (r != Result::ok) return r;
        }
        return Result::ok;
    }

    static Result stop() {
        const QcomHapticsWrite w = qcom_haptics_encode_stop();
        return SpmiBus::write8(w.reg, w.val);
    }
};

} // namespace peripherals
#endif

#endif /* QCOM_HV_HAPTICS_H */

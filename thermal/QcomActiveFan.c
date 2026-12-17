/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Active Cooling Fan Controller with 3C hysteresis and stall detection. */
#include "QcomActiveFan.h"
#include <string.h>

void qcom_active_fan_init(qcom_active_fan_t *fan, const qcom_fan_ops_t *ops) {
    if (!fan) return;
    memset(fan, 0, sizeof(*fan));
    fan->mode = FAN_MODE_AUTO;
    if (ops) fan->ops = *ops;
}

void qcom_active_fan_set_mode(qcom_active_fan_t *fan, qcom_fan_mode_t mode) {
    if (!fan) return;
    fan->mode = mode;
}

static uint8_t compute_auto_duty(int32_t temp_mc, uint8_t prev_duty) {
    /* Hysteresis band = 3000 mC (3C) to avoid rapid fan spin-up/down oscillation. */
    if (temp_mc >= 65000) return 100u;
    if (temp_mc >= 55000) return (prev_duty == 100u && temp_mc > 62000) ? 100u : 70u;
    if (temp_mc >= 45000) return (prev_duty >= 70u && temp_mc > 52000) ? 70u : 35u;
    if (prev_duty >= 35u && temp_mc > 42000) return 35u;
    return 0u;
}

uint8_t qcom_active_fan_update(qcom_active_fan_t *fan, int32_t soc_temp_mc) {
    if (!fan) return 0u;
    fan->last_temp_mc = soc_temp_mc;

    uint8_t target = 0u;
    switch (fan->mode) {
    case FAN_MODE_OFF:
        target = 0u;
        break;
    case FAN_MODE_TURBO:
        target = 100u;
        break;
    case FAN_MODE_SILENT:
        target = (soc_temp_mc >= 58000) ? 50u : ((soc_temp_mc >= 48000) ? 25u : 0u);
        break;
    case FAN_MODE_AUTO:
    default:
        target = compute_auto_duty(soc_temp_mc, fan->current_duty_pct);
        break;
    }

    if (fan->ops.set_pwm_pct) {
        fan->ops.set_pwm_pct(fan->ops.ctx, target);
    }
    fan->current_duty_pct = target;

    if (fan->ops.read_rpm) {
        uint32_t rpm = 0u;
        if (fan->ops.read_rpm(fan->ops.ctx, &rpm) == 0) {
            fan->last_rpm = rpm;
            fan->stalled = (target >= 30u && rpm == 0u);
        }
    }
    return target;
}

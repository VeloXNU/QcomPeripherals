/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Active Cooling Fan Controller (e.g., Honor WIN SM8850 internal turbo fan). */
#ifndef QCOM_PERIPHERALS_ACTIVE_FAN_H
#define QCOM_PERIPHERALS_ACTIVE_FAN_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FAN_MODE_AUTO   = 0,
    FAN_MODE_SILENT = 1,
    FAN_MODE_TURBO  = 2,
    FAN_MODE_OFF    = 3,
} qcom_fan_mode_t;

typedef struct {
    int (*set_pwm_pct)(void *ctx, uint8_t duty_pct);
    int (*read_rpm)(void *ctx, uint32_t *out_rpm);
    void *ctx;
} qcom_fan_ops_t;

typedef struct {
    qcom_fan_mode_t mode;
    qcom_fan_ops_t  ops;
    uint8_t         current_duty_pct;
    int32_t         last_temp_mc; /* millidegrees C */
    uint32_t        last_rpm;
    bool            stalled;
} qcom_active_fan_t;

void qcom_active_fan_init(qcom_active_fan_t *fan, const qcom_fan_ops_t *ops);
void qcom_active_fan_set_mode(qcom_active_fan_t *fan, qcom_fan_mode_t mode);
/* Update fan PWM from SoC TSENS temperature (millidegrees C). Returns applied duty 0..100. */
uint8_t qcom_active_fan_update(qcom_active_fan_t *fan, int32_t soc_temp_mc);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_PERIPHERALS_ACTIVE_FAN_H */

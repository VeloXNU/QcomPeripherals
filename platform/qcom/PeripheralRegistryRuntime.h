/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QCOM_PERIPHERAL_REGISTRY_RUNTIME_H
#define QCOM_PERIPHERAL_REGISTRY_RUNTIME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Keep numeric values aligned with peripherals::PeripheralKind / PeripheralState. */
enum {
    QP_KIND_WIFI = 0,
    QP_KIND_BLUETOOTH = 1,
    QP_KIND_AUDIO = 2,
    QP_KIND_SENSOR = 3,
    QP_KIND_BATTERY = 4,
    QP_KIND_BACKLIGHT = 5,
    QP_KIND_HAPTICS = 6,
    QP_KIND_THERMAL = 7,
    QP_KIND_COUNT = 8
};

enum {
    QP_STATE_UNINITIALIZED = 0,
    QP_STATE_PROBING = 1,
    QP_STATE_READY = 2,
    QP_STATE_DEGRADED = 3,
    QP_STATE_FAILED = 4,
    QP_STATE_DISABLED = 5
};

void qp_registry_init_once(void);
void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail);
void qp_registry_log(const char *reason);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_PERIPHERAL_REGISTRY_RUNTIME_H */

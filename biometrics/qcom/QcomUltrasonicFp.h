/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Qualcomm SM8850/SM8650 3D Ultrasonic Under-Display Fingerprint Transport (QBT / GF95xx SPI). */
#ifndef QCOM_PERIPHERALS_QCOM_ULTRASONIC_FP_H
#define QCOM_PERIPHERALS_QCOM_ULTRASONIC_FP_H

#include "../FingerprintCore.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    QCOM_FP_PROTO_QBT_SONIC = 1, /* Qualcomm 3D Sonic / QBT SPI+IPC */
    QCOM_FP_PROTO_GOODIX_US = 2, /* Goodix 3D Ultrasonic (GF95xx) SPI */
} qcom_fp_proto_t;

typedef struct {
    int (*spi_xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len);
    int (*gpio_set)(void *ctx, uint32_t gpio, bool high);
    int (*rail_enable)(void *ctx, bool enable);
    void (*delay_us)(void *ctx, uint32_t us);
    void *ctx;
} qcom_fp_bus_ops_t;

typedef struct {
    qcom_fp_proto_t  proto;
    uint64_t         spi_base;   /* e.g., SM8850 qupv3_1 spi0 = 0x00a80000 */
    uint32_t         irq_gpio;
    uint32_t         reset_gpio;
    uint16_t         frame_w;    /* e.g., 64 or 128 */
    uint16_t         frame_h;    /* e.g., 64 or 128 */
    fp_touch_zone_t  zone;
    qcom_fp_bus_ops_t bus;
    uint32_t         chip_id;
    bool             powered;
} qcom_ultrasonic_fp_t;

/* Probe ultrasonic chip over SPI (power on -> reset pulse -> read chip ID). */
int qcom_ultrasonic_fp_probe(qcom_ultrasonic_fp_t *dev);
void qcom_ultrasonic_fp_shutdown(qcom_ultrasonic_fp_t *dev);

/* Populate fp_sensor_ops_t bound to this Qualcomm ultrasonic transport. */
void qcom_ultrasonic_fp_bind_ops(qcom_ultrasonic_fp_t *dev, fp_sensor_ops_t *ops,
                                 void (*on_event)(void *, const fp_event_t *), void *ev_ctx);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_PERIPHERALS_QCOM_ULTRASONIC_FP_H */

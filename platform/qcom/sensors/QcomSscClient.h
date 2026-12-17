/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* QMI SSC (Sensors Solution Core) client on QRTR service 0x190.
 * Publishes lock-free snapshots of ALS, Accelerometer, Gyroscope, and Magnetometer. */
#ifndef QCOM_SSC_CLIENT_H
#define QCOM_SSC_CLIENT_H

#include <limits.h>
#include <stdint.h>
#include "QcomQrtr.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    QCOM_SSC_STREAM_ALS = 0,
    QCOM_SSC_STREAM_ACCEL = 1,
    QCOM_SSC_STREAM_GYRO = 2,
    QCOM_SSC_STREAM_MAG = 3,
    QCOM_SSC_STREAM_COUNT = 4
};

#define QCOM_SSC_PORT 32u

extern volatile uint32_t native_ssc_diag[8];
extern volatile uint32_t native_ssc_packets;
extern volatile uint32_t native_ssc_counts[QCOM_SSC_STREAM_COUNT];
extern volatile uint32_t native_ssc_values[QCOM_SSC_STREAM_COUNT][3];
extern volatile uint64_t native_ssc_timestamps[QCOM_SSC_STREAM_COUNT];

void qcom_ssc_init(QcomQrtr *router, int enabled);
void qcom_ssc_reset(void);
void qcom_ssc_update(QcomQrtr *router);
void qcom_ssc_receive(void *context, QcomQrtr *q, uint32_t port, uint32_t node,
                      uint32_t from, const uint8_t *data, uint32_t len);

/* Thread-safe lock-free reader + 22G100 HID symbol compatibility. */
int nt01_sensor_snapshot(unsigned stream, unsigned *generation, uint32_t values[3], uint64_t *timestamp);
int nt01_als_ready(void);

/* Fixed-point conversion of IEEE-754 binary32 DSP samples without kernel FP. */
static inline int32_t qcom_ssc_scaled(uint32_t bits, uint32_t numerator, uint32_t denominator) {
    const uint32_t exponent = (bits >> 23) & 255u;
    if (!exponent || exponent == 255u || !denominator) return 0;
    uint64_t value = (uint64_t)((bits & 0x7fffffu) | 0x800000u) * numerator;
    const int shift = (int)exponent - 150;
    if (shift >= 0) {
        if (shift >= 32 || value > ((uint64_t)INT32_MAX * denominator >> shift)) {
            return (bits >> 31) ? -INT32_MAX : INT32_MAX;
        }
        value <<= shift;
    } else {
        const unsigned right = (unsigned)(-shift);
        if (right >= 63 || denominator > (UINT64_MAX >> right)) return 0;
        const uint64_t divisor = (uint64_t)denominator << right;
        value = value / divisor + (value % divisor >= (divisor >> 1) + (divisor & 1u));
        denominator = 1u;
    }
    value /= denominator;
    if (value > INT32_MAX) value = INT32_MAX;
    return (bits >> 31) ? -(int32_t)value : (int32_t)value;
}

#ifdef __cplusplus
}
#endif

#endif /* QCOM_SSC_CLIENT_H */

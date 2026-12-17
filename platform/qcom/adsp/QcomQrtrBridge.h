/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QCOM_QRTR_BRIDGE_H
#define QCOM_QRTR_BRIDGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern volatile int32_t native_qrtr_stats[16];
extern char native_qrtr_text[96];

void qcom_qrtr_bridge_start(int sensors);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_QRTR_BRIDGE_H */

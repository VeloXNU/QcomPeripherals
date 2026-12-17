/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QCOM_SENSOR_RPC_H
#define QCOM_SENSOR_RPC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void qcom_sensor_rpc_register(void);
void qcom_sensor_rpc_start(void);
bool qcom_sensor_rpc_tick(void);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_SENSOR_RPC_H */

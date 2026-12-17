/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QCOM_BLUETOOTH_FIRMWARE_H
#define QCOM_BLUETOOTH_FIRMWARE_H
#include <stddef.h>
#include <stdint.h>
/* stage-bluetooth-firmware.py consumes this exact addon-relative prefix. */
#define QCOM_BT_FIRMWARE_PREFIX "firmware/qca"
#define QCOM_BT_FIRMWARE_ROOT "/private/var/ngpu/" QCOM_BT_FIRMWARE_PREFIX
#ifdef __cplusplus
extern "C" {
#endif
int qcom_bt_firmware_read(const char *name, uint8_t **data, size_t *size);
void qcom_bt_firmware_release(uint8_t *data, size_t size);
#ifdef __cplusplus
}
#endif
#endif

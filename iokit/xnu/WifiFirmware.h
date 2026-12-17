/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QCOM_WIFI_FIRMWARE_H
#define QCOM_WIFI_FIRMWARE_H
#include <stddef.h>
#include <stdint.h>
/* Set from the same chip manifest used to stage the addon. */
#ifndef QCOM_WIFI_FIRMWARE_PREFIX
#error Missing Wi-Fi firmware prefix
#endif
#define QCOM_WIFI_FIRMWARE_ROOT "/private/var/ngpu/" QCOM_WIFI_FIRMWARE_PREFIX
#ifdef __cplusplus
extern "C" {
#endif
int qcom_wifi_firmware_read(const char *name, uint8_t **data, size_t *size);
#ifdef __cplusplus
}
#endif
#endif

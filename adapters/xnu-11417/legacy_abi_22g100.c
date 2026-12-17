/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* ABI forwarding shims required only when linking against prebuilt iPadOS 18 (22G100) static archives. */
#include <stddef.h>
#include <stdint.h>

extern void qcom_wifi_probe(void) __attribute__((weak_import));
extern void qcom_bluetooth_probe(void) __attribute__((weak_import));
extern void qcom_adsp_probe(void) __attribute__((weak_import));
extern void qcom_audio_probe(void) __attribute__((weak_import));
extern void qcom_battery_probe(void) __attribute__((weak_import));
extern void qcom_thermal_probe(void) __attribute__((weak_import));
extern void qcom_thermal_sample(void) __attribute__((weak_import));
extern const void *qcom_audio_diag(void) __attribute__((weak_import));
extern size_t qcom_bluetooth_hci_dump(char *out, size_t capacity, uint64_t *cursor) __attribute__((weak_import));
extern void qcom_charger_pmic_sample(void) __attribute__((weak_import));

void sheng_wifi_probe(void) {
    if (qcom_wifi_probe) qcom_wifi_probe();
}

void sheng_bluetooth_probe(void) {
    if (qcom_bluetooth_probe) qcom_bluetooth_probe();
}

void sheng_adsp_probe(void) {
    if (qcom_adsp_probe) qcom_adsp_probe();
}

void sheng_audio_probe(void) {
    if (qcom_audio_probe) qcom_audio_probe();
}

void sheng_battery_probe(void) {
    if (qcom_battery_probe) qcom_battery_probe();
}

void sheng_thermal_probe(void) {
    if (qcom_thermal_probe) qcom_thermal_probe();
}

void sheng_thermal_sample(void) {
    if (qcom_thermal_sample) qcom_thermal_sample();
}

const void *sheng_audio_diag(void) {
    return qcom_audio_diag ? qcom_audio_diag() : NULL;
}

size_t sheng_bluetooth_hci_dump(char *out, size_t capacity, uint64_t *cursor) {
    return qcom_bluetooth_hci_dump ? qcom_bluetooth_hci_dump(out, capacity, cursor) : 0;
}

void sheng_charger_pmic_sample(void) {
    if (qcom_charger_pmic_sample) qcom_charger_pmic_sample();
}

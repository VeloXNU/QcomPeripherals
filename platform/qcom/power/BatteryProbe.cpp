// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOService.h>
#include <libkern/OSKextLib.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include "PeripheralRegistryRuntime.h"

extern kmod_info_t g_kernel_kmod_info;
extern "C" void qp_battery_static_init(void) __asm__("__GLOBAL__sub_I_QcomBatteryService.cpp");
extern "C" void qcom_battery_start(void);
extern "C" void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail) __attribute__((weak_import));
extern "C" {
volatile int32_t native_battery_stats[16];
}

extern "C" void qcom_battery_probe(void) {
    unsigned enabled = 0, adsp = 0;
    if (!PE_parse_boot_argn("battery", &enabled, sizeof(enabled))) {
        enabled = PE_parse_boot_argn("adsp", &adsp, sizeof(adsp)) && (adsp == 2 || adsp == 3);
    }
    if (!enabled) {
        if (qp_registry_set) qp_registry_set(QP_KIND_BATTERY, QP_STATE_DISABLED, 0, 0);
        return;
    }
    if (native_battery_stats[0]) return;
    if (qp_registry_set) qp_registry_set(QP_KIND_BATTERY, QP_STATE_PROBING, 0, 0);
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {
        native_battery_stats[0] = -10;
        if (qp_registry_set) qp_registry_set(QP_KIND_BATTERY, QP_STATE_FAILED, -10, 0);
        return;
    }
    qp_battery_static_init();
    if (OSMetaClass::postModLoad(handle)) {
        native_battery_stats[0] = -11;
        if (qp_registry_set) qp_registry_set(QP_KIND_BATTERY, QP_STATE_FAILED, -11, 0);
        return;
    }
    qcom_battery_start();
}

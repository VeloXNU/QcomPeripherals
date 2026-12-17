/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "PeripheralRegistryRuntime.h"
#include "PeripheralRegistry.h"

#if defined(KERNEL) || __has_include(<IOKit/IOLib.h>)
#define QP_RUNTIME_KERNEL 1
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#else
#define QP_RUNTIME_KERNEL 0
#include <stdio.h>
#endif

#ifndef QP_CHIP_WIFI
#define QP_CHIP_WIFI "wcn7850"
#endif
#ifndef QP_CHIP_BT
#define QP_CHIP_BT "wcn7850"
#endif
#ifndef QP_PERIPHERAL_SOC_SM8650
#define QP_THERMAL_CHIP "qcom-tsens-sm8550"
#define QP_AUDIO_CHIP "sm8550"
#else
#define QP_THERMAL_CHIP "qcom-tsens-sm8650"
#define QP_AUDIO_CHIP "sm8650-aw882xx-wcd939x"
#endif

namespace {

using namespace peripherals;

PeripheralRegistry<QP_KIND_COUNT> gRegistry;
uint32_t gInitState = 0;

#if QP_RUNTIME_KERNEL
IOLock *gLock = nullptr;
#endif

const char *stateName(PeripheralState st) {
    switch (st) {
    case PeripheralState::uninitialized: return "init";
    case PeripheralState::probing: return "probing";
    case PeripheralState::ready: return "ready";
    case PeripheralState::degraded: return "degraded";
    case PeripheralState::failed: return "failed";
    case PeripheralState::disabled: return "disabled";
    }
    return "unknown";
}

void ensureInitLocked() {
    if (__atomic_load_n(&gInitState, __ATOMIC_ACQUIRE) == 2u) return;
    uint32_t expected = 0u;
    if (__atomic_compare_exchange_n(&gInitState, &expected, 1u, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        gRegistry.registerSlot(PeripheralKind::wifi, "wifi", QP_CHIP_WIFI);
        gRegistry.registerSlot(PeripheralKind::bluetooth, "bt", QP_CHIP_BT);
        gRegistry.registerSlot(PeripheralKind::audio, "audio", QP_AUDIO_CHIP);
        gRegistry.registerSlot(PeripheralKind::battery, "battery", "qcom-pmic-glink");
        gRegistry.registerSlot(PeripheralKind::thermal, "thermal", QP_THERMAL_CHIP);
        gRegistry.registerSlot(PeripheralKind::sensor, "sensor", "adsp-see");
        gRegistry.registerSlot(PeripheralKind::backlight, "backlight", "dpu-dcs");
#ifdef QP_HAPTICS_NONE
        gRegistry.registerSlot(PeripheralKind::haptics, "haptics", "none");
        gRegistry.update(PeripheralKind::haptics, PeripheralState::disabled, Result::unsupported, 0);
#else
        gRegistry.registerSlot(PeripheralKind::haptics, "haptics", "qcom-hv-haptics");
#endif
        /* Platform DPU backlight is brought up by the display stack before late peripheral probes. */
        gRegistry.update(PeripheralKind::backlight, PeripheralState::ready, Result::ok, 0);
        __atomic_store_n(&gInitState, 2u, __ATOMIC_RELEASE);
    } else {
        while (__atomic_load_n(&gInitState, __ATOMIC_ACQUIRE) != 2u) {}
    }
}

const char *slotState(PeripheralKind kind) {
    const PeripheralStatus *st = gRegistry.find(kind);
    return st ? stateName(st->state) : "missing";
}

} // namespace

extern "C" void qp_registry_init_once(void) {
#if QP_RUNTIME_KERNEL
    if (!gLock) gLock = IOLockAlloc();
#endif
    ensureInitLocked();
}

extern "C" void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail) {
    if (kind >= QP_KIND_COUNT || state > QP_STATE_DISABLED) return;
    qp_registry_init_once();
#if QP_RUNTIME_KERNEL
    if (gLock) IOLockLock(gLock);
#endif
    gRegistry.update(
        static_cast<PeripheralKind>(kind),
        static_cast<PeripheralState>(state),
        static_cast<Result>(result),
        detail);
#if QP_RUNTIME_KERNEL
    if (gLock) IOLockUnlock(gLock);
#endif
}

extern "C" void qp_registry_log(const char *reason) {
    qp_registry_init_once();
    const char *tag = (reason && reason[0]) ? reason : "status";
#if QP_RUNTIME_KERNEL
    IOLog("QP_REGISTRY reason=%s wifi=%s bt=%s audio=%s battery=%s thermal=%s sensor=%s backlight=%s haptics=%s\n",
          tag,
          slotState(PeripheralKind::wifi),
          slotState(PeripheralKind::bluetooth),
          slotState(PeripheralKind::audio),
          slotState(PeripheralKind::battery),
          slotState(PeripheralKind::thermal),
          slotState(PeripheralKind::sensor),
          slotState(PeripheralKind::backlight),
          slotState(PeripheralKind::haptics));
#else
    printf("QP_REGISTRY reason=%s wifi=%s bt=%s audio=%s battery=%s thermal=%s sensor=%s backlight=%s haptics=%s\n",
           tag,
           slotState(PeripheralKind::wifi),
           slotState(PeripheralKind::bluetooth),
           slotState(PeripheralKind::audio),
           slotState(PeripheralKind::battery),
           slotState(PeripheralKind::thermal),
           slotState(PeripheralKind::sensor),
           slotState(PeripheralKind::backlight),
           slotState(PeripheralKind::haptics));
#endif
}

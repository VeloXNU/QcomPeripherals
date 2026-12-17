// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only TSENS v2 thermal sensor monitor for SM8650 / SM8550.
// Maps TM and SROT windows read-only (zero writes, zero interrupts) and reports
// live die group temperatures (millidegrees Celsius) plus registry state.
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IODeviceMemory.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include "QcomTsensV2.h"
#include "PeripheralRegistryRuntime.h"

extern "C" {
void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail) __attribute__((weak_import));
void qp_registry_log(const char *reason) __attribute__((weak_import));

volatile uint32_t native_thermal_info[9];
volatile int32_t native_thermal_mc[QCOM_TSENS_CONTROLLERS][QCOM_TSENS_MAX_SENSORS];
volatile uint32_t native_thermal_over[QCOM_TSENS_CONTROLLERS];
volatile int32_t native_thermal_now[QCOM_TSENS_GROUPS];
volatile int32_t native_thermal_peak[QCOM_TSENS_GROUPS];

void qcom_thermal_probe(void);
void qcom_thermal_sample(void);
}

namespace {

struct Window {
    IOMemoryMap *map;
    volatile uint32_t *va;
};

Window gTm[QCOM_TSENS_CONTROLLERS];
Window gSrot[QCOM_TSENS_CONTROLLERS];
uint32_t gCtrl[QCOM_TSENS_CONTROLLERS];
const QcomTsensSocConfig *gCfg = nullptr;
bool gReady = false;
volatile uint8_t gBusy = 0;
unsigned gPeriodMs = 5000;
int32_t gPeakSinceLog = QCOM_TSENS_NONE;

bool mapWindow(Window &w, uint64_t base) {
    IODeviceMemory *memory = IODeviceMemory::withRange(base, QCOM_TSENS_WINDOW_BYTES);
    w.map = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    if (memory) memory->release();
    w.va = w.map ? reinterpret_cast<volatile uint32_t *>(w.map->getVirtualAddress()) : nullptr;
    return w.va != nullptr;
}

uint32_t rd(const Window &w, uint32_t reg) {
    return w.va[reg / 4u];
}

int32_t groupOrZero(const int32_t *arr, unsigned grp) {
    return arr[grp] == QCOM_TSENS_NONE ? -999999 : arr[grp];
}

void logSample(const QcomTsensSummary &sum) {
    IOLog("QP_THERMAL soc=%s n=%u v=%x/%x/%x active=%u cpu=%d gpu=%d cpuss=%d ddr=%d nsp=%d aoss=%d peak=%d over=%x/%x/%x\n",
          gCfg->soc_name,
          native_thermal_info[1],
          native_thermal_info[3],
          native_thermal_info[4],
          native_thermal_info[5],
          sum.active_sensors,
          groupOrZero(sum.group_max, QCOM_TSENS_GROUP_CPU),
          groupOrZero(sum.group_max, QCOM_TSENS_GROUP_GPU),
          groupOrZero(sum.group_max, QCOM_TSENS_GROUP_CPUSS),
          groupOrZero(sum.group_max, QCOM_TSENS_GROUP_DDR),
          groupOrZero(sum.group_max, QCOM_TSENS_GROUP_NSP),
          groupOrZero(sum.group_max, QCOM_TSENS_GROUP_AOSS),
          sum.peak_mc == QCOM_TSENS_NONE ? -999999 : sum.peak_mc,
          native_thermal_over[0],
          native_thermal_over[1],
          native_thermal_over[2]);
}

void sampleOnce(bool forceLog) {
    int32_t mc[QCOM_TSENS_CONTROLLERS][QCOM_TSENS_MAX_SENSORS];
    for (unsigned c = 0; c < QCOM_TSENS_CONTROLLERS; ++c) {
        uint32_t upper = 0, critical = 0;
        const unsigned count = gCfg->sensor_count[c] <= QCOM_TSENS_MAX_SENSORS ? gCfg->sensor_count[c] : QCOM_TSENS_MAX_SENSORS;
        for (unsigned s = 0; s < QCOM_TSENS_MAX_SENSORS; ++s) {
            mc[c][s] = QCOM_TSENS_NONE;
            native_thermal_mc[c][s] = QCOM_TSENS_NONE;
            if (s >= count || !qcom_tsens_sensor_enabled(gCtrl[c], s)) continue;
            uint32_t status[QCOM_TSENS_READ_TRIES];
            unsigned reads = 0;
            do {
                status[reads] = rd(gTm[c], QCOM_TSENS_TM_STATUS + 4u * s);
            } while (!(status[reads++] & QCOM_TSENS_STATUS_VALID) && reads < QCOM_TSENS_READ_TRIES);
            int32_t val = QCOM_TSENS_NONE;
            if (qcom_tsens_pick(status, reads, &val)) {
                mc[c][s] = val;
                native_thermal_mc[c][s] = val;
            }
            const uint32_t flags = (status[reads - 1] >> QCOM_TSENS_STATUS_FLAGS_SHIFT) & QCOM_TSENS_STATUS_FLAGS_MASK;
            if (flags & 0x4u) upper |= 1u << s;
            if (flags & 0x18u) critical |= 1u << s;
        }
        native_thermal_over[c] = upper | (critical << 16);
    }
    QcomTsensSummary sum{};
    qcom_tsens_summarize(gCfg, mc, &sum);
    for (unsigned g = 0; g < QCOM_TSENS_GROUPS; ++g) {
        native_thermal_now[g] = sum.group_max[g];
        if (sum.group_max[g] != QCOM_TSENS_NONE &&
            (native_thermal_peak[g] == QCOM_TSENS_NONE || sum.group_max[g] > native_thermal_peak[g])) {
            native_thermal_peak[g] = sum.group_max[g];
        }
    }
    const uint32_t count = ++native_thermal_info[1];
    native_thermal_info[0] = 2;
    const bool peakJump = sum.peak_mc != QCOM_TSENS_NONE &&
                          (gPeakSinceLog == QCOM_TSENS_NONE || sum.peak_mc >= gPeakSinceLog + 2000);
    if (forceLog || count <= 3 || (count % 6u) == 0 || peakJump) {
        if (sum.peak_mc != QCOM_TSENS_NONE && (gPeakSinceLog == QCOM_TSENS_NONE || sum.peak_mc > gPeakSinceLog)) {
            gPeakSinceLog = sum.peak_mc;
        }
        logSample(sum);
    }
    if (count == 1 && qp_registry_set) {
        qp_registry_set(QP_KIND_THERMAL, sum.active_sensors ? QP_STATE_READY : QP_STATE_DEGRADED,
                        sum.active_sensors ? 0 : -5, sum.peak_mc == QCOM_TSENS_NONE ? 0 : sum.peak_mc);
        if (qp_registry_log) qp_registry_log("thermal");
    }
}

void samplerThread(void *, wait_result_t) {
    thread_set_thread_name(current_thread(), "qp-thermal");
    for (;;) {
        IOSleep(gPeriodMs);
        qcom_thermal_sample();
    }
}

} // namespace

extern "C" void qcom_thermal_sample(void) {
    if (!gReady || __atomic_test_and_set(&gBusy, __ATOMIC_ACQUIRE)) return;
    sampleOnce(false);
    __atomic_clear(&gBusy, __ATOMIC_RELEASE);
}

extern "C" void qcom_thermal_probe(void) {
    unsigned enabled = 1;
    unsigned periodMs = 5000;
    PE_parse_boot_argn("thermal", &enabled, sizeof(enabled));
    PE_parse_boot_argn("thermal-ms", &periodMs, sizeof(periodMs));
    if (!enabled) {
        if (qp_registry_set) qp_registry_set(QP_KIND_THERMAL, QP_STATE_DISABLED, 0, 0);
        return;
    }
    if (gReady || native_thermal_info[0]) return;
    gPeriodMs = periodMs < 500u ? 500u : periodMs;
    native_thermal_info[2] = (enabled & 0xffu) | (gPeriodMs << 8);
    gCfg = qcom_tsens_default_config();

    for (unsigned g = 0; g < QCOM_TSENS_GROUPS; ++g) {
        native_thermal_now[g] = QCOM_TSENS_NONE;
        native_thermal_peak[g] = QCOM_TSENS_NONE;
    }
    for (unsigned c = 0; c < QCOM_TSENS_CONTROLLERS; ++c) {
        if (!mapWindow(gTm[c], gCfg->tm_base[c])) {
            native_thermal_info[0] = 0x10u + c;
            if (qp_registry_set) qp_registry_set(QP_KIND_THERMAL, QP_STATE_FAILED, -12, (int32_t)(0x10u + c));
            return;
        }
        if (!mapWindow(gSrot[c], gCfg->srot_base[c])) {
            native_thermal_info[0] = 0x13u + c;
            if (qp_registry_set) qp_registry_set(QP_KIND_THERMAL, QP_STATE_FAILED, -12, (int32_t)(0x13u + c));
            return;
        }
        native_thermal_info[3u + c] = rd(gSrot[c], QCOM_TSENS_SROT_VERSION);
        gCtrl[c] = rd(gSrot[c], QCOM_TSENS_SROT_CTRL);
        native_thermal_info[6u + c] = gCtrl[c];
    }
    native_thermal_info[0] = 1;
    gReady = true;
    sampleOnce(true);

    thread_t thread = nullptr;
    if (kernel_thread_start(samplerThread, nullptr, &thread) == KERN_SUCCESS) {
        thread_deallocate(thread);
    }
}

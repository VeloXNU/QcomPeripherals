// SPDX-License-Identifier: BSD-2-Clause-Patent
// Coordinates ADSP QRTR + Service Locator + SSC Sensors + FastRPC on AdspProbe's thread.
#include <IOKit/IOLib.h>
#include <mach/mach_time.h>
#include <kern/clock.h>
#include <pexpert/pexpert.h>
#include <string.h>
#include "PeripheralRegistryRuntime.h"
#include "QcomSensorRpc.h"

extern "C" {
#include "QcomQrtrBridge.h"
#include "QcomSscClient.h"
}

extern "C" void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail) __attribute__((weak_import));
extern "C" void qp_registry_log(const char *reason) __attribute__((weak_import));

namespace {

bool gQrtrEnabled = false;
bool gSensorsEnabled = false;
bool gRegistryReported = false;
int32_t gLastServices = -1;
uint32_t gLastSscDiag[8] = {};
unsigned gGen[QCOM_SSC_STREAM_COUNT] = {};
uint64_t gNextLogMs[QCOM_SSC_STREAM_COUNT] = {};

uint64_t nowMs() {
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / 1000000ULL;
}

} // namespace

extern "C" void qp_adsp_register_clients(unsigned mode) {
    if (mode != 3u) return;
    unsigned sensors = 1u;
    PE_parse_boot_argn("sensors", &sensors, sizeof(sensors));
    gQrtrEnabled = true;
    gSensorsEnabled = (sensors != 0u);
    if (!gSensorsEnabled && qp_registry_set) {
        qp_registry_set(QP_KIND_SENSOR, QP_STATE_DISABLED, 0, 0);
    } else if (gSensorsEnabled && qp_registry_set) {
        qp_registry_set(QP_KIND_SENSOR, QP_STATE_PROBING, 0, 0);
    }
    /* Always start IPCRTR Service Locator for charger_pd (Battery) and audio/sensors. */
    qcom_qrtr_bridge_start(gSensorsEnabled ? 1 : 0);
#if !defined(QP_SENSORS_FASTRPC) || QP_SENSORS_FASTRPC
    if (gSensorsEnabled) qcom_sensor_rpc_register();
#endif
}

extern "C" void qp_adsp_post_start(void) {
#if !defined(QP_SENSORS_FASTRPC) || QP_SENSORS_FASTRPC
    if (gSensorsEnabled) qcom_sensor_rpc_start();
#endif
}

extern "C" bool qp_adsp_poll_clients(void) {
    bool fast = false;
    if (gQrtrEnabled && gLastServices != native_qrtr_stats[9]) {
        gLastServices = native_qrtr_stats[9];
        IOLog("QP_QRTR stage=%d node=%d svcs=%d text=%s\n",
              native_qrtr_stats[0], native_qrtr_stats[8], gLastServices, native_qrtr_text);
    }
    if (!gSensorsEnabled) return false;

    if (memcmp(gLastSscDiag, const_cast<const uint32_t *>(native_ssc_diag), sizeof(gLastSscDiag))) {
        memcpy(gLastSscDiag, const_cast<const uint32_t *>(native_ssc_diag), sizeof(gLastSscDiag));
        IOLog("QP_SSC lookup=%u sub=%u ack=%u status=0x%x types=0x%x found=0x%x reason=0x%x event=%u\n",
              gLastSscDiag[0], gLastSscDiag[1], gLastSscDiag[2], gLastSscDiag[3],
              gLastSscDiag[4], gLastSscDiag[5], gLastSscDiag[6], gLastSscDiag[7]);
    }

#if !defined(QP_SENSORS_FASTRPC) || QP_SENSORS_FASTRPC
    fast |= qcom_sensor_rpc_tick();
#endif

    const uint64_t t = nowMs();
    for (unsigned s = 0; s < QCOM_SSC_STREAM_COUNT; ++s) {
        uint32_t vals[3] = {0, 0, 0};
        uint64_t ts = 0;
        if (!nt01_sensor_snapshot(s, &gGen[s], vals, &ts)) continue;
        if (t < gNextLogMs[s]) continue;
        gNextLogMs[s] = t + 10000ULL;

        static const char *const names[QCOM_SSC_STREAM_COUNT] = {"als", "accel", "gyro", "mag"};
        const int32_t x = qcom_ssc_scaled(vals[0], 1000u, 1u);
        const int32_t y = (s > 0) ? qcom_ssc_scaled(vals[1], 1000u, 1u) : 0;
        const int32_t z = (s > 0) ? qcom_ssc_scaled(vals[2], 1000u, 1u) : 0;
        IOLog("QP_SENSOR stream=%s n=%u cnt=%u ts=%llu v=%d,%d,%d\n",
              names[s], gGen[s] / 2u, native_ssc_counts[s], (unsigned long long)ts, x, y, z);

        if (!gRegistryReported && qp_registry_set) {
            gRegistryReported = true;
            qp_registry_set(QP_KIND_SENSOR, QP_STATE_READY, 0, (int32_t)native_ssc_diag[5]);
            if (qp_registry_log) qp_registry_log("sensors");
        }
    }
    return fast;
}

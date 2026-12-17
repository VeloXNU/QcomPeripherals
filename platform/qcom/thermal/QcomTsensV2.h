/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Parameterized Qualcomm TSENS v2 register layout and SoC zone tables (SM8550, SM8650). */
#ifndef QCOM_TSENS_V2_H
#define QCOM_TSENS_V2_H

#include <limits.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    QCOM_TSENS_CONTROLLERS = 3u,
    QCOM_TSENS_MAX_SENSORS = 16u,
    QCOM_TSENS_TM_STATUS = 0xa0u, /* + 4 * sensor */
    QCOM_TSENS_STATUS_TEMP_MASK = 0xfffu,
    QCOM_TSENS_STATUS_VALID = 1u << 21,
    QCOM_TSENS_STATUS_FLAGS_SHIFT = 16u,
    QCOM_TSENS_STATUS_FLAGS_MASK = 0x1fu,
    QCOM_TSENS_SROT_VERSION = 0x0u,
    QCOM_TSENS_SROT_CTRL = 0x4u,
    QCOM_TSENS_CTRL_ENABLE = 1u << 0,
    QCOM_TSENS_CTRL_SENSOR_SHIFT = 3u,
    QCOM_TSENS_WINDOW_BYTES = 0x1000u,
    QCOM_TSENS_READ_TRIES = 3u,
    QCOM_TSENS_NONE = INT32_MIN
};

enum {
    QCOM_TSENS_GROUP_CPU = 0,
    QCOM_TSENS_GROUP_CPUSS = 1,
    QCOM_TSENS_GROUP_GPU = 2,
    QCOM_TSENS_GROUP_DDR = 3,
    QCOM_TSENS_GROUP_NSP = 4,
    QCOM_TSENS_GROUP_AOSS = 5,
    QCOM_TSENS_GROUP_MODEM = 6,
    QCOM_TSENS_GROUP_OTHER = 7,
    QCOM_TSENS_GROUPS = 8
};

typedef struct {
    const char *soc_name;
    uint64_t tm_base[QCOM_TSENS_CONTROLLERS];
    uint64_t srot_base[QCOM_TSENS_CONTROLLERS];
    uint8_t sensor_count[QCOM_TSENS_CONTROLLERS];
    uint8_t group_of[QCOM_TSENS_CONTROLLERS][QCOM_TSENS_MAX_SENSORS];
} QcomTsensSocConfig;

typedef struct {
    uint32_t active_sensors;
    int32_t peak_mc;
    int32_t group_max[QCOM_TSENS_GROUPS];
} QcomTsensSummary;

#define QG_(x) QCOM_TSENS_GROUP_##x

/* Verified against qvanise stock SM8650 active.dtb:
 * tsens0@c228000 (15), tsens1@c229000 (16), tsens2@c22a000 (13), SROT 0xc222000..0xc224000. */
static const QcomTsensSocConfig kQcomTsensSm8650 = {
    "sm8650",
    {0x0c228000ULL, 0x0c229000ULL, 0x0c22a000ULL},
    {0x0c222000ULL, 0x0c223000ULL, 0x0c224000ULL},
    {15u, 16u, 13u},
    {
        /* tsens0: aoss-0, cpuss-0..3, cpu-2-0..2 + cpu-1-* */
        {QG_(AOSS), QG_(CPUSS), QG_(CPUSS), QG_(CPUSS), QG_(CPUSS),
         QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU),
         QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU), QG_(OTHER)},
        /* tsens1: aoss-1, cpu-1-2-* / cpu-0-*, nsphvx-0..1, nsphmx-0..3, video, ddr, camera-0..1 */
        {QG_(AOSS), QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU),
         QG_(CPU), QG_(NSP), QG_(NSP), QG_(NSP), QG_(NSP),
         QG_(NSP), QG_(NSP), QG_(OTHER), QG_(DDR), QG_(OTHER), QG_(OTHER)},
        /* tsens2: aoss-2, gpuss-0..7, mdmss-0..3 */
        {QG_(AOSS), QG_(GPU), QG_(GPU), QG_(GPU), QG_(GPU),
         QG_(GPU), QG_(GPU), QG_(GPU), QG_(GPU), QG_(MODEM),
         QG_(MODEM), QG_(MODEM), QG_(MODEM), QG_(OTHER), QG_(OTHER), QG_(OTHER)},
    },
};

static const QcomTsensSocConfig kQcomTsensSm8550 = {
    "sm8550",
    {0x0c271000ULL, 0x0c272000ULL, 0x0c273000ULL},
    {0x0c222000ULL, 0x0c223000ULL, 0x0c224000ULL},
    {16u, 16u, 16u},
    {
        {QG_(AOSS), QG_(CPUSS), QG_(CPUSS), QG_(CPUSS), QG_(CPUSS),
         QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU),
         QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU), QG_(CPU)},
        {QG_(AOSS), QG_(CPU), QG_(CPU), QG_(CPU), QG_(OTHER),
         QG_(OTHER), QG_(OTHER), QG_(OTHER), QG_(OTHER), QG_(DDR),
         QG_(MODEM), QG_(MODEM), QG_(MODEM), QG_(MODEM), QG_(OTHER), QG_(OTHER)},
        {QG_(AOSS), QG_(GPU), QG_(GPU), QG_(GPU), QG_(GPU),
         QG_(GPU), QG_(GPU), QG_(GPU), QG_(GPU), QG_(OTHER),
         QG_(OTHER), QG_(OTHER), QG_(OTHER), QG_(OTHER), QG_(OTHER), QG_(OTHER)},
    },
};

#undef QG_

static inline const QcomTsensSocConfig *qcom_tsens_default_config(void) {
#if defined(QP_THERMAL_SOC_SM8550) && QP_THERMAL_SOC_SM8550
    return &kQcomTsensSm8550;
#else
    return &kQcomTsensSm8650;
#endif
}

static inline int32_t qcom_tsens_status_mc(uint32_t status) {
    const uint32_t field = status & QCOM_TSENS_STATUS_TEMP_MASK;
    const int32_t tenths = (field & 0x800u) ? (int32_t)field - 0x1000 : (int32_t)field;
    return tenths * 100;
}

static inline int qcom_tsens_pick(const uint32_t *status, unsigned reads, int32_t *mc) {
    if (!status || !mc) return 0;
    for (unsigned i = 0; i < reads; ++i) {
        if (status[i] & QCOM_TSENS_STATUS_VALID) {
            *mc = qcom_tsens_status_mc(status[i]);
            return 1;
        }
    }
    for (unsigned i = 1; i < reads; ++i) {
        if ((status[i] & QCOM_TSENS_STATUS_TEMP_MASK) == (status[i - 1] & QCOM_TSENS_STATUS_TEMP_MASK)) {
            *mc = qcom_tsens_status_mc(status[i]);
            return 1;
        }
    }
    return 0;
}

static inline int qcom_tsens_sensor_enabled(uint32_t ctrl, unsigned sensor) {
    return sensor < QCOM_TSENS_MAX_SENSORS &&
           (ctrl & QCOM_TSENS_CTRL_ENABLE) != 0u &&
           ((ctrl >> (QCOM_TSENS_CTRL_SENSOR_SHIFT + sensor)) & 1u) != 0u;
}

static inline void qcom_tsens_summarize(
    const QcomTsensSocConfig *cfg,
    const int32_t mc[QCOM_TSENS_CONTROLLERS][QCOM_TSENS_MAX_SENSORS],
    QcomTsensSummary *out) {
    if (!cfg || !out) return;
    out->active_sensors = 0;
    out->peak_mc = QCOM_TSENS_NONE;
    for (unsigned g = 0; g < QCOM_TSENS_GROUPS; ++g) out->group_max[g] = QCOM_TSENS_NONE;
    for (unsigned c = 0; c < QCOM_TSENS_CONTROLLERS; ++c) {
        const unsigned count = cfg->sensor_count[c] <= QCOM_TSENS_MAX_SENSORS ? cfg->sensor_count[c] : QCOM_TSENS_MAX_SENSORS;
        for (unsigned s = 0; s < count; ++s) {
            const int32_t val = mc[c][s];
            if (val == QCOM_TSENS_NONE) continue;
            out->active_sensors++;
            if (out->peak_mc == QCOM_TSENS_NONE || val > out->peak_mc) out->peak_mc = val;
            const unsigned grp = cfg->group_of[c][s];
            if (grp < QCOM_TSENS_GROUPS && (out->group_max[grp] == QCOM_TSENS_NONE || val > out->group_max[grp])) {
                out->group_max[grp] = val;
            }
        }
    }
}

#ifdef __cplusplus
}
#endif

#endif /* QCOM_TSENS_V2_H */

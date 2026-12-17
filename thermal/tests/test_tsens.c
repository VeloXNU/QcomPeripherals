// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include <string.h>
#include "../platform/qcom/thermal/QcomTsensV2.h"

int main(void) {
    assert(strcmp(kQcomTsensSm8650.soc_name, "sm8650") == 0);
    assert(kQcomTsensSm8650.tm_base[0] == 0x0c228000ULL);
    assert(kQcomTsensSm8650.tm_base[1] == 0x0c229000ULL);
    assert(kQcomTsensSm8650.tm_base[2] == 0x0c22a000ULL);
    assert(kQcomTsensSm8650.sensor_count[0] == 15u);
    assert(kQcomTsensSm8650.sensor_count[1] == 16u);
    assert(kQcomTsensSm8650.sensor_count[2] == 13u);

    assert(strcmp(kQcomTsensSm8550.soc_name, "sm8550") == 0);
    assert(kQcomTsensSm8550.tm_base[0] == 0x0c271000ULL);
    assert(kQcomTsensSm8550.sensor_count[0] == 16u);

    // Positive & negative 12-bit tenths of degree sign extension.
    assert(qcom_tsens_status_mc(QCOM_TSENS_STATUS_VALID | 412u) == 41200);
    assert(qcom_tsens_status_mc(QCOM_TSENS_STATUS_VALID | 0xff6u) == -1000); // -1.0 C

    // Pick valid reading first; fall back to two matching consecutive reads.
    const uint32_t valid_second[3] = {100u, QCOM_TSENS_STATUS_VALID | 385u, 400u};
    int32_t mc = 0;
    assert(qcom_tsens_pick(valid_second, 3, &mc) == 1 && mc == 38500);

    const uint32_t stable_pair[3] = {290u, 315u, 315u};
    assert(qcom_tsens_pick(stable_pair, 3, &mc) == 1 && mc == 31500);

    const uint32_t unstable[3] = {290u, 300u, 310u};
    assert(qcom_tsens_pick(unstable, 3, &mc) == 0);

    const uint32_t ctrl = QCOM_TSENS_CTRL_ENABLE | (1u << (QCOM_TSENS_CTRL_SENSOR_SHIFT + 0)) |
                          (1u << (QCOM_TSENS_CTRL_SENSOR_SHIFT + 7));
    assert(qcom_tsens_sensor_enabled(ctrl, 0) == 1);
    assert(qcom_tsens_sensor_enabled(ctrl, 1) == 0);
    assert(qcom_tsens_sensor_enabled(ctrl, 7) == 1);
    assert(qcom_tsens_sensor_enabled(0u, 0) == 0);

    int32_t grid[QCOM_TSENS_CONTROLLERS][QCOM_TSENS_MAX_SENSORS];
    for (unsigned c = 0; c < QCOM_TSENS_CONTROLLERS; ++c)
        for (unsigned s = 0; s < QCOM_TSENS_MAX_SENSORS; ++s)
            grid[c][s] = QCOM_TSENS_NONE;
    grid[0][0] = 35100;  // AOSS
    grid[0][5] = 48700;  // CPU
    grid[1][7] = 43200;  // NSP
    grid[1][13] = 36800; // DDR
    grid[2][2] = 41900;  // GPU

    QcomTsensSummary sum;
    qcom_tsens_summarize(&kQcomTsensSm8650, grid, &sum);
    assert(sum.active_sensors == 5u);
    assert(sum.peak_mc == 48700);
    assert(sum.group_max[QCOM_TSENS_GROUP_CPU] == 48700);
    assert(sum.group_max[QCOM_TSENS_GROUP_GPU] == 41900);
    assert(sum.group_max[QCOM_TSENS_GROUP_DDR] == 36800);
    assert(sum.group_max[QCOM_TSENS_GROUP_NSP] == 43200);
    assert(sum.group_max[QCOM_TSENS_GROUP_AOSS] == 35100);
    assert(sum.group_max[QCOM_TSENS_GROUP_MODEM] == QCOM_TSENS_NONE);
    return 0;
}

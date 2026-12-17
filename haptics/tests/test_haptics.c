// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include "../chips/qcom/QcomHvHaptics.h"

int main(void) {
    QcomHapticsWrite seq[4];

    // Reject zero amplitude, zero/oversized duration, or disabled vmax=0 (e.g. qvanise).
    assert(qcom_haptics_encode_pulse(0, 50, 3600, seq) == 0);
    assert(qcom_haptics_encode_pulse(32768, 0, 3600, seq) == 0);
    assert(qcom_haptics_encode_pulse(32768, QCOM_HAP_MAX_PULSE_MS + 1, 3600, seq) == 0);
    assert(qcom_haptics_encode_pulse(32768, 20, 0, seq) == 0);

    // Valid pulse clamped cleanly to 3600 mV ceiling.
    unsigned n = qcom_haptics_encode_pulse(65535u, 45u, 3600u, seq);
    assert(n == 4u);
    assert(seq[0].reg == QCOM_HAP_REG_VMAX_CFG && seq[0].val == (3600u / QCOM_HAP_STEP_MV));
    assert(seq[1].reg == QCOM_HAP_REG_PLAY_CFG && seq[1].val == QCOM_HAP_MODE_FIFO);
    assert(seq[2].reg == QCOM_HAP_REG_FIFO_DATA && seq[2].val == 45u);
    assert(seq[3].reg == QCOM_HAP_REG_PLAY_EN && seq[3].val == QCOM_HAP_PLAY_EN_BIT);

    // Excessive vmax_limit clamps to 10000 mV / 0xff.
    n = qcom_haptics_encode_pulse(65535u, 500u, 25000u, seq);
    assert(n == 4u);
    assert(seq[0].val == 0xffu);
    assert(seq[2].val == 255u);

    QcomHapticsWrite st = qcom_haptics_encode_stop();
    assert(st.reg == QCOM_HAP_REG_PLAY_EN && st.val == 0u);
    return 0;
}

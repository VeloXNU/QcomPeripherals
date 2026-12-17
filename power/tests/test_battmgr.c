// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include <string.h>
#include "../platform/qcom/power/QcomBattmgr.h"

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int32_t answer_for(QcomBattmgrProfile profile, uint32_t op, uint32_t prop) {
    if (op == QCOM_BATTMGR_OP_BATTERY_GET) {
        if (prop == 0) return 1;        // charging
        if (prop == 2) return 1;        // present
        if (prop == 4) return 7650;     // 76.50% -> 77%
        if (prop == 7) return 4180000;  // 4180 mV
        if (prop == 9) return profile == QcomBattmgrStandard ? 1250000 : -1250000;
        if (prop == (profile == QcomBattmgrStandard ? 12u : 13u)) return 2950; // 29.50 C
        if (prop == (profile == QcomBattmgrStandard ? 14u : 15u)) return 3100000; // 3100 mAh
        if (prop == (profile == QcomBattmgrStandard ? 15u : 16u)) return 18;      // cycles
        if (prop == (profile == QcomBattmgrStandard ? 16u : 17u)) return 4000000; // design
        if (prop == (profile == QcomBattmgrStandard ? 17u : 18u)) return 3950000; // full
    }
    if (op == QCOM_BATTMGR_OP_USB_GET) {
        if (prop == 0) return 1;        // online
        if (prop == 1) return 9000000;  // 9V
        if (prop == 3) return 1500000;  // 1.5A
        if (prop == 6) return 6;        // USB PD
    }
    if (op == QCOM_BATTMGR_OP_BOARD_GET && profile == QcomBattmgrXiaomiDualGauge) {
        if (prop == 0x8a) return 1500;
        if (prop == 0x8b) return 2000;
        if (prop == 0xa6) return 1500;
        if (prop == 0xa7) return 2000; // dual gauge -> 75%
    }
    return 0;
}

int main(void) {
    uint8_t en[QCOM_BATTMGR_ENABLE_BYTES];
    assert(qcom_battmgr_enable_request(en) == QCOM_BATTMGR_ENABLE_BYTES);
    assert(le32(en) == QCOM_BATTMGR_OWNER && le32(en + 8) == QCOM_BATTMGR_OP_REQUEST_NOTIFICATION);

    for (int p = 0; p <= 1; ++p) {
        QcomBattmgrProfile prof = (QcomBattmgrProfile)p;
        QcomBattmgr bm;
        qcom_battmgr_init(&bm, prof);
        qcom_battmgr_refresh(&bm, 1);
        int done = 0;
        for (int iter = 0; iter < 64 && !done; ++iter) {
            uint8_t req[QCOM_BATTMGR_REQUEST_BYTES];
            if (!qcom_battmgr_next(&bm, req)) break;
            uint32_t op = le32(req + 8), prop = le32(req + 16);
            if (prof == QcomBattmgrStandard) assert(op != QCOM_BATTMGR_OP_BOARD_GET);
            uint32_t next_cursor_is_last = bm.cycles_done;
            uint8_t msg[24];
            memset(msg, 0, sizeof msg);
            msg[0] = (uint8_t)QCOM_BATTMGR_OWNER; msg[1] = (uint8_t)(QCOM_BATTMGR_OWNER >> 8);
            msg[2] = (uint8_t)(QCOM_BATTMGR_OWNER >> 16); msg[3] = (uint8_t)(QCOM_BATTMGR_OWNER >> 24);
            msg[4] = QCOM_BATTMGR_TYPE_REQUEST;
            msg[8] = (uint8_t)op;
            msg[12] = (uint8_t)prop;
            int32_t v = answer_for(prof, op, prop);
            uint32_t uv = (uint32_t)v;
            msg[16] = (uint8_t)uv; msg[17] = (uint8_t)(uv >> 8); msg[18] = (uint8_t)(uv >> 16); msg[19] = (uint8_t)(uv >> 24);
            int res = qcom_battmgr_receive(&bm, msg, sizeof msg);
            assert(res == QBmAnswer || res == QBmCycleDone);
            if (res == QBmCycleDone) {
                assert(bm.cycles_done == next_cursor_is_last + 1);
                done = 1;
            }
        }
        assert(done);
        QcomBatterySnapshot s;
        qcom_battmgr_snapshot(&bm, &s);
        assert(s.present == 1);
        assert(s.charge_known == 1);
        assert(s.percent == (prof == QcomBattmgrStandard ? 77 : 75));
        assert(s.voltage_mv == 4180);
        assert(s.current_ma == 1250);
        assert(s.temperature_valid && s.temperature == 2950);
        assert(s.external == 1 && s.charging == 1);
        assert(s.cycles == 18 && s.full_mah == 3950 && s.design_mah == 4000);
        assert(s.adapter_family == 0xe000400au && s.adapter_watts == 14);
    }

    // Timeout skips stuck field and progresses cycle cleanly.
    QcomBattmgr bm;
    qcom_battmgr_init(&bm, QcomBattmgrStandard);
    qcom_battmgr_refresh(&bm, 0);
    uint8_t req[QCOM_BATTMGR_REQUEST_BYTES];
    assert(qcom_battmgr_next(&bm, req) == QCOM_BATTMGR_REQUEST_BYTES);
    qcom_battmgr_timeout(&bm);
    assert(bm.timeouts == 1 && bm.last_timeout == QBmStatus);
    return 0;
}

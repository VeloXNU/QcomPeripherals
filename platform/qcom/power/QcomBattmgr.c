/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "QcomBattmgr.h"

typedef struct {
    uint8_t opcode;
    uint8_t prop_std;
    uint8_t prop_xiaomi;
    uint8_t slow;
} QBmFieldDef;

static const QBmFieldDef kFields[QBmFields] = {
    [QBmStatus]          = {QCOM_BATTMGR_OP_BATTERY_GET, 0,    0,    0},
    [QBmPresent]         = {QCOM_BATTMGR_OP_BATTERY_GET, 2,    2,    0},
    [QBmCapacity]        = {QCOM_BATTMGR_OP_BATTERY_GET, 4,    4,    0},
    [QBmVoltage]         = {QCOM_BATTMGR_OP_BATTERY_GET, 7,    7,    0},
    [QBmCurrent]         = {QCOM_BATTMGR_OP_BATTERY_GET, 9,    9,    0},
    [QBmTemperature]     = {QCOM_BATTMGR_OP_BATTERY_GET, 12,   13,   0},
    [QBmCharge]          = {QCOM_BATTMGR_OP_BATTERY_GET, 14,   15,   0},
    [QBmUsbOnline]       = {QCOM_BATTMGR_OP_USB_GET,     0,    0,    0},
    [QBmUsbType]         = {QCOM_BATTMGR_OP_USB_GET,     6,    6,    0},
    [QBmUsbVoltage]      = {QCOM_BATTMGR_OP_USB_GET,     1,    1,    0},
    [QBmUsbCurrent]      = {QCOM_BATTMGR_OP_USB_GET,     3,    3,    0},
    [QBmTimeToEmpty]     = {QCOM_BATTMGR_OP_BATTERY_GET, 20,   21,   0},
    [QBmTimeToFull]      = {QCOM_BATTMGR_OP_BATTERY_GET, 19,   20,   0},
    [QBmGauge1Remaining] = {QCOM_BATTMGR_OP_BOARD_GET,   0x8a, 0x8a, 0},
    [QBmGauge1Full]      = {QCOM_BATTMGR_OP_BOARD_GET,   0x8b, 0x8b, 0},
    [QBmGauge2Remaining] = {QCOM_BATTMGR_OP_BOARD_GET,   0xa6, 0xa6, 0},
    [QBmGauge2Full]      = {QCOM_BATTMGR_OP_BOARD_GET,   0xa7, 0xa7, 0},
    [QBmFull]            = {QCOM_BATTMGR_OP_BATTERY_GET, 17,   18,   1},
    [QBmDesign]          = {QCOM_BATTMGR_OP_BATTERY_GET, 16,   17,   1},
    [QBmCycles]          = {QCOM_BATTMGR_OP_BATTERY_GET, 15,   16,   1},
    [QBmUsbAdapter]      = {QCOM_BATTMGR_OP_USB_GET,     7,    7,    0},
    [QBmUsbLimit]        = {QCOM_BATTMGR_OP_USB_GET,     5,    5,    0},
    [QBmUsbMax]          = {QCOM_BATTMGR_OP_USB_GET,     4,    4,    0},
    [QBmChargeType]      = {QCOM_BATTMGR_OP_BATTERY_GET, 3,    3,    0},
    [QBmThermalLevel]    = {QCOM_BATTMGR_OP_BATTERY_GET, 10,   10,   0},
    [QBmChargeCurrent]   = {QCOM_BATTMGR_OP_BATTERY_GET, 11,   12,   0},
    [QBmRealType]        = {QCOM_BATTMGR_OP_BOARD_GET,   0x07, 0x07, 0},
    [QBmPowerMax]        = {QCOM_BATTMGR_OP_BOARD_GET,   0x33, 0x33, 0},
    [QBmPdVerified]      = {QCOM_BATTMGR_OP_BOARD_GET,   0x18, 0x18, 0},
    [QBmAuthentic]       = {QCOM_BATTMGR_OP_BOARD_GET,   0x03, 0x03, 1},
    [QBmSlaveAuthentic]  = {QCOM_BATTMGR_OP_BOARD_GET,   0xa5, 0xa5, 1},
    [QBmInputSuspend]    = {QCOM_BATTMGR_OP_BOARD_GET,   0x2a, 0x2a, 0},
};

#define NO_CYCLE 0xffu

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void header(uint8_t *out, uint32_t opcode) {
    put32(out, QCOM_BATTMGR_OWNER);
    put32(out + 4, QCOM_BATTMGR_TYPE_REQUEST);
    put32(out + 8, opcode);
}

static uint8_t field_prop(const QcomBattmgr *b, uint8_t idx) {
    return b->profile == QcomBattmgrStandard ? kFields[idx].prop_std : kFields[idx].prop_xiaomi;
}

static void skip_to_wanted(QcomBattmgr *b) {
    while (b->cursor < QBmFields &&
           ((kFields[b->cursor].slow && !b->slow_due) ||
            (b->profile == QcomBattmgrStandard && kFields[b->cursor].opcode == QCOM_BATTMGR_OP_BOARD_GET))) {
        b->cursor++;
    }
}

static void advance(QcomBattmgr *b) {
    b->in_flight = 0;
    b->cursor++;
    skip_to_wanted(b);
}

static uint32_t wanted_limit(const QcomBattmgr *b, int port) {
    if (!b->sdp_limit_ua) return 0u;
    if (port != 1) return port == 3 ? 1500000u : 0u;
    const uint32_t required = (1u << QBmUsbOnline) | (1u << QBmUsbMax) | (1u << QBmUsbLimit);
    if ((b->valid & required) != required || !b->value[QBmUsbOnline] || b->value[QBmUsbMax] <= 0 ||
        (((b->valid >> QBmInputSuspend) & 1u) && b->value[QBmInputSuspend])) {
        return 0u;
    }
    const uint32_t max = (uint32_t)b->value[QBmUsbMax];
    const uint32_t want = max < b->sdp_limit_ua ? max : b->sdp_limit_ua;
    if (b->profile == QcomBattmgrStandard) {
        const uint32_t controls = (1u << QBmThermalLevel) | (1u << QBmChargeCurrent) |
                                  (1u << QBmVoltage) | (1u << QBmUsbVoltage);
        const int32_t fcc = b->value[QBmThermalLevel];
        if ((b->valid & controls) != controls || fcc <= 0 || fcc > b->value[QBmChargeCurrent] ||
            b->value[QBmVoltage] <= 0 || b->value[QBmUsbVoltage] <= 0 ||
            (int64_t)fcc * b->value[QBmVoltage] < (int64_t)want * b->value[QBmUsbVoltage]) {
            return 0u;
        }
    } else if (((b->valid >> QBmThermalLevel) & 1u) && b->value[QBmThermalLevel] > 0) {
        return 0u;
    }
    return want;
}

static void check_limit(QcomBattmgr *b) {
    const int port = ((b->valid >> QBmUsbAdapter) & 1u) ? b->value[QBmUsbAdapter]
                   : ((b->valid >> QBmUsbType) & 1u) ? b->value[QBmUsbType] : 0;
    if (port != b->limit_port) {
        b->limit_port = port;
        b->limit_tries = 0;
    }
    const uint32_t want = wanted_limit(b, port);
    if (!want || b->limit_tries >= 3) return;
    if (((b->valid >> QBmUsbLimit) & 1u) && b->value[QBmUsbLimit] >= (int32_t)want - 100000) return;
    b->limit_due = want;
}

static int finish(QcomBattmgr *b) {
    if (b->cursor == NO_CYCLE || b->cursor < QBmFields) return 0;
    b->cursor = NO_CYCLE;
    b->cycles_done++;
    check_limit(b);
    if (b->refresh_wanted) {
        const int slow = b->refresh_wanted == 2;
        b->refresh_wanted = 0;
        qcom_battmgr_refresh(b, slow);
    }
    return 1;
}

void qcom_battmgr_init(QcomBattmgr *b, QcomBattmgrProfile profile) {
    for (unsigned i = 0; i < sizeof *b; ++i) ((uint8_t *)b)[i] = 0;
    b->profile = profile;
    b->cursor = NO_CYCLE;
    b->last_timeout = -1;
    b->limit_port = -1;
}

uint32_t qcom_battmgr_enable_request(uint8_t out[QCOM_BATTMGR_ENABLE_BYTES]) {
    header(out, QCOM_BATTMGR_OP_REQUEST_NOTIFICATION);
    put32(out + 12, 0);
    put32(out + 16, 0);
    put32(out + 20, 1);
    put32(out + 24, 100);
    return QCOM_BATTMGR_ENABLE_BYTES;
}

void qcom_battmgr_refresh(QcomBattmgr *b, int slow) {
    if (b->cursor != NO_CYCLE) {
        b->refresh_wanted = 1u + (slow != 0);
        return;
    }
    b->slow_due = (uint8_t)(slow || !(b->valid & (1u << QBmFull)));
    b->cursor = 0;
    b->in_flight = 0;
    skip_to_wanted(b);
}

uint32_t qcom_battmgr_next(QcomBattmgr *b, uint8_t out[QCOM_BATTMGR_REQUEST_BYTES]) {
    if (b->in_flight || b->limit_in_flight) return 0u;
    if (b->limit_due) {
        header(out, QCOM_BATTMGR_OP_USB_SET);
        put32(out + 12, 0);
        put32(out + 16, 5);
        put32(out + 20, b->limit_due);
        b->limit_in_flight = b->limit_due;
        b->limit_due = 0;
        b->limit_tries++;
        return QCOM_BATTMGR_REQUEST_BYTES;
    }
    if (b->cursor == NO_CYCLE || b->cursor >= QBmFields) return 0u;
    header(out, kFields[b->cursor].opcode);
    put32(out + 12, 0);
    put32(out + 16, field_prop(b, b->cursor));
    put32(out + 20, 0);
    b->in_flight = 1;
    return QCOM_BATTMGR_REQUEST_BYTES;
}

void qcom_battmgr_timeout(QcomBattmgr *b) {
    if (b->limit_in_flight) {
        b->limit_in_flight = 0;
        b->limit_result = -60;
        b->timeouts++;
        return;
    }
    if (b->cursor == NO_CYCLE || !b->in_flight) return;
    b->timeouts++;
    b->last_timeout = b->cursor;
    b->valid &= ~(1u << b->cursor);
    advance(b);
    finish(b);
}

int qcom_battmgr_receive(QcomBattmgr *b, const uint8_t *data, uint32_t length) {
    if (length < 12 || le32(data) != QCOM_BATTMGR_OWNER) {
        b->ignored++;
        return QBmIgnored;
    }
    const uint32_t type = le32(data + 4);
    const uint32_t opcode = le32(data + 8);
    if (opcode == QCOM_BATTMGR_OP_NOTIFICATION) {
        b->notifications++;
        qcom_battmgr_refresh(b, 0);
        return QBmNotified;
    }
    if (type != QCOM_BATTMGR_TYPE_REQUEST) {
        b->ignored++;
        return QBmIgnored;
    }
    if (opcode == QCOM_BATTMGR_OP_REQUEST_NOTIFICATION) {
        b->enabled = 1;
        return QBmEnabled;
    }
    if (opcode == QCOM_BATTMGR_OP_USB_SET) {
        if (!b->limit_in_flight || length < 24 || le32(data + 12) != 5u) {
            b->ignored++;
            return QBmIgnored;
        }
        b->limit_result = (int32_t)le32(data + 20);
        if (!b->limit_result) b->limit_sets++;
        b->limit_in_flight = 0;
        qcom_battmgr_refresh(b, 0);
        return QBmAnswer;
    }
    if (b->cursor == NO_CYCLE || b->cursor >= QBmFields || !b->in_flight || length < 24) {
        b->ignored++;
        return QBmIgnored;
    }
    const uint32_t property = le32(data + 12);
    const uint32_t value = le32(data + 16);
    const uint32_t result = le32(data + 20);
    if (opcode != kFields[b->cursor].opcode || property != field_prop(b, b->cursor)) {
        b->ignored++;
        return QBmIgnored;
    }
    b->responses++;
    if (result) {
        b->errors++;
        b->valid &= ~(1u << b->cursor);
    } else {
        b->value[b->cursor] = (int32_t)value;
        b->valid |= 1u << b->cursor;
        b->charge_known |= (1u << b->cursor) & ((1u << QBmStatus) | (1u << QBmUsbOnline));
    }
    advance(b);
    return finish(b) ? QBmCycleDone : QBmAnswer;
}

static uint32_t adapter_family(int type) {
    switch (type) {
    case 1: return 0xe0004000u;
    case 2: return 0xe0004004u;
    case 3: return 0xe0004005u;
    case 5: return 0xe0004009u;
    case 6: case 7: case 8: return 0xe000400au;
    default: return 0xe0004007u;
    }
}

void qcom_battmgr_snapshot(const QcomBattmgr *b, QcomBatterySnapshot *s) {
#define HAS(f) (((b->valid | b->charge_known) >> (f)) & 1u)
#define V(f) (b->value[(f)])
    const int status = HAS(QBmStatus) ? V(QBmStatus) : 0;
    s->present = HAS(QBmPresent) ? V(QBmPresent) != 0 : HAS(QBmCapacity);
    s->external_known = HAS(QBmUsbOnline);
    s->status_known = HAS(QBmStatus);
    s->external = HAS(QBmUsbOnline) && V(QBmUsbOnline) != 0;

    const int gauges = (b->profile == QcomBattmgrXiaomiDualGauge) &&
                       HAS(QBmGauge1Remaining) && HAS(QBmGauge1Full) &&
                       HAS(QBmGauge2Remaining) && HAS(QBmGauge2Full);
    const int64_t remaining = gauges ? (int64_t)(uint32_t)V(QBmGauge1Remaining) + (uint32_t)V(QBmGauge2Remaining) : 0;
    const int64_t full = gauges ? (int64_t)(uint32_t)V(QBmGauge1Full) + (uint32_t)V(QBmGauge2Full) : 0;
    int percent = full > 0 ? (int)((remaining * 100 + full / 2) / full)
                : HAS(QBmCapacity) ? (V(QBmCapacity) + 50) / 100 : 0;
    s->percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    s->charge_known = full > 0 || HAS(QBmCapacity);
    s->charging = s->external && status == 1;
    s->fully_charged = s->external && (status == 4 || s->percent == 100);
    s->critical = s->charge_known && s->present && s->external_known && !s->external && s->percent <= 2;
    s->voltage_mv = HAS(QBmVoltage) ? V(QBmVoltage) / 1000 : 0;
    s->current_ma = HAS(QBmCurrent) ? V(QBmCurrent) / 1000 : 0;
    if (b->profile == QcomBattmgrXiaomiDualGauge) {
        s->current_ma = -s->current_ma;
    }
    s->temperature_valid = HAS(QBmTemperature) && V(QBmTemperature) >= -4000 && V(QBmTemperature) <= 9000;
    s->temperature = s->temperature_valid ? V(QBmTemperature) : 0;
    s->raw_mah = HAS(QBmCharge) ? V(QBmCharge) / 1000 : 0;
    s->full_mah = HAS(QBmFull) ? V(QBmFull) / 1000 : 0;
    s->design_mah = HAS(QBmDesign) ? V(QBmDesign) / 1000 : 0;
    s->cycles = HAS(QBmCycles) ? V(QBmCycles) : 0;
    s->time_to_empty_min = HAS(QBmTimeToEmpty) && V(QBmTimeToEmpty) > 0 && V(QBmTimeToEmpty) < 100 * 3600 ? V(QBmTimeToEmpty) / 60 : -1;
    s->time_to_full_min = HAS(QBmTimeToFull) && V(QBmTimeToFull) > 0 && V(QBmTimeToFull) < 100 * 3600 ? V(QBmTimeToFull) / 60 : -1;
    if (s->external) {
        const int adapter = HAS(QBmUsbAdapter) && V(QBmUsbAdapter) > 0 ? V(QBmUsbAdapter)
                          : HAS(QBmUsbType) ? V(QBmUsbType) : 0;
        s->adapter_family = adapter_family(adapter);
        s->adapter_mv = HAS(QBmUsbVoltage) ? V(QBmUsbVoltage) / 1000 : 0;
        s->adapter_ma = HAS(QBmUsbMax) && V(QBmUsbMax) > 0 ? V(QBmUsbMax) / 1000
                      : HAS(QBmUsbCurrent) ? V(QBmUsbCurrent) / 1000 : 0;
        if (s->adapter_mv < 0) s->adapter_mv = 0;
        if (s->adapter_ma < 0) s->adapter_ma = -s->adapter_ma;
        s->adapter_watts = HAS(QBmPowerMax) && V(QBmPowerMax) > 0 ? V(QBmPowerMax)
                         : (int)(((int64_t)s->adapter_mv * s->adapter_ma + 500000) / 1000000);
    } else {
        s->adapter_family = 0;
        s->adapter_mv = s->adapter_ma = s->adapter_watts = 0;
    }
#undef HAS
#undef V
}

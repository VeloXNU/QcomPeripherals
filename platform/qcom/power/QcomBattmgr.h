/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Universal Qualcomm PMIC GLINK battery manager codec (channel "PMIC_RTR_ADSP_APPS").
 * Supports both standard Qualcomm property IDs (qvanise / SM8650) and dual-fuel-gauge boards. */
#ifndef QCOM_BATTMGR_H
#define QCOM_BATTMGR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_BATTMGR_OWNER 32778u /* battery manager; 32779 is UCSI USB-C port manager */
#define QCOM_BATTMGR_TYPE_REQUEST 1u
#define QCOM_BATTMGR_TYPE_NOTIFY 2u

#define QCOM_BATTMGR_OP_REQUEST_NOTIFICATION 0x04u
#define QCOM_BATTMGR_OP_NOTIFICATION 0x07u
#define QCOM_BATTMGR_OP_BATTERY_GET 0x30u
#define QCOM_BATTMGR_OP_USB_GET 0x32u
#define QCOM_BATTMGR_OP_USB_SET 0x33u
#define QCOM_BATTMGR_OP_BOARD_GET 0x50u

#define QCOM_BATTMGR_REQUEST_BYTES 24u
#define QCOM_BATTMGR_ENABLE_BYTES 28u

typedef enum {
    QcomBattmgrStandard = 0,
    QcomBattmgrXiaomiDualGauge = 1
} QcomBattmgrProfile;

enum {
    QBmStatus = 0,
    QBmPresent,
    QBmCapacity,
    QBmVoltage,
    QBmCurrent,
    QBmTemperature,
    QBmCharge,
    QBmUsbOnline,
    QBmUsbType,
    QBmUsbVoltage,
    QBmUsbCurrent,
    QBmTimeToEmpty,
    QBmTimeToFull,
    QBmGauge1Remaining,
    QBmGauge1Full,
    QBmGauge2Remaining,
    QBmGauge2Full,
    QBmFull,
    QBmDesign,
    QBmCycles,
    QBmUsbAdapter,
    QBmUsbLimit,
    QBmUsbMax,
    QBmChargeType,
    QBmThermalLevel,
    QBmChargeCurrent,
    QBmRealType,
    QBmPowerMax,
    QBmPdVerified,
    QBmAuthentic,
    QBmSlaveAuthentic,
    QBmInputSuspend,
    QBmFields
};

typedef struct {
    QcomBattmgrProfile profile;
    int32_t value[QBmFields];
    uint32_t valid;
    uint32_t charge_known;
    uint8_t cursor, in_flight, enabled, slow_due;
    uint32_t cycles_done, responses, notifications, errors, timeouts, ignored;
    uint32_t refresh_wanted;
    int last_timeout;
    uint32_t sdp_limit_ua;
    int32_t limit_port;
    uint32_t limit_due, limit_in_flight, limit_tries, limit_sets;
    int32_t limit_result;
} QcomBattmgr;

typedef struct {
    int present, external, charging, fully_charged, critical;
    int percent;
    int charge_known;
    int external_known, status_known;
    int voltage_mv, current_ma; /* positive while battery charges */
    int temperature, temperature_valid; /* hundredths of deg C */
    int raw_mah, full_mah, design_mah, cycles;
    int time_to_empty_min, time_to_full_min;
    uint32_t adapter_family;
    int adapter_mv, adapter_ma, adapter_watts;
} QcomBatterySnapshot;

enum {
    QBmIgnored = 0,
    QBmAnswer = 1,
    QBmCycleDone = 2,
    QBmNotified = 3,
    QBmEnabled = 4
};

void qcom_battmgr_init(QcomBattmgr *b, QcomBattmgrProfile profile);
uint32_t qcom_battmgr_enable_request(uint8_t out[QCOM_BATTMGR_ENABLE_BYTES]);
void qcom_battmgr_refresh(QcomBattmgr *b, int slow);
uint32_t qcom_battmgr_next(QcomBattmgr *b, uint8_t out[QCOM_BATTMGR_REQUEST_BYTES]);
void qcom_battmgr_timeout(QcomBattmgr *b);
int qcom_battmgr_receive(QcomBattmgr *b, const uint8_t *data, uint32_t length);
void qcom_battmgr_snapshot(const QcomBattmgr *b, QcomBatterySnapshot *s);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_BATTMGR_H */

/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef QCOM_WCN_POWER_H
#define QCOM_WCN_POWER_H
#ifdef __cplusplus
void publishWlanPower(bool ready);
extern "C" {
#endif
enum { QCOM_WCN_WLAN=0, QCOM_WCN_BLUETOOTH=1 };
/* One ownership vote per radio, idempotent until put. Return positive errno. */
int qcom_wcn_power_get(unsigned radio);
int qcom_wcn_power_put(unsigned radio);
unsigned qcom_wcn_power_owners(void);
#ifdef __cplusplus
}
#endif
#endif

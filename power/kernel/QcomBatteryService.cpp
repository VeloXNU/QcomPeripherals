// SPDX-License-Identifier: BSD-2-Clause-Patent
// iOS IOPMPowerSource backed by Qualcomm PMIC GLINK ("PMIC_RTR_ADSP_APPS").
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/pwr_mgt/IOPM.h>
#include <IOKit/pwr_mgt/IOPMPowerSource.h>
#include <kern/thread.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSSymbol.h>
#include <pexpert/pexpert.h>
#include "PeripheralRegistryRuntime.h"

extern "C" {
#include "QcomAdsp.h"
#include "QcomBattmgr.h"
}

extern "C" QcomAdspChannel *qcom_adsp_channel(const char *, uint32_t, uint32_t, int, const QcomAdspClient *, void *) __attribute__((weak_import));
extern "C" int qcom_adsp_send(QcomAdspChannel *, const void *, uint32_t) __attribute__((weak_import));
extern "C" void qp_registry_set(uint8_t kind, uint8_t state, int32_t result, int32_t detail) __attribute__((weak_import));
extern "C" void qp_registry_log(const char *reason) __attribute__((weak_import));

extern "C" {
extern volatile int32_t native_battery_stats[16];
volatile int32_t native_battery_raw[10];
volatile int32_t native_charger_stats[16];
}

namespace {

constexpr uint32_t kRequestMs = 2000;
constexpr uint32_t kRefreshMs = 30000;
constexpr uint32_t kSlowEvery = 10;
constexpr uint32_t kRing = 16;
constexpr uint32_t kMessage = 560;
constexpr uint64_t kStatusMinIntervalMs = 30000ULL;

uint64_t nowMs() {
    uint64_t ticks = 0, ns = 0;
    clock_get_uptime(&ticks);
    absolutetime_to_nanoseconds(ticks, &ns);
    return ns / 1000000ULL;
}

QcomBattmgrProfile selectedProfile() {
#if defined(QP_BATTMGR_XIAOMI_DUAL_GAUGE) && QP_BATTMGR_XIAOMI_DUAL_GAUGE
    return QcomBattmgrXiaomiDualGauge;
#else
    return QcomBattmgrStandard;
#endif
}

} // namespace

class QcomBattery : public IOPMPowerSource {
    OSDeclareDefaultStructors(QcomBattery)
    IOLock *lock = nullptr;
    struct {
        uint32_t length;
        uint8_t data[kMessage];
    } ring[kRing];
    uint32_t ringHead = 0, ringCount = 0;
    volatile uint32_t channelUp = 0, channelChanged = 0, channelLost = 0;
    bool wasUp = false, published = false;
    uint32_t refreshes = 0;
    uint32_t sdpLimitUa = 0;
    uint32_t ucsiIgnored = 0;
    uint64_t lastPublishMs = 0;
    uint64_t reqDeadlineMs = 0;
    uint64_t nextRefreshMs = 0;
    int lastPercent = -1;
    int lastPresent = -1;
    int lastExternal = -1;
    int lastCharging = -1;
    int lastFull = -1;
    int lastCritical = -1;
    QcomAdspChannel *channel = nullptr;
    QcomBattmgr bm{};

    static void dspState(void *context, int up) {
        QcomBattery *self = static_cast<QcomBattery *>(context);
        IOLockLock(self->lock);
        if (!up) self->channelLost = 1u;
        self->channelUp = up ? 1u : 0u;
        self->channelChanged = 1u;
        IOLockWakeup(self->lock, &self->ringCount, false);
        IOLockUnlock(self->lock);
    }

    static void dspReceive(void *context, const uint8_t *data, uint32_t length) {
        QcomBattery *self = static_cast<QcomBattery *>(context);
        IOLockLock(self->lock);
        if (self->ringCount < kRing && length <= kMessage) {
            auto &slot = self->ring[(self->ringHead + self->ringCount) % kRing];
            memcpy(slot.data, data, length);
            slot.length = length;
            self->ringCount++;
        } else {
            native_battery_stats[14] = native_battery_stats[14] + 1;
        }
        IOLockWakeup(self->lock, &self->ringCount, false);
        IOLockUnlock(self->lock);
    }

    void pump() {
        if (!wasUp || bm.in_flight || bm.limit_in_flight) return;
        bm.sdp_limit_ua = sdpLimitUa;
        uint8_t out[QCOM_BATTMGR_REQUEST_BYTES];
        uint32_t n = qcom_battmgr_next(&bm, out);
        if (!n) return;
        if (qcom_adsp_send(channel, out, n)) {
            native_battery_stats[15] = native_battery_stats[15] + 1;
        }
        reqDeadlineMs = nowMs() + kRequestMs;
    }

    void number(const char *key, int64_t value) {
        const OSSymbol *symbol = OSSymbol::withCString(key);
        OSNumber *n = OSNumber::withNumber((unsigned long long)value, 32);
        if (symbol && n) setPSProperty(symbol, n);
        OSSafeReleaseNULL(n);
        OSSafeReleaseNULL(symbol);
    }

    void flag(const char *key, bool value) {
        const OSSymbol *symbol = OSSymbol::withCString(key);
        if (symbol) setPSProperty(symbol, value ? kOSBooleanTrue : kOSBooleanFalse);
        OSSafeReleaseNULL(symbol);
    }

    void recordRaw() {
        static const uint8_t fields[7] = {
            QBmCapacity, QBmGauge1Remaining, QBmGauge1Full,
            QBmGauge2Remaining, QBmGauge2Full, QBmTemperature, QBmCurrent
        };
        for (unsigned i = 0; i < 7; ++i) {
            native_battery_raw[i] = ((bm.valid >> fields[i]) & 1u) ? bm.value[fields[i]] : -999999;
        }
        native_battery_raw[7] = (int32_t)bm.valid;
        native_battery_raw[8] = bm.last_timeout;
        static const uint8_t charger[13] = {
            QBmUsbOnline, QBmUsbType, QBmUsbAdapter, QBmRealType, QBmUsbLimit, QBmUsbMax,
            QBmUsbVoltage, QBmUsbCurrent, QBmStatus, QBmChargeType, QBmThermalLevel, QBmChargeCurrent, QBmPowerMax
        };
        static const bool milli[13] = {false, false, false, false, true, true, true, true, false, false, false, true, false};
        for (unsigned i = 0; i < 13; ++i) {
            native_charger_stats[i] = ((bm.valid >> charger[i]) & 1u)
                ? (milli[i] ? bm.value[charger[i]] / 1000 : bm.value[charger[i]])
                : -1;
        }
    }

    void publish() {
        QcomBatterySnapshot s{};
        qcom_battmgr_snapshot(&bm, &s);
        const int designMah = (s.design_mah > 0 && s.full_mah > 0 && s.design_mah < s.full_mah / 2)
                            ? s.full_mah
                            : s.design_mah;

        native_battery_stats[1] = s.charge_known ? s.percent : -1;
        native_battery_stats[2] = s.voltage_mv;
        native_battery_stats[3] = s.current_ma;
        native_battery_stats[4] = s.temperature;
        native_battery_stats[5] = s.present | (s.external << 1) | (s.charging << 2) | (s.fully_charged << 3) | (bm.enabled << 4);
        native_battery_stats[10] = ((bm.valid >> QBmUsbType) & 1u) ? bm.value[QBmUsbType] : -1;
        native_battery_stats[11] = s.full_mah;
        native_battery_stats[12] = designMah;
        native_battery_stats[13] = s.cycles;
        recordRaw();

        if (!published && !s.charge_known) return;
        const uint64_t now = nowMs();
        const bool firstPublish = !published;
        const bool stateChanged = firstPublish ||
            s.percent != lastPercent ||
            s.present != lastPresent ||
            s.external != lastExternal ||
            s.charging != lastCharging ||
            s.fully_charged != lastFull ||
            s.critical != lastCritical;
        if (!stateChanged && (now - lastPublishMs) < kStatusMinIntervalMs) return;

        if (s.charge_known || ((bm.valid >> QBmPresent) & 1u)) setBatteryInstalled(s.present);
        if (s.external_known) {
            setExternalConnected(s.external);
            setExternalChargeCapable(s.external);
        }
        if (s.external_known && s.status_known) setIsCharging(s.charging);
        if (s.charge_known) {
            setAtCriticalLevel(s.critical);
            setCurrentCapacity((unsigned)s.percent);
        }
        setMaxCapacity(100);
        setVoltage((unsigned)(s.voltage_mv > 0 ? s.voltage_mv : 0));
        setAmperage(s.current_ma);
        if (s.cycles > 0) setCycleCount((unsigned)s.cycles);
        setTimeRemaining(s.charging ? (s.time_to_full_min >= 0 ? s.time_to_full_min : 0xffff)
                                    : (s.time_to_empty_min >= 0 ? s.time_to_empty_min : 0xffff));
        if (s.external_known && s.status_known) flag("FullyCharged", s.fully_charged);
        number("InstantAmperage", s.current_ma);
        if (s.temperature_valid) number("Temperature", s.temperature);
        if (s.raw_mah > 0) number("AppleRawCurrentCapacity", s.raw_mah);
        if (s.full_mah > 0) {
            number("AppleRawMaxCapacity", s.full_mah);
            number("NominalChargeCapacity", s.full_mah);
        }
        if (designMah > 0) number("DesignCapacity", designMah);

        OSDictionary *adapter = OSDictionary::withCapacity(5);
        if (adapter) {
            OSNumber *family = OSNumber::withNumber(s.adapter_family, 32);
            if (family) {
                adapter->setObject(kIOPMPSAdapterDetailsFamilyKey, family);
                family->release();
            }
            if (s.external) {
                OSNumber *w = OSNumber::withNumber((unsigned long long)s.adapter_watts, 32);
                OSNumber *mv = OSNumber::withNumber((unsigned long long)s.adapter_mv, 32);
                OSNumber *ma = OSNumber::withNumber((unsigned long long)s.adapter_ma, 32);
                if (w) { adapter->setObject(kIOPMPSAdapterDetailsWattsKey, w); w->release(); }
                if (mv) { adapter->setObject(kIOPMPSAdapterDetailsVoltage, mv); mv->release(); }
                if (ma) { adapter->setObject(kIOPMPSAdapterDetailsAmperageKey, ma); ma->release(); }
            }
            const OSSymbol *key = OSSymbol::withCString(kIOPMPSAdapterDetailsKey);
            if (key) setPSProperty(key, adapter);
            OSSafeReleaseNULL(key);
            adapter->release();
        }

        if (!published) {
            published = true;
            registerService();
            native_battery_stats[0] = 4;
        }
        updateStatus();
        lastPublishMs = now;
        lastPercent = s.percent;
        lastPresent = s.present;
        lastExternal = s.external;
        lastCharging = s.charging;
        lastFull = s.fully_charged;
        lastCritical = s.critical;
        IOLog("QP_BATTERY pct=%d mv=%d ma=%d temp=%d ext=%d chg=%d full=%d cyc=%d raw=%d max=%d design=%d usb=%d/%d/%d\n",
              native_battery_stats[1], s.voltage_mv, s.current_ma, s.temperature,
              s.external, s.charging, s.fully_charged, s.cycles,
              s.raw_mah, s.full_mah, designMah,
              native_charger_stats[0], native_charger_stats[1], native_charger_stats[6]);
        if (firstPublish && qp_registry_set) {
            qp_registry_set(QP_KIND_BATTERY, QP_STATE_READY, 0, s.percent);
            if (qp_registry_log) qp_registry_log("battery");
        }
    }

    void counters() {
        native_battery_stats[6] = (int32_t)bm.cycles_done;
        native_battery_stats[7] = (int32_t)bm.responses;
        native_battery_stats[8] = (int32_t)(bm.timeouts | (bm.errors << 16));
        native_battery_stats[9] = (int32_t)bm.notifications;
        native_battery_stats[14] = (native_battery_stats[14] & 0xffff) | (int32_t)(bm.ignored << 16);
    }

    void handle(int result) {
        if (result == QBmCycleDone) publish();
        pump();
        counters();
    }

    static void workerEntry(void *arg, wait_result_t) {
        thread_set_thread_name(current_thread(), "qcom-battery");
        static_cast<QcomBattery *>(arg)->workerLoop();
    }

    void workerLoop() {
        for (;;) {
            bool changed = false, up = false, lost = false;
            uint8_t data[kMessage];
            uint32_t length = 0;

            IOLockLock(lock);
            if (channelChanged) {
                changed = true;
                up = channelUp != 0;
                lost = channelLost != 0;
                channelChanged = 0;
                channelLost = 0;
            } else if (ringCount) {
                auto &slot = ring[ringHead];
                length = slot.length;
                memcpy(data, slot.data, length);
                ringHead = (ringHead + 1u) % kRing;
                ringCount--;
            } else {
                const uint64_t now = nowMs();
                uint64_t waitMs = 60000ULL;
                if (reqDeadlineMs) {
                    waitMs = reqDeadlineMs > now ? (reqDeadlineMs - now) : 0ULL;
                }
                if (wasUp && nextRefreshMs) {
                    const uint64_t rem = nextRefreshMs > now ? (nextRefreshMs - now) : 0ULL;
                    if (rem < waitMs) waitMs = rem;
                }
                if (waitMs > 0) {
                    AbsoluteTime deadline{};
                    clock_interval_to_deadline((uint32_t)waitMs, kMillisecondScale, &deadline);
                    IOLockSleepDeadline(lock, &ringCount, deadline, THREAD_UNINT);
                }
            }
            IOLockUnlock(lock);

            if (changed) {
                if (lost) {
                    reqDeadlineMs = 0;
                    qcom_battmgr_init(&bm, selectedProfile());
                    wasUp = false;
                }
                const bool before = wasUp;
                wasUp = up;
                if (up && !before) {
                    native_battery_stats[0] = published ? 4 : 3;
                    // Poll cleanly every kRefreshMs without enabling unsolicited 1Hz PMIC GLINK notifications.
                    qcom_battmgr_refresh(&bm, 1);
                    pump();
                    nextRefreshMs = nowMs() + kRefreshMs;
                }
                if (!up && before) {
                    reqDeadlineMs = 0;
                    nextRefreshMs = 0;
                    qcom_battmgr_init(&bm, selectedProfile());
                }
            }

            if (length) {
                if (length >= 4 && ((uint32_t)data[0] | ((uint32_t)data[1] << 8) |
                                    ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24)) == 32779u) {
                    ucsiIgnored++;
                } else {
                    const int result = qcom_battmgr_receive(&bm, data, length);
                    if (result == QBmAnswer || result == QBmCycleDone) reqDeadlineMs = 0;
                    handle(result);
                }
            }

            const uint64_t now = nowMs();
            if (wasUp && reqDeadlineMs && now >= reqDeadlineMs) {
                reqDeadlineMs = 0;
                const uint32_t beforeCycles = bm.cycles_done;
                qcom_battmgr_timeout(&bm);
                handle(bm.cycles_done != beforeCycles ? QBmCycleDone : QBmAnswer);
            }
            if (wasUp && !bm.in_flight && !bm.limit_in_flight && nextRefreshMs && now >= nextRefreshMs) {
                qcom_battmgr_refresh(&bm, ++refreshes % kSlowEvery == 0);
                handle(QBmAnswer);
                nextRefreshMs = nowMs() + kRefreshMs;
            }
        }
    }

public:
    bool startBattery() {
        qcom_battmgr_init(&bm, selectedProfile());
        uint32_t ma = 0;
        if (PE_parse_boot_argn("usb-sdp-ma", &ma, sizeof(ma)) && ma > 0) {
            sdpLimitUa = (ma < 900u ? ma : 900u) * 1000u;
        }
        lock = IOLockAlloc();
        if (!lock) return false;
        native_battery_stats[0] = 1;
        const QcomAdspClient client = {&QcomBattery::dspState, &QcomBattery::dspReceive};
        channel = qcom_adsp_channel ? qcom_adsp_channel("PMIC_RTR_ADSP_APPS", 1024, 4, 0, &client, this) : nullptr;
        if (!channel) return false;
        native_battery_stats[0] = 2;
        retain();
        thread_t th = nullptr;
        if (kernel_thread_start(&QcomBattery::workerEntry, this, &th) != KERN_SUCCESS) {
            release();
            return false;
        }
        thread_deallocate(th);
        return true;
    }
};

OSDefineMetaClassAndStructors(QcomBattery, IOPMPowerSource)

extern "C" void qcom_battery_start(void) {
    QcomBattery *battery = OSTypeAlloc(QcomBattery);
    IOService *platform = IOService::getPlatform();
    if (!battery || !battery->init() || !battery->attach(platform)) {
        if (battery) battery->release();
        native_battery_stats[0] = -1;
        if (qp_registry_set) qp_registry_set(QP_KIND_BATTERY, QP_STATE_FAILED, -1, 0);
        return;
    }
    if (!battery->start(platform) || !battery->startBattery()) {
        const int32_t err = native_battery_stats[0] > 0 ? -native_battery_stats[0] - 1 : -1;
        native_battery_stats[0] = err;
        battery->detach(platform);
        battery->release();
        if (qp_registry_set) qp_registry_set(QP_KIND_BATTERY, QP_STATE_FAILED, err, 0);
        return;
    }
    battery->release();
}

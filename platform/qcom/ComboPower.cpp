// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <IOKit/IOLib.h>
#include <sys/errno.h>
#include "RadioHost.h"
#include "RadioPower.h"
#include "WcnPower.h"
#include "WifiRails.h"

namespace {
RadioPower owners{};
enum RailState { Pending, Preparing, Ready, Failed };
unsigned state;
int retainRails() { return Wlan::powerRuntimeOwned; }
void complete(bool ready) {
    __atomic_store_n(&state, ready ? Ready : Failed, __ATOMIC_RELEASE);
}
}

// The board owns the physical lease until reset. Bluetooth can release its
// logical vote without affecting Wi-Fi or turning off a shared PHY.
void publishWlanPower(bool ready) {
    if (ready) owners.publish(QCOM_WCN_WLAN,true);
    complete(ready);
}

extern "C" int qw_wcn_bt_power_get() {
    unsigned expected=Pending;
    if (!Wlan::flagEnabled(QW_BOOT_WIFI "-rails") &&
        __atomic_compare_exchange_n(&state,&expected,Preparing,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        complete(radioQualifyRails(retainRails)==Wlan::powerRuntimeOwned);
    }
    for (unsigned i=0;i<600;++i) {
        unsigned observed=__atomic_load_n(&state,__ATOMIC_ACQUIRE);
        if (observed==Failed) return EIO;
        if (observed==Ready) {
            owners.publish(QCOM_WCN_BLUETOOTH,true);
            return 0;
        }
        IOSleep(50);
    }
    return ETIMEDOUT;
}
extern "C" int qw_wcn_bt_power_put() {
    owners.publish(QCOM_WCN_BLUETOOTH,false);
    return 0;
}
extern "C" unsigned qw_wcn_bt_power_owners() { return owners.owners(); }

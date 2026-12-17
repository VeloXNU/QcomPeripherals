#pragma once
#include "RadioBackend.h"
#include "nw_abi.h"
struct Ath12kStation {
    static constexpr auto channels = nw_wifi_channels;
    static constexpr auto scan = nw_wifi_scan_frequencies;
    static constexpr auto scanNames = nw_wifi_scan_names;
    static constexpr auto join = nw_wifi_connect;
    static constexpr auto disconnect = nw_wifi_disconnect;
    static constexpr auto power = nw_wifi_power;
};
using WirelessStation = Station<Ath12kStation>;

// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once
#include <stdint.h>
#include <stddef.h>
// Compile-time dispatch: no heap, polling thread or virtual calls.
template<class Chip> struct Station {
    static int channels(uint16_t *mhz, size_t capacity) {
        if (!mhz || !capacity) return -22;
        return Chip::channels(mhz,capacity);
    }
    static int scan(const uint8_t *ssid, size_t n, const uint32_t *mhz=nullptr, size_t count=0) {
        if (n>32 || (n && !ssid) || (count && !mhz)) return -22;
        return Chip::scan(ssid,n,mhz,count);
    }
    static int scanNames(const uint8_t (*names)[32], const uint8_t *lengths, size_t n,
                         const uint32_t *mhz, size_t count) {
        if (!names || !lengths || !n || (count && !mhz)) return -22;
        return Chip::scanNames(names,lengths,n,mhz,count);
    }
    static int join(const uint8_t *ssid, size_t n, const uint8_t *bssid, const char *key, size_t size) {
        if (!ssid || !n || n>32 || (!key && size)) return -22;
        return Chip::join(ssid,n,bssid,key,size);
    }
    static void disconnect() { Chip::disconnect(); }
    static void power(bool enabled) { Chip::power(enabled); }
};
template<class Chip> struct HciController {
    static constexpr bool standardHostOnly = Chip::standardHostOnly;
    static int start(typename Chip::Handle handle, const uint8_t *address) {
        if (!handle || !address) return -22;
        return Chip::start(handle,address);
    }
};

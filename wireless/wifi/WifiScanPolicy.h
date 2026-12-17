// SPDX-License-Identifier: BSD-2-Clause-Patent
// What WifiNet.cpp does with the networks the Wi-Fi module holds and with a scan request while a network is joined. Host-tested by
// tests/wifi_scan_policy_host.c.
// - The module holds the networks of its last scan, each with the time since it was last heard (nw_wifi_bss_get). The system's list
//   of networks shows what a scan hands it, of any age, so a held network not heard for QCOM_WIFI_HELD_MS is not handed out: one
//   whose access point went out of range leaves the list. The joined network reads an age of 0 while its link is up.
// - While a join is under way, and for QCOM_WIFI_LINK_SETTLE_MS after the link came up, a scan is answered from the held networks:
//   off the channel the access point's handshake frames and the DHCP answers are missed.
// - On a settled link a scan goes on the air; the firmware returns to the access point's channel between the channels it visits.
//   The system asks for the channels in batches and several of its clients ask in turn, about every 7 s in all, so a request whose
//   channels were all on the air within QCOM_WIFI_RESCAN_MS is answered from the held networks.
#ifndef QCOM_WIFI_SCAN_POLICY_H
#define QCOM_WIFI_SCAN_POLICY_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

#define QCOM_WIFI_HELD_MS 60000u
#define QCOM_WIFI_LINK_SETTLE_MS 15000u
#define QCOM_WIFI_RESCAN_MS 8000u
#define QCOM_WIFI_AIR_CHANNELS 64u

// When each channel was last scanned on the air, in ms of a clock that starts above 0; 0: not yet. Zero-initialised.
struct qcom_wifi_air {
    uint64_t every_ms;                           // a scan that named no channel: every channel
    uint32_t mhz[QCOM_WIFI_AIR_CHANNELS];
    uint64_t at_ms[QCOM_WIFI_AIR_CHANNELS];
};
enum qcom_wifi_link {QcomWifiLinkNone, QcomWifiLinkJoining, QcomWifiLinkUp};

static inline bool qcom_wifi_held_stale(uint32_t age_ms) {return age_ms > QCOM_WIFI_HELD_MS;}

// A flush invalidates only the public scan view. Keep the station's private
// association records intact. Use the raw age before any sweep adjustment.
static inline bool qcom_wifi_scan_visible(uint32_t age_ms, uint64_t now_ms, uint64_t cleared_ms)
{
    if (qcom_wifi_held_stale(age_ms)) return false;
    return !cleared_ms || (now_ms > cleared_ms && age_ms < now_ms - cleared_ms);
}

// SSIDs are byte strings, including embedded zeroes. A wildcard may
// consume any visible record; a directed probe needs its own result.
static inline bool qcom_wifi_cache_matches(const uint8_t *target, size_t length,
                                            const uint8_t *name, size_t size)
{
    return !length || (target && name && length <= 32 && length == size &&
                       memcmp(target, name, length) == 0);
}

// Visibility lasts longer than probe reuse. A different band with the
// same SSID cannot satisfy a channel-constrained active probe.
static inline bool qcom_wifi_probe_reusable(uint32_t age_ms, uint32_t frequency,
                                             const uint32_t *channels, size_t count)
{
    if (age_ms >= QCOM_WIFI_RESCAN_MS) return false;
    if (!count) return true;
    for (size_t i = 0; i < count; ++i)
        if (channels[i] == frequency) return true;
    return false;
}

// A scan of these channels (count 0: of every channel) went on the air at now_ms. A channel beyond the places takes the oldest one.
static inline void qcom_wifi_air_mark(struct qcom_wifi_air *air, const uint32_t *mhz, size_t count, uint64_t now_ms)
{
    if (!count) {
        air->every_ms = now_ms;
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        size_t place = 0;
        for (size_t slot = 0; slot < QCOM_WIFI_AIR_CHANNELS; ++slot) {
            if (air->mhz[slot] == mhz[i]) {
                place = slot;
                break;
            }
            if (air->at_ms[slot] < air->at_ms[place]) place = slot;   // an empty place is the oldest
        }
        air->mhz[place] = mhz[i];
        air->at_ms[place] = now_ms;
    }
}

static inline bool qcom_wifi_air_recent(uint64_t at_ms, uint64_t now_ms)
{
    return at_ms && now_ms >= at_ms && now_ms - at_ms < QCOM_WIFI_RESCAN_MS;
}

// Whether a scan request goes on the air. link_ms: how long the link has been up; held: there are held networks to answer with;
// mhz, count: the channels asked for (count 0: every channel).
static inline bool qcom_wifi_scan_on_air(const struct qcom_wifi_air *air, enum qcom_wifi_link link, uint64_t link_ms, bool held,
                                          const uint32_t *mhz, size_t count, uint64_t now_ms)
{
    if (link == QcomWifiLinkNone || !held) return true;
    if (link == QcomWifiLinkJoining || link_ms < QCOM_WIFI_LINK_SETTLE_MS) return false;
    if (qcom_wifi_air_recent(air->every_ms, now_ms)) return false;
    if (!count) return true;
    for (size_t i = 0; i < count; ++i) {
        size_t slot = 0;
        while (slot < QCOM_WIFI_AIR_CHANNELS && air->mhz[slot] != mhz[i]) ++slot;
        if (slot == QCOM_WIFI_AIR_CHANNELS || !qcom_wifi_air_recent(air->at_ms[slot], now_ms)) return true;
    }
    return false;
}

enum qcom_wifi_cache_state { QcomCacheEmpty, QcomCacheMiss, QcomCacheHit };
enum qcom_wifi_scan_action { QcomScanProbe, QcomScanCached, QcomScanDefer, QcomScanLookup };
static inline enum qcom_wifi_scan_action qcom_wifi_choose_scan(
    const struct qcom_wifi_air *air, enum qcom_wifi_link link, uint64_t link_ms,
    enum qcom_wifi_cache_state cache, bool directed, bool cached, const uint32_t *mhz, size_t count, uint64_t now_ms)
{
    // Never transmit a saved SSID to serve a cache-only lookup.
    if (cached && (directed || cache == QcomCacheHit)) return QcomScanLookup;
    // The previous wildcard path protects a settling link even if its
    // existing snapshot is too old to satisfy an immediate cache lookup.
    const bool held = directed ? cache == QcomCacheHit : cache != QcomCacheEmpty;
    if (directed && link != QcomWifiLinkNone &&
        (link == QcomWifiLinkJoining || link_ms < QCOM_WIFI_LINK_SETTLE_MS))
        return held ? QcomScanCached : QcomScanDefer;
    return qcom_wifi_scan_on_air(air, link, link_ms, held, mhz, count, now_ms)
        ? QcomScanProbe : QcomScanCached;
}
#endif

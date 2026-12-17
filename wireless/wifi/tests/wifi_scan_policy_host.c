// SPDX-License-Identifier: BSD-2-Clause-Patent
// Host tests of what WifiNet.cpp does with the held networks and with a scan request while a network is joined
// (package/WifiScanPolicy.h): a network long unheard is not handed out, and on a settled link a scan goes on the air unless its
// channels were just there.
#include <stdio.h>
#include <stdlib.h>
#include "../WifiScanPolicy.h"

static unsigned checks;
#define CHECK(x) do {if (!(x)) {fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1);} ++checks;} while (0)

static const uint32_t low[] = {2412, 2437, 2462}, high[] = {5180, 5200, 5745};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void a_network_long_unheard_is_not_handed_out(void)
{
    CHECK(!qcom_wifi_held_stale(0));        // the joined network, and one heard this instant
    CHECK(!qcom_wifi_held_stale(7000));
    CHECK(!qcom_wifi_held_stale(QCOM_WIFI_HELD_MS));
    CHECK(qcom_wifi_held_stale(QCOM_WIFI_HELD_MS + 1));
    CHECK(qcom_wifi_held_stale(266000));    // listed for hours after its access point was out of range
    CHECK(qcom_wifi_held_stale(0xffffffffu));
}

static void without_a_link_every_scan_goes_on_the_air(void)
{
    static struct qcom_wifi_air air;
    const uint64_t now = 100000;
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkNone, 0, true, low, COUNT(low), now));
    qcom_wifi_air_mark(&air, low, COUNT(low), now);
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkNone, 0, true, low, COUNT(low), now + 1));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkNone, 0, false, NULL, 0, now + 1));
}

static void a_join_under_way_and_a_new_link_keep_the_channel(void)
{
    static struct qcom_wifi_air air;
    const uint64_t now = 100000;
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkJoining, 0, true, low, COUNT(low), now));
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, 0, true, low, COUNT(low), now));
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, QCOM_WIFI_LINK_SETTLE_MS - 1, true, low, COUNT(low), now));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, QCOM_WIFI_LINK_SETTLE_MS, true, low, COUNT(low), now));
    // Nothing is held to answer with: the scan runs, as it did.
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkJoining, 0, false, low, COUNT(low), now));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, 0, false, NULL, 0, now));
}

static void on_a_settled_link_channels_just_on_the_air_are_not_scanned_again(void)
{
    static struct qcom_wifi_air air;
    const uint64_t settled = QCOM_WIFI_LINK_SETTLE_MS, t = 500000;
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, low, COUNT(low), t));
    qcom_wifi_air_mark(&air, low, COUNT(low), t);
    // The next client asks for the same batch 7 s later; the other batch has not been on the air.
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, low, COUNT(low), t + 7000));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, high, COUNT(high), t + 7000));
    qcom_wifi_air_mark(&air, high, COUNT(high), t + 7000);
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, low, COUNT(low), t + QCOM_WIFI_RESCAN_MS - 1));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, low, COUNT(low), t + QCOM_WIFI_RESCAN_MS));
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, high, COUNT(high), t + QCOM_WIFI_RESCAN_MS));
    // One channel of a request that was not there is enough.
    const uint32_t mixed[] = {5180, 5220};
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, mixed, COUNT(mixed), t + 8000));
}

static void a_scan_of_every_channel_counts_for_each(void)
{
    static struct qcom_wifi_air air;
    const uint64_t settled = QCOM_WIFI_LINK_SETTLE_MS, t = 900000;
    // A request that names no channel asks for all of them; batches that were on the air do not add up to that.
    qcom_wifi_air_mark(&air, low, COUNT(low), t);
    qcom_wifi_air_mark(&air, high, COUNT(high), t);
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, NULL, 0, t + 1000));
    qcom_wifi_air_mark(&air, NULL, 0, t + 1000);
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, NULL, 0, t + 2000));
    const uint32_t other[] = {5805};
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, other, COUNT(other), t + 2000));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, other, COUNT(other), t + 1000 + QCOM_WIFI_RESCAN_MS));
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, NULL, 0, t + 1000 + QCOM_WIFI_RESCAN_MS));
}

static void more_channels_than_are_remembered_forget_the_oldest(void)
{
    static struct qcom_wifi_air air;
    const uint64_t settled = QCOM_WIFI_LINK_SETTLE_MS, t = 2000000;
    for (uint32_t i = 0; i < QCOM_WIFI_AIR_CHANNELS + 6; ++i) {
        const uint32_t one = 5000 + 5 * i;
        qcom_wifi_air_mark(&air, &one, 1, t + i);
    }
    const uint64_t now = t + 1000;
    for (uint32_t i = 0; i < QCOM_WIFI_AIR_CHANNELS + 6; ++i) {
        const uint32_t one = 5000 + 5 * i;
        // The first six gave their places to the last six: they are scanned again, which costs air time and nothing else.
        CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, &one, 1, now) == (i < 6));
    }
    // A channel marked again keeps its place and takes the new time.
    const uint32_t again = 5000 + 5 * 10;
    qcom_wifi_air_mark(&air, &again, 1, now + QCOM_WIFI_RESCAN_MS);
    CHECK(!qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, &again, 1, now + QCOM_WIFI_RESCAN_MS + 1));
    const uint32_t neighbour = 5000 + 5 * 11;
    CHECK(qcom_wifi_scan_on_air(&air, QcomWifiLinkUp, settled, true, &neighbour, 1, now + QCOM_WIFI_RESCAN_MS + 1));
}

static void flush_hides_old_results_until_heard_again(void)
{
    const uint64_t cleared = (1ULL << 32) - 3;
    CHECK(qcom_wifi_scan_visible(500, cleared, 0));
    CHECK(!qcom_wifi_scan_visible(0, cleared, cleared));
    CHECK(!qcom_wifi_scan_visible(0, cleared - 1, cleared));
    CHECK(!qcom_wifi_scan_visible(100, cleared + 100, cleared));
    CHECK(!qcom_wifi_scan_visible(101, cleared + 100, cleared));
    CHECK(qcom_wifi_scan_visible(99, cleared + 100, cleared));
    CHECK(qcom_wifi_scan_visible(0, cleared + 1, cleared));
    CHECK(!qcom_wifi_scan_visible(QCOM_WIFI_HELD_MS + 1, cleared + 100000, cleared));
    CHECK(!qcom_wifi_scan_visible(99, cleared + 100, cleared + 50));
}

static void directed_scan_cache(void)
{
    const uint32_t channels[] = {5180, 5765};
    CHECK(!qcom_wifi_probe_reusable(0, 2412, channels, COUNT(channels)));
    CHECK(qcom_wifi_probe_reusable(0, 5765, channels, COUNT(channels)));
    CHECK(qcom_wifi_probe_reusable(QCOM_WIFI_RESCAN_MS - 1, 5180, channels, COUNT(channels)));
    CHECK(!qcom_wifi_probe_reusable(QCOM_WIFI_RESCAN_MS, 5180, channels, COUNT(channels)));
    CHECK(!qcom_wifi_probe_reusable(QCOM_WIFI_HELD_MS, 5765, NULL, 0));
    CHECK(qcom_wifi_probe_reusable(0, 2412, NULL, 0));
    const uint8_t target[] = {'a', 0, 'b'}, other[] = {'a', 0, 'c'};
    CHECK(qcom_wifi_cache_matches(NULL, 0, other, sizeof other));
    CHECK(!qcom_wifi_cache_matches(target, 3, other, 3));
    CHECK(!qcom_wifi_cache_matches(target, 3, target, 2));
    CHECK(!qcom_wifi_cache_matches(target, 33, other, 33));
    CHECK(qcom_wifi_cache_matches(target, 3, target, 3));
    struct qcom_wifi_air air = {0};
    const uint64_t now = 90000, settled = QCOM_WIFI_LINK_SETTLE_MS;
    qcom_wifi_air_mark(&air, NULL, 0, now - 1);
    CHECK(qcom_wifi_choose_scan(&air, QcomWifiLinkUp, settled, QcomCacheMiss, true, false, NULL, 0, now) == QcomScanProbe);
    CHECK(qcom_wifi_choose_scan(&air, QcomWifiLinkUp, settled, QcomCacheHit, true, false, NULL, 0, now) == QcomScanCached);
    CHECK(qcom_wifi_choose_scan(&air, QcomWifiLinkUp, 1, QcomCacheMiss, true, false, NULL, 0, now) == QcomScanDefer);
    CHECK(qcom_wifi_choose_scan(&air, QcomWifiLinkJoining, 0, QcomCacheMiss, true, false, NULL, 0, now) == QcomScanDefer);
    CHECK(qcom_wifi_choose_scan(&air, QcomWifiLinkNone, 0, QcomCacheMiss, true, true, NULL, 0, now) == QcomScanLookup);
    CHECK(qcom_wifi_choose_scan(&air, QcomWifiLinkNone, 0, QcomCacheEmpty, false, true, NULL, 0, now) == QcomScanProbe);
}

static void wildcard_scan_compatibility(void)
{
    struct qcom_wifi_air air = {0};
    const uint64_t now = 120000;
    qcom_wifi_air_mark(&air, low, COUNT(low), now - 1);
    for (int state = QcomWifiLinkNone; state <= QcomWifiLinkUp; ++state) {
        const enum qcom_wifi_link link = (enum qcom_wifi_link)state;
        for (unsigned flags = 0; flags < 32; ++flags) {
            const bool held = flags & 1, cached = flags & 2;
            const bool populated = held || (flags & 16);
            const uint64_t age = flags & 4 ? QCOM_WIFI_LINK_SETTLE_MS : 1;
            const uint32_t *channels = flags & 8 ? low : high;
            const size_t count = flags & 8 ? COUNT(low) : COUNT(high);
            const bool original = !(cached && held) &&
                qcom_wifi_scan_on_air(&air, link, age, populated, channels, count, now);
            const enum qcom_wifi_cache_state cache = held ? QcomCacheHit : populated ? QcomCacheMiss : QcomCacheEmpty;
            CHECK(qcom_wifi_choose_scan(&air, link, age, cache, false, cached, channels, count, now)
                  == (cached && held ? QcomScanLookup : original ? QcomScanProbe : QcomScanCached));
        }
    }
}

int main(void)
{
    wildcard_scan_compatibility();
    directed_scan_cache();
    flush_hides_old_results_until_heard_again();
    a_network_long_unheard_is_not_handed_out();
    without_a_link_every_scan_goes_on_the_air();
    a_join_under_way_and_a_new_link_keep_the_channel();
    on_a_settled_link_channels_just_on_the_air_are_not_scanned_again();
    a_scan_of_every_channel_counts_for_each();
    more_channels_than_are_remembered_forget_the_oldest();
    printf("wifi scan policy: %u checks\n", checks);
    return 0;
}

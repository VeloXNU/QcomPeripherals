// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <assert.h>
#include <string.h>
#include "../platform/qcom/adsp/QcomQrtr.h"
#include "../platform/qcom/sensors/QcomSscClient.h"

static uint8_t gLastTx[512];
static uint32_t gLastTxLen = 0;
static int gTxCount = 0;

static int capture_tx(void *ctx, const uint8_t *pkt, uint32_t len) {
    (void)ctx;
    assert(len <= sizeof gLastTx);
    memcpy(gLastTx, pkt, len);
    gLastTxLen = len;
    ++gTxCount;
    return 0;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

int main(void) {
    // 1. Fixed-point binary32 scaler tests (IEEE 754: 1.5 -> 0x3fc00000, -9.8 -> 0xc11ccccd, 0 -> 0).
    assert(qcom_ssc_scaled(0x3fc00000u, 1000u, 1u) == 1500);
    assert(qcom_ssc_scaled(0xc11ccccdu, 1000u, 1u) == -9800);
    assert(qcom_ssc_scaled(0x00000000u, 1000u, 1u) == 0);
    assert(qcom_ssc_scaled(0x7f800000u, 1000u, 1u) == 0); // +inf ignored

    // 2. QRTR Hello, NEW_SERVER for SSC (0x190), and Service Locator.
    QcomQrtr q;
    qcom_qrtr_init(&q, 1u, capture_tx, NULL);
    qcom_ssc_init(&q, 1);
    qcom_qrtr_start(&q);
    assert(q.hello_sent == 1 && gTxCount == 1);

    uint8_t pkt[256] = {0};
    put32(pkt, 1u);
    put32(pkt + 4, QCOM_QRTR_HELLO);
    put32(pkt + 8, 5u);
    put32(pkt + 12, QCOM_QRTR_PORT_CTRL);
    put32(pkt + 20, 4u);
    put32(pkt + 24, 1u);
    put32(pkt + 28, QCOM_QRTR_PORT_CTRL);
    put32(pkt + 32, QCOM_QRTR_HELLO);
    assert(qcom_qrtr_receive(&q, pkt, 36u) == 0);
    assert(q.hello_received == 1 && q.remote_node == 5u);

    // Announce service 0x190 on node 5, port 20.
    memset(pkt, 0, sizeof pkt);
    put32(pkt, 1u);
    put32(pkt + 4, QCOM_QRTR_NEW_SERVER);
    put32(pkt + 8, 5u);
    put32(pkt + 12, QCOM_QRTR_PORT_CTRL);
    put32(pkt + 20, 20u);
    put32(pkt + 24, 1u);
    put32(pkt + 28, QCOM_QRTR_PORT_CTRL);
    put32(pkt + 32, QCOM_QRTR_NEW_SERVER);
    put32(pkt + 36, 0x190u);
    put32(pkt + 40, 1u);
    put32(pkt + 44, 5u);
    put32(pkt + 48, 20u);
    assert(qcom_qrtr_receive(&q, pkt, 52u) == 0);
    assert(qcom_qrtr_find_remote(&q, 0x190u) == 0);

    // Service locator answer check.
    static const char *const kServices[] = {"avs/audio", NULL};
    const QcomPdDomain domains[] = {{"msm/adsp/audio_pd", 74u, kServices}};
    uint8_t req[32] = {0};
    req[0] = QCOM_QMI_REQUEST;
    put16(req + 1, 7u);
    put16(req + 3, QCOM_SERVLOC_GET_DOMAIN_LIST);
    const uint8_t svc[] = "avs/audio";
    req[7] = 0x01;
    put16(req + 8, sizeof(svc) - 1u);
    memcpy(req + 10, svc, sizeof(svc) - 1u);
    put16(req + 5, 3u + sizeof(svc) - 1u);
    uint8_t ans[256];
    const uint32_t ans_len = qcom_servloc_answer(domains, 1u, req, 10u + sizeof(svc) - 1u, ans, sizeof ans);
    assert(ans_len > QCOM_QMI_HEADER && ans[0] == QCOM_QMI_RESPONSE);

    // 3. SSC update issues lookup requests cleanly, and feed back an ALS discovery + sample.
    int prev_tx = gTxCount;
    qcom_ssc_update(&q);
    assert(gTxCount == prev_tx + 4);
    assert(native_ssc_diag[0] == 4u);

    // Synthetic QMI indication delivering SUID 0x1122... for "ambient_light", then a sample (150.0 lux, accuracy 3).
    // Build bottom-up protobuf payload cleanly.
    const uint8_t uid_bytes[16] = {
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
        0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11
    };
    uint8_t suid_sub[64];
    unsigned p = 0;
    const char *als = "ambient_light";
    suid_sub[p++] = 0x0a; suid_sub[p++] = (uint8_t)strlen(als); memcpy(suid_sub + p, als, strlen(als)); p += (unsigned)strlen(als);
    suid_sub[p++] = 0x12; suid_sub[p++] = 18u;
    suid_sub[p++] = 0x09; memcpy(suid_sub + p, uid_bytes, 8); p += 8;
    suid_sub[p++] = 0x11; memcpy(suid_sub + p, uid_bytes + 8, 8); p += 8;

    uint8_t evt_sub[96];
    unsigned e = 0;
    evt_sub[e++] = 0x0d; put32(evt_sub + e, 768u); e += 4;
    evt_sub[e++] = 0x11; memset(evt_sub + e, 0, 8); evt_sub[e] = 1; e += 8;
    evt_sub[e++] = 0x1a; evt_sub[e++] = (uint8_t)p; memcpy(evt_sub + e, suid_sub, p); e += p;

    uint8_t pb[128];
    unsigned b = 0;
    pb[b++] = 0x0a; pb[b++] = 18u;
    pb[b++] = 0x09; memset(pb + b, 0xab, 8); b += 8;
    pb[b++] = 0x11; memset(pb + b, 0xab, 8); b += 8;
    pb[b++] = 0x12; pb[b++] = (uint8_t)e; memcpy(pb + b, evt_sub, e); b += e;

    uint8_t ind[160];
    ind[0] = QCOM_QMI_INDICATION;
    put16(ind + 1, 1u);
    put16(ind + 3, 0x22u);
    put16(ind + 5, 3u + 2u + b);
    ind[7] = 0x02;
    put16(ind + 8, 2u + b);
    put16(ind + 10, b);
    memcpy(ind + 12, pb, b);
    qcom_ssc_receive(NULL, &q, QCOM_SSC_PORT, 5u, 20u, ind, 12u + b);
    assert((native_ssc_diag[5] & 1u) == 1u);

    // Send a 150.0 lux (0x43160000) ALS sample with accuracy=3.
    uint8_t sdata[16];
    unsigned sd = 0;
    sdata[sd++] = 0x0d; put32(sdata + sd, 0x43160000u); sd += 4;
    sdata[sd++] = 0x10; sdata[sd++] = 3u;

    e = 0;
    evt_sub[e++] = 0x0d; put32(evt_sub + e, 1025u); e += 4;
    evt_sub[e++] = 0x11; put32(evt_sub + e, 19200000u); put32(evt_sub + e + 4, 0); e += 8;
    evt_sub[e++] = 0x1a; evt_sub[e++] = (uint8_t)sd; memcpy(evt_sub + e, sdata, sd); e += sd;

    b = 0;
    pb[b++] = 0x0a; pb[b++] = 18u;
    pb[b++] = 0x09; memcpy(pb + b, uid_bytes, 8); b += 8;
    pb[b++] = 0x11; memcpy(pb + b, uid_bytes + 8, 8); b += 8;
    pb[b++] = 0x12; pb[b++] = (uint8_t)e; memcpy(pb + b, evt_sub, e); b += e;

    ind[0] = QCOM_QMI_INDICATION;
    put16(ind + 1, 2u);
    put16(ind + 3, 0x22u);
    put16(ind + 5, 3u + 2u + b);
    ind[7] = 0x02;
    put16(ind + 8, 2u + b);
    put16(ind + 10, b);
    memcpy(ind + 12, pb, b);
    qcom_ssc_receive(NULL, &q, QCOM_SSC_PORT, 5u, 20u, ind, 12u + b);

    assert(nt01_als_ready() == 1);
    unsigned gen = 0;
    uint32_t vals[3] = {0};
    uint64_t ts = 0;
    assert(nt01_sensor_snapshot(0, &gen, vals, &ts) == 1);
    assert(ts == 19200000ULL && qcom_ssc_scaled(vals[0], 1000u, 1u) == 150000);
    return 0;
}

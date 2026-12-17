/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "QcomQrtrBridge.h"
#include "QcomQrtr.h"
#include "QcomSscClient.h"
#include "QcomAdsp.h"
#include <stddef.h>

volatile int32_t native_qrtr_stats[16];
char native_qrtr_text[96];

enum {
    kLocalNode = 1u,
    kLocatorPort = 1u
};

static const char *const kAudioServices[] = {"avs/audio", NULL};
static const char *const kGpsServices[] = {"gps/gps_service", NULL};

static const QcomPdDomain kDomains[] = {
    {"msm/adsp/audio_pd",   74u, kAudioServices},
    {"msm/adsp/root_pd",    74u, NULL},
    {"msm/adsp/charger_pd", 74u, NULL},
    {"msm/adsp/sensor_pd",  74u, NULL},
    {"msm/cdsp/root_pd",    76u, NULL},
    {"msm/modem/root_pd",  180u, kGpsServices},
};

static QcomQrtr gQrtr;
static QcomAdspChannel *gChannel = NULL;

static int qrtr_send(void *context, const uint8_t *packet, uint32_t length) {
    (void)context;
    return qcom_adsp_send(gChannel, packet, length) ? -1 : 0;
}

static void hex32(char *out, unsigned *at, unsigned cap, uint32_t value) {
    char digits[8];
    unsigned n = 0;
    do {
        digits[n++] = "0123456789abcdef"[value & 15u];
        value >>= 4;
    } while (value && n < 8u);
    while (n && *at + 1u < cap) out[(*at)++] = digits[--n];
}

static void update_counters(void) {
    native_qrtr_stats[1] = (int32_t)gQrtr.rx_packets;
    native_qrtr_stats[2] = (int32_t)gQrtr.rx_data;
    native_qrtr_stats[3] = (int32_t)gQrtr.rx_bad;
    native_qrtr_stats[4] = (int32_t)gQrtr.tx_packets;
    native_qrtr_stats[5] = (int32_t)gQrtr.tx_refused;
    native_qrtr_stats[8] = gQrtr.hello_received ? (int32_t)gQrtr.remote_node : -1;
    native_qrtr_stats[9] = (int32_t)gQrtr.remote_count;
    native_qrtr_stats[12] = (int32_t)gQrtr.rx_unrouted;
    native_qrtr_stats[14] = (int32_t)gQrtr.confirm_rx;
    native_qrtr_stats[15] = (int32_t)gQrtr.resumes_sent;
    if (gQrtr.hello_received && native_qrtr_stats[0] == 2) native_qrtr_stats[0] = 3;

    unsigned at = 0;
    const unsigned cap = sizeof native_qrtr_text;
    for (uint32_t i = 0; i < gQrtr.remote_count && at + 4u < cap; ++i) {
        if (at) native_qrtr_text[at++] = ' ';
        hex32(native_qrtr_text, &at, cap, gQrtr.remote[i].service);
        if (at + 1u < cap) native_qrtr_text[at++] = ':';
        hex32(native_qrtr_text, &at, cap, gQrtr.remote[i].instance);
    }
    native_qrtr_text[at] = '\0';
}

static void locator_receive(void *context, QcomQrtr *q, uint32_t port, uint32_t node,
                            uint32_t from, const uint8_t *data, uint32_t length) {
    (void)context;
    uint8_t answer[480];
    QcomQmiMessage m;
    uint32_t size = 0;
    native_qrtr_stats[6]++;
    if (!qcom_qmi_parse(data, length, &m)) {
        const uint8_t *name = qcom_qmi_tlv(&m, 0x01u, &size);
        if (name) native_qrtr_stats[13] = (int32_t)(size | (size ? (uint32_t)name[0] << 8 : 0u));
    }
    const uint32_t n = qcom_servloc_answer(kDomains, sizeof kDomains / sizeof kDomains[0],
                                           data, length, answer, sizeof answer);
    if (n && !qcom_qrtr_send_data(q, port, node, from, answer, n)) {
        native_qrtr_stats[7]++;
    }
}

static void link_state(void *context, int up) {
    (void)context;
    qcom_ssc_reset();
    if (up) {
        native_qrtr_stats[10]++;
        gQrtr.hello_sent = gQrtr.hello_received = 0;
        gQrtr.remote_count = 0;
        gQrtr.remote_node = QCOM_QRTR_NODE_BROADCAST;
        native_qrtr_stats[0] = 2;
        qcom_qrtr_start(&gQrtr);
    } else {
        native_qrtr_stats[11]++;
        native_qrtr_stats[0] = 1;
    }
    update_counters();
}

static void link_receive(void *context, const uint8_t *data, uint32_t length) {
    (void)context;
    qcom_qrtr_receive(&gQrtr, data, length);
    qcom_ssc_update(&gQrtr);
    update_counters();
}

void qcom_qrtr_bridge_start(int sensors) {
    static const QcomAdspClient client = {link_state, link_receive};
    qcom_qrtr_init(&gQrtr, kLocalNode, qrtr_send, NULL);
    qcom_qrtr_add_service(&gQrtr, QCOM_SERVLOC_SERVICE, QCOM_SERVLOC_INSTANCE, kLocatorPort, locator_receive, NULL);
    qcom_ssc_init(&gQrtr, sensors);
    gChannel = qcom_adsp_channel("IPCRTR", 1024u, 8u, 0, &client, NULL);
    native_qrtr_stats[0] = gChannel ? 1 : -1;
}

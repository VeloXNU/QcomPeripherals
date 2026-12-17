/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "QcomSscClient.h"
#include <string.h>

enum {
    kSscLookupMessage = 512u,
    kSscSuidEvent = 768u,
    kSscSampleEvent = 1025u
};

static const char *const kSensorTypes[QCOM_SSC_STREAM_COUNT] = {
    "ambient_light",
    "accel",
    "gyro",
    "mag",
};

typedef struct {
    uint64_t low, high;
} SensorUid;

static const SensorUid kLookupUid = {UINT64_C(0xabababababababab), UINT64_C(0xabababababababab)};

static struct {
    SensorUid uid;
    unsigned lookup_sent, subscribed, default_only, attr_sent;
} gStreams[QCOM_SSC_STREAM_COUNT];

static int gEnabled = 0;
static uint32_t gNode = 0, gEndpoint = 0;
static uint16_t gTxn = 0;
static unsigned gSequence[QCOM_SSC_STREAM_COUNT];

volatile uint32_t native_ssc_diag[8];
volatile uint32_t native_ssc_packets;
volatile uint32_t native_ssc_counts[QCOM_SSC_STREAM_COUNT];
volatile uint32_t native_ssc_values[QCOM_SSC_STREAM_COUNT][3];
volatile uint64_t native_ssc_timestamps[QCOM_SSC_STREAM_COUNT];

static void invalidate_als(void) {
    __atomic_store_n(&native_ssc_timestamps[0], 0, __ATOMIC_RELEASE);
}

int nt01_sensor_snapshot(unsigned stream, unsigned *generation, uint32_t values[3], uint64_t *timestamp) {
    if (stream >= QCOM_SSC_STREAM_COUNT || !generation || !values || !timestamp) return 0;
    const unsigned before = __atomic_load_n(&gSequence[stream], __ATOMIC_ACQUIRE);
    if (!before || (before & 1u) || before == *generation) return 0;
    for (unsigned j = 0; j < 3; ++j) {
        values[j] = __atomic_load_n(&native_ssc_values[stream][j], __ATOMIC_RELAXED);
    }
    *timestamp = __atomic_load_n(&native_ssc_timestamps[stream], __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (!*timestamp || __atomic_load_n(&gSequence[stream], __ATOMIC_RELAXED) != before) return 0;
    *generation = before;
    return 1;
}

int nt01_als_ready(void) {
    return __atomic_load_n(&native_ssc_timestamps[0], __ATOMIC_ACQUIRE) != 0;
}

void qcom_ssc_init(QcomQrtr *router, int enabled) {
    gEnabled = enabled != 0;
    qcom_ssc_reset();
    if (gEnabled && router) {
        if (qcom_qrtr_add_service(router, 0, 0, QCOM_SSC_PORT, qcom_ssc_receive, router)) {
            gEnabled = 0;
        }
    }
}

void qcom_ssc_reset(void) {
    invalidate_als();
    gNode = gEndpoint = 0;
    memset(gStreams, 0, sizeof gStreams);
}

static int send_request(QcomQrtr *q, SensorUid uid, uint32_t id, const uint8_t *payload, unsigned size) {
    uint8_t qmi[112] = {0};
    uint8_t *p = qmi + 12;
    if (size > 48u || !q) return -1;
    *p++ = 0x0a;
    *p++ = 18;
    *p++ = 9;
    memcpy(p, &uid.low, 8);
    p += 8;
    *p++ = 17;
    memcpy(p, &uid.high, 8);
    p += 8;
    *p++ = 21;
    memcpy(p, &id, 4);
    p += 4;
    const uint8_t config[] = {26, 4, 8, 1, 16, 0};
    memcpy(p, config, sizeof config);
    p += sizeof config;
    *p++ = 34;
    *p++ = (uint8_t)(size ? size + 2u : 0u);
    if (size) {
        *p++ = 18;
        *p++ = (uint8_t)size;
        memcpy(p, payload, size);
        p += size;
    }
    const unsigned pb_size = (unsigned)(p - (qmi + 12));
    qmi[7] = 1;
    qmi[8] = (uint8_t)(pb_size + 2u);
    qmi[10] = (uint8_t)pb_size;
    *p++ = 16;
    *p++ = 1;
    *p++ = 0;
    *p++ = 0;
    const unsigned length = (unsigned)(p - qmi);
    const uint16_t txn = ++gTxn;
    memcpy(qmi + 1, &txn, 2);
    qmi[3] = 32;
    qmi[5] = (uint8_t)(length - 7u);
    const int rc = qcom_qrtr_send_data(q, QCOM_SSC_PORT, gNode, gEndpoint, qmi, length);
    if (!rc && id != 1u) {
        native_ssc_diag[id == kSscLookupMessage ? 0 : 1]++;
    }
    return rc;
}

void qcom_ssc_update(QcomQrtr *router) {
    if (!gEnabled || !router) return;
    const int idx = qcom_qrtr_find_remote(router, 0x190u);
    if (idx < 0) {
        if (gEndpoint) qcom_ssc_reset();
        return;
    }
    if (gNode != router->remote[idx].node || gEndpoint != router->remote[idx].port) {
        qcom_ssc_reset();
        gNode = router->remote[idx].node;
        gEndpoint = router->remote[idx].port;
    }
    for (unsigned n = 0; n < QCOM_SSC_STREAM_COUNT; ++n) {
        if (!gStreams[n].lookup_sent) {
            uint8_t data[32] = {10};
            const unsigned len = (unsigned)strlen(kSensorTypes[n]);
            data[1] = (uint8_t)len;
            memcpy(data + 2, kSensorTypes[n], len);
            data[len + 2] = 16;
            data[len + 3] = 1;
            data[len + 4] = 24;
            data[len + 5] = (uint8_t)gStreams[n].default_only;
            gStreams[n].lookup_sent = !send_request(router, kLookupUid, kSscLookupMessage, data, len + 6u);
        } else if (!gStreams[n].subscribed && (gStreams[n].uid.low || gStreams[n].uid.high)) {
            if (!gStreams[n].attr_sent) {
                const uint8_t attr[] = {16, 0};
                gStreams[n].attr_sent = !send_request(router, gStreams[n].uid, 1u, attr, sizeof attr);
            }
            const uint8_t rate[] = {13, 0, 0, 0xa0, 0x41}; /* 20 Hz IEEE-754 float */
            gStreams[n].subscribed = !send_request(router, gStreams[n].uid, n ? 513u : 514u, rate, n ? sizeof rate : 0u);
        }
    }
}

typedef struct {
    const uint8_t *data;
    unsigned size;
} PbBytes;

typedef struct {
    unsigned tag, wire, value;
    PbBytes bytes;
} PbField;

static int pb_varint(PbBytes *b, unsigned *out) {
    *out = 0;
    for (unsigned shift = 0; shift <= 28u && b->size; shift += 7u) {
        const unsigned v = *b->data++;
        --b->size;
        if (shift == 28u && v > 15u) return 0;
        *out |= (v & 127u) << shift;
        if (v < 128u) return 1;
    }
    return 0;
}

static int pb_next(PbBytes *b, PbField *f) {
    unsigned key = 0, len = 0;
    if (!pb_varint(b, &key) || !(f->tag = key >> 3)) return 0;
    f->wire = key & 7u;
    if (f->wire == 2u) {
        if (!pb_varint(b, &len)) return 0;
    } else if (f->wire == 1u) {
        len = 8u;
    } else if (f->wire == 5u) {
        len = 4u;
    } else if (!f->wire) {
        f->bytes = (PbBytes){NULL, 0};
        return pb_varint(b, &f->value);
    } else {
        return 0;
    }
    if (len > b->size) return 0;
    f->bytes = (PbBytes){b->data, len};
    b->data += len;
    b->size -= len;
    return 1;
}

static int parse_uid(PbBytes b, SensorUid *uid) {
    unsigned fields = 0;
    while (b.size) {
        PbField f;
        if (!pb_next(&b, &f)) return 0;
        if (f.wire == 1u && (f.tag == 1u || f.tag == 2u)) {
            memcpy(f.tag == 1u ? &uid->low : &uid->high, f.bytes.data, 8);
            fields |= f.tag;
        }
    }
    return fields == 3u;
}

static void handle_discovery(PbBytes b) {
    int stream = -1;
    unsigned candidates = 0;
    SensorUid uid = {0, 0};
    while (b.size) {
        PbField f;
        if (!pb_next(&b, &f)) return;
        if (f.tag == 1u && f.wire == 2u) {
            unsigned len = f.bytes.size;
            if (len && !f.bytes.data[len - 1]) --len;
            for (unsigned i = 0; i < QCOM_SSC_STREAM_COUNT; ++i) {
                if (strlen(kSensorTypes[i]) == len && !memcmp(kSensorTypes[i], f.bytes.data, len)) {
                    stream = (int)i;
                }
            }
        }
        if (f.tag == 2u && f.wire == 2u) {
            if (!parse_uid(f.bytes, &uid)) return;
            ++candidates;
        }
    }
    if (stream >= 0) {
        if (candidates > 1u) {
            if (!gStreams[stream].default_only) {
                gStreams[stream].default_only = 1;
                gStreams[stream].lookup_sent = 0;
            }
            return;
        }
        native_ssc_diag[4] |= 1u << stream;
        if (uid.low || uid.high) native_ssc_diag[5] |= 1u << stream;
    }
    if (stream >= 0 && memcmp(&uid, &gStreams[stream].uid, sizeof uid)) {
        if (stream == 0) invalidate_als();
        gStreams[stream].uid = uid;
        gStreams[stream].subscribed = 0;
        gStreams[stream].attr_sent = 0;
    }
}

static void handle_event(SensorUid uid, PbBytes b) {
    uint32_t id = 0;
    uint64_t timestamp = 0;
    PbBytes data = {NULL, 0};
    while (b.size) {
        PbField f;
        if (!pb_next(&b, &f)) return;
        if (f.tag == 1u && f.wire == 5u) memcpy(&id, f.bytes.data, 4);
        if (f.tag == 2u && f.wire == 1u) memcpy(&timestamp, f.bytes.data, 8);
        if (f.tag == 3u && f.wire == 2u) data = f.bytes;
    }
    if (id != kSscSampleEvent) native_ssc_diag[7] = id;
    if (id == kSscSuidEvent && !memcmp(&uid, &kLookupUid, sizeof uid)) {
        handle_discovery(data);
        return;
    }
    if (id != kSscSampleEvent || !timestamp || (!uid.low && !uid.high)) return;
    unsigned stream = 0;
    while (stream < QCOM_SSC_STREAM_COUNT && memcmp(&uid, &gStreams[stream].uid, sizeof uid)) ++stream;
    if (stream == QCOM_SSC_STREAM_COUNT) return;
    if (!stream && timestamp <= __atomic_load_n(&native_ssc_timestamps[0], __ATOMIC_RELAXED)) return;

    uint32_t values[3] = {0, 0, 0};
    unsigned used = 0, needed = stream ? 3u : 1u, accuracy = 0;
    while (data.size) {
        PbField f;
        if (!pb_next(&data, &f)) return;
        if (f.tag == 2u && !f.wire) accuracy = f.value;
        if (f.tag != 1u || (f.wire != 2u && f.wire != 5u)) continue;
        if (f.bytes.size % 4u) return;
        for (unsigned j = 0; j < f.bytes.size && used < needed; j += 4u) {
            uint32_t bits = 0;
            memcpy(&bits, f.bytes.data + j, 4);
            if ((bits & 0x7f800000u) == 0x7f800000u || (!stream && (bits >> 31))) return;
            values[used++] = bits;
        }
    }
    if (used != needed || (!stream && (!accuracy || accuracy > 3u))) return;

    __atomic_add_fetch(&gSequence[stream], 1u, __ATOMIC_ACQ_REL);
    for (unsigned j = 0; j < needed; ++j) {
        __atomic_store_n(&native_ssc_values[stream][j], values[j], __ATOMIC_RELAXED);
    }
    __atomic_store_n(&native_ssc_timestamps[stream], timestamp, __ATOMIC_RELAXED);
    __atomic_add_fetch(&gSequence[stream], 1u, __ATOMIC_RELEASE);
    native_ssc_counts[stream]++;
}

void qcom_ssc_receive(void *context, QcomQrtr *q, uint32_t port, uint32_t node,
                      uint32_t from, const uint8_t *data, uint32_t len) {
    (void)context;
    (void)q;
    (void)port;
    QcomQmiMessage m;
    if (node != gNode || from != gEndpoint || qcom_qmi_parse(data, len, &m)) return;
    native_ssc_packets++;
    if (m.type == QCOM_QMI_RESPONSE && m.message == 0x20u) {
        uint32_t size = 0;
        const uint8_t *status = qcom_qmi_tlv(&m, 2u, &size);
        if (status && size == 4u) {
            uint32_t st = 0, rsn = 0;
            native_ssc_diag[2]++;
            memcpy(&st, status, 4);
            native_ssc_diag[3] = st;
            const uint8_t *reason = qcom_qmi_tlv(&m, 0x11u, &size);
            if (reason && size == 4u) {
                memcpy(&rsn, reason, 4);
                native_ssc_diag[6] = rsn;
            }
        }
        return;
    }
    if (m.type != QCOM_QMI_INDICATION || (m.message != 0x21u && m.message != 0x22u)) return;
    uint32_t size = 0;
    const uint8_t *p = qcom_qmi_tlv(&m, 2u, &size);
    if (!p || size < 2u || (unsigned)(p[0] | (p[1] << 8)) != size - 2u) return;
    PbBytes body = {p + 2, size - 2u};
    PbBytes fields = body;
    SensorUid uid = {0, 0};
    while (fields.size) {
        PbField f;
        if (!pb_next(&fields, &f)) return;
        if (f.tag == 1u && f.wire == 2u && !parse_uid(f.bytes, &uid)) return;
    }
    while (body.size) {
        PbField f;
        if (!pb_next(&body, &f)) return;
        if (f.tag == 2u && f.wire == 2u) handle_event(uid, f.bytes);
    }
}

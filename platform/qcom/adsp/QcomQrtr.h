/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Qualcomm IPC router (QRTR v1) + QMI TLV parser + Service Locator responder. */
#ifndef QCOM_QRTR_H
#define QCOM_QRTR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_QRTR_HEADER 32u
#define QCOM_QRTR_PORT_CTRL 0xfffffffeu
#define QCOM_QRTR_NODE_BROADCAST 0xffffffffu
#define QCOM_QRTR_MAX_LOCAL 4u
#define QCOM_QRTR_MAX_REMOTE 32u

enum {
    QCOM_QRTR_DATA = 1,
    QCOM_QRTR_HELLO = 2,
    QCOM_QRTR_BYE = 3,
    QCOM_QRTR_NEW_SERVER = 4,
    QCOM_QRTR_DEL_SERVER = 5,
    QCOM_QRTR_DEL_CLIENT = 6,
    QCOM_QRTR_RESUME_TX = 7,
    QCOM_QRTR_EXIT = 8,
    QCOM_QRTR_PING = 9,
    QCOM_QRTR_NEW_LOOKUP = 10,
    QCOM_QRTR_DEL_LOOKUP = 11,
};

typedef struct QcomQrtr QcomQrtr;
typedef int (*QcomQrtrSend)(void *context, const uint8_t *packet, uint32_t length);
typedef void (*QcomQrtrReceive)(void *context, QcomQrtr *q, uint32_t port, uint32_t node,
                                uint32_t from_port, const uint8_t *data, uint32_t length);

struct QcomQrtr {
    uint32_t local_node, remote_node;
    uint8_t hello_sent, hello_received;
    QcomQrtrSend send;
    void *send_context;
    struct {
        uint32_t service, instance, port;
        QcomQrtrReceive receive;
        void *context;
    } local[QCOM_QRTR_MAX_LOCAL];
    uint32_t local_count;
    struct {
        uint32_t service, instance, node, port;
    } remote[QCOM_QRTR_MAX_REMOTE];
    uint32_t remote_count;
    uint32_t rx_packets, rx_data, rx_bad, rx_unrouted, tx_packets, tx_refused, confirm_rx, resumes_sent;
};

void qcom_qrtr_init(QcomQrtr *q, uint32_t local_node, QcomQrtrSend send, void *send_context);
int qcom_qrtr_add_service(QcomQrtr *q, uint32_t service, uint32_t instance, uint32_t port,
                          QcomQrtrReceive receive, void *context);
void qcom_qrtr_start(QcomQrtr *q);
int qcom_qrtr_receive(QcomQrtr *q, const uint8_t *packet, uint32_t length);
int qcom_qrtr_send_data(QcomQrtr *q, uint32_t from_port, uint32_t node, uint32_t port,
                        const uint8_t *data, uint32_t length);
int qcom_qrtr_find_remote(const QcomQrtr *q, uint32_t service);

#define QCOM_QMI_HEADER 7u
enum { QCOM_QMI_REQUEST = 0, QCOM_QMI_RESPONSE = 2, QCOM_QMI_INDICATION = 4 };
typedef struct {
    uint8_t type;
    uint16_t transaction, message;
    const uint8_t *tlvs;
    uint32_t length;
} QcomQmiMessage;

int qcom_qmi_parse(const uint8_t *data, uint32_t length, QcomQmiMessage *m);
const uint8_t *qcom_qmi_tlv(const QcomQmiMessage *m, uint8_t type, uint32_t *size);

#define QCOM_SERVLOC_SERVICE 0x40u
#define QCOM_SERVLOC_INSTANCE 0x101u
#define QCOM_SERVLOC_GET_DOMAIN_LIST 0x21u

typedef struct {
    const char *domain;
    uint32_t instance;
    const char *const *services;
} QcomPdDomain;

uint32_t qcom_servloc_answer(const QcomPdDomain *domains, unsigned count, const uint8_t *request,
                             uint32_t length, uint8_t *out, uint32_t capacity);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_QRTR_H */

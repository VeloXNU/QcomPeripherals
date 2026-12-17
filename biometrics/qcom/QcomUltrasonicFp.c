/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Qualcomm SM8850/SM8650 3D Ultrasonic Under-Display Fingerprint Transport. */
#include "QcomUltrasonicFp.h"
#include <string.h>

#define QBT_CMD_READ_ID     0x9Fu
#define QBT_CMD_CAPTURE     0xA1u
#define GF95_CMD_READ_ID    0xF0u
#define GF95_CMD_CAPTURE    0xF2u

int qcom_ultrasonic_fp_probe(qcom_ultrasonic_fp_t *dev) {
    if (!dev || !dev->bus.spi_xfer) return -1;
    if (dev->frame_w < 8 || dev->frame_h < 8 ||
        dev->frame_w > FP_FRAME_MAX_W || dev->frame_h > FP_FRAME_MAX_H) {
        return -2;
    }

    if (dev->bus.rail_enable && dev->bus.rail_enable(dev->bus.ctx, true) != 0) {
        return -3;
    }
    if (dev->bus.gpio_set) {
        dev->bus.gpio_set(dev->bus.ctx, dev->reset_gpio, false);
        if (dev->bus.delay_us) dev->bus.delay_us(dev->bus.ctx, 2000);
        dev->bus.gpio_set(dev->bus.ctx, dev->reset_gpio, true);
        if (dev->bus.delay_us) dev->bus.delay_us(dev->bus.ctx, 5000);
    }

    uint8_t tx[5] = { (dev->proto == QCOM_FP_PROTO_GOODIX_US) ? GF95_CMD_READ_ID : QBT_CMD_READ_ID, 0, 0, 0, 0 };
    uint8_t rx[5] = { 0 };
    if (dev->bus.spi_xfer(dev->bus.ctx, tx, rx, sizeof(tx)) != 0) {
        if (dev->bus.rail_enable) dev->bus.rail_enable(dev->bus.ctx, false);
        return -4;
    }
    uint32_t id = ((uint32_t)rx[1] << 24) | ((uint32_t)rx[2] << 16) | ((uint32_t)rx[3] << 8) | rx[4];
    if (id == 0u || id == 0xFFFFFFFFu) {
        if (dev->bus.rail_enable) dev->bus.rail_enable(dev->bus.ctx, false);
        return -5;
    }
    dev->chip_id = id;
    dev->powered = true;
    return 0;
}

void qcom_ultrasonic_fp_shutdown(qcom_ultrasonic_fp_t *dev) {
    if (!dev || !dev->powered) return;
    if (dev->bus.gpio_set) dev->bus.gpio_set(dev->bus.ctx, dev->reset_gpio, false);
    if (dev->bus.rail_enable) dev->bus.rail_enable(dev->bus.ctx, false);
    dev->powered = false;
}

typedef struct {
    qcom_ultrasonic_fp_t *dev;
    void (*user_on_event)(void *, const fp_event_t *);
    void *user_ctx;
} qcom_fp_bridge_ctx_t;

static qcom_fp_bridge_ctx_t g_bridge_ctx;

static int qcom_fp_capture(void *ctx, fp_raw_frame_t *out_frame, uint8_t *scratch, size_t scratch_len) {
    qcom_fp_bridge_ctx_t *b = (qcom_fp_bridge_ctx_t *)ctx;
    if (!b || !b->dev || !b->dev->powered || !out_frame || !scratch) return -1;
    qcom_ultrasonic_fp_t *dev = b->dev;
    size_t npix = (size_t)dev->frame_w * (size_t)dev->frame_h;
    if (scratch_len < npix + 4u) return -2;

    uint8_t cmd[4] = { (dev->proto == QCOM_FP_PROTO_GOODIX_US) ? GF95_CMD_CAPTURE : QBT_CMD_CAPTURE, 0, 0, 0 };
    uint8_t hdr[4] = { 0 };
    if (dev->bus.spi_xfer(dev->bus.ctx, cmd, hdr, sizeof(cmd)) != 0) return -3;
    if (dev->bus.spi_xfer(dev->bus.ctx, NULL, scratch, npix) != 0) return -4;

    out_frame->width = dev->frame_w;
    out_frame->height = dev->frame_h;
    out_frame->quality = hdr[1] ? hdr[1] : 85u;
    out_frame->wet_hint = (hdr[2] & 1u) != 0;
    out_frame->pixels = scratch;
    return 0;
}

static void qcom_fp_event_fwd(void *ctx, const fp_event_t *ev) {
    qcom_fp_bridge_ctx_t *b = (qcom_fp_bridge_ctx_t *)ctx;
    if (b && b->user_on_event) b->user_on_event(b->user_ctx, ev);
}

void qcom_ultrasonic_fp_bind_ops(qcom_ultrasonic_fp_t *dev, fp_sensor_ops_t *ops,
                                 void (*on_event)(void *, const fp_event_t *), void *ev_ctx) {
    if (!ops) return;
    g_bridge_ctx.dev = dev;
    g_bridge_ctx.user_on_event = on_event;
    g_bridge_ctx.user_ctx = ev_ctx;
    memset(ops, 0, sizeof(*ops));
    ops->set_hbm_spotlight = NULL; /* 3D Ultrasonic never flashes the OLED */
    ops->capture_frame = qcom_fp_capture;
    ops->on_event = qcom_fp_event_fwd;
    ops->ctx = &g_bridge_ctx;
}

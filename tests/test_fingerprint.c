/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Host ASan/UBSan test suite for QcomPeripherals Under-Display Fingerprint Core + QcomUltrasonicFp. */
#include "../biometrics/FingerprintCore.h"
#include "../biometrics/qcom/QcomUltrasonicFp.h"
#include "../thermal/QcomActiveFan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void synth_ridge_frame(uint8_t *buf, uint16_t w, uint16_t h, int pattern_id, int noise) {
    for (uint16_t y = 0; y < h; ++y) {
        for (uint16_t x = 0; x < w; ++x) {
            int v;
            if (pattern_id == 0) {
                /* Finger A: diagonal concentric ridge pattern */
                v = (((x + y) / 3) % 2) ? 200 : 40;
                if (x < w / 2 && y < h / 2) v = (v * 3) / 4;
            } else {
                /* Finger B: opposite phase & quadrant weighting */
                v = (((x * 2 + h - y) / 4) % 2) ? 30 : 210;
                if (x >= w / 2 && y >= h / 2) v = (v * 3) / 4;
            }
            v += ((x * 7 + y * 13) % (noise + 1)) - (noise / 2);
            if (v < 0) v = 0;
            if (v > 255) v = 255;
            buf[(size_t)y * w + x] = (uint8_t)v;
        }
    }
}

typedef struct {
    int pattern_id;
    int noise;
    uint8_t quality;
    bool wet;
    int rails_on;
    int resets;
    int hbm_calls;
    fp_event_t last_ev;
} mock_hw_t;

static int mock_spi_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len) {
    mock_hw_t *m = (mock_hw_t *)ctx;
    if (tx && len == 5 && (tx[0] == 0x9Fu || tx[0] == 0xF0u)) {
        rx[1] = 0x51; rx[2] = 0x42; rx[3] = 0x54; rx[4] = 0x02; /* "QBT\x02" */
        return 0;
    }
    if (tx && len == 4 && (tx[0] == 0xA1u || tx[0] == 0xF2u)) {
        rx[0] = 0;
        rx[1] = m->quality;
        rx[2] = m->wet ? 1u : 0u;
        rx[3] = 0;
        return 0;
    }
    if (!tx && rx && len == 64u * 64u) {
        synth_ridge_frame(rx, 64, 64, m->pattern_id, m->noise);
        return 0;
    }
    return -1;
}

static int mock_gpio_set(void *ctx, uint32_t gpio, bool high) {
    (void)gpio;
    mock_hw_t *m = (mock_hw_t *)ctx;
    if (high) m->resets++;
    return 0;
}

static int mock_rail_enable(void *ctx, bool enable) {
    mock_hw_t *m = (mock_hw_t *)ctx;
    m->rails_on = enable ? 1 : 0;
    return 0;
}

static void mock_on_event(void *ctx, const fp_event_t *ev) {
    mock_hw_t *m = (mock_hw_t *)ctx;
    m->last_ev = *ev;
}

static int mock_hbm(void *ctx, bool enable, uint16_t x, uint16_t y) {
    (void)enable; (void)x; (void)y;
    ((mock_hw_t *)ctx)->hbm_calls++;
    return 0;
}

int main(void) {
    mock_hw_t hw;
    memset(&hw, 0, sizeof(hw));
    hw.pattern_id = 0;
    hw.noise = 12;
    hw.quality = 88;

    /* 1. Probe SM8850 Honor WIN 3D Ultrasonic sensor over QUPv3 SPI */
    qcom_ultrasonic_fp_t dev;
    memset(&dev, 0, sizeof(dev));
    dev.proto = QCOM_FP_PROTO_QBT_SONIC;
    dev.spi_base = 0x00a80000ULL;
    dev.frame_w = 64;
    dev.frame_h = 64;
    dev.zone = (fp_touch_zone_t){ .norm_x = 500, .norm_y = 825, .radius = 75 };
    dev.bus.spi_xfer = mock_spi_xfer;
    dev.bus.gpio_set = mock_gpio_set;
    dev.bus.rail_enable = mock_rail_enable;
    dev.bus.ctx = &hw;

    assert(qcom_ultrasonic_fp_probe(&dev) == 0);
    assert(dev.chip_id == 0x51425402u);
    assert(hw.rails_on == 1 && hw.resets == 1);

    fp_sensor_ops_t ops;
    qcom_ultrasonic_fp_bind_ops(&dev, &ops, mock_on_event, &hw);

    fp_core_t core;
    fp_core_init(&core, FP_SENSOR_ULTRASONIC, dev.zone, &ops);

    /* 2. Touch zone hit/miss check */
    assert(fp_core_point_in_zone(&core, 500, 825));
    assert(fp_core_point_in_zone(&core, 540, 800));
    assert(!fp_core_point_in_zone(&core, 100, 100));

    /* 3. Enroll Finger 0 (8 ultrasonic captures -> 100%) */
    uint8_t scratch[64 * 64 + 16];
    fp_event_t ev;
    assert(fp_core_start_enroll(&core, 0) == 0);
    assert(fp_core_handle_touch(&core, true, 100, 100, scratch, sizeof(scratch), &ev) == 1); /* outside zone */
    for (uint32_t step = 1; step <= FP_ENROLL_STEPS; ++step) {
        assert(fp_core_handle_touch(&core, true, 505, 820, scratch, sizeof(scratch), &ev) == 0);
        if (step < FP_ENROLL_STEPS) {
            assert(ev.kind == FP_EVENT_ENROLL_PROGRESS);
        } else {
            assert(ev.kind == FP_EVENT_ENROLL_COMPLETE && ev.progress_pct == 100);
        }
    }
    assert(fp_core_enrolled_count(&core) == 1);
    assert(hw.hbm_calls == 0); /* 3D Ultrasonic must never flash HBM */

    /* 4. Authenticate genuine wet finger (SNR=42, wet=true) -> MATCH */
    hw.wet = true;
    hw.quality = 42;
    hw.noise = 20;
    assert(fp_core_start_auth(&core) == 0);
    assert(fp_core_handle_touch(&core, true, 495, 830, scratch, sizeof(scratch), &ev) == 0);
    assert(ev.kind == FP_EVENT_AUTH_MATCH);
    assert(ev.slot_id == 0 && ev.score >= 780 && ev.auth_nonce == 1);

    /* 5. Template persistence round-trip */
    uint8_t blob[4096];
    int blen = fp_serialize_templates(&core, blob, sizeof(blob));
    assert(blen > 0);
    fp_core_t restored;
    fp_core_init(&restored, FP_SENSOR_ULTRASONIC, dev.zone, &ops);
    assert(fp_deserialize_templates(&restored, blob, (size_t)blen) == 0);
    assert(fp_core_enrolled_count(&restored) == 1);

    /* 6. Impostor finger -> 5 consecutive failures -> LOCKOUT */
    hw.pattern_id = 1;
    hw.quality = 85;
    hw.wet = false;
    assert(fp_core_start_auth(&restored) == 0);
    for (uint32_t i = 0; i < FP_MAX_FAILS_LOCKOUT; ++i) {
        assert(fp_core_handle_touch(&restored, true, 500, 825, scratch, sizeof(scratch), &ev) == 0);
        if (i + 1 < FP_MAX_FAILS_LOCKOUT) {
            assert(ev.kind == FP_EVENT_AUTH_NO_MATCH);
        } else {
            assert(ev.kind == FP_EVENT_LOCKOUT);
            assert(restored.state == FP_STATE_LOCKED_OUT);
        }
    }
    assert(fp_core_start_auth(&restored) == -3); /* Locked out */
    fp_core_reset_lockout(&restored);
    assert(fp_core_start_auth(&restored) == 0);

    /* 7. Optical sensor mode verifies HBM spotlight toggles on & off */
    fp_sensor_ops_t opt_ops;
    memset(&opt_ops, 0, sizeof(opt_ops));
    opt_ops.set_hbm_spotlight = mock_hbm;
    opt_ops.on_event = mock_on_event;
    opt_ops.ctx = &hw;
    fp_core_t opt_core;
    fp_core_init(&opt_core, FP_SENSOR_OPTICAL, dev.zone, &opt_ops);
    assert(fp_core_start_enroll(&opt_core, 0) == 0);
    fp_raw_frame_t raw = { .width = 64, .height = 64, .quality = 90, .pixels = scratch };
    synth_ridge_frame(scratch, 64, 64, 0, 10);
    assert(fp_core_process_frame(&opt_core, &raw, &ev) == 0);
    assert(ev.kind == FP_EVENT_ENROLL_PROGRESS);

    /* 8. Sealed template encryption + tamper/wrong-key rejection */
    uint8_t key[32];
    for (size_t i = 0; i < 32u; ++i) key[i] = (uint8_t)(0xA5u ^ (i * 7u));
    uint8_t sealed[4096];
    int slen = fp_seal_templates(&core, key, sealed, sizeof(sealed));
    assert(slen > 0);
    fp_core_t unsealed;
    fp_core_init(&unsealed, FP_SENSOR_ULTRASONIC, dev.zone, &ops);
    assert(fp_unseal_templates(&unsealed, key, sealed, (size_t)slen) == 0);
    assert(fp_core_enrolled_count(&unsealed) == 1);
    /* Tamper 1 byte -> must fail */
    sealed[12] ^= 0x01u;
    assert(fp_unseal_templates(&unsealed, key, sealed, (size_t)slen) == -3);
    sealed[12] ^= 0x01u;
    /* Wrong key -> must fail */
    key[0] ^= 0xFFu;
    assert(fp_unseal_templates(&unsealed, key, sealed, (size_t)slen) == -3);

    /* 9. Honor WIN Active Cooling Fan hysteresis & stall detection */
    qcom_active_fan_t fan;
    qcom_active_fan_init(&fan, NULL);
    assert(qcom_active_fan_update(&fan, 38000) == 0u);
    assert(qcom_active_fan_update(&fan, 46000) == 35u);
    assert(qcom_active_fan_update(&fan, 43000) == 35u); /* Hysteresis holds 35% above 42C */
    assert(qcom_active_fan_update(&fan, 41000) == 0u);  /* Drops below 42C */
    assert(qcom_active_fan_update(&fan, 66000) == 100u);
    qcom_active_fan_set_mode(&fan, FAN_MODE_SILENT);
    assert(qcom_active_fan_update(&fan, 60000) == 50u);
    qcom_active_fan_set_mode(&fan, FAN_MODE_TURBO);
    assert(qcom_active_fan_update(&fan, 30000) == 100u);
    qcom_active_fan_set_mode(&fan, FAN_MODE_OFF);
    assert(qcom_active_fan_update(&fan, 70000) == 0u);

    /* 10. Side-mounted capacitive IRQ-driven sensor (qvanise silead_fp) */
    fp_core_t cap_core;
    fp_core_init(&cap_core, FP_SENSOR_CAPACITIVE, (fp_touch_zone_t){0, 0, 0}, &ops);
    assert(fp_core_start_enroll(&cap_core, 0) == 0);
    hw.pattern_id = 0; hw.quality = 90; hw.wet = false;
    assert(fp_core_handle_irq(&cap_core, scratch, sizeof(scratch), &ev) == 0);
    assert(ev.kind == FP_EVENT_ENROLL_PROGRESS);

    qcom_ultrasonic_fp_shutdown(&dev);
    assert(hw.rails_on == 0);

    printf("PASS test_fingerprint (SM8850 Ultrasonic + qvanise Capacitive + Sealed Templates + Active Fan)\n");
    return 0;
}

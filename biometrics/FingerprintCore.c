/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Hardware-agnostic Under-Display Fingerprint Core (3D Ultrasonic & Optical). */
#include "FingerprintCore.h"
#include <string.h>

#define FP_TEMPLATE_MAGIC 0x46505431u /* "FPT1" */

static void emit_event(const fp_core_t *core, const fp_event_t *ev, fp_event_t *out_ev) {
    if (out_ev) *out_ev = *ev;
    if (core->ops.on_event) core->ops.on_event(core->ops.ctx, ev);
}

static void set_hbm(fp_core_t *core, bool enable) {
    if (core->type != FP_SENSOR_OPTICAL) return; /* 3D Ultrasonic never needs screen flash */
    if (core->hbm_active == enable) return;
    if (core->ops.set_hbm_spotlight) {
        core->ops.set_hbm_spotlight(core->ops.ctx, enable, core->zone.norm_x, core->zone.norm_y);
    }
    core->hbm_active = enable;
}

void fp_core_init(fp_core_t *core, fp_sensor_type_t type, fp_touch_zone_t zone, const fp_sensor_ops_t *ops) {
    if (!core) return;
    memset(core, 0, sizeof(*core));
    core->type = type;
    core->state = FP_STATE_IDLE;
    core->zone = zone;
    if (ops) core->ops = *ops;
    for (uint32_t i = 0; i < FP_MAX_SLOTS; ++i) {
        core->slots[i].slot_id = i;
    }
    core->match_threshold = 780;
}

bool fp_core_point_in_zone(const fp_core_t *core, uint16_t norm_x, uint16_t norm_y) {
    if (!core || core->zone.radius == 0) return false;
    int32_t dx = (int32_t)norm_x - (int32_t)core->zone.norm_x;
    int32_t dy = (int32_t)norm_y - (int32_t)core->zone.norm_y;
    int32_t r = (int32_t)core->zone.radius;
    return (dx * dx + dy * dy) <= (r * r);
}

int fp_core_start_enroll(fp_core_t *core, uint32_t slot_id) {
    if (!core || slot_id >= FP_MAX_SLOTS) return -1;
    if (core->state == FP_STATE_FAULT) return -2;
    core->state = FP_STATE_ENROLLING;
    core->active_enroll_slot = slot_id;
    core->enroll_step = 0;
    memset(core->enroll_accum, 0, sizeof(core->enroll_accum));
    return 0;
}

int fp_core_start_auth(fp_core_t *core) {
    if (!core) return -1;
    if (core->state == FP_STATE_FAULT) return -2;
    if (core->consec_failures >= FP_MAX_FAILS_LOCKOUT) {
        core->state = FP_STATE_LOCKED_OUT;
        return -3;
    }
    if (fp_core_enrolled_count(core) == 0) return -4;
    core->state = FP_STATE_AUTHENTICATING;
    return 0;
}

void fp_core_cancel(fp_core_t *core) {
    if (!core) return;
    set_hbm(core, false);
    if (core->state == FP_STATE_ENROLLING || core->state == FP_STATE_AUTHENTICATING) {
        core->state = FP_STATE_IDLE;
    }
}

void fp_core_reset_lockout(fp_core_t *core) {
    if (!core) return;
    core->consec_failures = 0;
    if (core->state == FP_STATE_LOCKED_OUT) core->state = FP_STATE_IDLE;
}

int fp_core_delete_slot(fp_core_t *core, uint32_t slot_id) {
    if (!core || slot_id >= FP_MAX_SLOTS) return -1;
    memset(&core->slots[slot_id], 0, sizeof(core->slots[slot_id]));
    core->slots[slot_id].slot_id = slot_id;
    return 0;
}

uint32_t fp_core_enrolled_count(const fp_core_t *core) {
    if (!core) return 0;
    uint32_t n = 0;
    for (uint32_t i = 0; i < FP_MAX_SLOTS; ++i) {
        if (core->slots[i].occupied) n++;
    }
    return n;
}

/* Compute an 8x8 zero-mean ridge-contrast descriptor from an 8-bit ultrasonic/optical frame. */
int fp_extract_features(const fp_raw_frame_t *frame, int16_t out_feat[FP_FEATURE_DIM]) {
    if (!frame || !frame->pixels || !out_feat) return -1;
    if (frame->width < 8 || frame->height < 8 ||
        frame->width > FP_FRAME_MAX_W || frame->height > FP_FRAME_MAX_H) {
        return -1;
    }
    uint32_t cell_w = frame->width / 8u;
    uint32_t cell_h = frame->height / 8u;
    int32_t raw[FP_FEATURE_DIM];
    int64_t total = 0;

    for (uint32_t cy = 0; cy < 8u; ++cy) {
        for (uint32_t cx = 0; cx < 8u; ++cx) {
            int64_t sum = 0;
            int64_t grad = 0;
            uint32_t cnt = 0;
            for (uint32_t y = cy * cell_h; y < (cy + 1u) * cell_h; ++y) {
                const uint8_t *row = frame->pixels + (size_t)y * frame->width;
                for (uint32_t x = cx * cell_w; x < (cx + 1u) * cell_w; ++x) {
                    int32_t p = row[x];
                    sum += p;
                    if (x + 1u < frame->width) {
                        int32_t dx = (int32_t)row[x + 1u] - p;
                        grad += (dx < 0) ? -dx : dx;
                    }
                    cnt++;
                }
            }
            /* Combine local mean intensity + horizontal ridge gradient energy. */
            int32_t val = (cnt > 0) ? (int32_t)((sum * 4 + grad * 8) / (int64_t)cnt) : 0;
            raw[cy * 8u + cx] = val;
            total += val;
        }
    }
    int32_t mean = (int32_t)(total / (int64_t)FP_FEATURE_DIM);
    for (uint32_t i = 0; i < FP_FEATURE_DIM; ++i) {
        int32_t v = raw[i] - mean;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out_feat[i] = (int16_t)v;
    }
    return 0;
}

static uint64_t isqrt64(uint64_t n) {
    uint64_t x = n, y = (x + 1u) >> 1;
    while (y < x) {
        x = y;
        y = (x + n / x) >> 1;
    }
    return x;
}

/* Normalized cosine similarity mapped to 0..1000. */
uint16_t fp_match_score(const int16_t a[FP_FEATURE_DIM], const int16_t b[FP_FEATURE_DIM]) {
    if (!a || !b) return 0;
    int64_t dot = 0;
    uint64_t na = 0, nb = 0;
    for (uint32_t i = 0; i < FP_FEATURE_DIM; ++i) {
        int64_t va = a[i];
        int64_t vb = b[i];
        dot += va * vb;
        na += (uint64_t)(va * va);
        nb += (uint64_t)(vb * vb);
    }
    if (dot <= 0 || na == 0 || nb == 0) return 0;
    uint64_t denom = isqrt64(na) * isqrt64(nb);
    if (denom == 0) return 0;
    uint64_t score = ((uint64_t)dot * 1000u) / denom;
    return (score > 1000u) ? 1000u : (uint16_t)score;
}

int fp_core_process_frame(fp_core_t *core, const fp_raw_frame_t *frame, fp_event_t *out_ev) {
    if (!core || !frame) return -1;
    fp_event_t ev;
    memset(&ev, 0, sizeof(ev));

    /* Ultrasonic handles wet fingers with slightly lower raw SNR floor (35 vs 50). */
    uint8_t min_q = (core->type == FP_SENSOR_ULTRASONIC && frame->wet_hint) ? 35u : 50u;
    if (frame->quality < min_q) {
        ev.kind = FP_EVENT_LOW_QUALITY;
        emit_event(core, &ev, out_ev);
        return 0;
    }

    int16_t feat[FP_FEATURE_DIM];
    if (fp_extract_features(frame, feat) != 0) return -1;

    if (core->state == FP_STATE_ENROLLING) {
        for (uint32_t i = 0; i < FP_FEATURE_DIM; ++i) {
            core->enroll_accum[i] += feat[i];
        }
        core->enroll_step++;
        ev.slot_id = core->active_enroll_slot;
        ev.progress_pct = (uint8_t)((core->enroll_step * 100u) / FP_ENROLL_STEPS);
        if (core->enroll_step >= FP_ENROLL_STEPS) {
            fp_template_t *slot = &core->slots[core->active_enroll_slot];
            slot->occupied = true;
            slot->samples_merged = core->enroll_step;
            for (uint32_t i = 0; i < FP_FEATURE_DIM; ++i) {
                slot->features[i] = (int16_t)(core->enroll_accum[i] / (int32_t)core->enroll_step);
            }
            core->state = FP_STATE_IDLE;
            ev.kind = FP_EVENT_ENROLL_COMPLETE;
            ev.progress_pct = 100;
        } else {
            ev.kind = FP_EVENT_ENROLL_PROGRESS;
        }
        emit_event(core, &ev, out_ev);
        return 0;
    }

    if (core->state == FP_STATE_AUTHENTICATING) {
        uint16_t best_score = 0;
        uint32_t best_slot = 0;
        for (uint32_t i = 0; i < FP_MAX_SLOTS; ++i) {
            if (!core->slots[i].occupied) continue;
            uint16_t sc = fp_match_score(feat, core->slots[i].features);
            if (sc > best_score) {
                best_score = sc;
                best_slot = i;
            }
        }
        ev.score = best_score;
        ev.slot_id = best_slot;
        if (best_score >= core->match_threshold) {
            core->consec_failures = 0;
            core->state = FP_STATE_IDLE;
            core->nonce_counter++;
            ev.kind = FP_EVENT_AUTH_MATCH;
            ev.auth_nonce = core->nonce_counter;
        } else {
            core->consec_failures++;
            if (core->consec_failures >= FP_MAX_FAILS_LOCKOUT) {
                core->state = FP_STATE_LOCKED_OUT;
                ev.kind = FP_EVENT_LOCKOUT;
            } else {
                ev.kind = FP_EVENT_AUTH_NO_MATCH;
            }
        }
        emit_event(core, &ev, out_ev);
        return 0;
    }

    return -2;
}

int fp_core_handle_touch(fp_core_t *core, bool down, uint16_t norm_x, uint16_t norm_y,
                         uint8_t *scratch, size_t scratch_len, fp_event_t *out_ev) {
    if (!core) return -1;
    if (core->state != FP_STATE_ENROLLING && core->state != FP_STATE_AUTHENTICATING) {
        return 1; /* Not actively listening */
    }
    if (!down) {
        set_hbm(core, false);
        fp_event_t up_ev = { .kind = FP_EVENT_FINGER_UP };
        emit_event(core, &up_ev, out_ev);
        return 0;
    }
    if (!fp_core_point_in_zone(core, norm_x, norm_y)) {
        return 1; /* Touch outside under-display sensor zone */
    }
    set_hbm(core, true);
    if (!core->ops.capture_frame) {
        set_hbm(core, false);
        return -2;
    }
    fp_raw_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    int rc = core->ops.capture_frame(core->ops.ctx, &frame, scratch, scratch_len);
    set_hbm(core, false);
    if (rc != 0) return rc;
    return fp_core_process_frame(core, &frame, out_ev);
}

int fp_core_handle_irq(fp_core_t *core, uint8_t *scratch, size_t scratch_len, fp_event_t *out_ev) {
    if (!core) return -1;
    if (core->state != FP_STATE_ENROLLING && core->state != FP_STATE_AUTHENTICATING) {
        return 1;
    }
    if (!core->ops.capture_frame) return -2;
    fp_raw_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    int rc = core->ops.capture_frame(core->ops.ctx, &frame, scratch, scratch_len);
    if (rc != 0) return rc;
    return fp_core_process_frame(core, &frame, out_ev);
}

int fp_serialize_templates(const fp_core_t *core, uint8_t *buf, size_t buf_len) {
    if (!core || !buf) return -1;
    size_t needed = sizeof(uint32_t) + sizeof(core->slots);
    if (buf_len < needed) return -1;
    uint32_t magic = FP_TEMPLATE_MAGIC;
    memcpy(buf, &magic, sizeof(magic));
    memcpy(buf + sizeof(magic), core->slots, sizeof(core->slots));
    return (int)needed;
}

int fp_deserialize_templates(fp_core_t *core, const uint8_t *buf, size_t buf_len) {
    if (!core || !buf) return -1;
    size_t needed = sizeof(uint32_t) + sizeof(core->slots);
    if (buf_len < needed) return -1;
    uint32_t magic = 0;
    memcpy(&magic, buf, sizeof(magic));
    if (magic != FP_TEMPLATE_MAGIC) return -2;
    memcpy(core->slots, buf + sizeof(magic), sizeof(core->slots));
    return 0;
}

static uint64_t fp_mac64(const uint8_t key[32], const uint8_t *data, size_t len) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < 32u; ++i) { h ^= key[i]; h *= 0x100000001b3ULL; }
    for (size_t i = 0; i < len; ++i) { h ^= data[i]; h *= 0x100000001b3ULL; }
    for (size_t i = 0; i < 32u; ++i) { h ^= key[31u - i]; h *= 0x100000001b3ULL; }
    return h;
}

static void fp_xor_keystream(const uint8_t key[32], uint8_t *buf, size_t len) {
    uint64_t s = fp_mac64(key, (const uint8_t *)"FPSEAL1", 7u);
    for (size_t i = 0; i < len; ++i) {
        s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
        uint8_t ks = (uint8_t)((s * 0x2545F4914F6CDD1DULL) >> 56);
        buf[i] ^= ks;
    }
}

int fp_seal_templates(const fp_core_t *core, const uint8_t key[32], uint8_t *out, size_t out_len) {
    if (!core || !key || !out) return -1;
    size_t plain_sz = sizeof(uint32_t) + sizeof(core->slots);
    if (out_len < plain_sz + sizeof(uint64_t)) return -1;
    int n = fp_serialize_templates(core, out, plain_sz);
    if (n < 0) return n;
    fp_xor_keystream(key, out, plain_sz);
    uint64_t tag = fp_mac64(key, out, plain_sz);
    memcpy(out + plain_sz, &tag, sizeof(tag));
    return (int)(plain_sz + sizeof(tag));
}

int fp_unseal_templates(fp_core_t *core, const uint8_t key[32], const uint8_t *in, size_t in_len) {
    if (!core || !key || !in) return -1;
    size_t plain_sz = sizeof(uint32_t) + sizeof(core->slots);
    if (in_len != plain_sz + sizeof(uint64_t)) return -1;
    uint64_t expected = fp_mac64(key, in, plain_sz);
    uint64_t got = 0;
    memcpy(&got, in + plain_sz, sizeof(got));
    if (expected != got) return -3; /* Tampered or wrong VeloSoftSep key */
    uint8_t tmp[sizeof(uint32_t) + sizeof(core->slots)];
    memcpy(tmp, in, plain_sz);
    fp_xor_keystream(key, tmp, plain_sz);
    return fp_deserialize_templates(core, tmp, plain_sz);
}

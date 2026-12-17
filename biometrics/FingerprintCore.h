/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Hardware-agnostic Under-Display Fingerprint Core (3D Ultrasonic & Optical). */
#ifndef QCOM_PERIPHERALS_FINGERPRINT_CORE_H
#define QCOM_PERIPHERALS_FINGERPRINT_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FP_MAX_SLOTS          5u
#define FP_ENROLL_STEPS       8u
#define FP_FEATURE_DIM        64u   /* 8x8 ridge-energy + gradient descriptor */
#define FP_MAX_FAILS_LOCKOUT  5u
#define FP_FRAME_MAX_W        256u
#define FP_FRAME_MAX_H        256u

typedef enum {
    FP_SENSOR_ULTRASONIC = 1, /* 3D ultrasonic (no screen flash, wet-finger capable) */
    FP_SENSOR_OPTICAL    = 2, /* Under-display optical (requires DPU HBM spotlight) */
    FP_SENSOR_CAPACITIVE = 3, /* Side/button capacitive (IRQ-driven, e.g. qvanise silead_fp) */
} fp_sensor_type_t;

typedef enum {
    FP_STATE_IDLE = 0,
    FP_STATE_ENROLLING,
    FP_STATE_AUTHENTICATING,
    FP_STATE_LOCKED_OUT,
    FP_STATE_FAULT,
} fp_state_t;

typedef enum {
    FP_EVENT_NONE = 0,
    FP_EVENT_FINGER_DOWN,
    FP_EVENT_FINGER_UP,
    FP_EVENT_ENROLL_PROGRESS,
    FP_EVENT_ENROLL_COMPLETE,
    FP_EVENT_AUTH_MATCH,
    FP_EVENT_AUTH_NO_MATCH,
    FP_EVENT_LOCKOUT,
    FP_EVENT_LOW_QUALITY,
} fp_event_kind_t;

typedef struct {
    uint16_t norm_x;   /* 0..1000 normalized X center of under-display sensor zone */
    uint16_t norm_y;   /* 0..1000 normalized Y center of under-display sensor zone */
    uint16_t radius;   /* 0..500 normalized hit radius */
} fp_touch_zone_t;

typedef struct {
    uint16_t width;
    uint16_t height;
    uint8_t  quality;  /* 0..100 sensor-reported quality (e.g., ultrasonic SNR) */
    bool     wet_hint; /* true if ultrasonic wet-finger compensation active */
    const uint8_t *pixels; /* width * height 8-bit ridge intensity map */
} fp_raw_frame_t;

typedef struct {
    uint32_t slot_id;
    bool     occupied;
    uint8_t  samples_merged;
    int16_t  features[FP_FEATURE_DIM];
} fp_template_t;

typedef struct {
    fp_event_kind_t kind;
    uint32_t        slot_id;
    uint8_t         progress_pct; /* 0..100 for ENROLL_PROGRESS */
    uint16_t        score;        /* 0..1000 similarity score for AUTH_* */
    uint64_t        auth_nonce;   /* monotonic anti-replay token on AUTH_MATCH */
} fp_event_t;

typedef struct {
    /* Optional DPU HBM spotlight callback (used only for FP_SENSOR_OPTICAL). */
    int (*set_hbm_spotlight)(void *ctx, bool enable, uint16_t norm_x, uint16_t norm_y);
    /* Capture a raw ridge frame from the hardware sensor. Returns 0 on success. */
    int (*capture_frame)(void *ctx, fp_raw_frame_t *out_frame, uint8_t *scratch, size_t scratch_len);
    /* Optional callback invoked on every state/auth/enroll event. */
    void (*on_event)(void *ctx, const fp_event_t *ev);
    void *ctx;
} fp_sensor_ops_t;

typedef struct {
    fp_sensor_type_t type;
    fp_state_t       state;
    fp_touch_zone_t  zone;
    fp_sensor_ops_t  ops;
    fp_template_t    slots[FP_MAX_SLOTS];
    uint32_t         active_enroll_slot;
    uint8_t          enroll_step;
    int32_t          enroll_accum[FP_FEATURE_DIM];
    uint32_t         consec_failures;
    uint64_t         nonce_counter;
    uint16_t         match_threshold; /* 0..1000, default 780 */
    bool             hbm_active;
} fp_core_t;

void fp_core_init(fp_core_t *core, fp_sensor_type_t type, fp_touch_zone_t zone, const fp_sensor_ops_t *ops);
bool fp_core_point_in_zone(const fp_core_t *core, uint16_t norm_x, uint16_t norm_y);

int  fp_core_start_enroll(fp_core_t *core, uint32_t slot_id);
int  fp_core_start_auth(fp_core_t *core);
void fp_core_cancel(fp_core_t *core);
void fp_core_reset_lockout(fp_core_t *core);
int  fp_core_delete_slot(fp_core_t *core, uint32_t slot_id);
uint32_t fp_core_enrolled_count(const fp_core_t *core);

/* Feed a touch down/up event (normalized 0..1000 coordinates). Returns 0 if handled. */
int  fp_core_handle_touch(fp_core_t *core, bool down, uint16_t norm_x, uint16_t norm_y,
                          uint8_t *scratch, size_t scratch_len, fp_event_t *out_ev);

/* Physical IRQ trigger for side-mounted capacitive sensors (no screen zone check / no HBM). */
int  fp_core_handle_irq(fp_core_t *core, uint8_t *scratch, size_t scratch_len, fp_event_t *out_ev);

/* Direct frame processing (for SPI IRQ-driven ultrasonic sensors or unit tests). */
int  fp_core_process_frame(fp_core_t *core, const fp_raw_frame_t *frame, fp_event_t *out_ev);

/* Feature extraction & template serialization (for VeloSoftSep / /var persistence). */
int  fp_extract_features(const fp_raw_frame_t *frame, int16_t out_feat[FP_FEATURE_DIM]);
uint16_t fp_match_score(const int16_t a[FP_FEATURE_DIM], const int16_t b[FP_FEATURE_DIM]);
int  fp_serialize_templates(const fp_core_t *core, uint8_t *buf, size_t buf_len);
int  fp_deserialize_templates(fp_core_t *core, const uint8_t *buf, size_t buf_len);
/* Authenticated encryption (keystream + 64-bit MAC tag) for VeloSoftSep /var persistence. */
int  fp_seal_templates(const fp_core_t *core, const uint8_t key[32], uint8_t *out, size_t out_len);
int  fp_unseal_templates(fp_core_t *core, const uint8_t key[32], const uint8_t *in, size_t in_len);

#ifdef __cplusplus
}
#endif

#endif /* QCOM_PERIPHERALS_FINGERPRINT_CORE_H */

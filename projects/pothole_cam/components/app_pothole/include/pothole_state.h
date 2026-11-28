// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pothole_source.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POTHOLE_STATE_DEFAULT_THRESHOLD 0.5f
#define POTHOLE_STATE_DEFAULT_HOLD_MS 2000u

typedef enum {
    POTHOLE_VIEW_CONNECTING = 0,
    POTHOLE_VIEW_SCANNING,
    POTHOLE_VIEW_POTHOLE,
    POTHOLE_VIEW_OFFLINE,
    POTHOLE_VIEW_ERROR,
} pothole_view_t;

typedef struct {
    float threshold;  /**< Detections below this confidence are ignored. */
    uint32_t hold_ms; /**< Alert stays visible this long after the last positive. */
} pothole_state_config_t;

/** What the screen should show; a value copy with no pointers. */
typedef struct {
    pothole_view_t view;
    pothole_net_t net;
    pothole_err_t error;     /**< Reason for POTHOLE_VIEW_ERROR. */
    uint8_t count;           /**< Potholes above threshold in the last positive. */
    uint8_t confidence_pct;  /**< Highest confidence of the last positive, 0..100. */
    uint32_t events;         /**< Cleared-to-active alert edges since boot. */
    uint32_t frames;         /**< Completed inferences observed (drives the scan strip). */
} pothole_display_t;

/** Pure state machine: no GSP, IDF or clock calls; the caller supplies now_ms. */
typedef struct {
    pothole_state_config_t config;
    bool have_seq;
    uint32_t last_seq;
    bool alert_active;
    uint32_t last_positive_ms;
    pothole_display_t display;
} pothole_state_t;

/** Initialize with config, or the defaults when config is NULL. */
void pothole_state_init(pothole_state_t *state, const pothole_state_config_t *config);

/** Feed the latest snapshot (or NULL when none is available yet) at now_ms.
 * Returns true when the display value changed. */
bool pothole_state_update(pothole_state_t *state, const pothole_source_snapshot_t *snapshot,
                          uint32_t now_ms);

#ifdef __cplusplus
}
#endif

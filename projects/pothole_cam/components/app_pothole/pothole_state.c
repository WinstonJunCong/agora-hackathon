// SPDX-License-Identifier: Apache-2.0

#include "pothole_state.h"

#include <string.h>

void pothole_state_init(pothole_state_t *state, const pothole_state_config_t *config)
{
    memset(state, 0, sizeof(*state));
    if (config) {
        state->config = *config;
    } else {
        state->config.threshold = POTHOLE_STATE_DEFAULT_THRESHOLD;
        state->config.hold_ms = POTHOLE_STATE_DEFAULT_HOLD_MS;
    }
    state->display.view = POTHOLE_VIEW_CONNECTING;
    state->display.net = POTHOLE_NET_CONNECTING;
}

static uint8_t to_percent(float confidence)
{
    if (confidence <= 0.0f) {
        return 0;
    }
    if (confidence >= 1.0f) {
        return 100;
    }
    return (uint8_t)(confidence * 100.0f + 0.5f);
}

/* Count detections at or above threshold and report the highest confidence. */
static uint8_t count_above(const pothole_source_snapshot_t *snapshot, float threshold,
                           float *best)
{
    uint8_t count = 0;
    *best = 0.0f;
    const uint8_t n = snapshot->count < POTHOLE_SOURCE_MAX_DETECTIONS
                      ? snapshot->count : POTHOLE_SOURCE_MAX_DETECTIONS;
    for (uint8_t i = 0; i < n; ++i) {
        const float c = snapshot->detections[i].confidence;
        if (c >= threshold) {
            ++count;
            if (c > *best) {
                *best = c;
            }
        }
    }
    return count;
}

/* Consume a newly completed inference: record positives and count alert edges. */
static void observe_result(pothole_state_t *state, const pothole_source_snapshot_t *snapshot,
                           uint32_t now_ms)
{
    state->display.frames++;
    if (snapshot->infer != POTHOLE_INFER_OK) {
        return;
    }
    float best = 0.0f;
    const uint8_t count = count_above(snapshot, state->config.threshold, &best);
    if (count == 0) {
        return;
    }
    if (!state->alert_active) {
        state->alert_active = true;
        state->display.events++;
    }
    state->last_positive_ms = now_ms;
    state->display.count = count;
    state->display.confidence_pct = to_percent(best);
}

static bool display_equal(const pothole_display_t *a, const pothole_display_t *b)
{
    return a->view == b->view && a->net == b->net && a->error == b->error &&
           a->count == b->count && a->confidence_pct == b->confidence_pct &&
           a->events == b->events && a->frames == b->frames;
}

bool pothole_state_update(pothole_state_t *state, const pothole_source_snapshot_t *snapshot,
                          uint32_t now_ms)
{
    const pothole_display_t before = state->display;

    if (snapshot && (!state->have_seq || snapshot->seq != state->last_seq)) {
        state->have_seq = true;
        state->last_seq = snapshot->seq;
        observe_result(state, snapshot, now_ms);
    }
    /* Unsigned subtraction keeps the hold correct across a now_ms wrap. */
    if (state->alert_active && now_ms - state->last_positive_ms >= state->config.hold_ms) {
        state->alert_active = false;
    }

    pothole_display_t *d = &state->display;
    d->net = snapshot ? snapshot->net : POTHOLE_NET_CONNECTING;
    d->error = POTHOLE_ERR_NONE;
    if (!snapshot || d->net == POTHOLE_NET_CONNECTING) {
        d->view = POTHOLE_VIEW_CONNECTING;
    } else if (d->net != POTHOLE_NET_ONLINE) {
        d->view = POTHOLE_VIEW_OFFLINE;
    } else if (snapshot->infer == POTHOLE_INFER_ERROR) {
        d->view = POTHOLE_VIEW_ERROR;
        d->error = snapshot->error;
    } else if (state->alert_active) {
        d->view = POTHOLE_VIEW_POTHOLE;
    } else if (snapshot->infer == POTHOLE_INFER_OK) {
        d->view = POTHOLE_VIEW_SCANNING;
    } else {
        d->view = POTHOLE_VIEW_CONNECTING;
    }
    return !display_equal(&before, d);
}

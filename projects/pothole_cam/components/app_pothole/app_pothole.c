// SPDX-License-Identifier: Apache-2.0

#include "app_pothole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Canvas calls take the raw bind id; expose it only inside this component. */
#define GSP_BUNDLE_ENABLE_RAW_IDS 1
#include "bundle_gsp.h"
#include "pothole_source.h"

#define TICK_MS 100
#define LANE_DASHES 5
#define TEXT_LEN 40

/* Last text pushed to each bound label, so unchanged text is not re-sent. */
typedef struct {
    char headline[TEXT_LEN];
    char detail[TEXT_LEN];
    char total[TEXT_LEN];
    char alert_total[TEXT_LEN];
    char alert_detail[TEXT_LEN];
    char hud[TEXT_LEN];
} shown_text_t;

/* Only this implementation can observe or mutate controller state. */
struct app_pothole {
    esp_gsp_handle_t ui;
    void *timer;
    uint32_t now_ms;
    uint32_t ticks;
    pothole_state_t state;
    pothole_source_snapshot_t snapshot;
    bool have_snapshot;
    bool applied_once;
    pothole_view_t shown_view;
    int shown_lane;
    int shown_no_camera;
    shown_text_t shown;
    char scratch[TEXT_LEN];
    esp_gsp_err_t last_error;
};

static esp_gsp_err_t (*const lane_visible[LANE_DASHES])(esp_gsp_handle_t, bool) = {
    gsp_pothole_lane_0_set_visible, gsp_pothole_lane_1_set_visible,
    gsp_pothole_lane_2_set_visible, gsp_pothole_lane_3_set_visible,
    gsp_pothole_lane_4_set_visible,
};

uint16_t app_pothole_camera_bind(void)
{
    return GSP_POTHOLE_BIND_CAMERA;
}

static void remember_error(struct app_pothole *c, esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        c->last_error = err;
    }
}

/* Push text only when it differs from what the label already shows. */
static void set_text(struct app_pothole *c, char *shown, const char *text,
                     esp_gsp_err_t (*setter)(esp_gsp_handle_t, const char *))
{
    if (strcmp(shown, text) == 0) {
        return;
    }
    const esp_gsp_err_t err = setter(c->ui, text);
    remember_error(c, err);
    if (err == ESP_GSP_OK) {
        snprintf(shown, TEXT_LEN, "%s", text);
    }
}

static const char *error_reason(pothole_err_t err)
{
    switch (err) {
    case POTHOLE_ERR_TIMEOUT:      return "Timed out, retrying";
    case POTHOLE_ERR_UNREACHABLE:  return "No internet, retrying";
    case POTHOLE_ERR_UNAUTHORIZED: return "API key rejected";
    case POTHOLE_ERR_SERVER:       return "Model failed, retrying";
    case POTHOLE_ERR_BAD_RESPONSE: return "Bad reply, retrying";
    case POTHOLE_ERR_TLS:          return "TLS check failed";
    case POTHOLE_ERR_NONE:
    default:                       return "Retrying";
    }
}

/* Headline and detail line for the dark strip. */
static void strip_copy(const pothole_display_t *d, bool online_waiting,
                       const char **headline, const char **detail)
{
    switch (d->view) {
    case POTHOLE_VIEW_SCANNING:
        *headline = "Road clear";
        *detail = "Checking each frame";
        break;
    case POTHOLE_VIEW_OFFLINE:
        if (d->net == POTHOLE_NET_UNCONFIGURED) {
            *headline = "No Wi-Fi";
            *detail = "Set it up in Vibe Mode";
        } else {
            *headline = "Wi-Fi lost";
            *detail = "Reconnecting";
        }
        break;
    case POTHOLE_VIEW_ERROR:
        *headline = "Model error";
        *detail = error_reason(d->error);
        break;
    case POTHOLE_VIEW_POTHOLE:
        /* Drawn on the alert strip; keep the dark strip coherent anyway. */
        *headline = "Pothole ahead";
        *detail = "";
        break;
    case POTHOLE_VIEW_CONNECTING:
    default:
        *headline = "Connecting";
        *detail = online_waiting ? "Waiting for the model" : "Joining Wi-Fi";
        break;
    }
}

static void apply(struct app_pothole *c)
{
    const pothole_display_t *d = &c->state.display;
    const bool alert = d->view == POTHOLE_VIEW_POTHOLE;

    if (!c->applied_once || c->shown_view != d->view) {
        remember_error(c, gsp_pothole_strip_set_visible(c->ui, !alert));
        remember_error(c, gsp_pothole_alert_set_visible(c->ui, alert));
        remember_error(c, gsp_pothole_err_dot_set_visible(c->ui, d->view == POTHOLE_VIEW_ERROR));
        c->shown_view = d->view;
    }

    const int no_camera = c->have_snapshot && !c->snapshot.camera_ok;
    if (!c->applied_once || c->shown_no_camera != no_camera) {
        remember_error(c, gsp_pothole_no_camera_set_visible(c->ui, no_camera));
        c->shown_no_camera = no_camera;
    }

    const char *headline;
    const char *detail;
    const bool online_waiting = c->have_snapshot && c->snapshot.net == POTHOLE_NET_ONLINE;
    strip_copy(d, online_waiting, &headline, &detail);
    set_text(c, c->shown.headline, headline, gsp_pothole_headline_set_text);
    set_text(c, c->shown.detail, detail, gsp_pothole_detail_set_text);

    snprintf(c->scratch, TEXT_LEN, "%u found", (unsigned)d->events);
    set_text(c, c->shown.total, c->scratch, gsp_pothole_total_set_text);
    set_text(c, c->shown.alert_total, c->scratch, gsp_pothole_alert_total_set_text);

    if (alert) {
        snprintf(c->scratch, TEXT_LEN, "%u in view, %u%% sure",
                 (unsigned)d->count, (unsigned)d->confidence_pct);
        set_text(c, c->shown.alert_detail, c->scratch, gsp_pothole_alert_detail_set_text);
    }

    const unsigned fps = c->have_snapshot ? c->snapshot.preview_fps : 0;
    const uint32_t model_ms = c->have_snapshot ? c->snapshot.model_ms : 0;
    if (model_ms) {
        snprintf(c->scratch, TEXT_LEN, "%u fps, model %u ms", fps, (unsigned)model_ms);
    } else {
        snprintf(c->scratch, TEXT_LEN, "%u fps, model --", fps);
    }
    set_text(c, c->shown.hud, c->scratch, gsp_pothole_hud_text_set_text);

    /* Signature: while scanning, the lit lane dash steps once per analysed frame. */
    const int lane = d->view == POTHOLE_VIEW_SCANNING ? (int)(d->frames % LANE_DASHES) : -1;
    if (!c->applied_once || lane != c->shown_lane) {
        for (int i = 0; i < LANE_DASHES; ++i) {
            remember_error(c, lane_visible[i](c->ui, i == lane));
        }
        c->shown_lane = lane;
    }
    c->applied_once = true;
}

static void tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_pothole *c = ctx;
    c->ticks++;
    c->now_ms += TICK_MS;
    if (pothole_source_read(&c->snapshot)) {
        c->have_snapshot = true;
    }
    pothole_state_update(&c->state, c->have_snapshot ? &c->snapshot : NULL, c->now_ms);
    apply(c);
}

esp_gsp_err_t app_pothole_create(esp_gsp_handle_t ui, app_pothole_handle_t *out_handle)
{
    if (!out_handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_handle = NULL;
    if (!ui) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_pothole *c = calloc(1, sizeof(*c));
    if (!c) {
        return ESP_GSP_ERR_NO_MEM;
    }
    c->ui = ui;
    c->shown_lane = -2;
    pothole_state_init(&c->state, NULL);
    /* Scene defaults stand in for "last shown" text until the first apply. */
    snprintf(c->shown.headline, TEXT_LEN, "%s", "Connecting");
    snprintf(c->shown.detail, TEXT_LEN, "%s", "Joining Wi-Fi");
    apply(c);
    esp_gsp_err_t err = c->last_error;
    if (err == ESP_GSP_OK) {
        /* Publish only a fully initialized context; ticks may start now. */
        c->timer = esp_gsp_timer_create(ui, TICK_MS, tick, c);
        if (!c->timer) {
            err = ESP_GSP_ERR_NO_MEM;
        }
    }
    if (err != ESP_GSP_OK) {
        free(c);
        return err;
    }
    *out_handle = c;
    return ESP_GSP_OK;
}

esp_gsp_err_t app_pothole_read(app_pothole_handle_t handle, app_pothole_snapshot_t *out_snapshot)
{
    if (!handle || !out_snapshot) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_snapshot = (app_pothole_snapshot_t) {
        .display = handle->state.display,
        .ticks = handle->ticks,
        .last_error = handle->last_error,
    };
    return ESP_GSP_OK;
}

esp_gsp_err_t app_pothole_destroy(app_pothole_handle_t *handle)
{
    if (!handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_pothole *c = *handle;
    if (!c) {
        return ESP_GSP_OK;
    }
    if (c->timer) {
        const esp_gsp_err_t err = esp_gsp_timer_delete(c->ui, c->timer);
        if (err != ESP_GSP_OK) {
            return err;
        }
        c->timer = NULL;
    }
    free(c);
    *handle = NULL;
    return ESP_GSP_OK;
}

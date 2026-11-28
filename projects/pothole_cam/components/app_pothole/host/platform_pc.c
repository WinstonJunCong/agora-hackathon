// SPDX-License-Identifier: Apache-2.0
/* Desktop adapter: the same controller as the device, fed by a scripted mock
 * detector and a procedurally drawn road preview on the camera Canvas. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_pothole.h"
#include "gsp_sim_bridge.h"
#include "pothole_overlay.h"
#include "pothole_source.h"

#define PREVIEW_W 480
#define PREVIEW_H 480
#define FRAME_MS 66          /* ~15 fps mock preview. */
#define RESULT_MS 1000       /* One mock inference per second. */
#define SCRIPT_MS 24000
#define MODEL_W 640          /* Mock model frame, as the real camera would send. */
#define MODEL_H 480

#define RGB565(r, g, b) (uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))

/* Mock pothole positions in model-frame pixels (center-cropped into the preview). */
static const pothole_detection_t k_hole_a = { .confidence = 0.83f, .x = 240, .y = 300, .w = 160, .h = 80 };
static const pothole_detection_t k_hole_b = { .confidence = 0.64f, .x = 420, .y = 220, .w = 96, .h = 52 };

/* The bridge ABI has no caller context; the adapter owns its state here. */
static struct {
    app_pothole_handle_t controller;
    void *timer;
    uint16_t *frame;              /* PREVIEW_W x PREVIEW_H RGB565, rendered per tick. */
    uint32_t t_ms;                /* Script time. */
    uint32_t next_result_ms;
    uint32_t result_ms;           /* When the current mock result was produced. */
    pothole_source_snapshot_t snap;
    unsigned draws;
} backend;

typedef enum { PHASE_JOINING, PHASE_WAITING, PHASE_CLEAR, PHASE_ONE, PHASE_MISS,
               PHASE_TWO, PHASE_ERROR, PHASE_NO_WIFI, PHASE_NO_CAMERA } phase_t;

/* Scripted sequence covering every pothole-alert-ui scenario (design D4). */
static phase_t phase_at(uint32_t t)
{
    if (t < 1500) return PHASE_JOINING;
    if (t < 3000) return PHASE_WAITING;
    if (t < 7000) return PHASE_CLEAR;
    if (t >= 9000 && t < 10000) return PHASE_MISS;   /* One missed frame inside the hold. */
    if (t < 11000) return PHASE_ONE;
    if (t < 14000) return PHASE_CLEAR;
    if (t < 16000) return PHASE_TWO;
    if (t < 19000) return PHASE_ERROR;
    if (t < 21000) return PHASE_NO_WIFI;
    return PHASE_NO_CAMERA;
}

static void publish_result(phase_t phase)
{
    pothole_source_snapshot_t *s = &backend.snap;
    s->seq++;
    s->model_ms = 590 + (s->seq * 37) % 120;
    s->frame_w = MODEL_W;
    s->frame_h = MODEL_H;
    s->count = 0;
    s->infer = POTHOLE_INFER_OK;
    s->error = POTHOLE_ERR_NONE;
    if (phase == PHASE_ONE) {
        s->detections[s->count++] = k_hole_a;
    } else if (phase == PHASE_TWO) {
        s->detections[s->count++] = k_hole_a;
        s->detections[0].confidence = 0.91f;
        s->detections[s->count++] = k_hole_b;
    } else if (phase == PHASE_ERROR) {
        s->infer = POTHOLE_INFER_ERROR;
        s->error = POTHOLE_ERR_TIMEOUT;
        s->model_ms = 8000;
    }
    backend.result_ms = backend.t_ms;
}

static void advance_script(void)
{
    const phase_t phase = phase_at(backend.t_ms);
    pothole_source_snapshot_t *s = &backend.snap;
    s->camera_ok = phase != PHASE_NO_CAMERA;
    s->preview_fps = s->camera_ok ? 1000 / FRAME_MS : 0;
    s->net = phase == PHASE_JOINING ? POTHOLE_NET_CONNECTING
             : phase == PHASE_NO_WIFI ? POTHOLE_NET_UNCONFIGURED : POTHOLE_NET_ONLINE;
    if (phase == PHASE_JOINING) {
        /* Restarting the loop: forget the model, like a fresh boot. */
        s->infer = POTHOLE_INFER_NONE;
        s->model_ms = 0;
        s->count = 0;
        backend.next_result_ms = 3000;
    } else if (phase != PHASE_WAITING && phase != PHASE_NO_WIFI &&
               backend.t_ms >= backend.next_result_ms) {
        publish_result(phase);
        backend.next_result_ms = backend.t_ms + RESULT_MS;
    }
}

bool pothole_source_read(pothole_source_snapshot_t *out)
{
    *out = backend.snap;
    return true;
}

static void fill(int x, int y, int w, int h, uint16_t color)
{
    for (int row = y < 0 ? 0 : y; row < y + h && row < PREVIEW_H; ++row) {
        for (int col = x < 0 ? 0 : x; col < x + w && col < PREVIEW_W; ++col) {
            backend.frame[row * PREVIEW_W + col] = color;
        }
    }
}

/* Dark ellipse where a mock detection is, so the box lands on something. */
static void draw_hole(const pothole_detection_t *det)
{
    int16_t x, y, w, h;
    if (!pothole_overlay_map_box(det, MODEL_W, MODEL_H, PREVIEW_W, PREVIEW_H, &x, &y, &w, &h)) {
        return;
    }
    const float cx = x + w / 2.0f, cy = y + h / 2.0f, rx = w / 2.0f - 8, ry = h / 2.0f - 6;
    for (int row = y; row < y + h; ++row) {
        for (int col = x; col < x + w; ++col) {
            const float dx = (col - cx) / rx, dy = (row - cy) / ry;
            if (dx * dx + dy * dy <= 1.0f) {
                backend.frame[row * PREVIEW_W + col] = RGB565(0x16, 0x16, 0x17);
            }
        }
    }
}

static void render_frame(void)
{
    const phase_t phase = phase_at(backend.t_ms);
    if (phase == PHASE_NO_CAMERA) {
        fill(0, 0, PREVIEW_W, PREVIEW_H, RGB565(0x0F, 0x0F, 0x10));
        return;
    }
    fill(0, 0, PREVIEW_W, 150, RGB565(0x5B, 0x61, 0x68));                 /* Sky. */
    fill(0, 150, PREVIEW_W, PREVIEW_H - 150, RGB565(0x2F, 0x2F, 0x31));   /* Asphalt. */
    /* Lane paint scrolls toward the viewer, so the preview visibly moves. */
    const int offset = (int)(backend.t_ms / 8 % 96);
    for (int y = 150 - 96 + offset; y < PREVIEW_H; y += 96) {
        fill(232, y, 16, 48, RGB565(0xD9, 0xD6, 0xCF));
    }
    if (phase == PHASE_ONE || phase == PHASE_MISS || phase == PHASE_TWO) {
        draw_hole(&k_hole_a);
    }
    if (phase == PHASE_TWO) {
        draw_hole(&k_hole_b);
    }
    const pothole_overlay_frame_t f = {
        .pixels = backend.frame, .stride_px = PREVIEW_W, .width = PREVIEW_W, .height = PREVIEW_H,
    };
    pothole_overlay_draw(&f, &backend.snap, POTHOLE_STATE_DEFAULT_THRESHOLD,
                         backend.result_ms, backend.t_ms);
}

/* Canvas draw callback: copy the requested region of the rendered frame. */
static void draw_camera(const esp_gsp_canvas_surface_t *surface, void *ctx)
{
    (void)ctx;
    for (uint16_t row = 0; row < surface->height; ++row) {
        const uint16_t *src = backend.frame + (size_t)(surface->y + row) * PREVIEW_W + surface->x;
        uint8_t *dst = (uint8_t *)surface->pixels + (size_t)row * surface->stride_bytes;
        if (surface->pixel_format == ESP_GSP_CANVAS_PIXEL_RGB565) {
            memcpy(dst, src, (size_t)surface->width * 2);
            continue;
        }
        for (uint16_t col = 0; col < surface->width; ++col) {
            const uint16_t p = src[col];
            dst[col * 3] = (uint8_t)((p >> 11) << 3);
            dst[col * 3 + 1] = (uint8_t)(((p >> 5) & 0x3F) << 2);
            dst[col * 3 + 2] = (uint8_t)((p & 0x1F) << 3);
        }
    }
    backend.draws++;
}

static void frame_tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ctx;
    backend.t_ms = (backend.t_ms + FRAME_MS) % SCRIPT_MS;
    advance_script();
    render_frame();
    (void)esp_gsp_canvas_invalidate(ui, app_pothole_camera_bind());
}

esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    backend.frame = calloc((size_t)PREVIEW_W * PREVIEW_H, sizeof(uint16_t));
    if (!backend.frame) {
        return ESP_GSP_ERR_NO_MEM;
    }
    advance_script();
    render_frame();
    esp_gsp_err_t err = app_pothole_create(ui, &backend.controller);
    if (err == ESP_GSP_OK) {
        err = esp_gsp_canvas_set_draw_cb(ui, app_pothole_camera_bind(), draw_camera, NULL);
    }
    if (err == ESP_GSP_OK) {
        backend.timer = esp_gsp_timer_create(ui, FRAME_MS, frame_tick, NULL);
        if (!backend.timer) {
            err = ESP_GSP_ERR_NO_MEM;
        }
    }
    return err;
}

void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    /* The bridge calls deinit after poll exits; no callbacks can use the state. */
    if (backend.timer) {
        (void)esp_gsp_timer_delete(ui, backend.timer);
        backend.timer = NULL;
    }
    (void)esp_gsp_canvas_stop(ui, app_pothole_camera_bind());
    app_pothole_snapshot_t snapshot;
    if (app_pothole_read(backend.controller, &snapshot) == ESP_GSP_OK) {
        fprintf(stderr, "pothole_backend: ticks=%u view=%d events=%u frames=%u draws=%u last_error=%d\n",
                (unsigned)snapshot.ticks, (int)snapshot.display.view,
                (unsigned)snapshot.display.events, (unsigned)snapshot.display.frames,
                backend.draws, (int)snapshot.last_error);
    }
    const esp_gsp_err_t err = app_pothole_destroy(&backend.controller);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "pothole_backend: cleanup failed (%d)\n", err);
    }
    free(backend.frame);
    backend.frame = NULL;
}

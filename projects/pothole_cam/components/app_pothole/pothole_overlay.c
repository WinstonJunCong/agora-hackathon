// SPDX-License-Identifier: Apache-2.0

#include "pothole_overlay.h"

#include <stdbool.h>

#define TAG_SCALE 4            /* 3x5 glyphs drawn at 12x20 preview pixels. */
#define TAG_PAD 4
#define GLYPH_W 3
#define GLYPH_H 5
#define TAG_TEXT_COLOR 0x10A2u /* #141415, the dark ink used on amber. */

/* 3x5 bitmaps for 0-9 and '%', one row per entry, bit 2 = leftmost column. */
static const uint8_t s_glyphs[11][GLYPH_H] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7},
    {5, 5, 7, 1, 1}, {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1},
    {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7}, {5, 1, 2, 4, 5},
};
#define GLYPH_PERCENT 10

static int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* Fill a rectangle, clipped to the frame. */
static void fill_rect(const pothole_overlay_frame_t *f, int x, int y, int w, int h, uint16_t color)
{
    const int x0 = clamp_int(x, 0, f->width);
    const int y0 = clamp_int(y, 0, f->height);
    const int x1 = clamp_int(x + w, 0, f->width);
    const int y1 = clamp_int(y + h, 0, f->height);
    for (int row = y0; row < y1; ++row) {
        uint16_t *line = f->pixels + (size_t)row * f->stride_px;
        for (int col = x0; col < x1; ++col) {
            line[col] = color;
        }
    }
}

static void stroke_rect(const pothole_overlay_frame_t *f, int x, int y, int w, int h)
{
    const int s = POTHOLE_OVERLAY_STROKE;
    fill_rect(f, x, y, w, s, POTHOLE_OVERLAY_COLOR);
    fill_rect(f, x, y + h - s, w, s, POTHOLE_OVERLAY_COLOR);
    fill_rect(f, x, y, s, h, POTHOLE_OVERLAY_COLOR);
    fill_rect(f, x + w - s, y, s, h, POTHOLE_OVERLAY_COLOR);
}

static void draw_glyph(const pothole_overlay_frame_t *f, int x, int y, unsigned glyph)
{
    for (int row = 0; row < GLYPH_H; ++row) {
        for (int col = 0; col < GLYPH_W; ++col) {
            if (s_glyphs[glyph][row] & (4u >> col)) {
                fill_rect(f, x + col * TAG_SCALE, y + row * TAG_SCALE, TAG_SCALE, TAG_SCALE,
                          TAG_TEXT_COLOR);
            }
        }
    }
}

/* Amber tag with "NN%" sitting on the box's top edge (inside if no room above). */
static void draw_tag(const pothole_overlay_frame_t *f, int box_x, int box_y, unsigned pct)
{
    unsigned digits[3];
    unsigned n = 0;
    do {
        digits[n++] = pct % 10;
        pct /= 10;
    } while (pct && n < 3);

    const int advance = (GLYPH_W + 1) * TAG_SCALE;
    const int tag_w = (int)(n + 1) * advance - TAG_SCALE + 2 * TAG_PAD;
    const int tag_h = GLYPH_H * TAG_SCALE + 2 * TAG_PAD;
    const int tag_y = box_y - tag_h >= 0 ? box_y - tag_h : box_y;
    fill_rect(f, box_x, tag_y, tag_w, tag_h, POTHOLE_OVERLAY_COLOR);

    int x = box_x + TAG_PAD;
    for (unsigned i = n; i-- > 0;) {
        draw_glyph(f, x, tag_y + TAG_PAD, digits[i]);
        x += advance;
    }
    draw_glyph(f, x, tag_y + TAG_PAD, GLYPH_PERCENT);
}

int pothole_overlay_map_box(const pothole_detection_t *det, uint16_t frame_w, uint16_t frame_h,
                            uint16_t preview_w, uint16_t preview_h,
                            int16_t *x, int16_t *y, int16_t *w, int16_t *h)
{
    if (!frame_w || !frame_h || !preview_w || !preview_h) {
        return 0;
    }
    /* The preview fills its area: scale by the larger ratio, crop the overflow. */
    const float sx = (float)preview_w / frame_w;
    const float sy = (float)preview_h / frame_h;
    const float scale = sx > sy ? sx : sy;
    const float off_x = (frame_w * scale - preview_w) / 2.0f;
    const float off_y = (frame_h * scale - preview_h) / 2.0f;

    int x0 = (int)(det->x * scale - off_x + 0.5f);
    int y0 = (int)(det->y * scale - off_y + 0.5f);
    int x1 = (int)((det->x + det->w) * scale - off_x + 0.5f);
    int y1 = (int)((det->y + det->h) * scale - off_y + 0.5f);
    x0 = clamp_int(x0, 0, preview_w);
    y0 = clamp_int(y0, 0, preview_h);
    x1 = clamp_int(x1, 0, preview_w);
    y1 = clamp_int(y1, 0, preview_h);
    if (x1 <= x0 || y1 <= y0) {
        return 0;
    }
    *x = (int16_t)x0;
    *y = (int16_t)y0;
    *w = (int16_t)(x1 - x0);
    *h = (int16_t)(y1 - y0);
    return 1;
}

unsigned pothole_overlay_draw(const pothole_overlay_frame_t *frame,
                              const pothole_source_snapshot_t *snapshot, float threshold,
                              uint32_t result_ms, uint32_t now_ms)
{
    if (!frame || !frame->pixels || !snapshot || snapshot->infer != POTHOLE_INFER_OK) {
        return 0;
    }
    if (now_ms - result_ms > POTHOLE_OVERLAY_STALE_MS) {
        return 0;
    }
    unsigned drawn = 0;
    const uint8_t n = snapshot->count < POTHOLE_SOURCE_MAX_DETECTIONS
                      ? snapshot->count : POTHOLE_SOURCE_MAX_DETECTIONS;
    for (uint8_t i = 0; i < n; ++i) {
        const pothole_detection_t *det = &snapshot->detections[i];
        int16_t x, y, w, h;
        if (det->confidence < threshold ||
                !pothole_overlay_map_box(det, snapshot->frame_w, snapshot->frame_h,
                                         frame->width, frame->height, &x, &y, &w, &h)) {
            continue;
        }
        stroke_rect(frame, x, y, w, h);
        const float c = det->confidence > 1.0f ? 1.0f : det->confidence;
        draw_tag(frame, x, y, (unsigned)(c * 100.0f + 0.5f));
        ++drawn;
    }
    return drawn;
}

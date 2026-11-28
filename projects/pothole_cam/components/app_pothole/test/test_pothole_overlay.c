// SPDX-License-Identifier: Apache-2.0
/* Host tests for box mapping and drawing on the camera preview. */

#include <stdio.h>
#include <string.h>

#include "pothole_overlay.h"

static int failures;

#define CHECK(cond) do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++failures; \
        } \
    } while (0)

#define PW 480
#define PH 480
static uint16_t s_px[PW * PH];

static pothole_overlay_frame_t frame(void)
{
    memset(s_px, 0, sizeof(s_px));
    return (pothole_overlay_frame_t) {
        .pixels = s_px, .stride_px = PW, .width = PW, .height = PH,
    };
}

static uint16_t px(int x, int y)
{
    return s_px[y * PW + x];
}

static pothole_source_snapshot_t one_box(float conf, int16_t x, int16_t y, int16_t w, int16_t h)
{
    pothole_source_snapshot_t s;
    memset(&s, 0, sizeof(s));
    s.infer = POTHOLE_INFER_OK;
    s.frame_w = 640;
    s.frame_h = 480;
    s.count = 1;
    s.detections[0] = (pothole_detection_t) { .confidence = conf, .x = x, .y = y, .w = w, .h = h };
    return s;
}

static void test_center_crop_mapping(void)
{
    /* 640x480 into 480x480: scale 1.0, 80 px cropped from each side. */
    const pothole_detection_t d = { .confidence = 0.9f, .x = 240, .y = 300, .w = 160, .h = 80 };
    int16_t x, y, w, h;
    CHECK(pothole_overlay_map_box(&d, 640, 480, PW, PH, &x, &y, &w, &h));
    CHECK(x == 160 && y == 300 && w == 160 && h == 80);
}

static void test_scaled_mapping(void)
{
    /* 320x240 into 480x480: scale 2.0, (640-480)/2 = 80 px cropped per side. */
    const pothole_detection_t d = { .confidence = 0.9f, .x = 100, .y = 100, .w = 50, .h = 40 };
    int16_t x, y, w, h;
    CHECK(pothole_overlay_map_box(&d, 320, 240, PW, PH, &x, &y, &w, &h));
    CHECK(x == 120 && y == 200 && w == 100 && h == 80);
}

static void test_box_clipped_at_edge(void)
{
    /* Box straddling the cropped left edge keeps only its visible part. */
    const pothole_detection_t d = { .confidence = 0.9f, .x = 40, .y = 10, .w = 100, .h = 50 };
    int16_t x, y, w, h;
    CHECK(pothole_overlay_map_box(&d, 640, 480, PW, PH, &x, &y, &w, &h));
    CHECK(x == 0 && w == 60);
}

static void test_box_outside_preview_skipped(void)
{
    const pothole_detection_t d = { .confidence = 0.9f, .x = 0, .y = 10, .w = 60, .h = 50 };
    int16_t x, y, w, h;
    CHECK(!pothole_overlay_map_box(&d, 640, 480, PW, PH, &x, &y, &w, &h));
    CHECK(!pothole_overlay_map_box(&d, 0, 480, PW, PH, &x, &y, &w, &h));
}

static void test_draws_outline_and_tag(void)
{
    pothole_overlay_frame_t f = frame();
    pothole_source_snapshot_t s = one_box(0.83f, 240, 300, 160, 80);
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 1000, 1500) == 1);
    /* Outline corners and edges at the mapped box (160,300)-(320,380). */
    CHECK(px(160, 350) == POTHOLE_OVERLAY_COLOR);
    CHECK(px(319, 350) == POTHOLE_OVERLAY_COLOR);
    CHECK(px(240, 379) == POTHOLE_OVERLAY_COLOR);
    /* Interior is untouched. */
    CHECK(px(240, 340) == 0);
    /* Tag sits above the box's top-left corner. */
    CHECK(px(161, 299) == POTHOLE_OVERLAY_COLOR);
}

static void test_tag_inside_when_box_at_top(void)
{
    pothole_overlay_frame_t f = frame();
    pothole_source_snapshot_t s = one_box(0.9f, 240, 0, 160, 120);
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 0, 0) == 1);
    /* No room above, so the tag is drawn inside the top-left of the box. */
    CHECK(px(166, 6) != 0);
}

static void test_below_threshold_not_drawn(void)
{
    pothole_overlay_frame_t f = frame();
    pothole_source_snapshot_t s = one_box(0.42f, 240, 300, 160, 80);
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 0, 0) == 0);
    CHECK(px(160, 350) == 0);
}

static void test_stale_result_not_drawn(void)
{
    pothole_overlay_frame_t f = frame();
    pothole_source_snapshot_t s = one_box(0.9f, 240, 300, 160, 80);
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 1000, 1000 + POTHOLE_OVERLAY_STALE_MS) == 1);
    f = frame();
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 1000, 1001 + POTHOLE_OVERLAY_STALE_MS) == 0);
    CHECK(px(160, 350) == 0);
}

static void test_error_result_not_drawn(void)
{
    pothole_overlay_frame_t f = frame();
    pothole_source_snapshot_t s = one_box(0.9f, 240, 300, 160, 80);
    s.infer = POTHOLE_INFER_ERROR;
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 0, 0) == 0);
}

static void test_multiple_boxes(void)
{
    pothole_overlay_frame_t f = frame();
    pothole_source_snapshot_t s = one_box(0.9f, 100, 100, 80, 60);
    s.count = 3;
    s.detections[1] = (pothole_detection_t) { .confidence = 0.3f, .x = 300, .y = 100, .w = 80, .h = 60 };
    s.detections[2] = (pothole_detection_t) { .confidence = 0.7f, .x = 400, .y = 300, .w = 80, .h = 60 };
    CHECK(pothole_overlay_draw(&f, &s, 0.5f, 0, 0) == 2);
}

int main(void)
{
    test_center_crop_mapping();
    test_scaled_mapping();
    test_box_clipped_at_edge();
    test_box_outside_preview_skipped();
    test_draws_outline_and_tag();
    test_tag_inside_when_box_at_top();
    test_below_threshold_not_drawn();
    test_stale_result_not_drawn();
    test_error_result_not_drawn();
    test_multiple_boxes();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("pothole_overlay: all tests passed\n");
    return 0;
}

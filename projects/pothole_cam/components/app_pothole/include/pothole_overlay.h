// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pothole_source.h"

#ifdef __cplusplus
extern "C" {
#endif

#define POTHOLE_OVERLAY_STALE_MS 3000u
#define POTHOLE_OVERLAY_STROKE 4
/** Hazard amber #F5A524 in RGB565. */
#define POTHOLE_OVERLAY_COLOR 0xF524u

/** RGB565 frame the overlay draws into (preview pixels, not model pixels). */
typedef struct {
    uint16_t *pixels;
    size_t stride_px; /**< Pixels per row, >= width. */
    uint16_t width;
    uint16_t height;
} pothole_overlay_frame_t;

/** Map a box from model-frame pixels into a preview that is a center crop of
 * the model frame scaled to fill the preview. Returns 0 when the box falls
 * entirely outside the preview; otherwise writes the clipped rectangle. */
int pothole_overlay_map_box(const pothole_detection_t *det, uint16_t frame_w, uint16_t frame_h,
                            uint16_t preview_w, uint16_t preview_h,
                            int16_t *x, int16_t *y, int16_t *w, int16_t *h);

/** Draw an outline and confidence tag for each detection at or above threshold.
 * Draws nothing when result_ms is older than POTHOLE_OVERLAY_STALE_MS at now_ms,
 * or when no inference has succeeded. Returns the number of boxes drawn. */
unsigned pothole_overlay_draw(const pothole_overlay_frame_t *frame,
                              const pothole_source_snapshot_t *snapshot, float threshold,
                              uint32_t result_ms, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

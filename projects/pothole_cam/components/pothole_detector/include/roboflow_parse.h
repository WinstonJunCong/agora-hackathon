// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "pothole_source.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Parse a Roboflow object-detection reply: {"image":{"width","height"},
 * "predictions":[{"x","y","width","height","confidence",...}]}. Boxes are
 * converted from center to top-left. Stops at POTHOLE_SOURCE_MAX_DETECTIONS.
 * Returns false when the reply has no "image" size or no "predictions" array. */
bool roboflow_parse(const char *json, size_t len, pothole_detection_t *out, uint8_t *count,
                    uint16_t *frame_w, uint16_t *frame_h);

#ifdef __cplusplus
}
#endif

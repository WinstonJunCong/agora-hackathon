// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "pothole_source.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Record live preview status from the camera producer (any task). */
void pothole_store_set_preview(uint16_t fps, bool camera_ok);

/** Record network status from the networking component (any task). */
void pothole_store_set_net(pothole_net_t net);

/** Publish a completed inference (any task): detections in frame pixels. */
void pothole_store_set_result(const pothole_detection_t *dets, uint8_t count, uint16_t frame_w,
                              uint16_t frame_h, uint32_t model_ms);

/** Publish a failed inference (any task); keeps the previous detections' frame size. */
void pothole_store_set_error(pothole_err_t err, uint32_t model_ms);

/** Copy the latest snapshot and the time (ms since boot) its result arrived.
 * result_ms may be NULL. Always succeeds; any task. */
void pothole_store_get(pothole_source_snapshot_t *out, uint32_t *result_ms);

#ifdef __cplusplus
}
#endif

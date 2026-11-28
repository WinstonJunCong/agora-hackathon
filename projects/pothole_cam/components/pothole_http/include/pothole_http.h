// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Serve /frame.jpg (latest clean camera frame) and /detections.json (latest
 * result and status) on port 80 with permissive CORS, for the browser relay.
 * Read-only; exposes no credentials. Call once after camera_preview_start(). */
esp_err_t pothole_http_start(void);

#ifdef __cplusplus
}
#endif

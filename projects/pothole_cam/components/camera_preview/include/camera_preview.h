// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_err.h"
#include "esp_gsp.h"
#include "freertos/FreeRTOS.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CAMERA_PREVIEW_SIZE 480

/** Start the preview task: camera UYVY -> PPA (crop, scale, rotate) -> 480x480
 * RGB565 -> detection boxes -> GSP Canvas at canvas_bind. Opening the camera
 * is retried inside the task, so a missing module never blocks startup.
 * ui must stay alive while the task runs (device: until reboot). */
esp_err_t camera_preview_start(esp_gsp_handle_t ui, uint16_t canvas_bind);

/** JPEG-encode the next clean preview frame (480x480, no boxes) into dst.
 * Serialized internally, so inference and HTTP may call it concurrently.
 * Returns ESP_ERR_TIMEOUT when no frame arrives, ESP_ERR_INVALID_SIZE when
 * dst is too small. *len receives the JPEG size in bytes. */
esp_err_t camera_preview_capture_jpeg(uint8_t *dst, size_t cap, size_t *len, TickType_t timeout);

#ifdef __cplusplus
}
#endif

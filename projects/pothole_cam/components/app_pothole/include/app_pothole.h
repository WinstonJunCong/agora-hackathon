// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_gsp.h"
#include "pothole_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque UI controller; ownership and threading contracts: ../README.md. */
typedef struct app_pothole *app_pothole_handle_t;

/** GSP bind of the full-screen camera Canvas, for preview producers. */
uint16_t app_pothole_camera_bind(void);

/** Value copy for diagnostics; no pointers into private controller state. */
typedef struct {
    pothole_display_t display;  /**< What the screen currently shows. */
    uint32_t ticks;             /**< Controller timer ticks since create. */
    esp_gsp_err_t last_error;   /**< Most recent timer/setter error, or ESP_GSP_OK. */
} app_pothole_snapshot_t;

/** Create a pothole controller for ui; the caller owns *out_handle.
 * ui/out_handle must be non-NULL, and ui must outlive the controller.
 * The controller polls pothole_source_read() from a GSP timer on the UI loop.
 * Returns ESP_GSP_OK or a GSP error; clears *out_handle on failure. */
esp_gsp_err_t app_pothole_create(esp_gsp_handle_t ui, app_pothole_handle_t *out_handle);

/** Copy diagnostics to out_snapshot; both arguments must be non-NULL.
 * Call on the UI loop or after dispatch stops; this is not a cross-thread read.
 * Returns ESP_GSP_OK or ESP_GSP_ERR_INVALID_ARG; output unchanged on error. */
esp_gsp_err_t app_pothole_read(app_pothole_handle_t handle, app_pothole_snapshot_t *out_snapshot);

/** Stop the timer, release the controller and clear *handle.
 * Quiesce timer dispatch first and keep the borrowed ui alive.
 * Returns ESP_GSP_OK or a GSP error; retains the handle if cleanup fails. */
esp_gsp_err_t app_pothole_destroy(app_pothole_handle_t *handle);

#ifdef __cplusplus
}
#endif

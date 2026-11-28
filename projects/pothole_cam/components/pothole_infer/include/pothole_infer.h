// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Start the hosted-model worker. Requests run only while the store reports
 * the network online and the camera streaming; results and errors are
 * published to the detector store. Call once, after camera_preview_start(). */
esp_err_t pothole_infer_start(void);

#ifdef __cplusplus
}
#endif

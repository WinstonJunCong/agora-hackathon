// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "app_config.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Join Wi-Fi in station mode with credentials provisioned in Vibe Mode.
 * wifi may be NULL when no credentials are saved: the network state is then
 * reported as unconfigured and no connection is attempted. Credentials are
 * copied into the Wi-Fi driver (RAM storage only); the caller clears its copy.
 * Reconnects with backoff after link loss. Call once from the startup task. */
esp_err_t app_net_start(const app_config_wifi_t *wifi);

#ifdef __cplusplus
}
#endif

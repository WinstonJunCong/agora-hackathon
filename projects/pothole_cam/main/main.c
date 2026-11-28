// SPDX-License-Identifier: Apache-2.0
#include "app_config.h"
#include "app_display.h"
#include "app_net.h"
#include "app_pothole.h"
#include "camera_preview.h"
#include "pothole_http.h"
#include "pothole_infer.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "iris_screen_mirror.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "ui_bundle.h"

static const char *TAG = "pothole_cam";

/* The composition root retains owned handles, never controller internals. */
static struct {
    esp_gsp_handle_t ui;
    app_pothole_handle_t controller;
} application;

void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    /* Recovery must remain reachable even when the UI bundle cannot be loaded. */
    iris_ota_support_start();

    /* Provision shared credentials in Vibe Mode; consume them through app_config.
     * app_net owns connection policy; this function only hands over credentials. */
    app_config_wifi_t wifi;
    const esp_err_t wifi_err = app_config_load_wifi(&wifi);
    if (wifi_err == ESP_OK) {
        ESP_LOGI(TAG, "Shared Wi-Fi configuration available");
    } else if (wifi_err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "Wi-Fi unconfigured; set it up in Vibe Mode");
    } else {
        ESP_LOGW(TAG, "Shared Wi-Fi configuration unavailable (%s); check Vibe Mode settings",
                 esp_err_to_name(wifi_err));
    }
    const esp_err_t net_err = app_net_start(wifi_err == ESP_OK ? &wifi : NULL);
    if (net_err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi unavailable (%s); preview and Recovery keep running",
                 esp_err_to_name(net_err));
    }
    mbedtls_platform_zeroize(&wifi, sizeof(wifi));

    esp_gsp_config_t config;
    const esp_err_t err = ui_bundle_open(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GSP UI unavailable (0x%x); Recovery RPC remains active", err);
        return;
    }
    esp_gsp_esp_lcd_config_t display;
    const esp_err_t display_err = app_display_init(&display);
    if (display_err != ESP_OK) {
        ESP_LOGE(TAG, "Display unavailable (0x%x); Recovery RPC remains active", display_err);
        return;
    }
    ESP_ERROR_CHECK(iris_screen_mirror_init());
    ESP_ERROR_CHECK(esp_gsp_esp_lcd_start(&config, &display, &application.ui));
    ESP_ERROR_CHECK(iris_screen_mirror_attach(application.ui));
    ESP_ERROR_CHECK(app_pothole_create(application.ui, &application.controller));
    /* The preview is optional: without it the UI and Recovery keep running. */
    const esp_err_t preview_err = camera_preview_start(application.ui, app_pothole_camera_bind());
    if (preview_err != ESP_OK) {
        ESP_LOGE(TAG, "Camera preview unavailable (%s)", esp_err_to_name(preview_err));
    }
    const esp_err_t infer_err = preview_err == ESP_OK ? pothole_infer_start() : preview_err;
    if (infer_err != ESP_OK) {
        ESP_LOGE(TAG, "Pothole inference unavailable (%s)", esp_err_to_name(infer_err));
    }
    const esp_err_t http_err = preview_err == ESP_OK ? pothole_http_start() : preview_err;
    if (http_err != ESP_OK) {
        ESP_LOGE(TAG, "Local relay endpoints unavailable (%s)", esp_err_to_name(http_err));
    }
    /* GSP retains the callback context. Device UI/controller live until reboot;
     * teardown requires quiescing GSP before app_pothole_destroy(), then closing UI. */
    ESP_LOGI(TAG, "GSP pothole UI ready");
}

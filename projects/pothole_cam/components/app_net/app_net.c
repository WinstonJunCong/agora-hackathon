// SPDX-License-Identifier: Apache-2.0
/* Station-mode Wi-Fi for the pothole app. Connection state is published to
 * the detector store so the UI and the inference task can react to it. */
#include "app_net.h"

#include <string.h>

#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "pothole_store.h"

#define BACKOFF_MIN_MS 1000
#define BACKOFF_MAX_MS 30000

static const char *TAG = "app_net";

/* One station interface per device; owned by the default event loop task. */
static struct {
    esp_timer_handle_t retry_timer;
    uint32_t backoff_ms;
    bool ever_connected;
} s_net;

static void retry_connect(void *arg)
{
    (void)arg;
    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "connect request failed: %s", esp_err_to_name(err));
    }
}

static void schedule_retry(void)
{
    s_net.backoff_ms = s_net.backoff_ms ? s_net.backoff_ms * 2 : BACKOFF_MIN_MS;
    if (s_net.backoff_ms > BACKOFF_MAX_MS) {
        s_net.backoff_ms = BACKOFF_MAX_MS;
    }
    (void)esp_timer_stop(s_net.retry_timer);
    (void)esp_timer_start_once(s_net.retry_timer, (uint64_t)s_net.backoff_ms * 1000);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        retry_connect(NULL);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *ev = data;
        pothole_store_set_net(s_net.ever_connected ? POTHOLE_NET_DISCONNECTED : POTHOLE_NET_CONNECTING);
        ESP_LOGW(TAG, "disconnected (reason %d); retry in %u ms", ev ? ev->reason : -1,
                 (unsigned)(s_net.backoff_ms ? s_net.backoff_ms * 2 : BACKOFF_MIN_MS));
        schedule_retry();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *ev = data;
        ESP_LOGI(TAG, "online, ip " IPSTR, IP2STR(&ev->ip_info.ip));
        s_net.ever_connected = true;
        s_net.backoff_ms = 0;
        pothole_store_set_net(POTHOLE_NET_ONLINE);
    }
}

esp_err_t app_net_start(const app_config_wifi_t *wifi)
{
    if (!wifi) {
        pothole_store_set_net(POTHOLE_NET_UNCONFIGURED);
        return ESP_OK;
    }
    pothole_store_set_net(POTHOLE_NET_CONNECTING);

    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "netif init");
    esp_err_t err = esp_event_loop_create_default();
    ESP_RETURN_ON_FALSE(err == ESP_OK || err == ESP_ERR_INVALID_STATE, err, TAG, "event loop");
    ESP_RETURN_ON_FALSE(esp_netif_create_default_wifi_sta(), ESP_FAIL, TAG, "sta netif");

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&init), TAG, "wifi init");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM), TAG, "wifi storage");

    const esp_timer_create_args_t timer_args = { .callback = retry_connect, .name = "wifi_retry" };
    ESP_RETURN_ON_ERROR(esp_timer_create(&timer_args, &s_net.retry_timer), TAG, "retry timer");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event,
                                                            NULL, NULL), TAG, "wifi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event,
                                                            NULL, NULL), TAG, "ip events");

    wifi_config_t config = {0};
    memcpy(config.sta.ssid, wifi->ssid, strnlen(wifi->ssid, sizeof(config.sta.ssid)));
    memcpy(config.sta.password, wifi->password, strnlen(wifi->password, sizeof(config.sta.password)));
    /* An empty password means an open network; otherwise require WPA2 or better. */
    config.sta.threshold.authmode = wifi->password[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "sta mode");
    err = esp_wifi_set_config(WIFI_IF_STA, &config);
    memset(&config, 0, sizeof(config));
    ESP_RETURN_ON_ERROR(err, TAG, "sta config");
    return esp_wifi_start();
}

// SPDX-License-Identifier: Apache-2.0
/* Hosted pothole inference: once per interval, grab a clean preview frame,
 * JPEG-encode it in hardware, POST it base64-encoded to Roboflow, parse the
 * boxes and publish them to the detector store. One request in flight. */
#include "pothole_infer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "camera_preview.h"
#include "esp_check.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "pothole_store.h"
#include "roboflow_parse.h"
#include "secrets.h"

#define JPEG_CAP (200 * 1024)
#define BODY_CAP (JPEG_CAP * 4 / 3 + 8)
#define REPLY_CAP 8192
#define URL_CAP 160
#define HTTP_TIMEOUT_MS 8000
#define TASK_STACK 8192
#define TASK_PRIORITY 3

static const char *TAG = "pothole_infer";

/* Single inference worker; buffers live in PSRAM for the life of the app. */
static struct {
    bool started;
    uint8_t *jpeg_buf;
    unsigned char *body;
    char *reply;
    char url[URL_CAP];
    pothole_detection_t dets[POTHOLE_SOURCE_MAX_DETECTIONS];
} s_infer;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static pothole_err_t classify_transport(esp_err_t err)
{
    if (err == ESP_ERR_HTTP_EAGAIN || err == ESP_ERR_TIMEOUT) {
        return POTHOLE_ERR_TIMEOUT;
    }
    if (err == ESP_ERR_HTTP_CONNECT) {
        return POTHOLE_ERR_UNREACHABLE;
    }
    return POTHOLE_ERR_TLS;
}

/* POST body to the model; on success fills s_infer.reply. Never logs the URL. */
static pothole_err_t post(size_t body_len, int *out_len)
{
    const esp_http_client_config_t config = {
        .url = s_infer.url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 2048,
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        return POTHOLE_ERR_UNREACHABLE;
    }
    esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");
    pothole_err_t result = POTHOLE_ERR_NONE;
    esp_err_t err = esp_http_client_open(client, (int)body_len);
    if (err == ESP_OK) {
        size_t sent = 0;
        while (sent < body_len) {
            const int n = esp_http_client_write(client, (const char *)s_infer.body + sent,
                                                (int)(body_len - sent));
            if (n <= 0) {
                err = ESP_ERR_HTTP_WRITE_DATA;
                break;
            }
            sent += (size_t)n;
        }
    }
    if (err == ESP_OK && esp_http_client_fetch_headers(client) < 0) {
        err = ESP_ERR_HTTP_FETCH_HEADER;
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "request failed: %s", esp_err_to_name(err));
        result = classify_transport(err);
    } else {
        const int status = esp_http_client_get_status_code(client);
        const int n = esp_http_client_read_response(client, s_infer.reply, REPLY_CAP - 1);
        s_infer.reply[n > 0 ? n : 0] = '\0';
        *out_len = n > 0 ? n : 0;
        if (status == 401 || status == 403) {
            result = POTHOLE_ERR_UNAUTHORIZED;
        } else if (status < 200 || status >= 300) {
            ESP_LOGW(TAG, "model returned HTTP %d", status);
            result = POTHOLE_ERR_SERVER;
        }
    }
    esp_http_client_cleanup(client);
    return result;
}

static void infer_once(void)
{
    const uint32_t started = now_ms();
    size_t jpeg_len = 0;
    if (camera_preview_capture_jpeg(s_infer.jpeg_buf, JPEG_CAP, &jpeg_len, pdMS_TO_TICKS(1000)) != ESP_OK) {
        return; /* No camera frame: the preview already reports the camera state. */
    }
    size_t body_len = 0;
    if (mbedtls_base64_encode(s_infer.body, BODY_CAP, &body_len, s_infer.jpeg_buf, jpeg_len) != 0) {
        ESP_LOGW(TAG, "base64 overflow (jpeg %u bytes)", (unsigned)jpeg_len);
        return;
    }
    int reply_len = 0;
    const uint32_t sent_at = now_ms();
    pothole_err_t perr = post(body_len, &reply_len);
    const uint32_t model_ms = now_ms() - sent_at;
    if (perr == POTHOLE_ERR_NONE) {
        uint8_t count = 0;
        uint16_t fw = 0, fh = 0;
        if (roboflow_parse(s_infer.reply, (size_t)reply_len, s_infer.dets, &count, &fw, &fh)) {
            pothole_store_set_result(s_infer.dets, count, fw, fh, model_ms);
            ESP_LOGI(TAG, "%u box(es), model %u ms, jpeg %u B, cycle %u ms", count,
                     (unsigned)model_ms, (unsigned)jpeg_len, (unsigned)(now_ms() - started));
            return;
        }
        perr = POTHOLE_ERR_BAD_RESPONSE;
    }
    if (perr == POTHOLE_ERR_UNAUTHORIZED) {
        ESP_LOGE(TAG, "model rejected the API key; check components/pothole_infer/secrets.h");
    }
    pothole_store_set_error(perr, model_ms);
}

static void infer_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        pothole_source_snapshot_t snap;
        pothole_store_get(&snap, NULL);
        if (snap.net == POTHOLE_NET_ONLINE && snap.camera_ok) {
            infer_once();
        }
        /* At most one request per interval; a slow reply simply delays the next. */
        vTaskDelayUntil(&last, pdMS_TO_TICKS(CONFIG_POTHOLE_INFER_INTERVAL_MS));
        if (xTaskGetTickCount() - last > pdMS_TO_TICKS(CONFIG_POTHOLE_INFER_INTERVAL_MS)) {
            last = xTaskGetTickCount();
        }
    }
}

esp_err_t pothole_infer_start(void)
{
    ESP_RETURN_ON_FALSE(!s_infer.started, ESP_ERR_INVALID_STATE, TAG, "already started");
    const int n = snprintf(s_infer.url, URL_CAP, "https://serverless.roboflow.com/%s?api_key=%s",
                           CONFIG_POTHOLE_MODEL_ID, POTHOLE_ROBOFLOW_API_KEY);
    ESP_RETURN_ON_FALSE(n > 0 && n < URL_CAP, ESP_ERR_INVALID_SIZE, TAG, "model URL too long");

    s_infer.jpeg_buf = heap_caps_malloc(JPEG_CAP, MALLOC_CAP_SPIRAM);
    s_infer.body = heap_caps_malloc(BODY_CAP, MALLOC_CAP_SPIRAM);
    s_infer.reply = heap_caps_malloc(REPLY_CAP, MALLOC_CAP_SPIRAM);
    esp_err_t err = (s_infer.jpeg_buf && s_infer.body && s_infer.reply)
                    ? ESP_OK : ESP_ERR_NO_MEM;
    if (err == ESP_OK && xTaskCreate(infer_task, "pothole_infer", TASK_STACK, NULL, TASK_PRIORITY,
                                     NULL) != pdPASS) {
        err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        heap_caps_free(s_infer.jpeg_buf);
        heap_caps_free(s_infer.body);
        heap_caps_free(s_infer.reply);
        memset(&s_infer, 0, sizeof(s_infer));
    } else {
        s_infer.started = true;
    }
    return err;
}

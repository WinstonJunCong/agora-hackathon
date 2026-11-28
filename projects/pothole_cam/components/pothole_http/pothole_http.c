// SPDX-License-Identifier: Apache-2.0
/* Local read-only endpoints for the Agora relay page. esp_http_server runs
 * handlers on one task, so the response buffers below have a single user. */
#include "pothole_http.h"

#include <stdio.h>

#include "camera_preview.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "pothole_state.h"
#include "pothole_store.h"

#define JPEG_CAP (200 * 1024)
#define JSON_CAP 2048

static const char *TAG = "pothole_http";

static struct {
    httpd_handle_t server;
    uint8_t *jpeg;
    char json[JSON_CAP];
} s_http;

static void common_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
}

static esp_err_t handle_frame(httpd_req_t *req)
{
    common_headers(req);
    size_t len = 0;
    const esp_err_t err = camera_preview_capture_jpeg(s_http.jpeg, JPEG_CAP, &len, pdMS_TO_TICKS(1000));
    if (err != ESP_OK) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_sendstr(req, "camera unavailable");
    }
    httpd_resp_set_type(req, "image/jpeg");
    return httpd_resp_send(req, (const char *)s_http.jpeg, (ssize_t)len);
}

static const char *status_name(const pothole_source_snapshot_t *s)
{
    if (s->net != POTHOLE_NET_ONLINE) {
        return "offline";
    }
    if (s->infer == POTHOLE_INFER_ERROR) {
        return "error";
    }
    return s->infer == POTHOLE_INFER_OK ? "online" : "connecting";
}

static esp_err_t handle_detections(httpd_req_t *req)
{
    common_headers(req);
    pothole_source_snapshot_t s;
    uint32_t result_ms = 0;
    pothole_store_get(&s, &result_ms);
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    unsigned potholes = 0;
    for (uint8_t i = 0; i < s.count; ++i) {
        potholes += s.detections[i].confidence >= POTHOLE_STATE_DEFAULT_THRESHOLD;
    }
    int n = snprintf(s_http.json, JSON_CAP,
                     "{\"status\":\"%s\",\"camera\":%s,\"preview_fps\":%u,\"model_ms\":%u,"
                     "\"seq\":%u,\"age_ms\":%u,\"threshold\":%.2f,\"frame\":{\"width\":%u,\"height\":%u},"
                     "\"count\":%u,\"detections\":[",
                     status_name(&s), s.camera_ok ? "true" : "false", s.preview_fps,
                     (unsigned)s.model_ms, (unsigned)s.seq,
                     (unsigned)(result_ms ? now - result_ms : 0), (double)POTHOLE_STATE_DEFAULT_THRESHOLD,
                     s.frame_w, s.frame_h, potholes);
    for (uint8_t i = 0; i < s.count && n > 0 && n < JSON_CAP - 128; ++i) {
        const pothole_detection_t *d = &s.detections[i];
        n += snprintf(s_http.json + n, JSON_CAP - n,
                      "%s{\"label\":\"pothole\",\"confidence\":%.3f,\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}",
                      i ? "," : "", (double)d->confidence, d->x, d->y, d->w, d->h);
    }
    if (n > 0 && n < JSON_CAP - 2) {
        n += snprintf(s_http.json + n, JSON_CAP - n, "]}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, s_http.json, n > 0 ? n : 0);
}

esp_err_t pothole_http_start(void)
{
    ESP_RETURN_ON_FALSE(!s_http.server, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_http.jpeg = heap_caps_malloc(JPEG_CAP, MALLOC_CAP_SPIRAM);
    ESP_RETURN_ON_FALSE(s_http.jpeg, ESP_ERR_NO_MEM, TAG, "JPEG buffer");
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    esp_err_t err = httpd_start(&s_http.server, &config);
    if (err == ESP_OK) {
        const httpd_uri_t frame = { .uri = "/frame.jpg", .method = HTTP_GET, .handler = handle_frame };
        const httpd_uri_t dets = { .uri = "/detections.json", .method = HTTP_GET, .handler = handle_detections };
        err = httpd_register_uri_handler(s_http.server, &frame);
        if (err == ESP_OK) {
            err = httpd_register_uri_handler(s_http.server, &dets);
        }
    }
    if (err != ESP_OK) {
        if (s_http.server) {
            (void)httpd_stop(s_http.server);
            s_http.server = NULL;
        }
        heap_caps_free(s_http.jpeg);
        s_http.jpeg = NULL;
    } else {
        ESP_LOGI(TAG, "serving /frame.jpg and /detections.json on port %d", config.server_port);
    }
    return err;
}

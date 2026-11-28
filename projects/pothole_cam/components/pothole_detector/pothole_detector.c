// SPDX-License-Identifier: Apache-2.0
/* Device detector: owns the latest-result store behind pothole_source_read().
 * The store is a process-wide singleton (one camera, one detector), guarded
 * by a spinlock because snapshots are small value copies. Capture and
 * inference (tasks 3.3-3.6) write results here. */
#include <string.h>

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "pothole_store.h"

static struct {
    portMUX_TYPE lock;
    pothole_source_snapshot_t snap;
    uint32_t result_ms;
} s_store = {
    .lock = portMUX_INITIALIZER_UNLOCKED,
    .snap = { .net = POTHOLE_NET_CONNECTING },
};

void pothole_store_set_preview(uint16_t fps, bool camera_ok)
{
    portENTER_CRITICAL(&s_store.lock);
    s_store.snap.preview_fps = fps;
    s_store.snap.camera_ok = camera_ok;
    portEXIT_CRITICAL(&s_store.lock);
}

void pothole_store_set_net(pothole_net_t net)
{
    portENTER_CRITICAL(&s_store.lock);
    s_store.snap.net = net;
    portEXIT_CRITICAL(&s_store.lock);
}

void pothole_store_set_result(const pothole_detection_t *dets, uint8_t count, uint16_t frame_w,
                              uint16_t frame_h, uint32_t model_ms)
{
    if (count > POTHOLE_SOURCE_MAX_DETECTIONS) {
        count = POTHOLE_SOURCE_MAX_DETECTIONS;
    }
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    portENTER_CRITICAL(&s_store.lock);
    s_store.snap.seq++;
    s_store.snap.infer = POTHOLE_INFER_OK;
    s_store.snap.error = POTHOLE_ERR_NONE;
    s_store.snap.model_ms = model_ms ? model_ms : 1;
    s_store.snap.frame_w = frame_w;
    s_store.snap.frame_h = frame_h;
    s_store.snap.count = count;
    memcpy(s_store.snap.detections, dets, count * sizeof(*dets));
    s_store.result_ms = now;
    portEXIT_CRITICAL(&s_store.lock);
}

void pothole_store_set_error(pothole_err_t err, uint32_t model_ms)
{
    portENTER_CRITICAL(&s_store.lock);
    s_store.snap.seq++;
    s_store.snap.infer = POTHOLE_INFER_ERROR;
    s_store.snap.error = err;
    s_store.snap.model_ms = model_ms ? model_ms : 1;
    s_store.snap.count = 0;
    portEXIT_CRITICAL(&s_store.lock);
}

void pothole_store_get(pothole_source_snapshot_t *out, uint32_t *result_ms)
{
    portENTER_CRITICAL(&s_store.lock);
    *out = s_store.snap;
    if (result_ms) {
        *result_ms = s_store.result_ms;
    }
    portEXIT_CRITICAL(&s_store.lock);
}

bool pothole_source_read(pothole_source_snapshot_t *out)
{
    pothole_store_get(out, NULL);
    return true;
}

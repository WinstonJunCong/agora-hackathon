// SPDX-License-Identifier: Apache-2.0
/* Live camera preview producer for the GSP camera Canvas. Frame handling
 * follows the BSP camera_lcd_preview example: center-crop 640x640, scale to
 * 480x480, rotate and mirror per Kconfig (default: left-right mirror of the
 * BSP example orientation, for this kit's camera mounting). */
#include "camera_preview.h"

#include <inttypes.h>
#include <stdbool.h>
#include <string.h>

#include "driver/jpeg_encode.h"
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "linux/videodev2.h"
#include "mosaico_module_camera.h"
#include "pothole_overlay.h"
#include "pothole_state.h"
#include "pothole_store.h"

#define CROP_SIZE 640
#define BUFFER_ALIGN 128
#define BUFFER_COUNT 2
#define OPEN_RETRY_MS 2000
#define CAPTURE_FAILURE_LIMIT 3
#define TASK_STACK 6144
#define TASK_PRIORITY 4
#define JPEG_QUALITY 60
#define JPEG_CAP (200 * 1024)

#ifdef CONFIG_POTHOLE_CAMERA_ROTATE_180
#define ROTATION PPA_SRM_ROTATION_ANGLE_90
#else
#define ROTATION PPA_SRM_ROTATION_ANGLE_270
#endif
#ifdef CONFIG_POTHOLE_CAMERA_MIRROR
#define MIRROR_X true
#else
#define MIRROR_X false
#endif

static const char *TAG = "camera_preview";

/* One preview per device: the camera slot and Canvas are single resources. */
typedef struct {
    esp_gsp_handle_t ui;
    uint16_t bind;
    mosaico_camera_handle_t camera;
    ppa_client_handle_t ppa;
    uint16_t *buffers[BUFFER_COUNT];
    size_t buffer_size;
    portMUX_TYPE lock;
    bool busy[BUFFER_COUNT];       /* Owned by GSP until its release callback. */
    pothole_source_snapshot_t snap;
    uint16_t *grab_dst;            /* Set by camera_preview_grab(); copied before boxes. */
    SemaphoreHandle_t grab_done;
    SemaphoreHandle_t jpeg_lock;   /* Serializes grab + encode for all callers. */
    jpeg_encoder_handle_t jpeg;
    uint16_t *jpeg_in;
    uint8_t *jpeg_out;
    size_t jpeg_out_cap;
} preview_t;

static preview_t s_preview = { .lock = portMUX_INITIALIZER_UNLOCKED };

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

/* Render-task context: return a submitted buffer to the producer. */
static void buffer_released(void *ctx)
{
    const int index = (int)(intptr_t)ctx;
    portENTER_CRITICAL(&s_preview.lock);
    s_preview.busy[index] = false;
    portEXIT_CRITICAL(&s_preview.lock);
}

static int take_free_buffer(void)
{
    int index = -1;
    portENTER_CRITICAL(&s_preview.lock);
    for (int i = 0; i < BUFFER_COUNT; ++i) {
        if (!s_preview.busy[i]) {
            s_preview.busy[i] = true;
            index = i;
            break;
        }
    }
    portEXIT_CRITICAL(&s_preview.lock);
    return index;
}

static esp_err_t open_camera(void)
{
    mosaico_camera_config_t config = MOSAICO_CAMERA_DEFAULT_CONFIG();
    esp_err_t ret = mosaico_camera_new(&config, &s_preview.camera);
    if (ret == ESP_OK) {
        ret = mosaico_camera_open(s_preview.camera);
    }
    if (ret == ESP_OK) {
        ret = mosaico_camera_start_stream(s_preview.camera);
    }
    if (ret != ESP_OK && s_preview.camera) {
        if (mosaico_camera_del(s_preview.camera) == ESP_OK) {
            s_preview.camera = NULL;
        }
    }
    return ret;
}

static esp_err_t convert_frame(const mosaico_camera_frame_t *frame, uint16_t *out)
{
    ESP_RETURN_ON_FALSE(frame->pixel_format == V4L2_PIX_FMT_UYVY, ESP_ERR_NOT_SUPPORTED, TAG,
                        "unsupported camera format 0x%08" PRIx32, frame->pixel_format);
    ESP_RETURN_ON_FALSE(frame->width >= CROP_SIZE && frame->height >= CROP_SIZE,
                        ESP_ERR_INVALID_SIZE, TAG, "frame %" PRIu32 "x%" PRIu32 " below crop",
                        frame->width, frame->height);
    const uint32_t stride = frame->bytes_per_line ? frame->bytes_per_line : frame->width * 2U;
    ESP_RETURN_ON_ERROR(esp_cache_msync((void *)frame->data, frame->size,
                                        ESP_CACHE_MSYNC_FLAG_DIR_M2C |
                                        ESP_CACHE_MSYNC_FLAG_INVALIDATE),
                        TAG, "invalidate camera frame");
    ESP_RETURN_ON_ERROR(esp_cache_msync(out, s_preview.buffer_size, ESP_CACHE_MSYNC_FLAG_DIR_C2M),
                        TAG, "clean preview buffer");
    const ppa_srm_oper_config_t op = {
        .in = {
            .buffer = frame->data,
            .pic_w = stride / 2U,
            .pic_h = frame->height,
            .block_w = CROP_SIZE,
            .block_h = CROP_SIZE,
            .block_offset_x = ((frame->width - CROP_SIZE) / 2U) & ~1U,
            .block_offset_y = ((frame->height - CROP_SIZE) / 2U) & ~1U,
            .srm_cm = PPA_SRM_COLOR_MODE_YUV422_UYVY,
            .yuv_range = PPA_COLOR_RANGE_LIMIT,
            .yuv_std = PPA_COLOR_CONV_STD_RGB_YUV_BT601,
        },
        .out = {
            .buffer = out,
            .buffer_size = s_preview.buffer_size,
            .pic_w = CAMERA_PREVIEW_SIZE,
            .pic_h = CAMERA_PREVIEW_SIZE,
            .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
        },
        /* BSP baseline is 270 degrees + mirror_y; 90 turns that upside down. */
        .rotation_angle = ROTATION,
        .scale_x = (float)CAMERA_PREVIEW_SIZE / CROP_SIZE,
        .scale_y = (float)CAMERA_PREVIEW_SIZE / CROP_SIZE,
        .mirror_x = MIRROR_X,
        .mirror_y = true,
        .mode = PPA_TRANS_MODE_BLOCKING,
    };
    ESP_RETURN_ON_ERROR(ppa_do_scale_rotate_mirror(s_preview.ppa, &op), TAG, "PPA convert");
    return esp_cache_msync(out, s_preview.buffer_size,
                           ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_INVALIDATE);
}

/* Hand a clean copy to a pending grab request (before boxes are drawn). */
static void serve_grab(const uint16_t *pixels)
{
    uint16_t *dst = NULL;
    portENTER_CRITICAL(&s_preview.lock);
    dst = s_preview.grab_dst;
    s_preview.grab_dst = NULL;
    portEXIT_CRITICAL(&s_preview.lock);
    if (dst) {
        memcpy(dst, pixels, (size_t)CAMERA_PREVIEW_SIZE * CAMERA_PREVIEW_SIZE * sizeof(uint16_t));
        xSemaphoreGive(s_preview.grab_done);
    }
}

static esp_err_t grab(uint16_t *dst, TickType_t timeout)
{
    (void)xSemaphoreTake(s_preview.grab_done, 0);
    portENTER_CRITICAL(&s_preview.lock);
    s_preview.grab_dst = dst;
    portEXIT_CRITICAL(&s_preview.lock);
    if (xSemaphoreTake(s_preview.grab_done, timeout) == pdTRUE) {
        return ESP_OK;
    }
    portENTER_CRITICAL(&s_preview.lock);
    const bool still_pending = s_preview.grab_dst == dst;
    s_preview.grab_dst = NULL;
    portEXIT_CRITICAL(&s_preview.lock);
    /* A copy that started just before the timeout completes before returning. */
    if (!still_pending) {
        (void)xSemaphoreTake(s_preview.grab_done, portMAX_DELAY);
        return ESP_OK;
    }
    return ESP_ERR_TIMEOUT;
}

esp_err_t camera_preview_capture_jpeg(uint8_t *dst, size_t cap, size_t *len, TickType_t timeout)
{
    ESP_RETURN_ON_FALSE(dst && len && s_preview.jpeg_lock, ESP_ERR_INVALID_STATE, TAG, "not started");
    if (xSemaphoreTake(s_preview.jpeg_lock, timeout) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = grab(s_preview.jpeg_in, timeout);
    uint32_t out_len = 0;
    if (err == ESP_OK) {
        const jpeg_encode_cfg_t cfg = {
            .width = CAMERA_PREVIEW_SIZE,
            .height = CAMERA_PREVIEW_SIZE,
            .src_type = JPEG_ENCODE_IN_FORMAT_RGB565,
            .sub_sample = JPEG_DOWN_SAMPLING_YUV420,
            .image_quality = JPEG_QUALITY,
        };
        err = jpeg_encoder_process(s_preview.jpeg, &cfg, (const uint8_t *)s_preview.jpeg_in,
                                   CAMERA_PREVIEW_SIZE * CAMERA_PREVIEW_SIZE * sizeof(uint16_t),
                                   s_preview.jpeg_out, s_preview.jpeg_out_cap, &out_len);
    }
    if (err == ESP_OK && out_len > cap) {
        err = ESP_ERR_INVALID_SIZE;
    }
    if (err == ESP_OK) {
        memcpy(dst, s_preview.jpeg_out, out_len);
        *len = out_len;
    }
    xSemaphoreGive(s_preview.jpeg_lock);
    return err;
}

/* Draw boxes from the latest result, then hand the buffer to GSP. */
static void present(int index)
{
    uint16_t *pixels = s_preview.buffers[index];
    serve_grab(pixels);
    uint32_t result_ms = 0;
    pothole_store_get(&s_preview.snap, &result_ms);
    const pothole_overlay_frame_t frame = {
        .pixels = pixels, .stride_px = CAMERA_PREVIEW_SIZE,
        .width = CAMERA_PREVIEW_SIZE, .height = CAMERA_PREVIEW_SIZE,
    };
    pothole_overlay_draw(&frame, &s_preview.snap, POTHOLE_STATE_DEFAULT_THRESHOLD, result_ms,
                         now_ms());
    (void)esp_cache_msync(pixels, s_preview.buffer_size,
                          ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
    const esp_gsp_err_t err = esp_gsp_canvas_try_push(
        s_preview.ui, s_preview.bind, pixels, CAMERA_PREVIEW_SIZE * sizeof(uint16_t),
        buffer_released, (void *)(intptr_t)index);
    if (err != ESP_GSP_OK) {
        /* Rejected frames stay ours: no release callback follows. */
        buffer_released((void *)(intptr_t)index);
    }
}

static void preview_task(void *arg)
{
    (void)arg;
    uint32_t frames = 0;
    uint32_t window_start = now_ms();
    uint32_t failures = 0;

    for (;;) {
        if (!s_preview.camera) {
            const esp_err_t err = open_camera();
            if (err != ESP_OK) {
                pothole_store_set_preview(0, false);
                ESP_LOGW(TAG, "camera not available (%s); retrying", esp_err_to_name(err));
                vTaskDelay(pdMS_TO_TICKS(OPEN_RETRY_MS));
                continue;
            }
            ESP_LOGI(TAG, "camera streaming");
            failures = 0;
        }

        mosaico_camera_frame_t frame = {0};
        esp_err_t err = mosaico_camera_get_frame(s_preview.camera, &frame);
        if (err == ESP_ERR_INVALID_SIZE) {
            continue;
        }
        if (err != ESP_OK) {
            if (++failures >= CAPTURE_FAILURE_LIMIT) {
                ESP_LOGW(TAG, "capture failing (%s); restarting stream", esp_err_to_name(err));
                if (mosaico_camera_restart(s_preview.camera) != ESP_OK) {
                    (void)mosaico_camera_del(s_preview.camera);
                    s_preview.camera = NULL;
                }
                failures = 0;
            }
            continue;
        }
        failures = 0;

        const int index = take_free_buffer();
        if (index >= 0) {
            err = convert_frame(&frame, s_preview.buffers[index]);
        }
        /* Return the camera frame as soon as PPA has consumed it. */
        if (mosaico_camera_return_frame(s_preview.camera, &frame) != ESP_OK) {
            ESP_LOGW(TAG, "return frame failed");
        }
        if (index < 0) {
            continue; /* Both buffers still on screen: drop this frame. */
        }
        if (err != ESP_OK) {
            buffer_released((void *)(intptr_t)index);
            continue;
        }
        present(index);

        ++frames;
        const uint32_t now = now_ms();
        if (now - window_start >= 1000) {
            pothole_store_set_preview((uint16_t)(frames * 1000 / (now - window_start)), true);
            frames = 0;
            window_start = now;
        }
    }
}

esp_err_t camera_preview_start(esp_gsp_handle_t ui, uint16_t canvas_bind)
{
    ESP_RETURN_ON_FALSE(ui, ESP_ERR_INVALID_ARG, TAG, "ui");
    ESP_RETURN_ON_FALSE(!s_preview.ui, ESP_ERR_INVALID_STATE, TAG, "already started");
    s_preview.grab_done = xSemaphoreCreateBinary();
    s_preview.jpeg_lock = xSemaphoreCreateMutex();
    ESP_RETURN_ON_FALSE(s_preview.grab_done && s_preview.jpeg_lock, ESP_ERR_NO_MEM, TAG, "semaphores");
    const jpeg_encode_engine_cfg_t engine = { .timeout_ms = 200 };
    ESP_RETURN_ON_ERROR(jpeg_new_encoder_engine(&engine, &s_preview.jpeg), TAG, "JPEG engine");
    const jpeg_encode_memory_alloc_cfg_t in_cfg = { .buffer_direction = JPEG_ENC_ALLOC_INPUT_BUFFER };
    const jpeg_encode_memory_alloc_cfg_t out_cfg = { .buffer_direction = JPEG_ENC_ALLOC_OUTPUT_BUFFER };
    size_t in_cap = 0;
    s_preview.jpeg_in = jpeg_alloc_encoder_mem(CAMERA_PREVIEW_SIZE * CAMERA_PREVIEW_SIZE * sizeof(uint16_t),
                                               &in_cfg, &in_cap);
    s_preview.jpeg_out = jpeg_alloc_encoder_mem(JPEG_CAP, &out_cfg, &s_preview.jpeg_out_cap);
    ESP_RETURN_ON_FALSE(s_preview.jpeg_in && s_preview.jpeg_out, ESP_ERR_NO_MEM, TAG, "JPEG buffers");
    s_preview.ui = ui;
    s_preview.bind = canvas_bind;
    s_preview.buffer_size = (CAMERA_PREVIEW_SIZE * CAMERA_PREVIEW_SIZE * sizeof(uint16_t) +
                             BUFFER_ALIGN - 1) & ~(size_t)(BUFFER_ALIGN - 1);
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
    for (int i = 0; i < BUFFER_COUNT; ++i) {
        s_preview.buffers[i] = heap_caps_aligned_calloc(BUFFER_ALIGN, 1, s_preview.buffer_size, caps);
        if (!s_preview.buffers[i]) {
            for (int j = 0; j < i; ++j) {
                heap_caps_free(s_preview.buffers[j]);
                s_preview.buffers[j] = NULL;
            }
            s_preview.ui = NULL;
            return ESP_ERR_NO_MEM;
        }
    }
    const ppa_client_config_t ppa_config = {
        .oper_type = PPA_OPERATION_SRM,
        .max_pending_trans_num = 1,
    };
    esp_err_t err = ppa_register_client(&ppa_config, &s_preview.ppa);
    if (err == ESP_OK && xTaskCreate(preview_task, "cam_preview", TASK_STACK, NULL,
                                     TASK_PRIORITY, NULL) != pdPASS) {
        (void)ppa_unregister_client(s_preview.ppa);
        err = ESP_ERR_NO_MEM;
    }
    if (err != ESP_OK) {
        for (int i = 0; i < BUFFER_COUNT; ++i) {
            heap_caps_free(s_preview.buffers[i]);
            s_preview.buffers[i] = NULL;
        }
        s_preview.ui = NULL;
    }
    return err;
}

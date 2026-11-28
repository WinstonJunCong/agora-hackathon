// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POTHOLE_SOURCE_MAX_DETECTIONS 16

typedef enum {
    POTHOLE_NET_UNCONFIGURED = 0, /**< No Wi-Fi credentials saved in Vibe Mode. */
    POTHOLE_NET_CONNECTING,       /**< Credentials present, no IP yet. */
    POTHOLE_NET_DISCONNECTED,     /**< Was online, link lost; reconnecting. */
    POTHOLE_NET_ONLINE,
} pothole_net_t;

typedef enum {
    POTHOLE_INFER_NONE = 0, /**< No inference has completed yet. */
    POTHOLE_INFER_OK,
    POTHOLE_INFER_ERROR,
} pothole_infer_t;

typedef enum {
    POTHOLE_ERR_NONE = 0,
    POTHOLE_ERR_TIMEOUT,
    POTHOLE_ERR_UNREACHABLE,
    POTHOLE_ERR_UNAUTHORIZED, /**< Model rejected the API key. */
    POTHOLE_ERR_SERVER,       /**< Non-success HTTP status. */
    POTHOLE_ERR_BAD_RESPONSE, /**< Response could not be parsed. */
    POTHOLE_ERR_TLS,          /**< Certificate verification failed. */
} pothole_err_t;

/** One model detection; box is top-left based, in frame pixels. */
typedef struct {
    float confidence; /**< 0..1 */
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
} pothole_detection_t;

/** Value copy of the latest detector state. Detections are unfiltered:
 * the consumer applies the confidence threshold. */
typedef struct {
    pothole_net_t net;
    pothole_infer_t infer;
    pothole_err_t error;          /**< Set when infer == POTHOLE_INFER_ERROR. */
    uint32_t seq;                 /**< Increments once per completed inference. */
    uint32_t model_ms;            /**< Duration of the last model request; 0 = none yet. */
    uint16_t preview_fps;         /**< Live preview frames per second; 0 = no camera. */
    bool camera_ok;               /**< Camera opened and streaming. */
    uint16_t frame_w;
    uint16_t frame_h;
    uint8_t count;                /**< Valid entries in detections[]. */
    pothole_detection_t detections[POTHOLE_SOURCE_MAX_DETECTIONS];
} pothole_source_snapshot_t;

/** Copy the latest detector state into out. Implemented by the device detector
 * and by the Host mock; safe to call from the UI loop. Returns false when no
 * snapshot is available yet (out is left unchanged). */
bool pothole_source_read(pothole_source_snapshot_t *out);

#ifdef __cplusplus
}
#endif

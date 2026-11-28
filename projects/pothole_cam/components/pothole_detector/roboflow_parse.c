// SPDX-License-Identifier: Apache-2.0
/* Minimal parser for the fixed Roboflow detection reply; avoids a JSON
 * dependency. Only the numeric fields the app uses are read. */
#include "roboflow_parse.h"

#include <stdlib.h>
#include <string.h>

/* Find "key": inside [p, end) and parse the number after it. */
static bool number_after(const char *p, const char *end, const char *key, double *out)
{
    const size_t klen = strlen(key);
    for (const char *s = p; s + klen + 2 < end; ++s) {
        if (*s == '"' && strncmp(s + 1, key, klen) == 0 && s[klen + 1] == '"') {
            const char *v = s + klen + 2;
            while (v < end && (*v == ' ' || *v == ':')) {
                ++v;
            }
            char *stop = NULL;
            *out = strtod(v, &stop);
            return stop && stop != v && stop <= end;
        }
    }
    return false;
}

/* Matching '}' for the '{' at open, respecting nesting; NULL if unbalanced. */
static const char *object_end(const char *open, const char *end)
{
    int depth = 0;
    for (const char *s = open; s < end; ++s) {
        if (*s == '{') {
            ++depth;
        } else if (*s == '}' && --depth == 0) {
            return s;
        }
    }
    return NULL;
}

bool roboflow_parse(const char *json, size_t len, pothole_detection_t *out, uint8_t *count,
                    uint16_t *frame_w, uint16_t *frame_h)
{
    const char *end = json + len;
    *count = 0;
    const char *image = strstr(json, "\"image\"");
    const char *preds = strstr(json, "\"predictions\"");
    if (!image || !preds || image >= end || preds >= end) {
        return false;
    }
    const char *img_open = memchr(image, '{', (size_t)(end - image));
    const char *img_close = img_open ? object_end(img_open, end) : NULL;
    double w, h;
    if (!img_close || !number_after(img_open, img_close, "width", &w) ||
            !number_after(img_open, img_close, "height", &h) || w <= 0 || h <= 0) {
        return false;
    }
    *frame_w = (uint16_t)w;
    *frame_h = (uint16_t)h;

    const char *arr = memchr(preds, '[', (size_t)(end - preds));
    if (!arr) {
        return false;
    }
    for (const char *s = arr + 1; s < end && *s != ']' && *count < POTHOLE_SOURCE_MAX_DETECTIONS; ++s) {
        if (*s != '{') {
            continue;
        }
        const char *close = object_end(s, end);
        if (!close) {
            return false;
        }
        double cx, cy, bw, bh, conf;
        if (number_after(s, close, "x", &cx) && number_after(s, close, "y", &cy) &&
                number_after(s, close, "width", &bw) && number_after(s, close, "height", &bh) &&
                number_after(s, close, "confidence", &conf)) {
            out[*count] = (pothole_detection_t) {
                .confidence = (float)conf,
                .x = (int16_t)(cx - bw / 2), .y = (int16_t)(cy - bh / 2),
                .w = (int16_t)bw, .h = (int16_t)bh,
            };
            ++*count;
        }
        s = close;
    }
    return true;
}

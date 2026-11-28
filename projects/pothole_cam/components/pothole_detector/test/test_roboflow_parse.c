// SPDX-License-Identifier: Apache-2.0
#include <stdio.h>
#include <string.h>

#include "roboflow_parse.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(void)
{
    /* Shape captured from serverless.roboflow.com on 2026-11-28. */
    const char *two = "{\"inference_id\":\"c7\",\"time\":0.05,\"image\":{\"width\":480,\"height\":480},"
        "\"predictions\":[{\"x\":237.5,\"y\":231.5,\"width\":475.0,\"height\":463.0,\"confidence\":0.9999,"
        "\"class\":\"pothole\",\"class_id\":0,\"detection_id\":\"13c5\"},"
        "{\"x\":100,\"y\":300,\"width\":60,\"height\":40,\"confidence\":0.42,\"class\":\"pothole\"}]}";
    pothole_detection_t d[POTHOLE_SOURCE_MAX_DETECTIONS];
    uint8_t n = 0;
    uint16_t w = 0, h = 0;
    CHECK(roboflow_parse(two, strlen(two), d, &n, &w, &h));
    CHECK(n == 2 && w == 480 && h == 480);
    CHECK(d[0].x == 0 && d[0].y == 0 && d[0].w == 475 && d[0].h == 463);
    CHECK(d[0].confidence > 0.999f);
    CHECK(d[1].x == 70 && d[1].y == 280 && d[1].w == 60 && d[1].h == 40);

    const char *none = "{\"image\":{\"width\":480,\"height\":480},\"predictions\":[]}";
    CHECK(roboflow_parse(none, strlen(none), d, &n, &w, &h) && n == 0);

    const char *err = "{\"message\":\"Unauthorized api_key\"}";
    CHECK(!roboflow_parse(err, strlen(err), d, &n, &w, &h));

    const char *trunc = "{\"image\":{\"width\":480,\"height\":480},\"predictions\":[{\"x\":1,\"y\":";
    CHECK(roboflow_parse(trunc, strlen(trunc), d, &n, &w, &h) == false);

    if (failures) {
        return 1;
    }
    printf("roboflow_parse: all tests passed\n");
    return 0;
}

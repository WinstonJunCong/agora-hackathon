// SPDX-License-Identifier: Apache-2.0
/* Host tests for the pure pothole display state machine.
 * Each test maps to a scenario in the pothole-alert-ui spec. */

#include <stdio.h>
#include <string.h>

#include "pothole_state.h"

static int failures;

#define CHECK(cond) do { \
        if (!(cond)) { \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++failures; \
        } \
    } while (0)

/* Builds snapshots with an increasing seq, as the detector would. */
typedef struct {
    pothole_source_snapshot_t snap;
} feed_t;

static void feed_init(feed_t *f)
{
    memset(f, 0, sizeof(*f));
    f->snap.net = POTHOLE_NET_ONLINE;
    f->snap.frame_w = 640;
    f->snap.frame_h = 480;
}

static const pothole_source_snapshot_t *feed_result(feed_t *f, unsigned n, const float *conf)
{
    f->snap.seq++;
    f->snap.infer = POTHOLE_INFER_OK;
    f->snap.error = POTHOLE_ERR_NONE;
    f->snap.count = (uint8_t)n;
    for (unsigned i = 0; i < n; ++i) {
        f->snap.detections[i] = (pothole_detection_t) {
            .confidence = conf[i], .x = 10, .y = 10, .w = 50, .h = 40,
        };
    }
    return &f->snap;
}

static const pothole_source_snapshot_t *feed_clear(feed_t *f)
{
    return feed_result(f, 0, NULL);
}

static const pothole_source_snapshot_t *feed_error(feed_t *f, pothole_err_t err)
{
    f->snap.seq++;
    f->snap.infer = POTHOLE_INFER_ERROR;
    f->snap.error = err;
    f->snap.count = 0;
    return &f->snap;
}

static void test_starting_up_shows_connecting(void)
{
    pothole_state_t s;
    pothole_state_init(&s, NULL);
    pothole_state_update(&s, NULL, 0);
    CHECK(s.display.view == POTHOLE_VIEW_CONNECTING);

    feed_t f;
    feed_init(&f);
    f.snap.net = POTHOLE_NET_CONNECTING;
    pothole_state_update(&s, &f.snap, 100);
    CHECK(s.display.view == POTHOLE_VIEW_CONNECTING);

    /* Online but no inference finished yet: still connecting. */
    f.snap.net = POTHOLE_NET_ONLINE;
    pothole_state_update(&s, &f.snap, 200);
    CHECK(s.display.view == POTHOLE_VIEW_CONNECTING);
}

static void test_clear_road_shows_scanning(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    pothole_state_update(&s, feed_clear(&f), 1000);
    CHECK(s.display.view == POTHOLE_VIEW_SCANNING);
    CHECK(s.display.events == 0);
}

static void test_offline_unconfigured_and_disconnected(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    f.snap.net = POTHOLE_NET_UNCONFIGURED;
    pothole_state_update(&s, &f.snap, 0);
    CHECK(s.display.view == POTHOLE_VIEW_OFFLINE);
    CHECK(s.display.net == POTHOLE_NET_UNCONFIGURED);

    f.snap.net = POTHOLE_NET_DISCONNECTED;
    pothole_state_update(&s, &f.snap, 100);
    CHECK(s.display.view == POTHOLE_VIEW_OFFLINE);
    CHECK(s.display.net == POTHOLE_NET_DISCONNECTED);
}

static void test_error_shows_reason(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    pothole_state_update(&s, feed_error(&f, POTHOLE_ERR_UNAUTHORIZED), 0);
    CHECK(s.display.view == POTHOLE_VIEW_ERROR);
    CHECK(s.display.error == POTHOLE_ERR_UNAUTHORIZED);

    /* A later success leaves the error state. */
    pothole_state_update(&s, feed_clear(&f), 1000);
    CHECK(s.display.view == POTHOLE_VIEW_SCANNING);
    CHECK(s.display.error == POTHOLE_ERR_NONE);
}

static void test_single_pothole(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.83f};
    pothole_state_update(&s, feed_result(&f, 1, c), 0);
    CHECK(s.display.view == POTHOLE_VIEW_POTHOLE);
    CHECK(s.display.count == 1);
    CHECK(s.display.confidence_pct == 83);
    CHECK(s.display.events == 1);
}

static void test_multiple_potholes_use_highest_confidence(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.61f, 0.92f, 0.74f};
    pothole_state_update(&s, feed_result(&f, 3, c), 0);
    CHECK(s.display.count == 3);
    CHECK(s.display.confidence_pct == 92);
}

static void test_low_confidence_ignored(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float low[] = {0.42f};
    pothole_state_update(&s, feed_result(&f, 1, low), 0);
    CHECK(s.display.view == POTHOLE_VIEW_SCANNING);
    CHECK(s.display.events == 0);

    /* Mixed: only the detection at or above threshold counts. */
    const float mixed[] = {0.30f, 0.50f};
    pothole_state_update(&s, feed_result(&f, 2, mixed), 1000);
    CHECK(s.display.view == POTHOLE_VIEW_POTHOLE);
    CHECK(s.display.count == 1);
    CHECK(s.display.confidence_pct == 50);
}

static void test_one_missed_frame_within_hold_keeps_alert(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.8f};
    pothole_state_update(&s, feed_result(&f, 1, c), 0);
    pothole_state_update(&s, feed_clear(&f), 1000);
    CHECK(s.display.view == POTHOLE_VIEW_POTHOLE);
    pothole_state_update(&s, feed_result(&f, 1, c), 1900);
    CHECK(s.display.view == POTHOLE_VIEW_POTHOLE);
    CHECK(s.display.events == 1);
}

static void test_road_clears_after_hold(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.8f};
    pothole_state_update(&s, feed_result(&f, 1, c), 0);
    pothole_state_update(&s, feed_clear(&f), 1000);
    pothole_state_update(&s, &f.snap, 1999);
    CHECK(s.display.view == POTHOLE_VIEW_POTHOLE);
    /* Ticks without a new result still expire the hold. */
    pothole_state_update(&s, &f.snap, 2000);
    CHECK(s.display.view == POTHOLE_VIEW_SCANNING);
}

static void test_sustained_pothole_counts_once(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.9f};
    for (uint32_t t = 0; t <= 20000; t += 1000) {
        pothole_state_update(&s, feed_result(&f, 1, c), t);
    }
    CHECK(s.display.events == 1);

    /* After it clears, a new pothole is a second event. */
    pothole_state_update(&s, feed_clear(&f), 21000);
    pothole_state_update(&s, &f.snap, 23000);
    CHECK(s.display.view == POTHOLE_VIEW_SCANNING);
    pothole_state_update(&s, feed_result(&f, 1, c), 24000);
    CHECK(s.display.events == 2);
}

static void test_same_seq_is_not_reprocessed(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.9f};
    const pothole_source_snapshot_t *snap = feed_result(&f, 1, c);
    pothole_state_update(&s, snap, 0);
    pothole_state_update(&s, snap, 100);
    pothole_state_update(&s, snap, 200);
    CHECK(s.display.frames == 1);
    CHECK(s.display.events == 1);
}

static void test_error_does_not_restart_event(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    const float c[] = {0.9f};
    pothole_state_update(&s, feed_result(&f, 1, c), 0);
    pothole_state_update(&s, feed_error(&f, POTHOLE_ERR_TIMEOUT), 1000);
    CHECK(s.display.view == POTHOLE_VIEW_ERROR);
    pothole_state_update(&s, feed_result(&f, 1, c), 1500);
    CHECK(s.display.view == POTHOLE_VIEW_POTHOLE);
    CHECK(s.display.events == 1);
}

static void test_update_reports_changes(void)
{
    pothole_state_t s;
    feed_t f;
    pothole_state_init(&s, NULL);
    feed_init(&f);
    CHECK(pothole_state_update(&s, feed_clear(&f), 0));
    CHECK(!pothole_state_update(&s, &f.snap, 100));
}

int main(void)
{
    test_starting_up_shows_connecting();
    test_clear_road_shows_scanning();
    test_offline_unconfigured_and_disconnected();
    test_error_shows_reason();
    test_single_pothole();
    test_multiple_potholes_use_highest_confidence();
    test_low_confidence_ignored();
    test_one_missed_frame_within_hold_keeps_alert();
    test_road_clears_after_hold();
    test_sustained_pothole_counts_once();
    test_same_seq_is_not_reprocessed();
    test_error_does_not_restart_event();
    test_update_reports_changes();
    if (failures) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("pothole_state: all tests passed\n");
    return 0;
}

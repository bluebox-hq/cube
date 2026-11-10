#include "hw/motion.h"

#include <math.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "qmi8658.h"

#include "hw/handheld.h"
#include "hw/nudge.h"

static const char *TAG = "motion";

#define SAMPLE_MS 20
#define LIFT_G 0.40f // |a| - 1 g beyond this counts as movement
#define LIFT_HOLD_MS 100 // movement must last this long to be a lift
#define STILL_MS 2000 // stillness before put_down
#define ORIENT_SETTLE_MS 600 // new face must hold this long
// A new in-plane gravity direction must hold this long before the screen follows it. Long on
// purpose: turning the UI redraws everything, and a cube being picked up, put down or wobbling
// through a quarter boundary must not trigger that. The direction must also stay well inside its
// quarter the whole time (TILT_DEAD_DEG): one sample near a diagonal restarts the count.
#define TILT_SETTLE_MS 2000
#define TILT_MIN_G 0.60f // in-plane gravity below this: the screen lies flat, no direction
#define TILT_DEAD_DEG 30.f // ignore directions within this of a diagonal
// A nudge after this much time without one is logged at info level (about once per wake); nudges
// while the cube is being handled are logged at debug level only.
#define NUDGE_LOG_QUIET_MS 10000

static qmi8658_dev_t s_dev;
static motion_cb_t s_cb;
static volatile motion_orientation_t s_orientation = MOTION_UPRIGHT;
static volatile bool s_lifted;
static volatile int s_quarter = -1;
static volatile bool s_in_hand;

// "Upright" is however the cube rests: the first orientation it holds still for
// REF_LEARN_MS after boot becomes the reference, so the screen may face up or
// forward. Tilting more than ~45 degrees away from it is "side".
#define REF_LEARN_MS 1500
static float s_ref[3];
static bool s_has_ref;

static motion_orientation_t classify(float gx, float gy, float gz)
{
    if (!s_has_ref) {
        return MOTION_UPRIGHT;
    }
    float mag = sqrtf(gx * gx + gy * gy + gz * gz);
    float c = mag > 0.1f ? (gx * s_ref[0] + gy * s_ref[1] + gz * s_ref[2]) / mag : 1.f;
    if (c > 0.7f) {
        return MOTION_UPRIGHT;
    }
    if (c < -0.7f) {
        return MOTION_UPSIDE_DOWN;
    }
    return MOTION_SIDE;
}

static void emit(motion_event_type_t type, motion_orientation_t o)
{
    if (s_cb) {
        motion_event_t ev = {.type = type, .orientation = o, .quarter = s_quarter};
        s_cb(&ev);
    }
}

// Quarter turn of gravity in the board plane, or -1 (flat, or too close to a diagonal to call).
static int gravity_quarter(float gx, float gy)
{
    float in_plane = sqrtf(gx * gx + gy * gy);
    if (in_plane < TILT_MIN_G) {
        return -1;
    }
    float deg = atan2f(gy, gx) * 180.f / (float)M_PI; // -180..180
    int q = (int)lroundf(deg / 90.f);
    float off = fabsf(deg - 90.f * q);
    if (off > 45.f - TILT_DEAD_DEG) {
        return -1;
    }
    return ((q % 4) + 4) % 4;
}

static void motion_task(void *arg)
{
    (void)arg;
    int moving_ms = 0, still_ms = 0, candidate_ms = 0, tilt_ms = 0;
    motion_orientation_t candidate = s_orientation;
    int tilt_candidate = -1;
    nudge_t nudge;
    nudge_init(&nudge);
    handheld_t hand;
    handheld_init(&hand);
    int64_t last_nudge_us = INT64_MIN / 2;
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        float x, y, z;
        if (qmi8658_read_accel(&s_dev, &x, &y, &z) == ESP_OK) {
            float gx = x / 1000.f, gy = y / 1000.f, gz = z / 1000.f;
            float mag = sqrtf(gx * gx + gy * gy + gz * gz);
            if (nudge_step(&nudge, gx, gy, gz, SAMPLE_MS)) {
                int64_t now = esp_timer_get_time();
                if (now - last_nudge_us >= (int64_t)NUDGE_LOG_QUIET_MS * 1000) {
                    ESP_LOGI(TAG, "nudge");
                } else {
                    ESP_LOGD(TAG, "nudge");
                }
                last_nudge_us = now;
                emit(MOTION_EVENT_NUDGE, s_orientation);
            }
            handheld_event_t held = handheld_step(&hand, gx, gy, gz, SAMPLE_MS);
            if (held != HANDHELD_NONE) {
                // Logged with the smoothed vector, for tuning the thresholds in hw/handheld.c on the real
                // cube.
                s_in_hand = held == HANDHELD_PICKED_UP;
                ESP_LOGI(TAG, "%s (%.2f, %.2f, %.2f)", s_in_hand ? "in hand" : "out of hand", hand.smooth[0],
                    hand.smooth[1], hand.smooth[2]);
                emit(s_in_hand ? MOTION_EVENT_IN_HAND : MOTION_EVENT_OUT_OF_HAND, s_orientation);
            }
            bool moving = fabsf(mag - 1.f) > LIFT_G;

            if (moving) {
                moving_ms += SAMPLE_MS;
                still_ms = 0;
                tilt_ms = 0;
                if (!s_lifted && moving_ms >= LIFT_HOLD_MS) {
                    s_lifted = true;
                    ESP_LOGI(TAG, "lift");
                    emit(MOTION_EVENT_LIFT, s_orientation);
                }
            } else {
                moving_ms = 0;
                still_ms += SAMPLE_MS;
                if (s_lifted && still_ms >= STILL_MS) {
                    s_lifted = false;
                    ESP_LOGI(TAG, "put down");
                    emit(MOTION_EVENT_PUT_DOWN, s_orientation);
                }
                if (!s_has_ref && still_ms >= REF_LEARN_MS) {
                    float m = mag > 0.1f ? mag : 1.f;
                    s_ref[0] = gx / m;
                    s_ref[1] = gy / m;
                    s_ref[2] = gz / m;
                    s_has_ref = true;
                    ESP_LOGI(
                        TAG, "rest orientation learned (%.2f, %.2f, %.2f)", s_ref[0], s_ref[1], s_ref[2]);
                }
                int q = gravity_quarter(gx, gy);
                if (q != tilt_candidate) {
                    tilt_candidate = q;
                    tilt_ms = 0;
                } else if (q >= 0 && q != s_quarter) {
                    tilt_ms += SAMPLE_MS;
                    if (tilt_ms >= TILT_SETTLE_MS) {
                        s_quarter = q;
                        ESP_LOGI(TAG, "gravity quarter %d", q);
                        emit(MOTION_EVENT_TILT, s_orientation);
                    }
                }
                motion_orientation_t o = classify(gx, gy, gz);
                if (o != candidate) {
                    candidate = o;
                    candidate_ms = 0;
                } else {
                    candidate_ms += SAMPLE_MS;
                    if (o != s_orientation && candidate_ms >= ORIENT_SETTLE_MS) {
                        s_orientation = o;
                        ESP_LOGI(TAG, "orientation %s", motion_orientation_name(o));
                        emit(MOTION_EVENT_ORIENTATION, o);
                    }
                }
            }
        }
        vTaskDelayUntil(&last, pdMS_TO_TICKS(SAMPLE_MS));
    }
}

bool motion_init(i2c_master_bus_handle_t bus, motion_cb_t cb)
{
    s_cb = cb;
    if (qmi8658_init(&s_dev, bus, QMI8658_ADDRESS_HIGH) != ESP_OK &&
        qmi8658_init(&s_dev, bus, QMI8658_ADDRESS_LOW) != ESP_OK) {
        ESP_LOGW(TAG, "IMU not found; lift and orientation disabled");
        return false;
    }
    qmi8658_set_accel_range(&s_dev, QMI8658_ACCEL_RANGE_4G);
    qmi8658_set_accel_odr(&s_dev, QMI8658_ACCEL_ODR_125HZ);
    qmi8658_set_accel_unit_mg(&s_dev, true);
    qmi8658_enable_accel(&s_dev, true);
    xTaskCreate(motion_task, "motion", 3072, NULL, 4, NULL);
    return true;
}

motion_orientation_t motion_orientation(void)
{
    return s_orientation;
}

int motion_gravity_quarter(void)
{
    return s_quarter;
}

bool motion_is_lifted(void)
{
    return s_lifted;
}

bool motion_in_hand(void)
{
    return s_in_hand;
}

const char *motion_orientation_name(motion_orientation_t o)
{
    switch (o) {
    case MOTION_SIDE:
        return "side";
    case MOTION_UPSIDE_DOWN:
        return "upside_down";
    default:
        return "upright";
    }
}

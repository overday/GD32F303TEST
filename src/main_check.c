#include "main_check.h"
#include "board/board_io.h"
#include "config/app_config.h"
#include "network/network.h"
#include <string.h>

#define MAIN_CHECK_SENSOR_INPUT_INDEX       4U
#define MAIN_CHECK_NORMAL_DEFAULT_MS        80U
#define MAIN_CHECK_DOUBLE_RATIO_PERCENT     180U
#define MAIN_CHECK_MIN_VALID_MS             20U
#define MAIN_CHECK_SENSOR_STUCK_MS          2000U
#define MAIN_CHECK_RELEASE_CONFIRM_MS       7U
#define MAIN_CHECK_SETTLE_GRACE_MS          200U
#define MAIN_CHECK_EVENT_RETRY_MS           1000U
#define MAIN_CHECK_READER_FAULT_STREAK      3U
#define MAIN_CHECK_MAX_RFIDS                2U
#define MAIN_CHECK_EVENT_QUEUE_SIZE         8U

typedef struct {
    uint32_t id;
    uint32_t sensor_duration_ms;
    char result[24];
    char rfids[MAIN_CHECK_MAX_RFIDS][RFID_TEXT_MAX_LEN];
    uint8_t rfid_count;
    uint32_t last_sent_ms;
} main_check_event_t;

static main_check_event_t event_queue[MAIN_CHECK_EVENT_QUEUE_SIZE];
static uint8_t event_count;
static uint32_t next_event_id = 1U;
static uint32_t dropped_event_count;

static char window_rfids[MAIN_CHECK_MAX_RFIDS][RFID_TEXT_MAX_LEN];
static char orphan_rfid[RFID_TEXT_MAX_LEN];
static uint8_t window_rfid_count;
static uint8_t orphan_pending;
static uint8_t sensor_was_active;
static uint8_t release_pending;
static uint8_t settle_pending;
static uint8_t sensor_fault_active;
static uint8_t sensor_fault_reported;
static uint8_t reader_fault_active;
static uint8_t no_rfid_streak;
static uint32_t sensor_active_start_ms;
static uint32_t sensor_release_start_ms;
static uint32_t settle_deadline_ms;
static uint32_t orphan_deadline_ms;
static uint32_t current_sensor_duration_ms;
static uint32_t normal_avg_ms = MAIN_CHECK_NORMAL_DEFAULT_MS;
static uint32_t passage_count;
static uint32_t double_count;
static uint32_t no_rfid_count;
static uint32_t rfid_without_sensor_count;

static void main_check_copy_text(char *target, uint8_t target_size, const char *source)
{
    uint8_t i = 0U;

    if (target_size == 0U) {
        return;
    }
    while ((source != 0) && (source[i] != '\0') && (i < (uint8_t)(target_size - 1U))) {
        target[i] = source[i];
        i++;
    }
    target[i] = '\0';
}

static int8_t main_check_window_find(const char *rfid)
{
    uint8_t i;

    for (i = 0U; i < window_rfid_count; i++) {
        if (strcmp(window_rfids[i], rfid) == 0) {
            return (int8_t)i;
        }
    }
    return -1;
}

static void main_check_window_add(const char *rfid)
{
    if ((rfid == 0) || (rfid[0] == '\0') || (main_check_window_find(rfid) >= 0)) {
        return;
    }
    if (window_rfid_count < MAIN_CHECK_MAX_RFIDS) {
        main_check_copy_text(window_rfids[window_rfid_count], RFID_TEXT_MAX_LEN, rfid);
        window_rfid_count++;
    }
}

static void main_check_drop_head(void)
{
    uint8_t i;

    if (event_count == 0U) {
        return;
    }
    for (i = 1U; i < event_count; i++) {
        event_queue[i - 1U] = event_queue[i];
    }
    event_count--;
}

static void main_check_queue_event(const char *result, uint32_t duration_ms,
                                   const char *rfid1, const char *rfid2,
                                   uint8_t rfid_count)
{
    main_check_event_t *event;

    if (event_count >= MAIN_CHECK_EVENT_QUEUE_SIZE) {
        main_check_drop_head();
        dropped_event_count++;
    }

    event = &event_queue[event_count++];
    memset(event, 0, sizeof(*event));
    event->id = next_event_id++;
    if (next_event_id == 0U) {
        next_event_id = 1U;
    }
    event->sensor_duration_ms = duration_ms;
    event->rfid_count = rfid_count > MAIN_CHECK_MAX_RFIDS ? MAIN_CHECK_MAX_RFIDS : rfid_count;
    main_check_copy_text(event->result, sizeof(event->result), result);
    if ((event->rfid_count > 0U) && (rfid1 != 0)) {
        main_check_copy_text(event->rfids[0], RFID_TEXT_MAX_LEN, rfid1);
    }
    if ((event->rfid_count > 1U) && (rfid2 != 0)) {
        main_check_copy_text(event->rfids[1], RFID_TEXT_MAX_LEN, rfid2);
    }
}

static void main_check_reset_window(void)
{
    window_rfid_count = 0U;
    window_rfids[0][0] = '\0';
    window_rfids[1][0] = '\0';
    release_pending = 0U;
    settle_pending = 0U;
    current_sensor_duration_ms = 0U;
}

static void main_check_settle_window(void)
{
    uint8_t duration_double =
        ((current_sensor_duration_ms >= MAIN_CHECK_MIN_VALID_MS) &&
         ((current_sensor_duration_ms * 100U) >=
          (normal_avg_ms * MAIN_CHECK_DOUBLE_RATIO_PERCENT))) ? 1U : 0U;
    uint8_t is_double =
        ((duration_double != 0U) || (window_rfid_count >= MAIN_CHECK_MAX_RFIDS)) ? 1U : 0U;

    passage_count++;
    if (window_rfid_count == 0U) {
        no_rfid_count++;
        if (no_rfid_streak < 0xFFU) {
            no_rfid_streak++;
        }
        if (no_rfid_streak >= MAIN_CHECK_READER_FAULT_STREAK) {
            reader_fault_active = 1U;
        }
        main_check_queue_event("no_rfid", current_sensor_duration_ms, 0, 0, 0U);
    } else if (is_double != 0U) {
        double_count++;
        no_rfid_streak = 0U;
        reader_fault_active = 0U;
        main_check_queue_event("double", current_sensor_duration_ms,
                               window_rfids[0],
                               window_rfid_count > 1U ? window_rfids[1] : 0,
                               window_rfid_count);
    } else {
        if ((current_sensor_duration_ms >= MAIN_CHECK_MIN_VALID_MS) &&
            (current_sensor_duration_ms <= MAIN_CHECK_SENSOR_STUCK_MS)) {
            normal_avg_ms = ((normal_avg_ms * 7U) + current_sensor_duration_ms) / 8U;
        }
        no_rfid_streak = 0U;
        reader_fault_active = 0U;
        main_check_queue_event("single", current_sensor_duration_ms,
                               window_rfids[0], 0, 1U);
    }
    main_check_reset_window();
}

static void main_check_send_head(uint32_t now_ms)
{
    main_check_event_t *event;

    if (event_count == 0U) {
        return;
    }
    event = &event_queue[0];
    if ((event->last_sent_ms != 0U) &&
        ((uint32_t)(now_ms - event->last_sent_ms) < MAIN_CHECK_EVENT_RETRY_MS)) {
        return;
    }

    network_send_main_check_event(event->id, event->result,
                                  event->rfids[0], event->rfids[1],
                                  event->rfid_count,
                                  event->sensor_duration_ms);
    event->last_sent_ms = now_ms == 0U ? 1U : now_ms;
}

void main_check_init(void)
{
    memset(event_queue, 0, sizeof(event_queue));
    event_count = 0U;
    next_event_id = 1U;
    dropped_event_count = 0U;
    orphan_pending = 0U;
    orphan_rfid[0] = '\0';
    sensor_fault_active = 0U;
    sensor_fault_reported = 0U;
    reader_fault_active = 0U;
    no_rfid_streak = 0U;
    passage_count = 0U;
    double_count = 0U;
    no_rfid_count = 0U;
    rfid_without_sensor_count = 0U;
    normal_avg_ms = MAIN_CHECK_NORMAL_DEFAULT_MS;
    main_check_reset_window();
    sensor_was_active = board_io_input_is_active(MAIN_CHECK_SENSOR_INPUT_INDEX);
    if (sensor_was_active != 0U) {
        sensor_active_start_ms = 0U;
    }
}

void main_check_on_rfid(const char *rfid, uint32_t now_ms)
{
    if ((rfid == 0) || (rfid[0] == '\0')) {
        return;
    }
    if ((sensor_was_active != 0U) || (release_pending != 0U) || (settle_pending != 0U)) {
        main_check_window_add(rfid);
        return;
    }

    if (orphan_pending != 0U) {
        if (strcmp(orphan_rfid, rfid) == 0) {
            return;
        }
        rfid_without_sensor_count++;
        main_check_queue_event("rfid_without_sensor", 0U, orphan_rfid, 0, 1U);
    }
    main_check_copy_text(orphan_rfid, RFID_TEXT_MAX_LEN, rfid);
    orphan_pending = 1U;
    orphan_deadline_ms = now_ms + MAIN_CHECK_SETTLE_GRACE_MS;
}

void main_check_process(uint32_t now_ms)
{
    uint8_t sensor_active = board_io_input_is_active(MAIN_CHECK_SENSOR_INPUT_INDEX);

    if ((sensor_active != 0U) && (sensor_was_active == 0U)) {
        if (settle_pending != 0U) {
            main_check_settle_window();
        }
        main_check_reset_window();
        if ((orphan_pending != 0U) &&
            ((int32_t)(now_ms - orphan_deadline_ms) < 0)) {
            main_check_window_add(orphan_rfid);
            orphan_pending = 0U;
            orphan_rfid[0] = '\0';
        } else if (orphan_pending != 0U) {
            rfid_without_sensor_count++;
            main_check_queue_event("rfid_without_sensor", 0U, orphan_rfid, 0, 1U);
            orphan_pending = 0U;
            orphan_rfid[0] = '\0';
        }
        sensor_active_start_ms = now_ms;
        sensor_fault_active = 0U;
        sensor_fault_reported = 0U;
    }

    if ((sensor_active == 0U) && (sensor_was_active != 0U)) {
        sensor_release_start_ms = now_ms;
        release_pending = 1U;
    }

    if ((sensor_active != 0U) &&
        (sensor_fault_reported == 0U) &&
        ((uint32_t)(now_ms - sensor_active_start_ms) >= MAIN_CHECK_SENSOR_STUCK_MS)) {
        sensor_fault_active = 1U;
        sensor_fault_reported = 1U;
        main_check_queue_event("sensor_stuck",
                               now_ms - sensor_active_start_ms,
                               window_rfid_count > 0U ? window_rfids[0] : 0,
                               window_rfid_count > 1U ? window_rfids[1] : 0,
                               window_rfid_count);
    }

    if ((sensor_active == 0U) &&
        (release_pending != 0U) &&
        ((uint32_t)(now_ms - sensor_release_start_ms) >= MAIN_CHECK_RELEASE_CONFIRM_MS)) {
        current_sensor_duration_ms = sensor_release_start_ms - sensor_active_start_ms;
        release_pending = 0U;
        if (sensor_fault_reported != 0U) {
            main_check_reset_window();
            sensor_fault_active = 0U;
            sensor_fault_reported = 0U;
        } else {
            settle_pending = 1U;
            settle_deadline_ms = now_ms + MAIN_CHECK_SETTLE_GRACE_MS;
        }
    }

    if ((settle_pending != 0U) &&
        ((int32_t)(now_ms - settle_deadline_ms) >= 0)) {
        main_check_settle_window();
    }

    if ((orphan_pending != 0U) &&
        ((int32_t)(now_ms - orphan_deadline_ms) >= 0)) {
        rfid_without_sensor_count++;
        main_check_queue_event("rfid_without_sensor", 0U, orphan_rfid, 0, 1U);
        orphan_pending = 0U;
        orphan_rfid[0] = '\0';
    }

    sensor_was_active = sensor_active;
    main_check_send_head(now_ms);
}

void main_check_ack_event(uint32_t event_id)
{
    if ((event_count > 0U) && (event_queue[0].id == event_id)) {
        main_check_drop_head();
    }
}

uint8_t main_check_pending_event_count(void)
{
    return event_count;
}

uint32_t main_check_dropped_event_count(void)
{
    return dropped_event_count;
}

uint32_t main_check_passage_count(void)
{
    return passage_count;
}

uint32_t main_check_double_count(void)
{
    return double_count;
}

uint32_t main_check_no_rfid_count(void)
{
    return no_rfid_count;
}

uint32_t main_check_rfid_without_sensor_count(void)
{
    return rfid_without_sensor_count;
}

uint8_t main_check_sensor_fault(void)
{
    return sensor_fault_active;
}

uint8_t main_check_reader_fault(void)
{
    return reader_fault_active;
}

uint32_t main_check_normal_ms(void)
{
    return normal_avg_ms;
}

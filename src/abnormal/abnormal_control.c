#include "abnormal/abnormal_control.h"
#include "board/board_io.h"
#include "rfid/rfid.h"

#define ABNORMAL_INPUT_INDEX              4U
#define ABNORMAL_NORMAL_DEFAULT_MS        80U
#define ABNORMAL_RATIO_PERCENT            180U
#define ABNORMAL_MIN_VALID_MS             20U
#define ABNORMAL_MAX_VALID_MS             2000U
#define ABNORMAL_RELEASE_CONFIRM_MS        7U

static uint32_t normal_avg_ms = ABNORMAL_NORMAL_DEFAULT_MS;
static uint32_t active_start_ms;
static uint32_t release_start_ms;
static uint8_t in5_was_active;
static uint8_t release_pending;

uint32_t abnormal_control_normal_ms(void)
{
    return normal_avg_ms;
}

void abnormal_control_process(uint32_t now_ms)
{
    uint8_t in5_active = board_io_input_is_active(ABNORMAL_INPUT_INDEX);

    if ((in5_active != 0U) && (in5_was_active == 0U)) {
        if (release_pending != 0U) {
            release_pending = 0U;
        } else {
            active_start_ms = now_ms;
            rfid_detection_window_start(now_ms);
        }
    }

    if ((in5_active == 0U) && (in5_was_active != 0U)) {
        release_start_ms = now_ms;
        release_pending = 1U;
    }

    if ((in5_active == 0U) &&
        (release_pending != 0U) &&
        ((now_ms - release_start_ms) >= ABNORMAL_RELEASE_CONFIRM_MS)) {
        uint32_t duration_ms = release_start_ms - active_start_ms;
        uint8_t duration_double =
            ((duration_ms >= ABNORMAL_MIN_VALID_MS) &&
             ((duration_ms * 100U) >= (normal_avg_ms * ABNORMAL_RATIO_PERCENT))) ? 1U : 0U;

        if ((duration_ms >= ABNORMAL_MIN_VALID_MS) &&
            (duration_double == 0U) &&
            (duration_ms <= ABNORMAL_MAX_VALID_MS)) {
            normal_avg_ms = ((normal_avg_ms * 7U) + duration_ms) / 8U;
        }

        rfid_detection_window_end(now_ms, duration_double);
        release_pending = 0U;
    }

    in5_was_active = in5_active;
}

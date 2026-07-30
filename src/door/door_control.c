#include "door/door_control.h"
#include "board/board_io.h"
#include "chip/chip_store.h"
#include "config/app_config.h"
#include "config/runtime_config.h"

#define IN1_TRIGGER_DEBOUNCE_MS 5U
#define DOOR_IDLE_CLOSE_MS    3000U
#define DOOR_ABSOLUTE_OPEN_MS 30000U

typedef enum {
    DOOR_DECISION_DENY = 0,
    DOOR_DECISION_ALLOW,
} door_decision_t;

static door_decision_t door_decision;
static door_mode_t current_mode;
static char pending_rfid[RFID_TEXT_MAX_LEN];
static uint32_t decision_start_ms;
static uint32_t door_open_start_ms;
static uint32_t door_last_activity_ms;
static uint32_t in1_active_start_ms;
static uint8_t door_is_open;
static uint8_t in1_stable_active;
static uint8_t in1_active_pending;
static uint8_t outbound_decision_pending;
static uint8_t inbound_pass_in_progress;

static void door_control_reset_to_deny(void)
{
    door_decision = DOOR_DECISION_DENY;
    pending_rfid[0] = '\0';
}

static void door_control_close(void)
{
    door_is_open = 0U;
    board_io_output_set(0U, 0U);
}

static void door_control_open(uint32_t now_ms)
{
    if (door_is_open == 0U) {
        door_open_start_ms = now_ms;
    }
    door_is_open = 1U;
    board_io_output_set(0U, 1U);
}

static void door_control_copy_pending_rfid(const char *rfid)
{
    uint8_t i;

    for (i = 0U; (rfid[i] != '\0') && (i < (uint8_t)(RFID_TEXT_MAX_LEN - 1U)); i++) {
        pending_rfid[i] = rfid[i];
    }
    pending_rfid[i] = '\0';
}

void door_control_set_mode(door_mode_t mode, uint32_t now_ms)
{
    door_mode_t previous_mode = current_mode;

    current_mode = mode;
    door_control_reset_to_deny();
    outbound_decision_pending = 0U;
    inbound_pass_in_progress = 0U;

    if ((previous_mode == DOOR_MODE_OUTBOUND) &&
        (current_mode == DOOR_MODE_INBOUND)) {
        chip_store_clear();
    }

    if (current_mode == DOOR_MODE_OUTBOUND) {
        door_control_open(now_ms);
    } else {
        door_control_close();
    }
}

door_mode_t door_control_mode(void)
{
    return current_mode;
}

const char *door_control_mode_text(void)
{
    return (current_mode == DOOR_MODE_OUTBOUND) ? "outbound" : "inbound";
}

void door_control_allow(const char *rfid, uint32_t now_ms)
{
    if (current_mode == DOOR_MODE_OUTBOUND) {
        door_decision = DOOR_DECISION_ALLOW;
        door_control_copy_pending_rfid(rfid);
        outbound_decision_pending = 1U;
        return;
    }

    door_decision = DOOR_DECISION_ALLOW;
    decision_start_ms = now_ms;
    door_control_copy_pending_rfid(rfid);

    if (door_is_open != 0U) {
        door_last_activity_ms = now_ms;
    }
}

void door_control_deny(uint32_t now_ms)
{
    (void)now_ms;
    if (current_mode == DOOR_MODE_OUTBOUND) {
        door_decision = DOOR_DECISION_DENY;
        pending_rfid[0] = '\0';
        outbound_decision_pending = 1U;
        return;
    }
    door_control_reset_to_deny();
}

static void door_control_consume_pending_rfid(void)
{
    int8_t matched_index;

    if (pending_rfid[0] == '\0') {
        return;
    }

    matched_index = chip_store_find(pending_rfid);
    if (matched_index >= 0) {
        chip_store_remove_at((uint8_t)matched_index);
    }
    pending_rfid[0] = '\0';
}

static void door_control_process_outbound(uint32_t now_ms, uint8_t in1_new_trigger)
{
    if (in1_new_trigger == 0U) {
        return;
    }

    if (outbound_decision_pending != 0U) {
        if (door_decision == DOOR_DECISION_ALLOW) {
            door_control_close();
        } else {
            door_control_open(now_ms);
        }
    } else {
        door_control_open(now_ms);
    }

    door_control_reset_to_deny();
    outbound_decision_pending = 0U;
}

void door_control_process(uint32_t now_ms)
{
    const runtime_config_t *config = runtime_config_get();
    uint8_t in1_raw_active = board_io_input_is_active(0U);
    uint8_t in1_new_trigger = 0U;

    if (in1_raw_active == 0U) {
        in1_stable_active = 0U;
        in1_active_pending = 0U;
        if (inbound_pass_in_progress != 0U) {
            inbound_pass_in_progress = 0U;
        }
    } else if (in1_stable_active == 0U) {
        if (in1_active_pending == 0U) {
            in1_active_pending = 1U;
            in1_active_start_ms = now_ms;
        } else if ((now_ms - in1_active_start_ms) >= IN1_TRIGGER_DEBOUNCE_MS) {
            in1_stable_active = 1U;
            in1_active_pending = 0U;
            in1_new_trigger = 1U;
        }
    }

    if (current_mode == DOOR_MODE_OUTBOUND) {
        door_control_process_outbound(now_ms, in1_new_trigger);
        return;
    }

    if ((door_decision == DOOR_DECISION_ALLOW) &&
        (pending_rfid[0] != '\0') &&
        ((now_ms - decision_start_ms) >= config->door_auth_wait_ms)) {
        door_control_reset_to_deny();
    }

    if (door_is_open != 0U) {
        if ((now_ms - door_open_start_ms) >= DOOR_ABSOLUTE_OPEN_MS) {
            door_control_close();
            door_control_reset_to_deny();
            return;
        }

        if ((door_decision == DOOR_DECISION_DENY) &&
            (in1_new_trigger != 0U)) {
            door_control_close();
        } else if (in1_stable_active != 0U) {
            if (door_decision == DOOR_DECISION_ALLOW) {
                door_control_consume_pending_rfid();
                inbound_pass_in_progress = 1U;
                door_last_activity_ms = now_ms;
                board_io_output_set(0U, 1U);
            }
        } else if ((now_ms - door_last_activity_ms) >= DOOR_IDLE_CLOSE_MS) {
            door_control_close();
            door_control_reset_to_deny();
        } else {
            board_io_output_set(0U, 1U);
        }
    } else {
        if ((door_decision == DOOR_DECISION_ALLOW) &&
            (pending_rfid[0] != '\0') &&
            (in1_new_trigger != 0U)) {
            door_control_consume_pending_rfid();
            inbound_pass_in_progress = 1U;
            door_is_open = 1U;
            door_open_start_ms = now_ms;
            door_last_activity_ms = now_ms;
            board_io_output_set(0U, 1U);
        } else {
            board_io_output_set(0U, 0U);
        }
    }
}

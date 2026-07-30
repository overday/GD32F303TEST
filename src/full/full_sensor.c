#include "full/full_sensor.h"
#include "board/board_io.h"
#include "config/firmware_role.h"
#include "config/runtime_config.h"
#if FIRMWARE_ROLE_SUPPORT_O1
#include "network/network.h"
#endif

#define FULL_SENSOR_INPUT_INDEX 1U

#if FIRMWARE_ROLE_SUPPORT_O1
static uint32_t raw_active_start_ms;
static uint32_t release_start_ms;
static uint32_t last_now_ms;
static uint8_t enabled_last;
static uint8_t raw_active;
static uint8_t raw_active_last;
static uint8_t confirmed_full;
static uint8_t release_pending;

static void full_sensor_clear_state(uint32_t now_ms, uint8_t current_raw)
{
    raw_active_start_ms = now_ms;
    release_start_ms = 0U;
    raw_active = current_raw;
    raw_active_last = current_raw;
    confirmed_full = 0U;
    release_pending = 0U;
}
#endif

void full_sensor_process(uint32_t now_ms)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    const runtime_config_t *config = runtime_config_get();
    uint8_t current_raw = board_io_input_is_active(FULL_SENSOR_INPUT_INDEX);

    last_now_ms = now_ms;

    if (config->full_sensor_enabled == 0U) {
        uint8_t was_full = confirmed_full;

        full_sensor_clear_state(now_ms, current_raw);
        enabled_last = 0U;
        if (was_full != 0U) {
            network_send_full_sensor_state(0U, current_raw, 0U);
        }
        return;
    }

    if (enabled_last == 0U) {
        full_sensor_clear_state(now_ms, current_raw);
        enabled_last = 1U;
        return;
    }

    raw_active = current_raw;
    if ((raw_active != 0U) && (raw_active_last == 0U)) {
        raw_active_start_ms = now_ms;
    }

    if (confirmed_full == 0U) {
        release_pending = 0U;
        if (raw_active == 0U) {
            raw_active_start_ms = now_ms;
        } else if ((uint32_t)(now_ms - raw_active_start_ms) >= config->full_detect_hold_ms) {
            confirmed_full = 1U;
            network_send_full_sensor_state(1U, 1U,
                                           (uint32_t)(now_ms - raw_active_start_ms));
        }
    } else if (raw_active != 0U) {
        release_pending = 0U;
    } else if (release_pending == 0U) {
        release_pending = 1U;
        release_start_ms = now_ms;
    } else if ((uint32_t)(now_ms - release_start_ms) >= config->full_release_hold_ms) {
        confirmed_full = 0U;
        release_pending = 0U;
        network_send_full_sensor_state(0U, 0U, 0U);
    }

    raw_active_last = raw_active;
#else
    (void)now_ms;
#endif
}

uint8_t full_sensor_is_enabled(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    return (runtime_config_get()->full_sensor_enabled != 0U) ? 1U : 0U;
#else
    return 0U;
#endif
}

uint8_t full_sensor_is_full(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    return confirmed_full;
#else
    return 0U;
#endif
}

uint8_t full_sensor_raw_active(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    return raw_active;
#else
    return 0U;
#endif
}

uint32_t full_sensor_active_ms(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    if ((runtime_config_get()->full_sensor_enabled == 0U) || (raw_active == 0U)) {
        return 0U;
    }
    return (uint32_t)(last_now_ms - raw_active_start_ms);
#else
    return 0U;
#endif
}

#ifndef RUNTIME_CONFIG_H
#define RUNTIME_CONFIG_H

#include "config/firmware_role.h"
#include <stdint.h>

#define CONFIG_DOOR_AUTH_WAIT_DEFAULT_MS      2000U
#define CONFIG_DOOR_OPEN_MAX_DEFAULT_MS       800U
#define CONFIG_DEVICE_HEARTBEAT_DEFAULT_MS    2000U
#define CONFIG_RFID_PENDING_BLINK_DEFAULT_MS  280U
#if FIRMWARE_ROLE_SUPPORT_O1
#define CONFIG_FULL_SENSOR_ENABLED_DEFAULT       1U
#define CONFIG_FULL_DETECT_HOLD_DEFAULT_MS    3500U
#define CONFIG_FULL_RELEASE_HOLD_DEFAULT_MS   1000U
#endif

#define CONFIG_DOOR_AUTH_WAIT_MIN_MS      500U
#define CONFIG_DOOR_AUTH_WAIT_MAX_MS      10000U
#define CONFIG_DOOR_OPEN_MAX_MIN_MS       100U
#define CONFIG_DOOR_OPEN_MAX_MAX_MS       5000U
#define CONFIG_DEVICE_HEARTBEAT_MIN_MS    500U
#define CONFIG_DEVICE_HEARTBEAT_MAX_MS    10000U
#define CONFIG_RFID_PENDING_BLINK_MIN_MS  100U
#define CONFIG_RFID_PENDING_BLINK_MAX_MS  2000U
#if FIRMWARE_ROLE_SUPPORT_O1
#define CONFIG_FULL_HOLD_MIN_MS  100U
#define CONFIG_FULL_HOLD_MAX_MS  60000U
#endif

typedef struct {
    uint32_t door_auth_wait_ms;
    uint32_t door_open_max_ms;
    uint32_t device_heartbeat_ms;
    uint32_t rfid_pending_blink_ms;
#if FIRMWARE_ROLE_SUPPORT_O1
    uint32_t full_sensor_enabled;
    uint32_t full_detect_hold_ms;
    uint32_t full_release_hold_ms;
#endif
} runtime_config_t;

void runtime_config_init(void);
const runtime_config_t *runtime_config_get(void);
uint8_t runtime_config_save(void);
uint8_t runtime_config_set_door_auth_wait(uint32_t value);
uint8_t runtime_config_set_door_open_max(uint32_t value);
uint8_t runtime_config_set_device_heartbeat(uint32_t value);
uint8_t runtime_config_set_rfid_pending_blink(uint32_t value);
#if FIRMWARE_ROLE_SUPPORT_O1
uint8_t runtime_config_set_full_sensor_enabled(uint32_t value);
uint8_t runtime_config_set_full_detect_hold(uint32_t value);
uint8_t runtime_config_set_full_release_hold(uint32_t value);
#endif
uint8_t runtime_config_apply(const runtime_config_t *config);

#endif

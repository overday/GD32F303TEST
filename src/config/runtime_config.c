#include "config/runtime_config.h"
#include "gd32f30x.h"

#define CONFIG_FLASH_PAGE_SIZE     0x800U
#define CONFIG_FLASH_STORAGE_ADDR  0x0807F800U
#define CONFIG_FLASH_MAGIC         0x43464731U
#if FIRMWARE_ROLE_SUPPORT_O1
#define CONFIG_FLASH_VERSION       2U
#else
#define CONFIG_FLASH_VERSION       1U
#endif

#if FIRMWARE_ROLE_SUPPORT_O1
typedef struct {
    uint32_t door_auth_wait_ms;
    uint32_t door_open_max_ms;
    uint32_t device_heartbeat_ms;
    uint32_t rfid_pending_blink_ms;
} runtime_config_v1_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    runtime_config_v1_t config;
    uint32_t checksum;
} runtime_config_storage_v1_t;
#endif

typedef struct {
    uint32_t magic;
    uint32_t version;
    runtime_config_t config;
    uint32_t checksum;
} runtime_config_storage_t;

static runtime_config_t current_config;

static void runtime_config_set_defaults(void)
{
    current_config.door_auth_wait_ms = CONFIG_DOOR_AUTH_WAIT_DEFAULT_MS;
    current_config.door_open_max_ms = CONFIG_DOOR_OPEN_MAX_DEFAULT_MS;
    current_config.device_heartbeat_ms = CONFIG_DEVICE_HEARTBEAT_DEFAULT_MS;
    current_config.rfid_pending_blink_ms = CONFIG_RFID_PENDING_BLINK_DEFAULT_MS;
#if FIRMWARE_ROLE_SUPPORT_O1
    current_config.full_sensor_enabled = CONFIG_FULL_SENSOR_ENABLED_DEFAULT;
    current_config.full_detect_hold_ms = CONFIG_FULL_DETECT_HOLD_DEFAULT_MS;
    current_config.full_release_hold_ms = CONFIG_FULL_RELEASE_HOLD_DEFAULT_MS;
#endif
}

static uint32_t runtime_config_checksum(const runtime_config_storage_t *storage)
{
    return storage->magic ^
           storage->version ^
           storage->config.door_auth_wait_ms ^
           storage->config.door_open_max_ms ^
           storage->config.device_heartbeat_ms ^
           storage->config.rfid_pending_blink_ms ^
#if FIRMWARE_ROLE_SUPPORT_O1
           storage->config.full_sensor_enabled ^
           storage->config.full_detect_hold_ms ^
           storage->config.full_release_hold_ms ^
#endif
           0xA5A5A5A5U;
}

#if FIRMWARE_ROLE_SUPPORT_O1
static uint32_t runtime_config_v1_checksum(const runtime_config_storage_v1_t *storage)
{
    return storage->magic ^
           storage->version ^
           storage->config.door_auth_wait_ms ^
           storage->config.door_open_max_ms ^
           storage->config.device_heartbeat_ms ^
           storage->config.rfid_pending_blink_ms ^
           0xA5A5A5A5U;
}
#endif

static uint8_t runtime_config_is_valid(const runtime_config_t *config)
{
    if ((config->door_auth_wait_ms < CONFIG_DOOR_AUTH_WAIT_MIN_MS) ||
        (config->door_auth_wait_ms > CONFIG_DOOR_AUTH_WAIT_MAX_MS)) {
        return 0U;
    }
    if ((config->door_open_max_ms < CONFIG_DOOR_OPEN_MAX_MIN_MS) ||
        (config->door_open_max_ms > CONFIG_DOOR_OPEN_MAX_MAX_MS)) {
        return 0U;
    }
    if ((config->device_heartbeat_ms < CONFIG_DEVICE_HEARTBEAT_MIN_MS) ||
        (config->device_heartbeat_ms > CONFIG_DEVICE_HEARTBEAT_MAX_MS)) {
        return 0U;
    }
    if ((config->rfid_pending_blink_ms < CONFIG_RFID_PENDING_BLINK_MIN_MS) ||
        (config->rfid_pending_blink_ms > CONFIG_RFID_PENDING_BLINK_MAX_MS)) {
        return 0U;
    }
#if FIRMWARE_ROLE_SUPPORT_O1
    if (config->full_sensor_enabled > 1U) {
        return 0U;
    }
    if ((config->full_detect_hold_ms < CONFIG_FULL_HOLD_MIN_MS) ||
        (config->full_detect_hold_ms > CONFIG_FULL_HOLD_MAX_MS)) {
        return 0U;
    }
    if ((config->full_release_hold_ms < CONFIG_FULL_HOLD_MIN_MS) ||
        (config->full_release_hold_ms > CONFIG_FULL_HOLD_MAX_MS)) {
        return 0U;
    }
#endif
    return 1U;
}

void runtime_config_init(void)
{
    const runtime_config_storage_t *storage = (const runtime_config_storage_t *)CONFIG_FLASH_STORAGE_ADDR;
#if FIRMWARE_ROLE_SUPPORT_O1
    const runtime_config_storage_v1_t *storage_v1 =
        (const runtime_config_storage_v1_t *)CONFIG_FLASH_STORAGE_ADDR;
#endif

    runtime_config_set_defaults();

    if ((storage->magic == CONFIG_FLASH_MAGIC) &&
        (storage->version == CONFIG_FLASH_VERSION) &&
        (storage->checksum == runtime_config_checksum(storage)) &&
        (runtime_config_is_valid(&storage->config) != 0U)) {
        current_config = storage->config;
#if FIRMWARE_ROLE_SUPPORT_O1
    } else if ((storage_v1->magic == CONFIG_FLASH_MAGIC) &&
               (storage_v1->version == 1U) &&
               (storage_v1->checksum == runtime_config_v1_checksum(storage_v1))) {
        current_config.door_auth_wait_ms = storage_v1->config.door_auth_wait_ms;
        current_config.door_open_max_ms = storage_v1->config.door_open_max_ms;
        current_config.device_heartbeat_ms = storage_v1->config.device_heartbeat_ms;
        current_config.rfid_pending_blink_ms = storage_v1->config.rfid_pending_blink_ms;
        if (runtime_config_is_valid(&current_config) == 0U) {
            runtime_config_set_defaults();
        }
#endif
    }
}

const runtime_config_t *runtime_config_get(void)
{
    return &current_config;
}

uint8_t runtime_config_save(void)
{
    runtime_config_storage_t storage;
    const uint32_t *src;
    const uint32_t *verify;
    uint32_t address;
    uint32_t i;
    uint32_t word_count;

    storage.magic = CONFIG_FLASH_MAGIC;
    storage.version = CONFIG_FLASH_VERSION;
    storage.config = current_config;
    storage.checksum = runtime_config_checksum(&storage);

    if (runtime_config_is_valid(&storage.config) == 0U) {
        return 0U;
    }

    fmc_unlock();
    fmc_flag_clear(FMC_FLAG_BANK0_PGERR | FMC_FLAG_BANK0_WPERR | FMC_FLAG_BANK0_END);
    if (fmc_page_erase(CONFIG_FLASH_STORAGE_ADDR) != FMC_READY) {
        fmc_lock();
        return 0U;
    }
    fmc_flag_clear(FMC_FLAG_BANK0_PGERR | FMC_FLAG_BANK0_WPERR | FMC_FLAG_BANK0_END);

    src = (const uint32_t *)&storage;
    address = CONFIG_FLASH_STORAGE_ADDR;
    word_count = (uint32_t)(sizeof(storage) / sizeof(uint32_t));
    for (i = 0U; i < word_count; i++) {
        if (fmc_word_program(address, src[i]) != FMC_READY) {
            fmc_lock();
            return 0U;
        }
        fmc_flag_clear(FMC_FLAG_BANK0_PGERR | FMC_FLAG_BANK0_WPERR | FMC_FLAG_BANK0_END);
        address += sizeof(uint32_t);
    }
    fmc_lock();

    verify = (const uint32_t *)CONFIG_FLASH_STORAGE_ADDR;
    for (i = 0U; i < word_count; i++) {
        if (verify[i] != src[i]) {
            return 0U;
        }
    }

    return 1U;
}

uint8_t runtime_config_set_door_auth_wait(uint32_t value)
{
    if ((value < CONFIG_DOOR_AUTH_WAIT_MIN_MS) || (value > CONFIG_DOOR_AUTH_WAIT_MAX_MS)) {
        return 0U;
    }
    current_config.door_auth_wait_ms = value;
    return 1U;
}

uint8_t runtime_config_set_door_open_max(uint32_t value)
{
    if ((value < CONFIG_DOOR_OPEN_MAX_MIN_MS) || (value > CONFIG_DOOR_OPEN_MAX_MAX_MS)) {
        return 0U;
    }
    current_config.door_open_max_ms = value;
    return 1U;
}

uint8_t runtime_config_set_device_heartbeat(uint32_t value)
{
    if ((value < CONFIG_DEVICE_HEARTBEAT_MIN_MS) || (value > CONFIG_DEVICE_HEARTBEAT_MAX_MS)) {
        return 0U;
    }
    current_config.device_heartbeat_ms = value;
    return 1U;
}

uint8_t runtime_config_set_rfid_pending_blink(uint32_t value)
{
    if ((value < CONFIG_RFID_PENDING_BLINK_MIN_MS) || (value > CONFIG_RFID_PENDING_BLINK_MAX_MS)) {
        return 0U;
    }
    current_config.rfid_pending_blink_ms = value;
    return 1U;
}

#if FIRMWARE_ROLE_SUPPORT_O1
uint8_t runtime_config_set_full_sensor_enabled(uint32_t value)
{
    if (value > 1U) {
        return 0U;
    }
    current_config.full_sensor_enabled = value;
    return 1U;
}

uint8_t runtime_config_set_full_detect_hold(uint32_t value)
{
    if ((value < CONFIG_FULL_HOLD_MIN_MS) || (value > CONFIG_FULL_HOLD_MAX_MS)) {
        return 0U;
    }
    current_config.full_detect_hold_ms = value;
    return 1U;
}

uint8_t runtime_config_set_full_release_hold(uint32_t value)
{
    if ((value < CONFIG_FULL_HOLD_MIN_MS) || (value > CONFIG_FULL_HOLD_MAX_MS)) {
        return 0U;
    }
    current_config.full_release_hold_ms = value;
    return 1U;
}
#endif

uint8_t runtime_config_apply(const runtime_config_t *config)
{
    if ((config == 0) || (runtime_config_is_valid(config) == 0U)) {
        return 0U;
    }
    current_config = *config;
    return 1U;
}

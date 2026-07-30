#include "chip/transit_store.h"
#include "config/app_config.h"
#include "config/firmware_role.h"
#include <string.h>

#if FIRMWARE_ROLE_SUPPORT_O1
static char transit_data[TRANSIT_STORE_MAX_COUNT][RFID_TEXT_MAX_LEN];
static uint8_t transit_data_count;
#endif

int8_t transit_store_find(const char *rfid)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    uint8_t i;

    for (i = 0U; i < transit_data_count; i++) {
        if (0 == strcmp(transit_data[i], rfid)) {
            return (int8_t)i;
        }
    }
#else
    (void)rfid;
#endif
    return -1;
}

uint8_t transit_store_add(const char *rfid)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    uint8_t i;

    if (transit_store_find(rfid) >= 0) {
        return 1U;
    }
    if (transit_data_count >= TRANSIT_STORE_MAX_COUNT) {
        return 0U;
    }

    for (i = 0U; (rfid[i] != '\0') && (i < (uint8_t)(RFID_TEXT_MAX_LEN - 1U)); i++) {
        transit_data[transit_data_count][i] = rfid[i];
    }
    transit_data[transit_data_count][i] = '\0';
    transit_data_count++;
    return 1U;
#else
    (void)rfid;
    return 0U;
#endif
}

uint8_t transit_store_remove(const char *rfid)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    int8_t index = transit_store_find(rfid);
    uint8_t i;

    if (index < 0) {
        return 0U;
    }
    for (i = (uint8_t)index; i < (uint8_t)(transit_data_count - 1U); i++) {
        strcpy(transit_data[i], transit_data[i + 1U]);
    }
    transit_data_count--;
    transit_data[transit_data_count][0] = '\0';
    return 1U;
#else
    (void)rfid;
    return 0U;
#endif
}

void transit_store_clear(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    transit_data_count = 0U;
    transit_data[0][0] = '\0';
#endif
}

uint8_t transit_store_count(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    return transit_data_count;
#else
    return 0U;
#endif
}

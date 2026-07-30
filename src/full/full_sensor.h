#ifndef FULL_SENSOR_H
#define FULL_SENSOR_H

#include <stdint.h>

/* O1 满位传感器：IN2 / PD12，所有时间均由主循环非阻塞累计。 */
void full_sensor_process(uint32_t now_ms);
uint8_t full_sensor_is_enabled(void);
uint8_t full_sensor_is_full(void);
uint8_t full_sensor_raw_active(void);
uint32_t full_sensor_active_ms(void);

#endif

#ifndef ABNORMAL_CONTROL_H
#define ABNORMAL_CONTROL_H

#include <stdint.h>

void abnormal_control_process(uint32_t now_ms);
uint32_t abnormal_control_normal_ms(void);

#endif

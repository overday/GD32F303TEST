#include "board/board_io.h"
#include "abnormal/abnormal_control.h"
#include "config/firmware_role.h"
#if FIRMWARE_ROLE_SUPPORT_O1
#include "door/door_control.h"
#include "full/full_sensor.h"
#endif
#if FIRMWARE_ROLE_SUPPORT_CHECK
#include "main_check.h"
#endif
#include "network/network.h"
#include "rfid/rfid.h"
#include "config/runtime_config.h"
#include "systick.h"
#include <stdint.h>

int main(void)
{
    uint8_t output_test_running = 0U;

    systick_config();
    runtime_config_init();
    board_io_run_led_init();
    board_io_input_init();
    board_io_output_init();
    rfid_uart_init();
    network_uart_init();
#if FIRMWARE_ROLE_SUPPORT_CHECK
    main_check_init();
#endif

    while (1) {
        uint32_t now_ms = systick_millis();

        board_io_run_led_process(now_ms);

        if (output_test_running) {
            output_test_running = board_io_output_self_test_process(now_ms);
        } else {
#if FIRMWARE_ROLE_SUPPORT_O1
            full_sensor_process(now_ms);
#endif
            board_io_output_process(now_ms);
#if FIRMWARE_ROLE_SUPPORT_CHECK
            main_check_process(now_ms);
#else
            abnormal_control_process(now_ms);
#endif
#if FIRMWARE_ROLE_SUPPORT_O1
            door_control_process(now_ms);
#endif
        }

        network_uart_poll(now_ms);
        rfid_uart_poll(now_ms);
        network_heartbeat_process(now_ms);
    }
}

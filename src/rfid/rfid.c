#include "rfid/rfid.h"
#include "config/app_config.h"
#include "config/firmware_role.h"
#include "chip/chip_store.h"
#include "chip/transit_store.h"
#if FIRMWARE_ROLE_SUPPORT_O1
#include "door/door_control.h"
#endif
#if FIRMWARE_ROLE_SUPPORT_CHECK
#include "main_check.h"
#endif
#include "gd32f30x.h"
#include "network/network.h"
#include "protocol/protocol.h"
#include "systick.h"
#include <string.h>

#define RFID_UART_BAUDRATE        9600U
#define RFID_PACKET_RAW_LEN       13U
#define RFID_PACKET_IDLE_MS       30U
#define RFID_RX_BUFFER_SIZE       64U
#if FIRMWARE_ROLE_SUPPORT_O1
#define RFID_WINDOW_MAX_MATCHES 2U
#define RFID_DOUBLE_GRACE_MS 200U
#define RFID_EMPTY_GRACE_MS  200U

typedef enum {
    RFID_MATCH_NORMAL = 0,
    RFID_MATCH_TRANSIT,
} rfid_match_type_t;
#endif

static uint8_t rfid_packet_data[RFID_PACKET_RAW_LEN];
static uint32_t rfid_packet_last_ms;
static uint8_t rfid_packet_len;
static volatile uint8_t rfid_rx_buffer[RFID_RX_BUFFER_SIZE];
static volatile uint8_t rfid_rx_head;
static volatile uint8_t rfid_rx_tail;
static volatile uint8_t rfid_rx_resync;
static volatile uint32_t rfid_rx_last_ms;
static volatile uint32_t rfid_rx_overrun_count;
static volatile uint32_t rfid_rx_frame_error_count;
static volatile uint32_t rfid_rx_noise_error_count;
static volatile uint32_t rfid_rx_buffer_overflow_count;
static volatile uint32_t rfid_rx_bad_frame_count;
#if FIRMWARE_ROLE_SUPPORT_O1
static char window_rfids[RFID_WINDOW_MAX_MATCHES][RFID_TEXT_MAX_LEN];
static rfid_match_type_t window_match_types[RFID_WINDOW_MAX_MATCHES];
static uint32_t double_grace_until_ms;
static uint32_t empty_grace_until_ms;
static uint8_t window_rfid_count;
static uint8_t detection_window_active;
static uint8_t double_grace_active;
static uint8_t empty_grace_active;
static uint8_t detection_window_packet_seen;
static uint8_t double_grace_transit_block;

static int8_t rfid_window_find(const char *rfid)
{
    uint8_t i;

    for (i = 0U; i < window_rfid_count; i++) {
        if (0 == strcmp(window_rfids[i], rfid)) {
            return (int8_t)i;
        }
    }

    return -1;
}

static uint8_t rfid_window_add(const char *rfid, rfid_match_type_t match_type)
{
    uint8_t i;

    if (rfid_window_find(rfid) >= 0) {
        return 0U;
    }

    if (window_rfid_count >= RFID_WINDOW_MAX_MATCHES) {
        return 1U;
    }

    for (i = 0U; (rfid[i] != '\0') && (i < (uint8_t)(RFID_TEXT_MAX_LEN - 1U)); i++) {
        window_rfids[window_rfid_count][i] = rfid[i];
    }
    window_rfids[window_rfid_count][i] = '\0';
    window_match_types[window_rfid_count] = match_type;
    window_rfid_count++;

    return 1U;
}

static void rfid_window_clear(void)
{
    window_rfid_count = 0U;
    window_rfids[0][0] = '\0';
    double_grace_transit_block = 0U;
}

static uint8_t rfid_window_has_outbound_transit(void)
{
    uint8_t i;

    if (door_control_mode() != DOOR_MODE_OUTBOUND) {
        return 0U;
    }
    for (i = 0U; i < window_rfid_count; i++) {
        if (window_match_types[i] == RFID_MATCH_TRANSIT) {
            return 1U;
        }
    }
    return 0U;
}

static void rfid_settle_single(const char *rfid, rfid_match_type_t match_type,
                               const char *normal_ack, uint32_t now_ms)
{
    if (match_type == RFID_MATCH_TRANSIT) {
        if (door_control_mode() == DOOR_MODE_OUTBOUND) {
            door_control_allow(rfid, now_ms);
            network_send_transit_ack(rfid, normal_ack);
        } else {
            door_control_deny(now_ms);
            network_send_transit_ack(rfid, "pass");
        }
        return;
    }

    door_control_allow(rfid, now_ms);
    network_send_ack(rfid, normal_ack);
}

static void rfid_empty_grace_finish(uint32_t now_ms)
{
    empty_grace_active = 0U;
    door_control_deny(now_ms);
    network_send_ack("", "error");
    rfid_window_clear();
}
#endif

void rfid_detection_window_start(uint32_t now_ms)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    if (empty_grace_active != 0U) {
        rfid_empty_grace_finish(now_ms);
    }
    detection_window_active = 1U;
    double_grace_active = 0U;
    empty_grace_active = 0U;
    detection_window_packet_seen = 0U;
    rfid_window_clear();
#else
    (void)now_ms;
#endif
}

void rfid_detection_window_end(uint32_t now_ms, uint8_t duration_double)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    uint8_t is_double = ((duration_double != 0U) || (window_rfid_count >= 2U)) ? 1U : 0U;
    uint8_t i;

    detection_window_active = 0U;

    if (is_double != 0U) {
        empty_grace_active = 0U;
        if (rfid_window_has_outbound_transit() != 0U) {
            for (i = 0U; i < window_rfid_count; i++) {
                if (window_match_types[i] == RFID_MATCH_TRANSIT) {
                    door_control_allow(window_rfids[i], now_ms);
                    break;
                }
            }
            double_grace_transit_block = 1U;
        } else {
            door_control_deny(now_ms);
        }
        for (i = 0U; i < window_rfid_count; i++) {
            if (window_match_types[i] == RFID_MATCH_TRANSIT) {
                network_send_transit_ack(window_rfids[i],
                        (door_control_mode() == DOOR_MODE_OUTBOUND) ? "double" : "pass");
            } else {
                network_send_ack(window_rfids[i], "double");
            }
        }
        double_grace_active = 1U;
        double_grace_until_ms = now_ms + RFID_DOUBLE_GRACE_MS;
    } else if (detection_window_packet_seen == 0U) {
        empty_grace_active = 1U;
        empty_grace_until_ms = now_ms + RFID_EMPTY_GRACE_MS;
    } else if (window_rfid_count == 1U) {
        rfid_settle_single(window_rfids[0], window_match_types[0], "ok", now_ms);
        rfid_window_clear();
    }
#else
    (void)now_ms;
    (void)duration_double;
#endif
}

void rfid_uart_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_USART0);

    gpio_init(GPIOA, GPIO_MODE_IN_FLOATING, GPIO_OSPEED_50MHZ, GPIO_PIN_10);

    usart_deinit(USART0);
    usart_baudrate_set(USART0, RFID_UART_BAUDRATE);
    usart_word_length_set(USART0, USART_WL_8BIT);
    usart_stop_bit_set(USART0, USART_STB_1BIT);
    usart_parity_config(USART0, USART_PM_NONE);
    usart_hardware_flow_rts_config(USART0, USART_RTS_DISABLE);
    usart_hardware_flow_cts_config(USART0, USART_CTS_DISABLE);
    usart_transmit_config(USART0, USART_TRANSMIT_DISABLE);
    usart_receive_config(USART0, USART_RECEIVE_ENABLE);
    usart_enable(USART0);

    rfid_rx_head = 0U;
    rfid_rx_tail = 0U;
    rfid_rx_resync = 0U;
    rfid_rx_last_ms = 0U;
    nvic_irq_enable(USART0_IRQn, 1U, 0U);
    usart_interrupt_enable(USART0, USART_INT_ERR);
    usart_interrupt_enable(USART0, USART_INT_RBNE);
}

static void rfid_packet_feed(uint8_t data, uint32_t now_ms)
{
    if ((rfid_packet_len == 0U) && (data == 0x20U)) {
        return;
    }

    if (rfid_packet_len < RFID_PACKET_RAW_LEN) {
        rfid_packet_data[rfid_packet_len] = data;
        rfid_packet_len++;
    }
    rfid_packet_last_ms = now_ms;
}

/*
 * 读卡器没有 STX/ETX 文本帧，收满 13 个有效原始字节立即处理。
 * 30ms 空闲只用于丢弃不完整帧，串口错误后也需要等待该静默期重新同步。
 * O1：IN5 窗口内延迟结算；普通名单中的单卡始终交给门控。
 * O2：不检查 IN5 单卡/双卡，匹配成功立即回 ok 并删除对应 RFID。
 */
static void rfid_packet_process(uint32_t now_ms)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    if ((double_grace_active != 0U) &&
        ((int32_t)(now_ms - double_grace_until_ms) >= 0)) {
        double_grace_active = 0U;
        rfid_window_clear();
    }
    if ((empty_grace_active != 0U) &&
        ((int32_t)(now_ms - empty_grace_until_ms) >= 0) &&
        (rfid_packet_len == 0U)) {
        rfid_empty_grace_finish(now_ms);
    }
#endif

    if (rfid_packet_len == RFID_PACKET_RAW_LEN) {
        char scanned_rfid[RFID_TEXT_MAX_LEN];
#if !FIRMWARE_ROLE_SUPPORT_CHECK
        int8_t matched_index;
#endif

        protocol_bytes_to_hex_text(rfid_packet_data, rfid_packet_len, scanned_rfid, RFID_TEXT_MAX_LEN);
#if FIRMWARE_ROLE_SUPPORT_CHECK
        main_check_on_rfid(scanned_rfid, now_ms);
#else
        matched_index = chip_store_find(scanned_rfid);
#if FIRMWARE_ROLE_SUPPORT_O1
        int8_t transit_index = transit_store_find(scanned_rfid);
        rfid_match_type_t match_type = RFID_MATCH_NORMAL;

        if (detection_window_active != 0U) {
            detection_window_packet_seen = 1U;
        }
        if ((matched_index >= 0) || (transit_index >= 0)) {
            if (matched_index < 0) {
                match_type = RFID_MATCH_TRANSIT;
            }
            if (detection_window_active != 0U) {
                (void)rfid_window_add(scanned_rfid, match_type);
            } else if (double_grace_active != 0U) {
                if (rfid_window_add(scanned_rfid, match_type) != 0U) {
                    if ((match_type == RFID_MATCH_TRANSIT) &&
                        (door_control_mode() == DOOR_MODE_OUTBOUND)) {
                        double_grace_transit_block = 1U;
                        door_control_allow(scanned_rfid, now_ms);
                        network_send_transit_ack(scanned_rfid, "double");
                    } else if (match_type == RFID_MATCH_TRANSIT) {
                        door_control_deny(now_ms);
                        network_send_transit_ack(scanned_rfid, "pass");
                    } else {
                        if (double_grace_transit_block == 0U) {
                            door_control_deny(now_ms);
                        }
                        network_send_ack(scanned_rfid, "double");
                    }
                }
            } else if (empty_grace_active != 0U) {
                empty_grace_active = 0U;
                rfid_settle_single(scanned_rfid, match_type, "ok", now_ms);
                rfid_window_clear();
            } else {
                rfid_settle_single(scanned_rfid, match_type, "ok", now_ms);
            }
        } else {
            if (empty_grace_active != 0U) {
                empty_grace_active = 0U;
                rfid_window_clear();
            }
            door_control_deny(now_ms);
            network_send_ack(scanned_rfid, "error");
        }
#else
        if (matched_index >= 0) {
            chip_store_remove_at((uint8_t)matched_index);
            network_send_ack(scanned_rfid, "ok");
        } else {
            network_send_ack(scanned_rfid, "error");
        }
#endif
#endif
        rfid_packet_len = 0U;
    }
}

void rfid_uart_irq_handler(void)
{
    uint8_t has_overrun = (RESET != usart_flag_get(USART0, USART_FLAG_ORERR)) ? 1U : 0U;
    uint8_t has_frame_error = (RESET != usart_flag_get(USART0, USART_FLAG_FERR)) ? 1U : 0U;
    uint8_t has_noise_error = (RESET != usart_flag_get(USART0, USART_FLAG_NERR)) ? 1U : 0U;
    uint8_t has_error = ((has_overrun != 0U) || (has_frame_error != 0U) ||
                         (has_noise_error != 0U)) ? 1U : 0U;
    uint8_t has_data = (RESET != usart_flag_get(USART0, USART_FLAG_RBNE)) ? 1U : 0U;
    uint8_t data;

    if ((has_data == 0U) && (has_error == 0U)) {
        return;
    }

    data = (uint8_t)usart_data_receive(USART0);
    rfid_rx_last_ms = systick_millis();

    if (has_overrun != 0U) {
        rfid_rx_overrun_count++;
    }
    if (has_frame_error != 0U) {
        rfid_rx_frame_error_count++;
    }
    if (has_noise_error != 0U) {
        rfid_rx_noise_error_count++;
    }
    if (has_error != 0U) {
        rfid_rx_head = 0U;
        rfid_rx_tail = 0U;
        rfid_rx_resync = 1U;
        return;
    }

    if (rfid_rx_resync != 0U) {
        return;
    }

    {
        uint8_t next_head = (uint8_t)((rfid_rx_head + 1U) % RFID_RX_BUFFER_SIZE);

        if (next_head == rfid_rx_tail) {
            rfid_rx_buffer_overflow_count++;
            rfid_rx_head = 0U;
            rfid_rx_tail = 0U;
            rfid_rx_resync = 1U;
            return;
        }
        rfid_rx_buffer[rfid_rx_head] = data;
        rfid_rx_head = next_head;
    }
}

uint32_t rfid_uart_error_count(void)
{
    return rfid_rx_overrun_count + rfid_rx_frame_error_count +
           rfid_rx_noise_error_count + rfid_rx_buffer_overflow_count +
           rfid_rx_bad_frame_count;
}

void rfid_uart_poll(uint32_t now_ms)
{
    if (rfid_rx_resync != 0U) {
        rfid_packet_len = 0U;
        if ((now_ms - rfid_rx_last_ms) >= RFID_PACKET_IDLE_MS) {
            rfid_rx_head = 0U;
            rfid_rx_tail = 0U;
            rfid_rx_resync = 0U;
        }
#if FIRMWARE_ROLE_SUPPORT_O1
        rfid_packet_process(now_ms);
#endif
        return;
    }

    while (rfid_rx_tail != rfid_rx_head) {
        uint8_t data = rfid_rx_buffer[rfid_rx_tail];

        rfid_rx_tail = (uint8_t)((rfid_rx_tail + 1U) % RFID_RX_BUFFER_SIZE);
        rfid_packet_feed(data, now_ms);
        if (rfid_packet_len == RFID_PACKET_RAW_LEN) {
            rfid_packet_process(now_ms);
        }
    }

    if ((rfid_packet_len > 0U) && ((now_ms - rfid_packet_last_ms) >= RFID_PACKET_IDLE_MS)) {
        rfid_rx_bad_frame_count++;
        rfid_packet_len = 0U;
    }
    rfid_packet_process(now_ms);
}

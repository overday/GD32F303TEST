#include "network/network.h"
#include "abnormal/abnormal_control.h"
#include "config/app_config.h"
#include "config/firmware_role.h"
#include "config/runtime_config.h"
#include "board/board_io.h"
#include "chip/chip_store.h"
#include "chip/transit_store.h"
#if FIRMWARE_ROLE_SUPPORT_O1
#include "door/door_control.h"
#include "full/full_sensor.h"
#endif
#if FIRMWARE_ROLE_SUPPORT_CHECK
#include "main_check.h"
#endif
#include "gd32f30x.h"
#include "protocol/protocol.h"
#include "rfid/rfid.h"

#define NETWORK_UART_BAUDRATE      115200U
#define NETWORK_TX_MAX_LEN         320U
#define NETWORK_TX_BUFFER_SIZE     512U
#define NETWORK_RX_MAX_LEN         224U
#define NETWORK_RX_BUFFER_SIZE     256U
#define NETWORK_PACKET_IDLE_MS     50U
#define NETWORK_UART_CHANNEL_COUNT 1U

typedef struct {
    uint32_t usart;
    rcu_periph_enum usart_clock;
    uint32_t tx_gpio;
    rcu_periph_enum tx_gpio_clock;
    uint32_t tx_pin;
    uint32_t rx_gpio;
    rcu_periph_enum rx_gpio_clock;
    uint32_t rx_pin;
} network_uart_channel_t;

static char network_rx_buffer[NETWORK_UART_CHANNEL_COUNT][NETWORK_RX_MAX_LEN];
static uint8_t network_rx_len[NETWORK_UART_CHANNEL_COUNT];
static uint32_t network_rx_last_ms[NETWORK_UART_CHANNEL_COUNT];
static uint32_t network_heartbeat_last_ms;
static volatile uint8_t network_rx_buffer_ring[NETWORK_UART_CHANNEL_COUNT][NETWORK_RX_BUFFER_SIZE];
static volatile uint16_t network_rx_head[NETWORK_UART_CHANNEL_COUNT];
static volatile uint16_t network_rx_tail[NETWORK_UART_CHANNEL_COUNT];
static volatile uint8_t network_rx_drop_until_start[NETWORK_UART_CHANNEL_COUNT];
static volatile uint8_t network_rx_reset_requested[NETWORK_UART_CHANNEL_COUNT];
static volatile uint32_t network_rx_overrun_count;
static volatile uint32_t network_rx_frame_error_count;
static volatile uint32_t network_rx_noise_error_count;
static volatile uint32_t network_rx_buffer_overflow_count;
static volatile uint8_t network_tx_buffer[NETWORK_UART_CHANNEL_COUNT][NETWORK_TX_BUFFER_SIZE];
static volatile uint16_t network_tx_head[NETWORK_UART_CHANNEL_COUNT];
static volatile uint16_t network_tx_tail[NETWORK_UART_CHANNEL_COUNT];

static const network_uart_channel_t network_uart_channels[] = {
    {USART1, RCU_USART1, GPIOA, RCU_GPIOA, GPIO_PIN_2,  GPIOA, RCU_GPIOA, GPIO_PIN_3},
};

void network_uart_init(void)
{
    uint32_t i;

    for (i = 0U; i < NETWORK_UART_CHANNEL_COUNT; i++) {
        const network_uart_channel_t *channel = &network_uart_channels[i];

        rcu_periph_clock_enable(channel->tx_gpio_clock);
        rcu_periph_clock_enable(channel->rx_gpio_clock);
        rcu_periph_clock_enable(channel->usart_clock);

        gpio_init(channel->tx_gpio, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, channel->tx_pin);
        gpio_init(channel->rx_gpio, GPIO_MODE_IN_FLOATING, GPIO_OSPEED_50MHZ, channel->rx_pin);

        usart_deinit(channel->usart);
        usart_baudrate_set(channel->usart, NETWORK_UART_BAUDRATE);
        usart_word_length_set(channel->usart, USART_WL_8BIT);
        usart_stop_bit_set(channel->usart, USART_STB_1BIT);
        usart_parity_config(channel->usart, USART_PM_NONE);
        usart_hardware_flow_rts_config(channel->usart, USART_RTS_DISABLE);
        usart_hardware_flow_cts_config(channel->usart, USART_CTS_DISABLE);
        usart_transmit_config(channel->usart, USART_TRANSMIT_ENABLE);
        usart_receive_config(channel->usart, USART_RECEIVE_ENABLE);
        usart_enable(channel->usart);
        network_rx_head[i] = 0U;
        network_rx_tail[i] = 0U;
        network_rx_drop_until_start[i] = 0U;
        network_rx_reset_requested[i] = 0U;
        network_tx_head[i] = 0U;
        network_tx_tail[i] = 0U;
    }
    nvic_irq_enable(USART1_IRQn, 2U, 0U);
    usart_interrupt_enable(USART1, USART_INT_ERR);
    usart_interrupt_enable(USART1, USART_INT_RBNE);
}

void network_uart_irq_handler(void)
{
    uint8_t channel_index = 0U;
    uint32_t usart = network_uart_channels[channel_index].usart;
    uint8_t has_overrun = (RESET != usart_flag_get(usart, USART_FLAG_ORERR)) ? 1U : 0U;
    uint8_t has_frame_error = (RESET != usart_flag_get(usart, USART_FLAG_FERR)) ? 1U : 0U;
    uint8_t has_noise_error = (RESET != usart_flag_get(usart, USART_FLAG_NERR)) ? 1U : 0U;
    uint8_t has_error = ((has_overrun != 0U) || (has_frame_error != 0U) ||
                         (has_noise_error != 0U)) ? 1U : 0U;
    uint8_t has_data = (RESET != usart_flag_get(usart, USART_FLAG_RBNE)) ? 1U : 0U;

    if ((has_data != 0U) || (has_error != 0U)) {
        uint8_t data = (uint8_t)usart_data_receive(usart);

        if (has_overrun != 0U) {
            network_rx_overrun_count++;
        }
        if (has_frame_error != 0U) {
            network_rx_frame_error_count++;
        }
        if (has_noise_error != 0U) {
            network_rx_noise_error_count++;
        }
        if (has_error != 0U) {
            network_rx_drop_until_start[channel_index] = 1U;
            network_rx_reset_requested[channel_index] = 1U;
        } else if (network_rx_reset_requested[channel_index] == 0U) {
            uint16_t next_head;

            if (network_rx_drop_until_start[channel_index] != 0U) {
                if (data != (uint8_t)'{') {
                    data = 0U;
                } else {
                    network_rx_drop_until_start[channel_index] = 0U;
                }
            }
            if ((network_rx_drop_until_start[channel_index] == 0U) && (data != 0U)) {
                next_head = (uint16_t)((network_rx_head[channel_index] + 1U) % NETWORK_RX_BUFFER_SIZE);
                if (next_head == network_rx_tail[channel_index]) {
                    network_rx_buffer_overflow_count++;
                    network_rx_drop_until_start[channel_index] = 1U;
                    network_rx_reset_requested[channel_index] = 1U;
                } else {
                    network_rx_buffer_ring[channel_index][network_rx_head[channel_index]] = data;
                    network_rx_head[channel_index] = next_head;
                }
            }
        }
    }

    if (RESET != usart_interrupt_flag_get(usart, USART_INT_FLAG_TBE)) {
        if (network_tx_tail[channel_index] == network_tx_head[channel_index]) {
            usart_interrupt_disable(usart, USART_INT_TBE);
        } else {
            usart_data_transmit(usart, network_tx_buffer[channel_index][network_tx_tail[channel_index]]);
            network_tx_tail[channel_index] =
                (uint16_t)((network_tx_tail[channel_index] + 1U) % NETWORK_TX_BUFFER_SIZE);
        }
    }
}

static void network_send_bytes(const uint8_t *data, uint16_t length)
{
    uint32_t i;
    uint32_t channel_index;

    for (channel_index = 0U; channel_index < NETWORK_UART_CHANNEL_COUNT; channel_index++) {
        for (i = 0U; i < length; i++) {
            uint16_t next_head =
                (uint16_t)((network_tx_head[channel_index] + 1U) % NETWORK_TX_BUFFER_SIZE);

            while (next_head == network_tx_tail[channel_index]) {
            }
            network_tx_buffer[channel_index][network_tx_head[channel_index]] = data[i];
            network_tx_head[channel_index] = next_head;
        }
        usart_interrupt_enable(network_uart_channels[channel_index].usart, USART_INT_TBE);
    }
}

static void network_wait_tx_complete(void)
{
    uint32_t channel_index;

    for (channel_index = 0U; channel_index < NETWORK_UART_CHANNEL_COUNT; channel_index++) {
        while (network_tx_tail[channel_index] != network_tx_head[channel_index]) {
        }
        while (RESET == usart_flag_get(network_uart_channels[channel_index].usart, USART_FLAG_TC)) {
        }
    }
}

static void network_tx_append_text(uint8_t *tx, uint16_t *tx_len, const char *text)
{
    while ((*text != '\0') && (*tx_len < NETWORK_TX_MAX_LEN)) {
        tx[*tx_len] = (uint8_t)(*text++);
        (*tx_len)++;
    }
}

static void network_tx_append_u8(uint8_t *tx, uint16_t *tx_len, uint8_t value)
{
    char digits[3];
    uint8_t digit_count = 0U;

    if (value >= 100U) {
        digits[digit_count++] = (char)('0' + (value / 100U));
        value = (uint8_t)(value % 100U);
        digits[digit_count++] = (char)('0' + (value / 10U));
        digits[digit_count++] = (char)('0' + (value % 10U));
    } else if (value >= 10U) {
        digits[digit_count++] = (char)('0' + (value / 10U));
        digits[digit_count++] = (char)('0' + (value % 10U));
    } else {
        digits[digit_count++] = (char)('0' + value);
    }

    for (value = 0U; (value < digit_count) && (*tx_len < NETWORK_TX_MAX_LEN); value++) {
        tx[*tx_len] = (uint8_t)digits[value];
        (*tx_len)++;
    }
}

static void network_tx_append_u32(uint8_t *tx, uint16_t *tx_len, uint32_t value)
{
    char digits[10];
    uint8_t digit_count = 0U;

    if (value == 0U) {
        network_tx_append_text(tx, tx_len, "0");
        return;
    }

    while ((value > 0U) && (digit_count < sizeof(digits))) {
        digits[digit_count++] = (char)('0' + (value % 10U));
        value /= 10U;
    }

    while ((digit_count > 0U) && (*tx_len < NETWORK_TX_MAX_LEN)) {
        digit_count--;
        tx[*tx_len] = (uint8_t)digits[digit_count];
        (*tx_len)++;
    }
}

#if FIRMWARE_ROLE_SUPPORT_O1
static uint8_t network_text_equals_ignore_case(const char *left, const char *right)
{
    while ((*left != '\0') && (*right != '\0')) {
        char l = *left++;
        char r = *right++;

        if ((l >= 'A') && (l <= 'Z')) {
            l = (char)(l + ('a' - 'A'));
        }
        if ((r >= 'A') && (r <= 'Z')) {
            r = (char)(r + ('a' - 'A'));
        }
        if (l != r) {
            return 0U;
        }
    }

    return ((*left == '\0') && (*right == '\0')) ? 1U : 0U;
}
#endif

void network_send_ack(const char *rfid, const char *ack)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];
    const char *part;
    static const char prefix[] = "{\"rfid\":\"";
    static const char middle[] = "\",\"ack\":\"";
    static const char suffix[] = "\"}\r\n";

    part = prefix;
    while ((*part != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*part++);
    }
    while ((*rfid != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*rfid++);
    }
    part = middle;
    while ((*part != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*part++);
    }
    while ((*ack != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*ack++);
    }
    part = suffix;
    while ((*part != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*part++);
    }

    network_send_bytes(tx, tx_len);
}

void network_send_transit_ack(const char *rfid, const char *ack)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"rfid_transit\",\"rfid\":\"");
    network_tx_append_text(tx, &tx_len, rfid);
    network_tx_append_text(tx, &tx_len, "\",\"ack\":\"");
    network_tx_append_text(tx, &tx_len, ack);
    network_tx_append_text(tx, &tx_len, "\"}\r\n");
    network_send_bytes(tx, tx_len);
}

void network_send_main_check_event(uint32_t event_id, const char *result,
                                   const char *rfid1, const char *rfid2,
                                   uint8_t rfid_count,
                                   uint32_t sensor_duration_ms)
{
#if FIRMWARE_ROLE_SUPPORT_CHECK
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len,
                           "{\"type\":\"main_check_event\",\"firmware_role\":\"check\",\"event_id\":");
    network_tx_append_u32(tx, &tx_len, event_id);
    network_tx_append_text(tx, &tx_len, ",\"result\":\"");
    network_tx_append_text(tx, &tx_len, result);
    network_tx_append_text(tx, &tx_len, "\",\"rfids\":[");
    if ((rfid_count > 0U) && (rfid1 != 0) && (rfid1[0] != '\0')) {
        network_tx_append_text(tx, &tx_len, "\"");
        network_tx_append_text(tx, &tx_len, rfid1);
        network_tx_append_text(tx, &tx_len, "\"");
    }
    if ((rfid_count > 1U) && (rfid2 != 0) && (rfid2[0] != '\0')) {
        network_tx_append_text(tx, &tx_len, ",\"");
        network_tx_append_text(tx, &tx_len, rfid2);
        network_tx_append_text(tx, &tx_len, "\"");
    }
    network_tx_append_text(tx, &tx_len, "],\"sensor_duration_ms\":");
    network_tx_append_u32(tx, &tx_len, sensor_duration_ms);
    network_tx_append_text(tx, &tx_len, "}\r\n");
    network_send_bytes(tx, tx_len);
#else
    (void)event_id;
    (void)result;
    (void)rfid1;
    (void)rfid2;
    (void)rfid_count;
    (void)sensor_duration_ms;
#endif
}

void network_send_full_sensor_state(uint8_t active, uint8_t raw, uint32_t active_ms)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len,
                           "{\"type\":\"full_sensor\",\"firmware_role\":\"o1\",\"active\":");
    network_tx_append_u8(tx, &tx_len, active);
    network_tx_append_text(tx, &tx_len, ",\"raw\":");
    network_tx_append_u8(tx, &tx_len, raw);
    network_tx_append_text(tx, &tx_len, ",\"active_ms\":");
    network_tx_append_u32(tx, &tx_len, active_ms);
    network_tx_append_text(tx, &tx_len, "}\r\n");
    network_send_bytes(tx, tx_len);
#else
    (void)active;
    (void)raw;
    (void)active_ms;
#endif
}

static void network_send_rx_debug(uint8_t channel_index, const char *rx)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];
    const char *part;
    static const char prefix[] = "{\"ch\":\"";
    static const char middle_ch[] = "\",\"rx\":\"";
    static const char middle[] = "\",\"ack\":\"bad\"}\r\n";

    part = prefix;
    while ((*part != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*part++);
    }
    tx[tx_len++] = (uint8_t)('1' + channel_index);
    part = middle_ch;
    while ((*part != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*part++);
    }
    while ((*rx != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        char value = *rx++;

        if ((value >= 0x20) && (value <= 0x7E) && (value != '"') && (value != '\\')) {
            tx[tx_len++] = (uint8_t)value;
        } else if (tx_len < (NETWORK_TX_MAX_LEN - 2U)) {
            tx[tx_len++] = '?';
        }
    }
    part = middle;
    while ((*part != '\0') && (tx_len < NETWORK_TX_MAX_LEN)) {
        tx[tx_len++] = (uint8_t)(*part++);
    }

    network_send_bytes(tx, tx_len);
}

static void network_tx_append_io_array(uint8_t *tx, uint16_t *tx_len, uint8_t count, uint8_t is_input)
{
    uint8_t i;

    network_tx_append_text(tx, tx_len, "[");
    for (i = 0U; i < count; i++) {
        if (i > 0U) {
            network_tx_append_text(tx, tx_len, ",");
        }
        network_tx_append_u8(tx, tx_len, is_input ? board_io_input_is_active(i) : board_io_output_is_active(i));
    }
    network_tx_append_text(tx, tx_len, "]");
}

static void network_send_device_heartbeat(void)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"dev_hb\",\"firmware_role\":\"");
    network_tx_append_text(tx, &tx_len, FIRMWARE_ROLE_TEXT);
#if FIRMWARE_ROLE_SUPPORT_O1 || FIRMWARE_ROLE_SUPPORT_O2
    network_tx_append_text(tx, &tx_len, "\",\"rfid_count\":");
    network_tx_append_u8(tx, &tx_len, chip_store_count());
#else
    network_tx_append_text(tx, &tx_len, "\"");
#endif
#if FIRMWARE_ROLE_SUPPORT_O1
    network_tx_append_text(tx, &tx_len, ",\"transit_count\":");
    network_tx_append_u8(tx, &tx_len, transit_store_count());
    network_tx_append_text(tx, &tx_len, ",\"door_mode\":\"");
    network_tx_append_text(tx, &tx_len, door_control_mode_text());
    network_tx_append_text(tx, &tx_len, "\"");
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_enabled\":");
    network_tx_append_u8(tx, &tx_len, full_sensor_is_enabled());
    network_tx_append_text(tx, &tx_len, ",\"full_sensor\":");
    network_tx_append_u8(tx, &tx_len, full_sensor_is_full());
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_raw\":");
    network_tx_append_u8(tx, &tx_len, full_sensor_raw_active());
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_active_ms\":");
    network_tx_append_u32(tx, &tx_len, full_sensor_active_ms());
#endif
#if FIRMWARE_ROLE_SUPPORT_CHECK
    network_tx_append_text(tx, &tx_len, ",\"pending_event_count\":");
    network_tx_append_u8(tx, &tx_len, main_check_pending_event_count());
    network_tx_append_text(tx, &tx_len, ",\"dropped_event_count\":");
    network_tx_append_u32(tx, &tx_len, main_check_dropped_event_count());
    network_tx_append_text(tx, &tx_len, ",\"passage_count\":");
    network_tx_append_u32(tx, &tx_len, main_check_passage_count());
    network_tx_append_text(tx, &tx_len, ",\"double_count\":");
    network_tx_append_u32(tx, &tx_len, main_check_double_count());
    network_tx_append_text(tx, &tx_len, ",\"no_rfid_count\":");
    network_tx_append_u32(tx, &tx_len, main_check_no_rfid_count());
    network_tx_append_text(tx, &tx_len, ",\"rfid_without_sensor_count\":");
    network_tx_append_u32(tx, &tx_len, main_check_rfid_without_sensor_count());
    network_tx_append_text(tx, &tx_len, ",\"sensor_fault\":");
    network_tx_append_u8(tx, &tx_len, main_check_sensor_fault());
    network_tx_append_text(tx, &tx_len, ",\"reader_fault\":");
    network_tx_append_u8(tx, &tx_len, main_check_reader_fault());
#endif
    network_tx_append_text(tx, &tx_len, ",\"in5_normal_ms\":");
#if FIRMWARE_ROLE_SUPPORT_CHECK
    network_tx_append_u32(tx, &tx_len, main_check_normal_ms());
#else
    network_tx_append_u32(tx, &tx_len, abnormal_control_normal_ms());
#endif
    network_tx_append_text(tx, &tx_len, ",\"rfid_rx_errors\":");
    network_tx_append_u32(tx, &tx_len, rfid_uart_error_count());
    network_tx_append_text(tx, &tx_len, ",\"network_rx_errors\":");
    network_tx_append_u32(tx, &tx_len, network_uart_error_count());
    network_tx_append_text(tx, &tx_len, "}\r\n");

    network_send_bytes(tx, tx_len);
}

static void network_send_pong(void)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"pong\",\"firmware_role\":\"");
    network_tx_append_text(tx, &tx_len, FIRMWARE_ROLE_TEXT);
#if FIRMWARE_ROLE_SUPPORT_O1 || FIRMWARE_ROLE_SUPPORT_O2
    network_tx_append_text(tx, &tx_len, "\",\"rfid_count\":");
    network_tx_append_u8(tx, &tx_len, chip_store_count());
#else
    network_tx_append_text(tx, &tx_len, "\",\"pending_event_count\":");
    network_tx_append_u8(tx, &tx_len, main_check_pending_event_count());
#endif
#if FIRMWARE_ROLE_SUPPORT_O1
    network_tx_append_text(tx, &tx_len, ",\"transit_count\":");
    network_tx_append_u8(tx, &tx_len, transit_store_count());
    network_tx_append_text(tx, &tx_len, ",\"door_mode\":\"");
    network_tx_append_text(tx, &tx_len, door_control_mode_text());
    network_tx_append_text(tx, &tx_len, "\"");
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_enabled\":");
    network_tx_append_u8(tx, &tx_len, full_sensor_is_enabled());
    network_tx_append_text(tx, &tx_len, ",\"full_sensor\":");
    network_tx_append_u8(tx, &tx_len, full_sensor_is_full());
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_raw\":");
    network_tx_append_u8(tx, &tx_len, full_sensor_raw_active());
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_active_ms\":");
    network_tx_append_u32(tx, &tx_len, full_sensor_active_ms());
#endif
    network_tx_append_text(tx, &tx_len, ",\"inputs\":");
    network_tx_append_io_array(tx, &tx_len, BOARD_IO_INPUT_CHANNEL_COUNT, 1U);
    network_tx_append_text(tx, &tx_len, ",\"outputs\":");
    network_tx_append_io_array(tx, &tx_len, BOARD_IO_OUTPUT_CHANNEL_COUNT, 0U);
    network_tx_append_text(tx, &tx_len, "}\r\n");

    network_send_bytes(tx, tx_len);
}

static void network_send_config(const char *ack, const char *bad_field)
{
    const runtime_config_t *config = runtime_config_get();
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"config\",\"firmware_role\":\"");
    network_tx_append_text(tx, &tx_len, FIRMWARE_ROLE_TEXT);
    network_tx_append_text(tx, &tx_len, "\"");
    if (ack != 0) {
        network_tx_append_text(tx, &tx_len, ",\"ack\":\"");
        network_tx_append_text(tx, &tx_len, ack);
        network_tx_append_text(tx, &tx_len, "\"");
    }
    if (bad_field != 0) {
        network_tx_append_text(tx, &tx_len, ",\"field\":\"");
        network_tx_append_text(tx, &tx_len, bad_field);
        network_tx_append_text(tx, &tx_len, "\"");
    }
    network_tx_append_text(tx, &tx_len, ",\"door_auth_wait_ms\":");
    network_tx_append_u32(tx, &tx_len, config->door_auth_wait_ms);
    network_tx_append_text(tx, &tx_len, ",\"door_open_max_ms\":");
    network_tx_append_u32(tx, &tx_len, config->door_open_max_ms);
    network_tx_append_text(tx, &tx_len, ",\"device_heartbeat_ms\":");
    network_tx_append_u32(tx, &tx_len, config->device_heartbeat_ms);
    network_tx_append_text(tx, &tx_len, ",\"rfid_pending_blink_ms\":");
    network_tx_append_u32(tx, &tx_len, config->rfid_pending_blink_ms);
#if FIRMWARE_ROLE_SUPPORT_O1
    network_tx_append_text(tx, &tx_len, ",\"full_sensor_enabled\":");
    network_tx_append_u32(tx, &tx_len, config->full_sensor_enabled);
    network_tx_append_text(tx, &tx_len, ",\"full_detect_hold_ms\":");
    network_tx_append_u32(tx, &tx_len, config->full_detect_hold_ms);
    network_tx_append_text(tx, &tx_len, ",\"full_release_hold_ms\":");
    network_tx_append_u32(tx, &tx_len, config->full_release_hold_ms);
#endif
    network_tx_append_text(tx, &tx_len, "}\r\n");

    network_send_bytes(tx, tx_len);
}

static void network_send_simple_type_ack(const char *type, const char *ack)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"");
    network_tx_append_text(tx, &tx_len, type);
    network_tx_append_text(tx, &tx_len, "\",\"ack\":\"");
    network_tx_append_text(tx, &tx_len, ack);
    network_tx_append_text(tx, &tx_len, "\"}\r\n");

    network_send_bytes(tx, tx_len);
}

#if FIRMWARE_ROLE_SUPPORT_CHECK
static void network_send_command_unsupported(const char *command)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"command\",\"command\":\"");
    network_tx_append_text(tx, &tx_len, command);
    network_tx_append_text(tx, &tx_len, "\",\"ack\":\"unsupported\",\"firmware_role\":\"");
    network_tx_append_text(tx, &tx_len, FIRMWARE_ROLE_TEXT);
    network_tx_append_text(tx, &tx_len, "\"}\r\n");
    network_send_bytes(tx, tx_len);
}
#endif

static void network_send_mode(const char *ack)
{
    uint16_t tx_len = 0U;
    uint8_t tx[NETWORK_TX_MAX_LEN];

    network_tx_append_text(tx, &tx_len, "{\"type\":\"mode\",\"ack\":\"");
#if FIRMWARE_ROLE_SUPPORT_O1
    network_tx_append_text(tx, &tx_len, ack);
    network_tx_append_text(tx, &tx_len, "\",\"firmware_role\":\"");
    network_tx_append_text(tx, &tx_len, FIRMWARE_ROLE_TEXT);
    network_tx_append_text(tx, &tx_len, "\",\"door_mode\":\"");
    network_tx_append_text(tx, &tx_len, door_control_mode_text());
    network_tx_append_text(tx, &tx_len, "\"}\r\n");
#else
    (void)ack;
    network_tx_append_text(tx, &tx_len, "unsupported\",\"firmware_role\":\"");
    network_tx_append_text(tx, &tx_len, FIRMWARE_ROLE_TEXT);
    network_tx_append_text(tx, &tx_len, "\"}\r\n");
#endif

    network_send_bytes(tx, tx_len);
}

static uint8_t network_apply_config_field(
    const char *rx_buffer,
    const char *field,
    uint8_t (*setter)(uint32_t),
    const char **bad_field)
{
    uint32_t value;

    if (protocol_parse_uint_value(rx_buffer, field, &value) == 0U) {
        if (protocol_parse_text_command(rx_buffer, field) != 0U) {
            *bad_field = field;
            return 0U;
        }
        return 1U;
    }

    if (setter(value) == 0U) {
        *bad_field = field;
        return 0U;
    }

    return 1U;
}

static void network_config_set_process(const char *rx_buffer)
{
    runtime_config_t previous_config = *runtime_config_get();
    const char *bad_field = 0;

    if ((network_apply_config_field(rx_buffer, "door_auth_wait_ms", runtime_config_set_door_auth_wait, &bad_field) == 0U) ||
        (network_apply_config_field(rx_buffer, "door_open_max_ms", runtime_config_set_door_open_max, &bad_field) == 0U) ||
        (network_apply_config_field(rx_buffer, "device_heartbeat_ms", runtime_config_set_device_heartbeat, &bad_field) == 0U) ||
        (network_apply_config_field(rx_buffer, "rfid_pending_blink_ms", runtime_config_set_rfid_pending_blink, &bad_field) == 0U)
#if FIRMWARE_ROLE_SUPPORT_O1
        || (network_apply_config_field(rx_buffer, "full_sensor_enabled", runtime_config_set_full_sensor_enabled, &bad_field) == 0U)
        || (network_apply_config_field(rx_buffer, "full_detect_hold_ms", runtime_config_set_full_detect_hold, &bad_field) == 0U)
        || (network_apply_config_field(rx_buffer, "full_release_hold_ms", runtime_config_set_full_release_hold, &bad_field) == 0U)
#endif
        ) {
        (void)runtime_config_apply(&previous_config);
        network_send_config("bad", bad_field);
        return;
    }

    network_send_config("set", 0);
}

static void network_config_save_process(void)
{
    if (runtime_config_save() != 0U) {
        network_send_config("save", 0);
    } else {
        network_send_config("save_bad", 0);
    }
}

static void network_mode_set_process(const char *rx_buffer, uint32_t now_ms)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    char mode[16];

    if (protocol_parse_text_value(rx_buffer, "door_mode", mode, sizeof(mode)) == 0U) {
        network_send_mode("bad");
        return;
    }

    if (network_text_equals_ignore_case(mode, "inbound") != 0U) {
        door_control_set_mode(DOOR_MODE_INBOUND, now_ms);
        network_send_mode("set");
    } else if (network_text_equals_ignore_case(mode, "outbound") != 0U) {
        door_control_set_mode(DOOR_MODE_OUTBOUND, now_ms);
        network_send_mode("set");
    } else {
        network_send_mode("bad");
    }
#else
    (void)rx_buffer;
    (void)now_ms;
    network_send_mode("unsupported");
#endif
}

#if !FIRMWARE_ROLE_SUPPORT_CHECK
static void network_rfid_delete_process(const char *rx_buffer)
{
    char rfid[RFID_TEXT_MAX_LEN];

    if ((protocol_parse_rfid_value(rx_buffer, rfid, sizeof(rfid)) == 0U) ||
        (rfid[0] == '\0')) {
        network_send_ack("", "bad");
        return;
    }

    if (chip_store_remove(rfid) != 0U) {
        network_send_ack(rfid, "delete");
    } else {
        network_send_ack(rfid, "not_found");
    }
}
#endif

static void network_transit_set_process(const char *rx_buffer)
{
    char rfid[RFID_TEXT_MAX_LEN];

    if ((protocol_parse_rfid_value(rx_buffer, rfid, sizeof(rfid)) == 0U) ||
        (rfid[0] == '\0')) {
        network_send_transit_ack("", "bad");
        return;
    }
#if FIRMWARE_ROLE_SUPPORT_O1
    if (transit_store_add(rfid) != 0U) {
        network_send_transit_ack(rfid, "set");
    } else {
        network_send_transit_ack(rfid, "full");
    }
#else
    network_send_transit_ack(rfid, "unsupported");
#endif
}

static void network_transit_delete_process(const char *rx_buffer)
{
    char rfid[RFID_TEXT_MAX_LEN];

    if ((protocol_parse_rfid_value(rx_buffer, rfid, sizeof(rfid)) == 0U) ||
        (rfid[0] == '\0')) {
        network_send_transit_ack("", "bad");
        return;
    }
#if FIRMWARE_ROLE_SUPPORT_O1
    if (transit_store_remove(rfid) != 0U) {
        network_send_transit_ack(rfid, "delete");
    } else {
        network_send_transit_ack(rfid, "not_found");
    }
#else
    network_send_transit_ack(rfid, "unsupported");
#endif
}

static void network_transit_clear_process(void)
{
#if FIRMWARE_ROLE_SUPPORT_O1
    transit_store_clear();
    network_send_transit_ack("", "clear");
#else
    network_send_transit_ack("", "unsupported");
#endif
}

/*
 * 网络下发命令处理：
 * - rfid_transit_* 维护 O1 独立过境名单，模式切换不自动清空。
 * - type 为 rfid_delete 时删除指定普通 RFID。
 * - rfid 字段为空时清空 RAM 列表。
 * - rfid 字段非空时追加到 RAM 列表。
 * - ping 文本回复 pong。
 */
static void network_command_process(uint8_t channel_index, uint32_t now_ms)
{
    char parsed[RFID_TEXT_MAX_LEN];
    char *rx_buffer = network_rx_buffer[channel_index];
    (void)now_ms;

    rx_buffer[network_rx_len[channel_index]] = '\0';
#if FIRMWARE_ROLE_SUPPORT_CHECK
    if (protocol_parse_text_command(rx_buffer, "main_check_event_ack")) {
        uint32_t event_id;

        if (protocol_parse_uint_value(rx_buffer, "event_id", &event_id) != 0U) {
            main_check_ack_event(event_id);
        } else {
            network_send_simple_type_ack("main_check_event_ack", "bad");
        }
    } else
#endif
    if (protocol_parse_text_command(rx_buffer, "rfid_transit_delete")) {
        network_transit_delete_process(rx_buffer);
    } else if (protocol_parse_text_command(rx_buffer, "rfid_transit_clear")) {
        network_transit_clear_process();
    } else if (protocol_parse_text_command(rx_buffer, "rfid_transit_set")) {
        network_transit_set_process(rx_buffer);
    } else if (protocol_parse_text_command(rx_buffer, "rfid_delete")) {
#if FIRMWARE_ROLE_SUPPORT_CHECK
        network_send_command_unsupported("rfid_delete");
#else
        network_rfid_delete_process(rx_buffer);
#endif
    } else if (protocol_parse_rfid_value(rx_buffer, parsed, RFID_TEXT_MAX_LEN)) {
#if FIRMWARE_ROLE_SUPPORT_CHECK
        network_send_command_unsupported("rfid");
#else
        if (parsed[0] == '\0') {
            chip_store_clear();
            network_send_ack(parsed, "clear");
        } else if (chip_store_add(parsed)) {
            network_send_ack(parsed, "set");
        } else {
            network_send_ack(parsed, "full");
        }
#endif
    } else if (protocol_parse_ping_command(rx_buffer)) {
        network_send_pong();
    } else if (protocol_parse_text_command(rx_buffer, "config_get")) {
        network_send_config(0, 0);
    } else if (protocol_parse_text_command(rx_buffer, "config_set")) {
        network_config_set_process(rx_buffer);
    } else if (protocol_parse_text_command(rx_buffer, "config_save")) {
        network_config_save_process();
    } else if (protocol_parse_text_command(rx_buffer, "mode_set")) {
        network_mode_set_process(rx_buffer, now_ms);
    } else if (protocol_parse_text_command(rx_buffer, "mode_get")) {
        network_send_mode("get");
    } else if (protocol_parse_text_command(rx_buffer, "reboot")) {
        network_send_simple_type_ack("reboot", "ok");
        network_wait_tx_complete();
        NVIC_SystemReset();
    } else {
        network_send_rx_debug(channel_index, rx_buffer);
    }
    network_rx_len[channel_index] = 0U;
}

void network_heartbeat_process(uint32_t now_ms)
{
    const runtime_config_t *config = runtime_config_get();

    if ((uint32_t)(now_ms - network_heartbeat_last_ms) < config->device_heartbeat_ms) {
        return;
    }

    network_heartbeat_last_ms = now_ms;
    network_send_device_heartbeat();
}

static void network_command_feed(uint8_t channel_index, uint8_t data, uint32_t now_ms)
{
    char *rx_buffer = network_rx_buffer[channel_index];

    network_rx_last_ms[channel_index] = now_ms;

    if (data == '{') {
        network_rx_len[channel_index] = 0U;
    }

    if ((data == '\r') || (data == '\n')) {
        if (network_rx_len[channel_index] > 0U) {
            network_command_process(channel_index, now_ms);
        }
        return;
    }

    if (network_rx_len[channel_index] < (uint8_t)(NETWORK_RX_MAX_LEN - 1U)) {
        rx_buffer[network_rx_len[channel_index]++] = (char)data;
    } else {
        network_rx_len[channel_index] = 0U;
        return;
    }

    if (data == '}') {
        network_command_process(channel_index, now_ms);
    }
}

void network_uart_poll(uint32_t now_ms)
{
    uint32_t i;

    for (i = 0U; i < NETWORK_UART_CHANNEL_COUNT; i++) {
        if (network_rx_reset_requested[i] != 0U) {
            nvic_irq_disable(USART1_IRQn);
            if (network_rx_reset_requested[i] != 0U) {
                network_rx_len[i] = 0U;
                network_rx_tail[i] = network_rx_head[i];
                network_rx_reset_requested[i] = 0U;
            }
            nvic_irq_enable(USART1_IRQn, 2U, 0U);
        }
        while (network_rx_tail[i] != network_rx_head[i]) {
            uint8_t data = network_rx_buffer_ring[i][network_rx_tail[i]];

            network_rx_tail[i] =
                (uint16_t)((network_rx_tail[i] + 1U) % NETWORK_RX_BUFFER_SIZE);
            network_command_feed((uint8_t)i, data, now_ms);
        }

        if ((network_rx_len[i] > 0U) && ((now_ms - network_rx_last_ms[i]) >= NETWORK_PACKET_IDLE_MS)) {
            network_command_process((uint8_t)i, now_ms);
        }
    }
}

uint32_t network_uart_error_count(void)
{
    return network_rx_overrun_count + network_rx_frame_error_count +
           network_rx_noise_error_count + network_rx_buffer_overflow_count;
}

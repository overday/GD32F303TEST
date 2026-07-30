#include "board/board_io.h"
#include "chip/chip_store.h"
#include "config/firmware_role.h"
#if FIRMWARE_ROLE_SUPPORT_O1
#include "door/door_control.h"
#endif
#include "gd32f30x.h"

#define RUN_LED_GPIO GPIOA
#define RUN_LED_PIN  GPIO_PIN_8
#define RUN_LED_FLASH_INTERVAL_MS 2000U
#define RUN_LED_FLASH_ON_MS       100U

#define OUTPUT_SELF_TEST_ON_MS  400U
#define OUTPUT_SELF_TEST_GAP_MS 200U
#define O2_OUTPUT_INDEX         1U
#define O2_PAUSE_INPUT_INDEX    2U
#define O2_TRIGGER_INPUT_INDEX  3U
#define O2_TRIGGER_PULSE_MS     300U
#define O2_RELEASE_STABLE_MS    30U
#define O6_QUEUE_OUTPUT_INDEX   5U
typedef struct {
    uint32_t gpio;
    uint32_t pin;
} gpio_channel_t;

static uint32_t output_pulse_until[BOARD_IO_OUTPUT_CHANNEL_COUNT];

static const gpio_channel_t output_channels[BOARD_IO_OUTPUT_CHANNEL_COUNT] = {
    {GPIOE, GPIO_PIN_2},
    {GPIOE, GPIO_PIN_3},
    {GPIOE, GPIO_PIN_4},
    {GPIOE, GPIO_PIN_5},
    {GPIOE, GPIO_PIN_6},
    {GPIOC, GPIO_PIN_15},
};

static const gpio_channel_t input_channels[BOARD_IO_INPUT_CHANNEL_COUNT] = {
    {GPIOD, GPIO_PIN_13},
    {GPIOD, GPIO_PIN_12},
    {GPIOD, GPIO_PIN_11},
    {GPIOD, GPIO_PIN_10},
    {GPIOD, GPIO_PIN_9},
    {GPIOD, GPIO_PIN_8},
};

void board_io_run_led_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);

    gpio_init(RUN_LED_GPIO, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, RUN_LED_PIN);
    gpio_bit_reset(RUN_LED_GPIO, RUN_LED_PIN);
}

void board_io_input_init(void)
{
    uint32_t i;

    rcu_periph_clock_enable(RCU_GPIOD);

    for (i = 0U; i < BOARD_IO_INPUT_CHANNEL_COUNT; i++) {
        gpio_init(input_channels[i].gpio, GPIO_MODE_IPU, GPIO_OSPEED_50MHZ, input_channels[i].pin);
    }
}

void board_io_output_init(void)
{
    uint32_t i;

    rcu_periph_clock_enable(RCU_GPIOE);
    rcu_periph_clock_enable(RCU_GPIOC);

    for (i = 0U; i < BOARD_IO_OUTPUT_CHANNEL_COUNT; i++) {
        gpio_init(output_channels[i].gpio, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, output_channels[i].pin);
        gpio_bit_reset(output_channels[i].gpio, output_channels[i].pin);
    }
}

/*
 * 启动指定输出保持一段时间。当前业务不再用 RFID 直接启动 O1，
 * 该接口保留给后续临时诊断或其他短脉冲输出使用。
 */
void board_io_output_pulse_start(uint8_t channel, uint32_t now_ms, uint32_t duration_ms)
{
    if (channel < BOARD_IO_OUTPUT_CHANNEL_COUNT) {
        output_pulse_until[channel] = now_ms + duration_ms;
    }
}

void board_io_output_set(uint8_t channel, uint8_t active)
{
    if (channel >= BOARD_IO_OUTPUT_CHANNEL_COUNT) {
        return;
    }

    if (active != 0U) {
        gpio_bit_set(output_channels[channel].gpio, output_channels[channel].pin);
    } else {
        gpio_bit_reset(output_channels[channel].gpio, output_channels[channel].pin);
        output_pulse_until[channel] = 0U;
    }
}

static void output_all_off(void)
{
    uint32_t i;

    for (i = 0U; i < BOARD_IO_OUTPUT_CHANNEL_COUNT; i++) {
        gpio_bit_reset(output_channels[i].gpio, output_channels[i].pin);
    }
}

uint8_t board_io_input_is_active(uint8_t index)
{
    if (index >= BOARD_IO_INPUT_CHANNEL_COUNT) {
        return 0U;
    }

    return (RESET == gpio_input_bit_get(input_channels[index].gpio, input_channels[index].pin)) ? 1U : 0U;
}

uint8_t board_io_output_is_active(uint8_t index)
{
    if (index >= BOARD_IO_OUTPUT_CHANNEL_COUNT) {
        return 0U;
    }

    return (RESET != gpio_output_bit_get(output_channels[index].gpio, output_channels[index].pin)) ? 1U : 0U;
}

/*
 * 保留旧的 6 路输出依次点亮自检。
 * main.c 当前默认不启用；后续排查输出映射时可以临时打开。
 */
uint8_t board_io_output_self_test_process(uint32_t now_ms)
{
    static uint8_t active = 1U;
    static uint32_t phase_start_ms = 0U;
    static uint32_t channel = 0U;
    uint32_t elapsed;
    uint32_t phase_ms;

    if (!active) {
        return 0U;
    }

    elapsed = now_ms - phase_start_ms;
    phase_ms = OUTPUT_SELF_TEST_ON_MS + OUTPUT_SELF_TEST_GAP_MS;

    output_all_off();

    if (channel >= BOARD_IO_OUTPUT_CHANNEL_COUNT) {
        active = 0U;
        return 0U;
    }

    if (elapsed < OUTPUT_SELF_TEST_ON_MS) {
        gpio_bit_set(output_channels[channel].gpio, output_channels[channel].pin);
        return 1U;
    }

    if (elapsed >= phase_ms) {
        phase_start_ms = now_ms;
        channel++;
    }

    return 1U;
}

/*
 * 输出运行态处理：
 * - O1 由 door_control 独占控制，本函数不改写 O1，避免门控保持期间抖动。
 * - O3~O5 的通用短脉冲按 output_pulse_until[] 保持。
 * - O1 固件中 O6：入库跟随 RFID 队列，出库持续打开；满位只由 WCS 截断新增名单。
 * - O2 在 RFID 待匹配列表非空时，由 IN4 触发 300ms 单次脉冲。
 * - IN3 触发后立即暂停 O2；IN3 连续释放 30ms 后才允许 IN4 再次触发。
 * - O2 固件中 O6 由 RFID 队列电平控制：队列非空持续打开，队列为空关闭。
 */
void board_io_output_process(uint32_t now_ms)
{
#if FIRMWARE_ROLE_SUPPORT_CHECK
    (void)now_ms;
    output_all_off();
#else
#if FIRMWARE_ROLE_SUPPORT_O2
    static uint8_t o2_paused = 0U;
    static uint8_t last_in4_active = 0U;
    static uint32_t o2_release_start_ms = 0U;
    static uint32_t o2_pulse_until_ms = 0U;
    uint8_t in3_active;
    uint8_t in4_active;
    uint8_t has_pending_rfid;
#endif
    uint32_t i;

    for (i = 2U; i < O6_QUEUE_OUTPUT_INDEX; i++) {
        if ((int32_t)(output_pulse_until[i] - now_ms) > 0) {
            gpio_bit_set(output_channels[i].gpio, output_channels[i].pin);
        } else {
            gpio_bit_reset(output_channels[i].gpio, output_channels[i].pin);
        }
    }

#if FIRMWARE_ROLE_SUPPORT_O2
    has_pending_rfid = (chip_store_count() > 0U) ? 1U : 0U;

    in3_active = board_io_input_is_active(O2_PAUSE_INPUT_INDEX);
    if (in3_active != 0U) {
        o2_paused = 1U;
        o2_release_start_ms = 0U;
        o2_pulse_until_ms = 0U;
    } else if (o2_paused != 0U) {
        if (o2_release_start_ms == 0U) {
            o2_release_start_ms = now_ms;
        } else if ((now_ms - o2_release_start_ms) >= O2_RELEASE_STABLE_MS) {
            o2_paused = 0U;
            o2_release_start_ms = 0U;
        }
    }

    in4_active = board_io_input_is_active(O2_TRIGGER_INPUT_INDEX);
    if ((o2_paused == 0U) &&
        (has_pending_rfid != 0U) &&
        (in4_active != 0U) &&
        (last_in4_active == 0U)) {
        o2_pulse_until_ms = now_ms + O2_TRIGGER_PULSE_MS;
    }
    last_in4_active = in4_active;

    if (has_pending_rfid == 0U) {
        o2_pulse_until_ms = 0U;
    }

    if (o2_paused != 0U) {
        gpio_bit_reset(output_channels[O2_OUTPUT_INDEX].gpio, output_channels[O2_OUTPUT_INDEX].pin);
    } else if ((int32_t)(o2_pulse_until_ms - now_ms) > 0) {
        gpio_bit_set(output_channels[O2_OUTPUT_INDEX].gpio, output_channels[O2_OUTPUT_INDEX].pin);
    } else {
        gpio_bit_reset(output_channels[O2_OUTPUT_INDEX].gpio, output_channels[O2_OUTPUT_INDEX].pin);
    }

    output_pulse_until[O6_QUEUE_OUTPUT_INDEX] = 0U;
    if (has_pending_rfid != 0U) {
        gpio_bit_set(output_channels[O6_QUEUE_OUTPUT_INDEX].gpio, output_channels[O6_QUEUE_OUTPUT_INDEX].pin);
    } else {
        gpio_bit_reset(output_channels[O6_QUEUE_OUTPUT_INDEX].gpio, output_channels[O6_QUEUE_OUTPUT_INDEX].pin);
    }
#else
    gpio_bit_reset(output_channels[O2_OUTPUT_INDEX].gpio, output_channels[O2_OUTPUT_INDEX].pin);

    output_pulse_until[O6_QUEUE_OUTPUT_INDEX] = 0U;
    if ((door_control_mode() == DOOR_MODE_OUTBOUND) ||
        (chip_store_count() > 0U)) {
        gpio_bit_set(output_channels[O6_QUEUE_OUTPUT_INDEX].gpio, output_channels[O6_QUEUE_OUTPUT_INDEX].pin);
    } else {
        gpio_bit_reset(output_channels[O6_QUEUE_OUTPUT_INDEX].gpio, output_channels[O6_QUEUE_OUTPUT_INDEX].pin);
    }
#endif
#endif
}

void board_io_run_led_process(uint32_t now_ms)
{
    static uint32_t flash_start_ms = 0U;

    if ((now_ms - flash_start_ms) >= RUN_LED_FLASH_INTERVAL_MS) {
        flash_start_ms = now_ms;
    }

    if ((now_ms - flash_start_ms) < RUN_LED_FLASH_ON_MS) {
        gpio_bit_set(RUN_LED_GPIO, RUN_LED_PIN);
    } else {
        gpio_bit_reset(RUN_LED_GPIO, RUN_LED_PIN);
    }
}

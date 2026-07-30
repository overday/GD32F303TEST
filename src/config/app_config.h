#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/*
 * 工程内跨模块共享的小尺寸配置。
 *
 * 具体业务常量仍尽量放在对应模块内；这里仅放多个模块都必须知道的
 * RFID 文本长度和已确认的 6 路输入/输出数量，避免各模块重复魔法数字。
 */
#define RFID_TEXT_MAX_LEN              32U
#define BOARD_IO_OUTPUT_CHANNEL_COUNT  6U
#define BOARD_IO_INPUT_CHANNEL_COUNT   6U

#endif

#include "protocol/protocol.h"

static char hex_digit(uint8_t value)
{
    value &= 0x0FU;
    if (value < 10U) {
        return (char)('0' + value);
    }
    return (char)('A' + (value - 10U));
}

static uint8_t is_hex_char(char value)
{
    return (((value >= '0') && (value <= '9')) ||
            ((value >= 'A') && (value <= 'F')) ||
            ((value >= 'a') && (value <= 'f')));
}

static char to_upper_hex_char(char value)
{
    if ((value >= 'a') && (value <= 'f')) {
        return (char)(value - ('a' - 'A'));
    }
    return value;
}

/*
 * RFID 读卡器输出的是原始字节。
 * 当前规则保持原实现：过滤起始 0x20，再转成大写 HEX 文本。
 */
void protocol_bytes_to_hex_text(const uint8_t *data, uint8_t length, char *out, uint8_t out_size)
{
    uint8_t i;
    uint8_t out_len = 0U;

    for (i = 0U; (i < length) && (out_len < (uint8_t)(out_size - 1U)); i++) {
        if ((i == 0U) && (data[i] == 0x20U)) {
            continue;
        }
        if (out_len < (uint8_t)(out_size - 2U)) {
            out[out_len++] = hex_digit(data[i] >> 4);
            out[out_len++] = hex_digit(data[i]);
        }
    }
    out[out_len] = '\0';
}

uint8_t protocol_parse_ping_command(const char *text)
{
    return protocol_parse_text_command(text, "ping");
}

static uint8_t char_equal_ignore_case(char left, char right)
{
    if ((left >= 'A') && (left <= 'Z')) {
        left = (char)(left + ('a' - 'A'));
    }
    if ((right >= 'A') && (right <= 'Z')) {
        right = (char)(right + ('a' - 'A'));
    }
    return (left == right) ? 1U : 0U;
}

uint8_t protocol_parse_text_command(const char *text, const char *command)
{
    const char *p = text;

    while (*p != '\0') {
        const char *t = p;
        const char *c = command;

        while ((*c != '\0') && (*t != '\0') && (char_equal_ignore_case(*t, *c) != 0U)) {
            t++;
            c++;
        }
        if (*c == '\0') {
            return 1U;
        }
        p++;
    }

    return 0U;
}

uint8_t protocol_parse_text_value(const char *text, const char *field, char *out, uint8_t out_size)
{
    const char *p = text;
    uint8_t len = 0U;

    while (*p != '\0') {
        const char *t = p;
        const char *f = field;

        while ((*f != '\0') && (*t != '\0') && (char_equal_ignore_case(*t, *f) != 0U)) {
            t++;
            f++;
        }
        if (*f == '\0') {
            p = t;
            while ((*p != '\0') && (*p != ':')) {
                p++;
            }
            if (*p != ':') {
                return 0U;
            }
            p++;
            while ((*p == ' ') || (*p == '\t') || (*p == '"') || (*p == '\'')) {
                p++;
            }
            while ((*p != '\0') && (*p != '"') && (*p != '\'') &&
                   (*p != ',') && (*p != '}') &&
                   (len < (uint8_t)(out_size - 1U))) {
                out[len++] = *p++;
            }
            while ((len > 0U) && ((out[len - 1U] == ' ') || (out[len - 1U] == '\t'))) {
                len--;
            }
            out[len] = '\0';
            return 1U;
        }
        p++;
    }

    return 0U;
}

uint8_t protocol_parse_uint_value(const char *text, const char *field, uint32_t *out)
{
    const char *p = text;

    while (*p != '\0') {
        const char *t = p;
        const char *f = field;

        while ((*f != '\0') && (*t != '\0') && (char_equal_ignore_case(*t, *f) != 0U)) {
            t++;
            f++;
        }
        if (*f == '\0') {
            p = t;
            while ((*p != '\0') && (*p != ':')) {
                p++;
            }
            if (*p != ':') {
                return 0U;
            }
            p++;
            while ((*p == ' ') || (*p == '\t') || (*p == '"') || (*p == '\'')) {
                p++;
            }
            if ((*p < '0') || (*p > '9')) {
                return 0U;
            }
            *out = 0U;
            while ((*p >= '0') && (*p <= '9')) {
                *out = ((*out) * 10U) + (uint32_t)(*p - '0');
                p++;
            }
            return 1U;
        }
        p++;
    }

    return 0U;
}

/*
 * 从宽松 JSON 文本中提取 rfid 字段。
 * 兼容 {"rfid":"..."} 和 {rfid:"..."}，并把 HEX 字符统一转大写。
 */
uint8_t protocol_parse_rfid_value(const char *text, char *out, uint8_t out_size)
{
    const char *p = text;
    uint8_t len = 0U;

    while (*p != '\0') {
        if (((p[0] == 'r') || (p[0] == 'R')) &&
            ((p[1] == 'f') || (p[1] == 'F')) &&
            ((p[2] == 'i') || (p[2] == 'I')) &&
            ((p[3] == 'd') || (p[3] == 'D'))) {
            p += 4;
            break;
        }
        p++;
    }

    if (*p == '\0') {
        return 0U;
    }

    while ((*p != '\0') && (*p != ':')) {
        p++;
    }
    if (*p != ':') {
        return 0U;
    }
    p++;

    while ((*p == ' ') || (*p == '\t') || (*p == '"') || (*p == '\'')) {
        p++;
    }

    while (is_hex_char(*p) && (len < (uint8_t)(out_size - 1U))) {
        out[len++] = to_upper_hex_char(*p);
        p++;
    }

    out[len] = '\0';
    return 1U;
}

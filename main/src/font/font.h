#ifndef FONT_H
#define FONT_H

#include <stdint.h>

/* 比例宽度单色字模，两种字高：
 * - 正文 24 高（ASCII 比例宽，数字固定 12；℃/%/太阳 24 宽）
 * - 标题字模 32 行格（28px 墨迹 + 留白，仅标题所需字符，比例宽）
 * 行优先，每字节 MSB 为最左像素；bitmap 按最大尺寸分配。 */
#define FONT_HEIGHT    24
#define FONT_MAX_WIDTH 32
#define FONT_ROW_BYTES ((FONT_MAX_WIDTH + 7) / 8)
#define FONT_BYTES     (32 * FONT_ROW_BYTES)

/* 半宽数字字模宽度（数字容器按此计算） */
#define FONT_DIGIT_WIDTH 12

typedef struct {
    uint32_t codepoint;           /* Unicode 码点 */
    uint8_t  width;               /* 实际像素宽度（比例） */
    uint8_t  height;              /* 字模高度：24 或 32 */
    uint8_t  bitmap[FONT_BYTES];  /* 点阵数据，行字节数 = (width+7)/8 */
} font_glyph_t;

/**
 * @brief 按 Unicode 码点查找字模。
 *
 * 字库仅包含项目所需字符：温 湿 度 ： ℃ % 空格（24 宽）
 * 及数字 0~9、横杠 -（12 宽）。
 *
 * @param codepoint Unicode 码点（如 0x6E29 温、0x0030 数字0）。
 * @return 字模指针；未收录的字符返回 NULL。
 */
const font_glyph_t *font_get(uint32_t codepoint);

/**
 * @brief 按 Unicode 码点查找 标题字模（32 行格，28px 墨迹）（仅收录标题所需字符）。
 *
 * @param codepoint Unicode 码点。
 * @return 字模指针；未收录返回 NULL。
 */
const font_glyph_t *font28_get(uint32_t codepoint);

#endif /* FONT_H */

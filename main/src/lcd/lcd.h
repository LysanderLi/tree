#ifndef LCD_H
#define LCD_H

#include <stdbool.h>
#include <stdint.h>

#include "config.h"

/* 兜底默认值：config.h 中的同名定义优先生效 */
#ifndef LCD_WIDTH
#define LCD_WIDTH 240
#endif
#ifndef LCD_HEIGHT
#define LCD_HEIGHT 240
#endif
#ifndef LCD_MADCTL
#define LCD_MADCTL 0x00
#endif
#ifndef LCD_X_OFFSET
#define LCD_X_OFFSET 0
#endif
#ifndef LCD_Y_OFFSET
#define LCD_Y_OFFSET 0
#endif
#ifndef LCD_RESET_LOW_MS
#define LCD_RESET_LOW_MS 20
#endif
#ifndef LCD_RESET_RECOVERY_MS
#define LCD_RESET_RECOVERY_MS 120
#endif
#ifndef LCD_BL_PWM_CLK_SRC
#define LCD_BL_PWM_CLK_SRC QOSA_FCLK_SEL_26M
#endif
#ifndef LCD_BL_PWM_PSC
#define LCD_BL_PWM_PSC 25
#endif
#ifndef LCD_BL_PWM_PERIOD
#define LCD_BL_PWM_PERIOD 1000
#endif

/* 每次 qosa_spi_write() 发送的像素字节数（两行屏幕宽度） */
#define LCD_TX_BUF_SIZE (LCD_WIDTH * 2 * 2)

/**
 * @brief 初始化 LCD 模块（引脚、背光 PWM、SPI、ST7789 面板）。
 *
 * 完成后显示与背光均保持关闭；先画首帧再调 lcd_display_on()
 * 或 lcd_set_backlight() 点亮，避免显示随机 GRAM。可重复调用。
 *
 * @return true 表示 LCD 已就绪，false 表示关键初始化步骤失败。
 */
bool lcd_init(void);

/**
 * @brief 打开显示（0x29），不改变背光亮度。未初始化时为空操作。
 */
void lcd_display_on(void);

/**
 * @brief 关闭显示（0x28），不改变背光 PWM 状态。未初始化时为空操作。
 */
void lcd_display_off(void);

/**
 * @brief 设置背光亮度百分比，首次非零调用会自动打开显示。
 *
 * @param percent 亮度百分比，0=熄灭，100=最亮；大于 100 按 100 处理。
 */
void lcd_set_backlight(uint8_t percent);

/**
 * @brief 将 w*h 个 RGB565 像素（行优先）写入屏幕 (x,y) 起的矩形区域。
 *
 * @param x 区域左上角列坐标。
 * @param y 区域左上角行坐标。
 * @param w 区域宽度（像素），非零且 x+w 不超过 LCD_WIDTH。
 * @param h 区域高度（像素），非零且 y+h 不超过 LCD_HEIGHT。
 * @param pixels RGB565 像素数组，长度至少 w*h，不可为空。
 * @return true 表示写入成功；false 表示未初始化、参数非法或 SPI 失败。
 */
bool lcd_draw(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *pixels);

/**
 * @brief 用单一 RGB565 颜色填充屏幕 (x,y,w,h) 矩形区域。
 *
 * @param x 区域左上角列坐标。
 * @param y 区域左上角行坐标。
 * @param w 区域宽度（像素），非零且 x+w 不超过 LCD_WIDTH。
 * @param h 区域高度（像素），非零且 y+h 不超过 LCD_HEIGHT。
 * @param color RGB565 颜色值（如 0xF800 红、0x07E0 绿、0x001F 蓝）。
 * @return true 表示填充成功；false 表示未初始化、参数非法或 SPI 失败。
 */
bool lcd_fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);

/**
 * @brief 用单一颜色填充整个屏幕（清屏），传 0x0000 即清为黑屏。
 *
 * @param color RGB565 颜色值。
 * @return true 表示清屏成功；false 表示未初始化或 SPI 失败。
 */
bool lcd_clear(uint16_t color);

/**
 * @brief 在 (x,y) 处绘制一个 字符（高 24，宽随字模：汉字 24 / 数字 12）。
 *
 * @param x 字符左上角列坐标，x+字宽 不超过 LCD_WIDTH。
 * @param y 字符左上角行坐标，y+24 不超过 LCD_HEIGHT。
 * @param ch Unicode 码点（如 0x6E29 温、0x0030 数字0）。
 * @param fg 前景色（笔画），RGB565。
 * @param bg 背景色，RGB565。
 * @return true 表示绘制成功；false 表示字库未收录、参数非法或 SPI 失败。
 */
bool lcd_draw_char(uint16_t x, uint16_t y, uint32_t ch, uint16_t fg, uint16_t bg);

/**
 * @brief 从 (x,y) 起绘制一行 UTF-8 字符串，按各字模实际宽度步进（汉字 24 / 数字 12）。
 *
 * 支持字库收录的汉字/符号/数字；未收录字符以空格显示并打印警告日志。
 * 超出屏幕右边界时停止绘制并返回 false。
 *
 * @param x 起始列坐标。
 * @param y 起始行坐标，y+24 不超过 LCD_HEIGHT。
 * @param utf8 UTF-8 编码字符串，不可为空。
 * @param fg 前景色，RGB565。
 * @param bg 背景色，RGB565。
 * @return true 表示整行绘制成功；false 表示任一字符失败或越界。
 */
bool lcd_draw_string(uint16_t x, uint16_t y, const char *utf8, uint16_t fg, uint16_t bg);

/**
 * @brief 计算 UTF-8 字符串按当前字库渲染的像素宽度（比例字宽累加）。
 *
 * @param utf8 UTF-8 字符串。
 * @return 像素宽度。
 */
uint16_t lcd_string_width(const char *utf8);

/**
 * @brief 绘制任意尺寸单色位图（行优先，每行 (w+7)/8 字节，MSB 为最左像素）。
 *
 * @param x 左上角列坐标。
 * @param y 左上角行坐标。
 * @param w 位图宽（像素）。
 * @param h 位图高（像素）。
 * @param bitmap 位图数据，h * ((w+7)/8) 字节。
 * @param fg 前景色（置位像素）。
 * @param bg 背景色。
 * @return true 表示绘制成功；false 表示参数非法或 SPI 失败。
 */
bool lcd_draw_bitmap(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                     const uint8_t *bitmap, uint16_t fg, uint16_t bg);


#endif /* LCD_H */

#ifndef WS2812_H
#define WS2812_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief 初始化 WS2812 灯带驱动（SPI 4bit 编码，引脚复用+驱动能力+端口）。
 *
 * @return true 表示就绪，false 表示初始化失败（已打印错误日志）。
 */
bool ws2812_init(void);

/**
 * @brief 发送一帧 RGB 数据到灯带（内部转 GRB 并做 4bit 编码）。
 *
 * @param rgb RGB888 数组，每灯 3 字节，长度至少 count*3。
 * @param count 灯数，超过 WS2812_LED_COUNT 按上限截断。
 * @return true 表示发送成功，false 表示未初始化/参数非法/SPI 失败。
 */
bool ws2812_show(const uint8_t *rgb, uint16_t count);

/**
 * @brief 灯带效果开关接口：true=开启炫彩流动，false=熄灭灯带。
 *
 * 线程安全，可从任意任务调用；效果任务据此启停渲染。
 *
 * @param on true 开，false 关。
 */
void ws2812_set_on(bool on);

/**
 * @brief 查询灯带当前开关状态。
 *
 * @return true 表示开。
 */
bool ws2812_is_on(void);

/* 灯光效果模式 */
typedef enum {
    WS_EFFECT_RAINBOW = 0, /* 炫彩彩虹流动 */
    WS_EFFECT_CHASE,       /* 跑马灯：从头依次点亮 */
    WS_EFFECT_BLINK,       /* 全带闪烁 */
    WS_EFFECT_BREATHING,   /* 呼吸灯：全带亮度起伏，逐次换色 */
    WS_EFFECT_COMET,       /* 彗星拖尾：亮头+渐暗尾沿带流动 */
    WS_EFFECT_CANDYCANE,   /* 圣诞红绿白分段滚动 */
    WS_EFFECT_MAX
} ws_effect_e;

/**
 * @brief 设置灯光效果模式（运行时可切换，开关灯后保持当前模式）。
 *
 * @param effect 效果模式。
 */
void ws2812_set_effect(ws_effect_e effect);

/**
 * @brief 查询当前灯光效果模式。
 *
 * @return 当前模式。
 */
ws_effect_e ws2812_get_effect(void);

/**
 * @brief 设置灯带全局亮度（运行时可调，下一渲染帧生效）。
 *
 * @param brightness 亮度 0~255，0 视为最低可见亮度 1。
 */
void ws2812_set_brightness(uint8_t brightness);

/**
 * @brief 查询当前灯带全局亮度。
 *
 * @return 亮度 0~255。
 */
uint8_t ws2812_get_brightness(void);


#endif /* WS2812_H */

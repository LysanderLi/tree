/*
 * WS2812 灯带驱动（240 灯，SPI 4bit 编码）——移植自 led_mpu6500_demo。
 *
 * 编码：每源 bit 展开为 SPI nibble（1->0xE=1110，0->0x8=1000），
 * SPI 3.25MHz 下每 nibble 1.23us，符合 WS2812 的 T0H/T1H 时序。
 * 帧布局：[复位 256B] [240 灯 x 12B] [复位 256B]。
 * 失败恢复：传输出错时关端口重开重试一次。
 */
#include "ws2812.h"

#include <string.h>

#include "config.h"
#include "qosa_def.h"
#include "qosa_sys.h"
#include "qosa_rtc.h"
#include "qosa_spi.h"
#include "qosa_pinctrl.h"
#include "qosa_gpio.h"
#include "qosa_log.h"

#define QOS_LOG_TAG LOG_TAG_DEMO

/* ---------- 参数（config.h 优先） ---------- */
#ifndef WS2812_LED_COUNT
#define WS2812_LED_COUNT   240U
#endif
#ifndef WS2812_DATA_PIN
#define WS2812_DATA_PIN    67
#endif
#ifndef WS2812_DATA_FUNC
#define WS2812_DATA_FUNC   1  /* SPI0_MOSI */
#endif
#ifndef WS2812_SPI_PORT
#define WS2812_SPI_PORT    QOSA_SPI_PORT0
#endif
#ifndef WS2812_SPI_CLK
#define WS2812_SPI_CLK     QOSA_SPI_CLK_3_25MHZ
#endif

#define WS_BYTES_PER_LED 12U  /* 3 颜色 x 4 SPI 字节 */
#define WS_RESET_BYTES   256U /* 前后复位段（>50us 低电平） */
#define WS_FRAME_SIZE    (WS_RESET_BYTES + WS2812_LED_COUNT * WS_BYTES_PER_LED + WS_RESET_BYTES)

/* 字节 -> 4 SPI 字节查找表 */
static uint8_t s_lut[256][4];
/* 发送帧缓冲，DMA 要求字对齐 */
static uint8_t s_frame[WS_FRAME_SIZE] __attribute__((aligned(4)));

static qosa_mutex_t s_lock = QOSA_NULL;
static bool s_ready = false;
static bool s_port_open = false;
#ifndef WS2812_BRIGHTNESS
#define WS2812_BRIGHTNESS 80U   /* 全局亮度 0~255 */
#endif

static volatile bool s_strip_on = false;
static volatile ws_effect_e s_effect = WS_EFFECT_RAINBOW;
static volatile uint8_t s_brightness = WS2812_BRIGHTNESS;

/* ---------- 效果/按键参数（config.h 优先） ---------- */
#ifndef WS2812_CHASE_STEP_MS
#define WS2812_CHASE_STEP_MS 20U  /* 跑马灯：每点亮一颗灯的间隔 */
#endif
#ifndef WS2812_BLINK_PERIOD_MS
#define WS2812_BLINK_PERIOD_MS 500U /* 闪烁：半周期（亮/灭各此时长） */
#endif
#ifndef WS2812_KEY_PIN
#define WS2812_KEY_PIN 50
#endif
#ifndef WS2812_KEY_PIN_FUNC
#define WS2812_KEY_PIN_FUNC 0 /* GPIO37 */
#endif
#ifndef WS2812_CYCLE_ON_POWER
#define WS2812_CYCLE_ON_POWER 1 /* 灭->亮时自动切换下一效果 */
#endif
#ifndef WS2812_BREATH_PERIOD_MS
#define WS2812_BREATH_PERIOD_MS 3000U /* 呼吸：一个亮灭周期 */
#endif
#ifndef WS2812_COMET_TAIL
#define WS2812_COMET_TAIL 20U /* 彗星尾长（颗） */
#endif
#ifndef WS2812_COMET_STEP_MS
#define WS2812_COMET_STEP_MS 25U /* 彗星：每步间隔 */
#endif
#ifndef WS2812_CANDY_SEG
#define WS2812_CANDY_SEG 8U /* 圣诞色：每段灯数 */
#endif
#ifndef WS2812_CANDY_STEP_MS
#define WS2812_CANDY_STEP_MS 60U /* 圣诞色：每滚动一颗的间隔 */
#endif

/**
 * @brief 设置灯光效果模式（运行时可切换，开关灯不改模式）。
 *
 * @param effect 效果模式，非法值忽略。
 */
void ws2812_set_effect(ws_effect_e effect)
{
    if (effect < WS_EFFECT_MAX) {
        s_effect = effect;
        if (LOG_WS2812_ENABLE) {
            static const char *const names[] = {"rainbow", "chase", "blink", "breathing", "comet", "candycane"};

            QLOGI("[tree] ws2812: effect -> %s", names[effect]);
        }
    }
}

/**
 * @brief 查询当前灯光效果模式。
 *
 * @return 当前模式。
 */
ws_effect_e ws2812_get_effect(void)
{
    return s_effect;
}

void ws2812_set_brightness(uint8_t brightness)
{
    s_brightness = (brightness == 0) ? 1 : brightness;
}

uint8_t ws2812_get_brightness(void)
{
    return s_brightness;
}

/**
 * @brief 构建字节到 4 SPI 字节的编码查找表（1->0xE，0->0x8）。
 */
static void ws_build_lut(void)
{
    uint32_t b;

    for (b = 0; b < 256; b++) {
        uint32_t acc = 0;
        uint32_t i;

        for (i = 0; i < 8; i++) {
            acc = (acc << 4) | (((b >> (7 - i)) & 1U) ? 0xEU : 0x8U);
        }
        s_lut[b][0] = (uint8_t)(acc >> 24);
        s_lut[b][1] = (uint8_t)(acc >> 16);
        s_lut[b][2] = (uint8_t)(acc >> 8);
        s_lut[b][3] = (uint8_t)acc;
    }
}

/**
 * @brief 配置 SPI 帧格式：CPOL0/CPHA0、MSB、1 字节宽、软件 NSS。
 */
static void ws_apply_frame_config(void)
{
    qosa_uint32_t mode  = QOSA_SPI_CLK_CPOL0_CPHA0;
    qosa_uint32_t order = QOSA_SPI_MSB_FIRST;
    qosa_uint32_t width = QOSA_SPI_WIDTH_1_BYTES;
    qosa_uint32_t nss   = QOSA_SPI_NSS_MASTER_SOFTWARE;

    (void)qosa_spi_ioctl(WS2812_SPI_PORT, QOSA_SPI_IOCTL_SET_CLK_POLARITY_PHASE, &mode);
    (void)qosa_spi_ioctl(WS2812_SPI_PORT, QOSA_SPI_IOCTL_SET_BIT_ORDER, &order);
    (void)qosa_spi_ioctl(WS2812_SPI_PORT, QOSA_SPI_IOCTL_SET_DATA_WIDTH, &width);
    (void)qosa_spi_ioctl(WS2812_SPI_PORT, QOSA_SPI_IOCTL_SET_NSS_MODE, &nss);
}

/**
 * @brief 数据引脚复用为 SPI MOSI 并拉满驱动能力（长走线边沿更干净）。
 *
 * @return true 表示成功，false 表示复用失败。
 */
static bool ws_mux_pin(void)
{
    pinctrl_option_t opt;

    if (qosa_pin_set_func((qosa_pin_num_e)WS2812_DATA_PIN, WS2812_DATA_FUNC) != QOSA_PINCTRL_SUCCESS) {
        QLOGE("[tree] ws2812: pin %d func %d mux failed", WS2812_DATA_PIN, WS2812_DATA_FUNC);
        return false;
    }
    memset(&opt, 0, sizeof(opt));
    opt.func = WS2812_DATA_FUNC;
    opt.pull = QOSA_PIN_PULL_NONE;
    opt.driver = QOSA_PIN_DRIVE_LEVEL_7;
    opt.smit = 0;
    if (qosa_pinctrl_set_option((qosa_pin_num_e)WS2812_DATA_PIN, opt) != QOSA_PINCTRL_SUCCESS) {
        QLOGW("[tree] ws2812: pin drive config failed");
    }
    return true;
}

/**
 * @brief 发送前校验引脚复用未被平台子系统抢走，被改则恢复。
 */
static void ws_ensure_pinmux(void)
{
    qosa_uint8_t func = 0xFF;

    if (qosa_pin_get_func((qosa_pin_num_e)WS2812_DATA_PIN, &func) == QOSA_PINCTRL_SUCCESS &&
        func != WS2812_DATA_FUNC) {
        QLOGW("[tree] ws2812: pin remuxed %d -> restore %d", (int)func, WS2812_DATA_FUNC);
        (void)qosa_pin_set_func((qosa_pin_num_e)WS2812_DATA_PIN, WS2812_DATA_FUNC);
    }
}

/**
 * @brief 关闭（若已开）并重新初始化 SPI 端口。
 *
 * @return true 表示成功，false 表示引脚复用或端口初始化失败。
 */
static bool ws_spi_reopen(void)
{
    if (s_port_open) {
        (void)qosa_spi_deinit(WS2812_SPI_PORT);
        s_port_open = false;
    }
    if (!ws_mux_pin()) {
        return false;
    }
    if (qosa_spi_init(WS2812_SPI_PORT, QOSA_SPI_TRANSMIT_DMA, WS2812_SPI_CLK) != QOSA_SPI_SUCCESS) {
        return false;
    }
    s_port_open = true;
    ws_apply_frame_config();
    return true;
}

/**
 * @brief 发送帧缓冲，失败时重开端口重试一次。
 *
 * @param phase 错误日志中的调用阶段标签。
 * @return true 表示发送成功（含重试成功）。
 */
static bool ws_spi_send(const char *phase)
{
    ws_ensure_pinmux();
    if (qosa_spi_write(WS2812_SPI_PORT, s_frame, WS_FRAME_SIZE) == QOSA_SPI_SUCCESS) {
        return true;
    }
    QLOGE("[tree] ws2812: spi write failed (%s), reopening", phase);
    if (!ws_spi_reopen()) {
        QLOGE("[tree] ws2812: spi reopen failed (%s)", phase);
        return false;
    }
    if (qosa_spi_write(WS2812_SPI_PORT, s_frame, WS_FRAME_SIZE) != QOSA_SPI_SUCCESS) {
        QLOGE("[tree] ws2812: spi retry failed (%s)", phase);
        return false;
    }
    QLOGI("[tree] ws2812: spi recovered (%s)", phase);
    return true;
}

/**
 * @brief 初始化灯带驱动：互斥锁、编码表、引脚复用+驱动能力、SPI 端口、复位帧。
 *
 * 幂等。
 *
 * @return true 表示就绪，false 表示任一步失败（已打印错误日志）。
 */
bool ws2812_init(void)
{
    if (s_ready) {
        return true;
    }
    if (s_lock == QOSA_NULL && qosa_mutex_create(&s_lock) != QOSA_OK) {
        QLOGE("[tree] ws2812: mutex create failed");
        return false;
    }
    ws_build_lut();
    memset(s_frame, 0, sizeof(s_frame));
    if (!ws_spi_reopen()) {
        QLOGE("[tree] ws2812: spi init failed");
        return false;
    }
    s_ready = true;
    if (!ws_spi_send("init-reset")) {
        s_ready = false;
        return false;
    }
    QLOGI("[tree] ws2812: ready pin=%d func=%d leds=%u frame=%uB",
          WS2812_DATA_PIN, WS2812_DATA_FUNC, (unsigned int)WS2812_LED_COUNT,
          (unsigned int)WS_FRAME_SIZE);
    return true;
}

/**
 * @brief 发送一帧 RGB 数据（内部转 GRB 并 4bit 编码，互斥保护）。
 *
 * @param rgb RGB888 数组，每灯 3 字节。
 * @param count 灯数，超过 WS2812_LED_COUNT 截断，不足补黑。
 * @return true 表示发送成功，false 表示未初始化/参数非法/SPI 失败。
 */
bool ws2812_show(const uint8_t *rgb, uint16_t count)
{
    uint32_t pos;
    uint16_t i;
    bool ok;

    if (!s_ready || rgb == QOSA_NULL) {
        return false;
    }
    if (count > WS2812_LED_COUNT) {
        count = WS2812_LED_COUNT;
    }
    qosa_mutex_lock(s_lock, QOSA_WAIT_FOREVER);

    memset(s_frame, 0, WS_RESET_BYTES);
    pos = WS_RESET_BYTES;
    for (i = 0; i < count; i++) {
        /* 输入 RGB，WS2812 线序 GRB */
        memcpy(&s_frame[pos], s_lut[rgb[i * 3 + 1]], 4); pos += 4;
        memcpy(&s_frame[pos], s_lut[rgb[i * 3 + 0]], 4); pos += 4;
        memcpy(&s_frame[pos], s_lut[rgb[i * 3 + 2]], 4); pos += 4;
    }
    /* 不足全量时剩余灯补黑，避免残留旧色 */
    if (count < WS2812_LED_COUNT) {
        memset(&s_frame[pos], 0, WS_RESET_BYTES + WS2812_LED_COUNT * WS_BYTES_PER_LED - pos);
    }
    ok = ws_spi_send("show");
    qosa_mutex_unlock(s_lock);
    return ok;
}

/**
 * @brief 灯带开关（线程安全）。灭转亮沿按 WS2812_CYCLE_ON_POWER 自动切换下一效果。
 *
 * @param on true 开，false 关。
 */
void ws2812_set_on(bool on)
{
#if WS2812_CYCLE_ON_POWER
    /* 灭->亮沿：自动切到下一效果（按键仍可随时手动切换） */
    if (on && !s_strip_on) {
        s_effect = (ws_effect_e)(((int)s_effect + 1) % (int)WS_EFFECT_MAX);
        if (LOG_WS2812_ENABLE) {
            static const char *const names[] = {"rainbow", "chase", "blink",
                                                "breathing", "comet", "candycane"};

            QLOGI("[tree] ws2812: power-on cycle -> %s", names[s_effect]);
        }
    }
#endif
    s_strip_on = on;
    if (LOG_WS2812_ENABLE) {
        QLOGI("[tree] ws2812: %s", on ? "on" : "off");
    }
}

/**
 * @brief 查询灯带当前开关状态。
 *
 * @return true 表示开。
 */
bool ws2812_is_on(void)
{
    return s_strip_on;
}

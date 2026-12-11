#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "qosa_def.h"
#include "qosa_sys.h"
#include "qosa_rtc.h"
#include "qosa_gpio.h"
#include "qosa_pinctrl.h"
#include "qosa_log.h"
#include "qosa_dev_eigen.h"
#include "qosa_spi.h"
#include "qosa_pwm.h"
#include "lcd.h"
#include "config.h"
#include "font.h"
#include "tree_img.h"
#include "snowflake_img.h"

#define QOS_LOG_TAG LOG_TAG_DEMO

/* ============================================================
 * 雪花动画可调参数（集中在此，便于修改）
 * ============================================================ */
#define SNOW_FRAME_MS       150U  /* 帧生成间隔(ms)：越小动画越快 */
#define SNOW_MAX_FLAKES     90U   /* 小雪点最大同屏数量 */
#define SNOW_STEP_PX        1U    /* 小雪点每帧下落像素数 */
#define SNOW_SPAWN_PCT      45U   /* 每帧生成新小雪点的概率(%) */
#define BIG_FLAKE_MAX       4U    /* 大雪花(9x9)最大同屏数量 */
#define BIG_FLAKE_SPAWN_PCT 10U   /* 每帧生成新大雪花的概率(%) */
#define SNOW_SPAWN_TRIES    1U    /* 生成时防重叠的随机重试次数 */
#define SNOW_GAP_PX         2U    /* 雪之间的最小间隙(px) */

static qosa_gpio_num_e s_gpio_dc;
static qosa_gpio_num_e s_gpio_rst;
static bool s_lcd_ready = false;
static bool s_bl_ready = false;
static bool s_display_on = false;
static uint8_t s_tx_buf[LCD_TX_BUF_SIZE];
/* 字符展开缓冲放静态区，避免占用任务栈（与 s_tx_buf 一样非线程安全，
 * 约定 LCD 绘制只在一个任务里进行） */
static uint16_t s_char_buf[FONT_MAX_WIDTH * 32]; /* 最大字模：32宽x32高标题 */

/**
 * @brief 通过 SPI 轮询方式发送一段原始字节。
 *
 * @param data 待发送数据首地址，不可为空。
 * @param len 待发送字节数。
 * @return true 表示发送成功，false 表示 SPI 写入失败（已打印错误日志）。
 */
/* 发送前确认 RST 引脚(66)仍为 GPIO 复用。
 * 已确认根因：qosa_spi_init(SPI0)（灯带）会把 66 号复用为 SPI0_SSn0，
 * 抢走 LCD RST 的 GPIO8 功能使面板处于复位态而黑屏。
 * SPI0/SPI1 控制器本身独立，无需重申时钟/帧格式，只校验并恢复引脚复用。 */
static void lcd_ensure_rst_pinmux(void)
{
    qosa_uint8_t func = 0xFF;

    if (qosa_pin_get_func((qosa_pin_num_e)LCD_RST_PIN, &func) == QOSA_PINCTRL_SUCCESS &&
        func != LCD_RST_PIN_FUNC) {
        QLOGW("[tree] lcd: RST pin %d remuxed to %d, restore %d",
              LCD_RST_PIN, (int)func, LCD_RST_PIN_FUNC);
        (void)qosa_pin_set_func(LCD_RST_PIN, LCD_RST_PIN_FUNC);
        /* 复用恢复后确保 RST 输出高（非复位态） */
        (void)qosa_gpio_set_level(s_gpio_rst, QOSA_GPIO_LEVEL_HIGH);
    }
}

/**
 * @brief 通过 SPI 发送一段字节，发送前校验并恢复 RST 引脚 GPIO 复用。
 *
 * @param data 待发送数据首地址。
 * @param len 字节数。
 * @return true 表示发送成功，false 表示 SPI 写入失败（已打印错误日志）。
 */
static bool lcd_spi_send(const uint8_t *data, uint32_t len)
{
    lcd_ensure_rst_pinmux();
    if (qosa_spi_write(LCD_SPI_PORT, (void *)data, len) != QOSA_SPI_SUCCESS) {
        QLOGE("[tree] lcd: spi write %u bytes failed", (unsigned int)len);
        return false;
    }
    return true;
}

/**
 * @brief 向 ST7789 发送一条命令及其参数字节（硬件 CS）。
 *
 * 时序：DC 低发命令字节 -> DC 拉高发参数字节。
 * CS 由 SPI1 硬件 NSS 在每次 qosa_spi_write() 期间自动拉低、结束自动拉高；
 * ST7789 在 CS 上升沿锁存字节，DC 电平在两次写入之间切换即可。
 *
 * @param cmd 命令字节（如 0x2A 列地址设置）。
 * @param data 参数字节首地址，无参数时可为空。
 * @param len 参数字节数，0 表示只发命令。
 * @return true 表示命令与参数全部发送成功，false 表示任一 SPI 写入失败。
 */
static bool st7789_write(uint8_t cmd, const uint8_t *data, uint32_t len)
{
    bool ok;

    qosa_gpio_set_level(s_gpio_dc, QOSA_GPIO_LEVEL_LOW);
    ok = lcd_spi_send(&cmd, 1);
    qosa_gpio_set_level(s_gpio_dc, QOSA_GPIO_LEVEL_HIGH);
    if (ok && len > 0) {
        ok = lcd_spi_send(data, len);
    }
    return ok;
}

/**
 * @brief 设置绘图窗口并发送 RAMWR(0x2C)，进入像素接收状态。
 *
 * 坐标会叠加 config.h 中的 LCD_X_OFFSET / LCD_Y_OFFSET 面板偏移。
 * 成功返回时 DC 保持高，可直接连续发送像素字节（CS 由硬件按次自动控制）；
 * 发送完毕后调用 st7789_end_pixels() 结束本次传输。
 *
 * @param x0 窗口起始列（屏幕逻辑坐标，含端点）。
 * @param y0 窗口起始行（屏幕逻辑坐标，含端点）。
 * @param x1 窗口结束列（含端点）。
 * @param y1 窗口结束行（含端点）。
 * @return true 表示窗口设置成功、可发送像素；false 表示命令发送失败。
 */
static bool st7789_begin_pixels(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint16_t ox0 = x0 + LCD_X_OFFSET;
    uint16_t ox1 = x1 + LCD_X_OFFSET;
    uint16_t oy0 = y0 + LCD_Y_OFFSET;
    uint16_t oy1 = y1 + LCD_Y_OFFSET;
    uint8_t col[] = {(uint8_t)(ox0 >> 8), (uint8_t)ox0, (uint8_t)(ox1 >> 8), (uint8_t)ox1};
    uint8_t row[] = {(uint8_t)(oy0 >> 8), (uint8_t)oy0, (uint8_t)(oy1 >> 8), (uint8_t)oy1};
    uint8_t ramwr = 0x2C;

    if (!st7789_write(0x2A, col, sizeof(col)) || !st7789_write(0x2B, row, sizeof(row))) {
        return false;
    }
    qosa_gpio_set_level(s_gpio_dc, QOSA_GPIO_LEVEL_LOW);
    if (!lcd_spi_send(&ramwr, 1)) {
        return false;
    }
    qosa_gpio_set_level(s_gpio_dc, QOSA_GPIO_LEVEL_HIGH);
    return true;
}

/**
 * @brief 结束像素传输。
 *
 * 硬件 NSS 模式下 CS 已随最后一次 spi_write 自动拉高，
 * 保留此函数与 st7789_begin_pixels() 成对，便于将来切回软件 CS。
 */
static void st7789_end_pixels(void)
{
}

/**
 * @brief 执行 ST7789 硬件复位与寄存器初始化序列。
 *
 * 序列取自 Waveshare Arduino 示例（LCD_Driver.cpp）：
 * 复位 -> 扫描方向/像素格式 ->  porch/_gate/VCOM/电压/gamma 等寄存器
 * -> 反显开(0x21) -> 退出睡眠(0x11)。
 * 显示开(0x29)故意不在此发送，推迟到 lcd_display_on()，避免上电显示随机 GRAM。
 *
 * @return true 表示全部寄存器写入成功，false 表示任一写入失败。
 */
static bool st7789_init(void)
{
    static const uint8_t madctl[] = {LCD_MADCTL};
    static const uint8_t colmod[] = {0x05};
    static const uint8_t b2[] = {0x0B, 0x0B, 0x00, 0x33, 0x35};
    static const uint8_t b7[] = {0x11};
    static const uint8_t bb[] = {0x35};
    static const uint8_t c0[] = {0x2C};
    static const uint8_t c2[] = {0x01};
    static const uint8_t c3[] = {0x0D};
    static const uint8_t c4[] = {0x20};
    static const uint8_t c6[] = {0x13};
    static const uint8_t d0[] = {0xA4, 0xA1};
    static const uint8_t d6[] = {0xA1};
    static const uint8_t e0[] = {0xF0, 0x06, 0x0B, 0x0A, 0x09, 0x26, 0x29,
                                 0x33, 0x41, 0x18, 0x16, 0x15, 0x29, 0x2D};
    static const uint8_t e1[] = {0xF0, 0x04, 0x08, 0x08, 0x07, 0x03, 0x28,
                                 0x32, 0x40, 0x3B, 0x19, 0x18, 0x2A, 0x2E};
    bool ok = true;

    QLOGI("[tree] lcd: panel reset + init sequence start");
    qosa_task_sleep_ms(100); /* 复位前先留一段上电稳定时间 */
    qosa_gpio_set_level(s_gpio_rst, QOSA_GPIO_LEVEL_LOW);
    qosa_task_sleep_ms(LCD_RESET_LOW_MS);
    qosa_gpio_set_level(s_gpio_rst, QOSA_GPIO_LEVEL_HIGH);
    qosa_task_sleep_ms(LCD_RESET_RECOVERY_MS);

    ok = ok && st7789_write(0x36, madctl, sizeof(madctl));
    ok = ok && st7789_write(0x3A, colmod, sizeof(colmod));
    ok = ok && st7789_write(0xB2, b2, sizeof(b2));
    ok = ok && st7789_write(0xB7, b7, sizeof(b7));
    ok = ok && st7789_write(0xBB, bb, sizeof(bb));
    ok = ok && st7789_write(0xC0, c0, sizeof(c0));
    ok = ok && st7789_write(0xC2, c2, sizeof(c2));
    ok = ok && st7789_write(0xC3, c3, sizeof(c3));
    ok = ok && st7789_write(0xC4, c4, sizeof(c4));
    ok = ok && st7789_write(0xC6, c6, sizeof(c6));
    ok = ok && st7789_write(0xD0, d0, sizeof(d0));
    ok = ok && st7789_write(0xD6, d6, sizeof(d6));
    ok = ok && st7789_write(0xE0, e0, sizeof(e0));
    ok = ok && st7789_write(0xE1, e1, sizeof(e1));
    ok = ok && st7789_write(0x21, QOSA_NULL, 0); /* 显示反色开（该面板需要） */
    ok = ok && st7789_write(0x11, QOSA_NULL, 0); /* 退出睡眠 */
    if (!ok) {
        return false;
    }
    /* 显示开(0x29)推迟到 lcd_display_on()，避免显示随机 GRAM 内容 */
    qosa_task_sleep_ms(120);
    QLOGI("[tree] lcd: panel init sequence done (madctl=0x%02x)", (unsigned int)LCD_MADCTL);
    return true;
}

/**
 * @brief 设置物理引脚的复用功能号。
 *
 * @param pin 物理引脚号（见 config.h 中 LCD_*_PIN）。
 * @param func 功能号（0=GPIO，1=SPI1，5=PWM0 等，见 config.h 中 LCD_*_PIN_FUNC）。
 * @return true 表示设置成功，false 表示失败（已打印错误日志）。
 */
static bool lcd_set_pin_func(uint8_t pin, uint8_t func)
{
    if (qosa_pin_set_func(pin, func) != QOSA_PINCTRL_SUCCESS) {
        QLOGE("[tree] lcd: pin %d func %d set failed", (int)pin, (int)func);
        return false;
    }
    return true;
}

/**
 * @brief 将物理引脚初始化为推挽输出 GPIO，并记录其 GPIO 编号。
 *
 * 通过 qosa_get_pin_default_cfg() 把物理引脚号换算成 GPIO 编号，
 * 初始电平为高（RST 空闲态为高）。
 *
 * @param pin 物理引脚号。
 * @param gpio 输出参数，成功时写入对应的 GPIO 编号。
 * @param name 引脚名称字符串，仅用于错误日志（如 "CS"）。
 * @return true 表示查询与初始化均成功，false 表示任一步失败。
 */
static bool lcd_output_gpio(uint8_t pin, qosa_gpio_num_e *gpio, const char *name)
{
    qosa_pin_cfg_t pin_cfg;

    if (qosa_get_pin_default_cfg((qosa_uint8_t)pin, &pin_cfg) != QOSA_GPIO_SUCCESS) {
        QLOGE("[tree] lcd: %s pin %d lookup failed", name, (int)pin);
        return false;
    }
    *gpio = (qosa_gpio_num_e)pin_cfg.gpio_num;
    if (qosa_gpio_init(*gpio, QOSA_GPIO_DIRECTION_OUTPUT, QOSA_GPIO_PULL_NONE,
                       QOSA_GPIO_LEVEL_HIGH) != QOSA_GPIO_SUCCESS) {
        QLOGE("[tree] lcd: %s gpio %d init failed", name, (int)*gpio);
        return false;
    }
    return true;
}

/**
 * @brief 初始化 LCD 使用的 SPI 控制器。
 *
 * 配置为：主机发送轮询模式、LCD_SPI_CLK 速率、CPOL0/CPHA0、硬件 NSS
 * （片选由 SPI1_CS 引脚随每次写入自动控制）。
 *
 * @return true 表示 SPI 初始化与两项 ioctl 配置全部成功，false 表示任一步失败。
 */
static bool lcd_spi_init(void)
{
    qosa_spi_frame_format_e mode = QOSA_SPI_CLK_CPOL0_CPHA0;
    qosa_spi_nss_mode_e nss = QOSA_SPI_NSS_MASTER_HARDWARE;
    int ret;

    ret = qosa_spi_init(LCD_SPI_PORT, QOSA_SPI_TRANSMIT_POLLING, LCD_SPI_CLK);
    if (ret != QOSA_SPI_SUCCESS) {
        QLOGE("[tree] lcd: spi init failed: 0x%x", (unsigned int)ret);
        return false;
    }
    ret = qosa_spi_ioctl(LCD_SPI_PORT, QOSA_SPI_IOCTL_SET_CLK_POLARITY_PHASE, &mode);
    if (ret != QOSA_SPI_SUCCESS) {
        QLOGE("[tree] lcd: spi set mode failed: 0x%x", (unsigned int)ret);
        return false;
    }
    ret = qosa_spi_ioctl(LCD_SPI_PORT, QOSA_SPI_IOCTL_SET_NSS_MODE, &nss);
    if (ret != QOSA_SPI_SUCCESS) {
        QLOGE("[tree] lcd: spi set nss failed: 0x%x", (unsigned int)ret);
        return false;
    }
    QLOGI("[tree] lcd: SPI ready (polling, CPOL0/CPHA0, hardware NSS)");
    return true;
}

/**
 * @brief 配置背光 PWM 通道并保持熄灭。
 *
 * 按 config.h 的时钟源/分频/周期配置 PWM（默认 1 kHz），
 * 初始占空比为 0 且立即 disable，保证初始化阶段背光不亮。
 *
 * @return true 表示 PWM 配置成功，false 表示配置失败（已打印错误日志）。
 */
static bool lcd_backlight_init(void)
{
    qosa_pwm_info_t info = {0};

    info.high_one_cycle_duration = 0;
    info.total_one_cycle_duration = LCD_BL_PWM_PERIOD;
    info.pwm_psc = LCD_BL_PWM_PSC;
    info.clk_src = LCD_BL_PWM_CLK_SRC;
    if (qosa_pwm_config(LCD_BL_PWM_SEL, &info) != QOSA_PWM_SUCESS) {
        QLOGE("[tree] lcd: backlight PWM%d config failed", LCD_BL_PWM_SEL);
        return false;
    }
    (void)qosa_pwm_disable(LCD_BL_PWM_SEL);
    QLOGI("[tree] lcd: backlight PWM%d ready (psc=%d period=%d)", LCD_BL_PWM_SEL, LCD_BL_PWM_PSC, LCD_BL_PWM_PERIOD);
    return true;
}

/**
 * @brief 初始化 LCD 模块：电压域、引脚复用、控制 GPIO、背光 PWM、SPI 与面板。
 *
 * 完成后显示与背光均保持关闭，先画首帧再调 lcd_display_on()
 * 或 lcd_set_backlight() 点亮，避免显示随机 GRAM。可重复调用（幂等）。
 * 背光 PWM 配置失败不阻断初始化（仅背光不可用）。
 *
 * @return true 表示 LCD 已就绪（或此前已就绪），false 表示关键步骤失败。
 */
bool lcd_init(void)
{
    if (s_lcd_ready) {
        return true;
    }

    /* ST7789 模块为 3.3V 逻辑电平，切换模块 GPIO 电源域 */
    if (qosa_gpio_set_voltage(VOL_3_30V) != QOSA_GPIO_SUCCESS) {
        QLOGW("[tree] lcd: set GPIO voltage 3.3V failed");
    }

    if (!lcd_set_pin_func(LCD_SCLK_PIN, LCD_SCLK_PIN_FUNC) ||
        !lcd_set_pin_func(LCD_MOSI_PIN, LCD_MOSI_PIN_FUNC) ||
        !lcd_set_pin_func(LCD_CS_PIN, LCD_CS_PIN_FUNC) ||
        !lcd_set_pin_func(LCD_DC_PIN, LCD_DC_PIN_FUNC) ||
        !lcd_set_pin_func(LCD_RST_PIN, LCD_RST_PIN_FUNC) ||
        !lcd_set_pin_func(LCD_BL_PIN, LCD_BL_PIN_FUNC)) {
        return false;
    }

    if (!lcd_output_gpio(LCD_DC_PIN, &s_gpio_dc, "DC") ||
        !lcd_output_gpio(LCD_RST_PIN, &s_gpio_rst, "RST")) {
        return false;
    }
    QLOGI("[tree] lcd: gpio ready dc=%d rst=%d (CS=SPI1 hardware)", (int)s_gpio_dc, (int)s_gpio_rst);

    s_bl_ready = lcd_backlight_init();

    if (!lcd_spi_init()) {
        return false;
    }
    if (!st7789_init()) {
        QLOGE("[tree] lcd: ST7789 init sequence failed");
        return false;
    }

    s_lcd_ready = true;
    QLOGI("[tree] lcd: ready %dx%d offset=(%d,%d)", LCD_WIDTH, LCD_HEIGHT, LCD_X_OFFSET, LCD_Y_OFFSET);
    return true;
}

/**
 * @brief 打开显示（发送 0x29），不影响背光亮度。
 *
 * 未初始化或已处于显示开状态时为空操作；失败会打印错误日志。
 */
void lcd_display_on(void)
{
    if (s_lcd_ready && !s_display_on) {
        s_display_on = st7789_write(0x29, QOSA_NULL, 0);
        if (s_display_on) {
            QLOGI("[tree] lcd: display on");
        } else {
            QLOGE("[tree] lcd: display on failed");
        }
    }
}

/**
 * @brief 关闭显示（发送 0x28），不影响背光 PWM 状态。
 *
 * 未初始化或已处于显示关状态时为空操作；失败会打印错误日志。
 */
void lcd_display_off(void)
{
    if (s_lcd_ready && s_display_on) {
        if (st7789_write(0x28, QOSA_NULL, 0)) {
            s_display_on = false;
            QLOGI("[tree] lcd: display off");
        } else {
            QLOGE("[tree] lcd: display off failed");
        }
    }
}

/**
 * @brief 设置背光亮度百分比。
 *
 * 首次传入非零值时会自动打开显示（防花屏时序）。
 * 背光 PWM 初始化失败时仅执行显示开逻辑，亮度设置被忽略。
 *
 * @param percent 亮度百分比，0=熄灭，100=最亮；大于 100 按 100 处理。
 */
void lcd_set_backlight(uint8_t percent)
{
    if (percent > 0) {
        lcd_display_on();
    }
    if (!s_bl_ready) {
        return;
    }
    if (percent > 100) {
        percent = 100;
    }
    if (LOG_LCD_ENABLE) QLOGI("[tree] lcd: backlight %u%%", (unsigned int)percent);
    if (percent == 0) {
        (void)qosa_pwm_disable(LCD_BL_PWM_SEL);
    } else {
        (void)qosa_pwm_enable(LCD_BL_PWM_SEL, (qosa_uint32_t)percent * LCD_BL_PWM_PERIOD / 100U);
    }
}

/**
 * @brief 将一块 RGB565 像素数据写入屏幕指定矩形区域。
 *
 * 像素按行优先排列（第 0 行在前），发送时转换为高字节在前的
 * ST7789 线序，并按 LCD_TX_BUF_SIZE 分块经 SPI 发送。
 *
 * @param x 区域左上角列坐标（屏幕逻辑坐标）。
 * @param y 区域左上角行坐标（屏幕逻辑坐标）。
 * @param w 区域宽度（像素），必须非零且 x+w 不超过 LCD_WIDTH。
 * @param h 区域高度（像素），必须非零且 y+h 不超过 LCD_HEIGHT。
 * @param pixels RGB565 像素数组，长度至少 w*h，不可为空。
 * @return true 表示全部像素发送成功；false 表示未初始化、参数非法或 SPI 失败。
 */
bool lcd_draw(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *pixels)
{
    uint32_t total;
    uint32_t done = 0;
    bool ok = true;
    qosa_time_t start_ms = 0;

    if (!s_lcd_ready || pixels == QOSA_NULL || w == 0 || h == 0 ||
        x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
        if (LOG_LCD_ENABLE) {
            QLOGW("[tree] lcd: draw rejected (ready=%d x=%u y=%u w=%u h=%u)",
                  (int)s_lcd_ready, (unsigned int)x, (unsigned int)y,
                  (unsigned int)w, (unsigned int)h);
        }
        return false;
    }
    if (LOG_LCD_ENABLE) {
        start_ms = qosa_get_system_time_milliseconds();
        QLOGD("[tree] lcd: draw (%u,%u) %ux%u start", (unsigned int)x, (unsigned int)y,
          (unsigned int)w, (unsigned int)h);
    }
    if (!st7789_begin_pixels(x, y, x + w - 1, y + h - 1)) {
        QLOGE("[tree] lcd: draw set window failed");
        return false;
    }
    total = (uint32_t)w * h;
    while (ok && done < total) {
        uint32_t n = total - done;
        uint32_t i;

        if (n > LCD_TX_BUF_SIZE / 2) {
            n = LCD_TX_BUF_SIZE / 2;
        }
        /* ST7789 要求 RGB565 高字节在前 */
        for (i = 0; i < n; i++) {
            s_tx_buf[2 * i] = (uint8_t)(pixels[done + i] >> 8);
            s_tx_buf[2 * i + 1] = (uint8_t)pixels[done + i];
        }
        ok = lcd_spi_send(s_tx_buf, n * 2);
        done += n;
    }
    st7789_end_pixels();
    if (ok) {
        if (LOG_LCD_ENABLE) {
            QLOGD("[tree] lcd: refresh %u px done in %u ms", (unsigned int)total,
                  (unsigned int)(qosa_get_system_time_milliseconds() - start_ms));
        }
    } else {
        QLOGE("[tree] lcd: refresh failed after %u/%u px", (unsigned int)done, (unsigned int)total);
    }
    return ok;
}

/**
 * @brief 用单一 RGB565 颜色填充屏幕指定矩形区域。
 *
 * 发送缓冲只需按目标色填充一次，随后按块重复发送，无需调用方提供像素数组。
 *
 * @param x 区域左上角列坐标（屏幕逻辑坐标）。
 * @param y 区域左上角行坐标（屏幕逻辑坐标）。
 * @param w 区域宽度（像素），必须非零且 x+w 不超过 LCD_WIDTH。
 * @param h 区域高度（像素），必须非零且 y+h 不超过 LCD_HEIGHT。
 * @param color RGB565 颜色值（如 0xF800 红、0x07E0 绿、0x001F 蓝）。
 * @return true 表示填充完成；false 表示未初始化、参数非法或 SPI 失败。
 */
bool lcd_fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t total;
    uint32_t done = 0;
    bool ok = true;
    uint32_t i;
    qosa_time_t start_ms;

    if (!s_lcd_ready || w == 0 || h == 0 ||
        x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
        if (LOG_LCD_ENABLE) {
            QLOGW("[tree] lcd: fill rejected (ready=%d x=%u y=%u w=%u h=%u)",
                  (int)s_lcd_ready, (unsigned int)x, (unsigned int)y,
                  (unsigned int)w, (unsigned int)h);
        }
        return false;
    }
    start_ms = qosa_get_system_time_milliseconds();
    if (LOG_LCD_ENABLE) {
        QLOGD("[tree] lcd: fill (%u,%u) %ux%u color=0x%04x start", (unsigned int)x, (unsigned int)y,
              (unsigned int)w, (unsigned int)h, (unsigned int)color);
    }
    if (!st7789_begin_pixels(x, y, x + w - 1, y + h - 1)) {
        QLOGE("[tree] lcd: fill set window failed");
        return false;
    }
    for (i = 0; i < LCD_TX_BUF_SIZE / 2; i++) {
        s_tx_buf[2 * i] = (uint8_t)(color >> 8);
        s_tx_buf[2 * i + 1] = (uint8_t)color;
    }
    total = (uint32_t)w * h;
    while (ok && done < total) {
        uint32_t n = total - done;

        if (n > LCD_TX_BUF_SIZE / 2) {
            n = LCD_TX_BUF_SIZE / 2;
        }
        ok = lcd_spi_send(s_tx_buf, n * 2);
        done += n;
    }
    st7789_end_pixels();
    if (ok) {
        if (LOG_LCD_ENABLE) {
            QLOGD("[tree] lcd: refresh %u px done in %u ms", (unsigned int)total,
                  (unsigned int)(qosa_get_system_time_milliseconds() - start_ms));
        }
    } else {
        QLOGE("[tree] lcd: refresh failed after %u/%u px", (unsigned int)done, (unsigned int)total);
    }
    return ok;
}

/**
 * @brief 用单一颜色填充整个屏幕（清屏）。
 *
 * 等价于 lcd_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, color)。
 *
 * @param color RGB565 颜色值，传 0x0000 即清为黑屏。
 * @return true 表示清屏完成；false 表示未初始化或 SPI 失败。
 */
bool lcd_clear(uint16_t color)
{
    return lcd_fill(0, 0, LCD_WIDTH, LCD_HEIGHT, color);
}

/**
 * @brief 在 (x,y) 处绘制一个字符（高 24，宽随字模：汉字 24 / 数字 12）。
 *
 * 查字库取点阵，逐像素展开为 RGB565（静态缓冲，不占任务栈）后调 lcd_draw 发送。
 *
 * @param x 字符左上角列坐标。
 * @param y 字符左上角行坐标。
 * @param ch Unicode 码点。
 * @param fg 前景色（笔画）。
 * @param bg 背景色。
 * @return true 表示绘制成功；false 表示字库未收录、参数非法或 SPI 失败。
 */
bool lcd_draw_char(uint16_t x, uint16_t y, uint32_t ch, uint16_t fg, uint16_t bg)
{
    const font_glyph_t *glyph = font_get(ch);
    uint32_t width;
    uint32_t row_bytes;
    uint32_t i;

    if (glyph == QOSA_NULL) {
        if (LOG_LCD_ENABLE) QLOGW("[tree] lcd: glyph U+%04X not in font", (unsigned int)ch);
        return false;
    }
    width = glyph->width;
    row_bytes = (width + 7) / 8;
    for (i = 0; i < width * glyph->height; i++) {
        uint32_t row = i / width;
        uint32_t col = i % width;
        uint8_t bits = glyph->bitmap[row * row_bytes + (col >> 3)];
        s_char_buf[i] = (bits & (0x80U >> (col & 7))) ? fg : bg;
    }
    return lcd_draw(x, y, (uint16_t)width, glyph->height, s_char_buf);
}

/**
 * @brief 解码 UTF-8 序列中的一个码点。
 *
 * @param s 指向序列首字节。
 * @param cp 输出参数，解码出的 Unicode 码点。
 * @return 该码点占用的字节数；非法序列返回 1（按单字节跳过）。
 */
static uint32_t utf8_next(const char *s, uint32_t *cp)
{
    const uint8_t *p = (const uint8_t *)s;

    if (p[0] < 0x80) {
        *cp = p[0];
        return 1;
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        return 2;
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        return 3;
    }
    if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
              ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
        return 4;
    }
    *cp = p[0];
    return 1;
}

/**
 * @brief 从 (x,y) 起绘制一行 UTF-8 字符串，按各字模实际宽度步进。
 *
 * 汉字/符号步进 24，数字/横杠步进 12（紧凑无空隙）。
 * 未收录字符以空格显示并打印警告；超出右边界停止并返回 false。
 *
 * @param x 起始列坐标。
 * @param y 起始行坐标。
 * @param utf8 UTF-8 字符串。
 * @param fg 前景色。
 * @param bg 背景色。
 * @return true 表示整行绘制成功；false 表示任一字符 SPI 失败或越界。
 */
bool lcd_draw_string(uint16_t x, uint16_t y, const char *utf8, uint16_t fg, uint16_t bg)
{
    const char *s = utf8;
    uint16_t cx = x;
    bool ok = true;

    if (utf8 == QOSA_NULL) {
        return false;
    }
    while (*s != '\0') {
        uint32_t cp;
        const font_glyph_t *glyph;
        uint16_t w;

        s += utf8_next(s, &cp);
        glyph = font_get(cp);
        w = (glyph != QOSA_NULL) ? glyph->width : FONT_MAX_WIDTH;
        if (cx + w > LCD_WIDTH) {
            if (LOG_LCD_ENABLE) QLOGW("[tree] lcd: string clipped at x=%u", (unsigned int)cx);
            return false;
        }
        if (!lcd_draw_char(cx, y, cp, fg, bg)) {
            /* 未收录字符用空格占位，保持排版；SPI 失败则中止 */
            if (glyph == QOSA_NULL) {
                ok = lcd_draw_char(cx, y, ' ', fg, bg) && ok;
            } else {
                return false;
            }
        }
        cx += w;
    }
    return ok;
}
/**
 * @brief 计算 UTF-8 字符串按当前字库渲染的像素宽度（比例字宽累加）。
 *
 * @param utf8 UTF-8 字符串，空指针按 0 处理。
 * @return 像素宽度；未收录字符按空格宽计。
 */
uint16_t lcd_string_width(const char *utf8)
{
    const char *s = utf8;
    uint16_t w = 0;

    if (utf8 == QOSA_NULL) {
        return 0;
    }
    while (*s != '\0') {
        uint32_t cp;
        const font_glyph_t *glyph;

        s += utf8_next(s, &cp);
        glyph = font_get(cp);
        w += (glyph != QOSA_NULL) ? glyph->width : font_get(' ')->width;
    }
    return w;
}

/**
 * @brief 用 28 高标题字模绘制一行 ASCII 文本（仅标题所需字符）。
 *
 * @param x 起始列。
 * @param y 起始行。
 * @param text ASCII 文本。
 * @param fg 前景色。
 * @param bg 背景色。
 * @return true 表示全部绘制成功；false 表示字模缺失或越界/失败。
 */
static bool lcd_draw_title(uint16_t x, uint16_t y, const char *text, uint16_t fg, uint16_t bg)
{
    uint16_t cx = x;

    while (*text != '\0') {
        const font_glyph_t *glyph = font28_get((uint8_t)*text);
        uint32_t width;
        uint32_t row_bytes;
        uint32_t i;

        if (glyph == QOSA_NULL) {
            if (LOG_LCD_ENABLE) QLOGW("[tree] lcd: title glyph '%c' missing", *text);
            return false;
        }
        width = glyph->width;
        row_bytes = (width + 7) / 8;
        for (i = 0; i < width * glyph->height; i++) {
            uint32_t row = i / width;
            uint32_t col = i % width;
            uint8_t bits = glyph->bitmap[row * row_bytes + (col >> 3)];
            s_char_buf[i] = (bits & (0x80U >> (col & 7))) ? fg : bg;
        }
        if (!lcd_draw(cx, y, (uint16_t)width, glyph->height, s_char_buf)) {
            return false;
        }
        cx += (uint16_t)width;
        text++;
    }
    return true;
}

/**
 * @brief 计算 32 高标题文本的渲染宽度。
 *
 * @param text ASCII 标题文本。
 * @return 像素宽度。
 */
static uint16_t lcd_title_width(const char *text)
{
    uint16_t w = 0;

    while (*text != '\0') {
        const font_glyph_t *glyph = font28_get((uint8_t)*text);

        w += (glyph != QOSA_NULL) ? glyph->width : 0;
        text++;
    }
    return w;
}

/**
 * @brief 绘制任意尺寸单色位图（行优先，每行 (w+7)/8 字节，MSB 为最左像素）。
 *
 * 逐行展开为 RGB565 发送，复用静态字符缓冲（单任务绘制约定）。
 *
 * @param x 左上角列坐标。
 * @param y 左上角行坐标。
 * @param w 位图宽（像素），不超过 FONT_MAX_WIDTH * FONT_HEIGHT 缓冲上限/行。
 * @param h 位图高（像素）。
 * @param bitmap 位图数据，h * ((w+7)/8) 字节。
 * @param fg 前景色（置位像素）。
 * @param bg 背景色。
 * @return true 表示绘制成功；false 表示参数非法或 SPI 失败。
 */
bool lcd_draw_bitmap(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                     const uint8_t *bitmap, uint16_t fg, uint16_t bg)
{
    uint16_t row_bytes = (w + 7) / 8;
    uint16_t row;
    uint16_t col;

    if (bitmap == QOSA_NULL || w == 0 || h == 0 || w > FONT_MAX_WIDTH * 32) {
        return false;
    }
    for (row = 0; row < h; row++) {
        const uint8_t *src = bitmap + (uint32_t)row * row_bytes;

        for (col = 0; col < w; col++) {
            s_char_buf[col] = (src[col >> 3] & (0x80U >> (col & 7))) ? fg : bg;
        }
        if (!lcd_draw(x, y + row, w, 1, s_char_buf)) {
            return false;
        }
    }
    return true;
}

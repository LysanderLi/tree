/*
 * 功能测试入口：五个独立测试各由 config.h 宏开关控制，可单独打开。
 * 每个测试一个任务，关键日志统一 [tree] 前缀便于过滤。
 *   TEST_STRIP_ENABLE  灯带点亮测试（TEST_STRIP_START/END 指定范围）
 *   TEST_LIGHT_ENABLE  光敏数据读取测试
 *   TEST_PIR_ENABLE    人体感应触发测试
 *   TEST_LCD_ENABLE    LCD 页面显示测试
 *   TEST_AHT20_ENABLE  温湿度数据读取测试
 */
#include "qosa_def.h"
#include "qosa_sys.h"
#include "qosa_log.h"
#include "qosa_dev_eigen.h"

#include "config.h"
#include <string.h>
#include "ws2812.h"
#include "light_sensor.h"
#include "pir_sensor.h"
#include "lcd.h"
#include "font.h"
#include "aht20.h"
#include "unirtos_app_init_registry.h"

#define QOS_LOG_TAG LOG_TAG_DEMO

#define TEST_TASK_STACK_SIZE 4096U

/* ============================================================
 * 测试 1：灯带点亮（范围可配，亮灭交替验证寻址）
 * ============================================================ */
#if TEST_STRIP_ENABLE
static uint8_t s_strip_rgb[WS2812_LED_COUNT * 3];

/**
 * @brief 灯带测试任务：点亮 [TEST_STRIP_START, TEST_STRIP_END] 范围，
 *        范围外全黑；按 TEST_STRIP_BLINK_MS 亮灭交替（0=常亮）。
 *
 * @param argv 未使用。
 */
static void test_strip_task(void *argv)
{
    uint16_t start = TEST_STRIP_START;
    uint16_t end = TEST_STRIP_END;
    bool lit = false;
    uint16_t i;

    (void)argv;
    if (end >= WS2812_LED_COUNT) {
        end = WS2812_LED_COUNT - 1;
    }
    QLOGI("[tree] test strip: init, range=[%u,%u] color=(%u,%u,%u)",
          (unsigned int)start, (unsigned int)end,
          (unsigned int)TEST_STRIP_R, (unsigned int)TEST_STRIP_G, (unsigned int)TEST_STRIP_B);
    if (!ws2812_init()) {
        QLOGE("[tree] test strip: init failed");
        qosa_task_delete(QOSA_NULL);
        return;
    }
    while (1) {
        lit = !lit || (TEST_STRIP_BLINK_MS == 0);
        memset(s_strip_rgb, 0, sizeof(s_strip_rgb));
        if (lit) {
            for (i = start; i <= end; i++) {
                s_strip_rgb[i * 3] = TEST_STRIP_R;
                s_strip_rgb[i * 3 + 1] = TEST_STRIP_G;
                s_strip_rgb[i * 3 + 2] = TEST_STRIP_B;
            }
        }
        if (ws2812_show(s_strip_rgb, WS2812_LED_COUNT)) {
            QLOGI("[tree] test strip: %s range [%u,%u]", lit ? "lit" : "dark",
                  (unsigned int)start, (unsigned int)end);
        } else {
            QLOGE("[tree] test strip: show failed");
        }
        if (TEST_STRIP_BLINK_MS == 0) {
            qosa_task_sleep_ms(1000); /* 常亮：低频保活 */
        } else {
            qosa_task_sleep_ms(TEST_STRIP_BLINK_MS);
        }
    }
}
#endif

/* ============================================================
 * 测试 2：光敏数据读取
 * ============================================================ */
#if TEST_LIGHT_ENABLE
/**
 * @brief 光敏测试任务：周期读 ADC0 电压并打印。
 *
 * @param argv 未使用。
 */
static void test_light_task(void *argv)
{
    int mv;

    (void)argv;
    QLOGI("[tree] test light: start, period=%u ms", (unsigned int)TEST_LIGHT_PERIOD_MS);
    while (1) {
        if (light_sensor_read(&mv)) {
            QLOGI("[tree] test light: %d mV", mv);
        } else {
            QLOGE("[tree] test light: read failed");
        }
        qosa_task_sleep_ms(TEST_LIGHT_PERIOD_MS);
    }
}
#endif

/* ============================================================
 * 测试 3：人体感应触发
 * ============================================================ */
#if TEST_PIR_ENABLE
/**
 * @brief 人体感应测试任务：周期读 OUT 电平，变化时打印触发/离开。
 *
 * @param argv 未使用。
 */
static void test_pir_task(void *argv)
{
    bool last = false;
    bool first = true;

    (void)argv;
    QLOGI("[tree] test pir: start, period=%u ms (warm-up ~1 min)",
          (unsigned int)TEST_PIR_PERIOD_MS);
    if (!pir_sensor_init()) {
        QLOGE("[tree] test pir: init failed");
        qosa_task_delete(QOSA_NULL);
        return;
    }
    while (1) {
        bool now = pir_sensor_read_level();
        if (first || now != last) {
            QLOGI("[tree] test pir: %s", now ? "TRIGGERED (person)" : "clear (no person)");
            last = now;
            first = false;
        }
        qosa_task_sleep_ms(TEST_PIR_PERIOD_MS);
    }
}
#endif

/* ============================================================
 * 测试 4：LCD 页面显示
 * ============================================================ */
#if TEST_LCD_ENABLE
/**
 * @brief LCD 测试任务：初始化后循环显示测试页（标题/色块/文本/计数），
 *        验证初始化、填充、字模、局部刷新链路。
 *
 * @param argv 未使用。
 */
static void test_lcd_task(void *argv)
{
    uint32_t cnt = 0;

    (void)argv;
    QLOGI("[tree] test lcd: init start");
    if (!lcd_init()) {
        QLOGE("[tree] test lcd: init failed");
        qosa_task_delete(QOSA_NULL);
        return;
    }
    lcd_set_backlight(80);
    lcd_clear(0x0000);
    lcd_draw_string(40, 20, "LCD TEST", 0xFFFF, 0x0000);
    /* 三色块验证填充与坐标 */
    lcd_fill(20, 60, 60, 40, 0xF800);
    lcd_fill(90, 60, 60, 40, 0x07E0);
    lcd_fill(160, 60, 60, 40, 0x001F);
    lcd_draw_string(20, 120, "Temp: 25", 0xFFFF, 0x0000);
    lcd_draw_char(120, 120, 0x2103, 0xFFFF, 0x0000);
    lcd_draw_string(20, 150, "Hum: 50", 0xFFFF, 0x0000);
    lcd_draw_char(110, 150, '%', 0xFFFF, 0x0000);
    QLOGI("[tree] test lcd: static page drawn");
    while (1) {
        char buf[12];
        int n = 0;
        uint32_t v = cnt;

        /* 简易 itoa（避免 snprintf 依赖） */
        buf[n++] = 'N'; buf[n++] = ':';
        if (v >= 100) { buf[n++] = (char)('0' + v / 100 % 10); }
        if (v >= 10) { buf[n++] = (char)('0' + v / 10 % 10); }
        buf[n++] = (char)('0' + v % 10);
        buf[n] = '\0';
        lcd_fill(20, 190, 120, FONT_HEIGHT, 0x0000);
        lcd_draw_string(20, 190, buf, 0xFFFF, 0x0000);
        QLOGI("[tree] test lcd: refresh cnt=%u", (unsigned int)cnt);
        cnt++;
        qosa_task_sleep_ms(1000);
    }
}
#endif

/* ============================================================
 * 测试 5：温湿度数据读取
 * ============================================================ */
#if TEST_AHT20_ENABLE
/**
 * @brief 温湿度测试任务：周期完整测量并打印 0.1 单位数值。
 *
 * @param argv 未使用。
 */
static void test_aht20_task(void *argv)
{
    aht20_sample_t s;

    (void)argv;
    QLOGI("[tree] test aht20: start, period=%u ms", (unsigned int)TEST_AHT20_PERIOD_MS);
    while (1) {
        if (aht20_read(&s)) {
            int32_t t = s.temperature_tenths;
            int32_t ta = (t < 0) ? -t : t;

            QLOGI("[tree] test aht20: T=%s%d.%d C RH=%u.%u %%",
                  (t < 0) ? "-" : "", (int)(ta / 10), (int)(ta % 10),
                  (unsigned int)(s.humidity_tenths / 10U),
                  (unsigned int)(s.humidity_tenths % 10U));
        } else {
            QLOGE("[tree] test aht20: read failed");
        }
        qosa_task_sleep_ms(TEST_AHT20_PERIOD_MS);
    }
}
#endif

/**
 * @brief 测试启动任务：切 3.3V 电源域后按宏开关创建各测试任务。
 *
 * @param argv 未使用。
 */
static void test_boot_task(void *argv)
{
    (void)argv;
    QLOGI("[tree] test boot: switches strip=%d light=%d pir=%d lcd=%d aht20=%d",
          TEST_STRIP_ENABLE, TEST_LIGHT_ENABLE, TEST_PIR_ENABLE,
          TEST_LCD_ENABLE, TEST_AHT20_ENABLE);
    if (qosa_gpio_set_voltage(VOL_3_30V) != QOSA_GPIO_SUCCESS) {
        QLOGW("[tree] test boot: set 3.3V failed");
    }
#if TEST_STRIP_ENABLE
    { qosa_task_t t = QOSA_NULL; (void)qosa_task_create(&t, TEST_TASK_STACK_SIZE, QOSA_PRIORITY_NORMAL, "t_strip", test_strip_task, QOSA_NULL); }
#endif
#if TEST_LIGHT_ENABLE
    { qosa_task_t t = QOSA_NULL; (void)qosa_task_create(&t, TEST_TASK_STACK_SIZE, QOSA_PRIORITY_NORMAL, "t_light", test_light_task, QOSA_NULL); }
#endif
#if TEST_PIR_ENABLE
    { qosa_task_t t = QOSA_NULL; (void)qosa_task_create(&t, TEST_TASK_STACK_SIZE, QOSA_PRIORITY_NORMAL, "t_pir", test_pir_task, QOSA_NULL); }
#endif
#if TEST_LCD_ENABLE
    { qosa_task_t t = QOSA_NULL; (void)qosa_task_create(&t, TEST_TASK_STACK_SIZE, QOSA_PRIORITY_NORMAL, "t_lcd", test_lcd_task, QOSA_NULL); }
#endif
#if TEST_AHT20_ENABLE
    { qosa_task_t t = QOSA_NULL; (void)qosa_task_create(&t, TEST_TASK_STACK_SIZE, QOSA_PRIORITY_NORMAL, "t_aht20", test_aht20_task, QOSA_NULL); }
#endif
    QLOGI("[tree] test boot: tasks created");
    qosa_task_delete(QOSA_NULL);
}

static qosa_task_t g_boot = QOSA_NULL;

/**
 * @brief 应用初始化入口：仅创建测试启动任务，立即返回。
 */
void unir_tree_test_init(void)
{
    if (g_boot == QOSA_NULL) {
        (void)qosa_task_create(&g_boot, 2048U, QOSA_PRIORITY_NORMAL, "t_boot", test_boot_task, QOSA_NULL);
    }
}
UNIRTOS_APP_EXPORT(700, "tree_test", unir_tree_test_init);

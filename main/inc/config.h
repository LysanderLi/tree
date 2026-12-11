#ifndef CONFIG_H
#define CONFIG_H

/* =====================================================================
 * ST7789 LCD 硬件配置（1.54 寸 240x240，EG800ZCN_LA）
 *
 * 本文件集中管理 LCD 模块的全部硬件相关宏；lcd.h 中带有 #ifndef
 * 兜底默认值，此处的定义优先生效。改接线/换屏只需改本文件。
 * ===================================================================== */

/* ---------------- 物理引脚号 ----------------
 * 模块物理引脚编号（非 GPIO 编号），传给 qosa_pin_set_func()。
 * 改动后需与下方 *_PIN_FUNC 功能号配套修改。 */
#define LCD_MOSI_PIN 63 /* SPI 数据输出（主机->屏幕），接屏幕 SDA/SDI */
#define LCD_SCLK_PIN 49 /* SPI 时钟，接屏幕 SCL/SCK */
#define LCD_CS_PIN   64 /* 片选，硬件 SPI1_CS 自动控制，低有效，接屏幕 CS */
#define LCD_DC_PIN   25 /* 数据/命令选择：低=命令字节，高=参数或像素，接屏幕 DC/RS */
#define LCD_RST_PIN  66 /* 硬件复位，低有效，接屏幕 RES/RST */
#define LCD_BL_PIN   62 /* 背光，PWM 输出调亮度，接屏幕 BLK/BL */

/* ---------------- 引脚复用功能号 ----------------
 * qosa_pin_set_func() 的 func 参数：0=GPIO，1=SPI1，5=PWM0。
 * 功能号必须与引脚号在芯片引脚复用表中对应，否则外设无输出。 */
#define LCD_MOSI_PIN_FUNC 1 /* 引脚 63 复用为 SPI1_MOSI */
#define LCD_SCLK_PIN_FUNC 1 /* 引脚 49 复用为 SPI1_SCLK */
#define LCD_CS_PIN_FUNC   1 /* 引脚 64 复用为 SPI1_CS（硬件片选，随每次 spi_write 自动拉低/拉高） */
#define LCD_DC_PIN_FUNC   0 /* 引脚 23 复用为 GPIO */
#define LCD_RST_PIN_FUNC  0 /* 引脚 66 复用为 GPIO */
#define LCD_BL_PIN_FUNC   5 /* 引脚 62 复用为 PWM0 */

/* 背光使用的 PWM 通道号，须与 LCD_BL_PIN_FUNC 选定的 PWM 外设一致 */
#define LCD_BL_PWM_SEL 0

/* ---------------- SPI 与复位时序 ---------------- */
#define LCD_SPI_PORT          QOSA_SPI_PORT1     /* SPI 控制器端口，须与 MOSI/SCLK 复用功能匹配 */
#define LCD_SPI_CLK           QOSA_SPI_CLK_26MHZ /* SPI 时钟频率；提高可加快刷屏，过高会导致花屏/丢数据 */
#define LCD_RESET_LOW_MS      20                 /* 复位低电平保持时长(ms)，过短复位不彻底 */
#define LCD_RESET_RECOVERY_MS 120                /* 复位释放后等待时长(ms)，过短寄存器写入可能失败 */

/* ---------------- 屏幕几何 ----------------
 * 逻辑分辨率与 GRAM 映射。画面偏移/镜像/缺边时调整这组宏。 */
#define LCD_WIDTH    240  /* 逻辑宽度（像素），决定边界检查与 lcd_clear 范围 */
#define LCD_HEIGHT   240  /* 逻辑高度（像素） */
#define LCD_MADCTL   0x00 /* 0x36 扫描方向：bit7 MY 行镜像 / bit6 MX 列镜像 / bit5 MV 行列交换。
                           * 0x00 竖屏原生方向；0x60(MV|MX) 横屏；0xC0(MY|MX) 旋转180度。
                           * 换方向后如宽高不同需同步交换 LCD_WIDTH/HEIGHT。 */
#define LCD_X_OFFSET 0    /* 列起始偏移：写入 GRAM 时列坐标整体加此值。
                           * 部分 240x240 屏 GRAM 为 240x320，需偏移补齐（常见 0 或 80）。
                           * 现象：画面左右缺一条/多一条时调整。 */
#define LCD_Y_OFFSET 0    /* 行起始偏移：同上，作用于行坐标。画面上下缺边时调整。 */

/* ---------------- 背光 PWM ----------------
 * PWM 频率 = 时钟源 / (分频+1) / 周期。
 * 默认 26MHz/(25+1)/1000 = 1kHz：高于可闻频段下限附近且无可见闪烁。
 * 占空比 = lcd_set_backlight(percent) * LCD_BL_PWM_PERIOD / 100。 */
#define LCD_BL_PWM_CLK_SRC QOSA_FCLK_SEL_26M /* PWM 计数时钟源 */
#define LCD_BL_PWM_PSC     25                /* 分频系数：实际分频为 PSC+1 */
#define LCD_BL_PWM_PERIOD  1000              /* 一个 PWM 周期的计数值，同时是亮度换算基数 */

/* =====================================================================
 * AHT20 温湿度传感器（软件模拟 I2C）
 * ===================================================================== */
#define AHT20_BB_SCL_PIN      57 /* CAM_I2C_SCL 引脚，接 AHT20 SCL */
#define AHT20_BB_SDA_PIN      58 /* CAM_I2C_SDA 引脚，接 AHT20 SDA */
#define AHT20_BB_SCL_PIN_FUNC 4  /* 引脚 57 功能4 = GPIO18（软件 I2C 用 GPIO） */
#define AHT20_BB_SDA_PIN_FUNC 4  /* 引脚 58 功能4 = GPIO19 */

/* 软件 I2C 半周期空循环数：越大速率越慢越稳 */
#define AHT20_BB_HALF_DELAY_LOOPS  50U
/* SCL 释放后等待变高（时钟拉伸）的最大轮询次数，超时放弃避免死等 */
#define AHT20_BB_SCL_TIMEOUT_LOOPS 1000U

/* =====================================================================
 * 光敏模块（ADC 采集）
 * ===================================================================== */
#define LIGHT_ADC_CHANNEL QOSA_ADC0_CHANNEL /* 光敏输出接 ADC0 */
/* ADC 量程：LEVEL_0 无分压最大1.6V；LEVEL_1 1/2分压最大3.2V；
 * LEVEL_2 1/4分压最大3.3V。光敏分压输出若超1.6V需调高量程 */
#define LIGHT_ADC_SCALE   QOSA_ADC_SCALE_LEVEL_1

/* 电压采集/打印周期(ms)：越小刷新越快，日志量越大 */
#define LIGHT_PERIOD_MS   2000U

/* =====================================================================
 * HC-SR501 人体红外感应（OUT 高=有人）
 * ===================================================================== */
#define PIR_OUT_PIN      22 /* MAIN_CTS 引脚，接 HC-SR501 OUT */
#define PIR_OUT_PIN_FUNC 0  /* 引脚 22 功能0 = GPIO1（输入采集） */

/* 电平采集周期(ms)：HC-SR501 输出保持秒级*/
#define PIR_PERIOD_MS    200U

/* =====================================================================
 * 任务数据日志开关（1=开 0=关；仅控制 I/W/D 级数据日志，E 级错误不受控）
 * ===================================================================== */
#define LOG_AHT20_ENABLE 1 /* 温湿度采集数据日志 */
#define LOG_LIGHT_ENABLE 1 /* 光敏电压数据日志 */
#define LOG_LCD_ENABLE   1 /* LCD 初始化/写数据日志 */
#define LOG_PIR_ENABLE   1 /* 人体感应状态日志 */
#define LOG_WS2812_ENABLE 0 /* 灯带开关/状态日志 */

/* =====================================================================
 * WS2812 灯带（240 灯，SPI0 4bit 编码）
 * ===================================================================== */
#define WS2812_LED_COUNT   240U  /* 灯带灯数 */
#define WS2812_DATA_PIN    67    /* I2C_SCL 引脚，接灯带 DIN */
#define WS2812_DATA_FUNC   1     /* 引脚 67 功能1 = SPI0_MOSI */
#define WS2812_SPI_PORT    QOSA_SPI_PORT0
#define WS2812_SPI_CLK     QOSA_SPI_CLK_3_25MHZ /* 4bit编码时序基准，勿随意改 */

/* 效果速度控制 */
#define WS2812_FRAME_MS    16U   /* 渲染帧间隔(ms)：约60fps，越小越流畅 */
#define WS2812_HUE_STEP_X256 128U /* 每帧色相推进量x256(8.8定点)：128=0.5色相/帧，平移速度 */
#define WS2812_HUE_SPREAD  256U  /* 灯带覆盖色相范围：256=整圈彩虹，越小色带越宽 */
#define WS2812_BRIGHTNESS  10U   /* 全局亮度 0~255 */

/* 跑马灯：每点亮一颗灯的间隔(ms)，越小越快 */
#define WS2812_CHASE_STEP_MS   20U
/* 闪烁：半周期(ms)，亮/灭各此时长 */
#define WS2812_BLINK_PERIOD_MS 500U
/* 效果切换按键：引脚号 + 复用功能（50 功能0 = GPIO37，按下接地） */
#define WS2812_KEY_PIN      50
#define WS2812_KEY_PIN_FUNC 0

/* 灯带灭->亮时自动切换下一效果：1=开 0=关（保持上次效果） */
#define WS2812_CYCLE_ON_POWER 1

/* 呼吸灯：一个亮灭周期(ms) */
#define WS2812_BREATH_PERIOD_MS 3000U
/* 彗星：尾长(颗) / 每步间隔(ms) */
#define WS2812_COMET_TAIL     20U
#define WS2812_COMET_STEP_MS  25U
/* 圣诞红绿白：每段灯数 / 每滚动一颗的间隔(ms) */
#define WS2812_CANDY_SEG      8U
#define WS2812_CANDY_STEP_MS  60U

/* =====================================================================
 * 应用联动（app_logic）
 * ===================================================================== */
/* 灯带点亮条件：光敏电压 > 此阈值(mV) 或 感应到人；否则熄灭 */
#define STRIP_LIGHT_ON_MV 1500

/* 亮度随光敏电压线性映射：1000mV->10，2000mV->255，两端截断 */
#define STRIP_DIM_MV          1000
#define STRIP_FULL_MV         2000
#define STRIP_DIM_BRIGHTNESS  10
#define STRIP_FULL_BRIGHTNESS 255


/* =====================================================================
 * 功能测试开关（1=开 0=关；可单独打开任意一项，多项同开时各自任务并行）
 * ===================================================================== */
#define TEST_STRIP_ENABLE   0 /* 灯带点亮测试（可指定范围） */
#define TEST_LIGHT_ENABLE   0 /* 光敏数据读取测试 */
#define TEST_PIR_ENABLE     1 /* 人体感应触发测试 */
#define TEST_LCD_ENABLE     1 /* LCD 页面显示测试 */
#define TEST_AHT20_ENABLE   0 /* 温湿度数据读取测试 */

/* ---- 灯带测试参数 ---- */
#define TEST_STRIP_START    200  /* 起始灯序号（0 基，含） */
#define TEST_STRIP_END      255  /* 结束灯序号（含）；超出灯数自动截断 */
#define TEST_STRIP_R        0    /* 测试颜色 RGB 分量 */
#define TEST_STRIP_G        0
#define TEST_STRIP_B        80
#define TEST_STRIP_BLINK_MS 0 /* 范围内亮灭交替周期(ms)，0=常亮 */

/* ---- 采集类测试周期 ---- */
#define TEST_LIGHT_PERIOD_MS 500  /* 光敏读取周期 */
#define TEST_PIR_PERIOD_MS   200  /* 人体电平轮询周期 */
#define TEST_AHT20_PERIOD_MS 2000 /* 温湿度读取周期 */

#endif /* CONFIG_H */

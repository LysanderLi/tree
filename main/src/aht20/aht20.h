/*
 * AHT20 温湿度传感器驱动（软件模拟 I2C / bit-bang）
 * 引脚宏在 config.h 中定义（物理 PIN 号 + 功能号），此处提供兜底默认值。
 */
#ifndef __AHT20_H__
#define __AHT20_H__

#include <stdint.h>
#include <stdbool.h>

#include "config.h"

/* 软件 I2C 引脚（模块物理 PIN 号）与复用功能号 */
#ifndef AHT20_BB_SCL_PIN
#define AHT20_BB_SCL_PIN              57
#endif
#ifndef AHT20_BB_SDA_PIN
#define AHT20_BB_SDA_PIN              58
#endif
#ifndef AHT20_BB_SCL_PIN_FUNC
#define AHT20_BB_SCL_PIN_FUNC         4
#endif
#ifndef AHT20_BB_SDA_PIN_FUNC
#define AHT20_BB_SDA_PIN_FUNC         4
#endif

/* 半个 SCL 周期的空循环次数（GPIO API 本身已有开销，速率约几十 kHz） */
#ifndef AHT20_BB_HALF_DELAY_LOOPS
#define AHT20_BB_HALF_DELAY_LOOPS     50U
#endif

/* 释放 SCL 后等待其变高（时钟拉伸）的最大轮询次数 */
#ifndef AHT20_BB_SCL_TIMEOUT_LOOPS
#define AHT20_BB_SCL_TIMEOUT_LOOPS    1000U
#endif

typedef struct {
    int32_t  temperature_tenths;  /* 0.1 摄氏度，范围 -400 ~ 850  */
    uint32_t humidity_tenths;     /* 0.1 %RH，范围 0 ~ 1000        */
    uint8_t  raw[6];              /* 原始帧：status + 湿度/温度    */
} aht20_sample_t;

/**
 * @brief 初始化软件 I2C 总线并完成传感器软复位+校准。
 *
 * @return true 表示传感器就绪，false 表示总线或传感器初始化失败。
 */
bool aht20_init(void);

/**
 * @brief 完成一次完整测量（未初始化时自动初始化，失败后下次自动重新复位）。
 *
 * @param out 输出采样值（0.1℃ / 0.1%RH 及原始帧），不可为空。
 * @return true 表示测量成功且数值在有效范围内，false 表示失败。
 */
bool aht20_read(aht20_sample_t *out);


#endif /* __AHT20_H__ */

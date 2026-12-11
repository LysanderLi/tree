/*
 * 光敏模块采集（ADC0）：周期读电压并打印（周期由 config.h 的 LIGHT_PERIOD_MS 配置）。
 * 后续拓展（如自动背光/灯光控制）基于 light_sensor_read 或本任务扩展。
 */
#include "light_sensor.h"

#include "config.h"
#include "qosa_def.h"
#include "qosa_sys.h"
#include "qosa_adc.h"
#include "qosa_log.h"

#define QOS_LOG_TAG LOG_TAG_DEMO

/* ---------- 可调参数 ---------- */

/* 采集周期兜底默认值：config.h 中的 LIGHT_PERIOD_MS 优先 */
#ifndef LIGHT_PERIOD_MS
#define LIGHT_PERIOD_MS 200U
#endif

static bool s_adc_ready = false;

/**
 * @brief 初始化 ADC0 量程（只执行一次）。
 *
 * @return true 表示量程设置成功。
 */
static bool light_adc_init(void)
{
    qosa_adc_aux_scale_e scale = LIGHT_ADC_SCALE;

    if (s_adc_ready) {
        return true;
    }
    if (qosa_adc_ioctl(LIGHT_ADC_CHANNEL, QOSA_ADC_IOCTL_SET_SCALE, &scale) != QOSA_ADC_SUCCESS) {
        QLOGE("[tree] light: ADC scale set failed");
        return false;
    }
    s_adc_ready = true;
    QLOGI("[tree] light: ADC%d ready (scale=%d)", (int)LIGHT_ADC_CHANNEL, (int)scale);
    return true;
}

/**
 * @brief 读取一次光敏模块电压（ADC0，mV），首次调用自动初始化量程。
 *
 * @param volt_mv 输出电压值，不可为空。
 * @return true 表示读取成功；false 表示参数为空、量程设置或 ADC 读取失败。
 */
bool light_sensor_read(int *volt_mv)
{
    if (volt_mv == QOSA_NULL || !light_adc_init()) {
        return false;
    }
    if (qosa_adc_get_volt(LIGHT_ADC_CHANNEL, volt_mv) != QOSA_ADC_SUCCESS) {
        if (LOG_LIGHT_ENABLE) QLOGW("[tree] light: ADC read failed");
        return false;
    }
    return true;
}

#ifndef LIGHT_SENSOR_H
#define LIGHT_SENSOR_H

#include <stdint.h>
#include <stdbool.h>

/**
 * @brief 读取一次光敏模块电压（ADC0，mV）。
 *
 * @param volt_mv 输出电压值。
 * @return true 表示读取成功，false 表示 ADC 读取失败。
 */
bool light_sensor_read(int *volt_mv);


#endif /* LIGHT_SENSOR_H */

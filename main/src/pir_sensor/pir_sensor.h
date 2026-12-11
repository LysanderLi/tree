#ifndef PIR_SENSOR_H
#define PIR_SENSOR_H

#include <stdbool.h>

/* 当前人体感应状态（true=感应到人）。由采集任务周期更新，
 * 其他模块只读；bool 单字节读写在本平台原子，无需加锁。 */
extern volatile bool g_pir_person_present;

/**
 * @brief 初始化 PIR 引脚（复用为 GPIO 输入）并开始采集。
 *
 * @return true 表示引脚配置成功，false 表示失败。
 */
bool pir_sensor_init(void);


/**
 * @brief 读取一次 OUT 电平（需先 pir_sensor_init）。
 *
 * @return true 表示高电平（感应到人），false 表示低电平或读取失败。
 */
bool pir_sensor_read_level(void);

#endif /* PIR_SENSOR_H */

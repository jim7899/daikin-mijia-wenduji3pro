/**
 * @file sensors.h
 * @brief 大金 BRY88AB151K 板载传感器读数
 *
 * 引脚与原 ESPHome 配置一致：
 *   HDC1080  温湿度  I2C  SDA=19 SCL=21（th_bus，地址 0x40）
 *   PM2005/2105 粉尘 I2C  SDA=23 SCL=22（pm25_bus，地址 0x28）—— 仅开机发停止帧，不再读数
 *   CM1106   CO₂     UART1 RX=16 TX=17  9600 8N1
 *
 * 网页端需要「修正前」的原始浮点值，故对外暴露 daikin_raw_t；
 * 米家上报需要的整型量由调用方在应用校准后自行换算。
 */
#ifndef DAIKIN_SENSORS_H
#define DAIKIN_SENSORS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 读数结果位掩码 */
#define DAIKIN_SENS_TH   0x01   /* 温湿度读数有效 */
#define DAIKIN_SENS_CO2  0x02   /* CO₂ 读数有效   */

/** 一轮原始读数（未校准）。各字段仅在对应 mask 位置位时有效。 */
typedef struct {
    bool    th_valid;
    bool    co2_valid;
    float   temp_c;     /* 温度 ℃   */
    float   hum_pct;    /* 湿度 %   */
    float   co2_ppm;    /* CO₂ ppm  */
} daikin_raw_t;

/** 初始化 I2C 总线 + UART1，打印引脚预留状态与两条总线的设备扫描。 */
bool daikin_sensors_init(void);

/**
 * 读一轮全部传感器，写入 out（无效字段保持不变）。
 * 返回位掩码：DAIKIN_SENS_TH / DAIKIN_SENS_CO2。
 */
int daikin_sensors_read_raw(daikin_raw_t *out);

/**
 * 兼容旧接口：读温湿度 + CO₂。内部走 read_raw 并换算整型。
 * @param temp_x10  温度 ×10（如 256 = 25.6℃）  [TH 有效时]
 * @param hum_pct   湿度整数百分比               [TH 有效时]
 * @param co2_ppm   CO₂ ppm                      [CO2 有效时]
 */
int daikin_sensors_read(int16_t *temp_x10, uint8_t *hum_pct, uint16_t *co2_ppm);

/**
 * 开机给 PM2.5（PM2105）发一次关闭测量帧(0x01)，停转风扇。
 * 本固件不再读取/上报 PM，仅保留此调用避免风扇空转耗电。
 */
void daikin_sensors_pm_stop(void);

#ifdef __cplusplus
}
#endif
#endif /* DAIKIN_SENSORS_H */

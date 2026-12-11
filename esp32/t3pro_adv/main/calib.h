/**
 * @file calib.h
 * @brief 传感器数值校准（offset 加减 + multiplier 乘系数），NVS 持久化
 *
 * 每个可校准量保存两个参数：
 *   offset   —— 加减一个保留 2 位小数的数值（可为负）
 *   mul      —— 乘一个保留 2 位小数的系数
 * 修正公式：  corrected = raw * mul + offset
 *
 * 修正后的温度 / 湿度 / CO₂ 会直接用于米家上报（BLE 广播帧 + spec 属性）。
 * 网页端实时显示 raw 与 corrected，保存后写入 NVS，重启即生效。
 */
#ifndef CALIB_H
#define CALIB_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 可校准量枚举（顺序即 NVS 数组下标，勿随意改） */
typedef enum {
    CAL_TEMP = 0,   /* 温度 ℃   */
    CAL_HUM,        /* 湿度 %    */
    CAL_CO2,        /* CO₂ ppm  */
    CAL_COUNT
} calib_sensor_t;

/** 单通道校准参数 */
typedef struct {
    float offset;   /* 默认 0.00 */
    float mul;      /* 默认 1.00 */
} calib_item_t;

/** 从 NVS 加载校准参数；无记录或版本不符时全部置默认值。 */
void calib_init(void);

/** 取某通道当前参数（指针只读，调用者不可改）。 */
const calib_item_t *calib_get(calib_sensor_t s);

/** 设置某通道参数（仅更新内存，不落盘）。offset/mul 会被夹到 2 位小数。 */
void calib_set(calib_sensor_t s, float offset, float mul);

/** 把内存中最新参数写入 NVS（保存按钮调用）。成功返回 true。 */
bool calib_commit(void);

/** 对原始值应用校准，返回修正值。 */
float calib_apply(calib_sensor_t s, float raw);

/** 通道中文名（网页/日志用）。 */
const char *calib_name(calib_sensor_t s);

/** 通道单位。 */
const char *calib_unit(calib_sensor_t s);

#ifdef __cplusplus
}
#endif
#endif /* CALIB_H */

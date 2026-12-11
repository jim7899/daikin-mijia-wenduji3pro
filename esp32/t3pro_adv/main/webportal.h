/**
 * @file webportal.h
 * @brief 按键触发的 WiFi 热点 + 强制门户（captive portal）校准网页
 *
 * 工作流：
 *   1. 按键任务调用 webportal_request_start() 置位请求标志。
 *   2. 主循环调用 webportal_poll_start()：若有请求且未启动，
 *      则关闭 BLE（释放内存）→ 启动 AP「DAIKIN-kongqichuanganqi」
 *      → 启动 DNS 劫持（任意域名 → 192.168.4.1）→ 启动 HTTP 服务。
 *   3. 手机连上热点后会被系统弹出/跳转到内置校准网页：
 *      - 实时显示各传感器「修正前 / 修正后」数值
 *      - 每项可填 offset（加减，2 位小数）与 mul（乘系数，2 位小数）
 *      - 保存按钮把校准写入 NVS
 *      - 明确提示：保存后必须重新拔插电源重启，才能重新连接米家
 *   4. 热点一旦建立就持续存在，直到断电重启（BLE 也不会自动恢复）。
 */
#ifndef WEBPORTAL_H
#define WEBPORTAL_H

#include <stdbool.h>
#include "sensors.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 按键任务调用：请求建立热点（仅置位，真正启动在主循环上下文）。 */
void webportal_request_start(void);

/** 主循环调用：落实启动请求（关 BLE + 开热点）。幂等。 */
void webportal_poll_start(void);

/** 是否已进入热点模式（BLE 已关闭）。 */
bool webportal_active(void);

/** 主循环传感器读数后调用：把最新原始值喂给网页（线程安全）。 */
void webportal_set_raw(const daikin_raw_t *raw);

#ifdef __cplusplus
}
#endif
#endif /* WEBPORTAL_H */

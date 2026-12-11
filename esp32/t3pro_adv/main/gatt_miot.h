/**
 * @file gatt_miot.h
 * @brief 米家 Spec v2 的 GATT 承载层（0xFE95 服务）
 *
 * 认证与 spec 两个状态机都由 SDK 提供，这一层只做三件事：
 *   1. 注册 0xFE95 服务的 12 个特征值（与真机逐条一致：
 *      0001/0002/0004/0010/0013/0014/0016/0017/0018/0019/001A/001B）
 *   2. 把 GATT 读/写事件分发给对应状态机，并记录 App 订阅状态
 *   3. 提供 notify 出口（应答回到 App 写入的那条特征，pick_chan）
 *
 * 通道分工（docs/protocol.md §1）：
 *   0x0002  PID（只读）  0x0004  固件版本（只读，LOGIN 后 App 必读）
 *   0x0010  App→设备：0xA4 建链 / 0xA2 注册 / 0x24 登录；设备→App：结果码 0x11/0x21
 *   0x0013  Device ID（读写，绑定后 App 写 20B 再读回校验）
 *   0x0014  Beacon Key（只读，App 读它解广播帧）
 *   0x0019  认证数据，ag2 分帧（公钥、devRandom、devConfirm、appConfirm）
 *   0x001A  spec 数据通道（登录后 App 的 ag2/spec 帧写这里，应答也回到这里）
 *   0x001B  App→设备第二写通道（米家部分版本用它补发）
 */
#ifndef GATT_MIOT_H
#define GATT_MIOT_H

#include <stdint.h>
#include <stddef.h>
#include "miot_ble/miot_auth.h"
#include "miot_ble/miot_device.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 注册服务配置。必须在 nimble_port_init() 之后、host 同步前调用。 */
void gatt_miot_register_svcs(void);

/** 设置本设备 PID（LE u16），供 App 读 0x0002 确认型号。register_svcs 后调用。 */
void gatt_miot_set_pid(uint16_t pid);

/** 绑定状态机实例。之后所有写事件都投给它们。 */
void gatt_miot_bind(miot_auth_t *auth, miot_device_t *dev);

void gatt_miot_on_connect(uint16_t conn_handle, uint16_t mtu);
void gatt_miot_on_disconnect(void);
void gatt_miot_on_mtu(uint16_t mtu);

/** App 订阅/退订某 CCCD 时调用，用于把 spec 应答投回 App 监听的通道。 */
void gatt_miot_on_subscribe(uint16_t attr_handle, int notify);

/** 打印四个特征的实际 attribute handle（排查 App 订阅到哪个通道用） */
void gatt_miot_dump_handles(void);

/** 当前是否有手机连着（决定要不要继续广播） */
int gatt_miot_is_connected(void);

/** spec 通道 notify 出口，直接塞给 miot_port_t.send_notify */
int gatt_miot_notify_spec(void *user, const uint8_t *d, size_t len);

/** 认证通道 notify 出口，塞给 miot_auth_port_t.notify_0010 / notify_0019 */
int gatt_miot_notify_auth_0010(void *user, const uint8_t *d, size_t len);
int gatt_miot_notify_auth_0019(void *user, const uint8_t *d, size_t len);

#ifdef __cplusplus
}
#endif
#endif /* GATT_MIOT_H */

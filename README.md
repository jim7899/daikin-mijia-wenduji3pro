# 大金空气传感器接入米家 App —— 温湿度计 3 Pro 固件

[![License: Non-Commercial](https://img.shields.io/badge/license-Non--Commercial-blue)](LICENSE)
[![Release](https://img.shields.io/github/v/release/jim7899/miot-t3pro)](https://github.com/jim7899/miot-t3pro/releases)
[![Platform](https://img.shields.io/badge/platform-ESP32--WROOM--32-lightgrey)](esp32/t3pro_adv/README.md)

将大金空调配套空气传感器（BRY88AB151K / BRY88AA151K，主控为经典 ESP32-WROOM-32）刷入本固件后，可通过米家 BLE 协议接入米家 App。设备会被识别为「米家智能温湿度计 3 Pro」（`MJWSD07MMC`，PID `0x9AB9`），并使用板载传感器上报温度、湿度、CO₂ 与电量数据。

项目基于 ESP-IDF 与米家 BLE 协议栈（miot-ble-sdk），支持米家蓝牙网关、小爱同学语音查询、历史数据曲线，以及 App 打开设备页面时的 GATT 直连数据更新。固件还内置一个 WiFi 热点校准网页，无需接串口即可修正温度、湿度、CO₂ 的读数偏差。

> **重要说明**：本固件模拟米家量产设备「米家智能温湿度计 3 Pro」的身份接入米家平台，仅用于个人学习、研究与硬件改造实验。上报数据来自板载真实传感器（HDC1080 温湿度、CM1106 CO₂），但本项目与小米、米家、大金均无官方关联或背书，不得用于商业用途、批量伪造设备或其他侵犯相关权利人权益的场景，也不可作为专业检测或健康判断依据。

## 适用机型

- 适用于大金空气传感器 BRY88AB151K / BRY88AA151K（主控经典 ESP32-WROOM-32，4 MB Flash）。
- 需要拆机并焊接串口焊盘才能烧录，无法通过官方 App 升级方式刷入。
- 板载为单 app 分区（无 OTA），刷写后原厂固件不可恢复，请先自行备份。
- 板上的 PM2.5（PM2005/2105）传感器在本固件中仅开机发送停转指令，不再读取或上报；上报米家的是温度、湿度、CO₂ 三项。

## 功能特性

- **真实传感器采集**：HDC1080 温湿度（I²C）、CM1106 CO₂（UART）。
- **接入米家 App**：模拟「米家智能温湿度计 3 Pro」身份，通过标准认证流程完成绑定。
- **加密 BLE 上报**：温度 / 湿度 / CO₂ / 电量分帧加密 MiBeacon 广播，可通过米家蓝牙网关上云。
- **GATT 直连更新**：App 打开设备页面时主动推送当前属性。
- **热点校准门户**：短按面板键即可开启内置 WiFi 网页，在线修正温度、湿度、CO₂ 的 offset / mul，参数持久化到 NVS。
- **绑定信息持久化**：身份信息保存在 NVS 中，重启后自动恢复；长按面板键 5 秒清除绑定身份（保留校准）。
- **完整源码**：固件、传感器驱动、米家协议栈及 ESP32 移植层均已包含在仓库中。

## 效果展示

<table>
  <tr>
    <td align="center"><img src="docs/images/zhuyie.jpg" width="260" alt="米家 App 设备主页"><br><sub>米家 App 设备主页（CO₂ / 温度 / 湿度）</sub></td>
    <td align="center"><img src="docs/images/lishishuju.jpg" width="260" alt="米家 App 历史数据"><br><sub>米家 App 历史数据曲线</sub></td>
  </tr>
  <tr>
    <td align="center" colspan="2"><img src="docs/images/wangye.jpg" width="360" alt="热点校准网页"><br><sub>内置热点校准网页（温度 / 湿度 / CO₂ 的 offset 与 mul 修正）</sub></td>
  </tr>
</table>

## 硬件与引脚

| 硬件 | 接口 | ESP32 引脚 | 地址 / 参数 | 用途 |
|---|---|---|---|---|
| HDC1080 | GPIO 模拟 I²C | SDA=19，SCL=21 | `0x40` | 温度、湿度 |
| CM1106 | UART1 | RX=16，TX=17 | 9600 8N1 | CO₂ 浓度 |
| PM2105 / PM2005 | GPIO 模拟 I²C | SDA=23，SCL=22 | `0x28` | 仅开机发送停转帧，不读取、不上报 |
| SW1 面板键 | GPIO | GPIO34 | 开机自动识别空闲电平 | 短按开启热点校准门户，长按 5 秒清除绑定 |

I²C 总线使用 GPIO 开漏位敲（bit-bang），约 100 kHz；HDC1080 上电时会自动探测 19/21 与 23/22 两组引脚。

## 硬件改装与接线

> 需要拆机与焊接。
具体方法请参考：[louliangsheng/daikin-air-sensor](https://github.com/louliangsheng/daikin-air-sensor)

## 最简单的使用方法

1. **下载 AI 助手**：安装 [TRAE](https://www.trae.cn/events/code-fission/5395KDXE8U3T?utm_source=copy_link&utm_medium=code_fission) 等可以读取代码仓库的 AI 编程助手（Cursor、Claude Code 等同类工具也可以）。
2. **把项目地址发给它**：`https://github.com/jim7899/miot-t3pro`
3. **让它总结使用方法**：请 AI 助手阅读本项目，整理出硬件接线、编译环境、烧录步骤和米家配对流程。
4. **烧录到空气传感器**：按 AI 助手给出的步骤操作，把固件上传到你的大金空气传感器中。

> 提示：该板烧录时短接 GPIO0 两个针脚，短接后再接通电源（插上串口线并将自带的 USB 电源插头插入电源适配器），主板通电后再松开 GPIO0 两个针脚，即可进入 BOOT 刷写模式。

<details>
<summary>手动编译与烧录（不使用 AI 助手）</summary>

**方式：原生 ESP-IDF（已在 v5.5.6 验证，兼容 v6.0）**

```bash
git clone https://github.com/jim7899/miot-t3pro.git
cd miot-t3pro/esp32/t3pro_adv
idf.py set-target esp32   # 首次执行
idf.py build
idf.py -p COMx flash monitor
```

**使用 Release 中的预编译固件**

到 [Releases](https://github.com/jim7899/miot-t3pro/releases) 下载三个 bin 文件，按下表偏移烧录（板子无自动复位时，需先短接 GPIO0 上电进入下载模式，烧完手动断电重启）：

| 文件 | 烧录偏移 |
|---|---|
| `bootloader.bin` | `0x1000` |
| `partition-table.bin` | `0x8000` |
| `t3pro_adv.bin` | `0x10000` |

**首次烧录务必整片擦除**（`idf.py -p COMx erase-flash`），否则 NVS 残留的旧绑定身份会让米家添加列表过滤掉设备（表现为「扫描不到」）。

</details>

## 米家添加步骤

1. 烧录并启动固件，串口出现 `host synced ... bound=0`（未绑定，等待米家添加）后，设备开始发送身份广播。
2. 打开米家 App，点击右上角 **+**，进入添加设备页面。
3. 在附近设备中选择「米家智能温湿度计 3 Pro」（`MJWSD07MMC`），按提示完成绑定。本固件设备平时即可连接（常广播），**无需按键**；注意不要短按面板键，那会关闭蓝牙并切到热点校准模式。
4. 绑定成功后，串口依次出现 `REGISTER: did stored` → `bound=1` → `*** session established ***`，温度、湿度、CO₂ 数据通过加密 MiBeacon 上报。
5. 需要换绑或重新配对时，长按面板键约 5 秒，设备清除米家绑定身份（保留校准参数）并重启，广播回到未注册态，即可重新添加。

## 热点校准门户（数值修正）

无需接串口，板上按键即可打开内置网页校准读数：

1. **短按一下面板键（SW1 / GPIO34）**：固件关闭蓝牙以释放内存，然后建立一个开放热点 **`DAIKIN-kongqichuanganqi`**。
2. 手机连上该热点后，会被自动劫持到设备内置的校准网页（DNS 把任意域名解析到 `192.168.4.1`，HTTP 任意未匹配路径都回首页）；若未自动弹出，浏览器手动访问 `http://192.168.4.1`。
3. 网页上**实时显示温度、湿度、CO₂ 的「修正前」和「修正后」数值**（每 ~1.5s 刷新）。
4. 每个量可填两个参数（保留 2 位小数）：
   - **offset**：加减一个数值（可负），如 `-1.23`
   - **mul**：乘一个系数，如 `1.05`

   修正公式：`修正后 = 修正前 × mul + offset`，修改输入框时「修正后」即时变化。
5. 点 **保存**：参数写入 NVS 持久化。由于校准模式下蓝牙已关闭，**需重新拔插电源重启**，蓝牙才会重新连接米家并上报修正后的数值。
6. 热点一旦建立会一直存在直到断电重启（蓝牙不会自动恢复）。长按面板键 5 秒 = 清除米家绑定身份（保留校准参数）。

## 数据换算与上报说明

- **温度**：HDC1080 原始值经校准后以 ℃ 上报，对应 spec `7.1001`。
- **湿度**：HDC1080 原始值经校准后以整数 % 上报，对应 spec `7.1002`。
- **CO₂**：CM1106 输出 ppm，经校准后上报，对应 spec `8.1029`；上电约 3 分钟预热，期间固定约 550 ppm。
- **电量**：固定上报 90%（本板无电池电量检测），对应 spec `4.1003`。
- **分帧策略**：一帧广播装不下全部对象，温度 / 湿度 / CO₂ 分三帧轮换广播（间隔约 1.5s，一轮 ≈ 4.5s），云端保留最近一次有效值，页面不会因此空掉。
- **历史曲线**：需米家蓝牙网关才能上云；只用手机直连不会产生历史数据。网关按小时聚合，**至少跨过一次整点**（约 40~60 分钟）曲线才会出现；观察期间请关闭手机蓝牙，避免设备停播广播导致网关收不到数据。
- **App 实时显示**：App 打开设备页面时通过 GATT 直连推送当前属性。

## 串口日志与调试

串口波特率 115200 8N1。正常启动后应依次看到：

```
CALIB: stored calib mismatch -> reset all to defaults (v3, count=3)   # 首次 / 版本变更时
init done: hdc1080=1 cm1106=1
PM2.5 stopped at boot (fan off): ok
spec table: 4 props (7.1001 / 7.1002 / 8.1029 / 4.1003)
host synced, MAC xx:xx:xx:xx:xx:xx  bound=0     # 未绑定，等待米家添加
```

绑定时应看到：

```
REGISTER: did stored (utc=...) bound=1
*** bind state -> 1 (did stored, adv switches to registered) ***
*** session established: spec channel ready ***
spec pushed (26.1C / 58% / 480ppm / batt 90%)
```

全程不应出现 `panic` / `Guru` / `watchdog`。本固件不提供串口注入命令，数值校准请使用热点网页。

## 常见问题（FAQ）

**Q：米家 App 搜索不到设备 / 绑定失败？**
- 确认串口已打印 `host synced ... bound=0`，广播仍在发送，设备距手机不超过 2 米。
- 手机需开启蓝牙与定位，米家 App 保持在前台登录状态，并尽量关闭其他蓝牙调试 App。
- 首次烧录务必整片擦除（`erase-flash`）；若设备之前绑定过其他账号，先长按面板键约 5 秒清除绑定身份再添加。
- 绑定约需 10 秒，期间不要退出添加页面。

**Q：设备页一直显示「未连接手机」，是坏了吗？**
不是。数据走「广播 → 网关 → 云端」，完全不依赖手机连接，这个提示是常态。关掉手机蓝牙后数值仍在更新，即说明走的是网关广播。

**Q：顶部有实时读数，历史曲线一直是空的？**
- 需要米家蓝牙网关才能上云；只用手机直连不会产生历史数据。
- 网关按小时聚合，至少跨过一次整点（约 40~60 分钟）曲线才会出现，绑完只等十几分钟是判早了。
- 手机蓝牙一直连着设备时设备会停播广播、网关收不到数据；观察期间把手机蓝牙关掉。

**Q：温度、湿度或 CO₂ 读数为 0 / 长时间不变？**
检查启动日志中的 `init done: hdc1080=1 cm1106=1` 是否都为 1。读不到通常是排线松动或焊点问题；CO₂ 上电约 3 分钟预热，期间固定约 550 ppm。

**Q：数值不准，怎么校准？**
短按面板键开启热点 `DAIKIN-kongqichuanganqi`，连上后打开校准网页，对比准确温度计 / CO₂ 仪算出 offset / mul，保存并重启即可（见上文「热点校准门户」）。

**Q：短按面板键后米家连不上设备了？**
短按面板键会关闭蓝牙并进入热点校准模式，蓝牙需重启后才恢复。重新拔插电源即可回到正常米家连接状态。

**Q：换手机或换账号后如何重新绑定？**
长按面板键约 5 秒，设备清除 NVS 中的米家绑定身份（保留校准参数）并重启，之后按上文步骤重新添加。

**Q：烧录后没有任何串口输出？**
检查 TX/RX 是否交叉、是否共地、模块电平是否为 3.3V，并确认已退出下载模式（拔掉 GPIO0 短接线后重新上电）。该板无自动复位，`--after hard_reset` 无效，烧录后必须手动断电重启。

## 项目结构

```text
miot-t3pro/
├── esp32/t3pro_adv/        # ESP32 固件、传感器驱动、校准与热点门户、构建配置
├── include/miot_ble/       # 米家 BLE 协议栈头文件
├── src/                    # 米家认证、加密、广播和属性实现
├── port/esp32/             # ESP32 平台移植层
└── docs/images/            # 文档图片（App 截图与捐助收款码）
```

更多实现细节与协议说明请查看[固件说明](esp32/t3pro_adv/README.md)。

## 参考与致谢

- 硬件拆解与引脚参考：[louliangsheng/daikin-air-sensor](https://github.com/louliangsheng/daikin-air-sensor)
- 米家 BLE 通信协议栈：[haohaozi328-arch/miot-ble-sdk](https://github.com/haohaozi328-arch/miot-ble-sdk)
- 结构与文档参考：[jim7899/daikin-ss006](https://github.com/jim7899/daikin-ss006)

## 免责声明

本项目仅用于个人学习、研究与硬件改造实验。刷机会清除原厂固件，并可能导致设备失去保修或无法恢复原功能，请在操作前自行备份并承担相关风险。

PID `0x9AB9` 属于米家量产设备，请勿将本项目用于商业用途、批量伪造或其他侵犯相关权利人权益的场景。项目与小米、米家、大金均无官方关联或背书。

## 许可证

本项目采用[自定义非商业许可](LICENSE)：允许个人学习、研究与非商业用途的复制、修改和分发，**禁止任何商业用途**。分发衍生作品时需保留版权声明与本许可，并继续采用相同许可。

内嵌的 miot-ble-sdk 等第三方代码遵循其各自的原始许可，本许可不改变其条款。

## 捐助支持

如果这个项目对你有帮助，欢迎通过微信或支付宝扫码支持后续开发与维护。捐助完全自愿，感谢你的支持！

<p align="center">
  <img src="docs/images/shoukuanma.png" alt="微信支付和支付宝捐助二维码" width="720">
</p>

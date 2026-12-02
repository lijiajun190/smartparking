# ESP32-S3 智能车库网关（监控、维护与 STM32 OTA）

开发平台：ESP32-S3，容量按此前用户确认的 N16R8 记录。开发框架：本机已安装的 ESP-IDF v6.1.1。

当前入口为 `main/app_main.c`。源码按职责分为 `components/gateway_app`（应用与功能服务）、`components/gateway_platform`（ESP-IDF 适配）和 `components/gateway_common`（引用外层公共协议）。从入口和 `gateway_app.c` 开始阅读，详细模块职责、依赖方向与任务归属见 [代码阅读指南](docs/architecture.md)。

当前提供监控、维护命令、HTTPS 签名包下载、双 Flash 暂存和独立 Bootloader 块服务。共享协议为 v3，须与迁移到 0x08010000 的 F411 应用和独立 Bootloader 配套；OTA 的公钥、发布、恢复与验收见 [M7_VALIDATION.md](../md/M7_VALIDATION.md) 和 [M8_VALIDATION.md](../md/M8_VALIDATION.md)。未使用的 hello_world 示例已在源码清理时删除。

P0 收尾已增加任务健康监督和配置检查，详见 [代码收尾与回归记录](../docs/p0_software_completion.md)。正式发布使用 `Use release configuration checks`，要求 MQTT TLS 并拒绝示例服务器；默认开发配置继续支持 UART-only。完整发布工具见 [发布说明](../tools/README.md)。

P1 已增加 `garage/{device_id}/diagnostics`，每 5 秒在业务上报后发送一次诊断快照，离线时写入日志。统一软件检查命令为 `python tools/check_project.py --mode all`，详见 [P1 记录](../docs/p1_software_completion.md)。

## 硬件记录与开发范围

ESP32 替换 SIM800L，通过手机热点联网，提供 UART 与 MQTT 监控、受限维护和 STM32 固件下载转发。项目没有摄像头功能需求，当前也未接入摄像头驱动或图像采集。

用户提供的引脚图、完整排针转录、SDK 核对结果和 F411 接线候选见 [ESP32-S3 引脚记录](../docs/esp32s3_pinout.md)。原图 USB 信号标注与 ESP32-S3 SDK 不一致：芯片原生 USB 为 GPIO20=D+、GPIO19=D-，不能照原图的 GPIO21=D+、GPIO20=D- 使用。UART 候选为 ESP32 GPIO17/TX、GPIO18/RX，尚待实板验证。

## 打开与编译

1. 在 VS Code 的 ESP32 Profile 中，选择“文件 → 打开文件夹”，打开 `D:/stm32/stm32f4SmartParking/esp32`，不是外层目录或 STM32 工程。
2. 执行 `ESP-IDF: Select Current ESP-IDF Version`，选择 v6.1.1。
3. 执行 `ESP-IDF: SDK Configuration Editor`，打开 `Smart Parking Gateway` 配置热点和 MQTT；留空 SSID 可先验证 UART。
4. 执行 `ESP-IDF: Build Your Project`。目标为 esp32s3，项目名为 parking_gateway。首次编译会获取官方 espressif/mqtt 组件，版本由 dependencies.lock 固定。

如果插件命令没有反应，可在该工程的 PowerShell 终端依次运行：

```powershell
. 'C:/Espressif/tools/Microsoft.v6.1.1.PowerShell_profile.ps1'
Set-Location -LiteralPath 'D:/stm32/stm32f4SmartParking/esp32'
$env:PYTHONUTF8 = '1'
idf.py menuconfig
idf.py build
```

第一个命令加载安装器生成的开发环境，仅作用于当前终端。若本机策略阻止脚本运行，保留完整错误并另行处理，不需要更改全局策略。

在 `Smart Parking Gateway` 填写：热点 SSID/密码、Broker URI（例如 `mqtt://192.168.1.100:1883`，按实际地址替换）、MQTT 账号/密码及唯一 device_id。手机热点需启用 2.4 GHz，Broker 必须从该热点网络可达；不要把 127.0.0.1 当作电脑地址。使用 mqtts:// 时启用证书 bundle 校验及 SNTP 对时，私有 CA 需另配。配置保存在本地 sdkconfig，不在文档中填写实际密码。

启用远程维护时，在同一菜单打开 `Enable remote maintenance commands`，先配置 Broker 发布者 ACL。维护命令只允许进入/退出维护；需要先接收非 retained 的 command_window，按当前会话/挑战发送命令，再检查 command_ack。退出维护后必须本地重新回零。未启用时继续按只读网关使用。

启用 OTA 时再打开 `Enable signed STM32 firmware download and install commands`，填写 HTTPS URL，并配置与 F411 Bootloader 一致的发布公钥。默认全零公钥拒绝镜像，OTA 开关默认关闭。ota_prepare 下载暂存、ota_install 请求主控安装；通常先进入维护，下载完成后用新挑战安装。应用损坏时恢复窗口只接受 ota_prepare，Bootloader 可直接请求已暂存包。

## 配置边界

- 芯片为 esp32s3，Flash 配置为 N16R8 所示的 16 MB；烧录时仍应核对工具检测结果。
- 使用项目 partitions.csv：NVS/PHY 保留原地址，factory 从 0x10000 开始、大小 2 MiB；新增 stm32_stage0/1，位于 0x210000/0x250000、各 256 KiB。旧 sdkconfig 应选择 Custom 并填写 partitions.csv，烧录时配套更新分区表。这是 F411 包暂存，不提供 ESP32 自身 OTA。
- 保持框架默认 Flash 模式/频率，不启用 PSRAM 或板载 LED。
- UART1 默认 TX=GPIO17、RX=GPIO18；对应 F411 PA3/RX、PA2/TX，共地。先断开 SIM800L 信号连接；两板各自供电，信号为 3.3 V。F411 构建需明确 GSM=OFF/Gateway=ON，无需修改 CubeMX。
- SSID 留空时输出 `No hotspot configured: UART-only mode`；Broker 留空时仅验证 UART/Wi-Fi。首次构建未代填实际热点或 Broker。
- 当前主控制台使用 UART0，次控制台启用 USB Serial/JTAG。两只 USB 插座的实际走线和可用日志通道需结合板级资料或实板验证，不能仅凭功能引脚图确定。
- 编译成功仅证明构建环境和源码可用；未连接实板验证前不算烧录或启动成功。

## 烧录与输出

连接 USB 数据线后，在 VS Code 执行 `ESP-IDF: Select Port to Use`，选择新出现的实际 COM 口，再执行 `ESP-IDF: Flash (UART) Your Project` 和 `ESP-IDF: Monitor Device`。首次写入会替换板上现有应用，应先确认没有需要保存的厂商固件。

命令行方式：把以下 COMx 替换为实际端口后执行：

```powershell
idf.py -p COMx flash monitor
```

预期出现 `Gateway UART1 TX=17 RX=18, 115200 8N1`。未配置网络时每秒打印 UART 在线、状态新鲜度及年龄。接通 F411 应用后应取得完整快照；若主控在 Bootloader 中，应用状态保持失效，ota/status 显示恢复/编程状态。网关不执行 hello_world 的倒计时重启。退出串口监视器通常用 Ctrl+]。

联网后使用 MQTT 客户端订阅 `garage/parking-f411-01/#`（自定义 ID 时替换）。检查 status、slots 和 event；首次收到的 retained 消息仅作缓存，须确认会话内 uptime 继续推进并实现接收端超时。未知、过期、离线输入不可显示成空闲。完整字段和通知丢失边界见协议文档。

## 构建目录与验证

日常构建统一使用 `build/`，产物为 `parking_gateway.elf` 和 `parking_gateway.bin`，配套同目录的 bootloader 和分区表。`build_network/` 使用测试公钥、占位热点及 HTTPS/MQTT 地址，只用于验证联网、维护和 OTA 功能分支的编译。

ESP32 服务层测试位于 `tests/`；共享协议和升级回归仍位于 `../SmartParking/tests/`，运行方式见 [代码阅读指南](docs/architecture.md)。软件验证不代替烧录、真实热点/Broker/TLS 或实板掉电升级验收。

历史 `build_m5`、`build_m6`、`build_m8` 等目录仅保留阶段产物，VS Code 中已隐藏；验证记录见 [开发历史](docs/history.md)。

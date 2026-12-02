# ESP32 网关代码阅读指南

本工程按职责分层。M5、M6、M8 只表示历史开发阶段，当前源码统一维护一套。

## 目录与依赖

```text
esp32/
├── main/
│   ├── app_main.c                 唯一入口
│   ├── Kconfig.projbuild          项目配置菜单
│   └── idf_component.yml         托管组件版本声明
├── components/
│   ├── gateway_app/              应用编排、链路、命令、上报、升级服务
│   │   ├── include/              对入口和测试开放的接口
│   │   └── private/              组件内模块接口
│   ├── gateway_platform/         ESP-IDF 外设、网络和存储适配
│   │   └── include/              不暴露 ESP-IDF 句柄的操作接口
│   └── gateway_common/           构建工程外层 common/，不复制源文件
├── tests/                        ESP32 服务层主机测试
├── docs/                         阅读指南和历史记录
├── sdkconfig.defaults            默认配置
├── partitions.csv                分区布局
└── build/                        日常构建产物
```

依赖方向：`main -> gateway_app -> gateway_platform -> gateway_common`。
`gateway_app` 也直接使用 `gateway_common` 的协议和纯 C 规则。平台层通过注册的回调通知应用，不能包含 `gateway_app` 的头文件。FreeRTOS 任务、队列和锁仍由所属服务管理，不再集中放在入口中。

## 从哪里开始读

1. `main/app_main.c`：调用 `gateway_app_start()`。
2. `gateway_app/gateway_app.c`：初始化顺序、Wi-Fi/MQTT 回调接线、网络任务循环。
3. 按功能继续阅读下面的模块，最后再查看平台实现和 `common/` 中的编解码。

| 功能 | 服务模块 | 平台模块 |
|---|---|---|
| 与 STM32 通信 | `gateway_link.c`：轮询、解析和分发帧、保存状态快照、接收事件 | `uart_port.c`：UART1 初始化和字节收发 |
| 远程维护 | `gateway_commands.c`：会话、挑战窗口、重复请求、剩余时限、重试、ACK | `mqtt_transport.c`：MQTT 分段消息通知 |
| 状态上报 | `gateway_telemetry.c`：主题、JSON、上报周期和 retained 策略 | `mqtt_transport.c`：发布与订阅、连接及重连 |
| 联网 | `gateway_app.c`：连接状态对业务的影响 | `wifi_station.c`：热点、SNTP、断线重连 |
| 固件升级 | `gateway_ota.c`：升级状态、版本限制、验签流程、Bootloader 取块响应 | `https_download.c`：HTTPS 读取；`firmware_store.c`：双分区暂存和提交 |
| 基础运行环境 | 各服务调用统一时钟和随机数接口 | `gateway_runtime.c`：NVS 初始化、单调时钟和随机数 |
| 网关诊断 | `gateway_telemetry.c`：业务上报后每 5 秒发布一次诊断 | `gateway_diagnostics.c`：计数、资源和心跳快照；离线输出日志 |

## 任务和状态归属

| 任务 | 栈大小 / 优先级 | 工作 |
|---|---|---|
| `GatewayNetwork` | 8192 字节 / 4 | 每 50 ms 轮询 Wi-Fi/MQTT 重连和上报服务 |
| `GatewayUart` | 4096 字节 / 5 | 独占 UART 收发；轮询主控；执行命令发送和升级帧回复 |
| `FirmwareDownload` | 8192 字节 / 3 | 异步下载、验签、写入和提交暂存包 |
| `GatewayHealth` | 3072 字节 / 6 | 每 500 ms 检查三个业务任务进展，异常重启网关，自身受 TWDT 保护 |

MQTT 与 Wi-Fi 回调仍运行在 SDK 自己的任务中。目录拆分时保留原三个业务任务，后续 P0 增加独立的健康监督任务。监督检查任务进展，正常断网及空闲下载不会判为故障。

- 链路模块持有监控快照、版本号、事件队列和丢弃计数，外部只能读取副本或取走事件。
- 命令模块持有会话、窗口、去重账本和命令/ACK 队列。待执行命令的重试状态仅由 `GatewayUart` 更新；MQTT 重连清空队列并更换会话，UART 观察到新会话后取消旧执行状态。
- OTA 服务持有升级视图、活动暂存槽和当前传输状态。平台存储模块只持有分区句柄，不决定版本策略或可安装状态。
- Wi-Fi/MQTT 各自持有连接标志和重连计时，不向业务层暴露 SDK 事件组或客户端句柄。
- 上报模块只读取快照，保留原有新鲜度判断、周期上报和断网事件丢弃策略。

## 升级路径

`MQTT ota_prepare -> command service -> OTA download task -> HTTPS -> inactive staging slot -> verify -> commit header`。

包头仍是最后提交的内容；下载失败或写入中断不能替换上一个有效包。

`Bootloader request -> GatewayUart -> OTA service -> firmware_store -> GatewayUart reply`。

下载任务不直接写 UART，所有监控、维护命令和升级回复经过同一收发任务。

## 构建与测试

在 ESP-IDF 终端中打开 `esp32`，使用 `idf.py build`；输出统一位于 `build/`。`sdkconfig`、配置项名称、协议 v3 和分区布局保持兼容。项目菜单仍位于 `main/Kconfig.projbuild`。

在仓库根目录使用以下主机测试。`tcc` 不在 PATH 时，用 `-CompilerPath` 指定实际编译器。

```powershell
./esp32/tests/run_tests.ps1 -CompilerPath 'D:/Program Files/Polyspace/R2020b/sys/tcc/win64/tcc.exe'
./SmartParking/tests/run_gateway_tests.ps1 -CompilerPath 'D:/Program Files/Polyspace/R2020b/sys/tcc/win64/tcc.exe'
./SmartParking/tests/run_ota_tests.ps1 -CompilerPath 'D:/Program Files/Polyspace/R2020b/sys/tcc/win64/tcc.exe'
```

OTA 测试继续使用 `SmartParking/tests/build` 的测试包和公钥；首次运行前按 M7 验收文档生成样本。测试直接编译当前 `gateway_ota.c`、HTTPS 和存储适配模块，覆盖写入中断和恢复，不使用旧路径的副本。

`build_network/` 是使用测试公钥和占位网络地址的编译验证目录；不用于直接部署。历史 `build_m*` 产物保留，VS Code 已隐藏这些目录、日志与托管依赖，详情见 `history.md`。

## 本次整理验证（2026-11-23）

- ESP-IDF v6.1.1 默认配置构建通过：`build/parking_gateway.bin`，229,584 字节。
- 启用联网、维护和 OTA 的测试配置构建通过：`build_network/parking_gateway.bin`，1,060,352 字节；日志为 `build_network/build.log`。复跑命令为 `idf.py -B build_network -D SDKCONFIG=build_network/sdkconfig build`。
- 原有运动、输入、恢复、协议和维护回归 148 组通过；升级回归 23 组通过，含 367 个安装中断点。
- 新增命令服务测试 9 组通过：开启命令时 8 组，关闭命令时 1 组；日志为 `tests/build/service_tests.log`。合计 180 组主机测试通过。
- 本轮未执行烧录或实板联网、运动、掉电升级验收。

后续 P0 已补充任务监督、配置检查、驱动健壮性与发布工具；当前构建和完整回归记录见 [P0 代码收尾](../../docs/p0_software_completion.md)。

P1 已补充统一诊断、OLED 局部刷新、STM32 界面/RFID 服务拆分及统一检查入口，最新范围与结果见 [P1 代码收尾](../../docs/p1_software_completion.md)。仓库根目录运行 `python tools/check_project.py --mode all` 可生成独立报告并重建五种验证配置。

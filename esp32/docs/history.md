# ESP32 网关开发与验证历史

以下记录保留阶段名称和当时的产物路径，不代表当前代码入口。当前代码和构建方式见 [README](../README.md) 与 [代码阅读指南](architecture.md)。

## 初始示例

2026-11-22 使用本机 ESP-IDF v6.1.1 完成首次编译，输出 `Project build complete`；目标 esp32s3、Flash 16 MB。当时产物包括 `build/hello_world.elf`、`build/hello_world.bin`、Bootloader 和分区表，未执行烧录或实板启动验证。初始示例在 2026-12-02 源码清理时删除，当前 `build/` 用于网关固件。

## 监控和维护

2026-11-23 完成 M5 网关代码和主机验证，产物位于 `build_m5/`；同日完成 M6 v2 协议和受限维护命令，产物位于 `build_m6/`。`build_m6_network/` 使用占位热点和 Broker，是编译验证配置。M6 后必须配套更新 F411，不能与旧 M5 v1 固件混用。

## 签名升级

M7/M8 完成独立 UART Bootloader、HTTPS 下载、双暂存和升级转发，阶段产物位于 `build_m8/`、`build_m8_network/`；后者使用测试公钥与占位网络地址。阶段验证记录为 M1–M6 共 148 组，新增升级 23 组，合计 171 组，安装另覆盖 367 个中断点。该记录不代表已经完成实板升级或真实 TLS/Broker 验收。

## 按职责分层

同日按职责拆分原 `main/gateway_main.c` 和 `main/ota_gateway.c`：入口、功能服务、平台适配和公共协议分别管理，任务数量、协议 v3、配置项和分区布局保留。日常构建恢复使用 `build/`；功能齐全的测试配置使用 `build_network/`。新增 ESP32 命令服务测试，原升级测试更新为直接编译拆分后的服务、HTTPS 和存储模块。

历史构建目录和日志保留在原位置，以便核对阶段记录；编辑器隐藏这些产物，避免影响日常阅读。原源码迁移前副本位于 `build/refactor_before/`。

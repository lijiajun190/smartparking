# 固件打包与发布

## 统一软件检查

在仓库根目录运行 `python tools/check_project.py --mode all`，会顺序执行主机测试及五种固件构建。`--mode tests` 只运行主机测试。该命令不会烧录，也不会修改正式发布公钥。

工具优先使用 PATH，可通过 `--compiler`、`--powershell`、`--cmake`、`--ninja`、`--arm-compiler`、`--idf-profile` 指定本机路径；当前机器已有安装路径也可自动定位。Python 环境需要具备现有 `cryptography` 和 `pyserial` 依赖。

每次运行创建新的 `SmartParking/build/software_checks/<时间>/`，写入 `summary.json`、`summary.md` 及逐项日志；任一阶段失败即停止，C 主机测试的编译告警也会阻止通过。已有报告目录不会覆盖。报告记录退出码、测试组数、工具路径、固件大小与 SHA-256。

验证固件位于 `SmartParking/build/software_gateway/`、`SmartParking/build/software_gsm/`、`Bootloader/build_software_test/`、`esp32/build_verify_default/`、`esp32/build_verify_network/`。联网配置使用测试热点、`.invalid` 服务器及测试公钥；正式部署使用下面的发布流程。

`firmware_tool.py` 保留原有 keygen、pack、inspect、factory、serve 命令。`release_firmware.py` 在发布前核对两个芯片与应用构建，再集中生成发布目录；不会烧录设备。

## 构建身份

当前 F411 CMake 目标在生成 BIN 后，自动输出：

- `firmware_version.txt`：构建配置中的版本。
- `firmware_build.json`：同次构建的版本与 BIN SHA-256。

签名包的版本必须与应用编译版本一致。已有构建目录需要重新构建，以生成新的身份文件。不要手工编辑该文件来绕过检查。

以下命令自动读取与 BIN 相邻的版本文件。仍可显式指定 `--version`，但与构建信息不一致时会被拒绝；无构建信息的原始测试镜像仍支持显式版本。

```powershell
python tools/firmware_tool.py pack --image SmartParking/build/release_10801/SmartParking.bin --private keys/release_private.pem --output release_10801.pkg
python tools/firmware_tool.py inspect release_10801.pkg --public keys/release_public.pem
```

## 完整发布目录

先使用同一发布公钥构建 F411 Bootloader 和 ESP32，应用启用 Gateway/OTA 并关闭 GSM。ESP32 正式配置需打开 `Smart Parking Gateway -> Use release configuration checks`，填写真实热点、mqtts Broker 和 HTTPS 地址，启用命令与 OTA。保持 Broker 设备账户/发布者 ACL 配置与现有约定一致。

```powershell
python tools/release_firmware.py --app-build SmartParking/build/release_10801 --boot-build Bootloader/build_release --gateway-build esp32/build_release --private keys/release_private.pem --public keys/release_public.pem --output-dir releases/10801
```

工具完成以下检查后才创建输出目录：

1. 应用 BIN、编译版本与构建摘要一致，向量和镜像范围合法。
2. 私钥与公钥匹配，两端 CMake/sdkconfig 指向的公钥一致，实际 Bootloader/ESP32 BIN 中也包含该公钥，避免配置已改而固件未重编。
3. 两端应用大小与支持的分区相符，命令/OTA 与 F411 网关配置已启用。
4. 正式配置使用 TLS 和真实服务器域名；开发配置必须显式传入 `--development`，输出清单会标记为 development。
5. ESP32 配套烧录文件均位于指定构建目录内，应用烧录地址与当前布局一致。

输出包含 `f411.pkg`、Bootloader、应用、首次安装元数据、ESP32 应用/Bootloader/分区表、公开公钥和 `manifest.json`。清单记录文件大小、SHA-256、公钥指纹和烧录地址；工具不复制私钥或 sdkconfig 配置文件。网关固件仍包含编译时填写的网络配置。目录通过临时暂存后整体提交，已有目录拒绝覆盖。

首次部署仍按 [M7_VALIDATION.md](../md/M7_VALIDATION.md) 备份停车日志、保留扇区 6/7，并处理元数据 B 和持久维护锁定。生成发布目录不等于已完成设备安装。

## 工具测试

```powershell
python tools/test_release_firmware.py
```

测试仅在临时目录中使用临时 P-256 密钥和样本，不修改工程发布公钥或真实私钥。代码与构建回归结果见 [P0 收尾记录](../docs/p0_software_completion.md)。

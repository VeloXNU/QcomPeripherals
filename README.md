# QcomPeripherals

面向高通骁龙平台（SM8650 / SM8550）的通用 iOS 周边设施统一仓库，通过编译期硬件抽象接口（`include/Peripheral.h`、`include/PeripheralRegistry.h`）、芯片级后端（`chips/`）、SoC 平台适配（`platform/`）、板级声明清单（`models/*.json`）与 iOS 版本隔离层（`adapters/`）实现多芯片/多机型统一接入与模块化构建。当前主力真机验证平台为 **qvanise**（SM8650，iPadOS 18.6.2 `22G100`），同时保持 **iPadOS 27 (`24A446`)** 独立模块编译兼容。仓库仅在本地维护（未经明确授权不推送远端）。

## 外设目录与真机状态（qvanise / 22G100）

| 目录 | 子系统 | 硬件 / 协议实现 | iOS 18 真机状态 | iOS 27 状态 |
|---|---|---|---|---|
| `wireless/wifi` | Wi-Fi | WCN7850 / QCN9274 (`ath12k`, PCIe MHI) | 已验收（5785 MHz 关联、DHCP、设置重连） | 模块编译通过 |
| `wireless/bluetooth` | 蓝牙 | WCN7850 / WCN6855 (GENI UART H4 + Standard HCI + `BTAudioHALPlugin`) | 已验收（BLE 广播/扫描/连接/GATT 读写/双向 ACL `tx=28/rx=27`） | 模块编译通过 |
| `audio` | 音频 & 麦克风 | ADSP GPR + AudioReach + 4×AW88261 + WCD939x SoundWire + `QcomAudio.driver` HAL | 已验收（外放 4 路锁相 + 麦克风采集 + 语音备忘录真机录放） | `Audio.o` + HAL 编译通过 |
| `thermal` | 温度监控 | SM8650 / SM8550 TSENS v2 3 控制器只读采样 | 已验收（SM8650 44/44 传感器实时采样，无越限） | `Peripherals.o` 编译通过 |
| `power` | 电池 / 电源 | PMIC GLINK (`PMIC_RTR_ADSP_APPS`) + `IOPMPowerSource`（标准 & 双电量计档位） | 已验收（100% / 4476 mV / 9804 mAh / 状态栏充电图标） | `Peripherals.o` 编译通过 |
| `sensors` | 传感器 | ADSP QRTR + Service Locator + QMI SSC (`ambient_light`/`accel`/`gyro`/`mag`) + FastRPC SMMU + HID 桥接 | 已验收（4 路传感器实时流，`nt01_sensor_snapshot` 对接 HID） | `Peripherals.o` 编译通过 |
| `display` | 面板背光 | 平台 DPU DCS 背光接口 | 平台内置（`backlight=ready`） | 接口就绪 |
| `haptics` | 触觉马达 | `QcomHvHaptics` PMIC SPMI 寄存器编解码器 + 主机边界单测 | 板级无物理马达（`haptics="none"` -> `disabled`） | 头文件就绪 |

## 共享层与适配

| 层 | 责任 |
|---|---|
| `include/`, `core/` | 通用错误码 `Result`、`PeripheralRegistry<N>` 运行时状态机、供电投票与共享总线基类 |
| `chips/` | 按芯片厂商隔离驱动：WCN7850 / WCN6855 / QCN9274、AW882xx 功放、`QcomHvHaptics` |
| `drivers/` | 上游 `Ath12kWifi` 与 `QcaBluetooth` 源码与锁定摘要清单 |
| `platform/sm8550/`, `platform/sm8650/`, `platform/qcom/` | SoC 寄存器、SMMU、GENI、ADSP/GLINK/QRTR/FastRPC、TSENS v2、Battmgr 与 `PeripheralRegistryRuntime` |
| `iokit/` | Apple80211 请求与事件、网络接口、固件读取 |
| `models/` | 机型清单（如 `models/qvanise.json`），由 `tools/{radio,audio,peripheral}_model.py` 自动选择编译宏与硬件组合 |
| `adapters/` | `xnu-11417` (`22G100` HAL 覆盖挂载、Audio 首选项、`zba1:` boot-args 解压) 与 `xnu-12377` (`24A446`) 适配 |

新增芯片/机型接入约定：
1. 新外设接口统一使用 `include/Peripheral.h` 的返回语义，硬件芯片寄存器/协议放 `chips/<chip>/`，SoC MMIO 参数放 `platform/<soc>/` 或 `platform/qcom/`，板级接线与选项声明放 `models/<model>.json`。
2. `tools/peripheral_model.py` 读取 `models/<model>.json` 中的 `peripherals` 字段并自动生成编译期选型宏（`-DQP_PERIPHERAL_SOC_*`、`-DQP_BATTMGR_*`、`-DQP_HAPTICS_*`、`-DQP_SENSORS_FASTRPC`）。
3. 运行时可通过引导参数细粒度开关各模块：`adsp=3 audio=5`、`battery=0|1`、`thermal=0|1`、`sensors=0|1`。

## 来源

Ath12kWifi 取自编译机版本 84e02e0c0a3354c341c76affef582c7c41883f1f。QcaBluetooth 和板级移植取自 nt01-kit ba067da83858ba8949adf650c1dcfc0fcc9c9158。SM8550 支持代码来自 22G100 工程及配套 SDK。保留组件各自的许可和来源记录。固件、上游依赖缓存、连接资料和编译产物不入库。

## 构建和验证

Ubuntu 仓库位于 `~/ios-prj/QcomPeripherals`。双无线模块名为 `QcomPeripherals.o`，单独构建仍使用 `Wifi.o` 和 `Bluetooth.o`。已有构建目录保留旧路径的符号链接以兼容依赖缓存。新环境直接使用新名称。

Ubuntu 执行 `tools/test.sh`。首次运行会按上游锁定摘要准备蓝牙源码。Mac 主机名为 `user@mac-build-host`，工作目录为 `/Volumes/data/QcomPeripherals`。同步源码时排除 .git、out、deps 和 __pycache__。构建机提供 Xcode、Homebrew LLVM、配套的 XNU 编译记录和原始内核链接输入。

* iPadOS 27 使用 `tools/mac-build.sh 27 --module-only`，输出 out/24A446/QcomPeripherals.o，需在主工程完成内核集成和真机验证。
* iPadOS 18 使用 `tools/mac-build.sh 18 --wifi-only --service`，先将 22G100 系统 DMG 只读挂载在 out/os18。服务构建检查版本摘要，保留全部原有任务。结束后卸载镜像。双无线构建去掉 `--wifi-only`，22G100 会为 station 启用 AArch64 指令提取和函数序言、尾声共享。
* Mac 模拟重连测试先构建 `python3 drivers/Ath12kWifi/tools/build-supplicant.py --target host`，然后执行 `python3 tests/test-v7-reconnect.py --driver drivers/Ath12kWifi --out out/reconnect-test`，每次指定新输出目录。
* 18 的内核文件从 Mac 的 out/22G100 复制到 Ubuntu 新的 out/批次名 目录。将 out/service18 同步回 Ubuntu。执行 `python3 tools/prelink18.py 批次名`、`python3 tools/firmware18.py`、`python3 tools/package-service18.py`。保留基准图形包，按清单校验外部固件。使用 18 工程的独立打包和串行临启流程。禁止复用不同内核的映射表。
* `python3 tools/fps.py 0x6ba0d3df 0x6baeeac1` 比较同一触摸脚本的五个场景。未联网的测量不能代替联网验收。

## 模块选择

`--model qvanise` 选择引脚和时钟配置，不使用序列号。新增机型在 models 中提供同名的配置头和 JSON。配置头定义接线，JSON 分别选择 wifi 和 bluetooth 芯片目录。编译和打包的 --model 必须一致。只有总线、时序与供电协议一致的机型才能直接复用平台实现。芯片标识和后端在 chips 中独立维护。公共驱动通过 adapters/kernel 调用已有平台 ABI。

`--module-only` 生成可重定位模块，默认包含两种无线功能。可选 `--bluetooth-only` 或 `--wifi-only` 生成单独模块。三种产物是互斥的构建选项，都含共享供电代码。iOS 18 和 27 共六种组合已通过编译及模块链接检查。iOS 18 单 Wi-Fi 和双无线均已临启。22G100 的标准 HCI 配置已在设置中显示蓝牙开启及附近设备。未测试配对、音频和断开重连。

连接请求只复制已定义的结构前缀。当前支持版本 1 的两种认证字段宽度，通过扫描记录匹配 SSID 和可选 BSSID，再读取密钥参数。新增尾部字段不改变前缀解码。未知版本、歧义、截断、无匹配结果时拒绝连接。隐藏网络和未扫描到的网络尚未验证。

## 关联请求如何兼容新版系统

设置中选择网络后，系统向驱动发送 kAssociate 请求。592、656、900 表示整份请求的字节数。驱动只需要其中的网络和密钥字段。旧样本的网络字段从偏移 12 或 16 开始，22G100 的 900 字节样本与 656 字节样本都从 16 开始。

`iokit/apple80211/Association.h` 先检查版本，再按已知布局验证剩余长度和网络标识。只有一个候选与扫描记录匹配时，才检查密钥长度和网络是否加密。布局不明确、版本未知或所需字段不完整都拒绝。已知前缀以后的内容可扩展。若新版改变前缀，需要添加有样本和边界测试的布局，避免在整包中搜索密码或按总长度猜测。隐藏网络缺少匹配记录时不在本次验证范围。

[真机记录](VALIDATION.md)

## iPadOS 18 双无线实验

在完成上述 Wi-Fi 服务打包后，用以下步骤取得固件并生成独立候选。命令中的 combo18 为已经预链接的双无线批次目录。每次打包需使用新批次。未指定 --bluetooth 时只启动 Wi-Fi。

```sh
python3 ../nt01-kit/src/kernel/scripts/stage-bluetooth-firmware.py out/bt-stage --source out/qca-cache --fetch
python3 tools/pack18.py combo18 --bluetooth
```

打包器按芯片清单复核固件大小及 SHA-256，把蓝牙固件放入批次目录的 dual.bin，保留原来的 Wi-Fi 服务包。旧版系统的供电接口仍依赖原有 Wi-Fi 参数，蓝牙使用独立短开关 -bt。不要删减原有启动参数来腾出位置。

22G100 早期组合镜像的 bluetoothd 反复退出。下方标准 HCI 配置已有设置页扫描证据，数据传输仍待验证。27 的用户态适配只对其目标系统有效。

## 第二种蓝牙芯片

WCN6855 使用锁定版本的 Linux btqca 初始化分支，包含 ROM 2.1 的固件名称回退、板号 NVM 回退和通用 NVM 路径。固件摘要取自 Ubuntu 的 linux-firmware 包，版本在 chips/wcn6855/firmware/bluetooth.json。使用匹配的文件时先把 qca 下的 hpbtfw21.tlv.zst、hpnv21.bin.zst、hpnv21g.bin.zst 解压至 out/qca-cache。固件文件不进 Git。

构建时用型号的 bluetooth 字段选择芯片，驱动读取固件的白名单与打包器使用同一份清单。tools/test.sh 在模拟控制器上分别运行两种芯片的 Linux 初始化代码。WCN6855 尚无真机验收。Wi-Fi 的适配范围见下表。

## Wi-Fi 芯片与固件格式

| 型号 | PCI 标识 | 输入文件 | 证据 |
|---|---|---|---|
| WCN7850 hw2.0 | 17cb:1107 | amss.bin、m3.bin、board-2.bin | qvanise 平板真机 |
| QCN9274 hw2.0 | 17cb:1109 | firmware-2.bin、board-2.bin | 模块链接、真实固件解析和打包，未上机 |

两个型号使用同一份 ath12k station 接口，Linux 驱动根据 PCI 标识选择对应的硬件操作、MHI 及 QMI 配置。API 2 预检从缓存中取出 AMSS 视图，常规驱动仍可读取完整容器。按型号清单分别选择 Wi-Fi 和蓝牙，不能把一块板的接线参数直接用于另一块板。

Ubuntu 的 firmware18.py --source 和 pack18.py --bt-source 可以直接读取未压缩或 .zst 文件，均校验解压后长度和 SHA-256。运行 `python3 tests/test_firmware.py /lib/firmware` 可验证本机 QCN9274 和 WCN6855 固件。测试只写临时目录，不操作平板。

### 蓝牙厂商命令边界

22G100 的系统机型选择可能使 Apple 蓝牙服务向高通芯片发送 Broadcom 厂商命令。芯片后端的 standardHostOnly 声明系统主机侧仅支持标准 HCI。iOS 18 适配器启用该策略时，H4 传输层在包边界识别厂商命令，向主机返回带原操作码的 Command Status（Unknown HCI Command）。高通固件初始化使用独立的内部命令队列。iOS 27 沿用既有用户态选择。该策略不改变系统机型，也不会模拟 Broadcom 功能。

使用 bash tools/test.sh 运行主机测试。带 --trace-bt-exit 的诊断构建会记录每次连接的前八条本地拒绝操作码，tools/check-bluetooth.py 可查看统计。诊断中 rejected_vendor 是本地拒绝计数，replies 仅统计控制器实际回复。蓝牙系统可用性仍需以设置页、稳定连接和扫描报告为准。

### 22G100 标准 HCI 配置

此配置使用独立的 out/service18-hci 和 out/22G100/standard-hci 目录，保留普通 Wi-Fi 和仅启用 QCA 启动服务的两个目录。原版 bluetoothd 由本地系统镜像提供，构建器会核对 SHA-256。每次换系统构建号都需重新核对适配代码。

在 Mac 构建主机上使用 `bash tools/mac-build.sh 18 --service --bt-product --trace-bt-properties --trace-bt-exit` 生成诊断内核和 out/service18。打包前检查内核中的服务路径。随后运行以下命令。

```sh
python3 adapters/xnu-11417/bluetool.py --bluetoothd "$BLUETOOTHD"
```

把 out/service18-hci 目录同步至 Ubuntu 项目同一路径，使用已预链接的 22G100 双无线内核打包。批次目录需包含 kernel.json、kernel.map.json 和 kernel.macho。验证脚本的两个目录依次为同内核的 QCA 启动服务基准和新候选。

```sh
python3 tools/package-service18.py --standard-hci
python3 tools/pack18.py btcomplete --bluetooth --standard-hci
python3 tests/test_bt_addon18.py out/btvendor/verified/payloads out/btcomplete/verified/payloads out/service18-hci/bin/bluetoothd
python3 tests/test_vendor_policy18.py "$BLUETOOTHD" out/service18-hci/bin/bluetoothd
```

最后一项使用 drivers/QcaBluetooth/tools/requirements-native.txt 的 Unicorn 环境。以上命令均不提交硬件任务。系统镜像、服务二进制、签名数据和固件保留在本地构建目录。

蓝牙验收时，把同时包含 usb-kernel.log 和 evidence.json 的目录传给以下工具。

```sh
python3 tools/check-run.py "$CAPTURE"
python3 tools/check-bluetooth.py "$CAPTURE" --require-le
```

默认蓝牙检查只评估传输通道与服务状态。加上 --require-le 后，还要求控制器实际发送过同一类 LE 扫描参数和启用命令，收到低功耗广播报告，且采集期没有通道关闭或串口错误。计数器包含停扫命令，不能仅凭次数判定扫描成功。设备是否在设置中出现、是否能够配对仍需单独核对。

### 双无线与帧率联合验收

在 Ubuntu 工作区，基准位于 nt01-ipados18/hw/artifacts/qvanise。联合验收使用同级 plugbench 仓库中的归档。脚本依次执行原五场景手势和蓝牙设置操作，保留原有等待时间。下列命令生成操作脚本和复核已有结果，不提交硬件任务。

```sh
cat ../nt01-ipados18/hw/scripts/repro_5scenes_home_swipe.txt tests/qw18_bt_settings.txt >out/qw18_fps_bt.txt
capture=../plugbench/artifacts/qvanise/0x6ba521d0
python3 tests/test_coexistence.py "$capture"
python3 tools/fps.py 0x6ba0d3df "$capture"
```

复核 screenshots/qw_bt_panel.png 和 qw_bt_settled.png 中的开关与设备列表。测试不会选择附近设备。帧率对比仅覆盖打开设置之前的五个场景，无法代表蓝牙音频并发负载。

包含 Wi-Fi 开关重连的版本用以下命令复核。操作顺序为五场景、Wi-Fi 设置、关闭再开启、等待自动加入、蓝牙设置。生成脚本不会提交任务，也不会输入密码。

```sh
python3 tests/device/combined.py >out/qw18_combined.txt
capture=../plugbench/artifacts/qvanise/0x6baa251d
python3 tests/test_coexistence.py --reconnect "$capture"
python3 tools/fps.py 0x6ba0d3df "$capture"
python3 tests/test_runs.py 0x6ba1d87e 0x6baeeac1
```

最后一项读取早期 Wi-Fi 专项测试，检查扫描缓存增长、忘记网络后重启不再加入、手动重新选择与下次开机自动加入。联合测试保留已保存的网络。控制器报告计数无法表示附近设备的去重数量，仍须查看截图。

0x6baa251d 的最后一张截图后缺少下一条蓝牙状态，严格检查会以 Incomplete capture 退出。用 combined.py --original-timing 可复现原脚本。默认版本把重连后 30 秒等待中的 17 秒移至最后一次截图后，保留五场景手势和总等待时间。尚未用新时间安排上机。

See [Windows HTTP and BLE stress tests](tests/stress/README.md) for the opt-in iOS 18 load image and result checks.

### 多个隐藏网络的扫描

Apple80211 请求 86 未带通配符且指定多个不同名称时，扫描适配器把它们作为一次定向扫描交给芯片。名称按原始字节去重，保留请求顺序和信道列表。仅查缓存的请求不会发送这些名称。含通配符的请求保持广播扫描，单个名称沿用原来的控制消息。当前支持最多 10 个名称和 32 个信道，仍受芯片自身能力限制。

内核和配套联网程序需要从同一版本构建。新内核在控制事件中复用 NW_CONTROL_ATTR_SCAN_SSIDS，旧联网程序不解析这个字段，可能回退到广播扫描。运行以下检查时在 Mac 项目根目录使用已锁定的依赖。

```sh
python3 drivers/Ath12kWifi/tools/test-mainline-runtime.py
python3 adapters/xnu-11417/build-supplicant.py --target host
python3 drivers/Ath12kWifi/tools/test-supplicant.py
```

### 独立批次与重连回归

可重定位模块允许引用宿主 XNU 的符号。构建后会检查未解析的 `_nw_wifi_`、`_qbt_` 入口，防止内部接口被优化器移除。完整镜像仍需执行内核链接和预链接。

对比内核时，先把已构建、已签名的服务目录复制到独立目录。示例中的 `out/candidate/service` 包含与内核同一版本的联网程序和标准 HCI 服务。以下两条命令使用同一个目录，生成物放在该目录的 packed 子目录中。打包后核对最终镜像中三个程序、启动配置和文件权限，再输出批次标签。

```sh
python3 tools/package-service18.py --standard-hci --service-dir out/candidate/service
python3 tools/pack18.py candidate --bluetooth --standard-hci --service-dir out/candidate/service
python3 tests/device/combined.py >out/candidate/gestures.txt
```

用共享测试台完成临时启动后，执行 `python3 tests/test_coexistence.py --reconnect "$CAPTURE"`。重连要求无需再次触摸即可关联并获得 DHCP 确认，后续 IPv4 地址有效且接收包数增加。单独的启动成功标记无法证明联网。

### ath12k 站点编号 0

固件给同一接入点的每次连接分配的编号可以不同。锁定版 ath12k 的
dp_peer.c 会登记编号 0，却在按编号查询时提前返回空指针。这会影响
wifi7/dp_rx.c 获取单播和组播加密类型，也影响 dp_tx.c 递交完成状态。
构建时通过 platform/qcom/ath12k-peer-zero.patch 修正该查询。保留
RCU 查表和原有编号上限。只有当前设备表里已经登记、无线链路和站点
指针一致的非 MLO 站点才能使用编号 0。空槽不会回退到其他站点。
此逻辑不依赖平板名称、系统版本或固定的接入点地址。

站点测试包含原始 C 函数的编译和模拟查表。硬件验收另见
tests/stress/README.md 的 --require-zero 模式，必须在设置中重新开启
Wi-Fi 后记录到明确的 0 映射，再检查 DHCP 和 Windows 下载。

### 系统频道查询

Station::channels 由芯片后端提供 MHz 快照，设备就绪和扫描结束时刷新。
Apple80211 的频道列表、频道信息和频段位图均由同一个 ChannelPlan
生成。当前系统适配器只编码 2.4 GHz 和 5 GHz，不把 4.9 GHz、6 GHz
或未关联时的零频率转换成错误频道。扫描候选列表不代表许可主动发射，
被动扫描和雷达限制仍由 cfg80211 执行。频道接口不修改国家码。

### 认证服务的版本隔离

两套系统共用 drivers/Ath12kWifi/tools/build-supplicant.py。iOS 18
适配器仅选择目标版本。编译器按版本分别输出到驱动目录下的
out/wpa-ios18 和 out/wpa-ios27，生成报告前核对 Mach-O 最低版本。
上游共用的源目录和临时链接产物在构建期间串行使用。旧的 out/wpa-ios
不再作为打包输入。要单独准备 18 的已签名服务，可在 Mac 上执行
`python3 adapters/xnu-11417/station18.py out/new-station`，输出目录应当未使用。

`bash tools/test-station.sh` 使用同一套模拟接入点测试开放网络、WPA2、
错误密码、指定频道、多名称扫描、接入点主动断开后的重连、混合字符密码、
8 和 63 字节密码以及 32 字节 PMK。输入均为合成数据。

### Windows 蓝牙广播核对

仅临时测试内核使用 `--test-ble-service <uuid>`，参数与 Windows GATT
服务及 iOS 压测程序的本轮 UUID 相同。计数器只匹配完整服务列表中的
指定 UUID，不保存设备地址或广播数据，不改变原有扫描和连接流程。
用 `tools/check-bluetooth.py` 的 `--require-test-service` 检查可连接广播。
这项检查不代表已建立连接，实际传输仍以双方读写和校验记录为准。

## 音频移植

来源为本地 nt01-kit 的 ba067da83858ba8949adf650c1dcfc0fcc9c9158。取用 iOS 27 的 ADSP、AudioReach、功放、编解码器、IOKit 服务与 HAL 源码。未引入原工程的自动录音、自动放音、系统进程修改及额外权限补丁。默认无线构建保持独立。

* models/*.json 选择 SoC、功放与编解码器。配套的型号头文件提供引脚、时钟、总线、固件内存和流标识。当前只实现 SM8650 + AW882xx + WCD939x。增加新组合需要实现适配并验证资源。未知组合会拒绝构建。
* platform/qcom/adsp 处理共享内存、消息和电源协议。platform/sm8650/audio 负责启动和音频路由。audio/dsp 实现 GPR 与 AudioReach 消息。chips/aw882xx 提供寄存器及声道操作。
* audio/kernel 和 audio/hal 共享 ABI v2，内核和插件需成对构建。输出为 48 kHz 双声道，输入为 48 kHz 单声道。输入请求中断 250 ms 后服务循环会请求停止采集，调度及 DSP 命令还需时间。停采清空输入环，超过环容量的读取补静音。此行为仍需实机验证。

在 Ubuntu 运行 tools/test.sh。在 m3-max.local 的 /Volumes/data/QcomPeripherals 构建。

```sh
python3 tools/build-audio.py --ios 18 --model qvanise
python3 tools/build-audio.py --ios 27 --model qvanise
tools/mac-build.sh 18 --model qvanise --audio-only
```

各版本在 out 下生成 Audio.o 与未部署的 QcomAudio.driver。独立内核在 out/22G100-audio 下。按现有预链接流程创建独立批次后，tools/pack18.py 的 --gpr-check 检查 DSP 应答，--amp-check 再配置 I²C 并读取四颗功放 ID，--adsp-survey 仅用于检查固件布局。三者互斥，都不发布音频服务。临启只走共享测试队列。用 python3 tools/check-audio.py <证据目录> 核对通信，功放轮追加 --amps。检查器不会判断 App 录放。

## 真机录放验收条件

1. 先核实 PCM 缓冲区由目标启动环境保留，确认系统音频进程有权独占服务，使用目标系统支持的方式加载对应版本的 HAL。验证输入输出路由以及系统麦克风权限。没有这些条件时保持诊断模式。
2. 在真机“语音备忘录”中由现场人员正常授权，录一段可辨认的测试短语，停止、保存，退出并重开 App。检查录音长度、波形、开头与结尾。拒绝权限时应无法录音。
3. 关闭蓝牙音频和外接输出，在平板内置扬声器回放该录音，现场确认内容相符、无明显丢字或爆音。暂停、拖动、再播放和第二次录音均需成功。确认播放期间和停止后无持续采集。
4. 在相同无线配置下复测五场景 FPS、P99 帧时与长帧，保留匿名结果，避免把个人录音放入仓库。没有实际回放证据就保持未验收。

## Phase 4/5 全外设合并构建与验收命令

```sh
# 1. Ubuntu 主机 ASan/UBSan + 检查器单元测试
bash tools/test.sh

# 2. Mac 构建 iOS 18 (22G100) 全外设合并内核（__QCOM_EXEC 分段承载全外设代码）
python3 tools/build.py --ios 18 --model qvanise --service --bt-product --trace-bt-properties --audio --peripherals

# 3. Mac 回归验证 iOS 27 (24A446) 三套独立可重定位模块
python3 tools/build.py --ios 27 --module-only --model qvanise
python3 tools/build-audio.py --ios 27 --model qvanise
python3 tools/build-peripherals.py --ios 27 --model qvanise

# 4. Ubuntu 预链接、打包纯净生产服务包（双音频 HAL + 传感器资源）与 Guard 安全打包
python3 tools/prelink18.py <batch>
python3 tools/package-service18.py --standard-hci --service-dir out/<batch>/service \
  --audio-hal out/audio18/QcomAudio.driver --bt-audio-hal out/btaudio18/BTAudioHALPlugin.driver \
  --sensor-addon ../nt01-kit/lanes/sensors-r24/sensors-r24.gpuaddon
python3 tools/pack18.py <batch> --bluetooth --standard-hci --audio-full --compress-boot-args --service-dir out/<batch>/service

# 5. 对照 plugbench 归档执行全项自动化验收与五场景 FPS 回归
python3 tools/check-run.py <artifact_dir>
python3 tools/check-bluetooth.py --require-le --require-le-property <artifact_dir>
python3 tools/check-audio.py --full --require-io <artifact_dir>
python3 tools/check-thermal.py <artifact_dir>
python3 tools/check-battery.py <artifact_dir>
python3 tools/check-sensors.py <artifact_dir>
python3 tools/check-registry.py <artifact_dir>
python3 tools/fps.py 0x6ba0d3df <artifact_dir>
```

# 真机验证

测试设备型号为 qvanise，无线芯片 WCN7850 hw2.0。版本为 iPadOS 18.6.2 22G100，每次仅通过测试台串行临时启动，保留原看门狗设置。以下标识对应 iPadOS 18 工程的 hw/artifacts/qvanise 目录。队列 PASS 只表示启动标记命中，无线结果需另查截图和驱动事件。

| 批次 | 观测 |
|---|---|
| 0x6ba1416c | 首次尝试触发内核回调类型签名不一致，已修复并重测 |
| 0x6ba31793 | 网卡启动，未加载认证服务，仅用于空闲对照 |
| 0x6baa3b1e | 设置出现 Wi-Fi，单独加入 LaunchDaemons 目录未启动服务 |
| 0x6ba219a2 | 22G100 服务接入，设置页扫描并刷新附近列表 |
| 0x6ba3882f | 旧的固定长度判断拒绝了 900 字节的关联请求 |
| 0x6bae8b80 | 认证前缀为 16 字节，设置手动连接成功，5765 MHz，DHCP 确认 |
| 0x6ba8b3c3 | 通用前缀解析与型号配置，重启后首次触摸前自动重连成功 |
| 0x6baecdaa | Wi-Fi 开关关闭和开启、自动重连、网络详情和忽略网络。断开后继续扫描 |

真实密码不参与主机测试。连接资料由系统设置管理。仓库不含用户配置、截图、转储或固件二进制。

## 最终 Wi-Fi 内核

源码 9d6daa6。最后三次启动的 kernel.macho SHA-256 均为
`f500e0103a3197c4c488d2d9c52072070132d5b69fe7a4ab814769965477b1f0`。

* 0x6ba304c3 忽略后再次启动，设置显示未连接，没有加入成功或 DHCP 确认。
* 0x6ba1d87e 在设置重新选择家庭网络，900 字节请求成功，5765 MHz，收到 DHCP ACK。
* 0x6baeeac1 首次触摸之前已自动加入并获得 DHCP 确认，五个场景运行期间保持 5765 MHz 连接。

## 验证边界

18 和 27 的 Wi-Fi、蓝牙和组合模块均做过编译链接。第一版 18 的完整双无线内核超出预留 __TEXT_EXEC 空间约 32 KiB，以上批次只启用 Wi-Fi。双无线后续结果见下文。27 未上机。当前实际接入 WCN7850 hw2.0，第二后端为接口测试替身。没有覆盖企业认证、隐藏网络、跨接入点漫游和长时间吞吐。帧率按五段脚本的实际提交统计，无法据此判断小组件是否闪黑。

## 五场景联网测试

0x6ba0d3df 为基准，0x6ba8b3c3 为第一轮联网，0x6baeeac1 为忘记、重新加入、再次重启后的联网结果。各列按这三个批次排列。

| 场景 | FPS | P99 帧时间（微秒） |
|---|---|---|
| 解锁 | 114.0 / 114.0 / 114.5 | 10448 / 9148 / 9234 |
| 通知栏 | 118.9 / 118.9 / 119.1 | 8529 / 8368 / 10053 |
| 资源库 | 117.8 / 118.1 / 118.2 | 16578 / 11515 / 11105 |
| 控制中心 | 119.9 / 119.9 / 120.0 | 10098 / 10431 / 10070 |
| 桌面滑动 | 114.4 / 114.4 / 115.3 | 26899 / 26218 / 25803 |

未见平均帧率下降。通知栏最后一轮 P99 比基准增加 1.524 ms，第一轮低于基准。样本不足以归因或排除偶发慢帧。桌面滑动三轮 P99 都在 25 ms 以上。

在保留原始测试记录的 Ubuntu 工作区复核：

```sh
python3 tests/test_runs.py 0x6ba1d87e 0x6baeeac1
python3 tools/fps.py 0x6ba0d3df 0x6ba8b3c3
python3 tools/fps.py 0x6ba0d3df 0x6baeeac1
```

## 双无线临启

22G100 的 station 机器码从 694636 字节缩小至 664912 字节。双无线内核 __TEXT_EXEC 为 0x9a8000，符合原有上限。未移动保留段。镜像中的依赖闭包、未解析引用、占位函数与基线比对通过。

* 0x6ba65cb3 实验参数仅启动了模块，供电返回 9，蓝牙初始化失败。整机的启动检查虽然 PASS，无线验收失败。
* 3ab5951 对应的 0x6ba709e7 与 0x6baa99e4 使用相同的内核和固件包。保留原有 Wi-Fi 启动入口，单独使用 -bt。内核 SHA-256 为 63d5fbf2ba00e1d1d6c7655a4b0fda0a02c804607eeb71ba6a7c5b8128e261cd。

| 场景 | 基线 FPS | 双无线 FPS 两轮 | 双无线 P99 微秒两轮 |
|---|---|---|---|
| 解锁 | 114.0 | 114.0 / 114.0 | 9717 / 8775 |
| 通知栏 | 118.9 | 119.7 / 118.8 | 8423 / 8375 |
| 资源库 | 117.8 | 118.0 / 118.2 | 11570 / 11144 |
| 控制中心 | 119.9 | 119.9 / 120.0 | 10014 / 10097 |
| 桌面滑动 | 114.4 | 114.0 / 114.0 | 26298 / 26375 |

桌面两次比单次基线低 0.4 FPS，P99 均略低。没有蓝牙音频流量，不能推断蓝牙音频并发的表现。

两轮都在首次触摸前加入网络并收到 DHCP ACK，5765 MHz，双向 ARP。蓝牙完成固件初始化、3200000 波特率和 UART.SK 注册，两个供电使用者都存在。两轮各有 14 个不同 PID 的 bluetoothd 以 0xb 退出。系统蓝牙失败，不能宣称配对、扫描或音频可用。复核时运行以下命令，附加 --require-daemon 让异常退出导致非零返回值。

```sh
python3 tests/test_combo.py 0x6ba709e7
python3 tests/test_combo.py 0x6baa99e4
```

## 多芯片代码

769c1ac 使用同一套 Linux 初始化逻辑分别运行 WCN6855 与 WCN7850 的模拟固件请求和协议测试。对照用的混合配置选择 WCN7850 Wi-Fi、WCN6855 蓝牙，借用 qvanise 的平台头仅用于验证模块编译链接，不用于真实启动。18 与 27 的两个型号组合均通过模块链接。qvanise 保持双 WCN7850 配置。

最终配置 0x6ba5caff 使用 769c1ac 的 qvanise 内核，SHA-256 为 d7f53d3a8ed6324e5507465744d2e1a2659f4d42cd90d6f4fa48b511d5975b91。系统设置中开启、关闭、再开启的三张截图分别为 qw_autojoin、qw_disabled、qw_enabled。实验保留了平板的家庭网络自动加入设置。此批次跑设置开关脚本，五场景性能数字来自上方两个批次。

```sh
python3 tests/test_combo.py 0x6ba5caff --toggle
```

此批次蓝牙控制器固件和 UART 注册正常，但系统 bluetoothd 有 14 个不同 PID 异常退出。Wi-Fi 开关后第二次关联、DHCP 和 5 GHz 链路均通过。最终源码在 Mac 主构建目录复核了 18 和 27 各自的 Wi-Fi、蓝牙和组合模块六种构建。

## QCN9274 与原平板回归

916b4b4 在 18、27 分别编译链接 WCN7850 + WCN7850 和 QCN9274 + WCN6855。后者借用平台头进行模块检查，没有为其创建真实板型，也没有向原平板加载 QCN9274 固件。

Ubuntu 的 linux-firmware 20240318.git3b128b60.0ubuntu3.1 提供 QCN9274 hw2.0 的真实 API 2 输入。tests/test_firmware.py 复核了 5 个 Wi-Fi 与蓝牙文件的打包和解包，检查 AMSS 7385088 字节、M3 421880 字节、双 MAC 镜像 7585792 字节。损坏输入已拒绝。主机 ASan 和 UBSan 测试通过。

qvanise 22G100 的 Wi-Fi 固件包和含蓝牙的完整服务包均与 0x6ba5caff 对应输入逐字节相同。重建的原生内核 __TEXT_EXEC 与该批次均为 10125312 字节，SHA-256 为 1440eae294f3ac468eb429fba8a3ad96b37dc84ff6022e61f7f271b838e4df6a。新预链接文件整体 SHA-256 为 fdfd51ac8e8e3add41fe530efe986584f87a2245f677f9cab4ead8fa71ed0d28，整文件非同一产物，未另行临启。

## 22G100 蓝牙启动故障定位

对原版 bluetoothd 和 BlueTool 用 Ghidra 12.2 静态分析，并与旧日志交叉核对。地址仅用于识别此构建，运行时代码不依赖偏移。

- 0x6ba6aaa1 读取地址和传输编码成功，product-id 缺失，随后 x0 为零。0x1003a97a0 按机型创建控制器配置，匹配失败分支 0x1003ab894 记录日志后返回，未设置单例。0x100007fd4 返回该指针，0x100378c30 直接读取偏移 0x2e0，触发 SIGSEGV。J720 的 20 字节标识命中 0x1003ab30c 的检查，构造参数为 23。这是系统内部类型，不能当作 QCA 型号。
- 对照 0x6ba13250 全局补标识后异常退出由 14 次降至 0 次，但桌面异常，未打开 UART。全局方案已移除。--bt-product 只在原值缺失且请求来自蓝牙服务时提供标识。
- 0x100375164、0x100375680 与 BlueTool 0x100044c70 对应 RunBuiltinScript，script 和可选 btaddress 都为字符串。返回 result 和 manufacturer 为 int64，firmware 为字符串。此处无 platform 字段要求。没有捕获到旧服务实际返回的错误码，不能确定后续失败原因。
- Mac 运行 python3 adapters/xnu-11417/bluetool.py 生成独立 out/service18-bt，同步到 Ubuntu 后运行 python3 tools/package-service18.py --qca-bootstrap，再用 tools/pack18.py 的 --bluetooth --qca-bootstrap 选项打包。控制器启动请求若被拒绝，需读取实际启动结果。未修改系统二进制文件。
- 0x6ba0cac4 仅离线构建，三项签名摘要核对通过，设备树与 0x6baa82c3 相同。尚未验证桌面、UART 打开、扫描、配对或连接。复核旧故障可运行 python3 tests/test_bt_contract18.py 原版bluetoothd路径 旧usb-kernel.log路径。

## 0x6ba0cac4 单次临启结果（d2bc2d4）

原始 USB 日志 SHA-256 为 2615ace24cf72ec2b4a77c11e026d4163950453aa1455fc531456446fc2744ab。启动标记通过。相机记录到苹果标志后黑屏，未生成设置截图，无法确认桌面可用性和帧率。测试台随后恢复 Android，队列空闲。禁止把本候选当作已验收版本。

- product-id 查询成功，未观察到之前的 SIGSEGV。记录到 18 个不同的 bluetoothd PID，18 次 UART 连接和通道请求。首次连接在 34.804 秒，通道配置成功，速率 3200000。
- 第 2 和第 3 次初始化各自增加 TX 162、RX 320 字节，随后断开。最后 svc=0，扫描命令和报告均为零，线路与 DMA 错误为零。故障范围缩小到通道打开后、扫描开始前。日志没有具体 HCI 返回码，不能认定为某个厂商命令失败。
- tools/check-bluetooth.py 现在会拒绝多 PID 重启和末次采样无客户端的结果。后续源码增加每次连接关闭时的标准 HCI 命令状态摘要，无参数和报文内容。两款芯片的运行时模拟测试和 18、27 蓝牙模块编译通过，该摘要未在本批镜像启用。

## HCI 初始化链离线复核

22G100 的初始化链尾部按顺序提交 Host Buffer Size (0x0c33)、Controller To Host Flow Control (0x0c31)、Write Default Erroneous Data Reporting (0x0c5b)。最后一项的入口 0x1001d89d4 使用描述符 0x7c，回调 0x1001d96c8 把状态传给 0x1001d607c，非零状态走失败路径。此处的静态控制流不能证明真机已执行到最后一项，底层提交也可能提前返回错误。旧采集没有逐命令记录。

测试 tests/test_bt_contract18.py 已核对 22G100 的表尾、描述符及能力位。24A446 的原始描述符夹具验证三个能力位一致，tests/native_type0.c 在 Mac 的 ASan 和 UBSan 下通过。两种系统的蓝牙模块编译成功。WCN6855 和 WCN7850 主机模拟覆盖能力位存在、缺失、短响应和读取失败。

驱动仅在收到成功且长度正确的 Read Local Supported Commands (0x1002) 回包后判断能力。QW_BT close 的 caps=1 表示本次连接拿到了完整位图。unadvertised 仅检查上述三条命令，记录第一条未声明支持但已收到回应的命令及其返回状态。0000/00 不代表全部命令成功。保留真实回包，不屏蔽错误。本次无新增临启，尚未取得真机位图。

## 0x6ba05457 命令与退出原因

97c3ce3 与 0x6ba0cac4 的设备树、用户态服务、固件、initrd、vroot 和服务签名数据相同。18 个连接每次均有 26 个回复，前 25 条成功，0x0c5b 返回 0x01 (Unknown HCI Command)。控制器读取支持位成功且声明该命令可用。两个退出样本的状态均为 0x100，首次的 6 帧归一化后依次落在 0x1001bf5e0、0x1001491c4、0x10050b9fc、0x10050e248、0x1004eac40 和 0x1004ea7f0 所在函数，符合核心栈初始化失败时主动退出。

3612d03 的 iOS 18 兼容策略仅在本连接首次失败、支持位已声明、前一项 Host Flow Control 成功，且收到 0x0c5b 的标准 Command Complete 返回 0x01 时生效一次。驱动保留真实错误，向主机转交的状态改为成功以允许继续初始化。芯片保持原默认行为，不提供新增的同步音频错误报告能力。其他命令、状态以及 iOS 27 原有处理保持不变。两种芯片的模拟测试覆盖分片、缺失能力、其他错误、重连与重复请求。

## 0x6baf00de 修复后验收

本次临启使用 3612d03，设备树、固件和服务包与 0x6ba05457 逐字节一致。日志 SHA-256 分别为 f102a3f6286d24b01f93e34386737562128e6a7f8395e346248985816b50c42b（修复前）和 45d1f4a5a752c486a874f2ac6f91fab16dc20956be2306a352499aee63895299（修复后）。

- 第 26 条回复触发预期兼容处理，实际 HCI 错误仍可观测。第 27 至 43 条回复已到达，第 44 至 49 条为厂商回复。最后两条均为 0xfce2，未记录厂商数据。12 个客户端 PID，11 条完整断连摘要均停在第 49 条回复，扫描命令和报告仍为零。
- 首次第 49 条回复位于 35.407446 秒，50.412615 秒主动退出。首个样本中属于 bluetoothd 的四帧调用地址依次为 0x1005f1928、0x100517e68、0x100512f78、0x100029028。0x100028dfc 的 VSC 等待函数设置 15000 ms 超时，失败时走 VSC stall 分支。最后一条回复的 opcode 不能证明具体等待的是哪个子命令。
- 22G100 将 J720 的类型 23 存入对象偏移 0x2e0，0x10038d3fc 读取后传给 0x100239610。0x100239644 取回后调用 0x1002394b8，类型 1 至 1999 走 0x1001f9f38，安装 BCM 厂商命令表。这个选择与控制器实际厂商不匹配。下一步需把机型识别与厂商命令选择分离，不能用最后一个 opcode 猜测子命令成功。没有修改系统二进制文件。
- 离线复核命令为 python3 tests/test_bt_contract18.py out/bttrace/bluetoothd ../nt01-ipados18/hw/artifacts/qvanise/0x6ba6aaa1/usb-kernel.log out/btcmd/usb-kernel.log out/btfix/usb-kernel.log。三个外部日志和原版守护进程均不进仓库。
- 最终截图 qw_bt_settled.png 显示设置中的蓝牙页，开关位置为加载指示器，Wi-Fi 显示已连接。未通过扫描、配对、音频或同版帧率验收。

## 0x6baaf9c8 厂商命令隔离候选（仅离线）

22G100 的 0x10001bc70 会在 Command Status 路径查找等待 Command Complete 的请求，命中时向回调交付非零状态。此路径是否能让各厂商子命令结束等待尚未在设备上验证。主机侧仅返回 Bluetooth Core HCI Part E 允许的 Unknown HCI Command 状态 0x01。系统内部仍可能选择 BCM 命令表，兼容层仅控制发送边界。

- 两款芯片的主机 ASan/UBSan 测试通过。按 0x6baf00de 日志中的六个操作码顺序构造模拟命令，测试零长度和最大长度参数、分片、环形队列回绕、零命令额度及恢复、接收背压、ACL 帧边界、关闭策略后的原始透传。未使用实际厂商参数，未模拟系统用户态回调。
- Mac 的 18 和 27 蓝牙模块均通过编译。22G100 完整预链接内核 SHA-256 为 364010f4c8f478186be12da97ce592d2fb10b86b047364d4532e1152cdb1457f。与 0x6baf00de 逐字节比较 adt、gpuaddon、initrd、trustcache 和 vroot 均一致。预链接保留参考版本的 4 个未闭合引用及 1 个桩函数。
- 未新增临启，不能认定蓝牙加载、扫描、连接或同版帧率已通过。

## 0x6baaf9c8 真机结果与上层选择验证

d4ac004 单次临启，12 个不同的 bluetoothd PID，11 次完整关闭均为 43 个控制器回复和 6 个本地拒绝。首次最后一条本地拒绝在 35.353206 秒，50.358584 秒服务退出，等待 15.005378 秒。四个属于守护进程的返回地址与 0x6baf00de 同一 VSC 等待路径，蓝牙扫描计数为零。Wi-Fi 有 25、29 项扫描缓存，加入结果 0，收到 DHCP ACK，链路频率 5765 MHz。未复测帧率。

22G100 的命令支持表和等待表各为 284 字节。adapters/xnu-11417/vendor_profile.py 在外部原版输入的独立副本中只变更选择厂商能力族的指令，使该初始化函数选择标准 HCI。其余字节与原输入一致，包括原有签名数据，故输出签名不再有效，不能直接安装或执行。该副本没有部署到平板，不包含在源码包中。

在使用 drivers/QcaBluetooth/tools/requirements-native.txt 的 Python 环境里运行 python3 tests/test_vendor_policy18.py 原版bluetoothd路径。模拟器在两个加载位置运行原版与候选的 ARM64 代码，模拟外部清零和日志调用。原版在机型 23 时设置了索引 3 的支持和等待标记。候选保留机型 23，284 项逐一检查都返回 0，未写入等待标记。仅验证此能力检查路径，不覆盖所有厂商调用、蓝牙启动、实际扫描或配对。

最终截图 qw_bt_settled.png 显示蓝牙设置仍在加载，Wi-Fi 已连接。设备已自动恢复 Android。

### 22G100 0x6ba0069b 真机与 0x6ba22952 离线候选

前一节只修改能力族的中间文件随后由独立构建流程重新签名，随 0x6ba0069b 临启。首次启动越过原先的 15 秒等待，进入设置后蓝牙仍然转圈。16 次通道关闭，经典查询 11 次，LE 扫描参数、启用及报告均为零。测试台 J3 仅代表启动标记通过，已恢复 Android。

首个 bluetoothd 在 62.966611 秒发出不受支持的 0xfe37，62.966900 秒退出。还原加载偏移后，0x8688c 从 handleScanStoppedEvent 的非零结果分支进入 0x5f1740，在 0x5f1928 调用退出路径。Ghidra 和反汇编显示 0x8d21c 的多核扫描参数命令使用 OCF 0x237。另有 0x2035 返回 0x42，尚未证明和这次退出有关。

0x6ba22952 仅离线验证。保留原有能力族选择改动，另在 0x50c780、0x50c798 关闭厂商扫描启用和参数选项。保留 0x27068c 原生扩展扫描选择、错误处理和重启逻辑。在两个加载位置分别验证 16 种输入组合下的初始参数、重新配置、启用和停用。签名产物通过 128 个标准命令分派检查和 284 项厂商能力检查。覆盖到命令提交前，未模拟无线电响应。相对上一轮，内核、设备树、initrd、vroot 相同，解包后仅 bluetoothd 内容变化。未验证该候选的真机扫描、配对、重连或帧率。

### 22G100 0x6baa79c7 广播地址重发候选

原版在 0x24ad6c 至 0x24ad70 更新地址缓存，随后才在 0x24ad9c 提交命令。启动广播时，0x24d688 会在地址相同的情况下跳过重发。0x6ba0069b 的前三次 0x2035 返回 0x42，紧随其后的 0x2005 成功。日志未记录三个句柄的值。这个问题独立于停止扫描时的退出。

沿用 iOS 27 的地址重发策略，在设置扫描响应数据成功后重新提交本次广播集的地址。保留错误分支、地址生成和原生回调。首次刷新仍可能报错。离线执行原版和签名候选的指令，覆盖两种加载位置、三个模拟槽位、缓存一致与不同、句柄映射、地址内容及上一步失败路径。另从两条设置扫描参数路径取出实际回调，在成功输入下执行到提交启用指令，共 64 次。284 项厂商能力和 128 项扫描分派检查通过。相对 0x6ba22952，解包后仅 bluetoothd 内容改变。

本批未提交真机任务。未验证控制器接受重发、发现附近设备、配对、重连、Wi-Fi 共存和帧率。

### 22G100 0x6baa79c7 真机结果与 0x6ba521d0 离线候选

0x6baa79c7 在 plugbench/artifacts/qvanise 归档。首次 0x2041 和 0x2042 分别在 62.746217 和 62.751302 秒返回成功，62.751426 秒本地拒绝 0xfe3b，62.751680 秒 bluetoothd 退出。最终累计 16 对扩展扫描命令、5 条扩展广播报告（不能换算为设备数）、16 次通道关闭，串口与 DMA 错误均为零。设置仍在加载，--require-le 验收失败。首次刷新地址仍有 3 次 0x2035/42，未验证后续广播集启动。Wi-Fi 自动加入返回 0，收到 DHCP ACK，5765 MHz，扫描缓存 24 和 35 项。设备已恢复 Android。

0x91d64 是扫描启用回调。0x270a70 的厂商统计分支在 0x270b24 传入模式 0，Broadcom 低功耗核心统计选择 OCF 0x23b。离线复现 0x1eb9e0 解析失败后经 0x270b34 把非零状态传给停止回调。退出栈仍为 0x8688c 到 0x5f1928。

0x6ba521d0 在扫描能力初始化时关闭两个可选后处理入口，保留标准扩展扫描判定。签名服务通过两种加载位置和 32 组输入的 256 项指令分派、128 次启用成功回调检查，另验证控制器启用失败仍原样上报。主机回归和打包比对通过。未再次开机，设置页发现、配对、重连、双无线帧率尚待实测。

### 22G100 双无线联合验收 0x6ba521d0

9aca8a2 对应的标准 HCI 配置在 WCN7850 上通过蓝牙设置页发现与 5 GHz 自动加入检查。临启镜像 SHA-256 为 747ef185a0975feaacc9b0aa527cb9aedab410ba8c803bfc8a7ce328c96a46a8，联合手势脚本 SHA-256 为 2dbec2e4c96a99492cb3d44e79d2bba2c55d762d670452d96c135d682db97e24。原始资料位于 plugbench/artifacts/qvanise/0x6ba521d0，复核命令见 README。测试后恢复 Android。

* 首次触摸前 Wi-Fi 加入返回 0，收到 DHCP ACK。扫描缓存先后有 23 和 30 项，测速和蓝牙设置期间均有 5765 MHz 链路记录。本轮未删除已保存网络，忘记和重连证据见前面的独立 Wi-Fi 批次。
* 两张设置页截图均显示蓝牙开启及附近设备。整个采集只有一个 bluetoothd PID 和一个 UART 客户端 PID，零异常退出、零串口及 DMA 错误。共收到 20 条经典查询结果、358 条扩展广播报告。侧栏至最后一张设置截图之间的采样增量为 7 和 86，包含重复设备。仍有 fd3c 本地拒绝和首次地址刷新 2035/42。未验证配对、音频、主动广播或长时间稳定性。
* 五场景基准为 0x6ba0d3df。相同手势后追加蓝牙设置操作，测速期间系统蓝牙服务和 Wi-Fi 均在运行。

| 场景 | 基线 FPS | 本轮 FPS | 基线 P99 微秒 | 本轮 P99 微秒 |
|---|---:|---:|---:|---:|
| 解锁 | 114.0 | 114.5 | 10448 | 9259 |
| 通知栏 | 118.9 | 119.5 | 8529 | 9700 |
| 资源库 | 117.8 | 118.4 | 16578 | 11985 |
| 控制中心 | 119.9 | 120.0 | 10098 | 10144 |
| 桌面滑动 | 114.4 | 114.3 | 26899 | 26254 |

平均帧率变化在 -0.1 至 +0.6 FPS。通知栏 P99 增加 1.171 毫秒。单次比较不足以认定因果，也不能排除偶发卡顿。

### 扫描缓存清理

比对 out/toggle、out/final、out/btcomplete 的服务包，Wi-Fi 认证服务程序、独立启动任务和认证服务配置内容相同。双无线包的系统服务清单和内核有变化，因此 0x6baecdaa 的忘记网络结果仅作为历史证据。

新增 kScanCacheClear 处理。清理后重新开始枚举普通与信标扫描结果，根据原始记录年龄隐藏清理前的条目，避免旧记录被扫描完成时间重新标记为新鲜。保留底层关联数据、当前网络查询和连接过程的离信道保护。不会删除系统保存的网络。扫描中止请求仍未实现底层射频中止。

主机扫描策略测试 108 项通过，覆盖重复清理、跨 32 位毫秒边界、过期和再次收到广播。两个系统的双无线模块均编译链接，链接器保留 arm64e station.o 链入 arm64e.kernel 的警告。22G100 完整预链接候选 SHA-256 为 69e710fbed9774c0f530e5ae15e3d1ae589f61c26e5d36b7b54ece5c7f349f1e，__TEXT_EXEC 仍为 0x9a8000。依赖闭包、未解析项及占位函数与基线一致。本候选未上机，前一节是更改缓存前的实测结果。

### Apple80211 扫描取消 0x6baa251d

Apple80211 的 kAbortScan 取消当前请求的完成通知。缓存定时器和无线扫描分别占用一个回调位置，实际扫描优先于尚未返回的缓存结果。取消后，同类请求在原回调到达前返回 EBUSY，防止没有请求标识的旧回调提前完成后续请求。已提交给认证服务的共享射频扫描仍可继续更新底层记录。事件已经交给系统后，取消不能撤回。未实现对芯片的强制停扫。

core/tests/scan_completion.cpp 检查重复取消、同类请求合并、异类请求接管、两种回调顺序和重复回调。bash tools/test.sh 通过。iOS 18 与 27 双无线模块链接通过，仍有 station.o 架构类型警告。22G100 完整预链接内核 SHA-256 为 a5d0407d79ace510363c1551a36810b92367a1a7f0c5cd5045eac572a563b035，__TEXT_EXEC 为 0x9a8000，与上一版相同。设备树、initrd、vroot、gpuaddon 和 trustcache 均与 0x6ba521d0 逐字节相同。此批次尚未上机。

### ef35457 双无线联合验收 0x6baa251d

临启镜像 SHA-256 为 0b2c11b82c1a1649e3b2d38ffb49657fac6f0db3adfb1c0e107c17a9d616c138，原脚本 SHA-256 为 30a8e17a4876f9cbf786ab800ab3b19e6b47f868673cdb9e610a122ed5a2c510。归档在 plugbench/artifacts/qvanise/0x6baa251d，设备已恢复 Android。

* 开机后第 65.558 秒自动关联，66.586 秒收到 DHCP ACK，早于手势。设置页 140.652 秒关 Wi-Fi，146.161 秒重新开启，147.333 秒关联成功，148.366 秒取得 DHCP 确认。未重新选择网络。开关前后均有 5765 MHz 链路样本，附近列表从 7 项增加至 10 项。本次保留家庭网络，早期忘记和重新选择证据见 0x6baecdaa、0x6ba304c3、0x6ba1d87e 和 0x6baeeac1。未单独证明 90 和 382 号请求已由系统发出。
* 蓝牙两张截图都显示开关开启和两台设备。全程单一服务进程，无异常退出，经典查询结果 11 条，LE 扩展报告 358 条，串口和 DMA 错误为零。最后的状态样本在 209.840 秒，截图在其后，210.861 秒日志结束。严格联合检查缺少截图后的蓝牙状态样本，未通过。默认操作脚本已留出尾部采样时间。
* Mac 离线认证测试覆盖开放网络、WPA2、错误密码、信道传递和接入点主动断开后的自动重连。没有验证企业网络、WPA3、隐藏网络和漫游。未对附近蓝牙设备发起配对。

| 场景 | 基准 FPS | 本次 FPS | 基准 P99 微秒 | 本次 P99 微秒 |
|---|---:|---:|---:|---:|
| 解锁 | 114.0 | 114.0 | 10448 | 10049 |
| 通知栏 | 118.9 | 118.8 | 8529 | 8370 |
| 资源库 | 117.8 | 118.4 | 16578 | 11729 |
| 控制中心 | 119.9 | 120.0 | 10098 | 10101 |
| 桌面滑动 | 114.4 | 114.4 | 26899 | 26385 |

本轮相对 0x6ba0d3df 的平均帧率变化为 -0.1 至 +0.6 FPS，未发现明显下降。单次测量不能排除偶发慢帧。

### 单个指定网络的扫描策略

0x6baa251d 归档中记录的 12 次 Wi-Fi 扫描均未指定名称。已有实测覆盖普通扫描，不能验证定向扫描。该归档的 usb-kernel.log 是唯一包含 QW_BT live 的记录，无法从其他文件补出末次截图之后的样本。

本次改动在 Apple80211 请求 10 和单个名称且无通配符的请求 86 中，使用 SSID 字节长度和完整内容判断缓存命中。其他网络的缓存不再阻止已稳定连接时对未命中目标的主动扫描。只读缓存请求不会主动发送指定的名称，握手或链路刚建立时未命中会返回 EBUSY。已有扫描在进行时，定向扫描不再静默并入未知目标的请求。多名称请求仍沿用通配扫描，不能保证发现多个隐藏网络。

bash tools/test.sh 通过。扫描策略 215 项检查包含 96 组普通扫描决策对照，以及同长度不同名称、嵌入零字节、缓存未命中和连接保护。18 与 27 双无线模块链接通过，station.o 的架构类型警告仍在。22G100 完整内核预链接通过，依赖闭包、未解析项和占位函数与基线一致。未重复开机，尚无本次修改的真机定向扫描和帧率数据。

## 2026-12-12 · Windows host and iOS 18 tablet

The opt-in load image used a Windows WinRT peripheral and a LAN HTTP source.
Run 0x6ba9e3ab autojoined at 5765 MHz. The tablet verified 536 MiB in
24.107 s (186.51 Mbps) and 1152 MiB in 52.042 s (185.69 Mbps), zero failed
blocks. BLE remained at stage 1 in the initial client, with zero confirmed
writes. Settings discovery and controller reports continued. There were
no UART line or DMA errors. The download results do not count as dual load.

Against 0x6ba0d3df, measured FPS in script order were 114.5, 119.5, 118.1,
120.0 and 114.0 (deltas +0.5, +0.6, +0.3, +0.1 and -0.4). Gestures cover
different phases of boot and load. These are whole-run observations and
do not establish sustained concurrent-load frame performance.

Run 0x6ba30cee used an NSRunLoop, a separate delegate queue and manager
diagnostics. The tablet verified 560 MiB in 24.213 s (194.01 Mbps) and
1176 MiB in 52.028 s (189.61 Mbps) without a failed block. Stage 100 means
the initializer returned and the initial snapshot was authorization
notDetermined and state unknown. No state callback was observed. The stage
is a one-time snapshot, not continuous authorization polling. No consent
sheet appeared in captured screens. Both runs had zero acknowledged writes,
zero successful GATT reads and 0/4 simultaneous progress windows. Neither
establishes a BLE link or isolates the underlying cause. The Mac listed
only a simulated device under the bench name. The subsequent shared client
refactor and UIKit foreground version compiled with the iPhoneOS SDK but
have not been run on this tablet.

Second run FPS in the same order were 114.5, 119.6, 118.3, 119.9 and
114.4. At 5765 MHz across both trials the client verified 428 blocks
(3424 MiB in 152.390 seconds, 188.48 Mbps). Second run Settings discovery
recorded 9 classic results and 73 LE reports, with no line or DMA errors.
The bench returned to Android, queue empty. The Windows test host stopped.

## Channel-constrained scan reuse and LE capability

A visible network can remain in the list for 60 s. Active directed probes
now require a matching SSID heard less than 20 s ago and a matching
frequency if constrained. This keeps an older record or another band from
suppressing a requested probe. Lookup-only and link-settling policies remain
unchanged. Host policy suite passed 221 assertions. Both iOS 18 and 27
combination objects linked, with the existing arm64e station.o kernel link
warning. The same-name, different-band case was tested offline.

The decoded 22G100 J720 ADT (SHA-256
991cd512ed1554e36493bedc5eefe2900c18cb9a54b28b16001f997c0d6a2f77)
contains a four-byte little-endian 1 for /product/bluetooth-le. This key
was absent from the 0x6ba30cee ADT and failed lookup by bluetoothd. The
22G100 --bt-product fallback now uses the selected controller manifest's
lowEnergy capability. The WCN7850 entry is backed by observed LE scanning.
The adapter leaves existing properties intact and does not infer LE Audio.
Host tests include capability off, other clients and unrelated nodes.

Diagnostic run 0x6ba0185f is invalid for radio comparison. I omitted
--service when building the kernel. No supplicant opened the control
channel and the standard HCI service was absent. The packer now rejects
this exact kernel even with a matching prelink report. A rebuilt kernel
including the service paths passed the same check. The shared queue
finished recovery before the replacement was submitted.

For 0x6ba209c2, the kernel recorded both service paths, product bluetooth-le
ok=1 from the UART client, scan commands and received reports. Verify with
`python3 tools/check-bluetooth.py <artifact-folder> --require-le --require-le-property`.
Mac devicectl listed only a simulated iPad under the bench name during the
physical run. No foreground permission decision can be inferred.

0x6ba209c2 autojoined 5765 MHz, obtained DHCP and verified 536 MiB in
24.208 s plus 1208 MiB in 52.102 s with no block failures (191.71 Mbps
overall). The Settings phase captured 8 classic results and 73 LE reports.
Whole-run LE reports were 320, UART errors 0/0. No improvement in GATT
transfer was observed. Stage 100 persisted with zero reads and writes,
0/4 simultaneous progress windows. The five FPS samples against 0x6ba0d3df
were 114.5, 119.0, 118.8, 119.9 and 114.7, with deltas +0.5, +0.1, +1.0,
0 and +0.3. No dual-transfer FPS conclusion is possible. The Windows host
stopped and the bench returned to Android.

## 2026-12-12 · Multiple directed scan targets

Apple80211 request 86 with multiple distinct names and no wildcard now
uses the station batch API. The cache requires coverage of all requested
names and retains the existing channel, age and link-settling rules.
A mixed wildcard request remains broadcast-only. A cached directed list
never initiates a probe. No new device-specific condition was added.

* Host suite passed 221 policy, 55 request and 22 result checks including
  deduplication, prefix collisions and incomplete coverage.
* The production mainline runtime with simulated radio carried ten 32-byte
  names and 32 frequencies in one message. Invalid name lengths and excess
  counts were rejected. ASan/UBSan run finished with 581 allocations and
  581 frees. Idle workers skip the enlarged request copy and wipe.
* In a separate offline test the real supplicant passed two binary SSIDs
  including an embedded zero and non-ASCII bytes to the driver together
  with 2437 and 5180 MHz. Existing WPA2, open, wrong-key and channel tests
  also passed. The pinned ath12k and supplicant limits are both 16.
* iOS 18 and 27 combined objects linked with the existing arm64e station.o
  kernel warning. The respective supplicants built with minos 18.0 and 27.0.
  No on-device hidden-AP or FPS result is attributed to this revision.

## 2026-12-12 · Foreground BLE test client and bidirectional verification

The earlier zero-transfer runs used a static characteristic. Windows now
serves fragmented reads and accepts a write only after the complete read,
with a matching sequence and per-round random token. Windows WinRT on
Realtek reached STARTED then stopped after 5 s with zero peer traffic.
Offline tests verified 1024 exchanges between the C client codec and
Python server logic, plus omitted fragments, replay, bad sequences and
payload corruption. These are not Bluetooth transfers.

Xcode 27 built the unsigned arm64 RadioLoad.app for minimum iOS 18.0.
The packaged usage descriptions and host/session substitutions were
checked with test values. Background client compilation also succeeded.
No paired physical test iPad was listed, and the matching iPad entry was
a shutdown simulator. Installation, foreground consent, device callbacks,
over-air exchange and concurrent throughput remain unverified.

## 2026-12-12 · Full-link and power-cycle regression

A full 22G100 link exposed an unexported nw_wifi_scan_names entry after
bdc5d76. Both previous relocatable objects had an unresolved import. The
ath12k public symbol list now retains this entry. The module builder checks
private backend imports after ld -r. A matching signed iOS 18 supplicant
(SHA-256 295064f45fc4ce351b16ad18632cd07c0a298bf0a87d8d07053ee631780757d8)
was staged with the standard HCI services. Final payload comparison rejected
the previous supplicant and verified all seven expected programs/config files
in the new service tree.

0x6ba619fb (image f714e39817906f086f9ff1f38a12620edbb7636a3f905a5f0f7d7cfc9057a5a3)
autojoined before touch input, but failed after Settings toggled Wi-Fi.
Power-on at 147.933 s and association at 149.128 s were followed by four
DHCP discovers without ACK, zero receive progress, a link-local address
and four peer ID zero completion messages. The station left at 209.146 s.
The driver reports these messages in TX completion handling. They do not
alone identify the cause. Boot verdict PASS did not count as network PASS.
The reconnect checker also requires receive progress after DHCP. Historical
0x6baa251d had 137 additional packets between samples but lacked its final
Bluetooth health sample.

The off path previously queued a disconnect immediately before power-off
cleared that UI slot. Power-off now owns interface teardown, cancels the
pending scan notification and wakes the worker once. Reasserting on while
the station is already active no longer clears the station snapshot.

0x6ba7467d (image b2af7283f997ccf83a03b16ad5ea6c307ddde93168108fbb602699566df213e6)
used the same service payload and script as 0x6ba619fb (gesture SHA-256
c827975cb7c532fddf2c66ff0f7aa4670bbcc9623cb8fb9d7e392d63edec256b).
Both systems' Wi-Fi, Bluetooth and combined modules passed the new
backend symbol check after the power change. The 18 prelink retained
the baseline four unresolved references and one stub.

* Boot DHCP ACK at 68.751 s. Settings off at 140.894 s and on at 146.251 s.
  Reassociation at 147.433 s, DHCP ACK at 148.463 s without network selection.
  5765 MHz before and after, 150 additional inbound packets between post-ACK
  samples, zero peer-zero diagnostics. The selected network showed a checkmark
  again and the nearby list grew from eight to twelve entries.
* Settings discovery captured four classic results and 70 LE reports.
  UART line and DMA error counts stayed zero. Final health sample present.
  tests/test_coexistence.py --reconnect passed. Device recovered to Android.
* Compared with 0x6ba0d3df, five scenes measured 114.5, 119.5, 118.7,
  119.9 and 114.9 FPS. Changes were +0.5, +0.6, +0.9, 0 and +0.5 FPS.
  P99 changes in microseconds were -423, +857, -5497, +117 and -798.
  One successful run does not prove the intermittent failure eliminated.
  This run did not forget the home network, test hidden APs or transfer BLE data.

### 2026-12-12 — Windows download during three Settings toggles (0x6ba602b5, FAIL)

iOS 18, 5 GHz, same kernel and wireless services as 0x6ba7467d.
Image SHA256 a1cef4b2d953600b34d4196b57069bd8ed3fb8eedd4634979086cd1dbbbe7efa
and touch script 33b36e0eeacde61a84ef4237907d109090e8f8199067b7ba14adc2c5d384288c.
Boot DHCP preceded input. Measured power-on to association / DHCP ACK and
verified download rates between client samples:

| Link | Association s | ACK s | Mbps |
|---|---:|---:|---:|
| Boot | — | — | 191.44 |
| 1 | 1.190 | 2.218 | 182.73 |
| 2 | 1.186 | 1.208 | 200.15 |
| 3 | 1.196 | missing | — |

Last received sample at 107.982 s confirmed 261 verified 8 MiB blocks,
2 unsuccessful requests and zero observed corrupt blocks. No final sample.
qw_on_2 shows a checkmark, qw_on_3 a spinner. After the last join DHCP
REQUEST and DISCOVER went out without an ACK. en0 RX stayed at 1509956
while TX advanced 93840 to 93852. Two peer_id 0 completion warnings
correlate with loss of traffic but do not prove its cause. Both recovery
checks correctly rejected this run.

Controller logged 288 extended LE reports and zero line/DMA errors.
Client stayed at startup stage 100. Windows advertised but served zero
GATT reads and received zero writes. No simultaneous BLE payload verified.
Five gesture FPS against 0x6ba0d3df in tools/fps.py order were
114.5/119.5/118.4/120.0/114.5 versus 114.0/118.9/117.8/119.9/114.4.
These gestures precede the toggles. Windows stopped and Android returned.

### 2026-12-12 — registered station zero, 0x6bad2f8d

The pinned ath12k DP peer lookup rejected zero before looking in the
device's own RCU table. The assignment code can populate slot zero.
The Wi-Fi 7 RX path defaults to OPEN encryption metadata on a lookup
miss. TX completion also uses the lookup. The prior failing image only
logged the completion miss. Its original mapping was not instrumented.

Host tests passed on Ubuntu (tools/test.sh and the production C lookup
test) and on the build Mac (lookup against pinned Linux). The Mac also
built the 27 combined module with the new overlay, SHA256
9aa51a8ef227e01dbd47ea413c1b74580484c74538f355ce57741ea4a5f9c8c4.
Existing macOS sysroot and arm64e kernel link warnings remain.
The 18 prelink reported four unresolved closure references and one
stubbed function, unchanged in count from poweronce. Only 18 booted.
Temporary image SHA256
326c35ac5d489b5e7b32d56aa4295a62c2fd9eee6af1c4ac9dfed76b8aa8ed05.
Same gestures as 0x6ba602b5, verified by byte comparison. Station services
matched batchlive. The test client used a fresh session.

| Link | Firmware ID | Verified Mbps between samples |
|---|---:|---:|
| Boot | 8 | 186.55 |
| 1 | 2 | 187.89 |
| 2 | 6 | 156.53 |
| 3 | 0 | 179.85 |

The final tablet counter confirmed 307 blocks (2456 MiB) in 137.086 s,
including the outages. Four requests were unsuccessful, zero corrupt.
Link 3 alone advanced 480 MiB over 22.388 s between samples. GATT failed
independently at stage 100 (authorization undetermined, state unknown).
No actual simultaneous Bluetooth payload performance was measured.

check_cycles.py --require-zero passed. Association / DHCP ACK seconds from
power-on were 1.174/2.216, 1.179/1.196, 1.173/1.196. qw_on_3 showed a
checkmark. Controller logged 302 extended reports, zero line/DMA errors.
Windows stopped with zero GATT reads and writes. Android returned and
the queue was idle. Five gesture results versus 0x6ba0d3df follow.

| Gesture | Base FPS | Trial FPS | Base p99 ms | Trial p99 ms |
|---|---:|---:|---:|---:|
| Unlock | 114.0 | 114.0 | 10.448 | 9.290 |
| Notification drag | 118.9 | 119.5 | 8.529 | 10.570 |
| App library | 117.8 | 118.4 | 16.578 | 11.052 |
| Control center | 119.9 | 119.8 | 10.098 | 8.436 |
| Home | 114.4 | 115.1 | 26.899 | 26.336 |

One run does not establish whether the notification drag tail increase
is repeatable. These gestures precede toggles. Download began after DHCP.

### Foreground Bluetooth isolation (2026-12-12)

Xcode built the updated unsigned foreground app for generic iOS and the
background client compiled with the iPhoneOS SDK for iOS 18. A fresh
iPad simulator (iOS 26.2) launched the form and was shut down and removed.
No physical iPad appeared in devicectl. No signing, installation on the
tablet, consent, or real device GATT exchange was verified in this step.

Windows WinRT advertised the new BLE-only session without a TCP 48761
listener. With no client it stopped at the deadline and returned a failure
for zero writes. Eleven offline unittest cases passed, and test_echo.py
verified 1024 fragmented synthetic exchanges. The HTTP handler produced
the expected 8 MiB block in memory. The additional live Windows self-test
was rejected by automatic review. Previous over-air Wi-Fi results apply
to the earlier client revision only.

### 2026-12-12 — cfg80211 channel snapshots, 0x6baa859f

Changed station API, 20 MHz scan candidate snapshot, Apple80211 formats
207/254 and band mask. Firmware and supplicant binaries matched batchlive.
18 temporary image SHA256
4a2716a0260897f640030fe021b0a2947d84dc5202147b628e266bc862c0963e.
Same three-cycle script as 0x6bad2f8d. The 18 prelink retained the four
closure references and one stub reported for that earlier run.
27 combined module SHA256
2cad59556c10c04998ed8e75150078a6d4b20b967945bb36abeb832bafbb095e,
compile/link only, arm64e kernel linker warnings remain. Host
tools/test.sh passed including snapshot bounds, filtering, unavailable
bands, duplicate channels and both single-band fixtures.

The live log first reported 41 candidates at 34.626 s and then 26 at
62.419 s, both band mask 3. The initial empty scan cache later held 21
then 31 entries. These are records, not counts of distinct SSIDs. The
5 GHz link reported 5765 MHz. No 6 GHz support is claimed.

tests/check_channel_run.py confirmed both 254 and 207 responses and
2412/2437/2462/5180/5200/5765 MHz in scan results. The archived
qw_on_3 screenshot shows a checkmark. check_cycles.py --require-zero
passed with the following Windows transfer results between samples.

| Link | Peer | Association seconds | DHCP seconds | Mbps |
|---|---:|---:|---:|---:|
| Initial | 8 | — | — | 182.78 |
| 1 | 2 | 1.171 | 2.203 | 182.24 |
| 2 | 6 | 1.177 | 1.198 | 205.07 |
| 3 | 0 | 1.176 | 1.206 | 181.16 |

Final counters were 2488 MiB in 137.068 s including outages, 3 unsuccessful
requests and no corrupt blocks. Bluetooth controller received 299 extended
reports, zero UART/DMA errors. The background client stayed at stage 100.
Windows recorded zero GATT reads and writes, so dual payload failed.
Windows stopped and Android returned. Queue empty and unlocked.

| Gesture | Base FPS | Trial FPS | Base p99 ms | Trial p99 ms |
|---|---:|---:|---:|---:|
| Unlock | 114.0 | 113.4 | 10.448 | 9.797 |
| Notification drag | 118.9 | 118.8 | 8.529 | 9.714 |
| App library | 117.8 | 118.1 | 16.578 | 12.102 |
| Control center | 119.9 | 119.9 | 10.098 | 10.095 |
| Home | 114.4 | 114.5 | 26.899 | 26.430 |

Baseline 0x6ba0d3df. These measurements include boot and gestures before
the toggles. The notification tail remains above the baseline. Cause and
performance with concurrent GATT transfers remain unresolved.

### 2026-12-12 — literal WPA2 credentials and separate iOS targets

The pinned supplicant keeps the bytes before the final quote in a quoted
PSK. The frontend previously escaped bytes using printf_encode. An offline
fixture containing spaces, a backslash, a quote and UTF-8 failed the AP's
handshake comparison on the original frontend. With bounded literal bytes
and early rejection of control characters, the same case passed. The 64
hex digit PMK case remains unquoted. No household network was changed.

The old reconnect fixture required a source digest predating batch scans.
Merged it into the current offline AP fixture. Mac tools/test-station.sh
passed all 10 modes (wpa2, open, wrong, scan, batch, reconnect, literal,
min, max, pmk). The reconnect case requires a fresh authorized session
after an AP disconnect without an additional Settings join. Ubuntu
tools/test.sh passed including rejection of stale station inputs.

The shared builder produced separate arm64e executables. otool reported
iOS minos 18.0 and 27.0 respectively. SHA256 before local signing:

* 18 — 425278c894f4209cf3334b10eb3ac0922d54ac93a439857782e1976847ddc54d
* 27 — 857032cb8bc8e78c54f3160b69901bceea31224bcbe980eb13787f658d3aaaf3

The signed 18 daemon (d119774fe8aa9762a945bce59d7d3028288fa1e6faf533ba45fa98bedf382b1f)
passed strict codesign verification and package-service18.py against an
isolated copy of the previous load-test service tree. No new device boot.
The existing Wi-Fi throughput, FPS and Bluetooth observations apply only
to their recorded builds. No foreground iPad pairing path was established.

### 2026-12-12 — 0x6ba10c42, Windows service visibility and iOS 18 daemon

Temporary test image SHA256
e8297e38b0bad4fe820bedb96f11222ee379af19bf97b527c4c2d7d9a3c5d060.
Signed supplicant d119774fe8aa9762a945bce59d7d3028288fa1e6faf533ba45fa98bedf382b1f,
from 19f90b4, compared byte-for-byte before packing. Previous three-cycle
gesture script unchanged. Real joins used the 900-byte layout and 32-byte
PMK. Literal passphrases with punctuation remain offline coverage only.
The test-only service probe matched a fresh Windows UUID, omitted payload
and address logging and did not initiate scanning. Direct tests of legacy,
extended, fragmented, truncated, unrelated and multi-record input passed.
The previous livebands kernel has no test-service format string.

Windows received 102 periodic BLE status samples, all at stage 100. This
is the last sampled authorization/state pair, updated for up to 90 seconds
while no delegate callback arrives. No transition to ready, service
discovery or connection was reported. GATT reads and writes remained zero.
The radio visibility check and application transfer are independent gates.

The final probe sample recorded 35 matching connectable reports among 320
complete reports, no fragment or malformed record. Controller totals were
324 extended reports, no UART or DMA errors. This establishes over-air
visibility of the advertised UUID at the tablet controller only. There
was no foreground device install or user authorization in this boot.

The channel snapshot changed from 41 to 26 candidates, both bands present.
Scan records included 2412, 2437, 2447, 2462, 5180, 5200 and 5765 MHz.
The Settings screenshot qw_on_3 showed a checkmark. The final Windows
sample confirmed 2544 MiB over 137.073 s, including three incomplete
requests during the run and zero observed corrupt blocks.

| Link | Firmware peer | Join seconds | DHCP seconds | Sample Mbps |
|---|---:|---:|---:|---:|
| Boot | 8 | — | — | 187.83 |
| 1 | 2 | 1.194 | 2.227 | 193.21 |
| 2 | 6 | 1.182 | 1.201 | 200.65 |
| 3 | 0 | 1.181 | 1.200 | 185.37 |

| Gesture | Base FPS | Trial FPS | Base p99 ms | Trial p99 ms |
|---|---:|---:|---:|---:|
| Unlock | 114.0 | 115.1 | 10.448 | 9.582 |
| Notification drag | 118.9 | 119.6 | 8.529 | 8.588 |
| App library | 117.8 | 118.1 | 16.578 | 12.031 |
| Control center | 119.9 | 119.9 | 10.098 | 10.085 |
| Home | 114.4 | 114.8 | 26.899 | 26.344 |

Base 0x6ba0d3df. Gesture measurements precede toggles and include startup.
No claim of simultaneous BLE payload performance. Android returned, the
queue was empty and unlocked, and Windows closed its test listener.

### 22G100 CoreBluetooth startup isolation, 0x6badb34b

Inspected the matching arm64e shared cache offline. The source cryptex
043-19485-102.dmg had SHA256
e2c0e4269c735079d5406953936a8a5f9ff1dd6afbf4a65f947fda9c02a83c9c
on Ubuntu and its temporary Mac copy. The copy was unmounted and removed.
CBManager starts a CBXpcConnection and checks in using the main bundle.
In extractLocalDeviceStatesDictionary: the authorization branch around
0x1abfe464c can still reach setState: when a state is present. The
central manager observer calls centralManagerDidUpdateState: around
0x1abfdf948. Stage 100 alone cannot establish a denial or whether a
check-in reached bluetoothd. No OS permissions were changed.

Test image SHA256
385823c0204f6c2793e4567afb0ee32ee2e3beb2e7214e83e1e05b30d70885fe.
Reused livebands kernel without the session advertisement matcher.
Three radio service binaries matched literal. The five-gesture and
three-rejoin script matched 0x6ba10c42. The background diagnostic client
moved authorization and state snapshots off the delegate queue. This
instrumentation is absent from the driver and UIKit build. Generic iOS
app build, tools/test.sh and 13 stress unittests passed.

Windows received tablet counters for 308 verified blocks (2464 MiB in
137.342 s including outages), three failed requests and zero corrupt
blocks. Sampled rates per link were 190.19, 174.74, 154.76 and 175.61
Mbps. All 31 authorization calls and state reads returned. Both the main
and delegate queues executed all 31 markers. Zero state callbacks, last
stage 100, zero GATT reads, acknowledgements or Windows receipts and 0/4
links with concurrent progress. The reconnect report correctly failed.
This rules out a continuously stalled delegate queue in the sampled
window. It leaves the check-in, system policy and state delivery unresolved.
During this boot devicectl listed only a simulated iPad, also listed as
shut down by simctl. No real foreground app install path was available
through that interface.

Firmware peers 2/6/0, DHCP ACK 2.224/1.194/1.205 s. Both bands appeared
in scan results. The third Settings screenshot showed a selected network
and nearby entries. The controller counted 329 extended reports and
zero line/DMA errors. Windows stopped with zero reads and writes, TCP
listener closed. Android returned, queue idle and unlocked.

| Gesture | FPS base 0x6ba0d3df | FPS trial | p99 ms base | p99 ms trial |
|---|---:|---:|---:|---:|
| Unlock | 114.0 | 114.6 | 10.448 | 10.063 |
| Notification drag | 118.9 | 119.6 | 8.529 | 8.528 |
| App library | 117.8 | 118.3 | 16.578 | 11.613 |
| Control center | 119.9 | 119.9 | 10.098 | 10.030 |
| Home | 114.4 | 114.2 | 26.899 | 26.486 |

This single capture includes startup and does not measure active GATT
payload contention or establish that visual flicker is absent.

### Offline service analysis and Windows verdict checks

The bluetoothd executable staged for 0x6badb34b has SHA256
82bcdf4e7fe17d8882c8b3eaa591fd5903db06af5b24b3ca2dda45447a4f0111.
The getReadyForTCC log at 0x10004612c identifies flags for background
running, restoration, app status and a previous authorization check.
The branches at 0x100046144–0x10004615c can take a pending path for some
background sessions. This path logs a pending list insertion and can
create an FBSDisplayLayoutMonitor. Other sessions proceed to a separate
tccRequired decision. The fact that the client is a launch daemon does
not identify its runtime classification. Neither the archived USB log,
firmware and phase logs nor dump.bin contains the client bundle string
or the matching check-in and pending log markers. A system log for the
test client or a consented foreground run is still needed to distinguish
the paths. No additional boot was performed.

The old Windows combined process exited successfully with zero GATT
receipts while reconnect_report correctly rejected the trial. After the
fix, a two-second Windows combined negative control with no tablet started
the advertiser and HTTP server, returned status 1 and left zero listeners.
15 offline stress tests passed, including a phase with progress counters
from different incomplete exchanges. No positive over-air result implied.

### Discovery lifecycle and log transport audit

Both iPhoneOS CLI (arm64e, iOS 18 target) and unsigned generic UIKit builds
passed. The macOS fake central exercised both readiness orders, repeated
state and discovery notifications, connection failure, disconnect, power
loss with a late disconnect, power restoration and a stale callback after
shutdown. All passed alongside 15 offline tests and 1024 C/Python echoes.
These checks do not establish a real GATT connection or resolve the missing
first state callback.

The capture metadata for 0x6badb34b, 0x6ba10c42 and 0x6baa859f reports
qul_mode false, ios_bytes 0 and no handoff. No separate ios.log was found
in either of the first two Mac artifact directories. The 18 build list
for libQcomUsbLink includes the mux and QulNt01Bridge.c. The bridge
classifies console lines. The standalone library's log_hooks and
ios_handoff sources are absent from that list. A raw USB console capture
does not establish whether bluetoothd processed the client's check-in.

### Startup timing and foreground installation prerequisites

In 0x6ba30cee, the first logged QWRadioLoad TCP connection began at
kernel time 69.676 s. The BOOT_UNLOCK end marker was at 69.978 s and
NOTIF_DRAG ended at 85.209 s. Windows received BLE phase 10 at 98.718 s
and phase 12 at 122.937 s on its own clock. The phased client creates
the central in phase 2, after the first 24 s download interval. Its first
nonzero elapsed phase 12 sample still reported 100. This is evidence
against simply sleeping until after the unlock gesture. The clocks are
not synchronized and the gesture marker does not establish TCC readiness.

The 0x6badb34b Mach-O __TEXT,__info_plist contains the Bluetooth usage
description, local network description and org.unixnu.radio.load. The
Mac codesign inspection shows the same identifier and ad hoc signature.
This does not establish runtime bundle recognition by the OS.

The foreground target uses org.unixnu.radio.foreground. None of the ten
local development Mac provisioning profiles matched even with wildcard
matching. A manual device build with signing enabled failed for lack of
a provisioning profile. No developer account changes were made. The only
listed iPad was simulated. A provisioned foreground install on the actual
test tablet with system consent, or a scoped system log of the background
client check-in and Bluetooth state delivery, is needed for further
isolation. No additional device boot was used for this audit.

### 2026-12-13 · QcomPeripherals

Ubuntu 和 Mac 迁移到新仓库路径，保留旧路径软链接用于已有依赖缓存。
tools/test.sh 通过。用 iPhoneOS SDK 按 arm64e iOS 18 和 27 两个目标对
core/tests/peripherals.cpp 执行严格语法检查，均通过。新增外设只验证了
接口和模拟后端，没有接入真实硬件。

Mac 上两个版本各自重新编译并链接 Wifi.o、Bluetooth.o 和 QcomPeripherals.o。
包含 station.o 的构建仍提示 arm64e 与 arm64e.kernel 链接警告。
未启动平板，未复测帧率。此前蓝牙 GATT 传输问题仍未解决。

## 2026-12-13 音频第一阶段，iPadOS 18.6.2 22G100

qvanise，SM8650。均为临启，保留原始设备树和参考系统附加载荷。没有启动无线移植服务、PCM、麦克风或扬声器。没有录音。主机 tools/test.sh 通过，覆盖 GPR、AudioReach、AW882xx、ADSP 协议、时钟、型号选择、录音环和证据检查。Mac 的 iOS 18、27 两套 Audio.o 和 HAL 均生成。27 继承的内核编译参数有 macOS sysroot 警告，未在 27 真机运行。

| 轮次 | 观测 | 结论 |
|---|---|---|
| 0x6ba37815 | DTB 57344 字节，DSP 67633152 字节，适配内存布局。旧参数 adsp=1 未通过 GMU 的协同启动条件，缺 GPU HFI | 6/7，未通过。新独立 qp-scan 参数未复测 |
| 0x6bac0b71 | adsp=3，ADSP 到 13，GPR 收到一条 SPF 就绪响应，状态 1 | 启动及 DSP 通信通过 |
| 0x6badf8f1 | ADSP 到 13，SPF 就绪。0x34、0x35、0x36、0x37 均读出 0x2113 | 识别四颗 AW88261，未写功放配置 |

最后一轮镜像 SHA256 为 db5dc9ff98a1e8deceafceca2363f1c36df84bdfe68a670088e442ad98fa8e79。测试后新增录音停采、清环和过期应答处理，重新编译、预链接，未随本轮临启。独立内核预链接仍有与基线相同的 4 项未解析引用和 1 个桩函数。无线和音频合并版本超出既有可执行段空间，未上机。

**App 录放未通过验收。** iOS 18 当前的诊断包没有安装 HAL。仍需核实缓冲区保留、系统音频服务访问控制及插件加载。未验证 WCD939x 采集、功放输出、授权录音、录音文件保存、实际回放和并发性能。具体步骤见 README。

第三轮测试台启动检查和独立功放检查均通过，已恢复 Android。相同五场景脚本，对比 0x6ba0d3df。每格为 FPS / P99 帧时（微秒）。

| 场景 | 基线 | DSP 通信 | 功放识别 |
|---|---:|---:|---:|
| 解锁 | 114.0 / 10448 | 114.5 / 9402 | 114.5 / 9799 |
| 通知栏 | 118.9 / 8529 | 118.8 / 10373 | 118.8 / 8363 |
| App 资源库 | 117.8 / 16578 | 118.1 / 11321 | 118.2 / 10728 |
| 控制中心 | 119.9 / 10098 | 119.9 / 10067 | 119.9 / 8386 |
| 桌面 | 114.4 / 26899 | 114.4 / 25717 | 114.7 / 26274 |

每种模式仅一轮，通知栏 P99 在 DSP 轮增加 1844 微秒，功放轮未复现。未测试音频负载下的帧率。

## 2026-12-13 · __QCOM_EXEC 与 zba1 合并双无线 + 音频临启（0x6ba2395a）

为解除 iPadOS 18 `22G100` 原有 `__TEXT_EXEC`（头部空间 `0x9acd30`）与 `boot-args` 1024 字节上限对多外设合入的阻塞，并在仓库中建立统一外设抽象：

- 新增通用外设注册表接口 `include/PeripheralRegistry.h` 并在 `models/qvanise.json` 补充 `peripherals` 能力清单；`bash tools/test.sh` 主机测试（含 ADSP 4184 项、AudioClock 2005 项、`test_bootargs_codec.py` ASan/UBSan 往返校验）全部通过。
- `tools/build.py` 将 `QcomPeripherals`（Wi-Fi + BT + Audio）可重定位代码段拆入独立只读可执行段 `__QCOM_EXEC`（`0xcc000` 字节），原 `__TEXT_EXEC` 回落至 `0x8ec000`；`emit_prelink_11417.py` 将 `__QCOM_EXEC` 安置在保留 KEXT 间隙 `0xfffffff008bd4000`（同一 `roots['__TEXT_EXEC']` ROX/BTI 保护区间内），预链接后未闭合引用（4）与桩函数（1）与基线一致。
- 将 `nt01-kit` 的 `zba1:` `boot-args` 压缩解码器迁入 `adapters/xnu-11417/BootArgsCodec.{h,c}` 与 `pe-bootargs.inc`，实测 1038 字节联合启动参数压缩为 264 字节，XNU 延迟展开后日志打印 `NT01_BOOTARGS ... len=1038 tail=preheat-min=32768 nt01-wifi=1 -bt adsp=3 qp-aw=1`。
- Mac 回归构建 iOS 27 `QcomPeripherals.o`、`Audio.o` 与 `QcomAudio.driver` 通过；iOS 18 合并镜像（`kernel.macho` SHA-256 `948e8fcc2be92e9efb792d583029ee5155f13b94133d83d53ae2c58f3971954d`，临启包 SHA-256 `02fe88951eb7ae5f07cc60c8af0af68bbf46bf91aaeb2e5d01de8305ba73b94e`）在 `plugbench` 批次 `0x6ba2395a` 上机完成并恢复 Android，三项子系统同批验证全部通过：
  - `python3 tools/check-run.py ../plugbench/artifacts/qvanise/0x6ba2395a`：自动关联 `5785 MHz`（`join result 0`），收到 `DHCP ACK`，扫描缓存 `21 -> 29 -> 39`。
  - `python3 tests/test_coexistence.py ../plugbench/artifacts/qvanise/0x6ba2395a`：设置页可见蓝牙开关与附近设备，零异常退出，1 个 UART 客户端，13 次经典查询 / 27 对扩展 LE 扫描 / 17 条经典结果 / 280 条 LE 扩展报告，串口与 DMA 错误 `0/0`（注：本次未附带 `--trace-bt-properties`，故未校验 `QW_BT_PROP` 日志行）。
  - `python3 tools/check-audio.py ../plugbench/artifacts/qvanise/0x6ba2395a --amps`：`NT01_GMU_GATE adsp=13`、`QP_AUDIO stage=52 status=1`、GPR 就绪且四颗 AW88261（`0x34`..`0x37`）全部读出 `0x2113`。

| 场景 | 基线 0x6ba0d3df (FPS / P99 us) | 合体 0x6ba2395a (FPS / P99 us) | 变化 (FPS / P99 us) |
|---|---:|---:|---:|
| 解锁 | 114.0 / 10448 | 114.0 / 9320 | +0.0 / -1128 |
| 通知栏 | 118.9 / 8529 | 119.0 / 8377 | +0.1 / -152 |
| App 资源库 | 117.8 / 16578 | 118.1 / 16799 | +0.3 / +221 |
| 控制中心 | 119.9 / 10098 | 120.0 / 10102 | +0.1 / +4 |
| 桌面滑动 | 114.4 / 26899 | 114.5 / 26202 | +0.1 / -697 |

以上结果验证了 `__QCOM_EXEC` 分段执行、`zba1:` 启动参数扩展与无线+音频同镜共启的正确性；HAL 录放与 CoreBluetooth GATT 传输仍按后续阶段逐项验收。

## 2026-12-13 · Phase 2 完整外放 + 麦克风录音 + CoreAudio HAL 端到端实测（0x6bad1e07）

在 iPadOS 18.6.2 `22G100` 合体镜像中补齐用户态音频 HAL 与双工采集链路，并与 Wi-Fi / 蓝牙同镜实机通过 `qvanise` 全项自动化验收：

- **内核与用户态接入**：
  - `audio/kernel/QcomAudioService.cpp` 配置 `NativeSandboxGrantProcess = "audiomxd,mediaserverd"`，实现 `QcomAudioSetHostClock`（基于 `pmap_find_pa`/`phystokv` 将 CoreAudio 共享缓存中的 24 MHz 主机时钟常量修正为 SM8650 实际 19.2 MHz，`QP_AUDIO_UC clk step=0 r=0x0`）。
  - `adapters/xnu-11417/services.inc` 以只读 union 挂载 `/private/var/ngpu/audio` 到 `/System/Library/Audio/Plug-Ins/HAL`（`QP_AUDIO_HAL=5/0`）；`adapters/xnu-11417/audio-prefs.inc` 覆盖写入 `ProductIDOverride=2028` 与 `AcousticIDFolder=AID2021`（匹配 `22G100` `/Library/Audio/Tunings/AID2021/VAD/graph_configurations.plist`，日志 `QP_AUDIO_PREF idx=0/1 pid=2028 aid=AID2021 err=0`）。
  - `audio/hal/QcomAudioPlugIn.c` 补充懒重连与 `VirtualAudio.plugin` PAC-safe `AcousticID=2028` 导入重绑定；`tools/package-service18.py --audio-hal` 一并打入 `QcomAudio`、`Info.plist` 与 `_CodeSignature/CodeResources` 并写入 `service.trustcache`（CDHash `0b75df9cb13c030ff23fa85e0e4bacf3a470729e`）。
  - `platform/sm8650/audio/AudioProbe.cpp` 修复 `captured()` 对 `AR_OP_READ_DONE` 响应偏移的边界裁剪（实测 DSP 返回 `off=168624614`）并追加 `QP_AUDIO_IN rx` / `stop` 与 `in_late` 诊断日志。
- **主机与多版本编译校验**：
  - Ubuntu `bash tools/test.sh` 与 `bash tools/test-audio.sh` 全部通过（含 `test_audio_evidence.py --full --require-io` 与 `test_bootargs_codec.py`）。
  - Mac 成功编译并严格签名 iOS 18（CDHash `0b75df9cb13c030ff23fa85e0e4bacf3a470729e`）与 iOS 27（CDHash `d0b5ad2bf72b7304717af208884c9a5b032380a3`）的 `Audio.o` 及 `QcomAudio.driver`。
  - iOS 18 预链接保持未闭合引用（4）与桩函数（1）不变（`kernel.macho` SHA-256 `bd0f0c4db418a6e70f214fe07655c31cd79db4df852a18a3bb64d64d2b131919`，临启包 SHA-256 `47475d26edbf970d1923d9bf5cb80e7128ceb06f4c1217bd1b1cae5824047005`，`verify-guard-split PASS`，`WDT_BARK_MS=30000`、`WDT_BITE_MS=45000`）。
- **真机实测结果（`plugbench` 批次 `0x6bad1e07`，已恢复 Android）**：
  - `python3 tools/check-run.py ../plugbench/artifacts/qvanise/0x6bad1e07`：`5785 MHz` 自动连接，`join result 0`，收到 `DHCP ACK`。
  - `python3 tools/check-bluetooth.py ../plugbench/artifacts/qvanise/0x6bad1e07 --require-le --require-le-property`：零异常退出，1 个守护进程 / 1 个 UART 客户端，`bluetooth-le` 属性解析正常，`3` 次经典查询 / `295` 条 LE 扩展报告，串口/DMA 错误 `0/0`。
  - `python3 tools/check-audio.py ../plugbench/artifacts/qvanise/0x6bad1e07 --full --require-io`：全部通过——WCD939x SoundWire 枚举（`QP_MIC dev=1 efuse=0xa id=0x0223`），`QP_AUDIO_UC open=1`，`clk=19200000/0`，Settings → Sounds 铃声外放触发 `QP_AUDIO_OUT start` 共 4 次、`out_f=600000` + `623520`、4 颗 AW88261 全部锁相（`QP_AW_UP`/`QP_AW_ST` `st=0311`），Voice Memos 录音触发 `QP_AUDIO_IN start ok=1`、`QP_AUDIO_IN stop in_f=197760 in_late=0 done=412`，`QP_AUDIO_DIAG` 记录 `peak=0x13a04d6`（麦克风峰值 `0x013a`、外放峰值 `0x04d6`）、`late=0`、`gaps=0/0`、`overlaps=0/0`、`skew=-37..1`、`inmiss=0`；`verify_voicememos_rec.png` 可见顶部录音指示灯及 `New Recording 2`（`00:03.89`）实时红色音频波形。
  - `python3 tools/fps.py` 五场景帧率稳定无回退：`114.0 / 119.0 / 118.4 / 120.0 / 114.3` FPS。

## 2026-12-13 · Phase 3 蓝牙 CoreBluetooth / GATT 端到端与 `BTAudioHALPlugin` 共存实测（0x6bae5554）

在定位并打通 `22G100` `bluetoothd` 的后台 TCC 绕过、特权后台扫描选项以及 `/System/Library/Audio/Plug-Ins/HAL` 蓝牙音频插件并存后，于 `qvanise` 真机完成蓝牙广播、扫描、建连、GATT 特征读取、双向 ACL 收发及音频/Wi-Fi 并发回归：

- **根因诊断与修复**：
  - 反汇编 `22G100` `bluetoothd` 确认后台 `LaunchDaemon` 卡在 `stage 100` 的原因为缺少 `com.apple.bluetooth.system` / `com.apple.bluetooth.internal` 与 `kTCCServiceBluetoothAlways` entitlement（`0x10001f454`、`0x100047308`），而后续触发 `PoweredOn` 后扫描返回 `disc=0` 的原因为缺少 `UIBackgroundModes`（`bluetooth-central`/`bluetooth-peripheral`）、`com.apple.BTServer.le` 等后台权限以及特权守护进程扫描参数（`CBManagerIsPrivilegedDaemonKey`、`CBCentralManagerScanOptionIsPrivilegedDaemonKey`、`CBCentralManagerScanOptionActive`、`CBCentralManagerScanOptionRequiresActive`、`CBCentralManagerScanOptionUsecase=0x20000`）。
  - 为驱动层 `drivers/QcaBluetooth/{include/qbt.h,src/qbt_core.c}` 与 `platform/qcom/BluetoothProbe.cpp` 增加 H4 Type-2 ACL 收发包统计（`QW_BT live ... acl=%llu/%llu`），并在 `tools/check-bluetooth.py` 增加 `--require-acl` 门禁校验与主机单元测试（`drivers/QcaBluetooth/tests/runtime.c`、`tests/test_discovery.py`）。
  - 从 `22G100` 镜像原样提取未修改的苹果原生 `BTAudioHALPlugin.driver`（4 个文件）并通过 `tools/package-service18.py --bt-audio-hal` 与 `QcomAudio.driver` 一并打入 `/System/Library/Audio/Plug-Ins/HAL` 覆盖层及 `service.trustcache`。
  - 在 `tests/stress/` 新增临时诊断探针 `BleProbe.m` + `probe_host.py`（仅用于 `--load-test` 临启验证，默认镜像不包含），并验证了不含 `--load-test` 的纯净生产服务包可同时干净打包 `QcomAudio.driver` 与 `BTAudioHALPlugin.driver`。
- **主机与多版本编译校验**：
  - Ubuntu `bash tools/test.sh` 全部通过（含新增 ACL 计数与 `check-bluetooth.py --require-acl` 测试）；`tests/stress/test_{gatt_round,report,echo}.py` 全部通过。
  - Mac 成功编译 `24A446`（iOS 27）模块与 `Audio.o` / `QcomAudio.driver`；`22G100`（iOS 18）预链接保持未闭合引用（4）与桩函数（1）不变（`kernel.macho` SHA-256 `3e096f67e073e5084eff654475c1a6ecf779fd8e1ac5e956e6aa763e5e47cbb2`，临启包 SHA-256 `7d60830f71e90020ca143ddd78a29ce272e45187abf6c14c7c5ae2d46ad45203`，`verify-guard-split PASS`，`WDT_BARK_MS=30000`、`WDT_BITE_MS=45000`）。
- **真机实测结果（`plugbench` 批次 `0x6bae5554`，已恢复 Android）**：
  - `python3 tools/check-run.py ../plugbench/artifacts/qvanise/0x6bae5554`：`5785 MHz` 自动连接，`join result 0`，收到 `DHCP ACK`。
  - `BleProbe` + `probe_host.py` 端到端实测通过：`auth=3`（`AllowedAlways`）、`central=5`（`PoweredOn`, `cb=1`）、`periph=5`（`PoweredOn`, `pcb=1`）、`adv_ok=1`（`adv_err=0`）、`disc=11`、`connable=5`、`conn=1`、`svc=5`、`chr=6`、`reads=1`、`bytes=3`、`fails=0`、`done=1`（耗时 17.5 s）。
  - `python3 tools/check-bluetooth.py ../plugbench/artifacts/qvanise/0x6bae5554 --require-le --require-le-property --require-acl`：零异常退出，1 个守护进程 / 1 个 UART 客户端，`bluetooth-le ok=1`，`3` 次经典查询 / `1066` 条 LE 扩展报告，**HCI ACL 收发 `tx=28 rx=27`**，UART 线/DMA 错误 `0/0`。
  - `python3 tools/check-audio.py ../plugbench/artifacts/qvanise/0x6bae5554 --full --require-io`：`BTAudioHALPlugin.driver` 与 `QcomAudio.driver` 共存加载正常（`HAL=5/0`），4 颗 AW88261 锁相播放（`out_f=592320+629280`），WCD939x 录音采集（`in_f=203040`、`peak=0x11f04d6`、`late=0`）。
  - `python3 tools/fps.py 0x6ba0d3df ../plugbench/artifacts/qvanise/0x6bae5554` 五场景帧率零回退：`114.0 / 119.0 / 117.9 / 120.0 / 115.3` FPS（桌面滑动 +0.9 FPS，App 资源库 P99 -4288 us）。

## 2026-12-13 · Phase 4 温控 + 电池 + 传感器 + 触觉抽象 + 统一注册表全接入实测（0x6ba4b82b）

在收回 `22G100` `__DATA_CONST` 字符串搬移占用并基于 `models/qvanise.json` 与 `platform/` 参数化架构完成剩余周边驱动接入后，于 `qvanise` 真机同镜像一次性完成全部子系统验收：

- **模块与架构落地**：
  - **温控（`thermal/` + `platform/qcom/thermal/`）**：按 `qvanise` 原厂 SM8650 `active.dtb` 实测布局（`0x0c228000..0x0c22a000` / SROT `0x0c222000..0x0c224000`，15+16+13 共 44 路）与 SM8550 建表实现只读 TSENS v2 监控（`QP_THERMAL`），`thermal/tests/test_tsens.c` 主机 ASan/UBSan 测试通过。
  - **电池 / 电源（`power/` + `platform/qcom/power/`）**：实现兼容 `standard`（`qvanise`）与 `xiaomi-dual-gauge` 的通用 `QcomBattmgr` 状态机与 `IOPMPowerSource` 服务 `QcomBatteryService.cpp`（挂载于 ADSP `PMIC_RTR_ADSP_APPS` GLINK 通道），`power/tests/test_battmgr.c` 主机测试通过。
  - **传感器（`sensors/` + `platform/qcom/adsp/` + `platform/qcom/sensors/`）**：移植 QRTR + Service Locator（`IPCRTR`）、QMI SSC 客户端（`QcomSscClient`，导出 `nt01_sensor_snapshot` 与 `nt01_als_ready` 直通 iOS HID）及 FastRPC `fastrpcglink-apps-dsp` SMMU 隔离监听（`QcomSensorRpc`），并通过 `tools/package-service18.py --sensor-addon` 打入 `sensors-r24` 72 份传感器配置，`sensors/tests/test_qrtr_ssc.c` 主机测试通过。
  - **触觉（`haptics/` + `chips/qcom/QcomHvHaptics.h`）**：实现通用 Qualcomm SPMI `qcom,hv-haptics` 寄存器编解码器与主机边界测试（`haptics/tests/test_haptics.c`），依据 `qvanise` 原厂 `active.dtb` 无物理振动马达配置 `haptics: "none"` 并由 `PeripheralRegistryRuntime` 标记为 `disabled`。
- **主机与多版本构建校验**：
  - `bash tools/test.sh` 全通过（含 `test_tsens`、`test_battmgr`、`test_qrtr_ssc`、`test_haptics`、`PeripheralRegistryRuntime` 及 `tests/test_peripheral_checkers.py`）。
  - Mac 成功编译 `22G100` 全合一内核（`__DATA_CONST` 保持 `0x164000` 零膨胀，`__QCOM_EXEC` 仅 `0xd0000`）与 `24A446`（iOS 27）三套独立模块（`build.py --ios 27 --module-only`、`build-audio.py --ios 27`、`build-peripherals.py --ios 27`）。
  - iOS 18 预链接保持未闭合引用（4）与桩函数（1）不变（`kernel.macho` SHA-256 `fb18fbf2e28d2800120ae439ff47b404f38facc1d56e4784afdcbc8c2dfdb3c6`，Guard 临启镜像 SHA-256 `5de25718bda74d4fc9f4c9504dc72abe995da8ff51bc1c271e8969e5aa071e90`，`verify-guard-split PASS`，`WDT_BARK_MS=30000`、`WDT_BITE_MS=45000`）。
- **真机实测结果（`plugbench` 批次 `0x6ba4b82b`，dump SHA-256 `e8759db1c640326020c41f3893a4cc35aeaf61ee2cde5e590e26929be1c476be`，已恢复 Android）**：
  - **Wi-Fi**：`check-run.py` 通过——`5785 MHz` 自动连接，`join result 0`，收到 `DHCP ACK`，扫描缓存 `27 -> 43`。
  - **蓝牙**：`check-bluetooth.py --require-le --require-le-property` 通过——零异常退出，1 个守护进程 / 1 个 UART 客户端，`bluetooth-le ok=1`，275 条 LE 扩展报告，串口/DMA 错误 `0/0`。
  - **音频**：`check-audio.py --full --require-io` 通过——`HAL=5/0`（`QcomAudio.driver` + `BTAudioHALPlugin.driver`），4 颗 AW88261 锁相播放（`out_f=622080`），WCD939x 录音（`in_f=195840`、`peak=0x18c04d6`、`late=0`）。
  - **温控**：`check-thermal.py` 通过——`sm8650`，36 次采样，`active=44/44`（`v=20080000/20080000/20080000`），待机 `cpu=29.7C / gpu=29.7C / peak=29.7C`、压测峰值 `83.8C`，越限 `0/0/0`。
  - **电池**：`check-battery.py` 通过——`pct=100%`、`mv=4476mV`、`ma=-9mA`、`temp=20.0C`、`ext=1`、`chg=1`、`cyc=8`、`full=9804mAh`、`usb=1/1/4970mV`；桌面截图状态栏显示 `100%` 绿色充电电池。
  - **传感器**：`check-sensors.py` 通过——QRTR 发现 13 项服务，FastRPC SMMU `bank=69` 挂载，`found=0xf` 命中全部 4 路传感器（`als=36.655 lux` / 1548 帧、`accel=(62,-48,9874)` / 4234 帧、`gyro=(-11,20,-16)` / 4234 帧、`mag=(-109021,70637,418687)` / 3401 帧）。
  - **五场景帧率（vs `0x6ba0d3df`）**：解锁 `114.0`（`+0.0`, P99 `-870 us`）、通知栏 `118.8`（`-0.1`, P99 `+644 us`）、App 资源库 `117.9`（`+0.1`, P99 `-4496 us`）、控制中心 `119.9`（`+0.0`, P99 `+29 us`）、桌面滑动 `114.9`（`+0.5`, P99 `-890 us`）。

## 2026-12-13 · Phase 5 最终纯净单镜像收口全检（0x6ba84460）

在补充 Wi-Fi/BT/Audio 就绪时触发 `qp_registry_log`、增加 `QcomBatteryService` `DesignCapacity` 一致性兜底（`design=9805`）、新增 `tools/check-registry.py` 门禁检查并完善 `README.md` 后，完成最终纯净单镜像全外设+帧率终验：

- **构建与检查**：
  - Ubuntu `bash tools/test.sh` 全通过（含 `check-registry.py` 与全量 ASan/UBSan 单元测试）。
  - Mac 成功编译 `22G100` 全合一内核及 `24A446`（iOS 27）三套独立模块（`QcomPeripherals.o`、`Audio.o`、`Peripherals.o`）。
  - iOS 18 预链接（`__DATA_CONST=0x164000`、`__QCOM_EXEC=0xd4000`，未闭合引用 4 / 桩函数 1）`kernel.macho` SHA-256 为 `fcafc6e19e37ba332e010f96e750fc77bfd674ddde2c8a9d955d9849364698cd`，Guard 临启包 SHA-256 为 `39e40be53024e00c4390ac245833989cad9cf66de4cad211f1ee02dc14a41cd8`（`verify-guard-split PASS`，`WDT_BARK_MS=30000`、`WDT_BITE_MS=45000`）。
- **真机全项自动化检查（`plugbench` 批次 `0x6ba84460`，dump SHA-256 `5abab65b2f30628fa3885f21add7c3ba0226fe6f83876a010fc84ee4affe0a7f`，已恢复 Android）**：
  - `tools/check-run.py`：5785 MHz、`join result 0`、DHCP ACK、扫描缓存 `29 -> 38`。
  - `tools/check-bluetooth.py --require-le --require-le-property`：0 异常退出、1 PID、1 UART 客户端、`bluetooth-le ok=1`、309 条 LE 扩展报告、`0/0` 串口/DMA 错误。
  - `tools/check-audio.py --full --require-io`：`HAL=5/0`（`QcomAudio.driver` + `BTAudioHALPlugin.driver`）、`amps=f`、`locked=[0, 1, 2, 3]`、`mic=dev1/0x0223`、`out_f=624960`、`in_f=198240`、`peak=0x15204d6`。
  - `tools/check-thermal.py`：`sm8650`，36 轮，`active=44/44`，`cpu=31.2C`、`gpu=30.1C`、`peak=31.2C`。
  - `tools/check-battery.py`：`pct=100%`、`mv=4476mV`、`ma=0mA`、`temp=21.0C`、`ext=1`、`chg=1`、`cyc=8`、`full=9805mAh`、`design=9805mAh`。
  - `tools/check-sensors.py`：`qrtr_svcs=13`、`found=0xf`、`streams=['accel', 'als', 'gyro', 'mag']`、`samples=148`。
  - `tools/check-registry.py`：`snapshots=18`、`last_reason=bt`——最终状态 `wifi=ready bt=ready audio=ready battery=ready thermal=ready sensor=ready backlight=ready haptics=disabled`（35.39s 内全员就绪）。
  - `tools/fps.py 0x6ba0d3df` 五场景帧率零回退：`114.0 / 119.9 / 117.3 / 120.0 / 114.0` FPS（`+0.0 / +1.0 / -0.5 / +0.1 / -0.4`，App 资源库 P99 `-4407 us`）。

## 2026-12-13 · 仓库瘦身与去旧板名重构回归（0x6ba5cf70）

清理历史临时构建残留（`out/` 体积从 31 GB 缩减至 1 GB 以内），将全部自研代码、文件名、内部符号、`QcomAudio.driver`（原 `ShengAudio.driver`）及 `-Dqcom` Wi-Fi 认证驱动全面统一为通用 `Qcom*` 命名，并将 `22G100` 预编译外部静态库必需的 10 项兼容入口隔离收拢于 `adapters/xnu-11417/{legacy_abi_22g100.c,libs.json}`：

- **构建与门禁检查**：
  - Ubuntu `bash tools/test.sh`（含自研代码命名门禁与 ASan/UBSan 全量单测）全部通过；自研核心目录 `sheng` 关键字命中数为 `0`。
  - Mac 重新编译签名 `-Dqcom` `unixnu-wpa_supplicant`、`QcomAudio.driver`（iOS 18 CDHash `a66808f3859d9908039a00a7296db1e328e01fb7` / iOS 27 CDHash `d4094a3527669052c53e7f1cbbcb6c441e29a70e`）、iOS 18 全合一内核与 iOS 27 三套模块全部通过。
  - 重签含 `-Dqcom` 的 `xpc/launchd.plist`（CDHash `620598ca008a6e340e7eee13bc9554317aec7b46`），`p6-clean` 预链接 `kernel.macho` SHA-256 为 `f7e9b8a81cff75a1fe30e0a654be61716f5bc76a11a9a91d584836972a5d0057`，Guard 临启镜像 SHA-256 为 `4e23e781c17df86a3d566eb10666c2f8f780861531195b3e99811c8da6ea1764`（`verify-guard-split PASS`，`WDT_BARK_MS=30000`、`WDT_BITE_MS=45000`）。
- **真机回归实测（`plugbench` 批次 `0x6ba5cf70`，dump SHA-256 `67c886c60ab0281f18cbfecc3cbea0f2a78a469d186c557bba0c5203917a8df2`，已恢复 Android）**：
  - `check-run.py`：`5785 MHz` 自动连接，`join result 0`，`DHCP ACK`，扫描缓存 `21 -> 36`。
  - `check-bluetooth.py --require-le --require-le-property`：0 异常退出，1 守护进程 / 1 UART 客户端，`bluetooth-le ok=1`，301 条 LE 扩展报告，串口/DMA 错误 `0/0`。
  - `check-audio.py --full --require-io`：`HAL=5/0`（`QcomAudio.driver` + `BTAudioHALPlugin.driver`），4 路 AW88261 锁相播放（`out_f=618240`），WCD939x 录音（`in_f=192000`、`peak=0x15504d6`）。
  - `check-thermal.py`：`sm8650`，36 轮，`active=44/44`，`cpu=30.5C`、`gpu=30.1C`、`peak=30.5C`。
  - `check-battery.py`：`pct=100%`、`mv=4475mV`、`ma=-15mA`、`temp=21.0C`、`ext=1`、`chg=1`、`cyc=8`、`full=9810mAh`。
  - `check-sensors.py`：`qrtr_svcs=13`、`found=0xf`、`streams=['accel', 'als', 'gyro', 'mag']`、`samples=148`。
  - `check-registry.py`：`snapshots=18`、`last_reason=bt`（35.38s 内全部就绪，`haptics=disabled`）。
  - `fps.py 0x6ba0d3df`：`114.0 / 118.8 / 117.7 / 119.9 / 114.7` FPS（`+0.0 / -0.1 / -0.1 / +0.0 / +0.3`，App 资源库 P99 `-4390 us`）。

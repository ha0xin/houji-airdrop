# 交接入口

## 2026-12-05～2026-12-06：HyperOS 4（Android 17）适配、动态 CRC 校验、`v1.1.0` 与 BLE 唤醒三组对照定位

在为 HyperOS 3 基线 `353a076` 打上附注标签 **`v1.0.0`** 后，完成小米 14（`houji`）升级澎湃 **HyperOS 4（`OS4.0.2.0.XNCCNXM` / Android 17 / SDK 37 / 内核 `6.1.157-android14-11-g14047afecd8b-ab16012876`）** 的全链路适配、`v1.1.0` 精简品牌（`Houji AirDrop`）打包与真机验证：

- **内核 ABI 与原厂固件/驱动变化（免重编 `.ko`）**：
  - HyperOS 4 原厂 WLAN 固件由 `.45` 升至 `.51`（`7850.wlanfw.eval_v2_TOQ`，体积不变），原厂驱动仍为 `5.2.1.91G`（开启了 `PANIC_ON_BUG` 与 `objmgr` / HIF 调试宏，未新增原生 AWDL/passthru 支持），内核仍属冻结的 GKI `6.1-android14-11` KMI 分支。
  - 新增 [`check-ko-crc.sh`](../runtime/owly-xos/check-ko-crc.sh) 自动扫描 `/vendor_dlkm/lib/modules/*.ko` 与 `/system_dlkm/lib/modules/*.ko` 的 `__versions` 符号表，在刷入（`customize.sh`）、开机（`service.sh`）、直连预检（`install.py`）与切换前（`radio.sh`）动态校验导出符号 CRC；在 HyperOS 4 实测 **`qca=565/570`、`wonder=79/103`、`bridge=30/30`、`mismatches=0`**，无需重编 `.ko`。
- **跨 OTA 动态基线与代码审查加固**：
  - [`radio.sh`](../runtime/owly-xos/radio.sh) 取消硬编码原厂 `amss20.bin` 与驱动 `build-id` 哈希，改为 `snapshot()` 动态记录当前 OTA 基线并在同次启动 `restore()` 校验还原；跨启动（`saved_boot != boot_id`）分支清空旧哈希防止 OTA 后恢复卡死。
  - 修复 `set -e` 下 `! grep` 与 `&&` 条件列表不触发退出的缺陷（`radio.sh` 与 `install.py`），并将 [`install.py`](../runtime/owly-xos/install.py) 改为先在独立暂存目录通过 CRC 预检再停旧服务和覆盖文件。
- **Android 17 SELinux 与抗混淆 Hook**：
  - Android 17 上 `targetSdk=36` 的系统 `MIShare` 运行于版本化域 **`platform_app_36`**；[`bridge-supervisor.sh`](../runtime/owly-xos/bridge-supervisor.sh) 改为放行 `platform_app` 及 `platform_app_35..37` 对 `default_android_service` 的 `find` 权限。
  - 重写 [`Hook.java`](../runtime/owly-xos/compat/src/org/houji/xoscompat/Hook.java)（LSPosed 模块名统一为 `Houji AirDrop`，`1.1.0`）：移除硬编码的 R8 混淆接收器名，改为动态 Hook `ContextImpl` / `ContextWrapper.registerReceiver` 拦截所有 `WIFI_STATE_CHANGED` 接收器，实测无缝兼容系统 `MIShare 5.4.4` 与应用商店升级后的 **`MIShare 5.5.0`**（R8 改名为 `a.r` / `a.e0` 后自动捕获拦截）。
- **HyperOS 4 实测与 BLE 唤醒延迟三组对照定位**：
  - Mac 打开访达「隔空投送」界面时：`MIShare 5.5.0` 冷启动 **`3.485 s`**、发现 Mac 出头像 **`1.807 s`**（从点击分享共 `5.95 s`），发送 `19.40 MB` PNG 正文耗时 **`0.619 s`（`31.34 MB/s`）**、含落盘 `1.085 s`（`17.88 MB/s`）。
  - 但当 Mac 关闭访达「隔空投送」页面依赖 BLE 唤醒时，发现耗时拉长至 `17.6–51.6 s` 且约 `12 s` 后因 `ECONNREFUSED` 消失。通过 Mac 监测 `8770` 端口监听状态完成三组对照实验：

| 对照组 | 发射端与状态 | Mac 8770 端口唤醒耗时 | 后续在线稳定性 |
|---|---|---:|---|
| **实验 A** | 不同 Apple ID 账号的 iPhone | 正常唤醒 | 持续监听 **`27 s+`** 未休眠 |
| **实验 B** | 小米 14 + `MIShare 5.5.0`（**原厂 Wi-Fi 固件**，dummy `xos0`，不加载 `ezif.bin`） | **`1.15 s`** | 持续监听 **`25 s+`** 未休眠 |
| **实验 C** | 小米 14 + `MIShare 5.5.0`（**切换 `ezif.bin` + `owly-xos`**） | **`17.6–51.6 s`** | 唤醒约 **`12.4 s`** 后 Mac 主动关闭 8770 端口（`ECONNREFUSED`） |

  - **定论**：Android 17 蓝牙栈、`MIShare 5.5.0`（与 `5.4.2`/`5.4.4` 的 Apple `0x004C`/`0x05` 广播代码一致）及 Mac 侧均正常；根因是三星 `ezif.bin` 与 HyperOS 4 新版蓝牙固件在 WCN7850 上的 Wi-Fi/BT 共存调度压制了 2.4 GHz BLE 广播。已记入 [`docs/OWLY-XOS-TODO.md`](OWLY-XOS-TODO.md)（`#13`），临时规避为发送前打开 Mac 访达「隔空投送」页，候选方案为在 `Hook.java` 中切驱动前抢先发 `1.5–2 s` BLE 唤醒包。

## 2026-11-17～2026-11-18：`0fd355a` / `353a076` 合入、数据面零拷贝改造与校准评估

本轮将 `owly-xos` 推至 `main` **`353a076`**（紧接 **`0fd355a`** 的 R1–R9、F2/F6/F10 与 570 符号 CRC 审计），完成核心数据面改造并完成校准复盘与跨信道全栈调研；当前手机恢复原厂状态（`STOCK_RESTORED`），待按校准后的观测方案推进长稳与瓶颈定位。

- **主干最新合入（`0fd355a` → `353a076`）**：
  - **RX 接收数据面（`353a076`）**：[`android.rs`](../native/houji-runner/src/android.rs) 为 `wonder0` 启用 **`TPACKET_V2` mmap 环形接收缓冲**（`TP_RING_FRAME_SIZE = 16 KiB`、`TP_RING_FRAME_NR = 2048`，保留 `RecvmmsgRx` batch `32` 回退），[`driver.rs`](../native/owly/crates/owly-awdl/src/driver.rs) 将 `AIR_DRAIN_BATCH` 设为 `256`，并在 `owly-awdl` 将 `Frame` / `Packet` 解析改为切片借用（消除多处用户态载荷拷贝；需注意 [`vnet.rs`](../native/houji-runner/src/vnet.rs) TSO6 分段仍复制载荷并算校验和，[`Tap::write_tap_ethernet`](../native/houji-runner/src/android.rs#L209-L246) 仍使用 `ZERO_VNET_HDR` 逐 MSDU 写 `xos0`，未落地 RX `DATA_VALID` / `IFF_NAPI` GRO，故“零拷贝”仅限已改造的用户态 RX 切片借用与环形收包作用域）。
  - **TX 发送卸载与批量发射（`353a076`）**：`xos0` TAP 启用 `IFF_VNET_HDR`、`TUNSETVNETHDRSZ(10)` 与 `TUNSETOFFLOAD(TUN_F_CSUM | TUN_F_TSO6)`，配合 [`vnet.rs`](../native/houji-runner/src/vnet.rs) `process_tap_tx` / `complete_partial_checksum` 在用户态拆解 64 KB `VIRTIO_NET_HDR_GSO_TCPV6` 超大段；`wonder0` TX 接入 `sendmmsg` 批量提交（`TX_BATCH_CAP = 32`）与池化散列发送（`TX_POOL_INIT = 128`、`TX_POOL_MAX = 512`），`DRAIN_BATCH = 64`、`FLUSH_BUDGET_FRAMES = 64` / `FLUSH_BUDGET_US = 2_000`。
  - **协议栈与调度修复**：落地 R3 `takes_outbound()` 按对端公平限额与 `timer_due` 配额重置（`over_cap_stalled_reads`）、R6 与用户态 NDP 处理修复（[`ndp.rs`](../native/houji-runner/src/ndp.rs)），[`node.rs`](../native/owly/crates/owly-awdl/src/node.rs) `unicast_wait()` 在相邻连续共享同一信道时跳过 `UNICAST_GUARD_US`（`3 * TU`）等待；[`radio.sh`](../runtime/owly-xos/radio.sh) 默认启用 `HOUJI_OWLY_TX_ADDBA=2`、`pt_single_ring=0`、`pt_dynamic_rate=1`、`pt_tx_backpressure=1`、`pt_rate_observe=0`。`353a076` 共改 11 个文件，Rust 单元测试（`owly-awdl` 90 + 77、`houji-runner` 25）及 `aarch64-linux-android` 编译检查通过。
- **校准后的实测对照（`0fd355a` vs `353a076` `2048`-ring）**：
  - 同一裸 TCP 测速口径（在 `connect()` 完成后才启动传输计时；将两轮 2048 环测试按 **总字节数 ÷ 总耗时** 合并，Mac 未断 AP 共存环境）：
    - 小米 `xos0` → Mac `awdl0` `16 MiB`：`86.98 → 71.48 Mbps`（`−17.8%`）；`64 MiB`：`345.00 → 347.14 Mbps`（`+0.6%`）；
    - Mac `awdl0` → 小米 `xos0` `16 MiB`：`208.09 → 236.69 Mbps`（`+13.7%`）；`64 MiB`：`180.37 → 302.90 Mbps`（`+67.9%`）。
  - 结论边界：样本量为“基线 1 轮 vs 新版 2 轮”，支持“接收路径明显改善、64 MiB 上行基本持平、首轮小文件上行仍待排查”，但尚不能据此宣称“瓶颈已彻底消除”或“幅度已稳定”。此后另行运行过一轮内存载荷短测（`180.15 / 402.15 / 595.31 / 394.29 Mbps`，SHA-256 通过），但脚本警告 `自动断开 AP 未生效（power=True, ch=1）` 且未采集 `pt_rate_observe` / `pt_rx_phy_stats`、也未核验无关联 BSSID，故**不可**视作已验证的无 AP 基线，也不能单独归因于去除了 UFS 写盘。
- **上限口径与分析纠偏**：
  - **三层速率口径**：当前配置的空口 PHY 上限为 **`866.7 Mbps`**（VHT80、2SS、MCS9、SGI；若降为 1SS 为 `433.3 Mbps`）；工程上一阶段的**条件化单向 TCP 验证目标**可设为 **`500–650 Mbps`**（需接近完整同信道驻留、较深 A-MPDU、低重传与及时 ACK）；当前 Mac 共存环境下**实际可用上限尚不能确定**（本轮关闭速率观测，且缺少有效驻留时间、聚合深度与重传同步遥测）。
  - **核查驳回与边界说明**：不得使用违反 RFC 8200 最小 IPv6 链路 MTU（`1280`）的错误口径，亦不得对在槽时间固定扣除 `9.375%` 保护时间（`unicast_wait()` 在连续同信道时槽会跳过保护间隔）；内核 [`dp_pt_rate_observer.h`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_pt_rate_observer.h) 的 `pt_rate_observe` 仅观测小米 TX 完成态，观测对端（Mac）入向 PHY 须启用 [`dp_rx.c`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_rx.c) / `dp_pt_rx_phy.h` 的 `pt_rx_phy_peer` / `pt_rx_phy_stats`；用户态 `air_rx_kernel_drops=0` 仅证明该 packet socket 环未溢出，不代表驱动、固件、空口零丢包；系统 `max_frame=7935`、`MTU=1450`、用户态 `node.rs` 仍按 `peer.ht.max_amsdu()` 约束（见 [OWLY-XOS-TODO](OWLY-XOS-TODO.md)）。
- **跨信道切换（`149 ↔ 44`）全栈调研结论**：
  - **65.5 ms（64 TU）时隙级跳频在当前主机架构下不可行**：主机经 `WMI_VDEV_RESTART` 切频每次伴随 DP 暂停与 `1–2 ms` 轮询，且 [`wondertap.h`](../driver/wonder/include/wonder/wondertap.h) 未实现固件 `set_chan_sched`。
  - **会话级切至信道 `44`（`5220 MHz` VHT80）具备法规许可但全栈有多处阻塞**：实机 `iw reg get`（`CN`）允许 `5170–5250 @ 80 MHz` 非 DFS 23 dBm；但 [`wlan_hdd_passthru_control.c`](../driver/wlan/qcacld-3.0/core/hdd/src/wlan_hdd_passthru_control.c) `hdd_pt_vht80()` 硬编码只放行 `5745..=5805`（`5220` 返回 `-EOPNOTSUPP`），[`wlan_hdd_passthru_runtime.c`](../driver/wlan/qcacld-3.0/core/hdd/src/wlan_hdd_passthru_runtime.c) 启用 `pt_zero_serial=1` 限制单次加载最多 4 次调频（`hdd_pt_cookie_sequence < 5`）且 `hdd_pt_wonder_set_freq` 失败即永久置 `hdd_pt_runtime_fail`、`pt_sta_coexist=1` 禁止运行期切频，用户态 [`wonder-init.c`](../native/wonder-init/wonder-init.c)、[`radio.sh`](../runtime/owly-xos/radio.sh)、[`XosBridge.java`](../runtime/owly-xos/src/XosBridge.java) 与 [`RxTelemetry::validate`](../native/houji-runner/src/android.rs#L478) 亦均硬编码 `149 / 5745`。推进前须先同步抓取对端 Mac Channel Sequence 与 AP 频宽，确认失槽是否确实源自信道错位。
- **下一步优先级**：详细拆解与验收标准见 [`docs/OWLY-XOS-TODO.md`](OWLY-XOS-TODO.md)（最高优先级先用 `30–60 s × ≥5 轮交替` 对齐 `pt_rate_observe` + `pt_rx_phy_stats` + 驻留/重传/TCP 状态；再查 BA 所有权与首轮慢启动、验证双向 VHT/A-MSDU 限额、校准 `TPACKET` 内核时间戳并评估 RX 卸载）。

## 2026-11-15：App 共存合入与小米互传 `xos0` 高速后端

本轮推进了两条路线并完成了实机匿名化验收：

- **独立 App（`clients/owly-app/` + `runtime/owly-app/`）**：
  - 将 `2.4 GHz` 与非 DFS `5 GHz`（`5180–5240` / `5745–5825 MHz`）STA 共存合入 `radio.sh` / `control.sh` 与 `MainActivity.java`，并改用 `dc6b21e4...` 567 符号 ABI 审计驱动模块；DFS/受限频段自动回落 `pt_exclusive=1`。
  - 修复双 5 GHz 退出后 Wi-Fi 自动重连超时：增加有界 `cmd wifi start-scan` 与必要时的 WLAN 开关恢复循环；验证恢复后连接稳定、零丢包。
  - 在 `owly-airdrop/src/driver/mdns.rs` 使用 `SO_BINDTOIFINDEX` 将 IPv6 `:5353` mDNS socket 绑定到对应接口索引，避免共存多宿主下被其他服务截走单播应答；App 收发双向冒烟校验通过。
  - 解耦部署清单：`clients/owly-app/runtime-manifest.json` 定义外部内核模块与固件 SHA-256，由 `install.py` 从 `blobs/local/`（或环境变量）解析并校验；`runtime/owly-app/build-radio.py` 完成脚本校验通过。
- **小米原生互传（`runtime/owly-xos/` + `driver/wlan/` + `houji-runner` / `owly-awdl`，当前主线）**：
  - 实现 AIDL `XosBridge`（`com.domestic.xoscomm.IDomesticXOsComm/default`）与 `bridge-supervisor.sh`，在保持 SELinux `Enforcing` 下通过 `ksud sepolicy patch` 与每次启动首次 `servicemanager` `avc_cache` 驱逐让原版 `MIShare.apk` 直接绑定守护服务。
  - 在内核新增 `pt_remote_multi=1` 与 `pt_remote_peer_ctl`（最多 8 个动态远端 peer 槽位），配合用户态 `KernelPeerSync` 异步线程切换至官方 `ezif-amss20.bin` 免预绑定硬件 TX A-MPDU + REO MSDU-buffer RX（`pt_remote_rx_window=256`、`HOUJI_OWLY_TX_ADDBA=1`），并补齐 RFC 2464 组播 MAC、用户态 NDP 与单播 `:5353` mDNS 响应转投 `ff02::fb`。
  - 完成冷启动与双向发现优化：`radio.sh enter` 预置固件与事件轮询将冷启动从 `~6.2–9.2s` 压至 **`3.16–3.62s`**；`owly-awdl` `fast_discovery` 与 `Tap::peer_up` 双向 PTR 查询/提示使接收侧 NSD 就绪后 **`1.46s`** 即收到 Apple `/Discover`。
  - 实机验收（详见 [`34-owly-xos-validation.md`](airdrop/34-owly-xos-validation.md) 与 [`runtime/owly-xos/evidence/`](../runtime/owly-xos/evidence/README.md)）：
    - 16 MiB TCP 裸链路（`xos0` ↔ Mac `awdl0`，SHA-256 通过）：小米→Mac **`64.08 MB/s`**（`max_ppdu_mpdus=31`），Mac→小米 **`9.55 MB/s`**；
    - 原版 `MIShare.apk` ↔ Apple 手机双向收发 `157.80 MB` MP4 视频：发送正文 **`8.40s`（`18.79 MB/s`）**、含对端落盘 **`9.42s`（`16.75 MB/s`，`98.4%` MPDU 硬件聚合）**；接收单对端 `win=64` **`11.97s`（`13.18 MB/s`，稳态 `20.35 MB/s`）**，多对端 `win=256` 全程零丢包、`host_delayed=0`、A-MSDU 阶段 **`13.00 MB/s`（峰值 `29.54 MB/s`）**，退出均干净恢复 `STOCK_RESTORED`。

## 2026-11-12：目录整理

用户要求大致按分层 Monorepo 方向整理，**暂不增加任何版本锁定和 SHA**。本轮进行了独立构建验证，没有上机、部署、暂存或提交；既有校验逻辑和历史 SHA 记录保留。检查时发现 README 已有暂存内容，本轮保留该索引状态，没有覆盖或撤销用户暂存。

- 独立 App：`clients/owly-app/`。
- 自包含驱动目录：`driver/`（单一合并 `wlan/`、`bridge/`、`wonder/`、`configs/`、`sources.json`）。
- 公共原生协议栈与守护：`native/`（`owly/`、`houji-runner/`、`wonder-init/`）。
- App root 运行脚本：`runtime/owly-app/`；主线互传后端：`runtime/owly-xos/`。
- 构建入口：`scripts/`（已彻底脱离 `third_party/` 与独立 App 交叉依赖）。
- 实验工具与记录：`experiments/`；实机测试导航：`tests/device/`。
- 首次导入证据：`archive/import/`；旧 `review/` 与 `downloads/airdrop-driver-work` 及所有兼容链接已删除。

源码实体已移动，引用改用正式路径。独立构建流程见[构建指南](guides/building.md)和[BYOB 输入清单](guides/byob.md)。本轮实际编译验证另见[验证记录](guides/build-verification.md)。暂未统一守护进程、实现互传 Hook、整理有序驱动补丁集或改变安装产物选择。安装器仍使用当前实验驱动路径；不要将其视为重装手机现有版本。

下一步可继续收敛测试依赖和明确共享后端设计。没有用户进一步指示时，不新增锁定清单、不自动部署。用户现已授权公开仓库、提交和推送。

无线实现、实测数据、恢复限制与最后设备回执见[详细交接](airdrop/28-three-findings-handover.md)。设备状态属于历史回执，后续上机必须重新检查。[当前状态](STATUS.md)与[构建说明](guides/building.md)为常用入口。

## 隐私清理

已完成[隐私清理](PRIVACY.md)。原始日志和本地构建产物已移除，旧原始证据/哈希完整性描述不再适用于匿名化副本。既有构建成功记录是清理前的验证结果。再次实测需自行设置设备参数；不得恢复个人标识到可发布文件中。

## 构建平台解耦

正式入口为 `scripts/build-driver.sh`（Linux x86_64）、`scripts/build-userspace.sh` 与 `scripts/build-app.sh`（macOS/Linux）。入口不使用固定 SSH 主机或个人路径；旧主机配方移至 `archive/legacy-build/`。历史实验若依赖旧布局，必须显式设置 `HOUJI_LEGACY_ROOT`，不属于正式构建依赖。本轮通过 Python/shell 语法检查、生成器检查与已知个人标识扫描（含 Git 对象）；没有重新编译或上机。

## 首次公开发布审查

用户已授权创建公开 GitHub 仓库并提交推送。仓库保留组件原有许可，根目录说明许可边界；未新建版本锁或 SHA 清单。首次发布只包含源码、文档及匿名化汇总，不包含固件、APK、内核模块、签名密钥或原始设备日志。

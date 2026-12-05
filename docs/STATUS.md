# 当前状态（2026-12-06 更新，HyperOS 4 适配 `v1.1.0`）

## 已安装 App、共存合入与驱动状态

- **主线 `owly-xos` 驱动（`570` 符号审计）**：[`runtime/owly-xos/runtime-manifest.json`](../runtime/owly-xos/runtime-manifest.json) 与 [`audit-f2-f6-f10.json`](../runtime/owly-xos/audit-f2-f6-f10.json) 绑定完成 **570 个导入符号 CRC** 审计的候选模块（在 `0fd355a` 合入 Audit F2 TX 完成账本与 `250 us` 队列背压、F6 per-peer 动态速率能力、`F10` 无锁观察器与多环 `pt_single_ring=0`）。
- **暂缓的独立 App `org.houji.owly`（`567` 符号清单）**：已合入 `2.4 GHz` 与非 DFS `5 GHz`（`5180–5240` / `5745–5825 MHz`）STA 共存、`cmd wifi start-scan` 退场重连修复及 mDNS `SO_BINDTOIFINDEX`，继续保留原 `567` 符号清单（[`clients/owly-app/runtime-manifest.json`](../clients/owly-app/runtime-manifest.json)），当前迭代重心全面聚焦 `owly-xos`。
- 本地 `driver/wlan` 为增量覆盖层，包含单/多 peer 生命周期（最多 8 个动态槽位）、硬件 TX A-MPDU / REO 窗口配置、EZIF RX 标记契约与受限 `5 GHz`（当前 `hdd_pt_vht80()` 仅放行 `5745..=5805` MHz）准入；不是所有版本固件的通用接口。

## 原生小米互传（`runtime/owly-xos` 高速 `xos0` 后端）

- 通过 `XosBridge`（`com.domestic.xoscomm.IDomesticXOsComm/default`）+ `bridge-supervisor.sh`（保持 SELinux `Enforcing`）+ `owly-xosd` L2 TAP `xos0`（替代原厂 `libxos.so`），在 `pt_exclusive=1` 下搭载 `ezif-amss20.bin` 与动态多槽位（`pt_remote_multi=1`、`pt_tx_ampdu=1`、`pt_rx_msdu_buf=1`、`pt_rx_ezif_marked=1`、`pt_remote_reo=2`、`pt_remote_rx_window=256`、`pt_dynamic_rate=1`、`pt_single_ring=0`、`pt_tx_backpressure=1`、`HOUJI_OWLY_TX_ADDBA=2`）服务原版 `MIShare.apk`。
- **`0fd355a` → `353a076` 关键演进（R1–R9 + 数据面高阶零拷贝与卸载）**：
  - **R1–R9 / 延迟治理（`0fd355a`）**：落地反向纯 TCP ACK 零等待直发、`HOUJI_OWLY_TX_ADDBA=2`（`DELBA` 重建与 4 次无应答 `10 s` 恢复）、`XosBridge` `10 s` 宽限 + 状态/壳锁拆分、后台 `NeighWorker` 与 `KernelPeerSync` 退避重试、每对端轮询队列与冲刷预算。[`docs/airdrop/36-rx-no-ack-fix-and-verification.md`](airdrop/36-rx-no-ack-fix-and-verification.md) 中 `1 GiB`（`1,073,741,824 B`）原版 `MIShare` RX 回归由 `188.01 s`（`5.71 MB/s`）缩至 **`43.569 s`**（`PERF_TRANSFER` **`24.64 MB/s`**，硬件 `NO_ACK` 由 `38.22%–43.11%` 降至 **`1.46%`**）。
  - **数据面改造（`353a076`）**：`xos0` 开启 `IFF_VNET_HDR` + `TUNSETOFFLOAD(TUN_F_CSUM | TUN_F_TSO6)`（[`vnet.rs`](../native/houji-runner/src/vnet.rs) 在用户态完成 64 KB TCPv6 分段与校验和补齐）；`wonder0` 启用 **`TPACKET_V2` mmap RX 环**（`16 KiB × 2048` 帧，`RecvmmsgRx` batch `32` 回退）与 **`sendmmsg`**（`TX_BATCH_CAP=32`，TX 池 `128..512`），`owly-awdl` 将接收解析改造为切片借用（`AIR_DRAIN_BATCH=256`、`DRAIN_BATCH=64`），并补齐 R3 `takes_outbound()` `timer_due` 配额重置与 R6 / NDP 修复；全部 Rust 单元测试与 `aarch64-linux-android` 编译检查通过。
  - **作用域边界**：“零拷贝”主要覆盖用户态 RX 切片借用与 `TPACKET_V2` 环收包；[`vnet.rs`](../native/houji-runner/src/vnet.rs) TSO6 分段仍需拷贝载荷并计算校验和，[`Tap::write_tap_ethernet`](../native/houji-runner/src/android.rs#L209-L246) 仍通过 `ZERO_VNET_HDR` 逐个 MSDU 写入 `xos0`（尚未开启 `VIRTIO_NET_HDR_F_DATA_VALID` 或 RX `IFF_NAPI` GRO）。
- **校准后的实测对比与上限认知**：
  - **2048 环对比基线**（信道 149 裸 TCP，在 `connect()` 后启动传输计时；`0fd355a` 1 轮 vs `353a076` 两轮按总字节数 ÷ 总耗时合并，Mac 仍关联 AP 共存）：
    - 小米→Mac `16 MiB`：`86.98 → 71.48 Mbps`（`−17.8%`）；`64 MiB`：`345.00 → 347.14 Mbps`（`+0.6%`）；
    - Mac→小米 `16 MiB`：`208.09 → 236.69 Mbps`（`+13.7%`）；`64 MiB`：`180.37 → 302.90 Mbps`（`+67.9%`）。
    - 短测样本不足以确认波动已消除；另有一轮内存载荷短测录得 `180.15 / 402.15 / 595.31 / 394.29 Mbps`（SHA-256 通过），但脚本警告 `自动断开 AP 未生效（power=True, ch=1）` 且关闭了 PHY/速率观测，因此不能作为已验证的无 AP 极限基线或用于隔离单因素归因。
  - **上限三层口径**：当前配置空口 PHY 上限 **`866.7 Mbps`**（VHT80 2SS MCS9 SGI；1SS 为 `433.3 Mbps`）；条件化下一阶段单向 TCP 验证目标 **`500–650 Mbps`**；当前 Mac 共存实际可用容量因缺同步在槽驻留、真实 PHY 与重传遥测而**尚不能确定**。
  - **里程碑基线归档**：2026-11-15 `16 MiB`（`64.08 / 9.55 MB/s`）与原版 `MIShare` `157.80 MB` 视频双向端到端发现/落盘/超级岛验收详见 [`docs/airdrop/34-owly-xos-validation.md`](airdrop/34-owly-xos-validation.md) 与 [`runtime/owly-xos/evidence/`](../runtime/owly-xos/evidence/README.md)。
- **HyperOS 4（Android 17）适配与 `v1.1.0`（2026-12-06，`OS4.0.2.0.XNCCNXM` / 内核 `6.1.157-android14-11`）**：
  - 已为旧基线 `353a076` 打上 `v1.0.0` tag；在 HyperOS 4 上实测 3 个 `.ko` 模块动态 CRC 审计通过（`qca=565/570`、`wonder=79/103`、`bridge=30/30`、`mismatches=0`，免重编），放宽至 GKI `6.1.*-android14-11-*` 动态校验与动态原厂基线，补齐 Android 17 `platform_app_36` SELinux 放行与抗混淆 `registerReceiver` 动态 Hook（无缝兼容 `MIShare 5.4.4` 与 `5.5.0`），并统一精简品牌文案为 `Houji AirDrop`。
  - 实测 Mac 开启访达隔空投送时，`MIShare 5.5.0` 冷启动 `3.485 s`、发现出头像 `1.807 s`、`19.40 MB` PNG 实发 `0.619 s`（`31.34 MB/s`）。
  - **已知问题（`#13`）**：通过三组对照（不同账号 iPhone 持续在线 `27 s+`、小米原厂 Wi-Fi 固件 `1.15 s` 唤醒且持续在线 `25 s+`、小米切 `ezif.bin` 需 `17.6–51.6 s` 且 `12.4 s` 后 `ECONNREFUSED`）实锤 `ezif.bin` 独占无线电期间与 HyperOS 4 蓝牙固件在 WCN7850 上存在 Wi-Fi/BT 共存压制，影响未开访达时的 BLE 唤醒。
- 每次会话退出执行 `op=clear`、`pt_release` 与原厂固件/5 GHz Wi-Fi 重连，当前测试后设备处于 `STOCK_RESTORED`。

## App 路线共存测量

每轮分别传输双向各 16 MiB，SHA-256 全通过；单位十进制 MB/s，非整次 AirDrop UI 用时。

| STA / Owly | 轮次 | 小米→Mac | Mac→小米 | STA 网关 |
|---|---:|---:|---:|---|
| 2442 / 5745 MHz | 1 | 37.89 | 10.22 | 16/16 |
| 2442 / 5745 MHz | 2 | 45.42 | 4.49 | 26/26 |
| 5200 / 5745 MHz | 1 | 16.04 | 2.34 | 52/52，平均 26.557 ms |
| 5200 / 5745 MHz | 2 | 16.59 | 4.17 | 36/36，平均 30.179 ms |

双 5 GHz RX 描述符 397/397 交付，peer miss、bad descriptor、drop 为零。STA 映射 MAC 0，PASSTHRU 映射 MAC 1；这不能排除固件分时调度，也不能证明两路 RF 一直独立工作。聚合 observer 混有 STA 事件，不能把所有聚合计数归于 Owly。以上测试条件不完全相同，不是隔离变量的频段性能对比。

## 未完成项

详见完整跟踪清单 [`OWLY-XOS-TODO.md`](OWLY-XOS-TODO.md)，核心按当前优先级排列：

1. **同步观测与长稳回归（最高）**：以“单向 `30–60 s`、旧新版交替 `≥5` 轮、冷启动/预热分开统计并严格校验 AP 状态”重测，同步开启 [`pt_rate_observe`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_pt_rate_observer.h)（TX 完成）与 `pt_rx_phy_peer`/`pt_rx_phy_stats`（入向 RX PHY，经 [`dp_rx.c`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_rx.c)），测清实际 MCS/NSS、有效驻留、A-MPDU 深度与重传。
2. **BA 所有权、首轮慢启动与双向 A-MSDU 限额核对（高）**：排查 `HOUJI_OWLY_TX_ADDBA=2` 下 `tx_req=4 rx_resp=0` 及首轮小文件上行 `connect()` 后速率爬升问题；结合 VHT `max_mpdu=11454` 与 [`node.rs`](../native/owly/crates/owly-awdl/src/node.rs) `peer.ht.max_amsdu()` 约束做上行 A-MSDU 阶梯实验，以及审计接收侧 [`tlv.rs`](../native/owly/crates/owly-awdl/src/tlv.rs) `3895` / `pt_rx_capacity_4224` 与历史 `8320/7991/7935` `gt3895=0` 负结果前提。
3. **`TPACKET` 内核时间戳与 RX TAP 卸载（中高～中）**：分离 [`driver.rs`](../native/owly/crates/owly-awdl/src/driver.rs) `drain_air_rx` 的包到达时间戳与调度时刻并核对 `AIR_DRAIN_BATCH=256` 批耗时；在 [`Tap::write_tap_ethernet`](../native/houji-runner/src/android.rs#L209-L246) 评估 `VIRTIO_NET_HDR_F_DATA_VALID` 与 RX GRO。
4. **体验、密度与跨信道协同（P2）**：`MIShare` 收尾/冷启动控制面（`6b` / `7b`）优化、9+ 台设备的用户态发现表与硬件 8 槽位解耦（`#10`）、以及前置确认 Mac Channel Sequence 后的信道 `44`（`5220 MHz`）会话级切换评估（`hdd_pt_vht80` / `pt_zero_serial=1` / `pt_sta_coexist=1` / 用户态硬编码全栈改造；`65.5 ms` 宿主级快跳在 `WMI_VDEV_RESTART` 路径不可行）。
5. 独立构建与部署入口见[构建验证记录](guides/build-verification.md)；编译验收与手机运行验收分开。

最后一轮验证结束后已恢复原厂模块/固件、普通 5 GHz 连接及 `IDomesticXOsComm/default` 守护待命状态；无残留实验接口或路由。

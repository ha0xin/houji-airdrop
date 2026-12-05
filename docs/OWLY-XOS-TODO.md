# `owly-xos` 优化待办与能力核查（OWLY-XOS-TODO）

> 本文档跟踪 [`runtime/owly-xos`](../runtime/owly-xos/README.zh-CN.md) 的待实现优化项与演进状态，随开发进度持续更新；阶段性实机验证归档见 [`docs/airdrop/34-owly-xos-validation.md`](airdrop/34-owly-xos-validation.md)、[`35-rx-no-ack-and-latency-audit.md`](airdrop/35-rx-no-ack-and-latency-audit.md) 与 [`36-rx-no-ack-fix-and-verification.md`](airdrop/36-rx-no-ack-fix-and-verification.md)。

## 当前实测状态（2026-11-18，基线 `main` `353a076`）

- **最新数据面与调度演进（`0fd355a` → `353a076`）**：已落地 R1–R9（含 R3 `takes_outbound()` 按对端公平限额与 `timer_due` 配额重置、R6 / NDP 修复）、F2/F6/F10（570 符号 CRC 审计），以及 `xos0` TX `IFF_VNET_HDR` + `TSO6/CSUM`、`wonder0` `TPACKET_V2` mmap RX 环（`16 KiB × 2048`）与 `sendmmsg(32)`、`owly-awdl` 用户态切片借用解析。
- **校准后的裸 TCP 对比（信道 149 `xos0` ↔ Mac `awdl0`，在 `connect()` 后开始传输计时；`0fd355a` 1 轮 vs `353a076` 2048 环两轮按总字节数 ÷ 总耗时合并，Mac 关联 AP 共存）**：
  - 小米→Mac `16 MiB`：**`86.98 → 71.48 Mbps`**（`−17.8%`）；`64 MiB`：**`345.00 → 347.14 Mbps`**（`+0.6%`）；
  - Mac→小米 `16 MiB`：**`208.09 → 236.69 Mbps`**（`+13.7%`）；`64 MiB`：**`180.37 → 302.90 Mbps`**（`+67.9%`）。
  - 结论边界：RX 方向改善明显、64 MiB TX 基本持平，首轮小文件上行仍待排查；但“旧 1 轮 / 新 2 轮”样本量尚不能确认稳定性，也未证明“瓶颈已彻底消除”。另一次内存载荷短测录得 `180.15 / 402.15 / 595.31 / 394.29 Mbps`（SHA-256 通过），因脚本日志警告 `自动断开 AP 未生效（power=True, ch=1）` 且未核验无关联 BSSID、关闭了 PHY/速率观测，**不可**作为已证实的无 AP 基线，也不能把差异单独归因于去除写盘。
- **上限口径校准**：当前配置空口 PHY 上限为 **`866.7 Mbps`**（VHT80 2SS MCS9 SGI；降 1SS 为 `433.3 Mbps`）；条件化下一阶段单向 TCP 验证目标为 **`500–650 Mbps`**；当前 Mac 共存环境下实际可用容量因缺少真实速率分布、有效驻留、聚合深度与重传同步测量而**尚不能确定**。
- **里程碑整包归档（2026-11-15 / `0fd355a` 前后）**：`1 GiB`（`1,073,741,824 B`）原版 `MIShare` 接收回归 `43.569 s`（`24.64 MB/s`，硬件 `NO_ACK` 从 `38.22%–43.11%` 降至 **`1.46%`**，`36`）；干净 KernelSU 刷入 `157.80 MB` 视频双向收发（TX 正文 `4.23 s` / `37.31 MB/s`，RX 解包 `4.60 s` / `34.34 MB/s`，单张照片 `89 ms`），退出均自动恢复 `STOCK_RESTORED`。

---

## 一、候选项实现状态核对

| 项目 | 当前状态 | 代码位置与核查结论 |
|---|---|---|
| **`dp_rx_tid.c` 初始 RX REO 窗口 `64 → 256`** | ✅ **已完成** | [`dp_rx_tid.c`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_rx_tid.c) 新增模块参数 `pt_remote_rx_window`（`1 / 64 / 256`），在 `wlan_op_mode_passthru` + `pt_remote_reo=2` 下将 TID 0 初始硬件 REO 窗口设为 `dp_pt_initial_rx_window(soc)`；[`radio.sh`](../runtime/owly-xos/radio.sh) `insmod` 已显式传入并校验 `pt_remote_rx_window=256`。 |
| **独占无线电期间保持 `MIShare` 发现态与热重入兼容** | ✅ **已完成** | [`Hook.java`](../runtime/owly-xos/compat/src/org/houji/xoscompat/Hook.java) 在 `sys.xos.exclusive=1` 期间保持 `isWifiEnabled()=true` / `WIFI_STATE_ENABLED`，拦截反向 `setWifiEnabled(true)` 与桥接切频产生的 `WIFI_STATE_CHANGED` 广播，修复分享面板掉回 `state=1` 丢失设备列表问题。 |
| **出向 `HOUJI_OWLY_TX_ADDBA=2` 与软件 BA 生命周期完善** | ✅ **已完成（待查 `tx_req=4 rx_resp=0`）** | [`android.rs`](../native/houji-runner/src/android.rs) 与 [`radio.sh`](../runtime/owly-xos/radio.sh#L334) 已启用 `HOUJI_OWLY_TX_ADDBA=2`（`initiate_addba_window = 256`）；[`node.rs`](../native/owly/crates/owly-awdl/src/node.rs)、[`frame.rs`](../native/owly/crates/owly-awdl/src/frame.rs)、[`peer.rs`](../native/owly/crates/owly-awdl/src/peer.rs) 已补齐 `DELBA` 解析与重连、`ADDBA Response` 的 `amsdu`/`window` 约束落地及 4 次超限后 `10 s` 恢复重试；真机日志仍见 `tx_req=4 rx_resp=0`，见 `#9` BA 所有权核查。 |
| **反向纯 TCP ACK 直发、`driver` 时槽加固与 per-peer 门控（R3 / R6）** | ✅ **已完成（时间戳拆分待做）** | 已移除 `should_coalesce()` `pure_tcp_ack()` 等待与 `BURST_PAUSE_US=500`；[`node.rs`](../native/owly/crates/owly-awdl/src/node.rs) `unicast_wait()` 对连续同信道相邻时槽跳过 `UNICAST_GUARD_US`；[`driver.rs`](../native/owly/crates/owly-awdl/src/driver.rs) 实现每对端公平 `takes_outbound()` + `timer_due` 配额重置（`over_cap_stalled_reads`）、`DRAIN_BATCH=64`、`AIR_DRAIN_BATCH=256`、`64 帧 / 2 ms` 冲刷预算与 R6/NDP 修复（[`ndp.rs`](../native/houji-runner/src/ndp.rs)）；`drain_air_rx` 仍以 `ctx.now()` 替代 `TPACKET` 内核时间戳（见 `#9`）。 |
| **数据面 TX `IFF_VNET_HDR`/TSO6、`TPACKET_V2` RX 与 `sendmmsg`** | ✅ **TX 卸载与空口批收发已完成（RX TAP 卸载待做）** | [`android.rs`](../native/houji-runner/src/android.rs) 与 [`vnet.rs`](../native/houji-runner/src/vnet.rs) 已启用 `xos0` `IFF_VNET_HDR` + `TUNSETVNETHDRSZ(10)` + `TUNSETOFFLOAD(TUN_F_CSUM \| TUN_F_TSO6)`、用户态 TSO6 分段（复制至池化 `Vec<u8>` 并计算校验和）、`wonder0` `TPACKET_V2`（`16 KiB × 2048`，`RecvmmsgRx(32)` 回退）、`sendmmsg(TX_BATCH_CAP=32)` 与 TX 池（`128..512`），`owly-awdl` 改用借用切片降低 RX 用户态拷贝；[`Tap::write_tap_ethernet`](../native/houji-runner/src/android.rs#L209-L246) 仍使用 `ZERO_VNET_HDR` 逐个 MSDU 写入，未启用 RX `DATA_VALID`/GRO（见 `#4b`）。 |

---

## 二、待办改进清单（按最新优先级排序）

### P0：低改动、高确定性收益（已于 `0fd355a` 合入）

- [x] **1. 反向纯 TCP ACK 零等待直发（保留队列积压时的原地折叠）**（已在 [`36-rx-no-ack-fix-and-verification.md`](airdrop/36-rx-no-ack-fix-and-verification.md) 验证落地）
  - **现状问题与方案**：在 [`node.rs`](../native/owly/crates/owly-awdl/src/node.rs) `should_coalesce()` 移除 `packet.pure_tcp_ack().is_some()` 等待分支，仅对 `packet.data.len() >= AMSDU_COALESCE_MIN_BYTES` 凑包等待；保留 `PureTcpAck::supersedes()` 原地折叠。`1 GiB` RX 回归显示硬件 `status[2] NO_ACK` 由 `38.22%–43.11%` 降至 **`1.46%`**、`tries/completed` 由 `1.24–1.92` 降至 **`1.028`**。

- [x] **2. 切换出向 `HOUJI_OWLY_TX_ADDBA=2` 并完善软件 BA 协商与退避恢复**（已扩展至 [`frame.rs`](../native/owly/crates/owly-awdl/src/frame.rs)、[`peer.rs`](../native/owly/crates/owly-awdl/src/peer.rs)、[`node.rs`](../native/owly/crates/owly-awdl/src/node.rs)）
  - **方案与边界**：支持接收 `DELBA` 自动重置 TX BA 并触发冷却后重协商、将对端 `ADDBA Resp` 约束接入出站路径、4 次无应答后进入 `10 s` 冷却再尝试；RX 端保持安全去重边界。真机 `rx_resp=0` 与固件 BA 所有权边界纳入 `#9` 进一步排查。

- [x] **3. 调整 `XosBridge` 空闲释放宽限期（`2 s → 10 s`）、拆分锁作用域并优化 `radio.sh` 热重入**
  - **方案与结果**：[`XosBridge.java`](../runtime/owly-xos/src/XosBridge.java) 默认空闲宽限期上调至 `10 s`（`XOS_IDLE_GRACE_SEC` 范围 `1..=60`），拆分 `stateLock` 与 `shellLock`；[`radio.sh`](../runtime/owly-xos/radio.sh) 使用 `ensure_rule` + `ip -6 route replace` 幂等刷新路由并跳过有效缓存 `amss20.bin` 第三次重复哈希。

---

### P1：数据面卸载、批收发与长稳同步验收

- [x] **4a. TX 发送路径 `xos0` TAP 启用 `IFF_VNET_HDR` + `TUNSETOFFLOAD(CSUM | TSO6)`（已于 `353a076` 合入）**
  - **实现边界**：[`android.rs`](../native/houji-runner/src/android.rs) 为 `xos0` 配置 `IFF_VNET_HDR`、`TUNSETVNETHDRSZ(10)` 与 `TUN_F_CSUM | TUN_F_TSO6`；[`vnet.rs`](../native/houji-runner/src/vnet.rs) 在用户态拆解最大 64 KB IPv6/TCP GSO 大段并补齐校验和。需注意 TSO6 分段过程仍复制载荷至池化 `Vec<u8>` 并计算校验和，并非全链路零拷贝。

- [ ] **4b. RX 接收路径 TAP 卸载（`VIRTIO_NET_HDR_F_DATA_VALID` / `IFF_NAPI` GRO，中优先级）**
  - **现状问题**：当前 [`Tap::write_tap_ethernet`](../native/houji-runner/src/android.rs#L209-L246) 仍写入 `ZERO_VNET_HDR` 逐个 MSDU 提交 `xos0`，未实现 RX 校验和验证标志与 TAP GRO 合并。
  - **方案与边界**：在严格验证帧校验和完整性前不得假定校验和有效；确认条件满足后评估 `VIRTIO_NET_HDR_F_DATA_VALID` 与 `IFF_NAPI` GRO 对单流 RX CPU 与软中断的收益。

- [x] **5. `wonder0` `AF_PACKET` `TPACKET_V2` mmap 接收环、`sendmmsg` 批量发送与 RX 切片借用（已于 `353a076` 合入）**
  - **实现**：`wonder0` 开启 `TPACKET_V2` mmap 环（`16 KiB × 2048` 帧，回退 `RecvmmsgRx(32)`）与 `sendmmsg(TX_BATCH_CAP=32)` 散列提交（池 `128..512`），`owly-awdl` 改用借用切片解析、`AIR_DRAIN_BATCH=256`、`DRAIN_BATCH=64`、`64 帧 / 2 ms` 冲刷预算。
  - **待收尾约束**：`air_rx_kernel_drops=0` 仅证明短测 packet socket 未溢出，不代表驱动、固件或空口无丢包；后续须结合收包延迟、队列积压与批耗时验收 `#11` 与 `#9`。

- [ ] **11. 对齐同步遥测与长稳基线验收（当前最高优先级，决定 `500–650 Mbps` 工程目标可行性）**
  - **现状缺口**：最近两轮 `2048`-ring 与内存短测未开启驱动速率与 RX PHY 观测，且存在脚本与统计口径限制（如 `air_rx_kernel_drops=0` 只盖 socket、`no_ap` 脚本曾警告 `自动断开 AP 未生效（power=True, ch=1）` 且未核验无 BSSID 关联）。
  - **执行要求**：
    1. 每方向持续 **`30–60 s`**、旧（`0fd355a`）新（`353a076`）版本交替至少 **5 轮**，分别记录冷启动（含建连）与预热后稳定吞吐；`no-AP` 对照须显式核验 BSSID/关联状态确已断开，且不混入违反 RFC 8200 最小链路 MTU（`1280`）的错误参数。
    2. 同步采集两类驱动观测（区分发送与接收观测路径）：启用 [`dp_pt_rate_observer.h`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_pt_rate_observer.h) `pt_rate_observe` 记录小米 TX 实际 MCS/NSS/BW、MPDU/PPDU 聚合深度与硬件重传，同时启用 [`dp_rx.c`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_rx.c) / [`dp_pt_rx_phy.h`](../driver/wlan/qca-wifi-host-cmn/dp/wifi3.0/dp_pt_rx_phy.h) 的 `pt_rx_phy_peer` / `pt_rx_phy_stats` 记录 Mac 入向实际 RX PHY；并配合有效同信道驻留时间及每流 TCP 拥塞/重传状态。
    3. 先由数据定论瓶颈究竟来自**信道共存占比、实际 PHY 速率、浅聚合还是重传**，再决策目标定为 `500–650 Mbps` 还是当前共存可用上限本就在 `300–400 Mbps`。

---

### P2：BA 所有权 / VHT A-MSDU 限额、时间戳延迟、跨信道协同与系统体验

- [ ] **12. 双向 VHT / A-MSDU 限额核对与阶梯实验（高优先级）**
  - **小米→Mac（TX 聚合上限）**：[`node.rs`](../native/owly/crates/owly-awdl/src/node.rs) 目前仅按 `peer.ht.max_amsdu()` 计算 TX A-MSDU 上限（当对端 HT Cap 不置 `0x0800` 时落到 `3839` B，仅容纳 2 个 `1450` MTU 包），未结合对端在 VHT 中通告的 `max_mpdu=11454`（本地 `max_frame=7935`）。需完整核对实际 PHY、协商约束、固件及对端接收能力，做 `2 → 3 → 4 → 5` 包阶梯对照（同时注意 A-MPDU 可叠加多个 MPDU，扩大 A-MSDU 不会按比例自动翻倍，须同步观察处理耗时与重传率）。
  - **Mac→小米（RX 通告与 DMA 容量，改动成本高）**：[`tlv.rs`](../native/owly/crates/owly-awdl/src/tlv.rs) `VHT_CAP_RX_LDPC_SGI80_MPDU3895` 仍向对端通告 RX VHT Max MPDU = `3895`，绑定运行期 `pt_rx_capacity_4224` 接收缓冲与 DMA/TLV 预算（将用户态 `TPACKET` 槽扩到 `16 KiB` 并不会扩大底层驱动 RX DMA 容量；且历史上 `8320/7991/7935` 实验曾出现 `gt3895=0` 的负结果，详见 [`23-vht-rx-capacity.md`](airdrop/23-vht-rx-capacity.md) 与 [`rx-phy-next/README.zh-CN.md`](../experiments/remote-peer-probe/vht-rx-next/rx-phy-next/README.zh-CN.md)）。若放开接收通告，必须全链路重算并实测接收缓冲与 DMA 边界。

- [ ] **9. BA 所有权与首轮慢启动、内核收包时间戳及 RX BA `win=256`（高 / 中高优先级）**
  - **per-peer 门控状态更新（R3 已合入）**：[`driver.rs`](../native/owly/crates/owly-awdl/src/driver.rs) `takes_outbound()` 已不再受单一全局 backlog 锁死，已在 `0fd355a`/`353a076` 落地按对端公平预留与 `timer_due` 配额重置（`over_cap_stalled_reads`）。
  - **BA 所有权与首轮低速（高优先级）**：真机在 `HOUJI_OWLY_TX_ADDBA=2` 下仍见 `tx_req=4 rx_resp=0`（注：历史上已出现过“软件未见 `ADDBA Resp` 但固件硬件聚合已成立”的情况，不能直接推断 A-MPDU 未生效，须抓包核对固件与用户态 BA 所有权）；同时测速脚本明确在 `connect()` **之后**启动计时，`16 MiB` 首轮 TX 慢（`86.98 → 71.48 Mbps`）不能归因于计入 `293–405 ms` 建连耗时，须排查连接后的拥塞窗口爬升、调度对齐与速率收敛。
  - **RX 内核时间戳与事件循环延迟（中高优先级）**：虽然 `TPACKET_V2` 头已携带内核时间戳，但 `driver.rs` `drain_air_rx` 目前仍用消费帧时的 `ctx.now()` 作为 `rx_time`，接收积压仍会污染 AWDL 同步估计；改进时应分离“包到达时间”与“当前调度时间”并校准时钟域。同时配合采样评估 `AIR_DRAIN_BATCH=256` 单批耗时、ACK 排队时延、收包年龄分布及绑定大核收益（不可仅凭 `22%–31%` 半秒平均 CPU 推定无瞬时抢占或 IRQ/softirq 瓶颈）。
  - **放开真实空口 RX BA `win=256`**：结合 BA 所有权调查及 `frame.rs`/`peer.rs`（`64`/`128` 边界）协同推进。

- [x] **6a. 消除热路径同步 `/system/bin/ip` 与事件循环上的阻塞 Netlink / sysfs 同步**
  - **已落地**：将 `RtnlNeigh` 移入后台期望态 `NeighWorker`（含超时与重试），并将 `peer_ctl.rs` 升级为带就绪查询与指数退避的期望态同步；`Tap::open` 启动期 `/system/bin/ip` 迁移（6b）仍待评估。

- [ ] **6b. 控制面冷启动瘦身：迁移启动期 `Tap::open`、`wonder-init` 与策略路由到原生 Netlink**
  - **方案**：将 [`radio.sh`](../runtime/owly-xos/radio.sh) 中 `wonder-init`（`nl80211` 建口设频）、`ip -6 addr/route/rule` 策略路由表 `10074` 与轮询逐步并入 `owly-xosd`，继续压缩冷启动与首包耗时。

- [x] **7a. 驱动与用户态 F2 / F6 / F10 深度治理项（已完成真机调试、570 符号 CRC 审计并合入 `0fd355a`）**
  - **Audit F2 / F6 / F10**：无锁/per-CPU TX 统计 `pt_tx_stats` 与 `250 us` `hrtimer` 队列背压（`pt_tx_backpressure=1`）、per-peer 动态能力下发与 `pt_dynamic_rate=1`（修 `is_2ss=false` `0xfffc` 缺陷）、per-CPU 观察器与 `pt_single_ring=0`、`RxGaps` 迁至 `HOUJI_OWLY_RX_GAPS=1` 可选开关。

- [ ] **7b. `MIShare` 体验专项与闭源层治理（冷启动、首包延迟、收尾与 Audit F11–F13）**
  - **体验专项**：裸 TCP 吞吐提升不会自动消除 `MIShare` 落盘、`2 s` 流结束等待、设备发现及射频切换延迟（`connect()` 建连 `293–405 ms`、冷切换 `~3.16–3.62 s`）；须结合端到端 `MIShare` 计时闭环跟踪冷启动与尾包体验。
  - **Audit F11–F13**（经 [`Hook.java`](../runtime/owly-xos/compat/src/org/houji/xoscompat/Hook.java) 评估）：压缩日志高频拼串与每块 `132,096 B` 分配（F11）；接收 spool 共享锁与完结 `getFD().sync()` + 末端等待（F12）；发送 HTTP chunk framing 拆写（F13）。

- [ ] **8. 退出定向频点快连与跨信道（`149 ↔ 44` / 65.5 ms）全栈可行性与切换协同**
  - **退场快连**：[`radio.sh`](../runtime/owly-xos/radio.sh) `snapshot()` 记录原连 Wi-Fi 频点，恢复时优先触发单频点定向扫描。
  - **跨信道调研与前置动作（已剔除过期的“10% 驻留”推断）**：若本轮真仅有 10% 有效空口，866.7 Mbps 下忽略开销也至多 ~86.7 Mbps，与实测 ~300–375 Mbps 不符；推进前必须先**同步采证 Mac 实际 Channel Sequence、AP 频宽与驻留损失**：
    1. **65.5 ms（64 TU）时隙级快跳（当前架构不可行）**：主机经 `WMI_VDEV_RESTART` 切频伴随 DP 暂停与 `1–2 ms` 轮询，且 [`wondertap.h`](../driver/wonder/include/wonder/wondertap.h) 无固件 `set_chan_sched`；
    2. **会话级切至信道 `44`（`5220 MHz` VHT80）**：硬件与法规（实机 `CN` `iw reg get` 允许非 DFS `5170–5250 @ 80 MHz` 23 dBm）支持，但存在多处硬阻塞需全栈改造：[`wlan_hdd_passthru_control.c`](../driver/wlan/qcacld-3.0/core/hdd/src/wlan_hdd_passthru_control.c) `hdd_pt_vht80()` 硬编码只放行 `5745..=5805`（`5220` 返回 `-EOPNOTSUPP`）；[`wlan_hdd_passthru_runtime.c`](../driver/wlan/qcacld-3.0/core/hdd/src/wlan_hdd_passthru_runtime.c) 启用 `pt_zero_serial=1` 限制单次加载最多 4 次调频（`hdd_pt_cookie_sequence < 5`）且 `hdd_pt_wonder_set_freq` 失败即永久置 `hdd_pt_runtime_fail`；`pt_sta_coexist=1` 禁止运行期 `changing=true`；用户态 [`wonder-init.c`](../native/wonder-init/wonder-init.c)、[`radio.sh`](../runtime/owly-xos/radio.sh)、[`XosBridge.java`](../runtime/owly-xos/src/XosBridge.java) 与 [`RxTelemetry::validate`](../native/houji-runner/src/android.rs#L478) 硬编码 `149 / 5745`。

- [ ] **10. 大密度环境（`9+` 台 Apple 设备）：解耦用户态发现表与内核 `WMA_PT_MAX_PEERS=8` 硬件槽位**
  - **方案**：放宽 `owly-awdl` 用户态发现表上限（`32–64`），仅优先为活跃交互（已建 mDNS/TCP 或有排队包）对端下发 `pt_remote_peer_ctl` 占据内核 8 槽，旁观设备保留回退发送路径，避免 `evict_stalest()` 在高密度环境中频繁震荡淘汰。

- [ ] **13. [已知问题 | HyperOS 4 / Android 17] `ezif.bin` 独占无线电期间压制 BLE 唤醒广播，导致未开访达/休眠态 Apple 设备发现缓慢**
  - **现象（2026-12-06，`OS4.0.2.0.XNCCNXM` + `MIShare 5.5.0` 实测）**：
    - 当 Mac 未打开访达「隔空投送」页（`sharingd` 依赖手机 BLE 唤醒打开 8770 端口）时，开启 `owly-xos`（`ezif.bin`）后 Mac / iPhone 需 **`17.6–51.6 s`** 才被唤醒，且 Mac 唤醒约 `12 s` 后会因未持续收到 BLE 续命包主动关闭 8770 端口（`ConnectException: ECONNREFUSED`）从列表消失。
    - 若 Mac 已提前打开访达「隔空投送」页，则冷启动后 **`1.8 s`** 出头像、`19.40 MB` PNG 实发 **`31.34 MB/s`**（`0.619 s`），证明 AWDL / mDNS / 数据面均正常。
  - **三组对照实测定位（监测 Mac `8770` 端口监听状态）**：
    1. **实验 A（不同 Apple ID 账号 iPhone → Mac）**：正常唤醒 Mac 打开 `8770` 端口，并持续稳定保持在线 **`27 s+`** 未休眠；
    2. **实验 B（小米 14 + `MIShare 5.5.0`，保持 HyperOS 4 原厂 Wi-Fi 固件 + dummy `xos0`，不加载 `ezif.bin`）**：BLE 广播后仅 **`1.15 s`** 即唤醒 Mac 打开 `8770` 端口，并持续稳定保持在线 **`25 s+`** 未休眠；
    3. **实验 C（小米 14 + `MIShare 5.5.0`，切换 `ezif.bin` + `owly-xos`）**：需 **`17.6–51.6 s`** 才偶发唤醒 Mac，且约 **`12.4 s`** 后因收不到后续 BLE 续命包导致 Mac 主动关闭 `8770` 端口（`ECONNREFUSED`）。
    - **结论**：排除 Mac 侧、不同账号、Android 17 蓝牙栈及 `MIShare 5.5.0`（`0x004C`/`0x05` 广播代码与 `5.4.2`/`5.4.4` 一致），100% 确认为三星 `ezif.bin` 与 HyperOS 4 新版蓝牙固件在 WCN7850 上的 Wi-Fi/BT 共存调度压制了 2.4 GHz BLE 广播发射。
  - **临时规避**：发送前在 Mac 上打开访达「隔空投送」页面即可 1–2 秒秒出。
  - **候选修复方向**：在 [`Hook.java`](../runtime/owly-xos/compat/src/org/houji/xoscompat/Hook.java) 中 Hook `AwdlManager.acquire(...)`，在 `startDomestXOsComm(149)` 卸载原厂 Wi-Fi 之前抢先发出 `1.5–2 s` 标准 AirDrop BLE 唤醒广播（在原厂固件下提前唤醒对端），或排查 WCN7850 `ezif.bin` BT 共存参数。

---

## 三、阶段进度与后续推进顺序

1. **已完成批次（`0fd355a` + `353a076`，✅ 已合入 `main`，Rust 单测及交叉编译通过）**：
   - [x] `0fd355a`：R1–R9 协议/桥接加固、F2/F6/F10 驱动无锁观察与动态速率、570 符号 CRC 审计与 `1 GiB` RX 回归验证；
   - [x] `353a076`：`xos0` TX `IFF_VNET_HDR` + `TSO6/CSUM`、`wonder0` `TPACKET_V2`（`2048 × 16 KiB`）/ `RecvmmsgRx` / `sendmmsg`、RX 切片借用解析与 R3 `timer_due` / R6 NDP 修复。
2. **下一阶段推进顺序（按校准优先级排序）**：
   - [ ] **Step 1（最高）**：执行 `#11`（`30–60 s × ≥5 轮交替`，校验 AP 状态与计时口径，同步打开 `pt_rate_observe` + `pt_rx_phy_peer`/`pt_rx_phy_stats` + 驻留/重传采样，定位瓶颈主因）；
   - [ ] **Step 2（高）**：排查 `#9` 中的 `tx_req=4 rx_resp=0` BA 所有权与首轮 `connect()` 后慢启动，并执行 `#12` 小米→Mac `2/3/4/5` 阶梯 A-MSDU 验证；评估 `#12` RX `3895`/`4224` 容量可行性；
   - [ ] **Step 3（中高～中）**：落地 `#9` `TPACKET` 内核时间戳分离与批耗时采样，评估 `#4b` RX TAP `DATA_VALID` / `IFF_NAPI` GRO 卸载；
   - [ ] **Step 4（体验 / P2）**：按 Mac Channel Sequence 采证结论决定 `#8` 会话级信道 `44` 切换改造时机，并推进 `#6b` / `#7b`（`MIShare` 冷启动、首包与收尾）及 `#10` 9+ 对端发现解耦。

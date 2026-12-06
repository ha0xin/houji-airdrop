# Google Mosey 技术设计参考（用于后续复刻）

> **样本来源**：`MoseyApp.apk`（`com.google.android.mosey@27391@1.0.927074190`）与 `mosey_server` / `libmosey_daemon_ffi.so`。  
> **目的**：梳理 Google Mosey 在 Android 侧实现 AirDrop 互通的核心架构、并发模型、状态机与协议细节，供后续在 `owly-app` 等独立客户端中复刻多设备并行发送、稳定发现与大文件传输能力。

---

## 1. 整体分层与职责边界

```mermaid
flowchart TD
    QS["Quick Share (GMS)<br/>UI / 分享表单 / 附件管理"] -->|"ExternalProvider (aid)"| EP["MoseyApp: ExternalProvider (bpo)"]
    EP --> SP["SendProvider (btn)<br/>BLE 唤醒 / NSD 发现 / 多目标并行发送"]
    EP --> RP["ReceiveProvider (brl)<br/>NSD 广播 / HTTPS Server (/Discover,/Ask,/Upload)"]
    SP --> MC["MoseyController (boe)<br/>无线状态机 / 频段选择 / 传输引用计数"]
    RP --> MC
    MC -->|"Binder AIDL<br/>IMoseyService (buj)"| MS["mosey_server (system, NET_ADMIN/NET_RAW)"]
    MS -->|"dlopen/dlsym"| FFI["libmosey_daemon_ffi.so<br/>mosey_get_hw_cap / start_5 / stop / update"]
```

- **控制面与协议层全在 Java/Kotlin（`MoseyApp.apk`）**：包括 BLE 唤醒、NSD 服务发现/注册、AirDrop HTTPS 客户端/服务端（`/Discover`、`/Ask`、`/Upload`）、bplist 编解码、CPIO/ZIP 流式打包。
- **数据面与 L2 AWDL 链路在 Native（`mosey_server` + `libmosey_daemon_ffi.so`）**：只暴露 `IMoseyService` AIDL（`start` / `stop` / `update` 等）和虚拟网卡接口，不感知 L7 AirDrop 会话。

---

## 2. 多目标并行发送架构（核心复刻点）

Google Mosey 的发送侧不是单队列串行，而是 **单 Actor 管状态 + 每目标独立协程并发执行** 的模型：

1. **非阻塞入口**（`ExternalProvider.d()` → `btn.g.trySend(brs)`）
   - 上层每触发一次 `send(localDeviceName, shareTarget, callback)`，仅向 `SendProvider` 的无界 `Channel`（`SendCmdQueue`）投递一个 `InitiateTransfer`（`brs`）命令并立刻返回，不阻塞调用方。
2. **Actor 只做状态登记，立刻派生独立发送任务**（`SendProvider` / `btn`）
   - `SendCmdQueue` 协程（`brn`）消费 `InitiateTransfer` 时：
     - 不检查是否存在其他进行中的传输，也不等待前一个传输完成；
     - 为本次发送生成独立 `transferId = UUID.randomUUID().toString()`；
     - 调用 `MoseyController.m(transferId)` 发送 `START_TRANSFER`（`bmu`）登记活跃会话；
     - 立即在 `SupervisorJob` 作用域（`this.r`）中 `launch` 独立的发送协程 `btc` 与进度回调协程 `bsp`；
     - 将该任务的 `Job`、回调与状态写入 `Map<Long, TransferState>`（`btn.k`，键为 `targetId`），随后立刻回到循环处理下一条命令。
   - 关闭时遍历 `btn.k.values()` 批量 `cancel()` 所有活跃任务。
3. **无全局锁的并行 HTTP 传输**（`btc` / `bth` / `btk`）
   - 每个 `btc` 协程通过 `ro.p()` **创建各自的 `OkHttpClient`**，彼此连接池完全隔离；
   - `/Ask`（`bth`）和 `/Upload`（`btk`）均通过 `withContext(ioDispatcher)` 派发到无界线程池 `Executors.newCachedThreadPool(...)`（`bjv.b()` → `po.o(5)`），无全局 `Mutex`/`Semaphore` 串行化。
4. **底层引用计数状态机**（`MoseyController` / `bna`）
   - `MoseyController` 维护活跃传输集合 `Set<String> activeTransfers`（`bna.e`）：
     - `START_TRANSFER`（`bmu`）：向集合加入 `transferId`；
     - `STOP_TRANSFER`（`bmo`）：从集合移除 `transferId`，**仅当集合清空时**才退出传输态并允许恢复/关闭无线状态。

> **对比**：原版小米 `MIShare.apk` 在应用层对多设备发送做的是顺序队列；而我们的底层 `owly-xosd` / `wondertap` 已支持多 peer slot 并发，因此在 `owly-app` 中直接按 Mosey 的「`Map<targetId, Job>` + 每目标独立 HTTP 客户端 + 活跃集合引用计数」复刻即可实现真正的多设备并行发送。

---

## 3. 发现、唤醒与目标生命周期管理

### 3.1 BLE 唤醒广播（`SendProvider.v()`）
- 使用 `AdvertiseSettings`：`ADVERTISE_MODE_LOW_LATENCY (2)`、`TX_POWER_HIGH (3)`、`connectable=false`、`discoverable=false`、`ownAddressType=2`（随机不可解析地址）。
- 载荷：
  - Apple Manufacturer Data（Company ID `0x004C` = `76`），20 字节：`[0x05, 0x12, ..., byte[10]=0x01, ...]`，随机填充哈希槽位；
  - 附加 Service UUID `0000fcf1-0000-1000-8000-00805f9b34fb`（Fast Pair / Quick Share 辅助标识）。

### 3.2 NSD 发现、去重与 Tombstone（墓碑缓存）
- 使用 Android `NsdManager.discoverServices("_airdrop._tcp", PROTOCOL_DNS_SD, listener)` 发现与 `resolveService` 解析。
- **Tombstone 机制**（`btn.j` + `btn.u()` / `btn.t()`）：
  - 当 NSD 报告目标短暂消失或停止发现时，不立即把目标从 UI 列表踢掉，而是移入带定时器的 tombstone map（`5s` 或 `60s`）；
  - 若用户在目标进入 tombstone 后点击发送，`SendProvider` 会直接将其 **Revive（复活）** 放回活跃目标表并继续发起 `/Ask`；
  - 若发现同 IP 重复目标，但旧目标上存在活跃传输，则跳过 dedup，避免打断进行中的传输。
- **设备类型识别**（`btj` `/Discover` 响应解析）：
  - 解析响应 bplist 的 `ReceiverComputerName`、`Manufacturer`、`ReceiverMediaCapabilities`；
  - 若 `Manufacturer` 为 `"Google"`（忽略大小写），主动跳过（避免把另一台跑 Mosey 的 Android 当成 AirDrop 目标）；
  - 结合 NSD TXT `_dc` 字段（`"1"` / `"2"`）及设备名包含 `"iPad"` 推断图标类型。

---

## 4. AirDrop HTTPS 协议与传输细节

### 4.1 TLS / OkHttp 客户端配置（`ro.p()`）
- 强制 **TLS 1.3**（`ConnectionSpec` 仅启用 `TLS_1_3`），自定义 `TrustManager`（信任对端自签证书）、`HostnameVerifier` 与 `SocketFactory`；
- 关闭重试与重定向（`retryOnConnectionFailure = false`, `followRedirects = false`）；
- **超时设置**：`connectTimeout` 有限，`readTimeout = 0`、`writeTimeout = 0`（防止 `/Ask` 等待用户点“接受”或大文件 `/Upload` 流式传输被误超时）；
- **连接池**：每目标 `ConnectionPool(maxIdleConnections = 1, keepAlive = duration)`，让同一目标的 `/Ask` 与 `/Upload` 复用单条 keep-alive TLS 连接；IPv6 `Host` 头自动加方括号 `[fe80::...]:port`。

### 4.2 三个接口的关键约定
| 接口 | 关键请求头 / 载荷 | 说明 |
|---|---|---|
| `POST /Discover` | `Content-Type: application/octet-stream`、`Connection: close`、`User-Agent: AirDrop/1.0`；body 为空 bplist dict | 获取对端 `ReceiverComputerName`、`Manufacturer`、`ReceiverMediaCapabilities` |
| `POST /Ask` | `Connection: keep-alive`、`User-Agent: AirDrop/1.0`；bplist 含 `SenderID`、`SenderComputerName`、`BundleID="com.apple.finder"`、`ConvertMediaFormats=false`、`SenderModelName`、`TransferID={id: uuid}`、`Files` / `Items` | 文件 UTI 与目标 App 映射表内置在 `bua.java`（含图片/视频/文档/文本/压缩包等） |
| `POST /Upload` | `Connection: keep-alive`、`User-Agent: AirDrop/1.0`、`Transfer-Encoding: chunked`、`Accept-Encoding: identity`、`TotalBytes`、`TransferID` | 流式上传，实时按已写字节占 `TotalBytes` 的比例回调进度 |

### 4.3 流式打包与 >8 GiB 大文件自动切换（`bsq.java`）
- **常规文件（所有单文件 ≤ `8,589,934,591` 字节，即 `8 GiB - 1`）**：
  - `Content-Type: application/x-dvzip`（流式 CPIO `odc` + gzip，受 33-bit 八进制文件大小上限 `077777777777` 约束）。
- **超大文件（任意单文件 > `8 GiB - 1`）**：
  - 自动切换为 `Content-Type: application/zip`（流式 ZIP，突破 CPIO 8 GiB 单文件限制）。

### 4.4 接收侧（`ReceiveProvider` / `brl` + `bni`）
- 启动本地 HTTPS Server 注册 `/Discover`、`/Ask`、`/Upload` 三个路由；
- 生成随机服务名，通过 `NsdManager.registerService` 广播 `_airdrop._tcp`（带 `flags` TXT 属性）；
- 同样通过 `MoseyController` 统一协调底层无线生命周期。

---

## 5. `owly-app` 复刻清单

如果后续要在 `clients/owly-app/` 实现对标甚至超越 Google Mosey 的体验，建议按以下优先级落地：

1. **并行发送引擎**：参考 Mosey 的 `Map<PeerId, Job>` + 每目标独立 TLS 1.3 连接（`read/writeTimeout=0`）+ 活跃传输 `Set<TransferId>` 引用计数，从当前单目标连接升级为多 Apple 设备同时 `/Ask` + `/Upload`（底层 `pt_remote_multi=1` 已支持多 peer slot 硬件聚合）。
2. **继续绕过 Android `MdnsAdvertiser`，直连自研 UDP `:5353` mDNS**：`owly-app` 已通过 `SO_BINDTOIFINDEX` 自管单 socket 绕过 `system_server` 的 `MdnsAdvertiser`（避开 20–120 ms 随机退避与限流）；后续结合已在 `houji-runner` / `owly-awdl` 验证通过的 **固定信道组播对齐 `slot 0 | 10` + 收发双向 L2 单播 mDNS（保留 `ff02::fb`）**，即可兼顾跨信道发现秒出与完全自主的广播节奏控制。
3. **Tombstone 发现防抖**：给已发现的 Apple 设备加 5–15s 宽限期，避免 mDNS 偶发掉线导致目标卡片闪烁或点击发送失败，且有活跃传输时跳过同 IP 去重。
4. **流式 CPIO / ZIP 双模式打包**：默认 `application/x-dvzip` 流式直传（零临时文件），单文件超过 `8 GiB - 1` 自动切换 `application/zip`。

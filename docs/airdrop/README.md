# Owly-XOS 实测与回归报告

> 最新交接与待办请看：[交接入口](../HANDOVER.md) 与 [OWLY-XOS 优化待办](../OWLY-XOS-TODO.md)。早期 1–33 篇探索过程文档已从工作树清理（可在 Git 历史中查阅）。

## 保留的主线专题报告

- **34.** [原生小米互传 `owly-xos` 多对端硬件 TX A-MPDU、快速发现与实机双向验证](34-owly-xos-validation.md)：在 `runtime/owly-xos` 落地免预绑定多对端 `pt_remote_multi=1` + 官方 `ezif` 硬件 TX A-MPDU、冷启动加速（`~3.16–3.62s`）与双向快速发现；16 MiB TCP 小米→Mac 达 **64.08 MB/s**，原版 `MIShare.apk` 对 Apple 手机实测收发 `157.80 MB` 视频双向闭环通过并归档匿名化遥测日志。
- **35.** [小米接收方向高 `NO_ACK` 率根因与调试/兼容代码延迟吞吐审计](35-rx-no-ack-and-latency-audit.md)：定位 `1 GiB` AirDrop 接收异常中内核 TX 完成态 `NO_ACK` 飙升至 **`38.22%–43.11%`** 的物理窗错配与调度叠加机制，并系统审计 `owly-awdl` / `houji-runner` / `radio.sh` 中制约吞吐的历史兼容与调试代码。
- **36.** [小米接收方向高 `NO_ACK` 修复实施与 `1 GiB` RX 回归验证报告](36-rx-no-ack-fix-and-verification.md)：落地第 35 篇 **A1–A5 + A7** 修复并完成远端编译装机回归验证：`1 GiB` RX 耗时从 `188.01 s` 缩至 **`43.569 s`**（`PERF_TRANSFER` 均速 **`24.64 MB/s`**、峰值 **`50.53 MB/s`**），硬件 `NO_ACK` 降至 **`1.46%`**、全链路 `0` 丢包。
- **37.** [Google Mosey 技术设计参考（用于后续复刻）](37-google-mosey-architecture.md)：基于 `MoseyApp.apk` 逆向整理其分层边界、多目标并行发送模型（`SendCmdQueue` + 每目标独立协程/OkHttpClient + `Set<transferId>` 引用计数）、Tombstone 发现防抖、TLS 1.3 / `/Discover`/`/Ask`/`/Upload` 协议细节及 `>8 GiB` 自动切换 ZIP 的实现方案。

# BYOB：外部输入清单

仓库不包含闭源固件、系统 APK 或完整上游源码包，构建与部署所需的外部输入通过环境变量或 `blobs/local/` 提供。

## 编译输入

| 构建目标 | 自备输入 | 配置 |
|---|---|---|
| 驱动三个模块 | Linux x86_64、Python 3.12+、make/flex/bison/perl/pahole、libelf/OpenSSL 开发包、Android Clang | `HOUJI_CLANG_DIR`（含 `bin/clang`、`bin/ld.lld`、`bin/llvm-strip`，如 `clang-r487747c`） |
| 驱动原始源码 | MiCode kernel 与 WLAN 原始 `tar.gz` | `HOUJI_KERNEL_ARCHIVE`、`HOUJI_WLAN_ARCHIVE`（来源见 [`driver/sources.json`](../../driver/sources.json)） |
| `Owly-XOS` 原生守护 | Rust/Cargo、`aarch64-linux-android` target、Android NDK | `ANDROID_NDK_HOME`（如 NDK r30） |
| `Owly-XOS` 桥接与兼容 APK | JDK 21、Android SDK API 35、build-tools（`aapt2`/`d8`/`apksigner`）、`zip` | `JAVA_HOME`、`ANDROID_HOME`、`BUILD_TOOLS`（或 `SDK_STUB` 指定 `android.jar`） |

源码版本与来源记录在 [`driver/sources.json`](../../driver/sources.json)（MiCode kernel `8c66ad18...`、WLAN `a4da9e3b...`）。[`scripts/build-driver.py`](../../scripts/build-driver.py) 直接校验基线并合入 [`driver/wlan/`](../../driver/wlan/) 覆盖层。

## 手机运行与模块打包输入

- **主线 `Owly-XOS`**（[`runtime/owly-xos/runtime-manifest.json`](../../runtime/owly-xos/runtime-manifest.json)）：
  - 三星 SM-S928B EZIF `amss20.bin`：`blobs/local/ezif-amss20.bin` 或 `HOUJI_EZIF_FIRMWARE`。
  - 经 570 符号 CRC 审计的三个内核模块：`blobs/local/`（`qca_cld3_kiwi_v2-three-findings.ko`、`houji_wonder_bridge.ko`、`wonder.ko`）。
  - 打包 KernelSU 刷机包另需小米原厂平台签名 `MIShare.apk`：`blobs/local/MIShare.apk`，或传 `--mishare-apk` / `HOUJI_MISHARE_APK`。
- **独立 App 路线**（[`clients/owly-app/runtime-manifest.json`](../../clients/owly-app/runtime-manifest.json)）：除上述模块与 EZIF 外，扫描阶段另需 `blobs/local/dzf2-amss20.bin`（或 `HOUJI_DZF2_FIRMWARE`）。

`blobs/local/` 被 Git 忽略；安装器与打包器均对输入执行 SHA-256 校验。

#!/usr/bin/env python3
"""Package Owly-XOS runtime, stock-signed MIShare.apk, and Owly-XOS-Compat.apk into a flashable KernelSU/APatch/Magisk ZIP."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import zipfile

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
KSU_DIR = HERE / "ksu"
DIST_DIR = HERE / "dist"

VERSION = "v1.1.0"
DEFAULT_ZIP_NAME = f"owly-xos-houji-k6.1-android14-11-{VERSION}.zip"
FIXED_ZIP_TIME = (2026, 12, 5, 0, 0, 0)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def load_manifest() -> dict:
    manifest = json.loads((HERE / "runtime-manifest.json").read_text())
    audit = json.loads((REPO / manifest["audit_file"]).read_text())
    if manifest["blobs"]["qca_cld3_kiwi_v2"]["sha256"] != audit["candidate_sha256"]:
        raise SystemExit("Manifest/audit candidate_sha256 mismatch")
    if int(manifest["audit_import_count"]) != int(audit["candidate_import_count"]) or int(manifest["audit_import_count"]) != 570:
        raise SystemExit("Manifest/audit import count mismatch (expected 570)")
    if not all(audit.get("checks", {}).values()) or audit.get("unresolved_imports"):
        raise SystemExit("Audit checks failed or unresolved imports present")
    if "modules" in audit:
        for mod_key in ("qca_cld3_kiwi_v2", "wonder", "houji_wonder_bridge"):
            if manifest["blobs"][mod_key]["sha256"] != audit["modules"][mod_key]["sha256"]:
                raise SystemExit(f"Manifest/audit {mod_key} sha256 mismatch")
    return manifest


def resolve_blob(manifest: dict, blobs_dir: Path, key: str) -> Path:
    entry = manifest["blobs"][key]
    raw = os.environ.get(entry["env"])
    path = Path(raw) if raw else blobs_dir / entry["file"]
    if not path.is_file():
        raise SystemExit(
            f"Missing BYOB input '{key}': {path} (set {entry['env']} or place in {blobs_dir / entry['file']}). "
            "See docs/guides/byob.md."
        )
    actual = sha256_file(path)
    if actual != entry["sha256"]:
        raise SystemExit(
            f"SHA-256 mismatch for '{key}' ({path}): expected {entry['sha256']}, got {actual}"
        )
    return path


def verify_elf_aarch64(path: Path, label: str) -> None:
    if not path.is_file():
        raise SystemExit(f"Missing native binary {label}: {path}")
    header = path.read_bytes()[:20]
    if len(header) < 20 or header[:4] != b"\x7fELF" or header[4] != 2 or int.from_bytes(header[18:20], "little") != 183:
        raise SystemExit(f"Invalid ELF64 aarch64 binary for {label}: {path}")


def verify_zip_entries(path: Path, label: str, required_entries: tuple[str, ...]) -> None:
    if not path.is_file():
        raise SystemExit(f"Missing archive {label}: {path}")
    with zipfile.ZipFile(path, "r") as zf:
        names = set(zf.namelist())
        missing = [req for req in required_entries if req not in names]
        if missing:
            raise SystemExit(f"Archive {label} ({path}) missing required entries: {missing}")


def write_zip_bytes(zf: zipfile.ZipFile, arcname: str, data: bytes, mode: int, compress: bool = True) -> None:
    info = zipfile.ZipInfo(arcname, date_time=FIXED_ZIP_TIME)
    info.compress_type = zipfile.ZIP_DEFLATED if compress else zipfile.ZIP_STORED
    info.create_system = 3  # Unix
    info.external_attr = (0o100000 | mode) << 16
    zf.writestr(info, data)


def build_share_guide(zip_name: str, zip_sha: str, mishare_sha: str, compat_sha: str) -> str:
    return f"""# Houji AirDrop 安装说明（{VERSION}）

## 1. 文件校验

- 文件名：`{zip_name}`
- SHA-256：`{zip_sha}`
- 内置组件：
  - `Houji AirDrop` 后端运行时与内核模块
  - 原厂平台签名 `MIShare.apk`（SHA-256 `{mishare_sha[:16]}...`，若系统已安装更高版本会自动保留）
  - `Houji AirDrop` LSPosed 模块（`org.houji.xoscompat`，SHA-256 `{compat_sha[:16]}...`）

## 2. 环境要求

| 检查项 | 要求 |
|---|---|
| 机型 | 小米 14（`houji`） |
| 系统 | 澎湃 HyperOS 3 / 4（Android 16+，SDK ≥ 36） |
| 内核 | `6.1.*-android14-11-*`（刷入与开机自动校验内核兼容性） |
| Root | KernelSU / APatch / Magisk + Zygisk + LSPosed |

> 若系统升级导致内核或符号不兼容，模块会自动停用，无卡开机风险。

## 3. 安装步骤

1. 打开 **KernelSU（或 APatch / Magisk）** → 模块 → 本地安装 `{zip_name}`。
2. 打开 **LSPosed** → 模块 → 启用 **「Houji AirDrop」**（保持默认勾选的 `小米互传` 与 `Intent Resolver`）。
3. 重启手机后即可在控制中心与相册直接与 Apple 设备隔空投送。

## 4. 卸载方法

在 KernelSU / Magisk 中移除模块并重启，并在应用管理中卸载 `Houji AirDrop` 即可。
"""


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--mishare-apk",
        default=os.environ.get("HOUJI_MISHARE_APK"),
        help="Path to stock platform-signed MIShare.apk (5.4.2_20260923_1315) or set HOUJI_MISHARE_APK",
    )
    parser.add_argument(
        "--compat-apk",
        default=str(DIST_DIR / "Owly-XOS-Compat.apk"),
        help="Path to built Owly-XOS-Compat.apk (default: runtime/owly-xos/dist/Owly-XOS-Compat.apk)",
    )
    parser.add_argument(
        "--blobs-dir",
        default=os.environ.get("HOUJI_BLOBS_DIR", str(REPO / "blobs/local")),
        help="Directory containing audited BYOB kernel/firmware blobs (default: blobs/local)",
    )
    parser.add_argument(
        "--output",
        default=str(DIST_DIR / DEFAULT_ZIP_NAME),
        help=f"Output flashable ZIP path (default: runtime/owly-xos/dist/{DEFAULT_ZIP_NAME})",
    )
    args = parser.parse_args()

    blobs_dir = Path(args.blobs_dir).expanduser().resolve()
    mishare_raw = args.mishare_apk or str(blobs_dir / "MIShare.apk")
    mishare_apk = Path(mishare_raw).expanduser().resolve()
    if not mishare_apk.is_file():
        raise SystemExit(
            f"Missing stock MIShare.apk: {mishare_apk}. "
            "Pass --mishare-apk /path/to/MIShare.apk or set HOUJI_MISHARE_APK."
        )

    compat_apk = Path(args.compat_apk).expanduser().resolve()
    out_zip = Path(args.output).expanduser().resolve()

    manifest = load_manifest()
    qca_ko = resolve_blob(manifest, blobs_dir, "qca_cld3_kiwi_v2")
    ezif_bin = resolve_blob(manifest, blobs_dir, "ezif")
    bridge_ko = resolve_blob(manifest, blobs_dir, "houji_wonder_bridge")
    wonder_ko = resolve_blob(manifest, blobs_dir, "wonder")

    xosd_bin = DIST_DIR / "owly-xosd"
    wonder_init_bin = DIST_DIR / "wonder-init"
    xos_bridge_zip = DIST_DIR / "xos-bridge.zip"

    verify_elf_aarch64(xosd_bin, "owly-xosd")
    verify_elf_aarch64(wonder_init_bin, "wonder-init")
    verify_zip_entries(xos_bridge_zip, "xos-bridge.zip", ("classes.dex",))
    verify_zip_entries(
        compat_apk,
        "Owly-XOS-Compat.apk",
        ("AndroidManifest.xml", "classes.dex", "assets/xposed_init"),
    )
    verify_zip_entries(mishare_apk, "MIShare.apk", ("AndroidManifest.xml", "classes.dex"))

    payload_sources: dict[str, tuple[Path, int, bool]] = {
        "xos-bridge.zip": (xos_bridge_zip, 0o644, False),
        "bridge-supervisor.sh": (HERE / "bridge-supervisor.sh", 0o755, True),
        "check-ko-crc.sh": (HERE / "check-ko-crc.sh", 0o755, True),
        "radio.sh": (HERE / "radio.sh", 0o755, True),
        "owly-xosd": (xosd_bin, 0o755, True),
        "wonder-init": (wonder_init_bin, 0o755, True),
        "qca_cld3_kiwi_v2-three-findings.ko": (qca_ko, 0o644, True),
        "firmware/ezif.bin": (ezif_bin, 0o644, True),
        "radio/houji_wonder_bridge.ko": (bridge_ko, 0o644, True),
        "radio/wonder.ko": (wonder_ko, 0o644, True),
    }

    template_sources: dict[str, tuple[Path, int]] = {
        "META-INF/com/google/android/update-binary": (
            KSU_DIR / "META-INF/com/google/android/update-binary",
            0o755,
        ),
        "META-INF/com/google/android/updater-script": (
            KSU_DIR / "META-INF/com/google/android/updater-script",
            0o644,
        ),
        "module.prop": (KSU_DIR / "module.prop", 0o644),
        "common.sh": (KSU_DIR / "common.sh", 0o644),
        "customize.sh": (KSU_DIR / "customize.sh", 0o755),
        "service.sh": (KSU_DIR / "service.sh", 0o755),
        "uninstall.sh": (KSU_DIR / "uninstall.sh", 0o755),
    }
    for arc, (src, _) in template_sources.items():
        if not src.is_file():
            raise SystemExit(f"Missing KSU template {arc}: {src}")

    blobs_env_bytes = (
        f"EXPECTED_EZIF_SHA={manifest['blobs']['ezif']['sha256']}\n"
        f"CANDIDATE={manifest['blobs']['ezif']['sha256']}\n"
        f"QCA_SHA={manifest['blobs']['qca_cld3_kiwi_v2']['sha256']}\n"
        f"BRIDGE_SHA={manifest['blobs']['houji_wonder_bridge']['sha256']}\n"
        f"WONDER_SHA={manifest['blobs']['wonder']['sha256']}\n"
    ).encode()

    payload_hashes = {name: sha256_file(src) for name, (src, _, _) in payload_sources.items()}
    payload_hashes["blobs.env"] = hashlib.sha256(blobs_env_bytes).hexdigest()
    installation_sha_text = "".join(f"{sha}  {name}\n" for name, sha in sorted(payload_hashes.items()))

    mishare_sha = sha256_file(mishare_apk)
    compat_sha = sha256_file(compat_apk)
    apks_sha_text = (
        f"{mishare_sha}  MIShare.apk\n"
        f"{compat_sha}  Owly-XOS-Compat.apk\n"
    )

    out_zip.parent.mkdir(parents=True, exist_ok=True)
    tmp_zip = out_zip.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp_zip, "w") as zf:
        for arc, (src, mode) in template_sources.items():
            write_zip_bytes(zf, arc, src.read_bytes(), mode, compress=True)
        for name, (src, mode, compress) in sorted(payload_sources.items()):
            write_zip_bytes(zf, f"payload/{name}", src.read_bytes(), mode, compress=compress)
        write_zip_bytes(zf, "payload/blobs.env", blobs_env_bytes, 0o644, compress=True)
        write_zip_bytes(zf, "payload/installation.sha256", installation_sha_text.encode(), 0o644, compress=True)
        write_zip_bytes(zf, "apks/MIShare.apk", mishare_apk.read_bytes(), 0o644, compress=False)
        write_zip_bytes(zf, "apks/Owly-XOS-Compat.apk", compat_apk.read_bytes(), 0o644, compress=False)
        write_zip_bytes(zf, "apks/APKS.sha256", apks_sha_text.encode(), 0o644, compress=True)

    tmp_zip.replace(out_zip)
    zip_sha = sha256_file(out_zip)
    sha_file = out_zip.with_name(out_zip.name + ".sha256")
    sha_file.write_text(f"{zip_sha}  {out_zip.name}\n")

    guide_file = out_zip.parent / "SHARE-GUIDE.zh-CN.md"
    guide_file.write_text(build_share_guide(out_zip.name, zip_sha, mishare_sha, compat_sha))

    print(f"Created module ZIP: {out_zip} ({out_zip.stat().st_size:,} bytes)")
    print(f"ZIP SHA-256:        {zip_sha}")
    print(f"Share guide:        {guide_file}")


if __name__ == "__main__":
    main()

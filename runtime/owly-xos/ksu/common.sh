#!/system/bin/sh
# Shared runtime deployment helpers for Owly-XOS KernelSU / APatch / Magisk module.

sync_runtime() {
  src_dir="$1"
  mkdir -p "$NATIVE_DIR" "$RUNTIME_DIR/state" "$RUNTIME_DIR/radio" "$RUNTIME_DIR/firmware"
  chmod 700 "$NATIVE_DIR" "$RUNTIME_DIR" "$RUNTIME_DIR/state"

  rm -f "$RUNTIME_DIR/houji-owly-app"
  cp "$src_dir/payload/xos-bridge.zip" "$RUNTIME_DIR/xos-bridge.zip"
  cp "$src_dir/payload/bridge-supervisor.sh" "$RUNTIME_DIR/bridge-supervisor.sh"
  cp "$src_dir/payload/check-ko-crc.sh" "$RUNTIME_DIR/check-ko-crc.sh"
  cp "$src_dir/payload/radio.sh" "$RUNTIME_DIR/radio.sh"
  cp "$src_dir/payload/owly-xosd" "$RUNTIME_DIR/owly-xosd"
  cp "$src_dir/payload/wonder-init" "$RUNTIME_DIR/wonder-init"
  cp "$src_dir/payload/qca_cld3_kiwi_v2-three-findings.ko" "$RUNTIME_DIR/qca_cld3_kiwi_v2-three-findings.ko"
  cp "$src_dir/payload/firmware/ezif.bin" "$RUNTIME_DIR/firmware/ezif.bin"
  cp "$src_dir/payload/radio/houji_wonder_bridge.ko" "$RUNTIME_DIR/radio/houji_wonder_bridge.ko"
  cp "$src_dir/payload/radio/wonder.ko" "$RUNTIME_DIR/radio/wonder.ko"
  cp "$src_dir/payload/blobs.env" "$RUNTIME_DIR/blobs.env"
  cp "$src_dir/payload/installation.sha256" "$RUNTIME_DIR/installation.sha256"

  chmod 644 "$RUNTIME_DIR/xos-bridge.zip"
  chmod 700 "$RUNTIME_DIR/bridge-supervisor.sh" "$RUNTIME_DIR/check-ko-crc.sh" "$RUNTIME_DIR/radio.sh" "$RUNTIME_DIR/owly-xosd" "$RUNTIME_DIR/wonder-init"
  chmod 600 "$RUNTIME_DIR/qca_cld3_kiwi_v2-three-findings.ko" "$RUNTIME_DIR/firmware/ezif.bin" \
    "$RUNTIME_DIR/radio/houji_wonder_bridge.ko" "$RUNTIME_DIR/radio/wonder.ko" \
    "$RUNTIME_DIR/blobs.env" "$RUNTIME_DIR/installation.sha256"
}

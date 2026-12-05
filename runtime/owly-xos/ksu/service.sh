#!/system/bin/sh
# Boot-time supervisor for Owly-XOS AIDL bridge with strict kernel/driver safety gate.

MODDIR="${0%/*}"
EXPECTED_EZIF_SHA="37d409044902fb5e4eb47aff5c543adb0dfd6a56e4e38ff723feb823bc8b522f"
BASE_DESC="为小米 14 提供系统原生小米互传的 Apple 隔空投送支持。"

NATIVE_DIR="/data/local/tmp/xos/native"
RUNTIME_DIR="/data/local/tmp/xos/owly"

BB=""
for cand in /data/adb/ksu/bin/busybox /data/adb/ap/bin/busybox /data/adb/magisk/busybox; do
  if [ -x "$cand" ]; then
    BB="$cand"
    break
  fi
done
[ -n "$BB" ] || exit 1

set_desc() {
  if [ -w "$MODDIR/module.prop" ]; then
    awk -v pfx="$1" -v base="$BASE_DESC" '
      /^description=/ { print "description=" pfx " " base; next }
      { print }
    ' "$MODDIR/module.prop" > "$MODDIR/module.prop.tmp" && \
      mv "$MODDIR/module.prop.tmp" "$MODDIR/module.prop"
  fi
}

# Wait for Android boot completion and PackageManager readiness.
i=0
while [ "$i" -lt 120 ]; do
  if [ "$(getprop sys.boot_completed)" = "1" ] && pm path com.miui.mishare.connectivity >/dev/null 2>&1; then
    break
  fi
  i=$((i + 1))
  sleep 1
done

mkdir -p "$NATIVE_DIR" "$RUNTIME_DIR/state"

# Safety check across OTA updates: verify GKI KMI + dynamic __versions CRC before starting bridge.
ACTUAL_KERNEL="$(uname -r)"
case "$ACTUAL_KERNEL" in
  6.1.*-android14-11-*) ;;
  *)
    echo "[owly-xos] Unsupported kernel KMI (${ACTUAL_KERNEL}); refusing to start." >> "$NATIVE_DIR/owly-bridge.log"
    set_desc "[已停用：内核不兼容]"
    exit 0
    ;;
esac

sync_runtime() {
  mkdir -p "$NATIVE_DIR" "$RUNTIME_DIR/state" "$RUNTIME_DIR/radio" "$RUNTIME_DIR/firmware"
  chmod 700 "$NATIVE_DIR" "$RUNTIME_DIR" "$RUNTIME_DIR/state"
  rm -f "$RUNTIME_DIR/houji-owly-app"
  cp "$MODDIR/payload/xos-bridge.zip" "$RUNTIME_DIR/xos-bridge.zip"
  cp "$MODDIR/payload/bridge-supervisor.sh" "$RUNTIME_DIR/bridge-supervisor.sh"
  cp "$MODDIR/payload/check-ko-crc.sh" "$RUNTIME_DIR/check-ko-crc.sh"
  cp "$MODDIR/payload/radio.sh" "$RUNTIME_DIR/radio.sh"
  cp "$MODDIR/payload/owly-xosd" "$RUNTIME_DIR/owly-xosd"
  cp "$MODDIR/payload/wonder-init" "$RUNTIME_DIR/wonder-init"
  cp "$MODDIR/payload/qca_cld3_kiwi_v2-three-findings.ko" "$RUNTIME_DIR/qca_cld3_kiwi_v2-three-findings.ko"
  cp "$MODDIR/payload/firmware/ezif.bin" "$RUNTIME_DIR/firmware/ezif.bin"
  cp "$MODDIR/payload/radio/houji_wonder_bridge.ko" "$RUNTIME_DIR/radio/houji_wonder_bridge.ko"
  cp "$MODDIR/payload/radio/wonder.ko" "$RUNTIME_DIR/radio/wonder.ko"
  cp "$MODDIR/payload/installation.sha256" "$RUNTIME_DIR/installation.sha256"
  cp "$MODDIR/payload/installation.sha256" "$RUNTIME_DIR/SHA256SUMS"
  chmod 644 "$RUNTIME_DIR/xos-bridge.zip"
  chmod 700 "$RUNTIME_DIR/bridge-supervisor.sh" "$RUNTIME_DIR/check-ko-crc.sh" "$RUNTIME_DIR/radio.sh" "$RUNTIME_DIR/owly-xosd" "$RUNTIME_DIR/wonder-init"
  chmod 600 "$RUNTIME_DIR/qca_cld3_kiwi_v2-three-findings.ko" "$RUNTIME_DIR/firmware/ezif.bin" \
    "$RUNTIME_DIR/radio/houji_wonder_bridge.ko" "$RUNTIME_DIR/radio/wonder.ko" \
    "$RUNTIME_DIR/installation.sha256" "$RUNTIME_DIR/SHA256SUMS"
}

if [ ! -f "$RUNTIME_DIR/installation.sha256" ] || \
   ! cmp -s "$MODDIR/payload/installation.sha256" "$RUNTIME_DIR/installation.sha256" || \
   ! (cd "$RUNTIME_DIR" && sha256sum -c installation.sha256 >/dev/null 2>&1); then
  sync_runtime
fi

CRC_OUT="$(/system/bin/sh "$RUNTIME_DIR/check-ko-crc.sh" "$RUNTIME_DIR" 2>&1)" || {
  echo "[owly-xos] Dynamic CRC check failed: ${CRC_OUT}; refusing to start." >> "$NATIVE_DIR/owly-bridge.log"
  set_desc "[已停用：符号 CRC 不匹配]"
  exit 0
}
echo "[owly-xos] ${CRC_OUT}" >> "$NATIVE_DIR/owly-bridge.log"
cat /proc/sys/kernel/random/boot_id > "$RUNTIME_DIR/state/crc-verified.boot_id"

if [ ! -f "$RUNTIME_DIR/radio/amss20.bin" ] || \
   ! echo "${EXPECTED_EZIF_SHA}  $RUNTIME_DIR/radio/amss20.bin" | sha256sum -c - >/dev/null 2>&1; then
  rm -f "$RUNTIME_DIR/radio/amss20.bin"
  cp "$RUNTIME_DIR/firmware/ezif.bin" "$RUNTIME_DIR/radio/amss20.bin"
  chown system:system "$RUNTIME_DIR/radio/amss20.bin"
  chmod 440 "$RUNTIME_DIR/radio/amss20.bin"
  chcon u:object_r:firmware_file:s0 "$RUNTIME_DIR/radio/amss20.bin"
fi

if [ ! -e "$RUNTIME_DIR/state/saved.env" ]; then
  printf 'STOCK_RESTORED\n' > "$RUNTIME_DIR/state/status"
  printf 'STOCK_RESTORED\n' > "$NATIVE_DIR/status"
fi

set_desc "[运行中]"

while [ ! -f "$MODDIR/disable" ] && [ ! -f "$MODDIR/remove" ]; do
  "$BB" nsenter -t 1 -m /system/bin/sh "$RUNTIME_DIR/bridge-supervisor.sh" \
    </dev/null >>"$NATIVE_DIR/owly-bridge.log" 2>&1 || true
  sleep 3
done

# Module was disabled or marked for removal at runtime: stop bridge and restore stock Wi-Fi.
for pidfile in "$NATIVE_DIR/bridge.pid" "$NATIVE_DIR/supervisor.pid"; do
  p="$(cat "$pidfile" 2>/dev/null || true)"
  case "$p" in
    ''|*[!0-9]*) ;;
    *) kill -TERM "$p" 2>/dev/null || true ;;
  esac
done
if [ -x "$RUNTIME_DIR/radio.sh" ]; then
  "$BB" nsenter -t 1 -m /system/bin/sh "$RUNTIME_DIR/radio.sh" restore >>"$NATIVE_DIR/owly-bridge.log" 2>&1 || true
fi
set_desc "[已停用]"

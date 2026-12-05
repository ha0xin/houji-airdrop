#!/usr/bin/env bash
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
# shellcheck source=../../scripts/lib-android-native.sh
source "$ROOT/scripts/lib-android-native.sh"

setup_android_ndk_env "$ROOT/build/rust-app"

cargo build --release --target aarch64-linux-android --manifest-path "$HERE/native/Cargo.toml"
mkdir -p "$HERE/dist"
cp "$CARGO_TARGET_DIR/aarch64-linux-android/release/houji-owly-app" "$HERE/dist/"
build_wonder_init "$ROOT" "$HERE/dist/wonder-init"

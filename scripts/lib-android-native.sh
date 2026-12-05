#!/usr/bin/env bash
# Shared Android NDK toolchain setup and wonder-init build helper.

setup_android_ndk_env() {
  local default_target_dir="$1"
  : "${ANDROID_NDK_HOME:?BYOB: set ANDROID_NDK_HOME; see docs/guides/byob.md}"
  local tag
  case "$(uname -s)" in
    Linux) tag=linux-x86_64 ;;
    Darwin) tag=darwin-x86_64 ;;
    *) echo 'Unsupported NDK host' >&2; exit 1 ;;
  esac
  local ndk_bin="$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/$tag/bin"
  export CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER="$ndk_bin/aarch64-linux-android29-clang"
  export CC_aarch64_linux_android="$CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER"
  export AR_aarch64_linux_android="$ndk_bin/llvm-ar"
  export CARGO_TARGET_DIR="${CARGO_TARGET_DIR:-$default_target_dir}"
  test -x "$CC_aarch64_linux_android"
}

build_wonder_init() {
  local repo_root="$1"
  local out_path="$2"
  "$CC_aarch64_linux_android" -std=gnu11 -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdlib \
    -static -Wl,-e,houji_start -Wl,-z,noexecstack -Wall -Wextra -Werror \
    "$repo_root/native/wonder-init/wonder-init.c" -o "$out_path"
}

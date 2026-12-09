#!/bin/bash
# csgo_gc 2015 - Linux dedicated server build (32-bit srcds_linux), same flags as the upstream csgo_gc CI.
# Run as root on Ubuntu 24.04 (WSL works too) from anywhere:  bash tools/build_linux.sh
# Output: <repo>/build_linux/release/srcds_linux  (needs glibc >= the build machine's glibc on the server)
set -e
REPO=$(cd "$(dirname "$0")/.." && pwd)
W=$REPO/build_linux
export DEBIAN_FRONTEND=noninteractive
dpkg --add-architecture i386
apt-get update -q
apt-get install -y -q --no-install-recommends git cmake ninja-build gcc-multilib g++-multilib curl zip unzip tar pkg-config ca-certificates python3
export VCPKG_ROOT=${VCPKG_ROOT:-$HOME/vcpkg}
if [ ! -x "$VCPKG_ROOT/vcpkg" ]; then
  rm -rf "$VCPKG_ROOT"
  git clone https://github.com/microsoft/vcpkg "$VCPKG_ROOT"
  "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
fi
mkdir -p "$W/release"
cmake -B "$W/build_ds" -G Ninja -DCMAKE_BUILD_TYPE=Release -S "$REPO/src" -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DCMAKE_ASM_FLAGS=-m32 \
  -DOUTDIR="$W/release" -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x86-linux
cmake --build "$W/build_ds" --config Release --target srcds csgo_gc
ls -la "$W/release"
objdump -T "$W/release/srcds_linux" | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1
echo BUILD_DONE

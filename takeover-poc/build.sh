#!/usr/bin/env bash
# Build ButteRFly for the Seeed XIAO nRF52840, relinked to the application region
# (0x1000) above the stock Adafruit UF2 bootloader, with the 2M-PHY attack mod,
# and package it as a drag-drop .uf2 (family 0xADA52840).
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"

TC="$(echo "$HERE"/.toolchain/arm-gnu-toolchain-*-darwin-arm64-arm-none-eabi)"
SDK="$HERE/.sdk/nRF5_SDK_17.1.0_ddde560"
[ -x "$TC/bin/arm-none-eabi-gcc" ] || { echo "toolchain not found at $TC"; exit 1; }
[ -d "$SDK" ] || { echo "SDK not found at $SDK"; exit 1; }

GCC_VER="$("$TC/bin/arm-none-eabi-gcc" -dumpversion)"
echo "[*] toolchain: $TC (gcc $GCC_VER)"

printf 'GNU_INSTALL_ROOT ?= %s/bin/\nGNU_VERSION ?= %s\nGNU_PREFIX ?= arm-none-eabi\n' \
  "$TC" "$GCC_VER" > "$SDK/components/toolchain/gcc/Makefile.posix"

cd "$HERE/fw"
make clean SDK_ROOT="$SDK" PLATFORM=BOARD_XIAO_NRF52840 >/dev/null 2>&1 || true
echo "[*] building XIAO firmware (app @ 0x1000, 2M attack mod) ..."
make PLATFORM=BOARD_XIAO_NRF52840 SDK_ROOT="$SDK" -j4

HEX="build/nrf52840_xxaa.hex"
UF2="build/butterfly-xiao-uf2.uf2"
[ -f "$HEX" ] || { echo "build produced no hex"; exit 1; }

echo "[*] converting to UF2 (family 0xADA52840) ..."
python3 config/mdk-dongle/uf2conv.py "$HEX" -c -f 0xADA52840 -o "$UF2"

echo
echo "[*] artifacts:"
ls -l "$HEX" "$UF2"

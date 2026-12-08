#!/usr/bin/env bash
# Build the multi-role Omi-attacker firmware for the Seeed XIAO nRF52840 inside
# the NCS v2.7.0 toolchain env, producing a UF2 to flash via the Adafruit bootloader.
set -euo pipefail
APP="/Users/cns/httpdocs/bugged-out/takeover-poc/bugged-out-takeover"
WS="/opt/nordic/ncs/v2.7.0"

nrfutil toolchain-manager launch --ncs-version v2.7.0 -- bash -c "
  cd '$WS' &&
  west build -b xiao_ble -p always -S cdc-acm-console -s '$APP' -d '$APP/build'
" 2>&1 | tail -70

echo
echo '=== artifacts ==='
ls -l "$APP"/build/zephyr/zephyr.uf2 "$APP"/build/zephyr/zephyr.hex 2>/dev/null || echo "no UF2 (build failed?)"

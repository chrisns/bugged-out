#!/usr/bin/env bash
# Build BOTH variants of the fake wearable for the XIAO nRF52840:
#   fake-wearable-open.uf2       - unencrypted GATT (the attack works)
#   fake-wearable-encrypted.uf2  - bonded/encrypted GATT (the attack is walled)
set -euo pipefail
APP="/Users/cns/httpdocs/bugged-out/takeover-poc/fake-wearable"
WS="/opt/nordic/ncs/v2.7.0"

nrfutil toolchain-manager launch --ncs-version v2.7.0 -- bash -c "
  cd '$WS' &&
  west build -b xiao_ble -p always -S cdc-acm-console -s '$APP' -d '$APP/build-open' &&
  west build -b xiao_ble -p always -S cdc-acm-console -s '$APP' -d '$APP/build-enc' -- -DEXTRA_CONF_FILE=prj-encrypted.conf
" 2>&1 | tail -40

cp "$APP/build-open/zephyr/zephyr.uf2" "$APP/fake-wearable-open.uf2"
cp "$APP/build-enc/zephyr/zephyr.uf2"  "$APP/fake-wearable-encrypted.uf2"
echo
echo "=== artifacts ==="
ls -l "$APP"/fake-wearable-*.uf2

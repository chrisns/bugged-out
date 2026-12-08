#!/usr/bin/env bash
set -euo pipefail
APP="/Users/cns/httpdocs/bugged-out/takeover-poc/bugged-out-sentry"
WS="/opt/nordic/ncs/v2.7.0"
nrfutil toolchain-manager launch --ncs-version v2.7.0 -- bash -c "
  cd '$WS' &&
  west build -b xiao_ble -p always -S cdc-acm-console -s '$APP' -d '$APP/build'
" 2>&1 | tail -40
ls -l "$APP"/build/zephyr/zephyr.uf2 2>/dev/null || echo "no UF2 (build failed?)"

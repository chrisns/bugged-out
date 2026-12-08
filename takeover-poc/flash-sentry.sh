#!/usr/bin/env bash
# Hands-free reflash of the sentry display board - no physical double-tap.
#
# The firmware's bootloader_touch_thread watches BOTH USB CDC ports for a 1200-baud
# open and resets into the Adafruit UF2 bootloader (GPREGRET magic). macOS blocks a
# host open on the console CDC, so we touch the OTHER one (usb_cdc_acm_uart, normally
# /dev/cu.usbmodem2101). Then copy the freshly built UF2 to the bootloader drive.
#
# Usage: bash flash-sentry.sh [touch_port]   (builds first if you run build-fw.sh)
set -u
HERE="/Users/cns/httpdocs/bugged-out/takeover-poc"
UF2="$HERE/bugged-out-sentry/build/zephyr/zephyr.uf2"
DRIVE="/Volumes/XIAO-SENSE"
PORT="${1:-}"

# Pick the touch port: given arg, else the lowest-numbered usbmodem (the openable CDC).
if [ -z "$PORT" ]; then
  PORT="$(ls /dev/cu.usbmodem* 2>/dev/null | sort | head -1)"
fi

if [ ! -f "$UF2" ]; then echo "[flash] no UF2 at $UF2 - build first (bash bugged-out-sentry/build-fw.sh)"; exit 1; fi

if [ ! -d "$DRIVE" ]; then
  echo "[flash] 1200-baud touch on $PORT"
  "$HERE/.venv/bin/python" - "$PORT" <<'PY' 2>/dev/null || true
import serial, time, sys
try:
    s = serial.Serial(sys.argv[1], 1200, timeout=1); time.sleep(1.0); s.close()
except Exception as e:
    print("touch note:", e)
PY
  for _ in $(seq 1 15); do [ -d "$DRIVE" ] && break; sleep 1; done
fi

if [ ! -d "$DRIVE" ]; then
  echo "[flash] bootloader drive not present. Touch may have missed; double-tap reset once, then re-run."
  exit 1
fi

# Copy with retries: the drive can be slow to settle, and it vanishes mid-copy as the
# board reboots (the "Device not configured"/"Input-output error" on extended attrs IS
# the success signature). Stop as soon as the drive disappears (= flashed + rebooting).
for _ in $(seq 1 6); do
  cp "$UF2" "$DRIVE/" 2>/dev/null
  sync
  sleep 1
  [ -d "$DRIVE" ] || break    # drive gone => board took the image and rebooted
done
sleep 4
if [ -d "$DRIVE" ]; then
  echo "[flash] WARNING: still in bootloader - copy may not have taken, re-run."
else
  echo "[flash] done. ports: $(ls /dev/cu.usbmodem* 2>/dev/null | tr '\n' ' ')"
fi

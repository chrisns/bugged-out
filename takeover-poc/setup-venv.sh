#!/usr/bin/env bash
# Recreate the host Python environment for the attack rig, including the WHAD
# bug-fix that does not live in git (the venv is git-ignored). Idempotent.
#
# Must be Python 3.12 (3.15 crashes WHAD's read thread). Needs python3.12 on PATH.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE"

python3.12 -m venv .venv
./.venv/bin/pip install -q --upgrade pip
./.venv/bin/pip install -q whad bleak

# --- WHAD 1.2.18 fix -------------------------------------------------------
# sniffer.py calls DesynchronizationEvent in on_desynchronized() but never
# imports it -> the sniffer thread crashes with NameError every time a sniffed
# connection drops (which is exactly when we need the desync event). Add it to
# the import from whad.ble.sniffing.
SNIFF="$(./.venv/bin/python -c 'import whad.ble.connector.sniffer as s; print(s.__file__)')"
if ! grep -q "SynchronizationEvent, DesynchronizationEvent" "$SNIFF"; then
  perl -0pi -e 's/SynchronizationProgressEvent, SynchronizationEvent, KeyExtractedEvent/SynchronizationProgressEvent, SynchronizationEvent, DesynchronizationEvent, KeyExtractedEvent/' "$SNIFF"
  echo "[*] patched DesynchronizationEvent import in $SNIFF"
else
  echo "[*] DesynchronizationEvent import already patched"
fi

./.venv/bin/python -c "from whad.ble.connector.sniffer import Sniffer; from bleak import BleakScanner; print('[*] venv ready (whad + bleak + fix)')"

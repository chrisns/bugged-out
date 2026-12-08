#!/usr/bin/env bash
# Build a relocatable, self-contained VictimBT.app from victim.py + the
# victimbt_entry.py shim: Python and bleak are frozen in, the Bluetooth TCC key
# is baked into Info.plist, and the bundle is ad-hoc signed so macOS gives it a
# stable code identity for the Bluetooth grant. Runs on a macOS runner in CI (or
# on a Mac locally). Output: dist/VictimBT.app and dist/VictimBT.app.zip
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE"

BUNDLE_ID="uk.me.cns.victimbt"
APP="dist/VictimBT.app"

echo "[*] python: $(python3 --version), pyinstaller: $(python3 -m PyInstaller --version)"

rm -rf build dist VictimBT.spec

echo "[*] freezing VictimBT.app (PyInstaller --windowed) ..."
python3 -m PyInstaller \
  --noconfirm --clean --windowed \
  --name VictimBT \
  --osx-bundle-identifier "$BUNDLE_ID" \
  --paths "$HERE" \
  --collect-all bleak \
  --hidden-import victim \
  --hidden-import CoreBluetooth \
  --hidden-import Foundation \
  --hidden-import libdispatch \
  --hidden-import objc \
  victimbt_entry.py

[ -d "$APP" ] || { echo "PyInstaller produced no $APP"; exit 1; }

echo "[*] baking Info.plist keys (Bluetooth TCC grant + agent app) ..."
PLIST="$APP/Contents/Info.plist"
pb() { /usr/libexec/PlistBuddy -c "$1" "$PLIST"; }
pb "Set :CFBundleName VictimBT" || pb "Add :CFBundleName string VictimBT"
pb "Set :CFBundleDisplayName VictimBT" || pb "Add :CFBundleDisplayName string VictimBT"
pb "Set :CFBundleIdentifier $BUNDLE_ID" || pb "Add :CFBundleIdentifier string $BUNDLE_ID"
pb "Set :CFBundleShortVersionString ${VICTIMBT_VERSION:-1.0}" || pb "Add :CFBundleShortVersionString string ${VICTIMBT_VERSION:-1.0}"
pb "Add :LSUIElement bool true" 2>/dev/null || pb "Set :LSUIElement true"
pb "Add :NSBluetoothAlwaysUsageDescription string 'Authorised BLE security research against the owner's own devices.'" 2>/dev/null \
  || pb "Set :NSBluetoothAlwaysUsageDescription 'Authorised BLE security research against the owner's own devices.'"

echo "[*] ad-hoc codesigning (stable identity for the TCC grant) ..."
codesign --force --deep --timestamp=none -s - "$APP"
codesign --verify --deep --strict --verbose=2 "$APP"

echo "[*] packaging dist/VictimBT.app.zip ..."
ditto -c -k --sequesterRsrc --keepParent "$APP" "dist/VictimBT.app.zip"

echo
echo "[*] artifacts:"
ls -lh "$APP/Contents/MacOS/VictimBT" "dist/VictimBT.app.zip"
echo "[*] done."

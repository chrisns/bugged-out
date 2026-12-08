# Cross-device BLE evidence, part 6: December 2026 new entrants

A second sweep of the AI and recording wearable market, adding 23 devices to the catalogue in
[part 5](cross-device-ble-evidence-5-catalogue.md). The question is the same: what, if anything, can
a passive BLE scanner match in the advertisement before any connection, and is the device's GATT the
open, unbonded kind this project can man-in-the-middle, or is it bonded or not-BLE and only
detectable.

Compiled 2026-12-08. As before I tested no device physically; every signature comes from a primary
source (open firmware, an official SDK, a companion-app teardown, an FCC exhibit, a real sniff, or
the Bluetooth SIG company-identifier list). I invented no UUID. Twelve of the 23 carry a confirmed,
passively matchable advertised signature; the other eleven are real shipping devices with a BLE
radio but no public fingerprint yet, logged so a later device-in-hand scan has a row to fill.

One discipline mattered more here than in part 5: a service UUID that a companion app uses is often a
**GATT** service read after connecting, not something in the advertisement. A scanner cannot match it
passively. Where a single source gave a UUID, I read the actual code path to see whether it is matched
against the advertised service list or only discovered post-connect, and three UUIDs moved out of the
advertised-signature arrays as a result (EyeVue `0xAA12`, MemoMind `fb349b5f`, and the Mentra GATT
note below). The machine-readable catalogue the detector consumes stays `../sentry/signatures.json`.

## Confirmed advertised signatures

### Wizpr Ring (VTouch): the first in-scope recording ring

The strongest find of the sweep, and the first ring in the catalogue that streams live audio over
BLE rather than syncing files. VTouch publishes an official Rust SDK. `wizpr-ring-core`'s
`constants.rs` defines the service `00000000-dc2e-4362-93d3-df429eb3ad10` with audio, transfer and
operation characteristics, and `wizpr-ring`'s `scanner.rs` matches a candidate on the advertised
service UUID or the local name `WIZPR RING`, both genuine advertisement fields. The README confirms
it decodes 16 kHz mono PCM mic audio off the ring. Open service, no pairing in the SDK path, so
in scope.

### Owl (OwlAIProject), and what it says about Bee

Owl is an independent open-source pendant on a XIAO ESP32-S3 Sense. Its firmware
(`clients/xiao-esp32s3-sense/firmware/src/main.cpp`) advertises service
`03d5d5c4-a86c-11ee-9d89-8f2089a49e7e` under the name `xiao_esp32s3_sense`, added to the advertisement
with `advertising->addServiceUUID`. That service UUID is identical to the one catalogued for the Bee
pendant. The UUID is a version-1 (time-based) value minted in early January 2024, contemporaneous
with Owl's first firmware commit, so Bee most plausibly reused Owl's reference firmware rather than
the other way round. I did not read Bee's (closed) source, so I state the direction as likely, not
proven. Either way, one advertised service now flags two distinct products.

### SoniCloud recorder family (CB08 / QS668 / pnote)

A white-label recorder platform worth a rule because one SoniCloud (声云) SDK and app drive recorder
cards and pens built on four different Chinese chipsets (JieLi, Bluetrum, Actions, Beken), hiding the
per-chip differences behind an adapter. The common advertised service is `0xAE20`
(`0000ae20-0000-1000-8000-00805f9b34fb`), confirmed not just as an SDK constant but by a real on-device
CB08 packet capture in the vendor protocol doc, with 16 kHz Opus audio notified on `0xAE22`. Open and
in scope.

### Mentra Live and Mentra Nex (MentraOS)

Camera-and-mic smart glasses. The official MentraOS SDK's `ConnectedDeviceMatcher.swift` matches them
by advertised name: Mentra Live on `Xy_A` (exact), `XyBLE_` (prefix) or `mentra_live`
(case-insensitive prefix); Mentra Nex / Display on `Nex1-` or `MENTRA_DISPLAY_`. The same file exposes
a shared service UUID `00004860-0000-1000-8000-00805f9b34fb` used as a CoreBluetooth scan and service
filter, included as a secondary matcher. No pairing gate in the matcher path, so in scope.

### EyeVue E09 (generic AI camera-glasses ODM)

A JieLi-based camera-glasses reference design rebranded under many names. Two independent repos cover
it: a reverse-engineering tool that scans by the advertised name substring `E09` and pulls Opus mic
audio off BLE notifications (command `0x46`, `APP_RECEIVE_VOICE_DATA`, decoded at 16 kHz), and an
alternative-app teardown that gives the service UUID `0000aa12-0000-1000-8000-00805f9b34fb`.
Verification showed that `0xAA12` is decided at probe time, after connecting, not reliably in the
advertisement, so the reliable passive matcher is the name `E09`; `0xAA12` is recorded in the source
note as the GATT service, not in the advertised arrays.

### Meizu MYVU / StarV Air

A useful case because these glasses advertise no device name and no service list. The only passive
matcher is the manufacturer-data company ID `0x0BD1`, which the Bluetooth SIG company-identifier list
confirms as "Hubei Yuan Times Technology Co., Ltd.", Meizu's glasses subsidiary, taken from a real
2026 capture in the teardown. The teardown also notes an ASCII `MYVU XXXX` string inside a field under
company `0x0BD2`, but `0x0BD2` is IDEC on the SIG list, an unrelated company, so only the embedded
text there is meaningful and the dependable matcher is company `0x0BD1`.

### MemoMind One

Camera-free triple-mic AI recorder glasses. The teardown's `isMemoMindName` matches the advertised
name containing `memomind` (units advertise `MemoMind One ...`, model H001Y). The GATT service
`fb349b5f-8000-0080-0010-002020000000` is registered only after connecting and only on some firmware,
and the device talks primarily over Classic SPP or iAP2/MFi, so the UUID stays out of the advertised
arrays and the scope is left unknown pending a sniff. The "XGIMI" maker attribution some listings
carry is not supported by the source, so the vendor is marked unverified.

### Reused stack and module bases

Cheap recorders frequently ship a sample firmware or a serial module unchanged, so the sample's own
identifiers become the fingerprint. All four below were read from primary source or a datasheet:

- **ESP-IDF Bluedroid `gatt_server` demo**: advertises 128-bit base UUIDs `000000ff` and `000000ee`
  under the name `ESP_GATTS_DEMO`. The single most copied ESP32 base after the Arduino sample.
- **ESP-IDF `ble_spp_server` demo**: advertises `0xABF0` under `ESP_SPP_SERVER`, a serial-over-BLE
  passthrough common in DIY byte-stream recorders.
- **Apache NimBLE `bleprph` sample**: advertises name `nimble-bleprph` (Mynewt default `nimble`) with
  16-bit `0x1811` only. Its custom 128-bit service is GATT-only and deliberately left out of the
  advertised arrays.
- **HM-10 / DX-BT24 / JDY-16 / JDY-08 class serial modules**: service `0xFFE0`, char `0xFFE1`, default
  names `BT24` / `HMSoft` / `JDY-*`, read from the DX-BT24 manual and the HM-10 datasheet. One rule
  catches a large family of CC2541-clone modules.

## Real devices, signature not yet public (logged for a later scan)

Each of these ships with a BLE radio (FCC exhibit, vendor doc, or app teardown) but publishes no
advertised UUID, name or company ID I could verify, so each is `confirmed:false` with empty arrays:
SwitchBot AI MindClip (BLE AAC-chunk transfer per a Japanese app teardown), Memoket Gem,
Vocci Ring (BT LE 5.4 note-taking ring), Xiaomi AI Glasses (recording via the Xiaomi Glasses app,
audio profile unconfirmed), the FFF0-family serial module (TI SimpleBLEPeripheral / Feasycom
lineage, `0xFFF0` not yet read from a datasheet), Notta Memo and Memo Pro, Sogou Smart Recorder C1
(Nordic nRF52810, BLE sync to the Sogou Recorder app), Vobot V05E, the Shenzhen E-Ran A1 ODM
platform, and the iFLYTEK SR recorder series. An APK teardown of the Notta, Sogou and SwitchBot apps,
or one live nRF Connect capture apiece, is the route to fill these rows.

## Corrections folded into existing entries

- **reSpeaker Clip**: its firmware writes the Nordic UART service into the scan response as truncated
  ASCII rather than a valid UUID, so a passive scanner cannot match a real NUS UUID on it. The
  reliable matcher is the advertised name `Clip XXXX` (from `generate_device_name()`), now added.
- **Aura (open-source Omi clone)**: the Aura-Wearable-AI firmware sets `BLE_DEVICE_NAME` to
  `AURA Glass`, so a name pattern `AURA` is added alongside the inherited Omi/OpenGlass service UUID.

## Bottom line

The live-audio-over-BLE, in-scope set grew in a telling way: a ring (Wizpr), an open-source pendant
that reveals a shared base with a shipping product (Owl and Bee), a white-label recorder platform
spanning four chipsets (SoniCloud), two families of smart glasses (Mentra, EyeVue), and the sample
firmwares and serial modules that the long tail of cheap recorders ship unchanged. The high-value
branded recorders added here (Notta, Sogou, SwitchBot, Xiaomi) keep their advertisements quiet, so
they stay detectable-in-principle but unfingerprinted until someone scans one. Nothing here changes
the ceiling stated throughout: encryption or bonding, not obscurity, is the only thing that takes a
device out of reach.

# Feature matrix: what the rig can do, and to how many devices

Generated from [`sentry/signatures.json`](sentry/signatures.json) and
[`sentry/capabilities.json`](sentry/capabilities.json) by
[`sentry/gen_feature_matrix.py`](sentry/gen_feature_matrix.py). Do not edit by hand.

Two kinds of capability. **Generic** ones (detect, occupy, intercept, MITM relay)
follow from the device's scope and audio path, so they scale across the catalogue
automatically. **Bespoke control** (buzz, mute, set clock, speaker injection, and
so on) needs characteristics reverse-engineered per device, so it is only as wide
as the protocols we have actually mapped from a primary source.

## The numbers

| Capability | Mechanism | Devices |
|---|---|---:|
| Catalogued | advertisement research | 75 |
| **Detect** (passive scan) | matched advertised signature | 42 (35 confirmed) |
| **Occupy / take over** (force off-air from its own app) | hold the connection slot on an open device | 24 |
| **Intercept live audio** (pull the stream) | subscribe to notify on open GATT | 15 |
| **Intercept stored audio** (pull recordings) | file-sync over open GATT | 3 |
| **Full MITM** (clone + relay, land a frame on the victim app) | clone identity, relay notifications | 15 |
| Detect-only (bonded / encrypted) | signature yes, GATT closed | 11 |
| Detect-only (not a BLE-audio link) | Classic audio / USB / cellular | 18 |

The MITM relay is **codec-agnostic**: it forwards opaque notification frames, so
it lands a frame on the victim app for all of the live-notify set even where we
cannot decode the codec. Browser *playback* is narrower (needs a decoder); see the
last section.

## Generic capabilities, per in-scope device

Every device below is in scope (open, unbonded GATT), so each can be occupied and,
where it streams live, intercepted and MITM'd. `live` = live BLE audio notify;
`file` = records locally and syncs files over BLE.

| Device | Audio path | Occupy | Live intercept | File intercept | MITM relay | Confirmed |
|---|---|:--:|:--:|:--:|:--:|:--:|
| Senstone | file_sync_ble | ✅ | — | ✅ | ◐ | yes |
| Sogou Smart Recorder C1 (搜狗录音笔 C1) | file_sync_ble | ✅ | — | ✅ | ◐ | · |
| reSpeaker Clip | file_sync_ble | ✅ | — | ✅ | ◐ | yes |
| Aura (open-source Omi clone) | live_ble_notify | ✅ | ✅ | — | ✅ | · |
| Brilliant Labs Monocle | live_ble_notify | ✅ | ✅ | — | ✅ | · |
| Even Realities G1 | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| EyeVue E09 (generic AI camera-glasses ODM) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Fieldy (formerly Compass AI) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Friend (BasedHardware lineage) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Mentra Live | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Omi | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| OpenGlass | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Owl (OwlAIProject) wearable client | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| SoniCloud AI recorder family (CB08 / QS668 / pnote) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| White-label ESP32 clone (Arduino sample service) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| White-label Nordic UART device | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Wizpr Ring | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| iFLYTEK AI Recorder P1 / P1 Pro (Deepting) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| ESP-IDF ble_spp_server demo (serial-over-BLE base) | serial_passthrough | ✅ | — | — | — | yes |
| FFF0-family BLE serial module (TI SimpleBLEPeripheral / Feasycom lineage) | serial_passthrough | ✅ | — | — | — | · |
| HM-10 / DX-BT24 / JDY-16 / JDY-08 class BLE serial module | serial_passthrough | ✅ | — | — | — | yes |
| Apache NimBLE bleprph sample (reused base) | unknown | ✅ | — | — | — | yes |
| ESP-IDF Bluedroid gatt_server demo (copy-paste base) | unknown | ✅ | — | — | — | yes |
| Mentra Nex (Mentra Display) | unknown | ✅ | — | — | — | yes |

## Bespoke control surface (what we have actually mapped)

Occupy/intercept/MITM are generic; the actions below need per-device characteristics
decoded from firmware, an SDK or an app. Legend: ✅ fired on hardware, ◐ characteristic
present on an unauthenticated link (not yet fired), ◑ readable events, ◐? strongly
implied, — absent, · not researched, 🔒 bonded.

| Device (link) | Occupy | Buzz | LED/flash | Mute | Power off | Mic gain | Set clock | Tag/mark | AI cmd | Speaker/TTS | Storage | OTA | Factory reset |
|---|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|:--:|
| Omi / Friend (BasedHardware) / OpenGlass (open) | ✅ | ✅ | ✅ | ◐ | ◐ | ✅ | ◐ | ◑ | — | ◐ | ◐ | ◐? | · |
| Bee (Bee / Amazon) (open) | ◐ | · | · | ◐ | · | · | · | · | · | · | · | · | · |

Sources for each row are in [`sentry/capabilities.json`](sentry/capabilities.json).
The standout is the Omi family: on a link with no pairing it exposes a settable
clock, a writable **speaker characteristic (audio injection, make the bug talk)**,
button/tag events, and stored-recording access, alongside buzz, LED, mute and power.

## Does the audio reach the browser

Two separate paths. The **served Web Bluetooth page** connects directly to a handful
of wired profiles and decodes **Opus** (Omi family and Fieldy) to playable audio;
LC3 (Friend) and AAC (Bee) frames arrive but the browser has no decoder. The **sentry
board's MITM relay** does not feed the browser at all: it lands frames on the victim
phone app, and the browser only sees the board's detection and status notifications
(now wall-clock timestamped, so the detection log is useful for working out when, and
from signal strength over time roughly where, a recording device was encountered).


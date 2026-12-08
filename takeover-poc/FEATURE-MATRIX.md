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
| Catalogued | advertisement research | 96 |
| **Detect** (passive scan) | matched advertised signature | 50 (43 confirmed) |
| **Occupy / take over** (force off-air from its own app) | hold the connection slot on an open device | 28 |
| **Intercept live audio** (pull the stream) | subscribe to notify on open GATT | 18 |
| **Intercept stored audio** (pull recordings) | file-sync over open GATT | 3 |
| **Full MITM** (clone + relay, land a frame on the victim app) | clone identity, relay notifications | 18 |
| Detect-only (bonded / encrypted) | signature yes, GATT closed | 14 |
| Detect-only (not a BLE-audio link) | Classic audio / USB / cellular | 22 |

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
| Everysight Maverick AI | ble_control_only | ✅ | — | — | — | yes |
| Senstone | file_sync_ble | ✅ | — | ✅ | ◐ | yes |
| Sogou Smart Recorder C1 (搜狗录音笔 C1) | file_sync_ble | ✅ | — | ✅ | ◐ | · |
| reSpeaker Clip | file_sync_ble | ✅ | — | ✅ | ◐ | yes |
| ADeus (adamcohenhillel/ADeus) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Aura (open-source Omi clone) | live_ble_notify | ✅ | ✅ | — | ✅ | · |
| Brilliant Labs Monocle | live_ble_notify | ✅ | ✅ | — | ✅ | · |
| ClaspNode / HarnessNode / VoiceBridge (g150446/voice-clasp-node) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Even Realities G1 | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| EyeVue E09 (generic AI camera-glasses ODM) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Fieldy (formerly Compass AI) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Friend (BasedHardware lineage) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Mentra Live | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| Omi | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| OpenGlass | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
| OpenPendant (adirsingh96/open-pendant) | live_ble_notify | ✅ | ✅ | — | ✅ | yes |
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
| Omi / Friend (BasedHardware) / OpenGlass (open) | ✅ | ✅ | ✅ | ◐ | ◐ | ✅ | ◐ | ◑ | — | — | ◐ | — | — |
| Fieldy 3 / Compass (Field Labs) (open) | ◐ | ◐ | ◐ | ◐ | ◐ | · | ◐ | — | — | — | ◐ | ◐ | — |
| Plaud (Note / NotePin / Note Pro) (🔒) | ◐ | · | · | · | · | · | ◐ | ◐ | — | — | ◐ | ◐ | ◐ |
| Even Realities G1 (🔒) | ◐ | — | — | ◐ | · | · | · | — | ◐ | — | — | · | — |
| Brilliant Labs Frame / Halo (open) | ◐ | — | ◐ | — | ◐ | — | ◐ | ◐ | ◐ | — | ◐ | ◐ | ◐ |
| Mentra / MentraOS (Nex spec) (open) | ◐ | — | — | ◐ | · | ◐ | ◐ | ◑ | ◐ | ◐ | ◐ | — | ◐ |
| SoniCloud (CB08 / QS668 / pnote) (open) | ◐ | — | — | — | — | — | ◐ | — | — | — | ◐ | ◐ | ◐ |
| EyeVue E09 (ODM family) (open) | ◐ | — | — | — | — | — | ◐ | — | ◐ | — | ◐ | ◐ | — |
| Wizpr Ring (VTouch) (open) | ◐ | — | — | — | — | — | — | ◑ | — | — | — | · | — |
| reSpeaker Clip (Seeed) (🔒) | ◐ | — | ◐ | ◐ | · | ◐ | ◐ | ◐ | — | — | ◐ | ◐ | ◐ |
| Bee (Bee / Amazon) (open) | · | · | · | ◐ | · | · | · | · | · | · | · | · | · |
| Limitless Pendant (🔒) | — | · | · | · | · | · | · | · | · | · | · | · | · |

Sources for each row are in [`sentry/capabilities.json`](sentry/capabilities.json).

### Standout findings

- Brilliant Frame / Halo: arbitrary Lua CODE EXECUTION over BLE. The TX char 7a230003-... evaluates raw Lua in an on-device REPL on a bare connection; filesystem delete, clock, camera and reset all follow. The single most dangerous surface in the set.
- AI / assistant command injection: EyeVue E09 (open link: wake word 0x97, voice command 0x06), Even Realities G1 (START_AI 0xF5, OPEN_MIC 0x0E, plus HUD text/notification injection, but bonded), and Mentra (set_mic_state).
- Speaker / TTS audio-out injection: Mentra Nex spec only (audio_rx, 0xA0 TTS stream). Most pure recorders have no speaker; Omi's speaker char is compiled out of the shipping build.
- Open storage exfiltration and destruction over an unbonded link: SoniCloud (full list/download/delete-all on char ae21) and Omi (ring info/read/advance; partly mitigated by gating storage on a bound time-sync epoch). Plaud exposes it only on legacy plain firmware; reSpeaker behind Just-Works pairing. EyeVue E09 even bridges to WiFi with a hardcoded AP password '12345678'.
- Clock / RTC tampering is near-universal and usually open: Omi (19B10031), Fieldy (0x2A2B), Plaud (cmd 4), SoniCloud (syncTime 0), EyeVue (CMD_TIME 0x59), Mentra (SyncClock), reSpeaker (AT+TIME). Several devices refuse to record until the clock is set, so an open RTC write is both a timestamp-tamper vector and a denial lever.
- OTA posture: Omi is the good case (open SMP transport, but MCUboot enforces RSA-2048 signed images). Fieldy exposes MCUmgr/SMP with no auth and signing is an open question. reSpeaker ships the default signing key and its BLE-path enforcement is unconfirmed.
- Factory reset / wipe over BLE: confirmed on Mentra (factory_reset), reSpeaker (AT+FACTORY / AT+FORMAT also wipes the SD card), and Plaud (delete-all + depair). Omi, Fieldy and EyeVue restrict full reset to a physical action.

### Firmware flashing (OTA/DFU), in depth

Pushing new firmware is the deepest write abuse: it turns a recorder into
anything. The ceiling is **image signing, not the link** — an open transport is
harmless if the bootloader rejects unsigned images, and a signed-but-default-key
device is not. Verdicts below are per the sources in
[`capabilities.json`](sentry/capabilities.json); none is a live push.

| Device (link) | Firmware-flash verdict |
|---|---|
| Omi / Friend (BasedHardware) / OpenGlass (open) | blocked — no unsigned-firmware push (signed images, or no BLE OTA path) |
| Fieldy 3 / Compass (Field Labs) (open) | achievable — unauthenticated OTA/DFU path on the link |
| Plaud (Note / NotePin / Note Pro) (bonded) | achievable — unauthenticated OTA/DFU path on the link |
| Even Realities G1 (bonded) | unknown — not researched |
| Brilliant Labs Frame / Halo (open) | achievable — unauthenticated OTA/DFU path on the link |
| Mentra / MentraOS (Nex spec) (open) | blocked — no unsigned-firmware push (signed images, or no BLE OTA path) |
| SoniCloud (CB08 / QS668 / pnote) (open) | achievable — unauthenticated OTA/DFU path on the link |
| EyeVue E09 (ODM family) (open) | achievable — unauthenticated OTA/DFU path on the link |
| Wizpr Ring (VTouch) (open) | unknown — not researched |
| reSpeaker Clip (Seeed) (bonded) | achievable — unauthenticated OTA/DFU path on the link |
| Bee (Bee / Amazon) (open) | unknown — not researched |
| Limitless Pendant (bonded) | unknown — not researched |

The pattern: the one device that did OTA right (Omi: open SMP, RSA-2048 signed)
is safe from a firmware push; the open-SMP-no-auth devices (Fieldy) and the
ship-the-default-key devices (reSpeaker) are not, and arbitrary-code devices
(Brilliant Lua) do not even need an OTA path. Encryption-or-signing, again, is
the only thing that holds.

## Does the audio reach the browser

Two separate paths. The **served Web Bluetooth page** connects directly to a handful
of wired profiles and decodes **Opus** (Omi family and Fieldy) to playable audio;
LC3 (Friend) and AAC (Bee) frames arrive but the browser has no decoder. The **sentry
board's MITM relay** does not feed the browser at all: it lands frames on the victim
phone app, and the browser only sees the board's detection and status notifications
(now wall-clock timestamped, so the detection log is useful for working out when, and
from signal strength over time roughly where, a recording device was encountered).


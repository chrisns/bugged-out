# Cross-device BLE evidence, part 5: detection-signature catalogue

A readable catalogue of BLE advertisement signatures for AI and recording wearables, built for a
defensive "am I being bugged" passive scanner (the `sentry` detector in this repository). Parts 1 to
3 asked the security question (is each device's GATT open or bonded). This file asks the detection
question: what can a passive BLE scanner match in the advertisement packet before any connection, so
it can flag a nearby recording device at all.

The machine-readable version the detector consumes is `../sentry/signatures.json`. This document is
the human-facing companion: a summary table, then per-device notes only where there is something
non-obvious.

Compiled 2026-12-08. As before, I could not test any device physically. Every signature here comes
from public sources (open firmware, companion-app decompiles, official SDK and vendor docs, FCC
exhibits, and community nRF Connect/bleak and Gadgetbridge write-ups). I did not invent a single
UUID. Where a device publishes no matchable identifier I say so and list it as "signature unknown,
needs a scan", because a device I cannot yet fingerprint is still worth recording as a gap.

## The four fields a passive scanner can match

A BLE advertisement (plus its scan response) can carry, and a scanner can match on, only:

1. **Advertised 128-bit service UUID(s)**: the strongest discriminator when a device uses a custom
   service.
2. **Advertised 16-bit service UUID(s)**: a SIG-assigned or member short UUID, e.g. `0x1910`
   (Plaud), `0xFD5F` (Meta).
3. **Advertised local name or name prefix/pattern**: e.g. `Omi`, `compass-XXXXX`, `G1_45_L_...`.
4. **Manufacturer-data company ID**: the first two bytes of a manufacturer-specific data record,
   e.g. `0x058E` (Meta Platforms Technologies).

Two cautions carried into every row. First, a UUID present in the GATT table after connecting is not
the same as a UUID in the advertisement; only the latter is passively matchable, and I flag where the
split is unverified. Second, chip-vendor company IDs (`0x0059` Nordic, `0x02E5` Espressif) identify
the silicon, not the product, so they are noted but never used as a sole matcher.

## Scope verdicts (carried from parts 1 to 4)

- **in_scope**: open, unbonded BLE GATT, man-in-the-middle-able under the takeover model.
- **out_bonded**: the link is bonded, or the audio payload is application-layer encrypted end to end.
  The scanner can still detect the advertisement; it just cannot read or inject the audio.
- **out_not_ble**: the audio does not travel over a phone-facing BLE link at all (Bluetooth Classic
  A2DP/HFP, a proprietary 2.4 GHz link, USB, Wi-Fi/cloud, or cellular).
- **unknown**: insufficient public evidence; needs a live scan.

## Summary table

| Device | Vendor | Category | Audio path | Signature (UUID / name / mfg ID) | Confirmed? | Scope | Source |
|---|---|---|---|---|---|---|---|
| Omi | BasedHardware | pendant | live BLE notify | 128: `19b10000-e8f2-537e-4f6c-d104768a1214`; name `Omi` | Yes | in_scope | docs.omi.me/doc/developer/Protocol |
| Friend (BasedHardware) | BasedHardware | pendant | live BLE notify | 128: `19b10000-...`; name `Friend` | Yes | in_scope | evidence part 1 |
| OpenGlass | BasedHardware | glasses | live BLE notify | 128: `19b10000-...`; name `OpenGlass` | Yes | in_scope | github.com/BasedHardware/openglass |
| Aura (Omi clone) | open-source | pendant | live BLE notify | 128: `19b10000-...`; name unknown | No | in_scope | evidence part 1 |
| Fieldy / Compass | Field Labs | clip | live BLE notify | 128: `82a48422-3ca9-4156-ae67-4170f58666e0` + ESP32 sample `4fafc201-...`; name `compass-` | Yes | in_scope | evidence part 3 (APK) |
| Bee | Bee / Amazon | pendant | live BLE notify | 16: `0xD5C4`; 128: `03d5d5c4-a86c-11ee-9d89-8f2089a49e7e` | Yes | unknown | evidence part 4 |
| iFLYTEK P1 / Deepting | iFLYTEK | clip | live BLE notify | 128: `001120a0-2233-4455-6677-889912345678` | Yes | in_scope | evidence part 3 (APK) |
| Senstone | Senstone | pendant | file-sync notify | 128: `f000afc1-0451-4000-b000-000000000000` (TI) | Yes | in_scope | evidence part 3 (APK) |
| Friend (friend.com) | Avi Schiffmann | pendant | live BLE notify | 128: `1a3fd0e7-b1f3-ac9e-2e49-b647b2c4f8da` | Yes | unknown | evidence part 4 |
| Limitless Pendant | Limitless | pendant | file-sync BLE | 128: `632de001-604c-446b-a80f-7963e950f3fb` | Yes | out_bonded | evidence part 4 |
| reSpeaker Clip | Seeed Studio | clip | file-sync BLE | 128: NUS `6e400001-b5a3-f393-e0a9-e50e24dcca9e` | Yes | in_scope | wiki.seeedstudio.com |
| Brilliant Monocle | Brilliant Labs | glasses | live BLE notify | 128: NUS `6e400001-...` | No | in_scope | brilliant-monocle-driver |
| Plaud NotePin | Plaud | pin | file-sync BLE | 16: `0x1910`; mfg-data model code 880 | Yes | out_bonded | github.com/roopen219/plaude-archiver |
| Plaud NotePin S | Plaud | pin | file-sync BLE | 16: `0x1910`; model code 882 | Yes | out_bonded | github.com/Shawn-TKD/plaud-direct-pc-research |
| Plaud Note | Plaud | recorder | file-sync BLE | 16: `0x1910`; model code 888 | Yes | out_bonded | github.com/mar-maradnus/openplaudit |
| Plaud Note Pro | Plaud | recorder | file-sync BLE | 16: `0x1910`; model word `0x0371` (881); mfg ID `0x005D` | Yes | out_bonded | plaude-archiver (real HW) |
| Plaud One | Plaud | recorder | file-sync BLE | 16: `0x1910`; model code 860 | Yes | out_bonded | plaude-archiver |
| Meta Ray-Ban Gen 1 | Meta / Luxottica | glasses | BT Classic audio | 16: `0xFD5F`; mfg `0x01AB`/`0x058E`/`0x0D53`; name `(?i)ray-?ban` | No | out_not_ble | github.com/NullPxl/banrays |
| Ray-Ban Meta Gen 2 | Meta / Luxottica | glasses | BT Classic audio | same Meta ID family | No | out_not_ble | github.com/NullPxl/banrays |
| Ray-Ban Display + Neural Band | Meta / Luxottica | glasses | BT Classic audio | mfg `0x01AB`/`0x058E`; adv sig unknown | No | out_bonded | about.fb.com (2025) |
| Oakley Meta | Meta / Luxottica | glasses | BT Classic audio | inferred Meta ID family | No | out_not_ble | yj_nearbyglasses |
| Brilliant Frame | Brilliant Labs | glasses | live BLE notify | 128: `7a230001-5475-a6a4-654c-8431f6ad49c4`; name `Frame XX` | Yes | out_bonded | docs.brilliant.xyz |
| Brilliant Halo | Brilliant Labs | glasses | live BLE notify | 128: `7a230001-...` + OTA `8d53dc1d-...`; name `Halo XX` | Yes | out_bonded | docs.brilliant.xyz |
| Even Realities G1 | Even Realities | glasses | live BLE notify | 128: NUS `6e400001-...`; name `^G1_\d+_(L\|R)_` | Yes | in_scope | EvenDemoApp, Gadgetbridge |
| Even Realities G2 | Even Realities | glasses | live BLE notify | unknown | No | unknown | support.evenrealities.com |
| Solos AirGo 3 / Vision | Solos | glasses | BT Classic audio | name `Solos AirGo XXXX` | Yes | out_not_ble | FCC 2AVSDTPM-S002 |
| RayNeo X2 / V3 | RayNeo (TCL) | glasses | BT Classic + CXR | unknown | No | out_not_ble | rayneo.com |
| Rokid Glasses | Rokid | glasses | BT Classic + CXR | adv names garbled | No | out_not_ble | developer.aliyun.com |
| Xreal Air / One | Xreal | glasses | USB-C DP/UAC | none (not BLE) | Yes | out_not_ble | tutorials.xreal.com |
| Vuzix Z100 | Vuzix | glasses | BLE control only | no microphone | Yes | out_not_ble | vuzix.com |
| Captify Glass | Captify | glasses | unknown | unknown | No | unknown | App Store id6748929504 |
| Anker Soundcore Work (D3200) | Anker | recorder | BT Classic + Wi-Fi | name `soundcore Work` (inferred); BLE config only | No | out_not_ble | FCC 2AOKB-D3200 |
| BOYA BOYALINK | BOYA | recorder | proprietary 2.4 GHz | BLE control only; name `BOYAMIC` on sibling | No | out_not_ble | appgoblin.info/apps/com.boya.eco |
| Looki L1 | Looki | pendant | Wi-Fi / cloud | adv name may be `L1`; BLE for pairing | No | out_not_ble | support.looki.ai |
| Legend One (Legend Memory) | Legend | pendant | unknown | none found (no FCC, no app) | No | unknown | voiceaispace.com |
| Vibe Dot (= Dot = Vibe) | Vibe | clip | file-sync BLE | FCC `2BB4N-DT01A`; adv sig unknown | No | unknown | vibe.us/products/vibe-dot |
| BOYA Notra / Notra Nano | BOYA | pendant | file-sync BLE + HFP | adv sig unknown | No | unknown | store.boyamic.com/products/notra |
| Pebble Index 01 | Pebble | ring | file-sync BLE | unknown | No | unknown | techlicious.com |
| Memo Ring | Memo | ring | file-sync BLE | unknown | No | unknown | App Store id6757248654 |
| Sandbar Stream Ring | Sandbar | ring | file-sync BLE | unknown | No | unknown | evidence part 2 |
| Mobvoi TicNote | Mobvoi | recorder | file-sync BLE | card adv unknown; `TicNote Watch XXXX` on watch | No | out_bonded | manuals.plus (NE-79) |
| Taya Necklace | Taya | pendant | file-sync BLE | unknown | No | unknown | evidence part 2 |
| iFLYBUDS Pro2/Pro3 | iFLYTEK | recorder | BT Classic audio | none (not BLE audio) | Yes | out_not_ble | manuals.plus |
| Timekettle W4 / W4 Pro | Timekettle | recorder | BT Classic audio | name `Timekettle W4` / `YYK-Q16` (Classic) | Yes | out_not_ble | manuals.plus |
| HiDock P1 | HiDock | recorder | USB sync | none (USB, not BLE) | Yes | out_not_ble | github.com/andre-wiedemann/hidock-local |
| HiDock H1 / H1E | HiDock | recorder | BT Classic + USB | name `HiDock H1` (Classic) | Yes | out_not_ble | hidock.com, FCC 2AXGWH10E |
| viaim RecDot | viaim | recorder | BT Classic audio | unknown | No | unknown | disambiguation only |
| Humane Ai Pin | Humane / HP | pin | standalone cellular | none (no phone BLE audio) | Yes | out_not_ble | evidence part 2 |
| Rabbit R1 | Rabbit | recorder | standalone Wi-Fi/cell | none (no phone BLE audio) | Yes | out_not_ble | evidence part 2 |
| Kids / GPS SOS watches | various | toy | cellular listen-in | none (audio over LTE) | Yes | out_not_ble | safewise.com |
| White-label ESP32 clone | AliExpress/Temu | pendant | live BLE notify | 128: `4fafc201-1fb5-459e-8fcc-c5c9c331914b`; name `ESP32*` | Yes | in_scope | Espressif/Arduino sample |
| White-label Nordic UART device | generic (nRF) | pendant | live BLE notify | 128: NUS `6e400001-...`; name `Nordic_UART` | Yes | in_scope | Nordic nRF Connect SDK |
| Wizpr Ring | VTouch | ring | live BLE notify | 128: `00000000-dc2e-4362-93d3-df429eb3ad10`; name `WIZPR RING` | Yes | in_scope | github.com/vtouchio/wizpr-ring-sdk |
| Mentra Live | Mentra | glasses | live BLE notify | 128: `00004860-...`; names `Xy_A`/`XyBLE_`/`mentra_live` | Yes | in_scope | Mentra-Community/MentraOS |
| Mentra Nex (Display) | Mentra | glasses | unknown | 128: `00004860-...`; names `Nex1-`/`MENTRA_DISPLAY_` | Yes | in_scope | Mentra-Community/MentraOS |
| EyeVue E09 (ODM) | EyeVue / JieLi ODM | glasses | live BLE notify | name `E09`/`eyevue` (service `0xAA12` is GATT-only) | Yes | in_scope | e09-reverse; Alternative-HeyCyan |
| Meizu MYVU / StarV Air | Meizu (Hubei Yuan Times) | glasses | unknown | mfg `0x0BD1` (ASCII `MYVU` sits in a `0x0BD2`=IDEC field) | Yes | unknown | Alternative-HeyCyan + SIG list |
| MemoMind One | MemoMind (mfr unverified) | glasses | BT Classic | name `memomind` (service `fb349b5f-...` is GATT-only) | Yes | unknown | Alternative-HeyCyan |
| Owl (OwlAIProject) | OwlAIProject (OSS) | pendant | live BLE notify | 128: `03d5d5c4-a86c-11ee-...` (= Bee); name `xiao_esp32s3_sense` | Yes | in_scope | github.com/OwlAIProject/Owl |
| SoniCloud recorder family (CB08/QS668/pnote) | SoniCloud 声云 | recorder | live BLE notify | 16: `0xAE20`; 128: `0000ae20-...`; names `qs668`/`cb08` | Yes | in_scope | SonicloudTech/sonicloud_opensdk |
| ESP-IDF gatt_server demo | Espressif sample | module | — | 128: `000000ff`/`000000ee`; name `ESP_GATTS_DEMO` | Yes | in_scope | espressif/esp-idf |
| ESP-IDF ble_spp_server demo | Espressif sample | module | serial passthrough | 16: `0xABF0`; name `ESP_SPP_SERVER` | Yes | in_scope | espressif/esp-idf |
| NimBLE bleprph sample | Apache Mynewt / ESP-IDF | module | — | 16: `0x1811`; names `nimble-bleprph`/`nimble` | Yes | in_scope | espressif/esp-idf |
| HM-10 / DX-BT24 / JDY class | DX Smart / CC2541 clones | module | serial passthrough | 16: `0xFFE0`; names `BT24`/`HMSoft`/`JDY-` | Yes | in_scope | DX-BT24 manual, HM-10 datasheet |
| SwitchBot AI MindClip | SwitchBot | clip | file-sync BLE | unknown (BLE AAC chunk transfer) | No | unknown | switch-bot.com; jetstream.blog |
| Memoket Gem | Memoket | pendant | file-sync BLE | unknown | No | unknown | ifa-berlin; producthunt |
| Vocci Ring | Vocci | ring | file-sync BLE | unknown | No | unknown | engadget |
| Xiaomi AI Glasses | Xiaomi | glasses | BT Classic | unknown | No | out_bonded | mi.com support |
| FFF0-family serial module | TI / Feasycom lineage | module | serial passthrough | 16: `0xFFF0` (unconfirmed) | No | in_scope | search-level only |
| Notta Memo | Notta | card | file-sync BLE | unknown | No | unknown | fccid.io/2BOOZ-NOTTA |
| Notta Memo Pro | Notta | card | Wi-Fi / cloud | unknown | No | unknown | fccid.io/2BOOZNMP01A |
| Sogou Smart Recorder C1 | Sogou / Tencent | recorder | file-sync BLE | unknown (nRF52810) | No | in_scope | Nordic Semiconductor news |
| Vobot V05E | Vobot | card | unknown | unknown | No | unknown | sync-sign.com |
| Shenzhen E-Ran A1 | E-Ran (ODM) | recorder | unknown | unknown | No | unknown | fccid.io/2A8NVA1 |
| iFLYTEK SR series (SR702/SR502/SR302 Pro) | iFLYTEK | recorder | USB sync | unknown | No | unknown | iFLYTEK manuals |

## Per-device notes (only where non-obvious)

### Plaud family: one advertisement, model code in the manufacturer data

The whole Plaud line advertises the same service UUID `00001910-0000-1000-8000-00805f9b34fb`
(`0x1910`) plus an open manufacturer-data record. A real-hardware teardown of a Note Pro (firmware
1.0.0) and a decompile of the v4.0.2 Android app give the record layout: bytes 1 to 2 are a model
word, bytes 9 to 16 are the ASCII serial, bytes 18 to 19 are a protocol version, and a `bindInfo`
flag says whether the device is already bound to an account. The first three serial digits are the
model: 880 NotePin, 882 NotePin S, 888 Note, 881 Note Pro, 860 Plaud One. So a scanner keys on
`0x1910` first, then reads the model code and bound/unbound flag straight from the advertisement, with
no connection needed. The company ID in the record was `0x005D` on the real Note Pro; the Note is
reported as `0x0059` (Nordic), which is a chip-vendor ID and not a reliable sole matcher. No local
name prefix is confirmed for any Plaud, so do not match on name. The link itself is open (no manual
pairing), but the recording bytes are application-layer end-to-end encrypted (RSA or ECDH wrap, then
ChaCha20-Poly1305 or AES-GCM), so these are detect-only: `out_bonded`, not man-in-the-middle-able for
audio.

### Meta glasses: real IDs, intermittent advertising, Classic audio

The Bluetooth SIG registry confirms the company IDs `0x01AB` (Meta Platforms), `0x058E` (Meta
Platforms Technologies) and `0x0D53` (Luxottica), and that `0xFD5F` is a Meta member service UUID.
Community sniffers (banrays, yj_nearbyglasses) observe these in glasses advertisements, so they are a
strong cited inference rather than a vendor-published fact, hence `confirmed: false`. Two practical
limits: the audio runs over Bluetooth Classic A2DP/HFP, not BLE (Meta's own wearables developer docs),
so the audio link is `out_not_ble`; and the glasses advertise mainly during pairing and power-on, use
resolvable random addresses, and go quiet once connected, so detection is opportunistic. The loose
name pattern `(?i)ray-?ban` is often absent from the packet. "Meta Muse" is not a device: Muse is
Meta's on-glasses AI agent, so there is nothing to catalogue there.

### Brilliant Frame and Halo: a correction to part 1

Part 1 guessed Frame was "likely in scope" on the open-platform assumption. The SDK docs correct
this: Frame and the 2025 Halo use a custom Lua service `7a230001-5475-a6a4-654c-8431f6ad49c4` and are
BLE-bonded ("must pair before any communication"), so they are `out_bonded`, detect-only. They do
advertise clean names (`Frame XX`, `Frame Update` in bootloader, `Halo XX`), which are good passive
matchers. Halo adds an OTA/SMP service `8d53dc1d-1db7-4cd3-868b-8a527460aa84`.

### Even Realities G1: the strongest new in-scope glasses case

G1 advertises as two separate BLE peripherals (one per arm), named `G1_<channel>_<L|R>_<id>`, so the
regex `^G1_\d+_(L|R)_` is a reliable matcher. The GATT is the open Nordic UART Service with no
bonding, and the right-arm microphone streams LC3 audio over a notify characteristic. This is
confirmed by independent open-source clients (Even's own demo app, Gadgetbridge's driver, a community
MCP bridge), so it is `in_scope`. Whether the 128-bit NUS UUID is in the advertisement or only in the
GATT is unverified, so the name is the dependable signature. G2 probably mirrors this but is
unconfirmed.

### HiDock is not a BLE target, and the two "P1"s are different devices

HiDock P1 is a standalone recorder that syncs over USB (WebUSB/libusb), confirmed by several
independent sync tools, so a passive BLE scanner has nothing to match. HiDock H1/H1E are desktop
docks whose Bluetooth is a Classic speakerphone profile (pairing name `HiDock H1` shows in the phone's
Bluetooth settings, which is a BR/EDR name, not a BLE advertisement); recordings offload over USB. Do
not conflate the HiDock P1 with the iFLYTEK/Deepting "P1" (`001120a0-...`), which is a different
vendor and genuinely in scope.

### "Dot" and "Vibe" resolve to one product

The named targets "Dot" and "Vibe" are the same device, the Vibe Dot clip recorder (vibe.us, FCC ID
`2BB4N-DT01A`). It records to 64 GB local storage and file-syncs to the Vibe AI app over Bluetooth,
then uploads to the cloud. No advertised UUID or name is public, so it is `unknown`; if the sync turns
out to be an unbonded BLE link it would be `in_scope`, but that needs a scan. A separate viaim RecDot
also goes by "Dot" and is listed for disambiguation only.

### The white-label long tail: match the reused bases

The cheap AliExpress/Temu/Alibaba tier mostly reflashes open-source firmware onto ESP32 or Nordic
boards and reuses one of three bases: the Omi service `19b10000-...`, the Espressif/Arduino sample
service `4fafc201-...` (characteristic `beb5483e-36e1-4688-b7f5-ea07361b26a8`), or the Nordic UART
Service `6e400001-...` (default name `Nordic_UART`). None of these sample designs bonds, so they are
`in_scope`. Matching the three bases plus the names `Omi`, `Friend`, `ESP32*` and `Nordic_UART`
covers the long tail generically without a per-SKU signature. Individual clone product names could not
be pinned down and are not needed.

### Devices that look like bugs but are not BLE-audio

Several headline devices carry a microphone but do not stream it to a phone over BLE, so they are
`out_not_ble` and the scanner can only note their presence, not intercept audio: Anker Soundcore Work
(Bluetooth Classic dictation plus Wi-Fi cloud, BLE for config), BOYA BOYALINK (proprietary 2.4 GHz
audio, BLE control only), Looki L1 (Wi-Fi/cloud upload), iFLYBUDS and Timekettle earbuds (Classic BT
audio), Xreal (USB-C DisplayPort), Humane Ai Pin and Rabbit R1 (standalone cellular/Wi-Fi), and
kids/GPS SOS watches (listen-in over cellular). Vuzix Z100 is display-only with no microphone at all.

## Bottom line

- 75 devices and families catalogued (a December 2026 sweep added 23: see
  [part 6](cross-device-ble-evidence-6-new-entrants.md) for the per-device evidence). 35 have a
  confirmed, passively matchable advertised signature a scanner can act on today; the rest are either
  confirmed as out of BLE scope, or genuinely unknown and flagged "needs a scan".
- Strongest new matchers: the Plaud family (`0x1910` plus a model code read straight from the
  manufacturer data: 880/882/888/881/860), Even Realities G1 (`^G1_\d+_(L|R)_` over open NUS, in
  scope), Brilliant Frame and Halo (`7a230001-...`, names `Frame XX`/`Halo XX`, bonded), and the Meta
  glasses ecosystem IDs (`0x058E`/`0x01AB`/`0x0D53`, service `0xFD5F`, audio over Classic not BLE).
- Expected gaps, all logged as "needs a scan": Vibe Dot, BOYA Notra, Legend One, Looki L1, Soundcore
  Work, the rings (Sandbar, Pebble Index, Memo), Mobvoi TicNote, Taya, Even G2, Captify, and the Meta
  Display/Neural Band. Each needs one live nRF Connect or bleak capture to populate its row.
- The in-scope, man-in-the-middle-able set stays the open-firmware family (Omi, OpenGlass, Fieldy,
  iFLYTEK P1, Even G1, Senstone, reSpeaker, and the white-label clones on the three reused bases); the
  bonded or end-to-end-encrypted set (Plaud, Limitless, Brilliant Frame/Halo) is detectable but not
  interceptable; and a large "looks like a bug, is not a BLE-audio link" set rounds out the field.

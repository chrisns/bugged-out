# Cross-device BLE GATT evidence (part 2): more AI wearables and voice-recorder pendants

This file extends `cross-device-ble-evidence.md`. That first file assessed Omi/Friend, Fieldy,
Limitless, Plaud, Bee, Brilliant Labs Frame and Aura. This second file assesses a different set of
devices and projects, and does not re-open any of those. Read the first file first: it holds the full
statement of the vulnerability class and the caveats on what "encrypted in transit" does and does not
prove. I did not change it.

Compiled 2026-12-08. As before, I could not test any device physically, so every verdict rests on
public sources (open firmware, official SDKs and docs, vendor pages, reverse-engineering and
community write-ups). Where the evidence is thin I say so, and I mark unknowns as unknown.

## Threat model (one-line recap)

An attacker with a cheap nRF52840 board seizes the target's free BLE connection slot, discovers and
mirrors its full GATT, clones the device name and MAC, impersonates it so the owner's phone connects
to the attacker, then relays and injects notifications, reads and writes. This works only if the GATT
is unencrypted and does not require LE Secure Connections pairing or bonding. That single distinction
decides each verdict.

A refinement this file leans on. "Out of scope" splits into two very different reasons:

- **Out of scope because the link was secured** (bonded or app-layer end-to-end encrypted). This is
  the interesting case: the device is in the category but chose the fix. Plaud and Limitless in file 1
  are these.
- **Out of scope because the device is not in the architecture at all.** Some headline "AI wearables"
  are standalone units with their own cellular or Wi-Fi radio and do not stream microphone audio to a
  companion phone over BLE. There is simply no phone-to-pendant BLE audio link to man-in-the-middle.
  Humane and Rabbit below are these. They do not strengthen the "the fix exists" argument; they are
  just a different product shape, and I keep them separate so the systemic claim is not padded with
  irrelevant wins.

## Summary table

| Device | GATT encrypted? | Bonding required? | Verdict | Confidence | Key source |
|---|---|---|---|---|---|
| OpenGlass (BasedHardware) | No | No | In scope | High | Firmware source (`firmware.ino`, plain `PROPERTY_READ\|NOTIFY`, no security setup) |
| reSpeaker Clip (Seeed Studio) | No (not documented) | No (not documented) | In scope (file-sync, not live stream) | Medium | Official Seeed firmware/protocol wiki |
| Brilliant Labs Monocle | Likely no | Likely no | Likely in scope | Low-Medium | Community BLE driver + open firmware (Nordic UART pattern) |
| Humane Ai Pin | n/a (no phone BLE audio link) | n/a | Out of scope (different architecture) | High | Vendor and press: standalone eSIM/cellular, BLE for headset only |
| Rabbit R1 | n/a (no phone BLE audio link) | n/a | Out of scope (different architecture) | High | Vendor and teardown: standalone, Wi-Fi/cellular, BT for headphones |
| Sandbar Stream Ring | Unknown | Unknown | Unknown / insufficient evidence | Low | Press only; tap-to-record ring, on-device storage, iOS app |
| Senstone | Unknown | Unknown | Unknown / insufficient evidence | Low | Reviews only; "pairs like any Bluetooth device" |
| iFLYTEK AI Recorder P1 / P1 Pro | Unknown | Unknown | Unknown (file-sync, likely not live stream) | Low-Medium | Vendor specs: Wi-Fi primary + BLE 5.3, syncs files to app |
| Taya Necklace | Unknown | Unknown | Unknown / insufficient evidence | Low | Press/pre-order only; tap-to-record, wearer-voice-only |

"In scope" means unencrypted GATT, man-in-the-middle-able under the model above. Confidence reflects
the strength and primacy of the sources, not the severity.

---

## 1. OpenGlass (BasedHardware) [firmware-confirmed, in scope]

**What it is.** An open-source camera-and-microphone glasses project from BasedHardware (the Omi
makers), built on an ESP32-S3 (Seeed XIAO ESP32-S3 Sense class). The repository README states the
project "moved" into the Omi repository and the standalone repo "isn't supported anymore", but the
firmware is still public and is the same design family as Omi.

**BLE GATT details (firmware-confirmed).** From `firmware/firmware.ino`:
- Service `19B10000-E8F2-537E-4F6C-D104768A1214` (the same base UUID as Omi).
- Audio data `19B10001-...`: `BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY`.
- Audio codec `19B10002-...`: `BLECharacteristic::PROPERTY_READ`, reports codec id `1` (PCM).
- Photo data `19B10005-...`: `PROPERTY_READ | PROPERTY_NOTIFY` (this build also streams camera images).
- Photo control `19B10006-...`: `PROPERTY_WRITE`.
- Codec is PCM; the define `CODEC_PCM` is active and the PCM branch sets `SAMPLE_RATE 16000` (a stale
  comment says 8 kHz).

**Pairing / bonding / encryption (decisive).** None. The characteristics use only plain READ, WRITE
and NOTIFY properties. There is no encryption or authentication property, no access-permission call,
and no BLE security configuration anywhere. `BLEDevice::init("OpenGlass")` is called with no security
setup, and the connection callbacks only set a connected flag and restart advertising on disconnect.
The only descriptors are standard CCCDs (`BLE2902`). Any GATT client can connect by the advertised
name "OpenGlass", subscribe to audio and photo notifications, and write the photo-control
characteristic, with no key.

**Verdict: in scope (unencrypted GATT, no bonding, man-in-the-middle-able).** Confidence: high. This
is a second firmware-grounded anchor alongside Omi, and it adds a camera characteristic to the same
unbonded service, so a relay could read and inject image data too.

Sources (primary):
- Firmware: https://github.com/BasedHardware/openglass (`firmware/firmware.ino`)
- Raw firmware read for this assessment: https://raw.githubusercontent.com/BasedHardware/openglass/main/firmware/firmware.ino
- Upstream note that it merged into Omi: https://github.com/BasedHardware/omi

---

## 2. reSpeaker Clip (Seeed Studio) [open firmware, in scope with a nuance]

**What it is.** A clip-on audio-capture devkit from Seeed Studio built on a Nordic nRF5340 (dual
core), running Zephyr RTOS with fully open, documented firmware. It is marketed as an AI-recorder
building block and is in the same social orbit as Omi (same hobbyist community, XIAO/Nordic parts).

**BLE GATT details (official wiki).** A custom service using the Nordic UART base UUID
`6E40xxxx-B5A3-F393-E0A9-E50E24DCCA9E`:
- Service suffix `0001`.
- Command Receive `0002`: host writes AT commands.
- Response Send `0003`: device sends JSON responses via notifications.
- File Data `0004`: device sends binary file-transfer frames via notifications.
- Audio Visualisation `0005`: device sends recording energy levels via notifications.

Important nuance: the documented GATT does not carry a live raw-audio notify stream the way Omi and
OpenGlass do. Audio is recorded locally and moved as whole files over the File Data characteristic.
The wiki even notes there is no per-frame CRC "because the link layer guarantees delivery", only a
whole-file CRC32.

**Pairing / bonding / encryption (decisive).** The firmware development guide documents no pairing,
bonding or encryption for the BLE link, and states no authentication requirement to connect to the
GATT service. Two near-misses that are not link security: a `PAIR` entry exists in the AT command
table (the page does not explain it, and an AT-level command is not LE Secure Connections pairing),
and BLE OTA uses MCUboot RSA signature verification (image integrity, not link-layer encryption). The
absence of any documented link security, in otherwise thorough official protocol docs, is strong
circumstantial evidence the GATT is open, though I did not read the Zephyr source for the SMP
permission flags (the decisive line) and so I stop short of "confirmed".

**Verdict: in scope, with a nuance.** An unencrypted GATT like this is man-in-the-middle-able: a relay
could intercept and inject AT commands, JSON and the transferred recording files. But because audio is
file-synced rather than live-streamed, the specific "relay live audio notifications" variant of the
model is weaker here than on Omi. Confidence: medium (official docs show no link security; source-level
permission flags not personally verified).

Sources:
- https://wiki.seeedstudio.com/respeaker_clip_firmware_development_guide/ (UUIDs, AT/file/audio-energy protocol, PAIR command, MCUboot OTA)
- https://wiki.seeedstudio.com/respeaker_clip/ (hardware: nRF5340, BLE)
- https://wiki.seeedstudio.com/respeaker_clip_firmware_quick_start/

---

## 3. Brilliant Labs Monocle [likely in scope, not confirmed]

**What it is.** A small clip-on AR module (camera, display, microphone) from Brilliant Labs, the same
vendor as Frame (Frame is in file 1). It runs open MicroPython firmware on a Nordic nRF52 with the
S132 SoftDevice.

**BLE GATT details.** The community `brilliant-monocle-driver` states it "attaches to a Monocle via
the UART characteristics exposed over BLE in Monocle's default firmware", i.e. the Nordic UART Service
pattern (a RX/TX characteristic pair, notify plus write). I did not extract the exact UUIDs from a
primary source for this assessment.

**Pairing / bonding / encryption (decisive).** Not confirmed either way. The community driver and the
MicroPython REPL-over-BLE usage both connect and use the UART characteristics directly, with no
pairing or bonding step described, which is the usual open-GATT pattern for this kind of dev module.
But I did not read the firmware's characteristic permission flags, and the S132 SoftDevice supports
SMP if the firmware chose to enable it. So this is inference from how clients connect, not proof.

**Verdict: likely in scope, not confirmed.** Confidence: low-medium. An open UART-over-BLE dev module
with a mic and camera, connected to directly by community tooling, fits the unbonded-GATT pattern, but
this needs the firmware permission flags (or a live scan) to settle. Treat as a lead, not a proven case.

Sources:
- https://pypi.org/project/brilliant-monocle-driver/ (connects via UART characteristics of default firmware)
- https://github.com/brilliantlabsAR/monocle-micropython (open firmware, S132 SoftDevice)
- https://docs.brilliant.xyz (vendor docs)

---

## 4. Humane Ai Pin [out of scope: different architecture]

**What it is.** A standalone clip-on AI device (now discontinued; HP acquired Humane's assets in 2025).

**Why it is out of this threat model.** It is not a companion-phone BLE-audio wearable. Humane stated
the Ai Pin is a standalone device that does not need to be paired with a smartphone. It carried its
own eSIM and ran on Humane's own cellular MVNO, with Wi-Fi, Bluetooth and GPS. Bluetooth was used only
as an accessory audio option (connecting a Bluetooth headset for private responses), not to stream the
Pin's microphone to a phone. There is no phone-to-pendant BLE audio link for the relay to sit in.

**Verdict: out of scope (architecture, not bonding).** Confidence: high. It does not demonstrate the
secure design; it is simply a different product shape. I include it so the device is not mistakenly
counted as either an in-scope pendant or a secure-link win.

Sources:
- https://www.lowpass.cc/p/humane-ai-pin-cellular-mvno-sam-altman (standalone, own MVNO, eSIM)
- https://techcrunch.com/2023/11/09/humanes-ai-pin/ (standalone device, Bluetooth for headset audio)

---

## 5. Rabbit R1 [out of scope: different architecture]

**What it is.** A $199 handheld AI companion device (CES 2024), not a worn pendant.

**Why it is out of this threat model.** It is a self-contained unit. Rabbit describes it as running
Rabbit OS as a standalone device; it connects over Wi-Fi or its own cellular SIM, and iFixit's
teardown lists Bluetooth 5.0 used for pairing Bluetooth headphones. It does not stream a worn
microphone to a companion phone over BLE; there is no such link to man-in-the-middle. (It has had other
privacy failings, such as logging device-pairing data with no delete, but that is not this BLE issue.)

**Verdict: out of scope (architecture, not bonding).** Confidence: high. A handheld with its own radios
is not in the always-listening-pendant-over-BLE category, so it neither extends nor contradicts the
systemic claim.

Sources:
- https://www.dezeen.com/2024/01/16/rabbit-r1-reimagines-digital-experience-ai-powered-device/ (standalone)
- https://www.ifixit.com/Device/Rabbit_R1 (BT 5.0, dual-mic, cellular)

---

## 6. Sandbar Stream Ring [unknown / insufficient evidence]

**What it is.** A finger-worn smart ring voice recorder from Sandbar (founded by ex-Meta staff),
pre-ordered in late 2025 with shipments expected summer 2026. You tap a touch panel to start a
recording; the mics stay off unless touched. Recordings are stored on the ring and synced later to an
iOS-only companion app.

**BLE GATT details.** None public. No developer SDK, no service/characteristic UUIDs, no codec detail.

**Pairing / bonding / encryption (decisive).** Not established. No vendor security statement about the
BLE link, no reverse-engineering write-up, no capture. The tap-to-record-then-sync model (not
always-on, not live-streamed) means that even if the GATT were open, the live-audio-relay variant of
the model would not apply; an unencrypted file sync would still be interceptable, but there is no
evidence either way.

**Verdict: unknown / insufficient public evidence.** Confidence: low. Needs a physical BLE scan.

Sources:
- https://the-gadgeteer.com/2025/11/06/sandbar-stream-ring/ (tap-to-record, on-device storage, iOS app)
- https://www.notebookcheck.net/This-ring-speaks-to-you-in-your-own-voice.1156059.0.html
- https://novyny.live/en/tehnologii/former-meta-employees-unveil-stream-ring-voice-recorder-293079.html/amp (ex-Meta founders)

---

## 7. Senstone [unknown / insufficient evidence]

**What it is.** An older (2017 crowdfunding, reviewed 2020) clip/pendant voice recorder with a
companion transcription app. A precursor to the current pendant wave.

**BLE GATT details.** None public. No SDK, no UUIDs.

**Pairing / bonding / encryption (decisive).** Not established. Reviews say only that you "pair it over
Bluetooth like any other Bluetooth device", which describes the user flow, not the link security, and
does not distinguish LE Secure Connections bonding from an open GATT. No primary security detail found.

**Verdict: unknown / insufficient public evidence.** Confidence: low. Its age means a capture would be
mostly of historical interest.

Sources:
- https://the-gadgeteer.com/2020/01/23/senstone-wearable-recorder-review/ (pairs like a normal BT device)
- https://play.google.com/store/apps/details?id=com.senstone (companion app)

---

## 8. iFLYTEK AI Recorder P1 / P1 Pro [unknown; file-sync, likely not a live stream]

**What it is.** A wearable AI recorder (watch, clip or lanyard form) from iFLYTEK, syncing recordings
to iFLYTEK's Deepting app for transcription.

**BLE GATT details.** None public. Spec listings say the device connects over Wi-Fi and Bluetooth 5.3;
the vendor stresses Wi-Fi as the primary sync path ("10x faster than Bluetooth", a one-hour recording
in about 30 seconds), which indicates a file-sync model rather than a live BLE audio stream.

**Pairing / bonding / encryption (decisive).** Not established. No vendor statement on BLE link
security, no SDK, no capture. The file-sync design means the live-audio-relay variant is unlikely to
apply even if the GATT is open.

**Verdict: unknown / insufficient public evidence (and likely not a live-stream target).** Confidence:
low-medium that it is file-sync not live-stream; the link's encryption status is simply unknown. Needs a
scan to resolve.

Sources:
- https://store.iflytek.com/products/iflytek-ai-recorder-p1 (Wi-Fi faster than Bluetooth, app sync)
- https://www.notebookcheck.net/iFLYTEK-AI-Recorder-P1-An-AI-assistant-as-a-wearable-device.1335699.0.html
- https://www.bgr.com/2242830/iflytek-p1-review/ ("little more than a microphone", app does the work)

---

## 9. Taya Necklace [unknown / insufficient evidence]

**What it is.** A pendant AI wearable marketed on privacy grounds, pre-orders live in 2025. You tap the
pendant to start and stop a recording, and it is pitched as focusing on the wearer's own voice rather
than recording the whole room.

**BLE GATT details.** None public.

**Pairing / bonding / encryption (decisive).** Not established. The privacy marketing is about what the
device records (wearer voice, tap-gated), not about BLE link security, so it does not bear on this model.

**Verdict: unknown / insufficient public evidence.** Confidence: low.

Sources:
- https://www.wareable.com/fashion/taya-necklace-ai-wearable-pre-orders-live (tap-to-record, wearer-voice-only)

---

## Brief notes on lineage and non-shippers

- **Tab (Avi Schiffmann).** Tab (announced Oct 2023) became the Friend necklace, which file 1 already
  treats under the Friend/Omi lineage. It is the same product thread, not a separate device, so I do
  not re-assess it here. Contemporaneous coverage describes it as a Bluetooth pendant that sends audio
  to a phone, consistent with the unbonded live-stream pattern, but with no primary BLE source.
- **Meta's rumoured AI pendant.** Reported but not a shipping product as of this date; nothing to
  assess.

---

## Systemic framing: new academic and CVE sources

These reinforce the first file's systemic argument. The strongest new item is a set of assigned CVEs
for unauthenticated BLE GATT in shipping consumer audio hardware, which is exactly this failure class,
albeit in earbuds rather than pendants.

**Assigned CVEs, unauthenticated GATT, shipping products (strong).**
- **Airoha SoC flaws, 2025.** ERNW researchers (presented at the TROOPERS conference, Germany) found
  CVE-2025-20700 "missing authentication for GATT services", CVE-2025-20701 "missing authentication for
  Bluetooth BR/EDR", and CVE-2025-20702 (custom-protocol exposure of critical capabilities), affecting
  29 devices across 10 vendors (Bose, Sony, Marshall, Jabra, JBL, Beyerdynamic and others). The
  unauthenticated GATT let an attacker in radio range hijack the link and, via the Hands-Free Profile,
  eavesdrop on audio in earshot, and extract Bluetooth link keys. This is the pendant failure mode
  (no authentication on the GATT) proven and catalogued in the TWS-earbud market.
  https://www.bleepingcomputer.com/news/security/bluetooth-flaws-could-let-hackers-spy-through-your-microphone/

**Connection-takeover technique directly matching the model's first step (relevant).**
- **BtleJack / "btlejacking", Damien Cauquil, DEF CON 26 (2018), CVE-2018-7252.** A documented
  technique to hijack an active BLE connection by abusing the supervision timeout, from within radio
  range, using cheap Nordic nRF51/nRF52 boards. This is the published, tool-backed basis for the
  "seize the connection slot and take over" step of the threat model, on the same class of hardware
  this project uses.
  https://www.eweek.com/de/security/bluetooth-devices-at-risk-from-btlejacking-takeover-attack/

**Academic BLE-wearable MITM (supporting, category-level).**
- UCL work demonstrating man-in-the-middle risks on BLE wearable (medical) devices, i.e. MITM on
  unbonded/weakly-secured BLE wearables as a general finding.
  https://discovery.ucl.ac.uk/id/eprint/10198461 and https://discovery.ucl.ac.uk/id/eprint/10212293/1/ISCAS_2025_V4.pdf
- Virginia Tech (Tech for Humanity Lab) overview of BLE vulnerabilities and how they are leveraged.
  https://tech4humanitylab.clahs.vt.edu/?p=364

(The NSF and MIT BLE-security sources are already cited in file 1 and are not repeated here.)

## Bottom line

- New firmware-grade in-scope case: **OpenGlass** (plain READ/NOTIFY, no security setup, same 19B10000
  service as Omi, plus an unbonded camera characteristic). High confidence. It is a second anchor.
- New strong-but-not-source-confirmed in-scope case: **reSpeaker Clip** (official docs show an open
  custom GATT with no documented link security; file-sync, not live-stream, so the live-audio-relay
  variant is weaker). **Monocle** likely in scope by the same open-UART pattern, lower confidence.
- Two headline "AI wearables" are out of scope for a reason that does not help the fix argument:
  **Humane Ai Pin** and **Rabbit R1** are standalone cellular/Wi-Fi units with no companion-phone BLE
  audio link at all. I keep these separate from the secure-link wins (Plaud, Limitless in file 1).
- Genuinely unresolved, need a physical scan: **Sandbar Stream Ring**, **Senstone**, **iFLYTEK P1/P1
  Pro** and **Taya Necklace**. Several of these are tap-to-record or file-sync designs, so even if open
  they are weaker fits for the live-stream variant; I have not overstated any as in scope.
- The systemic claim gains its strongest new support from the **Airoha 2025 CVEs** (assigned CVEs for
  missing authentication on BLE GATT in 29 shipping audio products), and the **BtleJack / DEF CON 26**
  work underpins the connection-takeover step on the exact nRF hardware this project uses.

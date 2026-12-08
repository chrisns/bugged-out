# Cross-device BLE GATT evidence (4): off-brand, white-label and clone AI recorders

This extends the series (`cross-device-ble-evidence.md`, `-2.md`, `-3-apk.md`) past the named brands to
the long tail: off-brand, white-label, no-name and clone AI-recording wearables sold on Amazon,
AliExpress, Alibaba, Temu, Tindie, Kickstarter and the like, plus the open-source reference designs
and shared firmware stacks they are built on. As before I could not test any hardware, so every
verdict rests on public sources (vendor support pages, open firmware, SDK docs, reviews and the
occasional reverse-engineering note). Where the evidence is thin I say so, and most of this tier
honestly resolves to "unknown, needs a scan".

Compiled 2026-12-08. British English throughout.

## Threat model (one-line recap)

An attacker with a cheap nRF52840 board seizes the target's free BLE connection slot, mirrors its
GATT, clones its name and MAC, gets the victim's phone to connect to the clone, and then relays and
injects reads, writes and notifications (a GATT-proxy man-in-the-middle). It works only if the audio
GATT is unencrypted and does not require LE Secure Connections pairing or bonding. A vendor saying
data is "encrypted in transit" almost always means TLS to the cloud, not a bonded BLE link, and is
not treated here as proof of bonding.

A second distinction matters a lot in this tier. Many of these cheap recorders do not live-stream at
all: they record to on-device flash and then sync files to the phone (over BLE, or increasingly over
a Wi-Fi fast-transfer path). A record-then-sync device is a weak target for this specific
live-stream relay even before the bonding question is settled, because there is no continuous
plaintext audio notify stream to mirror and inject into. I flag that model explicitly where it
applies.

## Summary table

| Device / seller | Companion app | GATT tell / UUIDs | Bonded / encrypted? | Live vs file-sync | Verdict | Confidence | Source |
|---|---|---|---|---|---|---|---|
| Soundcore Work D3200 (Anker) | soundcore / Typeless | None public | Unknown | File-sync (BLE + Wi-Fi fast transfer) | Out of scope for live-stream model; link bonding unknown | Medium | Anker/soundcore support pages |
| Memoket Gem (memoket.ai) | Memoket | None public | Unknown | File-sync (BLE + Wi-Fi/Boost) | Out of scope for live-stream model; link bonding unknown | Medium | Vendor manual + reviews |
| Raycon AI Notetaker | Raycon Notes (`com.raycon.flow`) | None public | Unknown | File-sync (BLE 5.4 + Wi-Fi transfer) | Out of scope for live-stream model; link bonding unknown | Medium | Raycon manuals + Play listing |
| Soulog Sense (soulog) | Soulog | None public | Unknown | Capture-then-sync (inferred) | Unknown / insufficient | Low | Vendor + sponsored coverage |
| Pocket (heypocket) | Pocket | None public | Unknown | Unknown (Wi-Fi + BLE listed) | Unknown / insufficient | Low | Directory listing only |
| White-label "AI recorder necklace" (AliExpress / Alibaba / Temu / Anypin) | Varies / unnamed | None public | Unknown | Mixed | Unknown / insufficient | Low | Marketplace listings |
| wali (DIY, Devpost) | wali app (Expo RN + Next.js) | "Our own protocol" over BLE, IMA ADPCM; no UUID published | Unknown, no pairing step described | Live-ish stream + backfill over BLE | Likely in scope, unconfirmed | Low-Medium | Devpost + repo |
| ESP32 DIY pendant cluster (Tindie, Hackster, Connection.app, etc.) | Various/none | Reuse ESP32 BLE_server sample `4fafc201-...` or Nordic UART `6E40xxxx-...` by default | Default open (sample designs ship unbonded) | Mixed | Likely in scope where BLE audio is used, unconfirmed per build | Low | Project pages |
| AliExpress / DIY Omi / Friend clones | Omi app (`com.friend.ios`) | Omi service `19B10000-...`, audio `19B10001-...` (plain READ/NOTIFY) | No (Omi-derived) | Live stream (Opus 16 kHz) | In scope by inheritance | Medium | Omi firmware (file 1) + clone listings |
| Shared-firmware ecosystems: xiaozhi-esp32, ElatoAI | Platform apps / cloud | Audio over WebSocket or MQTT+UDP on Wi-Fi; BLE only for provisioning (BluFi) | N/A for audio (not a BLE audio path) | Live stream over Wi-Fi, not BLE | Out of scope for the BLE-GATT attack (audio is not on BLE) | Medium-High | Project repos/docs |

"In scope" means an unencrypted, unbonded BLE audio GATT that is man-in-the-middle-able under the
model. "Out of scope" means either bonded/encrypted, or no live BLE audio stream to relay.
Confidence reflects source strength, not severity.

---

## 1. Soundcore Work D3200 (Anker)

**What it is and who sells it.** A coin-sized AI voice recorder from Anker's soundcore line, wearable
as a clip, pin or on a separate necklace accessory. Sold direct by Anker and on Amazon, not a no-name,
but it is not among the brands assessed in files 1 to 3, and it is the mainstream template the cheaper
clones copy. Pairs over Bluetooth with the soundcore app, and dictation mode uses a partner app called
Typeless.

**Companion app.** soundcore app (plus Typeless for live dictation). Package name not confirmed here.

**GATT details.** None public. No developer SDK or UUID list.

**Bonding / encryption (decisive).** Not established. The soundcore privacy and support pages talk
about on-device storage and cloud sync, not about the BLE link's pairing security.

**Live vs file-sync.** File-sync, clearly. Support states the recorder stores audio locally when not
connected and "recordings sync to your phone" once connected, with a "Wi-Fi Fast Transfer" option for
bulk audio (about two minutes per hour of audio). That is a record-then-sync architecture, not a
continuous live notify stream.

**Verdict: out of scope for the live-stream threat model; link bonding unknown.** Confidence: medium.
Even if the BLE link is unbonded, there is no continuous plaintext audio stream to mirror and inject;
an attacker would be relaying file-transfer traffic, a materially different and weaker attack. The
Typeless live-dictation path is the only part that might carry a live stream and would be worth a scan.

Sources:
- https://www.anker.com/uk/products/d3200-soundcore-work-ai-voice-recorder
- https://service.soundcore.com/article-description/How-do-I-transfer-files-to-my-phone-using-soundcore-Work
- https://service.soundcore.com/article-description/Why-can-t-I-use-the-Wi-Fi-transfer-function-on-my-soundcore-Work
- https://service.soundcore.com/article-description/How-to-Connect-soundcore-Work-to-Typeless

---

## 2. Memoket Gem (memoket.ai)

**What it is and who sells it.** An 11 g AI note-taking wristband/clip sold direct by Memoket and
reviewed by UK outlets. A small-brand consumer notetaker, not covered in earlier files.

**Companion app.** "Memoket" app (iOS/Android). Package name not confirmed.

**GATT details.** None public.

**Bonding / encryption (decisive).** Not established. The manual describes a required pair-before-use
flow ("Gem cannot record until it is paired", app must show "Connected"), but that is an application
pairing step, not evidence of LE Secure Connections bonding at the link layer.

**Live vs file-sync.** File-sync. Reviews say recordings "transfer automatically over Bluetooth while
the Gem is connected", with a manual "Wi-Fi Fast Transfer" / "Boost Mode" for longer files, and that
audio is stored to internal memory when disconnected. Record-then-sync, same family as Soundcore Work.

**Verdict: out of scope for the live-stream threat model; link bonding unknown.** Confidence: medium.
Worth a scan only if you want to settle whether its file-sync link is bonded, which is a secondary
question for this attack.

Sources:
- https://memoket.ai/pages/instruction-manual
- https://mightygadget.com/memoket-gem-ai-note-taking-wristband-review/
- https://www.techlicious.com/blog/memokets-11g-wristband-gives-your-ai-apps-a-memory-of-your-meetings/

---

## 3. Raycon AI Notetaker

**What it is and who sells it.** A clip/pendant AI notetaker from the audio brand Raycon, sold direct
and via retail partners. Not covered earlier.

**Companion app.** Raycon Notes, package `com.raycon.flow` (Play) / App Store id 6756375627. This is a
findable package name, noted for completeness.

**GATT details.** None public.

**Bonding / encryption (decisive).** Not established. The manual states it uses "Bluetooth 5.4 (BLE)"
and an in-app pairing flow, but names no link-layer security method.

**Live vs file-sync.** File-sync. The FAQ says it records on its own and "syncs with the app whenever
you're connected", and the Play listing now advertises transfer "over Wi-Fi, more than 10x faster than
before". Record-then-sync.

**Verdict: out of scope for the live-stream threat model; link bonding unknown.** Confidence: medium.

Sources:
- https://rayconglobal.com/pages/raycon-ai-notetaker-full-user-manual
- https://play.google.com/store/apps/details?id=com.raycon.flow
- https://www.rayconglobal.com/products/raycon-ai-notetaker

---

## 4. Soulog Sense

**What it is and who sells it.** A magnetic AI voice recorder that sticks to the back of a phone (and
doubles as a card holder), sold via Soulog's store and Amazon. Not a pendant in the strict sense but a
member of the same ambient-capture wearable-recorder class. Not covered earlier.

**Companion app.** Soulog app. Package not confirmed.

**GATT details.** None public.

**Bonding / encryption (decisive).** Not established. Coverage is mostly sponsored and describes a
"Capture then the app does the rest" loop, with capture gated to configured active hours. No BLE
link-security detail.

**Live vs file-sync.** Not confirmed. The "capture then the app organises" description is consistent
with sync rather than continuous live streaming, but this is inference.

**Verdict: unknown / insufficient public evidence.** Confidence: low. Needs a physical scan.

Sources:
- https://www.androidauthority.com/soulog-sense-ai-voice-recorder-3716740/
- https://gizmochina.com/2026/10/23/soulog-sense-launches-as-a-pocket-ai-agent-that-actually-remembers-your-conversations/

---

## 5. Pocket (heypocket)

**What it is and who sells it.** A screen-free AI companion recorder (~$129) that records conversations
and generates transcripts, summaries, action items and mind maps. Listed connectivity is Wi-Fi,
Bluetooth and USB-C, with iOS, web, macOS and Windows apps. Not covered earlier.

**Companion app.** Pocket (multi-platform). Package not confirmed.

**GATT details.** None public. Only a third-party directory entry was reachable; the vendor site did
not surface useful protocol detail.

**Bonding / encryption (decisive).** Not established.

**Live vs file-sync.** Unknown. Both Wi-Fi and Bluetooth are listed, so the audio path could be either.

**Verdict: unknown / insufficient public evidence.** Confidence: low. Needs a scan.

Sources:
- https://theresanaiforthat.com/device/pocket/

---

## 6. White-label "AI recorder necklace" (AliExpress / Alibaba / Temu / Anypin and similar)

**What it is and who sells it.** The genuine no-name tier: generic "AI wearable voice recorder" and
"AI note taker necklace/clip" listings on AliExpress, the Alibaba/`electronics.alibaba.com` wholesale
side, Temu, and small seller blogs such as the "Anypin" listing. Prices and claims (for example "98%
transcription accuracy") are seller-supplied and unverified. Many are visually identical rebadges of a
handful of reference modules.

**Companion app.** Varies, often an unnamed or thinly-branded app bundled per listing; some listings do
not name the app at all. I did not find one single companion app provably serving many of these
differently-branded pendants with a confirmed open BLE audio GATT. That specific "one app, many brands,
open GATT" prize is not established from public sources (see the shared-firmware section for the
nearest real examples, which turn out to be Wi-Fi, not BLE).

**GATT details.** None public for any specific listing.

**Bonding / encryption (decisive).** Not established for any of them.

**Live vs file-sync.** Mixed and usually unstated. Cheaper units lean record-then-sync like the branded
notetakers above.

**Verdict: unknown / insufficient public evidence.** Confidence: low. This is the tier that most needs
a physical BLE scan, and the tier where a scan would most likely find an unbonded reference-design GATT
(because that is what the cheap modules ship by default), but I will not assert that without the scan.

Sources:
- https://ameblo.jp/anypin/
- https://electronics.alibaba.com/product/dictaphone-pro
- https://www.aliexpress.com/s/wiki-ssr/article/plaud-notes (third-party/AI-generated AliExpress wiki, low trust)

---

## 7. wali (DIY, Devpost)

**What it is.** A hackathon DIY pendant on a cord: an ESP32 streaming audio to a phone app. The
companion is an Expo/React Native iOS app plus a Next.js web app; repo at
`github.com/ReedG20/wali-app`.

**GATT details.** The Devpost page states the "ESP32 firmware streams IMA ADPCM audio over Bluetooth LE
using our own protocol, and backfills audio recorded while the phone was out of range." No service
UUID, characteristic or pairing step is published, and "our own protocol" plus custom-ADPCM is the
classic open-custom-GATT fingerprint.

**Bonding / encryption (decisive).** Not stated, and no pairing/bonding step is described anywhere in
the public write-up. A bespoke hackathon BLE protocol almost never implements LE Secure Connections.

**Live vs file-sync.** Both: a live-ish stream plus backfill of buffered audio, all over BLE.

**Verdict: likely in scope, unconfirmed.** Confidence: low-medium. Representative of the DIY lineage
that ships unbonded by default; resolvable by reading the firmware in the repo or a scan.

Sources:
- https://devpost.com/software/wali
- https://github.com/ReedG20/wali-app

---

## 8. ESP32 DIY pendant cluster (Tindie, Hackster, Connection.app, flux.ai, etc.)

**What it is.** A cloud of hobbyist and small-maker AI pendants/badges built on ESP32 / ESP32-S3 (and
some on the XIAO nRF52840 like Omi): a Tindie "AI wearable voice assistant", Hackster's "ESP32 AI
pendant with camera and voice assistant", the Connection.app ESP32 voice badge thread, and various
flux.ai and fab-class final projects.

**GATT tell.** This is where the reference-design tell matters. ESP32 Arduino BLE examples ship with the
canonical `BLE_server` sample service UUID `4fafc201-1fb5-459e-8fcc-c5c9c331914b`, and many projects
copy the Nordic UART base `6E40xxxx-...`. Both sample designs expose characteristics with no encryption
or authentication requirement by default (the Nordic Academy material is explicit that in the base
exercise "all characteristics of the service are open and anyone can read and write to them without any
encryption"). Builders who do not deliberately add `*_ENCRYPT`/`*_AUTHEN` permissions ship an open GATT.

**Bonding / encryption (decisive).** Open by default for the sample designs; must be checked per build.

**Live vs file-sync.** Mixed. Several use live notify streaming; some use Wi-Fi instead of BLE for audio
(see next section), so BLE applicability is per-project.

**Verdict: likely in scope where BLE carries the audio, unconfirmed per build.** Confidence: low. The
value here is the shared-reference-design argument: the open GATT is inherited from copied samples, not
independently reasoned, which is the systemic pattern this series is documenting.

Sources:
- https://www.tindie.com/products/theekshanastore/ai-wearable-voice-assistant/
- https://www.hackster.io/techtalkies1/esp32-ai-pendant-with-camera-and-voice-assistant-7a320c
- https://esp32.com/viewtopic.php?p=155115 (Connection.app voice badge)
- https://academy.nordicsemi.com/courses/bluetooth-low-energy-fundamentals/ (open-by-default sample characteristics)

---

## 9. AliExpress / DIY Omi and Friend clones

**What it is and who sells it.** Pendants sold or built as explicit Omi/Friend clones and Omi-compatible
DIY kits (XIAO nRF52840 Sense builds, the `basedhardware-friend` and `algonacci/Friend` forks, the Aura
clone from file 1). Omi's own hardware guides and the broad clone scene make these easy to assemble or
buy. They run Omi firmware or a close fork and connect with the Omi app (`com.friend.ios`).

**GATT details (inherited, firmware-grounded).** Omi's audio service `19B10000-E8F2-537E-4F6C-D104768A1214`,
audio-data characteristic `19B10001-...` declared plain `BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY` with
`BT_GATT_PERM_READ` (no encrypt/authen), codec `19B10002-...`, Opus 16 kHz mono. This is established
from primary firmware in file 1; the clones inherit it unless a fork deliberately changes it.

**Bonding / encryption (decisive).** No. Omi-derived firmware does not require bonding to read or
subscribe to the audio characteristic.

**Live vs file-sync.** Live Opus stream over BLE notify.

**Verdict: in scope by inheritance.** Confidence: medium (high for the Omi lineage itself per file 1;
medium because any individual clone could have forked the permissions, which I cannot check per listing).
This is the strongest genuine shared-BLE-design family in the off-brand tier: a copied, firmware-grounded
open GATT that propagates to every faithful clone.

Sources:
- `cross-device-ble-evidence.md` (Omi firmware GATT, primary)
- https://omi.me/blogs/ai-enhanced-therapy/hardware-guides
- https://github.com/moaazsidat/basedhardware-friend , https://github.com/algonacci/Friend
- https://thesohamdatta.github.io/aura/ (Aura clone)

---

## 10. Shared-firmware ecosystems: xiaozhi-esp32 and ElatoAI (the important negative)

**What they are.** The two largest shared open-source stacks that rebadged "AI companion" wearables and
toys are built on. `78/xiaozhi-esp32` is an MCP-based ESP32 AI chatbot firmware that its own README says
"Supports 138 Board Directories and 171 Release Variants", spanning roughly ten makers (LiChuang,
Espressif, M5Stack, Waveshare, LILYGO, SenseCAP and others); countless AliExpress "AI toy/companion"
products ship it. ElatoAI is a similar ESP32-S3 real-time-voice reference stack (the basis of the
OpenAI "realtime API on ESP32" cookbook).

**Why this is the shared-app/shared-firmware answer, and why it is mostly out of scope.** These are
exactly the "one design, many brands" families the task prized, far bigger than any single BLE app.
But the decisive fact is the transport: xiaozhi carries audio over "WebSocket" or "MQTT + UDP" on
Wi-Fi/Ethernet/4G, and uses Bluetooth only for provisioning ("Wi-Fi provisioning through hotspot or
BluFi"). There is no BLE audio GATT to mirror. ElatoAI likewise streams real-time audio over a
WebSocket to the server, with BLE used (if at all) for setup. So for the BLE-GATT man-in-the-middle in
this series, the biggest shared-firmware ecosystems are out of scope: the audio simply is not on BLE.
Their security story is a Wi-Fi/WebSocket/TLS and cloud-auth story, assessed on different ground.

**Verdict: out of scope for the BLE-GATT attack (audio path is Wi-Fi/WebSocket, not BLE).** Confidence:
medium-high (project docs are explicit about transports).

Sources:
- https://github.com/78/xiaozhi-esp32 (transports: WebSocket and MQTT+UDP; BLE only for BluFi provisioning; 138 board directories)
- https://developers.openai.com/cookbook/examples/voice_solutions/running_realtime_api_speech_on_esp32_arduino_edge_runtime_elatoai (ElatoAI real-time audio over WebSocket)

---

## Bottom line (shared-reference-design / shared-app angle)

Breadth assessed: roughly ten off-brand devices and device families beyond the earlier files.

1. **The strongest genuine shared-BLE-design finding is the Omi/Friend clone family (section 9).** It
   is a copied, firmware-grounded, unencrypted and unbonded audio GATT (`19B10000-...`, plain
   `BT_GATT_PERM_READ`, live Opus notify) that propagates to every faithful clone and DIY kit. That is
   the systemic class in its clearest form: the insecurity is inherited from a reference design, not
   re-decided per product. In scope by inheritance.

2. **The biggest "one firmware, many brands" ecosystems (xiaozhi-esp32, ElatoAI) are a shared-design
   story but not a BLE-GATT story.** They stream audio over Wi-Fi/WebSocket (BLE only for provisioning),
   so this specific relay does not apply to them. Reporting them as in scope would be wrong, and I have
   marked them out of scope. This is an important, honest limit on the "systemic open-BLE" claim: a
   large slice of the cheap-wearable world moved audio off BLE entirely.

3. **The mainstream cheap consumer tier (Soundcore Work, Memoket Gem, Raycon AI Notetaker, and Plaud
   from file 1) is record-then-file-sync, not live BLE streaming.** That architecture blunts this
   particular live-stream MITM regardless of whether the link is bonded, which is itself unknown for all
   of them. They are out of scope for the live-stream model, with the bonding question left open and
   secondary.

4. **The true no-name tier (AliExpress/Alibaba/Temu white-label, section 6) and the DIY/reference-design
   cluster (sections 7 and 8) are where an open unbonded BLE GATT is most likely to be found**, because
   the ESP32 `BLE_server` sample (`4fafc201-...`) and Nordic UART (`6E40xxxx-...`) designs ship open by
   default and copy-paste builders rarely add encryption permissions. But this is default-behaviour
   inference, not per-device proof. These are the right targets for the physical scans this project
   cannot perform; they should be marked unknown until scanned, not asserted in scope.

Net: the open-BLE live-stream class is real and firmware-grounded in the open-source always-streaming
lineage (Omi and its clones) and very plausibly in the copy-paste DIY/white-label tier, but it is
narrower than a blanket "all cheap AI pendants" claim would suggest. Two large forces pull the other
way: the branded consumer tier favours file-sync, and the biggest shared-firmware ecosystems moved
audio to Wi-Fi. The honest systemic argument is "a reused open BLE reference design leaks by
inheritance", carried by Omi-lineage clones, not "every white-label pendant is an open BLE microphone".

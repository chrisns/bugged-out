# Cross-device BLE GATT evidence: AI-wearable / voice-recorder pendants

Public-source evidence on the BLE GATT security posture of consumer AI wearables, assembled to test
whether unencrypted, no-bonding BLE GATT is a systemic vulnerability class rather than a single
product's mistake. I could not test any of these devices physically, so every verdict below rests on
public sources (firmware, official SDKs and docs, vendor security pages, and reverse-engineering
write-ups). Where the evidence is thin, I say so.

Compiled 2026-12-08.

## The vulnerability class

A large family of always-listening pendants streams microphone audio to a companion phone over
Bluetooth Low Energy. The standard, cheap design exposes a custom GATT service with an audio
characteristic (read plus notify) and a codec characteristic, and does not place that service behind
LE Secure Connections pairing or bonding. Any GATT client can connect, discover the service, and
subscribe to the audio notifications without a key.

## Threat model being assessed

An attacker with a cheap nRF52840 board occupies the target over BLE (seizes its connection slot
when free), discovers its full GATT, dynamically mirrors that GATT, clones the device name and MAC,
advertises the clone so the victim's phone connects to the attacker instead, and then relays and
injects notifications, reads and writes (a GATT-proxy man-in-the-middle).

The single decisive fact per device: this works only if the device's GATT is unencrypted and does
not require LE Secure Connections pairing or bonding. If GATT access requires bonding or encryption
(pairing keys), the relay cannot read or inject plaintext and the attack is cryptographically
blocked. Everything below turns on that one distinction.

A note on what "encrypted in transit" claims do and do not mean: a vendor saying data is "encrypted
in transit" almost always refers to the cloud leg (TLS) or to application-layer encryption of stored
audio. It does not, on its own, establish that the BLE link enforces LE Secure Connections pairing.
Those are separate layers, and only the second one blocks this attack. I have been careful not to
treat a generic transit claim as proof of a bonded GATT.

## Summary table

| Device | GATT encrypted? | Bonding required? | Verdict | Confidence | Key source |
|---|---|---|---|---|---|
| Omi / Friend (BasedHardware) | No | No | In scope | High | Firmware source (`transport.c`, plain `BT_GATT_PERM_READ`) + public protocol docs |
| Fieldy (fieldy.ai) | Unknown | Unknown | Unknown / insufficient evidence | Low | No public GATT; only generic "encrypted in transit" marketing |
| Limitless Pendant | Claimed yes | Claimed yes (Apple AccessorySetupKit + HSM key exchange) | Likely out of scope | Medium | Vendor help/privacy pages (unverified by independent audit) |
| Plaud NotePin / Note | App-layer auth + E2EE | App-layer handshake (not standard BLE bonding) | Out of scope for this live-stream model | Medium-High | Official Plaud embedded Android SDK docs |
| Bee (bee.computer) | Unknown | Unknown | Unknown / insufficient evidence | Low | Press coverage only; no public GATT or SDK BLE detail |
| Brilliant Labs Frame | Likely no (open platform) | Likely no | Likely in scope (not confirmed) | Low | Listed as integration target; open SDK, not audited here |
| Aura (open-source Omi clone) | No (Omi-derived) | No | In scope (by inheritance) | Medium | Open-source ESP32-S3 Omi-compatible firmware |

"In scope" means unencrypted GATT, man-in-the-middle-able under the model above. "Out of scope" means
encrypted or bonded (the attack is blocked). Confidence reflects the strength and primacy of the
sources, not the severity.

---

## 1. Fieldy (fieldy.ai) [highest priority]

**What it is.** A 17 g clip-on AI note-taker made by Field Labs Inc. It pairs with a phone app over
Bluetooth, buffers audio offline (vendor says up to around 3 days of average use, an older guide said
3 hours), and syncs to the app, which does the AI processing. Works with iPhone, Android, Mac and
Windows. One third-party review states Fieldy was formerly called "Compass AI".

**BLE GATT details.** None public. No developer SDK or API is published (the FAQ points developer
questions to an email address and lists "deeper integrations" only as a future plan). No service or
characteristic UUIDs, codec, or pairing detail are available from any primary source I could find.

**Pairing / bonding / encryption (the decisive question).** Not established. The FAQ makes only a
generic claim: "Encrypted in transit and at rest, never sold and never used to train AI," and cites
HIPAA compliance. It does not name a Bluetooth encryption method, a pairing security mechanism, or
any protocol-level detail. As noted above, a generic "encrypted in transit" line does not prove the
BLE GATT is bonded; it is equally consistent with an unencrypted BLE link feeding a TLS cloud upload.

**A naming trap, flagged.** There is an FCC filing (FCC ID 2BMQS-1) by Totem Inc described as a
"Peer-to-peer digital compass pendant," built on an ESP32-WROOM-32E module. The word "compass" is a
coincidence: Fieldy is made by Field Labs Inc, not Totem Inc, and the FCC filing mentions no AI or
voice function. I could not tie that filing to Fieldy and I do not rely on it.

**Verdict: unknown / insufficient public evidence.** I cannot establish either way whether Fieldy's
GATT is encrypted or bonded. The offline-buffer-then-sync model resembles Omi's, which would suggest
a similar unencrypted custom GATT, but that is inference, not evidence. Do not assert Fieldy is in
scope from public sources alone. Confidence: low. This device needs a physical BLE scan (nRF Connect
or bleak) to resolve, which I was not able to perform.

Sources:
- https://www.fieldy.ai/faq
- https://www.fieldy.ai/guides/fieldy-2
- https://www.autonomous.ai/en-NL/ourblog/fieldy-ai-review (name history: formerly "Compass AI")
- https://fccid.io/2BMQS-1 (the unrelated Totem "compass pendant" filing, flagged as not Fieldy)

---

## 2. Omi / Friend (BasedHardware) [already proven; public confirmation]

**What it is.** Open-source AI wearable. Firmware at github.com/BasedHardware/omi. A local copy of
the firmware is in this repository's tree under `omi/firmware/`.

**BLE GATT details (firmware-confirmed).** Audio streaming service and characteristics, defined in
`omi/firmware/omi/src/lib/core/transport.c`:
- Service `19B10000-E8F2-537E-4F6C-D104768A1214`
- Audio data `19B10001-...`: `BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY`
- Audio codec `19B10002-...`: `BT_GATT_CHRC_READ`, returns a single codec-id byte
- Codec is Opus at 16 kHz mono (`config.h` / `codec.c`: `CODEC_OPUS`, `opus_encoder_init(..., 16000, 1, ...)`;
  the public protocol doc lists codec value 20 = Opus 16 kHz 16-bit mono).

**Pairing / bonding / encryption (decisive).** Not required. The audio data and codec characteristics
are declared with plain `BT_GATT_PERM_READ` (and the CCC with `BT_GATT_PERM_READ | BT_GATT_PERM_WRITE`),
not `BT_GATT_PERM_READ_ENCRYPT` or `..._AUTHEN`. In Zephyr, plain `BT_GATT_PERM_READ` means a client
can read and subscribe with no encryption or bonding. `CONFIG_BT_SMP=y` is set in `omi.conf`, but SMP
being compiled in does not force characteristic-level encryption; the per-characteristic permission
is what gates access, and it is unencrypted here. Corroborating this, the project's own reference
client `omi/firmware/scripts/devkit/local_client.py` connects with `bleak`, calls
`start_notify(AUDIO_DATA_STREAM_UUID, ...)` and decodes Opus, with no pairing or bonding step
anywhere in the code. The device is discovered purely by advertised name "Omi".

**Verdict: in scope (unencrypted GATT, no bonding, man-in-the-middle-able).** Confidence: high. This
is the firmware-grounded anchor case for the whole class.

Sources (primary):
- Firmware GATT definition and permissions: `omi/firmware/omi/src/lib/core/transport.c` (lines ~210-250)
- Codec: `omi/firmware/omi/src/lib/core/codec.c`, `omi/firmware/omi/src/lib/core/config.h`
- Reference BLE client with no pairing: `omi/firmware/scripts/devkit/local_client.py`
- Public protocol doc (independent confirmation of UUIDs and Opus): https://docs.omi.me/doc/developer/Protocol
- Upstream: https://github.com/BasedHardware/omi

Note on the "17 vulnerabilities" disclosure (https://kasparovabi.github.io/security-research/2026-04-omi-disclosure.html):
it is real and relevant to the ecosystem's security maturity, but it concerns the Omi backend and
admin panel (RCE via `eval()`, auth bypasses, a hardcoded key, SSRF, and so on), not the BLE link to
the wearable. Do not cite it as evidence about the radio. It is useful only as context that the
platform's security posture is immature. No CVE was assigned as of the August 2026 update.

---

## 3. Limitless Pendant (formerly Rewind)

**What it is.** A clip/magnet pendant that records and transcribes conversations, pairing with a phone
app.

**BLE GATT details.** None public. No developer SDK exposes the wearable's GATT.

**Pairing / bonding / encryption (decisive).** The vendor claims an encrypted, authenticated link.
Limitless's help/privacy material says it uses "Apple's Accessory Kit for secure authentication and
encrypted transfers" between pendant and phone, that on pairing the device performs "an additional
hardware security module-backed key exchange" and encrypts audio at rest on the pendant, and that the
audio path "has been penetration tested by top hardware security researchers." Apple's accessory
pairing framework (AccessorySetupKit / the MFi accessory flow) does establish an authenticated,
encrypted BLE session, which would block the GATT-proxy relay.

**Caveats.** These are vendor claims. I found no independent audit, no published pen-test report, and
no third-party BLE capture confirming the bonded link. The "pen tested" claim is self-reported. So
the ceiling is asserted by the vendor, not independently verified.

**Verdict: likely out of scope (encrypted / bonded).** Confidence: medium. This is an important
contrast case: it shows the secure design exists and is shipped, so the insecurity of the others is a
choice, not an inevitability. If you need certainty, this one also warrants a physical check, but the
vendor's specific, consistent claims (AccessorySetupKit plus HSM key exchange) point to a bonded link.

Sources:
- https://www.limitless.ai/privacy
- https://help.limitless.ai/en/articles/11071474-i-lost-my-pendant-what-should-i-do (HSM key exchange, audio unreadable from a lost device)

---

## 4. Plaud NotePin / Plaud Note

**What it is.** A pin/pendant voice recorder. Crucially, it is not an always-streaming device: it
records locally and syncs files to the app. Plaud's support pages state it uses BLE (not classic
Bluetooth) and explicitly does not support Bluetooth audio streaming such as A2DP.

**BLE GATT details.** Not published as raw UUIDs, but the official embedded Android SDK documents the
BLE layer behaviour. The SDK exposes `IBleAgent` via a `TntAgent` singleton. Audio moves by file sync
(`getRecSessions`, `syncFileStart(sessionId, start, end, ...)`, `syncFileStop`, `syncFileDel`) with
byte offsets, not a live notify stream.

**Pairing / bonding / encryption (decisive).** Plaud wraps the link in an application-layer
authentication and encryption scheme that is well beyond an open GATT:
- A handshake token parsed from the user JWT's `sub` claim, plus a per-device `deviceToken`.
- Device serial-number signing via a partner `sn-sign` endpoint before connecting.
- An RSA key pair generated via a `gen-key` endpoint, wrapped by an AES master key in the Android
  Keystore.
- A multi-stage handshake (`send_rsa_public`, `first_handshake`, `two_handshake`, `handshake_get_ssn`).
- Firmware locked to an account (a `status_1` rejection means the firmware is bound to another
  account).
- Audio bytes arrive opaque; E2EE decryption and transcoding to mp3/wav/opus/pcm happen only in
  `PlaudDeviceAgent.exportAudio(...)`.

Even if the underlying GATT were technically unencrypted at the link layer, a relay would capture only
account-locked, end-to-end-encrypted file bytes it cannot decrypt or usefully inject, and it would
have to satisfy the RSA/token handshake to be accepted. The device also does not continuously stream
live audio to man-in-the-middle in the first place.

**Verdict: out of scope for this live-stream threat model.** Confidence: medium-high (official SDK
docs). Another contrast case showing the ceiling is real: this vendor chose app-layer E2EE plus a
signed handshake.

Sources:
- https://docs.plaud.ai/plaud-embedded/advanced-android-sdk.md (IBleAgent, handshake stages, file sync, E2EE in exportAudio)
- https://support.plaud.ai/hc/en-us/articles/50841453054233 (BLE yes, no A2DP audio streaming)
- https://support.plaud.ai/hc/en-us/articles/53789221547545 (NotePin S Bluetooth functionality)

---

## 5. Bee (bee.computer)

**What it is.** A ~$50 (now ~$75 "Frontier") wrist/clip always-listening AI wearable with two MEMS
microphones and no display. Acquired by Amazon in 2025. Transcription reportedly happens in real time
on the phone and raw audio is not stored, which implies a live audio stream from device to phone,
functionally like Omi. It advertises a developer API.

**BLE GATT details.** None public. The developer API appears to be a cloud/data API (see
github.com/macsiah/bee-agent, which consumes Bee's data, not its BLE), not a documented wearable GATT.
No service UUIDs, codec, or pairing detail from any primary source.

**Pairing / bonding / encryption (decisive).** Not established from public sources. No reverse
engineering write-up, no nRF Connect or bleak capture, no SDK BLE documentation found. The real-time
on-phone transcription model is consistent with a live BLE notify stream (which, if unencrypted,
would be in scope), but that is inference about the design, not evidence about the link's security.

**Verdict: unknown / insufficient public evidence.** Confidence: low. Plausibly in scope by analogy to
the always-streaming design, but unproven. Press coverage has called it a privacy risk, but that is
about the product's purpose (ambient recording), not about BLE link security. Needs a physical scan to
resolve.

Sources:
- https://www.bee.computer/ and https://www.bee.computer/bee-pioneer (developer API, product model)
- https://cybernews.com/gadgets/bee-ai-wearable-features/ (specs: 2 mics, $49 early)
- https://bgr.com/2079772/amazon-bee-ai-gadget-privacy-problems (privacy coverage, category-level)

---

## 6. Other category members (brief)

- **Friend (Avi Schiffmann).** Shares the open-source AI-pendant lineage and competes directly with
  Omi; BasedHardware's Omi began life around the "Friend" project. No independent BLE capture found
  here, so treated as unconfirmed, but it belongs to the same unbonded-GATT design family. Confidence
  that it is in scope: not established from a primary source.
- **Brilliant Labs Frame.** An open smart-glasses platform listed as an Omi integration target, with
  an open SDK. Open platforms of this type typically expose an unencrypted custom GATT, so it is
  likely in scope, but I did not confirm its permissions from source. Confidence: low.
- **Aura.** An open-source DIY pendant on ESP32-S3 that is Omi-compatible and can run Omi firmware.
  Being Omi-derived, it inherits the unencrypted-GATT posture. In scope by inheritance. Confidence:
  medium.
- **OpenGlass / Frame / Apple Watch** appear as device types in the Omi app's integration enum,
  confirming the ecosystem is built around a common "connect to a custom BLE audio service" pattern.

---

## Systemic framing: published research and category-level evidence

The "systemic, not one product" claim is supported at two levels.

**Design-pattern level (strongest).** The open-source anchor (Omi, firmware-confirmed) plus its clones
(Aura) plus the shared integration pattern in the Omi app (a common custom audio GATT that third-party
wearables are expected to expose) show a reusable, copied design in which the audio GATT is left
unbonded. This is the core of the systemic argument: the insecurity is baked into a widely reused
reference design, and the contrast cases (Limitless, Plaud) prove the secure alternative was available
and simply not chosen by the cheap-pendant tier.

**Academic / category level (supporting).** Peer-reviewed and institutional work finds that many BLE
wearables ship without link-layer security and are open to passive eavesdropping and active
man-in-the-middle because of the absence of pairing/bonding in their BLE implementations. These are
category findings, not device-specific to the pendants above, so I cite them as background that the
failure mode is well documented, not as proof about any one pendant.
- https://par.nsf.gov/servlets/purl/10571621 (BLE wearables lacking security mechanisms, eavesdropping)
- https://65610.csail.mit.edu/2025/reports/ble.pdf (MIT course report on BLE security weaknesses)

**Adjacent Bluetooth-audio research (tangential, use with care).** Recent disclosures show
man-in-the-middle and covert-recording attacks on Bluetooth audio accessories. These concern
earbuds/headsets, not AI pendants, and the mechanisms differ, so they only establish that
Bluetooth-audio MITM is an active, credible research area, not that these pendants share the same flaw.
- WhisperPair / Google Fast Pair, CVE-2025-36911 (Jan 2026): https://www.malwarebytes.com/blog/news/2026/01/whisperpair-exposes-bluetooth-earbuds-and-headphones-to-tracking-and-eavesdropping
- Airoha chipset flaws (Jul 2025): https://www.malwarebytes.com/blog/news/2025/07/bluetooth-vulnerability-in-audio-devices-can-be-exploited-to-spy-on-users

## Bottom line

- Confirmed in scope, primary-source grade: Omi / Friend (firmware). Aura inherits it.
- Confirmed the ceiling is real (out of scope or close to it): Plaud (official SDK: app-layer E2EE and
  signed handshake, file sync not live stream) and Limitless (vendor claims AccessorySetupKit plus HSM
  key exchange; not independently audited).
- Unresolved from public sources, need a physical BLE scan to settle: Fieldy (highest priority, only a
  generic "encrypted in transit" marketing line exists) and Bee (always-streaming design, but no public
  GATT or security detail). Do not overstate either as in scope without a scan.
- The systemic claim is best carried by the reused open-source reference design and its clones, backed
  by category-level academic findings, with the two secure products standing as proof the insecurity is
  a choice.

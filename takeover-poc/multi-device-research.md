# Multi-device BLE wearable takeover: protocol reference and generalised firmware design

Authorised security research. I own and have lawfully tested only the Omi CV1 pendant. Everything
below is a protocol and architecture reference plus a firmware design. It is not an instruction to
attack anyone else's device. I can only lawfully run the generalised rig against hardware I own or
have explicit permission to test. Any field use against a stranger's pendant would be unlawful and
is out of scope.

This extends the single-board nRF52840 PoC in this directory (hunt, occupy, buzz, impersonate,
stream fabricated Opus) from Omi-only to a profile-driven design that recognises several always-on
AI wearables. The hard conclusion up front: the technique generalises cleanly to only a subset of
the device family, and two of the most prominent targets (Limitless, Plaud) are blocked by design.

## Method and source quality

The single best primary source for the non-Omi devices turned out to be the Omi app itself. The
Omi Flutter app is a universal client: it connects to Omi, Bee, Fieldy/Compass, Plaud, Limitless,
Friend Pendant, OpenGlass, Ray-Ban Meta and Apple Watch, so its source carries the real service
and characteristic UUIDs, the per-device codec, the per-device notification framing, the scan
name filters, and crucially which devices it marks as needing a bonded link. That is a client's
view, not the devices' own firmware, but it is authoritative for what a central must do on air to
read each device, which is exactly what this rig needs.

Primary sources used:
- Omi app device model constants: `app/lib/services/devices/models.dart` (BasedHardware/omi),
  read verbatim from raw GitHub.
- Omi app per-device connection classes and the scanner predicates
  (`native_bluetooth_discoverer.dart`, the `*DeviceConnection` classes, `DeviceConnectionFactory`),
  via DeepWiki over BasedHardware/omi.
- Omi firmware: `omi/firmware/omi/src/lib/core/transport.c` (service/char declarations and the
  primary-adv UUID), `omi/firmware/omi/src/haptic.c` (haptic service/char), `omi/firmware/omi/omi.conf`
  (`CONFIG_BT_MAX_CONN=1`, `CONFIG_BT_MAX_PAIRED=1`), confirmed in this repo and in prior live testing
  logged in project memory.
- Plaud embedded SDK docs: https://docs.plaud.ai/plaud-embedded/advanced-android-sdk.md and
  https://support.plaud.ai/hc/en-us/articles/53789221547545 (BLE 5.2, no A2DP, E2EE audio, RSA
  handshake).
- Limitless help centre: https://help.limitless.ai/en/articles/9135592 (sync over Bluetooth/WiFi,
  HSM-backed key exchange, audio encrypted at rest, never decrypted on the pendant).
- Rabbit R1 support: https://www.rabbit.tech/support/article/rabbit-r1-headphones-and-speakers
  (BLE is for accessories only; cannot control phones/IoT over Bluetooth).

Anything I could not verify against a primary source is marked **unverified / needs live recon**.
I have not fabricated any UUID or codec.

## Device profiles

All UUIDs below are copied verbatim from `models.dart` unless noted. "Bond required" means the Omi
app sets a bonded/encrypted link for that device (`needsBond` in `DeviceConnectionFactory.create`);
it is the single most important feasibility flag.

### Omi / Friend (Based Hardware) - the reference device

- Advertising: service UUID `19b10000-e8f2-537e-4f6c-d104768a1214` in the primary adv packet
  (`BT_DATA_UUID128_ALL`, `transport.c`); local name in the scan response. Scanner matches Omi by
  service UUID, not by name.
- Connection model: single connection. `CONFIG_BT_MAX_CONN=1`, `CONFIG_BT_MAX_PAIRED=1` (`omi.conf`).
  Confirmed live: the pendant refuses a second central and only advertises when free.
- Bonding/encryption for audio: none. The app does not mark Omi as needing bond; the PoC subscribes
  to audio from a random address with no pairing. This is why occupation and impersonation both work.
- Audio service: `19b10000`; audio data (notify) `19b10001`; audio codec (read) `19b10002` returns
  one byte CODEC_ID (21 = Opus 16 kHz mono on the CV1). Framing: `[seq(2), index(1), opus_payload]`,
  index 0 = start of a codec frame, higher = continuation.
- Haptic: service `cab1ab95-2ea5-4f4d-bb56-874b72cfc984`, char `cab1ab96-2ea5-4f4d-bb56-874b72cfc984`;
  write `0x02` to buzz (confirmed felt). Settings service `19b10010` (ledDim `19b10011`, micGain
  `19b10012`, mute `19b10013`/`19b10015`, power `19b10016`, devName `19b10014`). Button service
  `23ba7924-...`. Storage service `30295780-...` (download-only; no audio upload path).
- Firmware open source: yes, BasedHardware/omi (`omi/firmware/omi`).
- Feasibility: fully proven end to end in this PoC. Occupy, buzz, impersonate, stream fabricated
  Opus all work.

### OpenGlass / OmiGlass (Based Hardware)

- Reuses the Omi audio service `19b10000` / data `19b10001` / codec `19b10002`. Codec: Opus (app
  default for `.openglass`). OTA service `19b10010-...` (control `...11`, data `...12`).
- Connection model and bonding: **unverified / needs live recon**; uses the Omi service so the same
  central logic applies. No bond flag in the app.
- Open source: yes, Based Hardware family.
- Feasibility: high, treat as an Omi variant. Same profile, add `glass` name handling.

### Bee AI (Bee Pioneer / band)

- Service `03d5d5c4-a86c-11ee-9d89-8f2089a49e7e`; audio char `b189a505-a86c-11ee-a5fb-8f2089a49e7e`.
  Scanner matches if the advertised name **contains** `bee`.
- Connection model: **unverified / needs live recon** (single vs multi not established).
- Bonding/encryption: no bond flag in the Omi app. **Unverified** whether the device itself requires
  encryption, but the app reads it without bonding, which is strong evidence it does not.
- Codec: AAC (`BleAudioCodec.aac`). Framing: the connection drops the first 2 notification bytes,
  buffers the rest, and extracts one ADTS frame at a time (sync on `0xFF` then a byte whose high
  nibble is `0xF`, length from the ADTS header). So the on-air payload is raw ADTS AAC after a 2-byte
  prefix, not Opus.
- Haptic: none found (**unverified**; needs recon).
- Open source: the "Owl" project (github.com/leonpierrec/owl and forks) references Bee as reference
  hardware; I did not confirm a published firmware repo with UUIDs. Treat firmware as closed until
  confirmed. Note: Bee was acquired by Amazon in 2025, so its stack may change.
- Feasibility: plausible. No bond, known service/char, known framing. The only extra work versus Omi
  is an AAC/ADTS payload generator instead of Opus, and name-based scan matching.

### Fieldy, and Compass by iKKO

- Service `4fafc201-1fb5-459e-8fcc-c5c9c331914b`; audio char `82a48422-3ca9-4156-ae67-4170f58666e0`.
  Note `4fafc201-1fb5-459e-8fcc-c5c9c331914b` is the well-known Espressif/Nordic example service UUID,
  which suggests an ESP32-class device using a stock template. The Omi scanner matches this connection
  on an advertised name of exactly `compass` or `fieldy`, so the app treats Compass by iKKO and Fieldy
  as the same protocol. I have not independently confirmed Compass hardware uses this exact service;
  it is the Omi app's mapping. Mark the Compass-specific identity **unverified / needs live recon**.
- Connection model: **unverified / needs live recon**.
- Bonding: no bond flag in the app.
- Codec: `opusFS320` (Opus, 320-sample frames = 20 ms at 16 kHz). Framing: notifications split into
  40-byte chunks (code comment: six frames / 240 bytes per notification); expected first byte `0xB8`;
  a trailing partial chunk is only delivered if it also starts with `0xB8`.
- Haptic: none found (**unverified**).
- Open source: **unverified**.
- Feasibility: plausible, close to Omi (Opus). Different framing (`0xB8`-tagged 40-byte chunks) and
  name-based matching.

### Friend Pendant

- Service `1a3fd0e7-b1f3-ac9e-2e49-b647b2c4f8da`; audio char `01000000-1111-1111-1111-111111111111`.
  Scanner matches a `friend_` name prefix. ("Friend" the product and Omi share lineage; this is a
  distinct connection class from Omi in the app.)
- Connection model: **unverified / needs live recon**.
- Bonding: no bond flag.
- Codec: LC3 (`lc3FS1030`; the macOS processor describes 30-byte LC3 frames already extracted by the
  connection). The Flutter notification byte layout is not shown in the app snippets, so mark the exact
  framing **unverified / needs live recon**; what is established is LC3, ~30-byte frames.
- Haptic: none found (**unverified**).
- Feasibility: plausible, but needs an LC3 encoder on the rig rather than Opus, and the framing needs
  live recon.

### Plaud NotePin / NotePin S / Note

- Service `00001910-0000-1000-8000-00805f9b34fb` (16-bit `0x1910`); write char
  `00002bb1-0000-1000-8000-00805f9b34fb`; notify char `00002bb0-0000-1000-8000-00805f9b34fb`.
  Scanner matches a `plaud` name prefix or `notepin` anywhere.
- Connection model: **unverified / needs live recon**.
- Bonding/encryption: this is the blocker. Plaud's own SDK docs describe BLE 5.2 with no A2DP, and an
  application-layer security handshake on connect: a handshake token parsed from a user JWT, a
  per-device token, a device serial signed via a partner `sn-sign` endpoint, and an RSA public-key
  exchange (`send_rsa_public`, `first_handshake`, `two_handshake`). Audio is end-to-end encrypted
  (`exportAudio` does "E2EE decrypt"; the RSA key pair feeds that decryption). The transport is a file
  sync (`syncFileStart(sessionId, start, end, ...)` with byte offsets), not a live notification
  stream of plaintext audio.
- Codec: the macOS processor default for `.plaud` is `opusFS320`, but it is E2EE, so plaintext codec
  framing is not observable on air without the keys.
- Open source: no.
- Feasibility: **blocked** for impersonation. The audio is E2EE behind an RSA/server-token handshake
  the impostor cannot complete without the pairing/account material, and the model is stored-file sync
  rather than a live plaintext stream. Occupation and buzz are also unproven (no known haptic, and the
  connection/off-air behaviour is unknown).

### Limitless Pendant (formerly Rewind)

- Service `632de001-604c-446b-a80f-7963e950f3fb`; TX `632de002-604c-446b-a80f-7963e950f3fb`;
  RX `632de003-604c-446b-a80f-7963e950f3fb` (a Nordic-UART-style TX/RX pair). Scanner matches
  `limitless` or `pendant` anywhere in the name.
- Connection model: **unverified / needs live recon**.
- Bonding/encryption: this is the blocker. The Omi app sets `requiresBond=true` only for Limitless.
  Limitless's own help centre says that on pairing it performs an HSM-backed key exchange, encrypts all
  audio at rest on the device, and never decrypts audio on the pendant. So the link is bonded/encrypted
  and the audio is encrypted on top.
- Codec: `opusFS320` in the app, frames extracted from protobuf (so there is an app-layer framing
  wrapper, not raw Opus notifications).
- Open source: no.
- Feasibility: **blocked** for impersonation and for reading audio. A bonded, encrypted link means a
  naive clone cannot get the victim's phone to hand over audio, and cannot read the real device's audio
  either. Occupation might still force it off-air if it is single-connection (**needs recon**), and
  buzz is unavailable (no known haptic).

### Rabbit R1, Humane AI Pin, Tab, Pi, others

- Rabbit R1: out of scope. Its BLE is for connecting accessories (headphones, keyboards) to the R1;
  Rabbit states the R1 cannot control phones or IoT over Bluetooth, and it is not a pendant that streams
  live audio to a phone over a custom GATT service. No pendant-style attack surface here.
- Humane AI Pin: effectively dead (Humane wound down, assets to HP in 2025). Bluetooth 5.1 is for
  accessories. No live-audio-to-phone GATT pendant model found. Out of scope.
- Tab (Avi Schiffmann), Pi/"Friend" necklace by Avi Schiffmann, iKKO-other: **unverified / needs live
  recon**. "Friend" (the necklace) streams to a phone app but I found no public GATT reference; note
  that the Omi app's "friendPendant" profile above is a different, Based-Hardware-lineage device, so do
  not assume they are the same. Treat Avi Schiffmann's "Friend" as unknown until sniffed.

## Generalised firmware design

### Device profile struct

One table drives everything. The firmware iterates known profiles, matches each advert against all of
them, and runs the behaviour the matched profile allows.

```c
typedef enum { MATCH_SVC_UUID, MATCH_NAME_CONTAINS, MATCH_NAME_PREFIX, MATCH_NAME_EXACT } match_kind_t;
typedef enum { CODEC_OPUS16, CODEC_OPUS_FS320, CODEC_AAC_ADTS, CODEC_LC3, CODEC_UNKNOWN } codec_t;

typedef struct {
    const char     *name;             // "omi", "bee", ...
    match_kind_t    match_kind;       // how to recognise the advert
    const char     *match_value;      // svc UUID string, or name token
    bool            bond_required;    // TRUE = impersonation/audio-read BLOCKED without keys
    bool            audio_is_stream;  // TRUE = live GATT notify; FALSE = file-sync / protobuf
    const char     *audio_svc_uuid;   // service to advertise when impersonating / to read when occupying
    const char     *audio_char_uuid;  // notify characteristic
    codec_t         codec;
    uint16_t        frame_prefix_len; // bytes to strip/prepend (Omi 3, Bee 2, Fieldy per-chunk tag)
    uint8_t         frame_sync_byte;  // 0xB8 Fieldy, 0xFF AAC, 0x00 n/a
    const char     *haptic_svc_uuid;  // NULL if none
    const char     *haptic_char_uuid; // NULL if none
    uint8_t         haptic_value;     // e.g. 0x02 for Omi
    bool            verified;         // FALSE = needs live recon before trusting
} device_profile_t;
```

Seeded from the evidence above (haptic only proven for Omi; everything non-Omi should ship with
`verified=false` until sniffed on hardware):

| name | match | value | bond | stream | audio svc | audio char | codec | haptic |
|---|---|---|---|---|---|---|---|---|
| omi | svc uuid | `19b10000-...` | no | yes | `19b10000-...` | `19b10001-...` | opus16 | `cab1ab96-...`=`0x02` |
| openglass | svc uuid | `19b10000-...` | no | yes | `19b10000-...` | `19b10001-...` | opus | none |
| bee | name contains | `bee` | no | yes | `03d5d5c4-...` | `b189a505-...` | aac/adts | none |
| fieldy/compass | name exact | `compass`/`fieldy` | no | yes | `4fafc201-...` | `82a48422-...` | opusFS320 | none |
| friend_pendant | name prefix | `friend_` | no | yes* | `1a3fd0e7-...` | `01000000-1111-...` | lc3 | none |
| plaud | name prefix/any | `plaud`/`notepin` | **yes (app-layer E2EE)** | no (file sync) | `0x1910` | notify `0x2bb0` | opusFS320 (E2EE) | none |
| limitless | name any | `limitless`/`pendant` | **yes (bond+HSM)** | no (protobuf/encrypted) | `632de001-...` | TX `632de002-...` | opusFS320 | none |

`*` Friend Pendant framing is LC3 ~30-byte frames but the exact notification layout needs recon.

### Scanning strategy

The current PoC uses nRF `BT_SCAN` with `connect_if_match`, which grabs the first matching advert and
auto-connects. For a mixed crowd that is wrong: it commits to one device before seeing the field.

Switch to manual observer mode:
- Run a passive/active scan with no auto-connect. In the advert callback, test each advert against
  every profile (service UUID in the primary packet for Omi/OpenGlass; local name from the scan
  response for the rest). Collect matches into a table keyed by BD_ADDR, with the matched profile,
  RSSI and last-seen time.
- The scan response is needed for the name-matched devices, so use active scanning.
- After a short dwell (a few seconds), decide what to occupy/impersonate from the collected set rather
  than racing to the first hit. Re-scan periodically because single-connection devices only advertise
  while free.

### Multi-target handling on one nRF52840

Realistic connection budget: an nRF52840 with the SoftDevice/Zephyr host can hold several concurrent
links (tens are possible in theory), but RAM, scheduler airtime and the need to also advertise and
stream audio make the practical simultaneous-central count small. For this rig, plan for roughly 2 to 4
concurrent central links plus one peripheral (impostor) role, and raise `CONFIG_BT_MAX_CONN`
accordingly (the current build uses 2 = one pendant + one victim phone). Each extra occupy link costs
a connection slot and airtime.

Occupation across several devices: one central link per real pendant you want to hold off-air. With a
budget of 2 to 4, the rig can occupy a handful of single-connection devices at once, buzzing each that
has a haptic. Beyond the budget, cycle: occupy, buzz, release, move on, which is noisier and lets a
device briefly re-advertise.

Impersonation across device types: a single advertising set can only present one identity at a time. A
phone looking for a Bee filters on name containing `bee`; a phone looking for Omi filters on service
UUID `19b10000`. You cannot satisfy both with one advert. Options:
- One impostor identity per device type, time-sliced: rotate the advertising payload across the matched
  profiles (advertise as Omi for a window, then as Bee, etc). The nRF52840 supports multiple
  advertising sets, so you can run a few impostor identities concurrently up to the controller's
  advertising-set limit, which is more reliable than rotating one set.
- In a crowd with several of the same type, the victim phone's choice between the real device and the
  impostor is ambiguous (the PoC impostor is just name "Omi"); matching the real device's full name and
  winning on RSSI improves the odds but is not deterministic.

So the honest model is: occupy up to the connection budget, and impersonate a small set of
distinct device identities concurrently via multiple advertising sets, topped up by time-slicing when
more types are present than advertising sets.

### Per-codec payload generators

The impostor must frame audio exactly as each real device does, or the victim app will reject it:
- Omi/OpenGlass: `[seq(2), index(1), opus_payload]`, Opus 16 kHz. Already built (victory.frames.bin).
- Fieldy/Compass: Opus (opusFS320, 20 ms frames) emitted as `0xB8`-tagged 40-byte chunks, packed to
  roughly 240-byte notifications.
- Bee: AAC in ADTS frames, prefixed by 2 bytes; needs an AAC encoder on the host-prep side.
- Friend Pendant: LC3 ~30-byte frames; needs an LC3 encoder; exact on-air framing needs recon first.

### Hard blockers (call these out loudly)

1. Bonded/encrypted audio makes impersonation and audio-read infeasible without the pairing material:
   Limitless (`requiresBond=true`, HSM key exchange, audio encrypted on device) and Plaud (RSA + server
   token handshake, E2EE audio). A clone cannot complete the handshake, so the victim phone will not
   stream to it, and the real device's audio cannot be read either.
2. File-sync / non-GATT-notify audio breaks the "stream fabricated live audio" assumption: Plaud uses
   `syncFileStart` byte-offset file sync, and Limitless primarily syncs stored audio; neither is a
   plaintext live notification stream like Omi's.
3. Multi-connection devices cannot be forced off-air by occupation. Omi's off-air behaviour depends on
   `CONFIG_BT_MAX_CONN=1` plus advertising only when free. For every other device this is **unverified**;
   if any is multi-connection, holding a slot does nothing.
4. Connection-count ceiling: one board cannot hold unlimited occupations; the budget is a few links.
5. One advert = one identity at a time; crowd impersonation is time-sliced/multi-set and probabilistic,
   not guaranteed.

### Prioritised feasibility

Feasible with the existing technique (no bond, live GATT audio, known UUIDs):
- Omi / Friend (Based Hardware): proven end to end.
- OpenGlass / OmiGlass: high, treat as Omi variant.
- Bee: plausible; add AAC/ADTS generator and name matching; confirm off-air behaviour and any haptic.
- Fieldy / Compass by iKKO: plausible; add `0xB8` chunk framing and name matching; Compass identity and
  off-air behaviour need recon.
- Friend Pendant: plausible; needs LC3 encoder and framing recon.

Blocked (do not design around these without the keys):
- Limitless: bonded + HSM-encrypted audio. Impersonation and audio-read infeasible. Occupation only if
  single-connection (recon).
- Plaud: RSA/server-token handshake + E2EE file-sync audio. Impersonation infeasible; no live stream.

Out of scope:
- Rabbit R1, Humane AI Pin: BLE is for accessories, not a live-audio pendant GATT model.
- Avi Schiffmann's "Friend" necklace, Tab, Pi, other iKKO: unknown; need live sniffing before any claim.

### Biggest technical risk to the generalised design

The single biggest risk is the bonding/encryption gate, and the fact that it is only confirmed for two
devices and **unverified for the rest**. The whole technique rests on audio being readable and
impersonable over an unauthenticated link. That holds for Omi and is strongly implied for Bee, Fieldy
and Friend Pendant by the app reading them without a bond, but it is not confirmed on the devices
themselves. If any supposedly open device actually enforces LE Secure Connections or app-layer
encryption at the moment audio flows (as Limitless and Plaud do), its profile silently drops from
"feasible" to "blocked", and the impostor will advertise successfully but never get the victim phone to
stream. Every non-Omi profile must therefore ship with `verified=false` and be proven by live recon on
hardware I own or am authorised to test before it is trusted, exactly as the Omi profile was.

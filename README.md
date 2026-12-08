# bugged out

A browser proof of concept showing that a cluster of AI recording pendants ship a Bluetooth Low Energy link with no required pairing, bonding or encryption. Any peer in radio range can read a device's metadata and pull its live microphone feed in the clear. Some of the set are built the secure way: Limitless bonds and encrypts the link, and Plaud wraps it in an application-layer handshake, so neither can be read this way. That is the point of the comparison: the fix exists and is shipped; the cheap tier simply skips it.

It runs entirely in the browser over [Web Bluetooth](https://developer.mozilla.org/en-US/docs/Web/API/Web_Bluetooth_API). Nothing is sent to a server.

**Live site:** https://chrisns.github.io/bugged-out/ (desktop Chrome, Edge or Brave; Web Bluetooth is not available in Safari or on iOS).

## Why this exists

I bought an Omi pendant and found its GATT services hand over live audio, stored audio and device metadata to any unauthenticated peer, and accept control writes with no custody or authentication check. The same pattern holds across most of the budget category. This page evidences the flaw against a device I own, as a step toward a coordinated disclosure, and catalogues how each pendant is exposed so a vendor can see exactly what to fix.

The single strongest public source for the comparison is the Omi app's own connector code, which doubles as a reverse engineering of each rival's protocol. Every "clear" verdict here is one confirmatory BLE sniff from airtight; the app proves the client never bonds, not that the peripheral would refuse an encrypted link.

## What it does

For any device you connect:

- reads battery, device information and the advertised codec with no authentication
- subscribes to the live microphone stream and reassembles the codec frames
- decodes Opus streams (Omi, Fieldy) to WAV in the browser; captures LC3 and AAC (Friend, Bee) as raw frames for offline decoding
- exports captured audio, raw frames and a metadata JSON

For an Omi specifically, where the full protocol is documented:

- downloads already-stored audio from the offline ring buffer (strictly read only, it never advances or clears the ring)
- fingerprints the running bootloader and compares it to the committed factory image, to show the firmware trusts a signing key whose private half is published in the vendor repo
- demonstrates the unauthenticated control writes (mute, haptic, gain, LED, rename, clock, and behind a confirm, power off and wipe)

Bee's one documented, reversible control (its `0xC006` mute command) is included because it is present in the reverse-engineered connector. I have not fabricated destructive opcodes for any device I could not verify from firmware.

## From reading to a full man-in-the-middle

The browser tool reads a device while its owner's phone is away. The next step is to sit in the middle of the link while the owner is still using it, and that runs on hardware: see [`takeover-poc/`](takeover-poc/). A single Seeed XIAO nRF52840 (about £10) occupies the real device, mirrors its entire GATT database, clones its advertised name and MAC, and impersonates it to the phone, then relays and rewrites traffic in both directions.

Everything there is proven against an Omi I own:

- a client connected to the clone, not the device, read the real codec identifier the implant had cached, and received 20 seconds of live microphone audio that decoded to valid Opus, with no vendor app involved;
- a write sent to the clone was forwarded to the real device, which honoured it (confirmed by the implant re-reading the real device);
- the clone carried the device's own MAC, so the client could not tell it from the real thing.

The same firmware is device-agnostic: it occupies whatever unencrypted wearable is nearest, so it is not an Omi tool. Against a device that encrypts its GATT or demands bonding it hits a wall, which is the point.

## The devices

The verdicts here are the browser tool's view, taken from the Omi app's own connector code. A fuller, source-by-source assessment of each device, including which ones encrypt or bond and so cannot be touched, and which remain genuinely unverified, is in [`takeover-poc/docs-evidence/`](takeover-poc/docs-evidence/) (four parts, the third a static teardown of the companion apps, the fourth the off-brand tier). In short: Omi and OpenGlass are confirmed open from their firmware, the same unbonded service, and OpenGlass streams camera images over it too; Plaud and Limitless are genuine encrypted or bonded ceilings; Humane and Rabbit are out for a duller reason (standalone devices with no phone link at all). Decompiling the companion apps then resolved three of the holdouts: Fieldy, the iFLYTEK P1 and Senstone all connect to an open, un-bonded GATT (none drives LE Secure Connections), and Fieldy's app even ships the stock ESP32 example service UUID whose default firmware is open. Only Bee stayed out of reach, its APK not being downloadable.

Worth being honest about the boundary. The clearest systemic case is a reused open reference design leaking by inheritance: Omi, its clones and the copy-paste ESP32 and Nordic sample firmware all ship an unbonded audio GATT by default. It is not "every cheap pendant". The branded budget tier (Anker's Soundcore Work, Raycon, Plaud) records to flash and syncs files rather than live-streaming, and the two largest shared firmware stacks (xiaozhi-esp32, ElatoAI) carry audio over Wi-Fi, not BLE. This attack is about the open-BLE-live-stream lineage, which is real and growing, not a claim about the whole market.

This is not a niche mistake. Missing authentication on a BLE GATT has assigned CVEs in shipping consumer audio hardware: the 2025 Airoha flaws (CVE-2025-20700, "missing authentication for GATT services") span 29 devices across ten vendors, letting a peer in range hijack the link and listen. Same failure class, different corner of the market.

| Device | Service UUID | Codec | Bonds? |
|---|---|---|---|
| Omi / Friend (BasedHardware) | `19b10000-e8f2-537e-4f6c-d104768a1214` | Opus 16 kHz | no |
| Fieldy (was Compass) | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` | Opus 16 kHz | no |
| friend.com Friend | `1a3fd0e7-b1f3-ac9e-2e49-b647b2c4f8da` | LC3 16 kHz | no |
| Bee | `03d5d5c4-a86c-11ee-9d89-8f2089a49e7e` | AAC | no |
| Plaud | `00001910-0000-1000-8000-00805f9b34fb` | Opus 16 kHz | no |
| Limitless (was Rewind) | `632de001-604c-446b-a80f-7963e950f3fb` | Opus | **yes, encrypted** |

UUIDs are taken from the Omi app's own connector classes. The in-page catalogue also lists the Pebble watches and the Pebble Index 01 ring for contrast: the watches enforce LE Secure Connections (Mode 1 Level 4), and the ring's link security is not publicly documented.

## Project layout

```
src/            the page: index.html, app.js (DOM + Web Bluetooth), lib.js (pure logic), assets/app.css
test/           node --test unit tests for the pure logic in lib.js
scripts/build.mjs   copies src into dist and vendors the design system
.github/workflows/  test, build and deploy to GitHub Pages
```

The pure protocol logic (device profiles, audio framers, ring-buffer parsing, WAV encoding, boot-identity comparison) lives in `src/lib.js` with no DOM or Web Bluetooth references, so it is unit tested directly.

## Developing

```
npm install        # fetches the @chrisns/design design system
npm test           # runs the unit tests with Node's built-in runner, no extra deps
npm run build      # produces dist/ with the design system vendored into assets/design/
npm run dev        # build, then serve dist/ at http://localhost:8000
```

The design system is pulled in as the [`@chrisns/design`](https://github.com/chrisns/design) dependency and copied into the build, so the deployed page carries no runtime CDN link and its version is pinned by the lockfile. Every push to `main` runs the tests, builds, and deploys to GitHub Pages. Web Bluetooth needs a Chromium browser on desktop or Android, served over `https://` (which Pages provides) or `localhost`.

Most of these pendants allow a single Bluetooth connection, so disconnect the vendor's phone app first.

## Scope and the law

This is a defensive and disclosure tool. Use it only on a device you own, or one you are explicitly authorised to test.

Web Bluetooth connects only to the single device you pick in the browser dialog; this is not a scanner and not a roaming tool. Connecting to, or pulling audio from, a device you do not own, or recording people without their consent, is unlawful in most jurisdictions. In the UK that is the Computer Misuse Act 1990 and the Investigatory Powers Act 2016. Do not point this at anyone else.

I will not extend this into anything that acts on devices other than your own.

## Licence

MIT. See [LICENSE](LICENSE).

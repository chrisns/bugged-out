# bugged out

A browser proof of concept showing that a cluster of AI recording pendants ship a Bluetooth Low Energy link with no required pairing, bonding or encryption. Any peer in radio range can read a device's metadata and pull its live microphone feed in the clear. One device in the set, Limitless, bonds and encrypts; this tool cannot touch it, which is the point of the comparison.

It runs entirely in the browser over [Web Bluetooth](https://developer.mozilla.org/en-US/docs/Web/API/Web_Bluetooth_API). Nothing is sent to a server.

**Live demo:** open `index.html` in desktop Chrome or Edge, over `https://`, `localhost` or `file://`.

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

## The devices

| Device | Service UUID | Codec | Bonds? |
|---|---|---|---|
| Omi / Friend (BasedHardware) | `19b10000-e8f2-537e-4f6c-d104768a1214` | Opus 16 kHz | no |
| Fieldy (was Compass) | `4fafc201-1fb5-459e-8fcc-c5c9c331914b` | Opus 16 kHz | no |
| friend.com Friend | `1a3fd0e7-b1f3-ac9e-2e49-b647b2c4f8da` | LC3 16 kHz | no |
| Bee | `03d5d5c4-a86c-11ee-9d89-8f2089a49e7e` | AAC | no |
| Plaud | `00001910-0000-1000-8000-00805f9b34fb` | Opus 16 kHz | no |
| Limitless (was Rewind) | `632de001-604c-446b-a80f-7963e950f3fb` | Opus | **yes, encrypted** |

UUIDs are taken from the Omi app's own connector classes.

## Running it

Web Bluetooth needs a Chromium browser (Chrome, Edge, Brave) on desktop or Android. It is not available in Safari or on iOS.

```
# any static server works, or just open the file directly
python3 -m http.server 8000
# then visit http://localhost:8000
```

Most of these pendants allow a single Bluetooth connection, so disconnect the vendor's phone app first. The design system is pulled from [chrisns/design](https://github.com/chrisns/design) over jsDelivr, so a first load needs a network connection.

## Scope and the law

This is a defensive and disclosure tool. Use it only on a device you own, or one you are explicitly authorised to test.

Web Bluetooth connects only to the single device you pick in the browser dialog; this is not a scanner and not a roaming tool. Connecting to, or pulling audio from, a device you do not own, or recording people without their consent, is unlawful in most jurisdictions. In the UK that is the Computer Misuse Act 1990 and the Investigatory Powers Act 2016. Do not point this at anyone else.

I will not extend this into anything that acts on devices other than your own.

## Licence

MIT. See [LICENSE](LICENSE).

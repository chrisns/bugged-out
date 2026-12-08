#!/usr/bin/env python3
"""Generate FEATURE-MATRIX.md from signatures.json + capabilities.json.

Two sources, so the counts stay honest as the catalogue grows:
  - signatures.json  -> GENERIC capabilities, derived from scope + audio_path
    (detect, occupy/take-over, live-audio intercept, file intercept, MITM relay).
  - capabilities.json -> the BESPOKE control surface we have actually mapped
    per device (buzz, mute, LED, power, set-clock, tag/mark, AI command,
    speaker/TTS, storage, OTA, factory reset).

Run:  python3 -I sentry/gen_feature_matrix.py
"""
import json, os

HERE = os.path.dirname(os.path.abspath(__file__))
SIG = os.path.join(HERE, "signatures.json")
CAP = os.path.join(HERE, "capabilities.json")
OUT = os.path.join(HERE, "..", "FEATURE-MATRIX.md")

SYM = {"proven": "✅", "char": "◐", "events": "◑", "likely": "◐?",
       "no": "—", "unknown": "·", "bonded": "🔒"}


def has_sig(x):
    return bool(x["service_uuids_128"] or x["service_uuids_16"]
                or x["name_patterns"] or x["mfg_company_ids"])


def main():
    data = json.load(open(SIG))
    devs = data["devices"]
    cap = json.load(open(CAP))

    detectable = [d for d in devs if has_sig(d)]
    detect_conf = [d for d in detectable if d["confirmed"]]
    in_scope = [d for d in devs if d["scope"] == "in_scope"]
    live = [d for d in in_scope if d["audio_path"] == "live_ble_notify"]
    filesync = [d for d in in_scope if d["audio_path"] == "file_sync_ble"]
    bonded = [d for d in devs if d["scope"] == "out_bonded"]
    notble = [d for d in devs if d["scope"] == "out_not_ble"]

    L = []
    w = L.append
    w("# Feature matrix: what the rig can do, and to how many devices")
    w("")
    w("Generated from [`sentry/signatures.json`](sentry/signatures.json) and")
    w("[`sentry/capabilities.json`](sentry/capabilities.json) by")
    w("[`sentry/gen_feature_matrix.py`](sentry/gen_feature_matrix.py). Do not edit by hand.")
    w("")
    w("Two kinds of capability. **Generic** ones (detect, occupy, intercept, MITM relay)")
    w("follow from the device's scope and audio path, so they scale across the catalogue")
    w("automatically. **Bespoke control** (buzz, mute, set clock, speaker injection, and")
    w("so on) needs characteristics reverse-engineered per device, so it is only as wide")
    w("as the protocols we have actually mapped from a primary source.")
    w("")
    w("## The numbers")
    w("")
    w("| Capability | Mechanism | Devices |")
    w("|---|---|---:|")
    w(f"| Catalogued | advertisement research | {len(devs)} |")
    w(f"| **Detect** (passive scan) | matched advertised signature | {len(detectable)} ({len(detect_conf)} confirmed) |")
    w(f"| **Occupy / take over** (force off-air from its own app) | hold the connection slot on an open device | {len(in_scope)} |")
    w(f"| **Intercept live audio** (pull the stream) | subscribe to notify on open GATT | {len(live)} |")
    w(f"| **Intercept stored audio** (pull recordings) | file-sync over open GATT | {len(filesync)} |")
    w(f"| **Full MITM** (clone + relay, land a frame on the victim app) | clone identity, relay notifications | {len(live)} |")
    w(f"| Detect-only (bonded / encrypted) | signature yes, GATT closed | {len(bonded)} |")
    w(f"| Detect-only (not a BLE-audio link) | Classic audio / USB / cellular | {len(notble)} |")
    w("")
    w("The MITM relay is **codec-agnostic**: it forwards opaque notification frames, so")
    w("it lands a frame on the victim app for all of the live-notify set even where we")
    w("cannot decode the codec. Browser *playback* is narrower (needs a decoder); see the")
    w("last section.")
    w("")
    w("## Generic capabilities, per in-scope device")
    w("")
    w("Every device below is in scope (open, unbonded GATT), so each can be occupied and,")
    w("where it streams live, intercepted and MITM'd. `live` = live BLE audio notify;")
    w("`file` = records locally and syncs files over BLE.")
    w("")
    w("| Device | Audio path | Occupy | Live intercept | File intercept | MITM relay | Confirmed |")
    w("|---|---|:--:|:--:|:--:|:--:|:--:|")
    for d in sorted(in_scope, key=lambda x: (x["audio_path"], x["name"])):
        ap = d["audio_path"]
        liv = "✅" if ap == "live_ble_notify" else "—"
        fil = "✅" if ap == "file_sync_ble" else "—"
        mitm = "✅" if ap == "live_ble_notify" else ("◐" if ap == "file_sync_ble" else "—")
        conf = "yes" if d["confirmed"] else "·"
        w(f"| {d['name']} | {ap} | ✅ | {liv} | {fil} | {mitm} | {conf} |")
    w("")
    w("## Bespoke control surface (what we have actually mapped)")
    w("")
    w("Occupy/intercept/MITM are generic; the actions below need per-device characteristics")
    w("decoded from firmware, an SDK or an app. Legend: ✅ fired on hardware, ◐ characteristic")
    w("present on an unauthenticated link (not yet fired), ◑ readable events, ◐? strongly")
    w("implied, — absent, · not researched, 🔒 bonded.")
    w("")
    cols = cap["columns"]
    head = {"occupy": "Occupy", "buzz": "Buzz", "led": "LED/flash", "mute": "Mute",
            "power": "Power off", "mic_gain": "Mic gain", "set_clock": "Set clock",
            "tag_mark": "Tag/mark", "ai_command": "AI cmd", "speaker_tts": "Speaker/TTS",
            "storage": "Storage", "ota": "OTA", "factory_reset": "Factory reset"}
    w("| Device (link) | " + " | ".join(head[c] for c in cols) + " |")
    w("|---|" + "|".join([":--:"] * len(cols)) + "|")
    for e in cap["capabilities"]:
        link = "🔒" if e.get("link") == "bonded" else "open"
        cells = [SYM.get(e.get(c, "unknown"), "·") for c in cols]
        w(f"| {e['device']} ({link}) | " + " | ".join(cells) + " |")
    w("")
    w("Sources for each row are in [`sentry/capabilities.json`](sentry/capabilities.json).")
    w("")
    if cap.get("highlights"):
        w("### Standout findings")
        w("")
        for h in cap["highlights"]:
            w(f"- {h}")
        w("")

    # Firmware flashing is the deepest write abuse; give it its own read.
    OTA_VERDICT = {
        "no": "blocked — no unsigned-firmware push (signed images, or no BLE OTA path)",
        "char": "achievable — unauthenticated OTA/DFU path on the link",
        "likely": "likely achievable — OTA path present, auth unconfirmed",
        "events": "n/a", "proven": "achievable", "unknown": "unknown — not researched",
    }
    w("### Firmware flashing (OTA/DFU), in depth")
    w("")
    w("Pushing new firmware is the deepest write abuse: it turns a recorder into")
    w("anything. The ceiling is **image signing, not the link** — an open transport is")
    w("harmless if the bootloader rejects unsigned images, and a signed-but-default-key")
    w("device is not. Verdicts below are per the sources in")
    w("[`capabilities.json`](sentry/capabilities.json); none is a live push.")
    w("")
    w("| Device (link) | Firmware-flash verdict |")
    w("|---|---|")
    for e in cap["capabilities"]:
        link = "bonded" if e.get("link") == "bonded" else "open"
        v = OTA_VERDICT.get(e.get("ota", "unknown"), "unknown")
        w(f"| {e['device']} ({link}) | {v} |")
    w("")
    w("The pattern: the one device that did OTA right (Omi: open SMP, RSA-2048 signed)")
    w("is safe from a firmware push; the open-SMP-no-auth devices (Fieldy) and the")
    w("ship-the-default-key devices (reSpeaker) are not, and arbitrary-code devices")
    w("(Brilliant Lua) do not even need an OTA path. Encryption-or-signing, again, is")
    w("the only thing that holds.")
    w("")
    w("## Does the audio reach the browser")
    w("")
    w("Two separate paths. The **served Web Bluetooth page** connects directly to a handful")
    w("of wired profiles and decodes **Opus** (Omi family and Fieldy) to playable audio;")
    w("LC3 (Friend) and AAC (Bee) frames arrive but the browser has no decoder. The **sentry")
    w("board's MITM relay** does not feed the browser at all: it lands frames on the victim")
    w("phone app, and the browser only sees the board's detection and status notifications")
    w("(now wall-clock timestamped, so the detection log is useful for working out when, and")
    w("from signal strength over time roughly where, a recording device was encountered).")
    w("")

    with open(OUT, "w") as f:
        f.write("\n".join(L) + "\n")
    print("wrote %s (%d devices, %d in-scope, %d live, %d mapped-control)"
          % (OUT, len(devs), len(in_scope), len(live), len(cap["capabilities"])))


if __name__ == "__main__":
    main()

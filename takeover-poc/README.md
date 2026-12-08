# takeover-poc — a generic BLE man-in-the-middle for unencrypted wearables

The parent project, [bugged out](../README.md), shows the passive half of the
problem: a browser reads an AI recording pendant over Bluetooth because the
device asks for no pairing, no bonding and no encryption. This directory is the
active half. It puts a full man-in-the-middle on a single Seeed XIAO nRF52840
(about £10 of hardware): the board occupies the real device, clones its identity
to a phone, and sits in the middle of the link, relaying and rewriting GATT
traffic in both directions.

The important claim is not about one pendant. It is that an entire class of
devices ships the same mistake, so one device-agnostic implant attacks all of
them. The Omi is the worked example because its firmware is open, so every claim
here can be checked against source rather than taken on trust. The technique
needs nothing specific to the Omi.

## The vulnerability class

A BLE peripheral that serves its GATT database without encryption, and never
requires LE Secure Connections pairing, has no way to tell its owner's phone
from anyone else's radio. Given that, an attacker in range can:

1. **occupy** it, by taking a connection slot whenever the real phone is not
   holding one (the phone is off, out of range, backgrounded, or the device is
   charging);
2. **read** its whole GATT database, including the live microphone stream;
3. **mirror** that database and **clone** the device's advertised name and MAC;
4. **impersonate** it, so the owner's phone connects to the implant instead of
   the real device;
5. **relay and inject** reads, writes and notifications between the two.

There is exactly one thing that stops this, and it is not obscurity, a custom
codec, or a vendor app: it is cryptography. A device that encrypts its GATT or
demands bonding cannot be mirrored without the pairing keys. That ceiling is
real and it is stated plainly throughout. Where a device sits inside the class,
it is wide open; where it sits outside, this rig cannot touch it. The parent
catalogue records which devices fall on which side, and
[`docs-evidence/`](docs-evidence/) collects the public evidence for devices I do
not own, established from firmware, app code and published protocol work rather
than from hardware I can hold.

## What the rig proves, end to end

Everything runs on one chip, built in four phases so each is independently
testable. All four are implemented in [`bugged-out-mitm/`](bugged-out-mitm/) and have been run
against a real Omi.

| Phase | Capability | Proof on hardware |
|---|---|---|
| 1 | Occupy the strongest unencrypted target and discover its full GATT | 8 services, 24 characteristics walked |
| 2 | Dynamically mirror that GATT, clone name + MAC, advertise the clone | a fresh client sees 6 services / 10 characteristics, byte-faithful to the real device |
| 3 | Subscribe to every notify characteristic and relay it verbatim (codec-agnostic) | live Opus audio forwarded through the clone |
| 4 | Cache reads at connect so the clone serves real values; forward phone writes to the target | the clone serves the real `audioCodec`; writes pass through |

The headline result: a victim client connected to the **clone** (not the real
device), read the codec identifier the implant had cached from the real Omi,
subscribed to the audio characteristic, and received live microphone audio that
decoded to valid Opus. No vendor app was involved at any point. The real device
never knew the victim existed; the victim never knew it was not talking to the
real device.

### Why the audio is bursty, and why that is the device, not the rig

The Omi's microphone is a T5838, an acoustic-activity-detection part. It sleeps
in silence and only produces PCM once sound at the mic crosses a hardware
threshold. The firmware adds a software gate on top
(`omi/firmware/omi/src/mic.c`): it streams only while the average absolute
sample amplitude stays at or above `CONFIG_OMI_VAD_ABS_THRESHOLD` (default 600,
about 1.8% of 16-bit full scale), and after `CONFIG_OMI_VAD_HOLD_MS` (default
3000 ms) below that it puts the mic back to sleep. So the stream comes in bursts
tied to real sound near the device, not as a constant feed. The relay forwards
whatever the device emits; when the device is quiet, there is simply nothing to
forward. To see a sustained capture, keep real sound on the pendant for the
whole window.

## The firmware

Three standalone Zephyr applications, each a self-contained nRF Connect SDK
app, plus the earlier radio-research firmware.

- **[`bugged-out-mitm/`](bugged-out-mitm/)** — the generic GATT-proxy man-in-the-middle
  described above, as a focused standalone app. It is where the four phases were
  first proven, and it is device-agnostic: it occupies the strongest advertiser
  carrying a 128-bit vendor service, so it lands on whatever unencrypted wearable
  is nearest. `bugged-out-sentry` below now carries this same pipeline as a
  runtime-selectable mode; this app stays as the minimal reference.
- **[`bugged-out-takeover/`](bugged-out-takeover/)** — an earlier, fixed-profile takeover:
  occupy, buzz, impersonate, and inject a prepared Opus clip. Kept as the
  simpler, single-purpose appliance.
- **[`bugged-out-sentry/`](bugged-out-sentry/)** — the one board that does
  everything, offence and defence on a single chip. It scans every advertisement
  and matches it against a signature table generated from
  [`sentry/signatures.json`](sentry/signatures.json) (the catalogued
  recording-device beacons), records each hit (address, name, RSSI, matched
  device, scope), and exposes a Sentry GATT so a phone or the
  [Web Bluetooth page](../src/index.html#sentry) gets live detections. From there
  it drives, on command, a **takeover** (occupy and hold the target off-air from its
  own app) or a **full MITM** (occupy, mirror the whole GATT, clone the target's
  identity onto a second BLE identity, advertise the impersonating clone, and relay
  its notifications): the complete [`bugged-out-mitm`](bugged-out-mitm/) pipeline,
  folded in as a mode you select at runtime. The signature table is the research in
  [`docs-evidence/`](docs-evidence/) made executable.

  **Once a device is held, the board does on-air everything the phone app can, read
  back and write, driven by what that firmware actually exposes** (discovered by
  characteristic UUID, not fixed handles, so it adapts across firmware versions). It
  reads the device's live levels (battery, codec, mic gain, LED, mute, name) and
  reports them over a Sentry INFO characteristic, and it writes: a latching **buzz**
  (one haptic pulse every ~1.2 s until stopped), **mute / unmute** (the mute
  characteristic on current firmware, or by zeroing mic gain on older builds that
  lack it), **LED off / on**, **mic gain**, **set clock** (to now, or to 1970 to
  wreck the recording timestamps), and **rename** where the device-name
  characteristic exists. The browser panel offers only what the held device has and
  labels the rest "not on this firmware".

  **You never lose the board while it is impersonating something.** The control
  advert and the clone each run as their own extended-advertising set, so a control
  link opened before the MITM stays live and keeps driving the board throughout. If
  that link is ever lost, a **USB console side-channel** is the guaranteed backstop:
  over the same CDC console, independent of any radio, `l` lists detected devices
  with an index, `s` prints the current mode and target, `m`/`t`/`b`/`r` run
  MITM / takeover / buzz / release against an index, `i` reads the held device's
  settings, `F`/`G` and `M`/`U` and `J`/`K` write LED / mute / mic-gain over the
  held link, and `T<epoch>` sets the board clock. The browser also sets the clock automatically on connect (command
  `0x06`), so the detection log is wall-clock timestamped: the board has no RTC,
  only uptime, and a real timestamp on each sighting is what lets you later
  correlate when (and, with signal strength over time, roughly where) a recording
  device was encountered. Stranding the board in a MITM
  with no BLE control and releasing it purely over USB is part of the bring-up test.
- **[`bugged-out-jammer/`](bugged-out-jammer/)** — a raw-radio broadband sweep jammer (no BLE
  stack). Documented as much for its negative result as its positive one: a
  single-radio sweep cannot break an established BLE connection, because the
  link frequency-hops across 37 channels and one radio covers one at a time, so
  roughly 97% of packets still get through and the supervision timeout never
  fires. Breaking a live link needs reactive, hop-synchronised jamming, which
  needs the connection's access address, which is visible only at connection
  setup. That is the honest limit of this hardware.
- **`fw/`** — the ButteRFly (WHAD) sniff/jam research firmware, a git submodule
  of the upstream project plus a patch to attempt 2M-PHY work. Superseded by the
  native Zephyr multi-role firmware above, which advertises reliably where the
  WHAD build did not. Retained for the radio experiments and their findings.

### Build

The three Zephyr apps build inside the NCS v2.7.0 toolchain for the
`xiao_ble` board:

```
bash bugged-out-mitm/build-fw.sh      # -> bugged-out-mitm/build/zephyr/zephyr.uf2 (+ .hex)
```

which wraps:

```
west build -b xiao_ble -p always -S cdc-acm-console -s bugged-out-mitm -d bugged-out-mitm/build
```

Each app carries a `boards/xiao_ble.overlay` that relinks the image to `0x1000`.
The board no longer has a SoftDevice (the earlier ButteRFly flashing wiped the
`0x1000`–`0x27000` region), so the Adafruit UF2 bootloader launches the
application directly at `0x1000` rather than the usual `0x27000`, and the overlay
reclaims the old SoftDevice region for code. CI builds all three apps in the
`ghcr.io/nrfconnect/sdk-nrf-toolchain:v2.7.0` container, packages
[`VictimBT.app`](#observing-the-attack), and attaches every artifact to a
GitHub Release on each push to `main`
([`.github/workflows/takeover-poc.yml`](../.github/workflows/takeover-poc.yml)).

`bugged-out-mitm` ships with `DIAG_RANDOM_CLONE` set to `1` in `src/main.c`: the clone
takes a fresh random address, which is convenient for verifying against a test
host without fighting a stale per-MAC GATT cache. For a real impersonation,
where the victim's phone must auto-reconnect to the clone, set it to `0` so the
clone takes the target's own MAC.

### Flash

No buttons, no drag-and-drop. [`touchflash.py`](touchflash.py) opens the console
port at 1200 baud, which the firmware treats as a request to reboot into the
UF2 bootloader (`bootloader_touch_thread`), then copies the new image:

```
.venv/bin/python touchflash.py /dev/cu.usbmodem1103 bugged-out-mitm/build/zephyr/zephyr.uf2
```

The console and log port is the **second** CDC interface of each board's pair
(for board 1, `/dev/cu.usbmodem1103`). A plain double-tap of the reset button
still works if you prefer the manual route.

### Observing the attack

macOS kills command-line Python the instant it touches Bluetooth (no
`NSBluetoothAlwaysUsageDescription`), so the victim client runs inside
**`VictimBT.app`**, a small signed bundle that carries the Bluetooth entitlement;
the child Python inherits the grant. It is a one-shot launcher: it reads its
arguments from `victim_cmd.txt`, runs [`victim.py`](victim.py) once, appends to
`victim_app.log`, and exits. Relaunch it for each run.

```
printf -- '--scan-secs 6 --name Omi capture --secs 60\n' > victim_cmd.txt
open VictimBT.app
```

`victim.py` can `scan`, `read` settings back, list `services`, `capture` and
reassemble the audio stream, or `hold`/`loop` a connection to act as the
legitimate central. [`decode_frames.py`](decode_frames.py) turns captured frames
into a WAV for verification (note: libopus always emits 48 kHz, so the WAV header
is written at the decoder's real rate).

The implant reports its state over the same console port once every five
seconds, for example:

```
state: target=held svcs=8 chars=24 mirror=1(attrs=30 ok=6 fail=0) phone=yes relay=4 subs fwd=24 drop=0
  relay rx=167508 fwd=24 drop=0  cached=8  phone_wr=0  target_mtu=247
```

`rx` counts notifications pulled from the target; `fwd` counts those forwarded to
the victim; `cached` is the number of readable characteristics pre-read at
connect; `target_mtu` confirms the ATT MTU was raised (a Zephyr central does not
auto-exchange it, and the audio producer sizes its fragments by it).

## Scope, ethics and the law

This is a defensive and disclosure tool. I run it only against a device I own and
my own sessions. The point is to show a vendor exactly what an attacker can do so
they encrypt the link, which is the one fix that works.

Connecting to, pulling audio from, or sending commands to a device you do not
own, or recording people without their consent, is unlawful in most
jurisdictions. In the UK that is the Computer Misuse Act 1990 and the
Investigatory Powers Act 2016. Do not point this at anyone else. I will not
extend it into anything that acts on devices other than your own.

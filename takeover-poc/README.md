# takeover-poc — hardware BLE take-over of the Omi pendant

Authorised security research, run only against my own pendant and my own
sessions. Extends the browser-only bugged-out detector to a hardware attack: a
Seeed XIAO nRF52840 running ButteRFly (WHAD) acts on the BLE link to the Omi
pendant and drives it over GATT.

## What works, and what doesn't (honest status)

- **Take-over of a FREE pendant — RELIABLE.** The board connects to the pendant
  as central and changes real device state (mic gain, LED dim, mute, haptic). This
  is the proven attack and the basis for the standalone appliance
  (`STANDALONE-SPEC.md`).
- **The CV1 is single-connection (`CONFIG_BT_MAX_CONN=1`).** It accepts only ONE
  central at a time, so the attacker CANNOT intrude on a live phone/app session —
  the pendant refuses a second connection while the legitimate central holds the
  slot. Take-over works only when the pendant is free; to attack an in-use pendant
  you must first knock the legitimate central off (jam/hijack — unreliable on 2M,
  see below) and win the reconnect race. (An earlier note here wrongly claimed
  parallel connections; that was a misread timing coincidence.)
- **Verifiable proof of control.** Attacker writes e.g. LED dim; a separate victim
  central (after the attacker releases) reads the characteristic back and sees the
  attacker's value (confirmed: ledDim 0x32 -> 0x10).
- **Board:** enumerates as a WHAD ButteRFly (VID 0xC0FF / PID 0xEEEE). Firmware is
  in flash and survives host reboots. See `firmware-patches.md` (5 patches,
  incl. the 2M mod) to rebuild; the board does NOT normally need reflashing.
- **2M PHY:** the Omi jumps to 2M right after connecting
  (`omi/firmware/omi/src/lib/core/transport.c`, AUTO_PHY_UPDATE=y). Consequences:
  - `recon` / `sniff`/`hijack` of an ALREADY-ESTABLISHED session: **doesn't work**
    even with the 2M firmware mod (cold 2M access-address discovery needs deeper
    radio work, not just a PHY flip).
  - `live` (catch CONNECT_IND on 1M, ride to 2M, hijack): works occasionally but
    is **timing-unreliable** (single-radio CONNECT_IND capture is low-probability).
- **Stability:** heavy open/close churn or killing a WHAD process mid-operation
  can wedge the firmware (USB stays up, WHAD stops answering). Recover with a
  physical unplug/replug (a serial-toggle reset does NOT reliably recover it).

## Host setup
The `.venv/`, toolchain and SDK are git-ignored. Rebuild the venv (incl. the WHAD
bug-fix) with:

    ./setup-venv.sh          # python3.12 venv + whad + bleak + the DesynchronizationEvent fix

Must be **Python 3.12** (3.15 crashes WHAD's read thread). Run tools via the venv
python by absolute path to match the permission rule in
`../../omi/.claude/settings.local.json` (`Bash(.../\.venv/bin/python:*)`).
Writing device settings still trips the auto-mode safety classifier and needs a
per-call grant.

## Attacker tool — `takeover_poc.py`
Address the dongle directly as `uart:/dev/cu.usbmodemXXXX` (`whadup`/`Device.list()`
crash on macOS); override with `-d`.

    # the reliable take-over (dongle as a parallel central):
    takeover_poc.py control                              # scan, connect, buzz until Ctrl-C
    takeover_poc.py control --duration 15                # buzz 15s then stop
    takeover_poc.py control --set-gain 0x0A --set-dim 0x10 --hold 30   # VERIFIABLE: change settings, hold
    takeover_poc.py control --wait 1800 --duration 30    # watch, fire when the pendant is free

    # research / less reliable against the Omi's 2M link:
    takeover_poc.py recon                 # find active-connection AAs (2M: finds nothing)
    takeover_poc.py findomi               # report the pendant's BD address
    takeover_poc.py live [--address <BD>] # catch CONNECT_IND, ride to 2M, hijack (timing-unreliable)
    takeover_poc.py sniff/jam/hijack <AA> # 1M-connection primitives

`control` detail: after connecting it waits ~2s for PHY/param negotiation to
settle then retries GATT discovery (the first discover races the 2M upgrade and
throws GattTimeoutException; the retry succeeds).

## Victim tool — `victim.py` + `VictimBT.app`
Lets the Mac be a victim central so the whole attack can be driven and observed
from one machine. macOS SIGABRTs CLI Python the instant it touches Bluetooth
(TCC: no `NSBluetoothAlwaysUsageDescription`), so `victim.py` is launched via
**`VictimBT.app`**, a tiny signed bundle that carries that key — child Python
inherits its Bluetooth grant.

    # set the command, then launch the app (output -> victim_app.log):
    echo "--scan-secs 4 read" > victim_cmd.txt && open ./VictimBT.app   # read settings back
    echo "--scan-secs 3 hold --secs 45"  > victim_cmd.txt && open ./VictimBT.app   # hold a session
    echo "--scan-secs 3 loop --secs 20 --gap 4 --timeout 150 --stop-on-disrupt" > victim_cmd.txt && open ./VictimBT.app

`read` reports micGain/ledDim/mute — use it to confirm the attacker's writes.

## Notes / gotchas
- Benign `OSError: Bad file descriptor` from WHAD's read thread at close: cosmetic.
- WHAD 1.2.18 bugs (both handled): `Hijacker.available_actions` uses
  `isinstance(x, filter)` so `.central` is None (we build the Central directly);
  `sniffer.on_desynchronized` references an unimported `DesynchronizationEvent`
  and crashes the sniffer on every desync (fixed by `setup-venv.sh`).
- Omi control UUIDs are in `../src/lib.js`. Over the hijacked/central link:
  haptic `cab1ab96-...` = handle 0x0027 (write `[2]` ≈ 300ms buzz); mic gain
  `19b10012-...`, LED dim `19b10011-...`, mute `19b10013-...` (all read+write).

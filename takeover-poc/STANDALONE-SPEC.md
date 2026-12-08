# Standalone attack-board spec (bake-in phase)

Goal: power the XIAO from a battery (no Mac) and have it run autonomously.

## Full attack behaviour (from Chris, 2026-12-03)
The board autonomously, in parallel:
1. Find a matching pendant in range.
2. **Occupy it**: connect to the real pendant as a central. The CV1 is
   single-connection (CONFIG_BT_MAX_CONN=1), so holding its one slot forces it
   off the air (stops advertising / can't serve the phone) = forced disconnect.
3. **Buzz it constantly** over that held connection (haptic 0x02 -> handle 0x0028).
4. **Impersonate** the pendant: advertise as "Omi" + Omi audio service so the
   phone, unable to reach the real one, connects to us instead.
5. **Feed our own audio**: stream a pre-recorded clip (Opus 16 kHz, CODEC_ID 21)
   over the spoofed audioData char (19b10001) in Omi framing, as if live.
Stretch: MITM - relay the real pendant's live audio to the phone, listen, alter.

### KEY ARCHITECTURE CONSTRAINT
Steps 2-3 need the board as a BLE **central**; steps 4-5 need it as a
**peripheral** - simultaneously. ButteRFly/WHAD runs one role at a time, so the
robust build is **two radios** (two XIAO dongles: one occupies+buzzes, one
impersonates) or a custom concurrent multi-role firmware on one nRF52840.
Proven 2026-12-03: the impersonator advertises + serves the Omi audio service and
streams framed notifications a victim reassembles (230 frames); BUT a victim
picks the REAL pendant when it is available, so step 2 (occupying/removing it) is
prerequisite. Also shown: a central reads the pendant's live Opus audio (the
interception primitive for the MITM stretch).

## Earlier/simpler behaviour loop
1. Scan for an Omi pendant in range.
2. On finding one: take control and make it buzz (haptic).
3. "Catch + release": seize the pendant, prove control (buzz), then let it go.
4. Repeat: if still in range of the same or a different pendant, do it again.

## LED status (on-board RGB: Red P0.26, Green P0.30, Blue P0.06, active-low)
Give visible status for each phase, e.g. (to finalise):
- scanning / idle            -> slow blue pulse
- pendant found / connecting -> green
- buzzing (control proven)   -> red (or green+red)
- releasing / cooldown       -> brief off, then back to scanning
LEDs must be driven in firmware (the host cannot drive them during WHAD ops).

## Architecture note
- Central-takeover behaviour (find -> connect -> buzz -> release -> repeat) is a
  standalone BLE-central app and is very achievable off-grid.
- Disrupting a LIVE phone/browser session (jam/hijack a 2M link) is the hard part:
  the orchestration lives in WHAD on the host today. Prove it tethered first
  (2M ButteRFly mod), then port the proven radio sequences into the standalone app.
- The Omi forces 2M PHY after connecting (see firmware-patches.md / README).

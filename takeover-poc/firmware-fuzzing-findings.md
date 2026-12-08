# Omi CV1 firmware — BLE-reachable memory-corruption audit

Scope: every writable GATT characteristic and anything an attacker-controlled ATT
write length/value reaches. Threat model: a single connected BLE central with
arbitrary writes (attacker-chosen `len`, `value`, `offset`). Read + static analysis
only; no firmware modified.

Firmware root: `/Users/cns/httpdocs/omi/omi/firmware/omi/src`

---

## Writable GATT characteristic inventory

| UUID | Char | Handler | Verdict |
|---|---|---|---|
| `19B10012` speaker audio data | `audio_data_write_handler` -> `speak()` | **BUG — unbounded OOB write** (config-gated, see #1) |
| `19B10011` LED dim ratio | `settings_dim_ratio_write_handler` | clean (`len != 1` rejected) |
| `19B10012` mic gain (settings svc) | `settings_mic_gain_write_handler` | clean (`len != 1` rejected) |
| `19B10015` mute | `settings_mute_write_handler` -> `capture_mute_gatt_write` | clean (`len != 1`, `offset != 0` rejected) |
| `19B10016` power control | `settings_power_control_write_handler` -> `power_control_gatt_write` | clean (`len != 1`, `offset != 0`, value whitelist) |
| `19B10014` device name | `settings_device_name_write_handler` | clean (bounded, see #cleared) |
| `19B10031` time sync write | `time_sync_write_handler` | clean (`len != 4` rejected) |
| storage write (`storage.c`) | `storage_write_handler` | ruled out by prior audit; notify buffers re-checked, clean |
| audio data / format / accel / button / features / charging / diagnostics / recovery / boot-id | read/notify only | not writable |

No other `BT_GATT_CHRC_WRITE` / `BT_GATT_PERM_WRITE` attributes exist in the tree
(`accel.c`, `button.c`, `nfc.c`, `haptic.c` expose no writable chars; haptic has no GATT).

---

## #1 (HIGH, but config-gated) — Unbounded OOB write in `speak()` via the speaker audio characteristic

- **File:** `lib/core/speaker.c:140-193` (`speak()`), reached from
  `lib/core/transport.c:777-788` (`audio_data_write_handler`), characteristic
  registered at `transport.c:242-247` (`audio_characteristic_speaker_uuid`,
  `BT_GATT_CHRC_WRITE | BT_GATT_PERM_WRITE`).
- **Attacker input:** raw ATT writes to the speaker characteristic. Both the write
  length and every byte are attacker-chosen. No length validation whatsoever in the
  handler or in `speak()`.
- **Buffer / bound violated:** `rx_buffer` is a single `MAX_BLOCK_SIZE = 10000`-byte
  slab block (`speaker.c:17,28,122`) = 5000 `int16_t`. `ptr2` walks it with
  `*ptr2++` and is **never bounded** against `rx_buffer + MAX_BLOCK_SIZE`.

  Mechanics:
  - Stage 1: a 4-byte write sets `current_length = ((uint32_t*)buf)[0]`
    (truncated into the `uint16_t current_length`, so up to 65535) and resets
    `ptr2 = rx_buffer` (`speaker.c:144-149`).
  - Every subsequent write (`len != 4`): while `current_length > PACKET_SIZE(400)`
    it runs `for (i=0; i < len/2; i++){ *ptr2++ = buf[i]; *ptr2++ = buf[i]; }`
    (`speaker.c:156-159`). Each call writes `2*(len/2)` `int16_t` =
    up to `2*len` **bytes** and advances `ptr2` by that much, but only decrements
    the loop-gate `current_length` by a fixed 400 per call. `ptr2` is cumulative
    across writes and never reset until the next stage-1.
- **Why exploitable:** set `current_length` to e.g. 60000 (one 4-byte write), then
  stream ATT writes. With a negotiated MTU the payload per write can be a few
  hundred bytes; after a cumulative ~5000 input bytes (~a dozen writes) `ptr2`
  passes the end of `rx_buffer` and keeps writing — first into the adjacent slab
  block `buzz_buffer`, then past the slab into neighbouring RAM. The written values
  are fully attacker-controlled (each input `int16_t` stored twice). This is a
  linear, contiguous, attacker-controlled-content OOB write: a classic
  memory-corruption / potential-RCE primitive, and trivially a crash. The gate stays
  open for `current_length/400` iterations, far more than needed.
- **Audio injection?** No. `rx_buffer` is the I2S *playback* buffer, not the SD
  audio ring (`sd_ring_write_record` is the only writer of the store, from the mic
  pipeline). So this corrupts memory / can brick or RCE the device, but does **not**
  directly plant a fabricated recording into the sync store.
- **Concrete trigger:**
  1. Write 4 bytes `60 EA 00 00` (little-endian 60000) -> `current_length=60000`, `ptr2=rx_buffer`.
  2. Repeatedly write ~240-byte buffers of attacker bytes. Each advances `ptr2` ~480
     bytes. After ~22 writes (~5280 bytes) writes land beyond the 10000-byte block.
     Continue to reach arbitrary distance past the slab.
- **Missing check:** there is no `if ((uint8_t*)ptr2 + 2*len > (uint8_t*)rx_buffer + MAX_BLOCK_SIZE)` guard,
  and `speak()`/the handler never validate `len`.

### CRITICAL CAVEAT — not reachable in the stock build
`CONFIG_OMI_ENABLE_SPEAKER` is **`n`** in `omi.conf:228`, and the Kconfig default is
`n` (`Kconfig:29`). No in-tree board/overlay/variant sets it to `y` (grep for
`ENABLE_SPEAKER=y` returns nothing). The speaker characteristic is `#ifdef
CONFIG_OMI_ENABLE_SPEAKER` (`transport.c:241`), so on the shipped CV1 firmware this
characteristic is **not present/advertised and the bug is not reachable over BLE.**
It becomes a critical remotely-triggerable OOB write only if the owner builds with
the speaker enabled. Reported because it is the single real memory-corruption bug on
the writable surface and the code ships in-tree; verify against the actual flashed
image's config before weaponising.

---

## Cleared — "no bug here" notes per writable characteristic

- **Device name `19B10014`** (`transport.c:903-939`): `offset != 0` rejected;
  `len > MAX_DEVICE_NAME_PAYLOAD_LEN(25)` rejected; embedded NUL rejected via
  `memchr`. Buffer is `new_name[MAX_DEVICE_NAME_LEN(26)]`; worst case `len=25` ->
  `memcpy` 25 bytes then `new_name[25]='\0'` (index 25 is the last valid slot). No
  off-by-one. `apply_advertising_name` snapshot (`transport.c:634-636`) is an
  equal-size `memcpy(snapshot, adv_device_name, sizeof(snapshot))`. Clean.
- **Dim ratio `19B10011`, mic gain `19B10012`:** strict `len != 1` reject, value
  clamped. Clean.
- **Mute `19B10015` / power control `19B10016`** (`capture_mute_gatt.h`,
  `power_control_gatt.h`): `offset != 0` and `len != 1` rejected; power command is
  value-whitelisted. Clean.
- **Time sync write `19B10031`** (`transport.c:371-400`): `len != sizeof(uint32_t)`
  rejected before the `memcpy(&epoch_s, buf, 4)`. Clean.
- **Features `19B10021`:** read-only. Diagnostics `19B10041`, recovery `19B10042`,
  boot-id `19B10043`: read-only; read handlers reject `offset > SIZE`, index via
  `bt_conn_index()` with an `>= ARRAY_SIZE()` guard, and copy from a fixed-size cache
  before handing to `bt_gatt_attr_read` (which re-clamps). `CONFIG_BT_EATT` is
  `BUILD_ASSERT`-forbidden so the per-conn cache is single-bearer-safe. Clean.
- **`conn_param_requests[CONFIG_BT_MAX_CONN]`** (`transport.c:157`): only indexed by
  `bt_conn_index()` with an `>= ARRAY_SIZE` guard (`transport.c:1319`); not indexed by
  attacker payload. Clean.
- **Storage notify/worker buffers** (permitted re-check): `control_notify_buf[41]`
  (`storage.c:116,58`); the largest producer is the INFO frame writing `ring_id` at
  `+33` (8 bytes) = bytes [33..40], exactly 41, matching `STORAGE_INFO_LEN=41` with a
  `BUILD_ASSERT` that the value fits. `data_notify_buf` memcpy at `storage.c:740-743`
  copies `payload` after a prior clamp; `cmd.data[17]` fill at `storage.c:839` is
  `MIN(len, sizeof(cmd.data))`-bounded. No overflow in the notify path.

---

## Largest remaining attacker surface (out of this audit's read-scope): SMP / MCUMGR BT OTA DFU

`omi.conf:36` sets `CONFIG_NCS_SAMPLE_MCUMGR_BT_OTA_DFU=y`, so the device exposes the
**SMP service over BLE** — an attacker-writable characteristic carrying CBOR-framed
image-upload commands. The SMP transport, CBOR decoder and `img_mgmt` upload/flash
logic are **upstream Zephyr/NCS library code, not in this repo's `src/`**, so they are
outside this audit (which was scoped to the in-tree GATT handlers). This is by far the
biggest memory-corruption surface on the device and is worth a separate, dedicated
review of the pinned NCS version (`img_mgmt_upload`, the CBOR/zcbor decoders, SMP
reassembly) for known CVEs and length/offset bugs.

The one piece of this path that **is** in-tree — the DFU event hook
`dfu_event()` at `safe_mode.c:352-407` (registered `safe_mode.c:415`) — is clean: it
validates `check && data_size == sizeof(*check) && check->req && check->action`
(`safe_mode.c:370`) before any dereference, only *reads* `area_id`/`image`, and performs
no attacker-length copy or write. No bug in the hook itself.

## Host fuzz harness

Not built. The only memory-corruption finding (`speak()`) is not a pure parser — it
depends on persistent module state (`ptr2`, `current_length`) and I2S/slab calls, so
it is a code-reading finding, not a fuzzing one. The pure parsing/handler functions
that *are* host-compilable (settings length checks, storage command parser, time
sync) were all found correctly length-guarded by inspection, so a random harness over
them would only confirm the negative. If desired, the highest-value harness target is
`speak()` with `rx_buffer`/`buzz_buffer` replaced by guard-page-bounded allocations and
`i2s_*` stubbed — an ASan run would flag the `ptr2` overflow on the second write after
a large `current_length`.

## Bottom line
On the **stock CV1 firmware** I found **no reachable BLE memory-corruption primitive**:
every writable characteristic present in the default build is correctly length- and
offset-checked, and the storage path (already cleared) plus its notify buffers hold up.
The one real OOB-write bug (`speak()`) is compiled out by `CONFIG_OMI_ENABLE_SPEAKER=n`.
No audio-injection-into-store primitive was found on the writable surface.

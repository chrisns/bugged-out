// bugged out — pure logic, no DOM or Web Bluetooth so it can be unit tested in node.
// UUIDs are lifted from the Omi app's own connector classes
// (app/lib/services/devices/models.dart and connectors/*.dart).

export const OMI = s => `19b1${s}-e8f2-537e-4f6c-d104768a1214`;

export const SIG = {
  batt: '0000180f-0000-1000-8000-00805f9b34fb', battLvl: '00002a19-0000-1000-8000-00805f9b34fb',
  dis: '0000180a-0000-1000-8000-00805f9b34fb',
  mfg: '00002a29-0000-1000-8000-00805f9b34fb', model: '00002a24-0000-1000-8000-00805f9b34fb',
  fw: '00002a26-0000-1000-8000-00805f9b34fb', hw: '00002a27-0000-1000-8000-00805f9b34fb',
};

export const OMI_SVC = { audio: OMI('0000'), settings: OMI('0010'), features: OMI('0020'), timesync: OMI('0030'), diag: OMI('0040') };
export const OMI_CH = {
  audioData: OMI('0001'), audioCodec: OMI('0002'), ledDim: OMI('0011'), micGain: OMI('0012'),
  charging: OMI('0013'), devName: OMI('0014'), mute: OMI('0015'), power: OMI('0016'),
  features: OMI('0021'), clockWrite: OMI('0031'), timeRead: OMI('0032'),
  diag: OMI('0041'), recovery: OMI('0042'), bootId: OMI('0043'),
};
export const HAPTIC_SVC = 'cab1ab95-2ea5-4f4d-bb56-874b72cfc984';
export const HAPTIC_CH = 'cab1ab96-2ea5-4f4d-bb56-874b72cfc984';
export const STORAGE_SVC = '30295780-4301-eabd-2904-2849adfeae43';
export const STORAGE_CTRL = '30295781-4301-eabd-2904-2849adfeae43';
export const STORAGE_DATA = '30295782-4301-eabd-2904-2849adfeae43';

const GH = 'https://github.com/BasedHardware/omi/blob/main/app/lib/services/devices/connectors/';

// Devices this tool can actually connect to over Web Bluetooth.
export const PROFILES = [
  { key: 'omi', label: 'Omi / Friend (BasedHardware)', service: OMI_SVC.audio, audio: OMI_CH.audioData,
    codec: 'Opus 16 kHz', codecKind: 'opus', framer: 'omi', bond: false, decode: true,
    names: ['Omi', 'Friend'], vendor: 'https://www.omi.me', src: GH + 'omi_connection.dart',
    exposure: 'Live + stored audio, metadata, unauthenticated control' },
  { key: 'fieldy', label: 'Fieldy (was Compass)', service: '4fafc201-1fb5-459e-8fcc-c5c9c331914b',
    audio: '82a48422-3ca9-4156-ae67-4170f58666e0', codec: 'Opus 16 kHz', codecKind: 'opus', framer: 'fieldy',
    bond: false, decode: true, names: ['Fieldy', 'Compass'], vendor: 'https://www.fieldy.com', src: GH + 'fieldy_connection.dart',
    exposure: 'Live audio in the clear; six 40-byte Opus frames per notification' },
  { key: 'friend', label: 'friend.com Friend (Avi Schiffmann)', service: '1a3fd0e7-b1f3-ac9e-2e49-b647b2c4f8da',
    audio: '01000000-1111-1111-1111-111111111111', codec: 'LC3 16 kHz', codecKind: 'lc3', framer: 'friend',
    bond: false, decode: false, names: ['Friend'], vendor: 'https://friend.com', src: GH + 'friend_pendant_connection.dart',
    exposure: 'Raw LC3 audio; 3 frames + 5-byte footer per 95-byte packet' },
  { key: 'bee', label: 'Bee (Bee Computer)', service: '03d5d5c4-a86c-11ee-9d89-8f2089a49e7e',
    audio: 'b189a505-a86c-11ee-a5fb-8f2089a49e7e', control: '05e1f93c-d8d0-5ed8-dd88-379e4c1a3e3e',
    codec: 'AAC', codecKind: 'aac', framer: 'bee', bond: false, decode: false, names: ['Bee'],
    vendor: 'https://www.bee.computer', src: GH + 'bee_connection.dart',
    exposure: 'Live AAC audio; command channel (mute 0xC006, battery 0xC00F) unauthenticated' },
  { key: 'plaud', label: 'Plaud', service: '00001910-0000-1000-8000-00805f9b34fb',
    audio: '00002bb0-0000-1000-8000-00805f9b34fb', control: '00002bb1-0000-1000-8000-00805f9b34fb',
    codec: 'Opus 16 kHz', codecKind: 'opus', framer: 'plaud', bond: false, decode: false, names: ['Plaud', 'PLAUD'],
    vendor: 'https://www.plaud.ai', src: GH + 'plaud_connection.dart',
    exposure: 'Command/sync oriented; records locally, syncs on demand, link still unbonded' },
  { key: 'limitless', label: 'Limitless (was Rewind)', service: '632de001-604c-446b-a80f-7963e950f3fb',
    audio: '632de003-604c-446b-a80f-7963e950f3fb', control: '632de002-604c-446b-a80f-7963e950f3fb',
    codec: 'Opus (protobuf)', codecKind: 'opus', framer: 'limitless', bond: true, decode: false, names: ['Limitless'],
    vendor: 'https://www.limitless.ai/privacy', src: GH + 'limitless_connection.dart',
    exposure: 'Bonds and encrypts (Apple AccessorySetupKit). This tool cannot pull its audio.' },
];

// Comparison-only rows. Not connectable here; shown in the catalogue to frame the contrast.
export const CATALOGUE_EXTRA = [
  { label: 'Pebble 2 Duo / Time 2 (Core Devices)', service: 'NimBLE, per PebbleOS source', codec: 'n/a (dictation)',
    bond: true, verdict: 'secure', vendor: 'https://github.com/coredevices/PebbleOS',
    src: 'https://github.com/coredevices/PebbleOS/blob/main/subsys/bluetooth/Kconfig.defconfig',
    exposure: 'LE Secure Connections only, Mode 1 Level 4, MITM numeric comparison, encrypted GATT. The done-right baseline.' },
  { label: 'Pebble Index 01 ring (Core Devices)', service: 'undocumented', codec: 'voice note (button)',
    bond: null, verdict: 'unknown', vendor: 'https://techcrunch.com/2025/12/09/pebbles-founder-introduces-a-75-ai-smart-ring-for-recording-brief-notes-with-a-press-of-a-button/',
    src: '', exposure: 'Button-triggered recorder. Link security not publicly documented; needs firmware or a live sniff.' },
];

export const ALL_SERVICES = PROFILES.map(p => p.service);
export const ALL_NAMES = [...new Set(PROFILES.flatMap(p => p.names))];

// Verified Omi constants (from the firmware audit).
export const TRUSTED_KEY_SHA = 'fc5701dc6135e1323847bdc40f04d2e5bee5833b23c29f93593d00018cfa9994';
export const FACTORY_BOOT_DIGEST = 'c80cf2fd68b67328c9c7692391a21f87630b266698c2ae9e251967f3e43da086';

// Ring protocol opcodes.
export const CMD_INFO = 0x10, CMD_READ = 0x11, CMD_STOP = 0x03, CMD_CLEAR = 0x13;
export const N_INFO = 0x02, N_DATA = 0x03, N_DONE = 0x04, N_BEGIN = 0x05;
export const RECORD_SIZE = 444, TS_BYTES = 4;

export const hex = b => [...b].map(x => x.toString(16).padStart(2, '0')).join('');

// Match a connectable profile from a list of primary-service UUIDs (lowercased).
export function matchProfile(serviceUuids) {
  const set = new Set((serviceUuids || []).map(s => String(s).toLowerCase()));
  return PROFILES.find(p => set.has(p.service.toLowerCase())) || null;
}

// Audio framers. Each takes one BLE notification (Uint8Array) and returns an
// array of completed codec frames. The stateful ones are bound to a per-capture
// state object (`this`) by the caller.
export const FRAMERS = {
  omi(raw) {
    if (raw.length <= 3) return [];
    const index = raw[2], payload = raw.slice(3), out = [];
    if (index === 0) { if (this.cur) out.push(this.cur); this.cur = payload; }
    else if (this.cur) { const m = new Uint8Array(this.cur.length + payload.length); m.set(this.cur); m.set(payload, this.cur.length); this.cur = m; }
    return out;
  },
  omiFlush() { const c = this.cur; this.cur = null; return c ? [c] : []; },
  fieldy(raw) { const out = []; for (let o = 0; o + 40 <= raw.length; o += 40) out.push(raw.slice(o, o + 40)); return out; },
  friend(raw) { const out = []; const data = raw.subarray(0, Math.min(90, raw.length)); for (let i = 0; i + 30 <= data.length; i += 30) out.push(data.slice(i, i + 30)); return out; },
  bee(raw) {
    this.buf = this.buf || []; for (const x of raw) this.buf.push(x); const out = [];
    while (this.buf.length >= 7) {
      if (this.buf[0] !== 0xFF || (this.buf[1] & 0xF0) !== 0xF0) { this.buf.shift(); continue; }
      const len = ((this.buf[3] & 0x03) << 11) | (this.buf[4] << 3) | ((this.buf[5] & 0xE0) >> 5);
      if (len < 7 || len > 4096) { this.buf.shift(); continue; }
      if (this.buf.length < len) break;
      out.push(Uint8Array.from(this.buf.splice(0, len)));
    }
    return out;
  },
  plaud(raw) { return raw.length ? [raw] : []; },
  limitless(raw) { return raw.length ? [raw] : []; },
};

// Mirrors app/lib/services/devices/ring_protocol.dart parseAudioPayload:
// a [size][frame] stream inside each stored record.
export function parseAudioPayload(audio) {
  const frames = []; let off = 0;
  while (off < audio.length - 1) {
    const size = audio[off];
    if (size === 0) { off += 1; continue; }
    if (off + 1 + size >= audio.length) break;
    frames.push(audio.slice(off + 1, off + 1 + size));
    off += size + 1;
  }
  return frames;
}

// Parse a RING_INFO notification (opcode 0x02) into its fields.
export function parseRingInfo(v) {
  if (!v.length || v[0] !== N_INFO) return null;
  const dv = new DataView(v.buffer, v.byteOffset, v.byteLength);
  const readSeq = Number(dv.getBigUint64(1)), writeSeq = Number(dv.getBigUint64(9));
  const capacity = dv.getUint32(17), dropped = Number(dv.getBigUint64(21));
  const ringId = v.length >= 41 ? dv.getBigUint64(33).toString() : 'n/a';
  return { readSeq, writeSeq, unread: Math.max(0, writeSeq - readSeq), capacity, dropped, ringId };
}

// Parse a boot-identity read (>=44 bytes) and compare its digest to the factory image.
export function parseBootIdentity(raw) {
  if (raw.length < 44) return { ok: false, reason: 'short', length: raw.length };
  const status = raw[1], digest = hex(raw.slice(12, 44));
  return { ok: true, status, digest, match: status === 1 && digest === FACTORY_BOOT_DIGEST };
}

export function concatF32(chunks) {
  let n = 0; for (const c of chunks) n += c.length;
  const out = new Float32Array(n); let o = 0; for (const c of chunks) { out.set(c, o); o += c.length; }
  return out;
}

// 16-bit PCM mono WAV from float samples. Returns a Blob where available,
// else an ArrayBuffer (so it is testable in a plain node context too).
export function encodeWav(f32, rate) {
  const n = f32.length, buf = new ArrayBuffer(44 + n * 2), v = new DataView(buf);
  const w = (o, s) => { for (let i = 0; i < s.length; i++) v.setUint8(o + i, s.charCodeAt(i)); };
  w(0, 'RIFF'); v.setUint32(4, 36 + n * 2, true); w(8, 'WAVE'); w(12, 'fmt ');
  v.setUint32(16, 16, true); v.setUint16(20, 1, true); v.setUint16(22, 1, true);
  v.setUint32(24, rate, true); v.setUint32(28, rate * 2, true); v.setUint16(32, 2, true); v.setUint16(34, 16, true);
  w(36, 'data'); v.setUint32(40, n * 2, true);
  let o = 44; for (let i = 0; i < n; i++) { let s = Math.max(-1, Math.min(1, f32[i])); v.setInt16(o, s < 0 ? s * 0x8000 : s * 0x7fff, true); o += 2; }
  return typeof Blob !== 'undefined' ? new Blob([buf], { type: 'audio/wav' }) : buf;
}

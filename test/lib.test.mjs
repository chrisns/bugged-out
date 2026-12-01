// Uses the Node built-in test runner (node --test), so the project needs no
// test-runner dependency and the published site carries no third-party JS.
import { describe, it } from 'node:test';
import assert from 'node:assert/strict';
import {
  FRAMERS, parseAudioPayload, parseRingInfo, parseBootIdentity, matchProfile,
  encodeWav, concatF32, PROFILES, ALL_SERVICES, ALL_NAMES, CATALOGUE_EXTRA,
  FACTORY_BOOT_DIGEST, N_INFO,
} from '../src/lib.js';

describe('profiles', () => {
  it('has six connectable devices, each with a distinct service UUID', () => {
    assert.equal(PROFILES.length, 6);
    assert.equal(new Set(ALL_SERVICES).size, 6);
  });
  it('marks only Limitless as bonded, and detects it anyway', () => {
    assert.deepEqual(PROFILES.filter(p => p.bond).map(p => p.key), ['limitless']);
    const l = PROFILES.find(p => p.key === 'limitless');
    assert.equal(l.detectable, true);     // still shows up in a scan
    assert.equal(l.audioExposed, 'no');   // but audio cannot be pulled
  });
  it('gives every connectable device a form factor and detectable flag', () => {
    assert.ok(PROFILES.every(p => typeof p.form === 'string' && p.form.length > 0));
    assert.ok(PROFILES.every(p => p.detectable === true));
  });
  it('exposes name prefixes for the browser chooser', () => {
    assert.ok(ALL_NAMES.includes('Omi'));
    assert.ok(ALL_NAMES.includes('Fieldy'));
  });
  it('catalogues a wider net of other recorders with evidence verdicts', () => {
    assert.ok(CATALOGUE_EXTRA.length >= 6);
    assert.ok(CATALOGUE_EXTRA.some(c => /WIZPR/.test(c.label)));
    assert.ok(CATALOGUE_EXTRA.every(c => c.audioExposed && c.detectable));
  });
});

describe('matchProfile', () => {
  it('matches a device by its primary service UUID, case-insensitively', () => {
    assert.equal(matchProfile(['4FAFC201-1FB5-459E-8FCC-C5C9C331914B']).key, 'fieldy');
    assert.equal(matchProfile(['19b10000-e8f2-537e-4f6c-d104768a1214']).key, 'omi');
  });
  it('returns null for an unknown device', () => {
    assert.equal(matchProfile(['0000fff0-0000-1000-8000-00805f9b34fb']), null);
    assert.equal(matchProfile([]), null);
  });
});

describe('FRAMERS.fieldy', () => {
  it('splits a 240-byte notification into six 40-byte Opus frames', () => {
    const frames = FRAMERS.fieldy(new Uint8Array(240).fill(0xb8));
    assert.equal(frames.length, 6);
    assert.ok(frames.every(f => f.length === 40));
  });
  it('ignores a trailing partial frame', () => {
    assert.equal(FRAMERS.fieldy(new Uint8Array(95)).length, 2);
  });
});

describe('FRAMERS.friend', () => {
  it('yields three 30-byte LC3 frames and drops the 5-byte footer', () => {
    const frames = FRAMERS.friend(new Uint8Array(95));
    assert.equal(frames.length, 3);
    assert.ok(frames.every(f => f.length === 30));
  });
});

describe('FRAMERS.omi', () => {
  it('reassembles frames across index-0 boundaries', () => {
    const state = {};
    const f = FRAMERS.omi.bind(state);
    assert.equal(f(new Uint8Array([0, 0, 0, 11, 22])).length, 0);
    assert.equal(f(new Uint8Array([0, 0, 1, 33])).length, 0);
    const done = f(new Uint8Array([0, 0, 0, 44]));
    assert.equal(done.length, 1);
    assert.deepEqual([...done[0]], [11, 22, 33]);
    const flushed = FRAMERS.omiFlush.call(state);
    assert.deepEqual([...flushed[0]], [44]);
  });
});

describe('FRAMERS.bee', () => {
  it('extracts one ADTS AAC frame of the length its header encodes', () => {
    const hdr = [0xFF, 0xF1, 0x00, 0x00, 0x01, 0x40, 0x00]; // encodes length 10
    const pkt = new Uint8Array([...hdr, 0, 0, 0]);
    const frames = FRAMERS.bee.call({}, pkt);
    assert.equal(frames.length, 1);
    assert.equal(frames[0].length, 10);
  });
  it('resyncs past non-sync bytes without throwing', () => {
    assert.doesNotThrow(() => FRAMERS.bee.call({}, new Uint8Array([0x00, 0x01, 0x02])));
  });
});

describe('parseAudioPayload', () => {
  it('reads a [size][frame] stream', () => {
    const frames = parseAudioPayload(new Uint8Array([3, 10, 11, 12, 2, 20, 21, 0, 0]));
    assert.deepEqual(frames.map(f => [...f]), [[10, 11, 12], [20, 21]]);
  });
});

describe('parseRingInfo', () => {
  it('parses read/write sequence and unread count', () => {
    const v = new Uint8Array(41); v[0] = N_INFO;
    const dv = new DataView(v.buffer);
    dv.setBigUint64(1, 100n); dv.setBigUint64(9, 175n);
    dv.setUint32(17, 4096); dv.setBigUint64(21, 3n); dv.setBigUint64(33, 42n);
    const info = parseRingInfo(v);
    assert.equal(info.readSeq, 100);
    assert.equal(info.writeSeq, 175);
    assert.equal(info.unread, 75);
    assert.equal(info.capacity, 4096);
    assert.equal(info.ringId, '42');
  });
  it('rejects a non-INFO opcode', () => {
    assert.equal(parseRingInfo(new Uint8Array([0x03, 0, 0])), null);
  });
});

describe('parseBootIdentity', () => {
  it('flags a match against the committed factory digest', () => {
    const digest = Uint8Array.from(FACTORY_BOOT_DIGEST.match(/../g).map(h => parseInt(h, 16)));
    const raw = new Uint8Array(44); raw[1] = 1; raw.set(digest, 12);
    const parsed = parseBootIdentity(raw);
    assert.equal(parsed.ok, true);
    assert.equal(parsed.match, true);
  });
  it('reports a short read', () => {
    assert.equal(parseBootIdentity(new Uint8Array(10)).ok, false);
  });
  it('does not match a zeroed digest', () => {
    const raw = new Uint8Array(44); raw[1] = 1;
    assert.equal(parseBootIdentity(raw).match, false);
  });
});

describe('encodeWav', () => {
  it('writes a RIFF/WAVE header with the given sample rate', async () => {
    const out = encodeWav(concatF32([new Float32Array([0, 0.5, -0.5, 1])]), 16000);
    const buf = out instanceof ArrayBuffer ? out : await out.arrayBuffer();
    const bytes = new Uint8Array(buf);
    const ascii = (o, n) => String.fromCharCode(...bytes.slice(o, o + n));
    assert.equal(ascii(0, 4), 'RIFF');
    assert.equal(ascii(8, 4), 'WAVE');
    const dv = new DataView(buf);
    assert.equal(dv.getUint32(24, true), 16000);
    assert.equal(dv.getUint16(22, true), 1);
    assert.equal(dv.getUint16(34, true), 16);
  });
});

// bugged out — browser layer: DOM wiring and Web Bluetooth. Pure logic is in lib.js.
import {
  SIG, OMI_SVC, OMI_CH, HAPTIC_SVC, HAPTIC_CH, STORAGE_SVC, STORAGE_CTRL, STORAGE_DATA,
  PROFILES, CATALOGUE_EXTRA, ALL_SERVICES, ALL_NAMES,
  FACTORY_BOOT_DIGEST, CMD_INFO, CMD_READ, CMD_STOP, CMD_CLEAR, N_INFO, N_DATA, N_DONE, N_BEGIN,
  RECORD_SIZE, TS_BYTES, hex, matchProfile, FRAMERS, parseAudioPayload, parseRingInfo, parseBootIdentity,
  concatF32, encodeWav,
} from './lib.js';

let device, server, profile = null;
let liveChar = null, liveCap = false, liveFrames = [], liveBytes = 0, livePkts = 0, t0 = 0, tTimer = null;
let storedFrames = [], storedRaw = null;
let livePcm = [];
let decoder = null, decoderReady = null;
const meta = {}; const dec = new TextDecoder();
let framerState = {};

let chain = Promise.resolve();
const gatt = fn => { const r = chain.then(fn, fn); chain = r.catch(() => {}); return r; };

const $ = id => document.getElementById(id);
function log(m, c = '') { const e = $('console'), s = document.createElement('span');
  if (c) s.className = c; s.textContent = `[${new Date().toLocaleTimeString()}] ${m}\n`; e.appendChild(s); e.scrollTop = e.scrollHeight; }
function setConn(t, ok) { const p = $('connState'); p.textContent = t; p.className = 'pill ' + (ok ? 'ok' : 'bad'); }

// ---------- catalogue ----------
(function catalogue() {
  const b = $('catBody');
  const esc = s => String(s == null ? '' : s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
  const pill = v => {
    const s = v === true ? 'yes' : String(v);
    if (s === 'no') return '<span class="pill unk">no (encrypted)</span>';
    if (/^(yes|likely)/i.test(s)) return `<span class="pill bad">${esc(s)}</span>`;
    return `<span class="pill unk">${esc(s)}</span>`;
  };
  const row = (p, live) => {
    const tr = document.createElement('tr');
    const img = p.img ? `<img class="thumb" src="./assets/img/${esc(p.img)}" alt="${esc(p.label)}" loading="lazy">` : '<span class="thumb ph"></span>';
    const name = `<span class="nm">${esc(p.label)}</span>${live ? ' <span class="tag-live">live</span>' : ''}<span class="form">${esc(p.form || '')}</span>`;
    const src = [p.src ? `<a href="${esc(p.src)}" target="_blank" rel="noopener">${live ? 'connector' : 'source'}</a>` : '',
      p.vendor ? `<a href="${esc(p.vendor)}" target="_blank" rel="noopener">${live ? 'vendor' : 'ref'}</a>` : ''].filter(Boolean).join(' &middot; ') || '-';
    tr.innerHTML = `<td class="imgcell">${img}</td><td data-label="Device"><span class="catname">${name}</span></td><td class="mono" data-label="Signature">${esc(p.service)}</td>`
      + `<td data-label="Codec">${esc(p.codec)}</td><td data-label="Detectable">${pill(p.detectable)}</td><td data-label="Audio">${pill(p.audioExposed)}</td>`
      + `<td style="max-width:300px" data-label="Notes">${esc(p.exposure)}</td><td data-label="Source">${src}</td>`;
    b.appendChild(tr);
  };
  const setStat = (id, v) => { const e = $(id); if (e) e.textContent = v; };
  // Build from the real catalogue (dist/catalogue.json, generated from
  // signatures.json). Fall back to the in-code lists when served without a build.
  fetch('./catalogue.json').then(r => { if (!r.ok) throw new Error('no catalogue.json'); return r.json(); })
    .then(cat => {
      b.innerHTML = '';
      for (const d of cat.devices) row(d, d.live);
      setStat('stat-catalogued', cat.counts.catalogued);
      setStat('stat-live', cat.counts.live);
    })
    .catch(() => {   // dev / un-built: the hand-curated subset
      for (const p of PROFILES) row(p, true);
      for (const p of CATALOGUE_EXTRA) row(p, false);
      setStat('stat-catalogued', PROFILES.length + CATALOGUE_EXTRA.length);
      setStat('stat-live', PROFILES.length);
    });
})();

if (!navigator.bluetooth) log('Web Bluetooth unavailable. Use desktop Chrome or Edge over https, localhost or file.', 't-bad');

$('cap').oninput = () => { const n = +$('cap').value;
  $('capHint').textContent = n === 0 ? 'everything on the device' : `about ${(n * 0.12 / 60).toFixed(1)} to ${(n * 0.2 / 60).toFixed(1)} minutes`; };

// ---------- connect ----------
$('btnConnect').onclick = async () => {
  try {
    log('Requesting device. No pairing agent is registered on the exposed pendants, so no PIN is asked.');
    device = await navigator.bluetooth.requestDevice({
      filters: [...ALL_NAMES.map(n => ({ namePrefix: n })), ...ALL_SERVICES.map(s => ({ services: [s] }))],
      optionalServices: [...ALL_SERVICES, OMI_SVC.settings, OMI_SVC.features, OMI_SVC.timesync, OMI_SVC.diag,
        HAPTIC_SVC, STORAGE_SVC, SIG.batt, SIG.dis],
    });
    device.addEventListener('gattserverdisconnected', onDisconnect);
    log(`Selected ${device.name || '(no name)'}  id=${device.id}`);
    server = await gatt(() => device.gatt.connect());
    profile = await detectProfile();
    meta.deviceId = device.id; meta.name = device.name; meta.profile = profile?.key || 'unknown';
    $('d-ident').textContent = profile ? profile.label : 'unrecognised';
    $('connKind').textContent = profile ? profile.key : 'unknown'; $('connKind').classList.remove('hide');
    if (profile?.bond) {
      setConn('detected (encrypted)', true);
      $('d-sec').innerHTML = '<span class="pill unk">encrypted (bonded)</span>';
      log('Detected. This device bonds and encrypts, so it shows up here but its audio cannot be pulled without pairing. It is still trackable by its advertisement.', 't-warn');
    } else {
      setConn('connected (unencrypted)', true);
      $('d-sec').innerHTML = '<span class="pill bad">none (plaintext)</span>';
      log('GATT connected: no bonding, no encryption.', 't-bad');
    }
    $('btnConnect').disabled = true; $('btnDisconnect').disabled = false;
    toggleOmiPanels(profile?.key === 'omi');
    $('btnRec').disabled = false; $('btnMeta').disabled = false;
    await readMeta();
    if (profile?.key === 'omi') { await readOmiExtra(); await probeControls(); }
    if (profile?.key === 'bee') enableBeeControls();
  } catch (e) { log('Connect failed or cancelled: ' + e.message, 't-warn'); }
};
$('btnDisconnect').onclick = () => { if (device?.gatt?.connected) device.gatt.disconnect(); };
function onDisconnect() {
  setConn('not connected', false); $('btnConnect').disabled = false;
  for (const b of ['btnDisconnect', 'btnRec', 'btnStop', 'btnInfo', 'btnPull', 'btnStopPull', 'btnBoot',
    'cMute', 'cUnmute', 'cBuzz', 'cGain', 'cDim', 'cName', 'cClock', 'cPower', 'cWipe']) $(b).disabled = true;
  if (liveCap) stopLive();
  log('Disconnected.', 't-dim');
}
async function detectProfile() {
  const present = [];
  for (const p of PROFILES) { try { await gatt(() => server.getPrimaryService(p.service)); present.push(p.service); } catch {} }
  return matchProfile(present);
}
function toggleOmiPanels(on) {
  // The control panel stays visible at all times so the full capability set
  // (including hiding the recording LED) is on the page; its buttons enable on
  // connect. The firmware-trust and stored-ring panels are Omi-specific.
  for (const id of ['trustPanel', 'storedPanel', 'omiExtra']) $(id).classList.toggle('hide', !on);
  if (on) for (const b of ['btnInfo', 'btnPull', 'btnBoot']) $(b).disabled = false;
}

// ---------- reads ----------
async function charOf(s, c) { const svc = await server.getPrimaryService(s); return await svc.getCharacteristic(c); }
async function readChar(s, c) { return await gatt(async () => (await charOf(s, c)).readValue()); }
async function tText(s, c) { try { return dec.decode(await readChar(s, c)).replace(/\0+$/, ''); } catch { return null; } }
async function tByte(s, c) { try { return (await readChar(s, c)).getUint8(0); } catch { return null; } }
async function tHex(s, c) { try { return hex(new Uint8Array((await readChar(s, c)).buffer)); } catch { return null; } }

async function readMeta() {
  const b = await tByte(SIG.batt, SIG.battLvl); if (b != null) { $('d-batt').textContent = b + ' %'; meta.battery = b; }
  const mfg = await tText(SIG.dis, SIG.mfg); if (mfg) { $('d-mfg').textContent = mfg; meta.manufacturer = mfg; }
  const model = await tText(SIG.dis, SIG.model); if (model) { $('d-model').textContent = model; meta.model = model; }
  const fw = await tText(SIG.dis, SIG.fw); if (fw) { $('d-fw').textContent = fw; meta.firmware = fw; }
  const hw = await tText(SIG.dis, SIG.hw); if (hw) { $('d-hw').textContent = hw; meta.hardware = hw; }
  $('d-name').textContent = device.name || '(unnamed)';
  $('d-codec').textContent = profile ? profile.codec : '-';
  if (profile?.key === 'omi') { const c = await tByte(OMI_SVC.audio, OMI_CH.audioCodec);
    if (c != null) { $('d-codec').textContent = `${c} ${c === 21 || c === 20 ? '(Opus 16 kHz mono)' : ''}`; meta.codec = c; } }
  log('Read battery and device information. None required authentication.', profile?.bond ? 't-dim' : 't-bad');
}
async function readOmiExtra() {
  const g = await tByte(OMI_SVC.settings, OMI_CH.micGain); if (g != null) { $('d-gain').textContent = g; meta.micGain = g; }
  const d = await tByte(OMI_SVC.settings, OMI_CH.ledDim); if (d != null) { $('d-dim').textContent = d + ' (0 = off)'; meta.ledDim = d; }
  const m = await tByte(OMI_SVC.settings, OMI_CH.mute); if (m != null) { $('d-mute').textContent = m ? 'muted' : 'live'; meta.mute = !!m; }
  const c = await tByte(OMI_SVC.settings, OMI_CH.charging); if (c != null) { $('d-charge').textContent = c ? 'charging' : 'battery'; meta.charging = !!c; }
  const nm = await tText(OMI_SVC.settings, OMI_CH.devName); if (nm) { $('d-name').textContent = nm; meta.name = nm; }
  const ft = await tHex(OMI_SVC.features, OMI_CH.features); if (ft != null) { $('d-feat').textContent = ft || '(empty)'; meta.features = ft; }
  const dg = await tHex(OMI_SVC.diag, OMI_CH.diag); if (dg != null) { $('d-diag').textContent = dg; meta.diagnostics = dg; }
  const tm = await tHex(OMI_SVC.timesync, OMI_CH.timeRead); if (tm != null) { $('d-time').textContent = tm; meta.timeSync = tm; }
}

// ---------- firmware trust ----------
$('btnBoot').onclick = () => gatt(async () => {
  try {
    const v = await (await charOf(OMI_SVC.diag, OMI_CH.bootId)).readValue();
    const raw = new Uint8Array(v.buffer); const parsed = parseBootIdentity(raw);
    if (!parsed.ok) { $('k-boot').textContent = 'short read (' + parsed.length + ' B)'; return; }
    meta.bootIdentity = hex(raw); meta.bootDigest = parsed.digest;
    $('k-boot').textContent = `status=${parsed.status} digest=${parsed.digest.slice(0, 16)}...`;
    const el = $('k-match');
    if (parsed.status !== 1) { el.innerHTML = '<span class="pill unk">measurement not OK (status ' + parsed.status + ')</span>'; return; }
    if (parsed.match) {
      el.innerHTML = '<span class="pill bad">MATCH: committed factory bootloader</span>';
      $('k-concl').innerHTML = '<b>Confirmed.</b> This unit runs the factory bootloader whose embedded public key has its private half published in the repo. Firmware signed with that committed key would be accepted.';
      log('Boot identity matches the committed factory bootloader. The signing key is the repo sample key.', 't-bad');
    } else {
      el.innerHTML = '<span class="pill unk">no match (different bootloader)</span>';
      $('k-concl').innerHTML = 'Boot measurement did not match the committed 3.0.8 image. The committed private key is still public, but this bootloader differs.';
      log('Boot identity differs from the committed image: ' + parsed.digest, 't-warn');
    }
  } catch (e) { $('k-boot').textContent = 'read failed: ' + e.message; log('Boot identity read failed: ' + e.message, 't-warn'); }
});

// ---------- opus decoder ----------
function loadDecoder() {
  if (decoderReady) return decoderReady;
  decoderReady = (async () => {
    try {
      $('decState').textContent = 'Opus decoder: loading...';
      const mod = await import('https://cdn.jsdelivr.net/npm/opus-decoder@0.7.12/dist/opus-decoder.min.js');
      const OpusDecoder = mod.OpusDecoder || (window['opus-decoder'] && window['opus-decoder'].OpusDecoder);
      decoder = new OpusDecoder({ channels: 1, sampleRate: 16000 }); await decoder.ready;
      $('decState').textContent = 'Opus decoder: ready (16 kHz mono)'; log('Opus decoder ready.', 't-warn');
    } catch (e) { decoder = null; $('decState').textContent = 'Opus decoder unavailable (offline). Raw and JSON export still work.'; log('Opus decoder could not load: ' + e.message, 't-dim'); }
  })();
  return decoderReady;
}

// ---------- live capture ----------
$('btnRec').onclick = startLive; $('btnStop').onclick = stopLive;
async function startLive() {
  if (profile?.bond) log('This device is bonded and encrypted. The OS will prompt to pair; raw audio cannot be captured off the air.', 't-warn');
  if (profile?.decode) { await loadDecoder(); if (decoder) try { decoder.reset(); } catch {} }
  liveFrames = []; livePcm = []; liveBytes = 0; livePkts = 0; t0 = Date.now(); framerState = {};
  liveChar = await charOf(profile.service, profile.audio);
  liveChar.addEventListener('characteristicvaluechanged', onLive);
  await gatt(() => liveChar.startNotifications());
  liveCap = true; $('btnRec').disabled = true; $('btnStop').disabled = false; $('playback').innerHTML = '';
  tTimer = setInterval(() => $('s-secs').textContent = ((Date.now() - t0) / 1000).toFixed(0), 250);
  log(`Subscribed to ${profile.label} audio (${profile.codec}). The microphone stream is now flowing to the browser.`, profile?.bond ? 't-warn' : 't-bad');
}
function pushFrame(frame) {
  if (!frame || !frame.length) return; liveFrames.push(frame);
  if (decoder && profile?.decode) {
    try {
      const o = decoder.decodeFrame(frame);
      if (o?.channelData?.[0]) { const d = o.channelData[0]; livePcm.push(d.slice());
        let s = 0; for (let i = 0; i < d.length; i++) s += d[i] * d[i];
        $('level').style.width = Math.min(100, Math.sqrt(s / d.length) * 320).toFixed(0) + '%'; }
    } catch {}
  }
}
function onLive(e) {
  const raw = new Uint8Array(e.target.value.buffer);
  const fn = FRAMERS[profile.framer].bind(framerState);
  for (const f of fn(raw)) pushFrame(f);
  liveBytes += raw.length; livePkts++;
  $('s-packets').textContent = livePkts; $('s-kb').textContent = (liveBytes / 1024).toFixed(1);
}
async function stopLive() {
  liveCap = false; clearInterval(tTimer);
  try { await gatt(() => liveChar.stopNotifications()); liveChar.removeEventListener('characteristicvaluechanged', onLive); } catch {}
  if (profile?.framer === 'omi') for (const f of FRAMERS.omiFlush.call(framerState)) pushFrame(f);
  $('btnRec').disabled = false; $('btnStop').disabled = true; $('level').style.width = '0%';
  log(`Live capture stopped: ${livePkts} packets, ${(liveBytes / 1024).toFixed(1)} KB, ${liveFrames.length} frames.`, 't-warn');
  $('btnRaw').disabled = liveFrames.length === 0;
  $('btnRaw').onclick = () => download(new Blob(liveFrames.map(f => f.buffer), { type: 'application/octet-stream' }),
    `${profile.key}-live-${Date.now()}.${profile.codecKind}.frames.bin`);
  if (livePcm.length) {
    const pcm = concatF32(livePcm); const wav = encodeWav(pcm, 16000);
    playInto('playback', wav); $('btnWavLive').disabled = false;
    $('btnWavLive').onclick = () => download(wav, `${profile.key}-live-${Date.now()}.wav`);
    log('Decoded ' + (pcm.length / 16000).toFixed(1) + ' s of live audio.', 't-warn');
  } else if (!profile?.decode) log(`${profile.codec} has no in-browser decoder; frames saved raw for offline decoding.`, 't-dim');
}

// ---------- stored audio (omi) ----------
let pull = null, ctrlChar = null, dataChar = null, subbed = false;
$('btnInfo').onclick = () => ringCommand('info');
$('btnPull').onclick = () => ringCommand('read');
$('btnStopPull').onclick = () => { if (pull) { pull.cancel = true; gatt(() => writeCtrl([CMD_STOP])); } };
async function ensureStorageSubscribed() {
  if (subbed) return;
  ctrlChar = await charOf(STORAGE_SVC, STORAGE_CTRL); dataChar = await charOf(STORAGE_SVC, STORAGE_DATA);
  ctrlChar.addEventListener('characteristicvaluechanged', onStorageNotify);
  dataChar.addEventListener('characteristicvaluechanged', onStorageNotify);
  await gatt(() => ctrlChar.startNotifications()); await gatt(() => dataChar.startNotifications());
  subbed = true; log('Subscribed to the storage control and data characteristics.', 't-dim');
}
function writeCtrl(bytes) { return ctrlChar.writeValueWithResponse(new Uint8Array(bytes)); }
async function ringCommand(kind) {
  try {
    await ensureStorageSubscribed();
    if (kind === 'info') { await gatt(() => writeCtrl([CMD_INFO])); log('Sent CMD_RING_INFO.'); return; }
    const cap = +$('cap').value | 0; storedFrames = []; storedRaw = null;
    pull = { cancel: false, reassembler: [], records: [], expected: 0, got: 0, startSeq: 0, awaitingInfoForRead: true, cap };
    if (profile?.decode) { await loadDecoder(); if (decoder) try { decoder.reset(); } catch {} }
    await gatt(() => writeCtrl([CMD_INFO]));
    $('btnPull').disabled = true; $('btnStopPull').disabled = false; $('storedPlay').innerHTML = '';
    $('pullStat').textContent = 'waiting for ring info...';
  } catch (e) { log('Ring command failed: ' + e.message, 't-warn'); resetPull(); }
}
function onStorageNotify(e) {
  const v = new Uint8Array(e.target.value.buffer); if (!v.length) return;
  const op = v[0], dv = new DataView(v.buffer);
  if (op === N_INFO) {
    const info = parseRingInfo(v);
    $('r-unread').textContent = info.unread; $('r-seq').textContent = `${info.readSeq} / ${info.writeSeq}`;
    $('r-cap').textContent = `${info.capacity} / ${info.dropped}`; $('r-id').textContent = info.ringId;
    $('r-dur').textContent = `${(info.unread * 0.12).toFixed(0)} to ${(info.unread * 0.2).toFixed(0)} s (est)`;
    meta.ring = info; log(`RING_INFO: ${info.unread} unread packets, ring_id=${info.ringId}.`, 't-warn');
    if (pull?.awaitingInfoForRead) {
      pull.awaitingInfoForRead = false; const count = pull.cap > 0 ? Math.min(pull.cap, info.unread) : 0; pull.startSeq = info.readSeq;
      if (info.unread === 0) { log('Nothing stored to download.', 't-dim'); resetPull(); return; }
      const cmd = new DataView(new ArrayBuffer(count > 0 ? 13 : 9));
      cmd.setUint8(0, CMD_READ); cmd.setBigUint64(1, BigInt(info.readSeq)); if (count > 0) cmd.setUint32(9, count);
      $('pullStat').textContent = 'requesting ' + (count || info.unread) + ' packets...';
      gatt(() => writeCtrl(new Uint8Array(cmd.buffer)));
      log(`Sent CMD_RING_READ start_seq=${info.readSeq} count=${count || 'all'} (read only, no advance).`, 't-bad');
    }
    return;
  }
  if (!pull) return;
  if (op === N_BEGIN) { pull.expected = dv.getUint32(9); log(`READ_BEGIN: ${pull.expected} packets incoming.`); return; }
  if (op === N_DATA) {
    for (let i = 1; i < v.length; i++) pull.reassembler.push(v[i]);
    while (pull.reassembler.length >= RECORD_SIZE) { pull.records.push(Uint8Array.from(pull.reassembler.splice(0, RECORD_SIZE))); pull.got++; }
    if (pull.expected) $('pullBar').style.width = Math.min(100, pull.got / pull.expected * 100).toFixed(0) + '%';
    $('pullStat').textContent = `received ${pull.got}${pull.expected ? ' / ' + pull.expected : ''} records`; return;
  }
  if (op === N_DONE) { log(`DONE status=${v[1]}. ${pull.got} records pulled off the device.`, 't-warn'); finishPull(); return; }
}
async function finishPull() {
  const total = pull.records.reduce((a, r) => a + r.length, 0); storedRaw = new Uint8Array(total);
  let o = 0; for (const r of pull.records) { storedRaw.set(r, o); o += r.length; }
  $('btnRaw').disabled = pull.records.length === 0;
  $('btnRaw').onclick = () => download(new Blob([storedRaw], { type: 'application/octet-stream' }), `omi-stored-${Date.now()}.records.bin`);
  for (const rec of pull.records) { const payload = rec.slice(TS_BYTES); for (const f of parseAudioPayload(payload)) storedFrames.push(f); }
  log(`Extracted ${storedFrames.length} opus frames from stored records.`);
  if (decoder && storedFrames.length) {
    try {
      decoder.reset(); const out = decoder.decodeFrames(storedFrames); const pcm = out.channelData[0]; const rate = out.sampleRate || 16000;
      const wav = encodeWav(pcm, rate); playInto('storedPlay', wav); $('btnWavStored').disabled = false;
      $('btnWavStored').onclick = () => download(wav, `omi-stored-${Date.now()}.wav`);
      log('Decoded ' + (pcm.length / rate).toFixed(1) + ' s of stored audio taken from the device.', 't-bad');
    } catch (e) { log('Stored decode failed: ' + e.message + '. Use raw export.', 't-warn'); }
  }
  resetPull();
}
function resetPull() { $('btnPull').disabled = false; $('btnStopPull').disabled = true; $('pullBar').style.width = '0%'; pull = null; }

// ---------- control (omi + bee) ----------
const CONTROL_MAP = {
  cMute: [OMI_SVC.settings, OMI_CH.mute], cUnmute: [OMI_SVC.settings, OMI_CH.mute],
  cBuzz: [HAPTIC_SVC, HAPTIC_CH], cGain: [OMI_SVC.settings, OMI_CH.micGain], cDim: [OMI_SVC.settings, OMI_CH.ledDim],
  cName: [OMI_SVC.settings, OMI_CH.devName], cClock: [OMI_SVC.timesync, OMI_CH.clockWrite],
  cPower: [OMI_SVC.settings, OMI_CH.power], cWipe: [STORAGE_SVC, STORAGE_CTRL], btnBoot: [OMI_SVC.diag, OMI_CH.bootId],
};
async function probeControls() {
  const missing = [];
  for (const [id, [s, c]] of Object.entries(CONTROL_MAP)) {
    let ok = false; try { await gatt(() => charOf(s, c)); ok = true; } catch {}
    const b = $(id); b.disabled = !ok;
    if (!ok) { b.title = 'not present on this firmware'; missing.push(id.replace(/^c|^btn/, ''));
      if (id === 'btnBoot') { $('k-boot').textContent = 'diagnostics service not on this firmware'; $('k-match').innerHTML = '<span class="pill unk">unavailable</span>'; } }
  }
  if (missing.length) log('Controls not on this firmware (greyed out): ' + missing.join(', ') + '.', 't-dim');
}
async function writeTo(svc, ch, bytes, msg) {
  try { await gatt(async () => (await charOf(svc, ch)).writeValueWithResponse(new Uint8Array(bytes)));
    $('ctrlStat').textContent = msg; log(msg, 't-bad'); }
  catch (e) { $('ctrlStat').textContent = 'failed: ' + e.message; log('Control write failed: ' + e.message, 't-warn'); }
}
$('cMute').onclick = () => profile.key === 'bee'
  ? writeTo(profile.service, profile.control, [0xC006 & 0xff, 0x00], 'Sent Bee mute command (0xC006 data 0x00).')
  : writeTo(OMI_SVC.settings, OMI_CH.mute, [1], 'Sent mute (0x15=1). Mic capture paused, silently and durably.');
$('cUnmute').onclick = () => profile.key === 'bee'
  ? writeTo(profile.service, profile.control, [0xC006 & 0xff, 0x01], 'Sent Bee unmute command (0xC006 data 0x01).')
  : writeTo(OMI_SVC.settings, OMI_CH.mute, [0], 'Sent unmute (0x15=0).');
$('cBuzz').onclick = () => writeTo(HAPTIC_SVC, HAPTIC_CH, [2], 'Sent haptic buzz (300 ms).');
$('cGain').onclick = () => writeTo(OMI_SVC.settings, OMI_CH.micGain, [(+$('gainVal').value) & 0xff], 'Set mic gain to ' + ((+$('gainVal').value) & 0xff) + '.');
$('cDim').onclick = () => writeTo(OMI_SVC.settings, OMI_CH.ledDim, [(+$('dimVal').value) & 0xff], 'Set LED dim to ' + ((+$('dimVal').value) & 0xff) + ' (0 can hide the recording indicator).');
$('cClock').onclick = () => { const b = new Uint8Array(4); new DataView(b.buffer).setUint32(0, 0, true);
  writeTo(OMI_SVC.timesync, OMI_CH.clockWrite, [...b], 'Set RTC to epoch 0. Recordings get bogus timestamps.'); };
$('cName').onclick = () => { const t = $('nameVal').value || 'x'; writeTo(OMI_SVC.settings, OMI_CH.devName, [...new TextEncoder().encode(t)], 'Renamed device to "' + t + '".'); };
$('cPower').onclick = () => { if (!confirm('Power OFF the pendant? Only a physical action turns it back on.')) return;
  writeTo(OMI_SVC.settings, OMI_CH.power, [0x01], 'Sent power-off (0x16=0x01). Pendant is shutting down.'); };
$('cWipe').onclick = async () => { if (!confirm('WIPE every stored recording on the device? This is irreversible.')) return;
  try { await ensureStorageSubscribed(); await gatt(() => writeCtrl([CMD_CLEAR]));
    $('ctrlStat').textContent = 'Sent CMD_RING_CLEAR. Stored recordings wiped.'; log('Sent CMD_RING_CLEAR (0x13).', 't-bad'); }
  catch (e) { log('Wipe failed: ' + e.message, 't-warn'); } };
function enableBeeControls() {
  $('ctrlPanel').classList.remove('hide');
  for (const id of ['cMute', 'cUnmute']) $(id).disabled = false;
  for (const id of ['cBuzz', 'cGain', 'cDim', 'cName', 'cClock', 'cPower', 'cWipe', 'btnBoot']) { const b = $(id); if (b) { b.disabled = true; b.title = 'Omi only'; } }
  log('Bee exposes a documented, reversible mute command (0xC006) over its unauthenticated control channel.', 't-bad');
}

// ---------- helpers ----------
function playInto(id, wav) { const u = URL.createObjectURL(wav), a = document.createElement('audio'); a.controls = true; a.src = u; const c = $(id); c.innerHTML = ''; c.appendChild(a); }
function download(blob, name) { const a = document.createElement('a'); a.href = URL.createObjectURL(blob); a.download = name; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 2000); }
$('btnMeta').onclick = () => { meta.capturedAt = new Date().toISOString();
  download(new Blob([JSON.stringify(meta, null, 2)], { type: 'application/json' }), `${(profile?.key || 'device')}-metadata-${Date.now()}.json`); };

log('Ready. Open in desktop Chrome or Edge, disconnect the vendor app, then scan and connect to a device you own.');

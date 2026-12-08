// Build: copy src into dist and vendor the CNS design system from the
// @chrisns/design dependency, so the deployed page carries no runtime CDN link
// and the design version is pinned by the lockfile.
import { readFileSync, writeFileSync, mkdirSync, rmSync, cpSync, existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = join(dirname(fileURLToPath(import.meta.url)), '..');
const src = join(root, 'src');
const dist = join(root, 'dist');
const design = join(root, 'node_modules', '@chrisns', 'design');

function must(p, hint) {
  if (!existsSync(p)) { console.error(`\nBuild failed: missing ${p}\n${hint}`); process.exit(1); }
  return p;
}

must(design, 'Run `npm install` so the @chrisns/design dependency is present.');

rmSync(dist, { recursive: true, force: true });
mkdirSync(join(dist, 'assets', 'design'), { recursive: true });

// App sources, including the whole assets directory (app.css and img/).
for (const f of ['index.html', 'app.js', 'sentry.js', 'lib.js']) cpSync(join(src, f), join(dist, f));
cpSync(join(src, 'assets'), join(dist, 'assets'), { recursive: true });

// Design system. colors_and_type.css @imports tokens.css relatively, so both
// must land in the same directory next to the govbuy kit.
const designFiles = [
  ['tokens.css', 'assets/design/tokens.css'],
  ['colors_and_type.css', 'assets/design/colors_and_type.css'],
  ['ui_kits/govbuy/govbuy.css', 'assets/design/govbuy.css'],
];
for (const [from, to] of designFiles) {
  cpSync(must(join(design, from), 'The @chrisns/design package layout changed.'), join(dist, to));
}

// Catalogue data, generated from the real detection catalogue so the page's
// numbers and list are never hand-maintained. Source of truth:
// takeover-poc/sentry/signatures.json (the same file the firmware table is built
// from). The 6 live connectors come from lib.js (service UUID + codec + image).
const sigPath = must(join(root, 'takeover-poc', 'sentry', 'signatures.json'),
  'The detection catalogue signatures.json is missing.');
const sigs = JSON.parse(readFileSync(sigPath, 'utf8'));
const lib = await import(pathToFileURL(join(src, 'lib.js')).href);
const profByKey = new Map(lib.PROFILES.map(p => [p.key, p]));
// Map a catalogued device name to the live connector that can read it, if any.
const LIVE = [
  [/^omi$|^friend \(basedhardware/i, 'omi'],
  [/^fieldy/i, 'fieldy'],
  [/^friend \(friend\.com\)/i, 'friend'],
  [/^bee /i, 'bee'],
  [/^plaud/i, 'plaud'],
  [/^limitless/i, 'limitless'],
];
const AUDIO = { live_ble_notify: 'live BLE notify', file_sync_ble: 'file sync over BLE',
  bt_classic_audio: 'BT Classic audio', serial_passthrough: 'BLE serial', wifi_or_cloud: 'Wi-Fi / cloud',
  usb_sync: 'USB sync', standalone: 'standalone', ble_control_only: 'BLE control only', unknown: 'unknown' };
const EXPOSED = { in_scope: 'yes', out_bonded: 'no (encrypted)', out_not_ble: 'no (not BLE)', unknown: 'unknown' };
const slug = s => s.toLowerCase().match(/[a-z0-9]+/)?.[0] || '';
const imgFor = (name, prof) => {
  if (prof && prof.img) return prof.img;
  const f = slug(name) + '.jpg';
  return existsSync(join(dist, 'assets', 'img', f)) ? f : null;
};
const sigSummary = d =>
  d.service_uuids_128[0] || d.service_uuids_16[0] ||
  (d.name_patterns[0] ? 'name ' + d.name_patterns[0].replace(/^\(\?i\)|\^|\$/g, '') : '') ||
  (d.mfg_company_ids[0] ? 'mfg ' + d.mfg_company_ids[0] : '') || '—';
const srcUrl = s => (s.match(/https?:\/\/[^\s)]+/) || [null])[0];
const srcNote = s => s.replace(/https?:\/\/[^\s)]+/g, '').replace(/\s{2,}/g, ' ').replace(/^[\s(;|,-]+/, '').trim();
const liveKeys = new Set();
const catalogue = sigs.devices.map(d => {
  const key = (LIVE.find(([re]) => re.test(d.name)) || [])[1];
  const prof = key ? profByKey.get(key) : null;
  if (key) liveKeys.add(key);
  return {
    label: d.name, form: d.category, service: sigSummary(d),
    codec: prof ? prof.codec : (AUDIO[d.audio_path] || d.audio_path),
    detectable: d.confirmed ? 'yes' : 'unconfirmed',
    audioExposed: EXPOSED[d.scope] || 'unknown',
    exposure: srcNote(d.source) || AUDIO[d.audio_path] || '',
    src: srcUrl(d.source), vendor: prof ? prof.vendor : null,
    img: imgFor(d.name, prof), live: !!prof,
  };
});
const counts = {
  catalogued: catalogue.length,
  live: liveKeys.size,   // distinct in-tool connectors, not every readable variant
  inScope: sigs.devices.filter(d => d.scope === 'in_scope').length,
  confirmed: sigs.devices.filter(d => d.confirmed).length,
};
writeFileSync(join(dist, 'catalogue.json'),
  JSON.stringify({ generated: sigs.generated, counts, devices: catalogue }, null, 2) + '\n');

// Pages serves files/dirs with leading underscores only when Jekyll is off.
writeFileSync(join(dist, '.nojekyll'), '');

// Record the pinned design version for traceability.
const designPkg = JSON.parse(readFileSync(join(design, 'package.json'), 'utf8'));
writeFileSync(join(dist, 'build-info.json'), JSON.stringify({
  built: new Date().toISOString(),
  design: `${designPkg.name}@${designPkg.version}`,
}, null, 2) + '\n');

console.log(`Built dist/ with ${designPkg.name}@${designPkg.version} vendored into assets/design/.`);
console.log(`Catalogue: ${counts.catalogued} devices (${counts.confirmed} confirmed, ${counts.inScope} in scope, ${counts.live} live) from signatures.json.`);

// Build: copy src into dist and vendor the CNS design system from the
// @chrisns/design dependency, so the deployed page carries no runtime CDN link
// and the design version is pinned by the lockfile.
import { readFileSync, writeFileSync, mkdirSync, rmSync, cpSync, existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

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
for (const f of ['index.html', 'sentry.html', 'app.js', 'lib.js']) cpSync(join(src, f), join(dist, f));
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

// Pages serves files/dirs with leading underscores only when Jekyll is off.
writeFileSync(join(dist, '.nojekyll'), '');

// Record the pinned design version for traceability.
const designPkg = JSON.parse(readFileSync(join(design, 'package.json'), 'utf8'));
writeFileSync(join(dist, 'build-info.json'), JSON.stringify({
  built: new Date().toISOString(),
  design: `${designPkg.name}@${designPkg.version}`,
}, null, 2) + '\n');

console.log(`Built dist/ with ${designPkg.name}@${designPkg.version} vendored into assets/design/.`);

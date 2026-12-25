import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { runInBrowserAudit } from './public/soroban-vm.js';

const current = await runInBrowserAudit(fs.readFileSync('public/contracts/token.wasm'));
// The same token without the checks that a spender and a `from` are addresses: the audit has to notice.
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'tweet-audit-'));
let unchecked;
try {
  const [wat, wasm] = ['wat', 'wasm'].map((kind) => path.join(temp, `unchecked.${kind}`));
  fs.writeFileSync(wat, fs.readFileSync('../token/token.wat', 'utf8').replace(/^ *\(drop \(call \$str \(local\.get \$(?:from|sp)\)\)\)\n/gm, ''));
  execFileSync('wat2wasm', [wat, '-o', wasm]);
  unchecked = await runInBrowserAudit(fs.readFileSync(wasm));
} finally {
  fs.rmSync(temp, { recursive: true, force: true });
}
const required = (result) => result.rows.filter((row) => !row.infoOnly);
const failed = (result) => required(result).filter((row) => !row.ok).map((row) => row.name);

assert.equal(current.passed, true);
assert.equal(required(current).length, 20);
assert.deepEqual(failed(current), []);
assert.equal(unchecked.passed, false);
assert.deepEqual(failed(unchecked), [
  'approve rejects Bytes in an Address position without changing storage',
  'burn_from rejects Bytes in an Address position without changing storage',
  'transfer_from rejects Bytes in an Address position without changing storage',
]);
const manifest = JSON.parse(fs.readFileSync('public/manifest.json', 'utf8'));
assert.ok(fs.readFileSync('picture.html', 'utf8').includes(manifest.token.tweet), 'picture.html shows another contract: change it there and make share.png again');
assert.match(fs.readFileSync('public/_headers', 'utf8'), /no-transform/, 'without this, Cloudflare adds its visitor counter to the page');
console.log('Browser audit: the token passes 20 of 20. Without its address checks it fails the three that are about them.');

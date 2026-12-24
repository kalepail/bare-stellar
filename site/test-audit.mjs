import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { runInBrowserAudit } from './public/soroban-vm.js';
import worker from './worker.mjs';

const current = await runInBrowserAudit(fs.readFileSync('public/contracts/token.wasm'));
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'tweet-audit-'));
let published;
try {
  const publishedWasm = path.join(temp, 'published.wasm');
  execFileSync('wat2wasm', ['../token/published.wat', '-o', publishedWasm]);
  published = await runInBrowserAudit(fs.readFileSync(publishedWasm));
} finally {
  fs.rmSync(temp, { recursive: true, force: true });
}
const required = (result) => result.rows.filter((row) => !row.infoOnly);
const failed = (result) => required(result).filter((row) => !row.ok).map((row) => row.name);

assert.equal(current.passed, true);
assert.equal(required(current).length, 20);
assert.deepEqual(failed(current), []);
assert.equal(published.passed, false);
assert.deepEqual(failed(published), [
  'approve rejects Bytes in an Address position without changing storage',
  'burn_from rejects Bytes in an Address position without changing storage',
  'transfer_from rejects Bytes in an Address position without changing storage',
]);
const manifest = JSON.parse(fs.readFileSync('public/manifest.json', 'utf8'));
assert.ok(fs.readFileSync('picture.html', 'utf8').includes(manifest.token.tweet), 'picture.html shows another contract: change it there and make share.png again');
assert.equal(manifest.token.publishedTweet, undefined);
assert.equal(manifest.token.publishedSha256, undefined);
assert.equal(manifest.token.tweetUrl, undefined);
assert.equal(fs.readdirSync('public/contracts').some((name) => name.startsWith('published.')), false);
assert.equal(fs.readdirSync('public/contracts').some((name) => name.startsWith('revised.')), false);
const assets = { ASSETS: { fetch: () => new Response('asset') } };
assert.equal((await worker.fetch(new Request('https://tweet-token.stellar.buzz/api/tweet'), assets)).status, 404);
assert.equal((await worker.fetch(new Request('https://tweet-token.stellar.buzz/contracts/published.wasm'), assets)).status, 404);
assert.equal((await worker.fetch(new Request('https://tweet-token.stellar.buzz/contracts/revised.wasm'), assets)).status, 404);
assert.equal((await worker.fetch(new Request('https://tweet-token.stellar.buzz/contracts/token.wasm'), assets)).status, 200);
console.log('Browser audit: token 20/20 pass; historical regression fixture fails all three malformed Address checks.');

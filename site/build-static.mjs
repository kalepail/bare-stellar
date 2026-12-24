#!/usr/bin/env node
// Generates static public/manifest.json and syncs public/contracts/* for Cloudflare Workers Assets.
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import crypto from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const twitterText = require('twitter-text');

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(__dirname, '..');
const PUBLIC = path.join(__dirname, 'public');
const PUB_CONTRACTS = path.join(PUBLIC, 'contracts');

const sha256 = (buf) => crypto.createHash('sha256').update(buf).digest('hex');

fs.mkdirSync(PUB_CONTRACTS, { recursive: true });
// What the site calls p30-core is token/token.wat.
const FROM = { 'p30-core.wat': 'token.wat', 'p30-core.br': 'token.br', 'p30-core.tweet.txt': 'tweet.txt' };
for (const [name, src] of Object.entries(FROM)) fs.copyFileSync(path.join(REPO, 'token', src), path.join(PUB_CONTRACTS, name));
execFileSync('wat2wasm', [path.join(REPO, 'token', 'token.wat'), '-o', path.join(PUB_CONTRACTS, 'p30-core.wasm')]);
for (const existing of fs.readdirSync(PUB_CONTRACTS)) {
  if (!(existing in FROM) && existing !== 'p30-core.wasm') fs.unlinkSync(path.join(PUB_CONTRACTS, existing));
}

const p30Tweet = fs.readFileSync(path.join(PUB_CONTRACTS, 'p30-core.tweet.txt'), 'utf8').trim();
const p30Wasm = fs.readFileSync(path.join(PUB_CONTRACTS, 'p30-core.wasm'));
const p30Br = fs.readFileSync(path.join(PUB_CONTRACTS, 'p30-core.br'));

if (!zlib.brotliDecompressSync(p30Br).equals(p30Wasm)) throw new Error('token.wat is not what was posted');

const manifest = {
  token: {
    id: 'p30-core',
    label: 'p30-core',
    subtitle: 'Protocol 30 token in plain WAT: atomic __constructor + CAP-67/CAP-84 MuxedAddress, standard Brotli (zero custom tools)',
    codec: 'brotli-base2048',
    protocol: 30,
    hasEvents: false,
    supportsMuxed: true,
    initKind: 'constructor',
    tweet: p30Tweet,
    tweetUrl: 'https://x.com/kalepail/status/2136113908167365118',
    tweetId: '2136113908167365118',
    tweetAuthor: 'Tyler van der Hoeven',
    tweetHandle: '@kalepail',
    tweetDate: 'December 24, 2026',
    expectedSha256: sha256(p30Wasm),
    rawBytes: p30Wasm.length,
    packedBytes: p30Br.length,
    weightedLength: twitterText.parseTweet(p30Tweet).weightedLength,
    wasmUrl: './contracts/p30-core.wasm',
    sourceUrl: './contracts/p30-core.wat',
    sourceLang: 'wat',
    sourceFile: 'p30-core.wat',
    importsCount: 14,
    localsCount: 0,
  },
};

fs.writeFileSync(path.join(PUBLIC, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log(`Static manifest built: p30-core (${p30Wasm.length} B -> ${p30Br.length} B -> ${manifest.token.weightedLength}/280 chars).`);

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
const COPIED = ['token.wat', 'token.br', 'tweet.txt'];
for (const name of COPIED) fs.copyFileSync(path.join(REPO, 'token', name), path.join(PUB_CONTRACTS, name));
execFileSync('wat2wasm', [path.join(REPO, 'token', 'token.wat'), '-o', path.join(PUB_CONTRACTS, 'token.wasm')]);
for (const existing of fs.readdirSync(PUB_CONTRACTS)) {
  if (!COPIED.includes(existing) && existing !== 'token.wasm') fs.unlinkSync(path.join(PUB_CONTRACTS, existing));
}

const tweet = fs.readFileSync(path.join(PUB_CONTRACTS, 'tweet.txt'), 'utf8').trim();
const wasm = fs.readFileSync(path.join(PUB_CONTRACTS, 'token.wasm'));
const packed = fs.readFileSync(path.join(PUB_CONTRACTS, 'token.br'));

if (!zlib.brotliDecompressSync(packed).equals(wasm)) throw new Error('token.wat is not what was posted');

const manifest = {
  token: {
    id: 'token',
    label: 'token.wat',
    subtitle: 'Protocol 30 token in plain WAT: atomic __constructor + CAP-67/CAP-84 MuxedAddress, standard Brotli (zero custom tools)',
    codec: 'brotli-base2048',
    protocol: 30,
    hasEvents: false,
    tweet,
    tweetUrl: 'https://x.com/kalepail/status/2136113908167365118',
    tweetId: '2136113908167365118',
    tweetAuthor: 'Tyler van der Hoeven',
    tweetHandle: '@kalepail',
    tweetDate: 'December 24, 2026',
    expectedSha256: sha256(wasm),
    rawBytes: wasm.length,
    packedBytes: packed.length,
    weightedLength: twitterText.parseTweet(tweet).weightedLength,
    wasmUrl: './contracts/token.wasm',
    sourceUrl: './contracts/token.wat',
    sourceFile: 'token.wat',
    importsCount: 14,
    localsCount: 0,
  },
};

fs.writeFileSync(path.join(PUBLIC, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log(`Static manifest built: token (${wasm.length} B -> ${packed.length} B -> ${manifest.token.weightedLength}/280 chars).`);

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
const { encode: encodeBase2048, decode: decodeBase2048 } = require('base2048');

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const REPO = path.resolve(__dirname, '..');
const PUBLIC = path.join(__dirname, 'public');
const PUB_CONTRACTS = path.join(PUBLIC, 'contracts');

const sha256 = (buf) => crypto.createHash('sha256').update(buf).digest('hex');

fs.mkdirSync(PUB_CONTRACTS, { recursive: true });
const COPIED = ['token.wat', 'token.wasm', 'token.br', 'tweet.txt'];
fs.copyFileSync(path.join(REPO, 'token', 'token.wat'), path.join(PUB_CONTRACTS, 'token.wat'));
execFileSync('wat2wasm', [path.join(REPO, 'token', 'token.wat'), '-o', path.join(PUB_CONTRACTS, 'token.wasm')]);
const wasm = fs.readFileSync(path.join(PUB_CONTRACTS, 'token.wasm'));
const packed = zlib.brotliCompressSync(wasm, { params: {
  [zlib.constants.BROTLI_PARAM_QUALITY]: 11,
  [zlib.constants.BROTLI_PARAM_LGWIN]: 16,
} });
const tweet = encodeBase2048(packed);
if (!twitterText.parseTweet(tweet).valid || twitterText.parseTweet(tweet).weightedLength > 280) throw new Error('token exceeds 280 characters');
fs.writeFileSync(path.join(PUB_CONTRACTS, 'token.br'), packed);
fs.writeFileSync(path.join(PUB_CONTRACTS, 'tweet.txt'), tweet);
for (const existing of fs.readdirSync(PUB_CONTRACTS)) {
  if (!COPIED.includes(existing)) fs.unlinkSync(path.join(PUB_CONTRACTS, existing));
}

if (!Buffer.from(decodeBase2048(tweet)).equals(packed) || !zlib.brotliDecompressSync(packed).equals(wasm)) throw new Error('token does not round-trip');

const manifest = {
  token: {
    id: 'tweet-token',
    label: 'token.wat',
    subtitle: 'Protocol 30 token in plain WAT: atomic __constructor + CAP-67/CAP-84 MuxedAddress, standard Brotli (zero custom tools)',
    codec: 'brotli-base2048',
    protocol: 30,
    hasEvents: false,
    tweet,
    tweetUrl: 'https://x.com/kalepail/status/2136113908167365118',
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

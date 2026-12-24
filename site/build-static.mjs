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
const COPIED = ['token.wat', 'token.wasm', 'token.br', 'tweet.txt', 'revised.wat', 'revised.wasm', 'revised.br', 'revised.txt'];
fs.copyFileSync(path.join(REPO, 'token', 'token.wat'), path.join(PUB_CONTRACTS, 'revised.wat'));
execFileSync('wat2wasm', [path.join(REPO, 'token', 'token.wat'), '-o', path.join(PUB_CONTRACTS, 'revised.wasm')]);
const revisedWasm = fs.readFileSync(path.join(PUB_CONTRACTS, 'revised.wasm'));
const revisedPacked = zlib.brotliCompressSync(revisedWasm, { params: {
  [zlib.constants.BROTLI_PARAM_QUALITY]: 11,
  [zlib.constants.BROTLI_PARAM_LGWIN]: 16,
} });
const revisedText = encodeBase2048(revisedPacked);
if (!twitterText.parseTweet(revisedText).valid || twitterText.parseTweet(revisedText).weightedLength > 280) throw new Error('revised token exceeds 280 characters');
fs.writeFileSync(path.join(PUB_CONTRACTS, 'revised.br'), revisedPacked);
fs.writeFileSync(path.join(PUB_CONTRACTS, 'revised.txt'), revisedText);
fs.copyFileSync(path.join(PUB_CONTRACTS, 'revised.wat'), path.join(PUB_CONTRACTS, 'token.wat'));
fs.copyFileSync(path.join(PUB_CONTRACTS, 'revised.wasm'), path.join(PUB_CONTRACTS, 'token.wasm'));
fs.copyFileSync(path.join(PUB_CONTRACTS, 'revised.br'), path.join(PUB_CONTRACTS, 'token.br'));
fs.copyFileSync(path.join(PUB_CONTRACTS, 'revised.txt'), path.join(PUB_CONTRACTS, 'tweet.txt'));
for (const existing of fs.readdirSync(PUB_CONTRACTS)) {
  if (!COPIED.includes(existing)) fs.unlinkSync(path.join(PUB_CONTRACTS, existing));
}

if (!Buffer.from(decodeBase2048(revisedText)).equals(revisedPacked) || !zlib.brotliDecompressSync(revisedPacked).equals(revisedWasm)) throw new Error('revised token does not round-trip');
if (!fs.readFileSync(path.join(PUB_CONTRACTS, 'token.wasm')).equals(revisedWasm) || fs.readFileSync(path.join(PUB_CONTRACTS, 'tweet.txt'), 'utf8') !== revisedText) throw new Error('default contract aliases do not match the revision');

const manifest = {
  token: {
    id: 'revised-token',
    label: 'revised.wat',
    subtitle: 'Protocol 30 token in plain WAT: atomic __constructor + CAP-67/CAP-84 MuxedAddress, standard Brotli (zero custom tools)',
    codec: 'brotli-base2048',
    protocol: 30,
    hasEvents: false,
    tweet: revisedText,
    tweetUrl: 'https://x.com/kalepail/status/2136113908167365118',
    expectedSha256: sha256(revisedWasm),
    rawBytes: revisedWasm.length,
    packedBytes: revisedPacked.length,
    weightedLength: twitterText.parseTweet(revisedText).weightedLength,
    wasmUrl: './contracts/revised.wasm',
    sourceUrl: './contracts/revised.wat',
    sourceFile: 'revised.wat',
    importsCount: 14,
    localsCount: 0,
  },
};

fs.writeFileSync(path.join(PUBLIC, 'manifest.json'), JSON.stringify(manifest, null, 2) + '\n');
console.log(`Static manifest built: revised token (${revisedWasm.length} B -> ${revisedPacked.length} B -> ${manifest.token.weightedLength}/280 chars).`);

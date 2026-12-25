// What a web page cannot do itself, and nothing else. It never sees a key, and keeps nothing.
//   /peer/HOST               a WebSocket whose bytes go to that validator and back
//   /ledgers                 which contracts' XLM each of the newest 100 ledgers touched, from Stellar's public ledger files
//   /balance/ADDRESS/SINCE   a contract's XLM, if it changed after that ledger, from the state files in Stellar's public archive
import { connect } from 'cloudflare:sockets';
import { zstdDecompressSync } from 'node:zlib';

const PEERS = ['core-testnet1.stellar.org', 'core-testnet2.stellar.org', 'core-testnet3.stellar.org'];
const STORE = 'https://aws-public-blockchain.s3.us-east-2.amazonaws.com/', LEDGERS = 'v1.1/stellar/ledgers/testnet/2025-12-18/';
const ARCHIVE = 'https://history.stellar.org/prd/core-testnet/core_testnet_001/';
const FIRST = 6424283; // the ledger with the first wallet of this kind, so nothing has to be looked for before it

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url), [, what, ...rest] = url.pathname.split('/');
    if (!['peer', 'ledgers', 'balance'].includes(what)) return new Response('Not found', { status: 404 });
    if (what === 'ledgers') return Response.json(await ledgers(url.origin, ctx)); // not limited: it costs next to nothing, and many people can share an address
    const key = request.headers.get('CF-Connecting-IP') ?? '', busy = () => new Response('Too many requests', { status: 429 });
    if (!(await env.LIMIT.limit({ key })).success) return busy();
    if (what === 'peer') return peer(request, url, rest[0]);
    if (!/^C[A-Z2-7]{55}$/.test(rest[0]) || !/^\d{1,10}$/.test(rest[1])) return new Response('Bad request', { status: 400 });
    const found = await balance(rest[0], Math.max(rest[1], FIRST), url.origin, ctx, async () => (await env.LARGE.limit({ key })).success);
    return found ? Response.json(found) : busy();
  },
};

function peer(request, url, host) {
  if (request.headers.get('Upgrade') !== 'websocket') return new Response('Expected a WebSocket', { status: 426 });
  if (request.headers.get('Origin') !== url.origin || !PEERS.includes(host)) return new Response('Forbidden', { status: 403 });
  const [page, here] = Object.values(new WebSocketPair()), socket = connect({ hostname: host, port: 11625 }), out = socket.writable.getWriter();
  const end = () => { try { here.close(); } catch {} socket.close().catch(() => {}); };
  here.binaryType = 'arraybuffer';
  here.accept();
  here.addEventListener('message', m => { out.write(new Uint8Array(m.data)).catch(end); });
  here.addEventListener('close', end);
  socket.readable.pipeTo(new WritableStream({ write: b => here.send(b) })).then(end, end);
  return new Response(null, { status: 101, webSocket: page });
}

// For each ledger, the first 8 characters of the addresses. Everybody gets the same answer, so nobody has to say here which wallet is
// theirs. It is only a hint where to look: a browser proves what happened by itself. The store lists its newest files first.
let known = {}, until = 0; // what a file says never changes, so this only saves work. The store is asked once a second at most
async function ledgers(origin, ctx) {
  if (Date.now() < until) return known;
  const list = await fetch(`${STORE}?list-type=2&max-keys=101&prefix=${LEDGERS}`, { cf: { cacheTtl: 1 } }), saved = `${origin}/found/ledgers`;
  const files = [...(await list.text()).matchAll(/<Key>([^<]*--(\d+)\.xdr\.zst)<\/Key>/g)];
  if (!files.length) throw new Error(`The store answered ${list.status}`);
  if (!Object.keys(known).length) known = await (await caches.default.match(saved))?.json() ?? {};
  const before = known, all = await Promise.all(files.map(async ([, path, n]) => [n, before[n] ?? await names(path).catch(() => null)]));
  const now = Object.fromEntries(all.filter(([, found]) => found)); // one that cannot be read counts as missing
  if (Object.keys(now).some(n => !before[n])) ctx.waitUntil(caches.default.put(saved, Response.json(now, { headers: { 'Cache-Control': 'max-age=600' } })));
  until = Date.now() + (all.some(([, found]) => !found) ? 5000 : 1000);
  return known = now;
}
async function names(path) {
  const file = await fetch(STORE + path, { cf: { cacheTtlByStatus: { '200-299': 600, '300-599': 0 } } });
  if (!file.ok) throw new Error(`The store answered ${file.status}`);
  const b = zstdDecompressSync(await file.arrayBuffer(), { maxOutputLength: 2 ** 25 }), found = new Set();
  for (let at = 0; (at = b.indexOf(XLM_OF, at)) >= 0;) {
    at += XLM_OF.length;
    let v = 16n << 32n | BigInt(b.readUInt32BE(at)), name = ''; // as an address starts: what kind it is, then what it is
    for (let i = 8; i--; v >>= 5n) name = BASE32[v & 31n] + name;
    found.add(name);
  }
  return [...found];
}

// The state of every 64th ledger is published as a list of files, from the newest changes to the oldest. The first one that has an
// entry has its current value. XLM that did not move for about 30 days is taken out of that list and put into a second one, in the file at
// the same place, so the two are read in pairs. See spec/06-ledger-state-from-archives.md. may() is asked before the small ones, and before each large one.
async function balance(address, since, origin, ctx, may) {
  const newest = await fetch(`${ARCHIVE}.well-known/stellar-history.json`, { cf: { cacheTtl: 5 } });
  const state = await newest.json(), ledger = state.currentLedger, at = Date.parse(newest.headers.get('Last-Modified'));
  if (ledger <= since) return { ledger, at, stroops: null };
  if (!await may()) return null;
  const large = state.currentBuckets.flatMap((l, i) => ['curr', 'snap'].map(k => [l[k], state.hotArchiveBuckets[i][k]])), small = large.splice(0, 10), key = entryKey(address);
  const enough = f => f.stroops !== null || f.oldest <= since; // all that follows is older
  const both = async pair => {
    const [live, archived] = await Promise.all(pair.map(hash => search(hash, key)));
    return { stroops: live.stroops ?? archived.stroops, oldest: live.oldest };
  };
  let found = (await Promise.all(small.map(both))).find(enough);
  for (const pair of large) {
    if (found) break;
    // A file never changes, so neither does what was found in it.
    const known = `${origin}/found/${pair}/${address}`;
    let f = await (await caches.default.match(known))?.json();
    if (!f) {
      if (!await may()) return null;
      f = await both(pair);
      ctx.waitUntil(caches.default.put(known, Response.json(f, { headers: { 'Cache-Control': 'max-age=2592000' } })));
    }
    if (enough(f)) found = f;
  }
  return { ledger, at, stroops: found?.stroops ?? null };
}

// Name of the entry with a contract's XLM: contract, key, durability. The XLM contract's address follows from the network's name.
const BASE32 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567', XLM_OF = Uint8Array.from(('00000001d7928b72c2703ccfeaf7eb9ff4ef4d504a55a8b979fc9b450ea2c842b4d1ce61' +
  '0000001000000001000000020000000f0000000742616c616e6365000000001200000001').match(/../g), b => parseInt(b, 16));
function entryKey(address) {
  let bits = '';
  for (const c of address) bits += BASE32.indexOf(c).toString(2).padStart(5, '0');
  const id = bits.slice(8, 264).match(/.{8}/g).map(b => parseInt(b, 2)); // after the version, before the checksum
  return new Uint8Array([...XLM_OF, ...id, 0, 0, 0, 1]);
}

// Reads one file to its end. Its name is the hash of what is in it. oldest: the ledger of the oldest change in it.
async function search(hash, key) {
  let oldest = 0xffffffff, stroops = null, had = 0, b = new Uint8Array(2 ** 18), v = new DataView(b.buffer);
  if (/^0*$/.test(hash)) return { stroops, oldest };
  const file = await fetch(`${ARCHIVE}bucket/${hash.slice(0, 2)}/${hash.slice(2, 4)}/${hash.slice(4, 6)}/bucket-${hash}.xdr.gz`);
  if (!file.ok) throw new Error(`The archive answered ${file.status}`);
  const is = at => { for (let i = key.length; i--;) if (b[at + i] !== key[i]) return false; return true; };
  const rows = () => {
    let at = 0;
    while (at + 4 <= had) { // length | 0 or 2: has this value, 1: is in the other list now, -1: about the file | ledger | kind of entry | ...
      const n = v.getUint32(at) & 0x7fffffff, r = at + 4;
      if (r + n > had) break;
      const type = v.getInt32(r);
      if (type === 0 || type === 2) {
        oldest = Math.min(oldest, v.getUint32(r + 4));
        if (v.getUint32(r + 8) === 6 && is(r + 16)) stroops = amount(v, r + 16 + key.length);
      }
      at = r + n;
    }
    b.copyWithin(0, at, had); had -= at;
  };
  const digest = new crypto.DigestStream('SHA-256'), hashed = digest.getWriter();
  for await (const chunk of file.body.pipeThrough(new DecompressionStream('gzip'))) { // some 4 KB each, so many are looked at together
    hashed.write(chunk);
    if (had + chunk.length > b.length) rows();
    if (had + chunk.length > b.length) { const more = new Uint8Array(2 * (had + chunk.length)); more.set(b.subarray(0, had)); b = more; v = new DataView(b.buffer); }
    b.set(chunk, had); had += chunk.length;
  }
  rows();
  await hashed.close();
  if ([...new Uint8Array(await digest.digest)].map(x => x.toString(16).padStart(2, '0')).join('') !== hash || had) throw new Error('A file from the archive is damaged');
  return { stroops, oldest };
}
function amount(v, at) { // a map of three things, the first of which is "amount": 128 bits
  if (v.getUint32(at) !== 17 || v.getUint32(at + 12) !== 15 || v.getUint32(at + 28) !== 10) throw new Error('A balance has a form this page does not know');
  return String(v.getBigInt64(at + 32) << 64n | v.getBigUint64(at + 40));
}

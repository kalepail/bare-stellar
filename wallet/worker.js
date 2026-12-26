// What a web page cannot do itself, and nothing else. It never sees a key, and keeps only copies of what is public.
//   /peer/HOST               a WebSocket whose bytes go to that validator and back
//   /ledgers                 which contracts' XLM each of the newest 100 ledgers touched, from Stellar's public ledger files
//   /balance/TOKEN/ADDRESS/SINCE   how much of a token a contract has, if that changed after that ledger, from the state files in Stellar's
//                                  public archive. XLM is a token too
//   /token/TOKEN             whether that is a token made of the contract in coins/, from the same files
//   /keys/ADDRESS/SINCE      the keys that a wallet obeys, if that changed after that ledger, from the same files
import { connect } from 'cloudflare:sockets';
import { zstdDecompressSync } from 'node:zlib';

const PEERS = ['core-testnet1.stellar.org', 'core-testnet2.stellar.org', 'core-testnet3.stellar.org'];
const STORE = 'https://aws-public-blockchain.s3.us-east-2.amazonaws.com/', LEDGERS = 'v1.1/stellar/ledgers/testnet/2025-12-18/';
const ARCHIVE = 'https://history.stellar.org/prd/core-testnet/core_testnet_001/';
const FIRST = 6424283; // the ledger with the first wallet of this kind, so nothing has to be looked for before it. The token in coins/ is newer
const TOKEN_CODE = '545a9a46ba7d1ea747452b2a86b80c79e1c7e66e2d0ee4f723c66023eebd0f9f'; // coins/coins.wasm
const WALLET_CODE = '9dd9a13e9a5cd50e6c9eb3a20cf7ed0e7a81d77b721c87ec2d2946f967f0da0a'; // pq/pq.wat (209 bytes)
const KEEP = 4096; // bytes of an entry's value kept by search: enough for 84 wallet keys

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url), [, what, ...rest] = url.pathname.split('/');
    if (rest.length !== { peer: 1, ledgers: 0, balance: 3, token: 1, keys: 2 }[what]) return new Response('Not found', { status: 404 });
    if (what === 'ledgers') return Response.json(await ledgers(url.origin, ctx)); // not limited: it costs next to nothing, and many people can share an address
    const key = net(request.headers.get('CF-Connecting-IP') ?? ''), busy = () => new Response('Too many requests', { status: 429 });
    if (!(await env.LIMIT.limit({ key })).success) return busy();
    if (what === 'peer') return peer(request, url, rest[0]);
    const contract = a => /^C[A-Z2-7]{55}$/.test(a), may = async () => (await env.LARGE.limit({ key })).success && (await env.ALL.limit({ key: '' })).success, [token, address] = rest, since = what === 'token' ? FIRST : rest.at(-1);
    if (!contract(token) || (what === 'balance' && !contract(address)) || !/^\d{1,10}$/.test(since)) return new Response('Bad request', { status: 400 });
    const found = await lookup(what === 'balance' ? balanceKey(token, address) : instanceKey(token), Math.max(since, FIRST), url, ctx, may);
    if (!found) return busy();
    const { value, ...about } = found;
    return Response.json(what === 'token' ? { ours: value?.startsWith(OUR_CODE) ?? false } : what === 'keys' ? { ledger: about.ledger, at: about.at, keys: value ? keysOf(value) : null } : { ...about, amount: value ? amount(value) : null });
  },
};

// One IPv6 customer has a /64 or more, so that much counts as one visitor. Cloudflare writes an address in its shortest form.
function net(ip) {
  const [a, b] = ip.split('::').map(x => x.split(':'));
  return ip.includes(':') ? (b ? [...a, ...Array(8 - a.length - b.length).fill('0'), ...b] : a).slice(0, 4).join(':') : ip;
}

function peer(request, url, host) {
  if (request.headers.get('Upgrade') !== 'websocket') return new Response('Expected a WebSocket', { status: 426 });
  if (request.headers.get('Origin') !== url.origin || !PEERS.includes(host)) return new Response('Forbidden', { status: 403 });
  const [page, here] = Object.values(new WebSocketPair()), socket = connect({ hostname: host, port: 11625 }), out = socket.writable.getWriter();
  const end = () => { try { here.close(); } catch {} socket.close().catch(() => {}); };
  here.binaryType = 'arraybuffer';
  here.accept();
  let left = 2 ** 22; // bytes that a page may send. A payment has about 7 KB, and is sent some dozens of times at most
  here.addEventListener('message', m => {
    if (!((left -= m.data.byteLength) >= 0)) return end(); // nor if it is text, which has no byteLength
    out.write(new Uint8Array(m.data)).catch(end);
  });
  here.addEventListener('close', end);
  socket.readable.pipeTo(new WritableStream({ write: b => here.send(b) })).then(end, end);
  return new Response(null, { status: 101, webSocket: page });
}

// For each ledger, the first 8 characters of the addresses. Everybody gets the same answer, so nobody has to say here which wallet is
// theirs. It is only a hint where to look: a browser proves what happened by itself. The store lists its newest files first.
let known = {}, until = 0; // what a file says never changes, so this only saves work. The store is asked once a second at most
const some = now => { if (!Object.keys(now).length) throw new Error('The store lists files and does not give them'); return now; }; // no ledgers at all would mean that there is a new network
async function ledgers(origin, ctx) {
  if (Date.now() < until) return some(known);
  if (Object.keys(known).length) until = Date.now() + 1000; // while one visitor waits for the newest, the others get these
  const list = await fetch(`${STORE}?list-type=2&max-keys=101&prefix=${LEDGERS}`, { cf: { cacheTtl: 1 } }), saved = `${origin}/found/ledgers`;
  const files = [...(await list.text()).matchAll(/<Key>([^<]*--(\d+)\.xdr\.zst)<\/Key>/g)];
  if (!files.length) throw new Error(`The store answered ${list.status}`);
  if (!Object.keys(known).length) known = await (await caches.default.match(saved))?.json() ?? {};
  const before = known, all = await Promise.all(files.map(async ([, path, n]) => [n, before[n] ?? await names(path).catch(() => null)]));
  const now = Object.fromEntries(all.filter(([, found]) => found)); // one that cannot be read counts as missing
  until = Date.now() + (all.some(([, found]) => !found) ? 5000 : 1000);
  if (Object.keys(some(now)).some(n => !before[n])) ctx.waitUntil(caches.default.put(saved, Response.json(now, { headers: { 'Cache-Control': 'max-age=600' } })));
  return known = now;
}
async function names(path) {
  const file = await fetch(STORE + path, { cf: { cacheTtlByStatus: { '200-299': 600, '300-599': 0 } }, signal: AbortSignal.timeout(5000) });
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
// entry has its current value. What was archived is taken out of that list and put into a second one, in the file at the same place, so the
// two are read in pairs. See spec/06-ledger-state-from-archives.md. One entry is looked for, unless it has not changed after `since`. may() is asked before the small files, and before each large one.
async function lookup(key, since, url, ctx, may) {
  const newest = await fetch(`${ARCHIVE}.well-known/stellar-history.json`, { cf: { cacheTtl: 5 } });
  const state = await newest.json(), ledger = state.currentLedger, at = Date.parse(newest.headers.get('Last-Modified'));
  const pairs = state.currentBuckets.flatMap((l, i) => ['curr', 'snap'].map(k => [l[k], state.hotArchiveBuckets[i][k]]));
  const enough = f => f.value || f.oldest <= since; // all that follows is older
  const both = async pair => {
    const [live, archived] = await Promise.all(pair.map(hash => search(hash, key)));
    return { ...live.value ? live : archived, oldest: live.oldest };
  };
  // A file never changes, so neither does what was found in it. That is worth keeping for the large ones, under what was looked for: an address
  // can be written in more than one way.
  const kept = async pair => {
    if (pair.every(empty)) return both(pair);
    const name = `${url.origin}/found/${KEEP}/${pair}/${[...key].map(byte).join('')}`, known = await (await caches.default.match(name))?.json();
    if (known) return known;
    if (!await may()) return null;
    const f = await both(pair);
    ctx.waitUntil(caches.default.put(name, Response.json(f, { headers: { 'Cache-Control': 'max-age=2592000' } })));
    return f;
  };
  if (ledger > since) {
    if (!await may()) return null;
    let found = (await Promise.all(pairs.splice(0, 6).map(both))).find(enough) ?? (await Promise.all(pairs.splice(0, 4).map(both))).find(enough); // some 1 MB, then 5
    while (!found && pairs.length) {
      const f = await kept(pairs.shift());
      if (!f) return null;
      if (enough(f)) found = f;
    }
    if (found?.changed > since) return { ledger, at, changed: found.changed, value: found.value };
  }
  return { ledger, at, changed: null, value: null };
}

// Names of entries: contract, key, durability. Stellar's own token contract and OpenZeppelin's keep a balance under the word "Balance" and the
// address. XLM's contract has an address that follows from the network's name.
const BASE32 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567', hex = s => Uint8Array.from(s.match(/../g) ?? [], b => parseInt(b, 16)), WORD = '0000001000000001000000020000000f0000000742616c616e636500';
const XLM_OF = hex('00000001d7928b72c2703ccfeaf7eb9ff4ef4d504a55a8b979fc9b450ea2c842b4d1ce61' + WORD + '0000001200000001');
const OUR_CODE = '0000001300000000' + TOKEN_CODE;          // how such an instance begins
const WALLET_KEYS = '0000001300000000' + WALLET_CODE + '0000000100000001000000010000001100000001'; // wallet instance, storage(void -> map)
function contractId(address) {
  let bits = '';
  for (const c of address) bits += BASE32.indexOf(c).toString(2).padStart(5, '0');
  return bits.slice(8, 264).match(/.{4}/g).map(b => parseInt(b, 2).toString(16)).join(''); // after the version, before the checksum
}
const entryKey = (token, key) => hex(`00000001${contractId(token)}${key}00000001`);
const balanceKey = (token, address) => entryKey(token, `${WORD}0000001200000001${contractId(address)}`);
const instanceKey = token => entryKey(token, '00000014');

// Reads one file to its end. Its name is the hash of what is in it. oldest: the ledger of the oldest change in it. value: how the entry's value
// begins, in hex. changed: since which ledger it has that.
async function search(hash, key) {
  if (empty(hash)) return { oldest: 0xffffffff };
  let oldest = 0xffffffff, found = {}, had = 0, b = new Uint8Array(2 ** 18), v = new DataView(b.buffer);
  const file = await fetch(`${ARCHIVE}bucket/${hash.slice(0, 2)}/${hash.slice(2, 4)}/${hash.slice(4, 6)}/bucket-${hash}.xdr.gz`);
  if (!file.ok) throw new Error(`The archive answered ${file.status}`);
  const is = (at, end) => { if (at + key.length > end) return false; for (let i = key.length; i--;) if (b[at + i] !== key[i]) return false; return true; };
  const rows = () => {
    let at = 0;
    while (at + 4 <= had) { // length | 0 or 2: has this value, 1: is in the other list now, -1: about the file | ledger | kind of entry | ...
      const n = v.getUint32(at) & 0x7fffffff, r = at + 4, end = r + n;
      if (end > had) break;
      const type = v.getInt32(r);
      if (type === 0 || type === 2) {
        const changed = v.getUint32(r + 4);
        oldest = Math.min(oldest, changed);
        if (v.getUint32(r + 8) === 6 && is(r + 16, end)) found = { changed, value: [...b.subarray(r + 16 + key.length, Math.min(end, r + 16 + key.length + KEEP))].map(byte).join('') };
      }
      at = end;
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
  if ([...new Uint8Array(await digest.digest)].map(byte).join('') !== hash || had) throw new Error('A file from the archive is damaged');
  return { ...found, oldest };
}
const empty = hash => /^0*$/.test(hash); // there is no such file
const byte = x => x.toString(16).padStart(2, '0');
const MAP = '000000110000000100000003' + '0000000f00000006616d6f756e740000'; // of three things, the first of which is "amount"
function amount(value) { // 128 bits, by themselves or in that map
  const n = value.startsWith(MAP) ? value.slice(MAP.length) : value;
  if (!/^0000000a[0-9a-f]{32}/.test(n)) throw new Error('A balance has a form this page does not know');
  return String(BigInt.asIntN(128, BigInt(`0x${n.slice(8, 40)}`)));
}
function keysOf(value) { // the wallet's map of 32-byte key hashes -> empty bytes
  if (!value.startsWith(WALLET_KEYS) || value.length < WALLET_KEYS.length + 8) return null;
  const count = parseInt(value.slice(WALLET_KEYS.length, WALLET_KEYS.length + 8), 16), need = WALLET_KEYS.length + 8 + count * 96;
  if (need > value.length) { if (value.length === 2 * KEEP) throw new Error('Too many keys'); return null; }
  const out = [];
  for (let i = 0, at = WALLET_KEYS.length + 8; i < count; i++, at += 96) {
    const m = value.slice(at, at + 96).match(/^0000000d00000020([0-9a-f]{64})0000000d00000000$/);
    if (!m) return null;
    out.push(m[1]);
  }
  return out;
}

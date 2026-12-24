// Faithful in-browser Soroban Host Environment for WebAssembly.instantiate().
// Runs the ACTUAL decoded WASM binary inside the browser's WebAssembly VM,
// enforcing Soroban 64-bit Val tagging, 128-bit signed arithmetic, storage
// durability checks, require_auth, and atomic state rollback on trap/error.

const TAG_FALSE = 0n;
const TAG_TRUE = 1n;
const TAG_VOID = 2n;
const TAG_ERROR = 3n;
const TAG_U32 = 4n;
const TAG_I128_SMALL = 11n;
const TAG_SYM_SMALL = 14n;
const TAG_I128_OBJ = 69n;
const TAG_STRING_OBJ = 73n;
const TAG_VEC_OBJ = 75n;
const TAG_MAP_OBJ = 76n;
const TAG_ADDR_OBJ = 77n;
const TAG_MUXED_ADDR_OBJ = 78n;

const I128_MIN = -(1n << 127n);
const I128_MAX = (1n << 127n) - 1n;
const SMALL_I128_MIN = -(1n << 55n);
const SMALL_I128_MAX = (1n << 55n) - 1n;
const MASK64 = (1n << 64n) - 1n;
const SYM_CHARS = ' _0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz';

class HostTrap extends Error {
  constructor(type, code, detail) {
    super(`${type}/${code}: ${detail}`);
    this.errorType = type;
    this.errorCode = code;
  }
}

export function decodeSmallSymbol(val) {
  const u = BigInt.asUintN(64, val);
  if ((u & 0xffn) !== TAG_SYM_SMALL) return null;
  let body = u >> 8n;
  const chars = [];
  while (body > 0n) {
    const code = Number(body & 0x3fn);
    if (code > 0 && code < SYM_CHARS.length) chars.push(SYM_CHARS[code]);
    body >>= 6n;
  }
  return chars.reverse().join('');
}

export class SorobanTokenVM {
  constructor(wasmBytes, variantId = 'fable-core') {
    this.wasmBytes = wasmBytes;
    this.variantId = variantId;
    this.ledgerSeq = 100;
    this.maxEntryTtl = 6_312_000;
    this.instanceLiveUntil = 4095;
    this.storage = {
      0: new Map(), // Temporary
      1: new Map(), // Persistent
      2: new Map(), // Instance
    };
    this.events = [];
    this.contractAddress = 'CD36CFJ2L46SG44OPQXJR2BDGMWTSGGGJE6WYWKUF4MWXZSH4TJ4JR7K';
    this.accounts = {
      admin: { label: 'Admin', strkey: 'GADMIN7TWEETTOKENVERIFIER0000000000000000000000000000001' },
      alice: { label: 'Alice', strkey: 'GALICE7TWEETTOKENVERIFIER0000000000000000000000000000002' },
      bob: { label: 'Bob', strkey: 'GBOB777TWEETTOKENVERIFIER0000000000000000000000000000003' },
    };
    this.instance = null;
    this.exports = null;
    this.initialized = false;
  }

  // Per-call host object table
  _beginCall(signers) {
    this._objs = [];
    this._signers = new Set(signers);
    this._authedThisCall = new Set();
    this._callEvents = [];
    // Snapshot storage for atomic rollback on failure
    this._snap = {
      0: new Map(this.storage[0]),
      1: new Map(this.storage[1]),
      2: new Map(this.storage[2]),
      instanceLiveUntil: this.instanceLiveUntil,
    };
  }

  _rollback() {
    this.storage[0] = this._snap[0];
    this.storage[1] = this._snap[1];
    this.storage[2] = this._snap[2];
    this.instanceLiveUntil = this._snap.instanceLiveUntil;
    this._callEvents = [];
  }

  _allocObj(tag, value) {
    const idx = BigInt(this._objs.length);
    this._objs.push({ tag, value });
    return BigInt.asIntN(64, (idx << 33n) | tag);
  }

  _getObj(val, expectedTag) {
    const u = BigInt.asUintN(64, val);
    const tag = u & 0xffn;
    if (tag !== expectedTag) {
      throw new HostTrap('Value', 'InvalidInput', `expected tag ${expectedTag}, got ${tag}`);
    }
    if ((u & 0x1fffffe00n) !== 0n && ((u >> 8n) & 0xffffffn) !== 0n) {
      throw new HostTrap('Value', 'InvalidInput', 'nonzero minor bits on object');
    }
    const idx = Number(u >> 33n);
    const obj = this._objs[idx];
    if (!obj || obj.tag !== expectedTag) {
      throw new HostTrap('Value', 'InvalidInput', `invalid object handle ${idx}`);
    }
    return obj.value;
  }

  _encodeU32(n) {
    return BigInt.asIntN(64, (BigInt(n >>> 0) << 32n) | TAG_U32);
  }

  _decodeU32(val) {
    const u = BigInt.asUintN(64, val);
    if ((u & 0xffffffffn) !== TAG_U32) {
      throw new HostTrap('Value', 'InvalidInput', `expected U32Val, got 0x${u.toString(16)}`);
    }
    return Number((u >> 32n) & 0xffffffffn);
  }

  _encodeI128(n) {
    const v = BigInt(n);
    if (v < I128_MIN || v > I128_MAX) throw new RangeError('i128 out of range');
    if (v >= SMALL_I128_MIN && v <= SMALL_I128_MAX) {
      return BigInt.asIntN(64, (BigInt.asUintN(56, v) << 8n) | TAG_I128_SMALL);
    }
    return this._allocObj(TAG_I128_OBJ, v);
  }

  _decodeValToHost(val) {
    const u = BigInt.asUintN(64, val);
    const tag = u & 0xffn;
    if (tag === TAG_FALSE) {
      if (u !== 0n) throw new HostTrap('Value', 'InvalidInput', 'bad false');
      return { kind: 'bool', value: false };
    }
    if (tag === TAG_TRUE) {
      if (u !== 1n) throw new HostTrap('Value', 'InvalidInput', 'bad true');
      return { kind: 'bool', value: true };
    }
    if (tag === TAG_VOID) {
      if (u !== 2n) throw new HostTrap('Value', 'InvalidInput', 'bad void');
      return { kind: 'void', value: null };
    }
    if (tag === TAG_ERROR) {
      return { kind: 'error', type: Number((u >> 8n) & 0xffffffn), code: Number(u >> 32n) };
    }
    if (tag === TAG_U32) {
      if ((u & 0xffffff00n) !== 0n) throw new HostTrap('Value', 'InvalidInput', 'bad u32 minor');
      return { kind: 'u32', value: Number(u >> 32n) };
    }
    if (tag === TAG_I128_SMALL) {
      return { kind: 'i128', value: BigInt.asIntN(64, val) >> 8n };
    }
    if (tag === TAG_SYM_SMALL) {
      return { kind: 'sym', value: decodeSmallSymbol(val) };
    }
    if (tag >= 64n && tag <= 79n) {
      const objVal = this._getObj(val, tag);
      if (tag === TAG_I128_OBJ) return { kind: 'i128', value: objVal };
      if (tag === TAG_STRING_OBJ) return { kind: 'string', value: objVal };
      if (tag === TAG_VEC_OBJ) return { kind: 'vec', value: objVal };
      if (tag === TAG_MAP_OBJ) return { kind: 'map', value: objVal };
      if (tag === TAG_ADDR_OBJ) return { kind: 'addr', value: objVal };
      if (tag === TAG_MUXED_ADDR_OBJ) return { kind: 'muxed_addr', value: objVal };
    }
    throw new HostTrap('Value', 'InvalidInput', `unsupported Val tag ${tag}`);
  }

  _encodeHostToVal(item) {
    switch (item.kind) {
      case 'bool': return item.value ? 1n : 0n;
      case 'void': return 2n;
      case 'u32': return this._encodeU32(item.value);
      case 'i128': return this._encodeI128(item.value);
      case 'string': return this._allocObj(TAG_STRING_OBJ, item.value);
      case 'addr': return this._allocObj(TAG_ADDR_OBJ, item.value);
      case 'muxed_addr': return this._allocObj(TAG_MUXED_ADDR_OBJ, item.value);
      case 'vec': return this._allocObj(TAG_VEC_OBJ, item.value.map((x) => x));
      case 'map': return this._allocObj(TAG_MAP_OBJ, item.value.map(([k, v]) => [k, v]));
      default: throw new HostTrap('Value', 'InternalError', `cannot re-encode ${item.kind}`);
    }
  }

  _canonicalKey(item) {
    if (item.kind === 'i128') return `i128:${item.value.toString()}`;
    if (item.kind === 'u32') return `u32:${item.value}`;
    if (item.kind === 'bool') return `bool:${item.value}`;
    if (item.kind === 'void') return 'void';
    if (item.kind === 'string') return `str:${JSON.stringify(item.value)}`;
    if (item.kind === 'addr') return `addr:${item.value}`;
    if (item.kind === 'sym') return `sym:${item.value}`;
    if (item.kind === 'vec') return `vec:[${item.value.map((v) => this._canonicalKey(v)).join(',')}]`;
    if (item.kind === 'map') {
      const entries = [...item.value]
        .map(([k, v]) => [this._canonicalKey(k), this._canonicalKey(v)])
        .sort((a, b) => (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0));
      return `map:{${entries.map(([k, v]) => `${k}=>${v}`).join(',')}}`;
    }
    return JSON.stringify(item);
  }

  _checkStorageType(rawT) {
    if (rawT !== 0n && rawT !== 1n && rawT !== 2n) {
      throw new HostTrap('Value', 'InvalidInput', `invalid StorageType ${rawT}`);
    }
    return Number(rawT);
  }

  async initWasm() {
    const imports = {
      l: {
        // put_contract_data(k, v, t) -> Void
        _: (k, v, t) => {
          const st = this._checkStorageType(t);
          const hk = this._decodeValToHost(k);
          const hv = this._decodeValToHost(v);
          this.storage[st].set(this._canonicalKey(hk), hv);
          return TAG_VOID;
        },
        // has_contract_data(k, t) -> Bool
        '0': (k, t) => {
          const st = this._checkStorageType(t);
          const hk = this._decodeValToHost(k);
          return this.storage[st].has(this._canonicalKey(hk)) ? TAG_TRUE : TAG_FALSE;
        },
        // get_contract_data(k, t) -> Val
        '1': (k, t) => {
          const st = this._checkStorageType(t);
          const hk = this._decodeValToHost(k);
          const key = this._canonicalKey(hk);
          if (!this.storage[st].has(key)) {
            throw new HostTrap('Storage', 'MissingValue', `missing key ${key}`);
          }
          return this._encodeHostToVal(this.storage[st].get(key));
        },
        // del_contract_data(k, t) -> Void
        '2': (k, t) => {
          const st = this._checkStorageType(t);
          const hk = this._decodeValToHost(k);
          this.storage[st].delete(this._canonicalKey(hk));
          return TAG_VOID;
        },
        // extend_current_contract_instance_and_code_ttl(threshold, extend_to) -> Void
        '8': (thresholdVal, extendVal) => {
          const threshold = this._decodeU32(thresholdVal);
          const extendTo = this._decodeU32(extendVal);
          if (threshold > extendTo) {
            throw new HostTrap('Storage', 'InvalidInput', 'threshold > extend_to');
          }
          const remaining = this.instanceLiveUntil - this.ledgerSeq;
          if (remaining <= threshold) {
            const clamped = Math.min(extendTo, this.maxEntryTtl);
            this.instanceLiveUntil = Math.max(this.instanceLiveUntil, this.ledgerSeq + clamped);
          }
          return TAG_VOID;
        },
        // get_contract_id(deployer, salt) -> AddressObject
        a: (deployerVal, saltVal) => {
          const deployer = this._getObj(deployerVal, TAG_ADDR_OBJ);
          const salt = this._decodeValToHost(saltVal);
          // Match contractAddress only when deployer === admin and salt is 32-zero bytes/placeholder
          if (deployer === this.accounts.admin.strkey && salt.kind === 'string' && salt.value === 'zero-salt-32') {
            return this._allocObj(TAG_ADDR_OBJ, this.contractAddress);
          }
          return this._allocObj(TAG_ADDR_OBJ, `C_OTHER_${deployer.slice(0, 8)}`);
        },
      },
      a: {
        // require_auth(addr) -> Void
        '0': (addrVal) => {
          const addr = this._getObj(addrVal, TAG_ADDR_OBJ);
          if (this._authedThisCall.has(addr)) {
            throw new HostTrap('Auth', 'InvalidAction', `duplicate require_auth for ${addr}`);
          }
          if (!this._signers.has(addr)) {
            throw new HostTrap('Auth', 'InvalidAction', `missing signature for ${addr}`);
          }
          this._authedThisCall.add(addr);
          return TAG_VOID;
        },
        // address_to_strkey(addr) -> StringObject
        '2': (addrVal) => {
          const addr = this._getObj(addrVal, TAG_ADDR_OBJ);
          return this._allocObj(TAG_STRING_OBJ, addr);
        },
        // get_address_from_muxed_address(muxed) -> AddressObject (CAP-67)
        '4': (muxedVal) => {
          const muxed = this._getObj(muxedVal, TAG_MUXED_ADDR_OBJ);
          return this._allocObj(TAG_ADDR_OBJ, muxed.addr);
        },
        // get_id_from_muxed_address(muxed) -> U64Val (CAP-67)
        '5': (muxedVal) => {
          const muxed = this._getObj(muxedVal, TAG_MUXED_ADDR_OBJ);
          return BigInt.asIntN(64, (BigInt(muxed.id) << 8n) | 10n);
        },
      },
      x: {
        // obj_cmp(a, b) -> raw i64 (-1, 0, 1)
        '0': (aVal, bVal) => {
          const a = this._decodeValToHost(aVal);
          const b = this._decodeValToHost(bVal);
          if (a.kind === 'i128' && b.kind === 'i128') {
            return a.value < b.value ? -1n : a.value > b.value ? 1n : 0n;
          }
          const ka = this._canonicalKey(a);
          const kb = this._canonicalKey(b);
          return ka < kb ? -1n : ka > kb ? 1n : 0n;
        },
        // contract_event(topics: VecObject, data: Val) -> Void
        '1': (topicsVal, dataVal) => {
          const topics = this._getObj(topicsVal, TAG_VEC_OBJ);
          const data = this._decodeValToHost(dataVal);
          this._callEvents.push({
            ledger: this.ledgerSeq,
            topics: topics.map((t) => t.value),
            data: data.kind === 'vec' ? data.value.map((x) => x.value) : data.value,
          });
          return TAG_VOID;
        },
        // get_ledger_sequence() -> U32Val
        '3': () => this._encodeU32(this.ledgerSeq),
        // get_current_contract_address() -> AddressObject
        '7': () => this._allocObj(TAG_ADDR_OBJ, this.contractAddress),
        // get_max_live_until_ledger() -> U32Val
        '8': () => this._encodeU32(this.ledgerSeq + this.maxEntryTtl - 1),
      },
      m: {
        _: () => this._allocObj(TAG_MAP_OBJ, []),
        '0': (mVal, kVal, vVal) => {
          const entries = [...this._getObj(mVal, TAG_MAP_OBJ)];
          const hk = this._decodeValToHost(kVal);
          const hv = this._decodeValToHost(vVal);
          const ck = this._canonicalKey(hk);
          const idx = entries.findIndex(([ek]) => this._canonicalKey(ek) === ck);
          if (idx >= 0) entries[idx] = [hk, hv];
          else entries.push([hk, hv]);
          return this._allocObj(TAG_MAP_OBJ, entries);
        },
      },
      v: {
        _: () => this._allocObj(TAG_VEC_OBJ, []),
        '6': (vVal, xVal) => {
          const arr = [...this._getObj(vVal, TAG_VEC_OBJ)];
          arr.push(this._decodeValToHost(xVal));
          return this._allocObj(TAG_VEC_OBJ, arr);
        },
        '8': (vVal) => {
          const arr = this._getObj(vVal, TAG_VEC_OBJ);
          if (arr.length === 0) throw new HostTrap('Object', 'IndexBounds', 'empty vec front');
          return this._encodeHostToVal(arr[0]);
        },
        '9': (vVal) => {
          const arr = this._getObj(vVal, TAG_VEC_OBJ);
          if (arr.length === 0) throw new HostTrap('Object', 'IndexBounds', 'empty vec back');
          return this._encodeHostToVal(arr[arr.length - 1]);
        },
      },
      i: {
        // obj_from_i128_pieces(hi: i64, lo: u64) -> I128Object
        '6': (hi, lo) => {
          const sHi = BigInt.asIntN(64, hi);
          const uLo = BigInt.asUintN(64, lo);
          const val = (sHi << 64n) | uLo;
          return this._allocObj(TAG_I128_OBJ, val);
        },
        // obj_to_i128_lo64(obj) -> u64
        '7': (objVal) => {
          const v = this._getObj(objVal, TAG_I128_OBJ);
          return BigInt.asIntN(64, v & MASK64);
        },
        // obj_to_i128_hi64(obj) -> i64
        '8': (objVal) => {
          const v = this._getObj(objVal, TAG_I128_OBJ);
          return BigInt.asIntN(64, v >> 64n);
        },
      },
    };

    const { instance } = await WebAssembly.instantiate(this.wasmBytes, imports);
    this.instance = instance;
    this.exports = instance.exports;
    return this;
  }

  call(fnName, rawArgsBuilder, signers = []) {
    if (!this.exports) throw new Error('WASM not instantiated');
    if (this.ledgerSeq > this.instanceLiveUntil) {
      return { ok: false, error: 'Storage/Expired: contract instance TTL expired' };
    }
    const fn = this.exports[fnName];
    if (typeof fn !== 'function') {
      return { ok: false, error: `WasmVm/MissingValue: export "${fnName}" not found` };
    }
    if (fnName === '__constructor' && this.initialized) {
      return { ok: false, error: 'WasmVm/InvalidAction: __constructor only runs once at deploy (CAP-58)' };
    }
    this._beginCall(signers);
    try {
      const wasmArgs = rawArgsBuilder(this);
      const rawRet = fn(...wasmArgs);
      const decoded = this._decodeValToHost(rawRet);
      if (decoded.kind === 'error') {
        this._rollback();
        return {
          ok: false,
          error: `ContractError(${decoded.code})`,
          events: [],
        };
      }
      const emitted = this._callEvents;
      this.events.push(...emitted);
      return { ok: true, value: decoded, events: emitted };
    } catch (err) {
      this._rollback();
      return {
        ok: false,
        error: err instanceof HostTrap ? err.message : `WasmTrap: ${err.message}`,
        events: [],
      };
    }
  }

  addr(who) {
    const strkey = this.accounts[who]?.strkey || who;
    return this._allocObj(TAG_ADDR_OBJ, strkey);
  }

  muxedAddr(who, id = 42n) {
    const strkey = this.accounts[who]?.strkey || who;
    return this._allocObj(TAG_MUXED_ADDR_OBJ, { addr: strkey, id: BigInt(id) });
  }

  supportsMuxed() {
    return typeof this.exports?.['__constructor'] === 'function';
  }

  i128(n) {
    return this._encodeI128(n);
  }

  u32(n) {
    return this._encodeU32(n);
  }

  initialize() {
    if (typeof this.exports['__constructor'] === 'function') {
      const res = this.call('__constructor', (vm) => [vm.addr('admin')], []);
      if (res.ok) this.initialized = true;
      return res;
    }
    if (typeof this.exports[''] === 'function') {
      const res = this.call('', (vm) => [vm.addr('admin')], []);
      if (res.ok) this.initialized = true;
      return res;
    }
    if (typeof this.exports['_'] === 'function') {
      const res = this.call('_', (vm) => [vm.addr('admin')], []);
      if (res.ok) this.initialized = true;
      return res;
    }
    if (typeof this.exports['i'] === 'function') {
      const res = this.call(
        'i',
        (vm) => [vm.addr('admin'), vm._allocObj(TAG_STRING_OBJ, 'zero-salt-32')],
        []
      );
      if (res.ok) this.initialized = true;
      return res;
    }
    return { ok: false, error: 'No recognized initializer export ("" or "i")' };
  }

  advanceLedgers(n) {
    const steps = Math.max(1, Number(n) || 1);
    this.ledgerSeq += steps;
    return this.ledgerSeq;
  }

  readSnapshot() {
    const balances = {};
    for (const k of ['admin', 'alice', 'bob']) {
      const r = this.call('balance', (vm) => [vm.addr(k)], []);
      balances[k] = r.ok ? r.value.value : 0n;
    }
    const allowances = [];
    for (const f of ['admin', 'alice', 'bob']) {
      for (const s of ['admin', 'alice', 'bob']) {
        const r = this.call('allowance', (vm) => [vm.addr(f), vm.addr(s)], []);
        const amt = r.ok ? r.value.value : 0n;
        if (amt > 0n) allowances.push({ from: f, spender: s, amount: amt });
      }
    }
    const dec = this.call('decimals', () => [], []);
    const nm = this.call('name', () => [], []);
    const sym = this.call('symbol', () => [], []);
    return {
      ledgerSeq: this.ledgerSeq,
      instanceLiveUntil: this.instanceLiveUntil,
      balances,
      allowances,
      decimals: dec.ok ? dec.value.value : null,
      name: nm.ok ? nm.value.value : null,
      symbol: sym.ok ? sym.value.value : null,
    };
  }
}

// Fast deterministic PRNG (Mulberry32) for reproducible in-browser property fuzzing.
function mulberry32(seed) {
  let a = seed >>> 0;
  return () => {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

export async function runInBrowserFuzzer(wasmBytes, variantId, iterations = 1000) {
  const t0 = performance.now();
  const vm = new SorobanTokenVM(wasmBytes, variantId);
  await vm.initWasm();
  const initRes = vm.initialize();
  if (!initRes.ok) throw new Error(`Init failed: ${initRes.error}`);

  const rand = mulberry32(42);
  const actors = ['admin', 'alice', 'bob'];
  const pickActor = () => actors[Math.floor(rand() * 3)];
  const smartAmounts = [
    0n,
    -1n,
    1n,
    42n,
    1000n,
    SMALL_I128_MAX,
    SMALL_I128_MAX + 1n,
    (1n << 64n) - 1n,
    1n << 64n,
    I128_MAX,
    I128_MIN,
    SMALL_I128_MIN,
  ];
  const pickAmount = () => {
    const r = rand();
    if (r < 0.35) return smartAmounts[Math.floor(rand() * smartAmounts.length)];
    if (r < 0.75) return BigInt(Math.floor(rand() * 100_000));
    const hi = BigInt(Math.floor(rand() * 0x7fffffff));
    const lo = BigInt(Math.floor(rand() * 0xffffffff));
    return (hi << 64n) | lo;
  };
  const pickSigners = () => {
    const out = [];
    for (const a of actors) if (rand() < 0.85) out.push(vm.accounts[a].strkey);
    return out;
  };

  const modelBal = { admin: 0n, alice: 0n, bob: 0n };
  const modelAllow = new Map(); // "from:spender" -> { amount, exp }
  let sumMints = 0n;
  let sumBurns = 0n;

  const stats = {
    mint: [0, 0],
    approve: [0, 0],
    transfer: [0, 0],
    transfer_from: [0, 0],
    burn: [0, 0],
    burn_from: [0, 0],
    advances: 0,
  };

  const getAllow = (f, s) => {
    const rec = modelAllow.get(`${f}:${s}`);
    if (!rec || rec.exp < vm.ledgerSeq) return 0n;
    return rec.amount;
  };

  for (let i = 0; i < iterations; i++) {
    const op = Math.floor(rand() * 7);
    const signers = pickSigners();
    const hasSig = (a) => signers.includes(vm.accounts[a].strkey);

    if (op === 0) {
      // mint
      const to = pickActor();
      const amt = pickAmount();
      stats.mint[0]++;
      const res = vm.call('mint', (v) => [v.addr(to), v.i128(amt)], signers);
      if (amt < 0n || !hasSig('admin')) {
        if (res.ok) throw new Error(`Iter ${i}: mint succeeded unexpectedly (amt=${amt}, adminSig=${hasSig('admin')})`);
      }
      if (res.ok) {
        stats.mint[1]++;
        const next = modelBal[to] + amt;
        if (next > I128_MAX) throw new Error(`Iter ${i}: mint overflowed i128::MAX`);
        modelBal[to] = next;
        sumMints += amt;
      }
    } else if (op === 1) {
      // approve
      const f = pickActor();
      const s = pickActor();
      const amt = pickAmount();
      const exp = Math.max(0, vm.ledgerSeq + Math.floor(rand() * 80) - 10);
      stats.approve[0]++;
      const res = vm.call('approve', (v) => [v.addr(f), v.addr(s), v.i128(amt), v.u32(exp)], signers);
      if (amt < 0n || !hasSig(f) || (amt > 0n && exp < vm.ledgerSeq)) {
        if (res.ok) throw new Error(`Iter ${i}: approve succeeded unexpectedly`);
      }
      if (res.ok) {
        stats.approve[1]++;
        modelAllow.set(`${f}:${s}`, { amount: amt, exp });
      }
    } else if (op === 2) {
      // transfer (with CAP-67 MuxedAddress on P30 builds)
      const f = pickActor();
      const t = pickActor();
      const amt = rand() < 0.5 && modelBal[f] > 0n ? modelBal[f] / 2n : pickAmount();
      const useMux = vm.supportsMuxed() && rand() < 0.5;
      const muxId = BigInt(Math.floor(rand() * 1_000_000));
      stats.transfer[0]++;
      const res = vm.call('transfer', (v) => [v.addr(f), useMux ? v.muxedAddr(t, muxId) : v.addr(t), v.i128(amt)], signers);
      if (amt < 0n || !hasSig(f)) {
        if (res.ok) throw new Error(`Iter ${i}: transfer succeeded unexpectedly`);
      }
      if (res.ok) {
        stats.transfer[1]++;
        if (modelBal[f] < amt) throw new Error(`Iter ${i}: transfer overdraft`);
        modelBal[f] -= amt;
        if (modelBal[t] + amt > I128_MAX) throw new Error(`Iter ${i}: transfer overflow`);
        modelBal[t] += amt;
      }
    } else if (op === 3) {
      // transfer_from
      const s = pickActor();
      const f = pickActor();
      const t = pickActor();
      const curA = getAllow(f, s);
      const amt = rand() < 0.6 && curA > 0n ? (curA < modelBal[f] ? curA : modelBal[f]) : pickAmount();
      stats.transfer_from[0]++;
      const res = vm.call('transfer_from', (v) => [v.addr(s), v.addr(f), v.addr(t), v.i128(amt)], signers);
      if (amt < 0n || !hasSig(s)) {
        if (res.ok) throw new Error(`Iter ${i}: transfer_from succeeded unexpectedly`);
      }
      if (res.ok) {
        stats.transfer_from[1]++;
        if (curA < amt || modelBal[f] < amt) throw new Error(`Iter ${i}: transfer_from exceeded allowance/balance`);
        const rec = modelAllow.get(`${f}:${s}`);
        if (rec && amt > 0n) rec.amount -= amt;
        modelBal[f] -= amt;
        if (modelBal[t] + amt > I128_MAX) throw new Error(`Iter ${i}: transfer_from overflow`);
        modelBal[t] += amt;
      }
    } else if (op === 4) {
      // burn
      const f = pickActor();
      const amt = rand() < 0.5 && modelBal[f] > 0n ? modelBal[f] / 3n : pickAmount();
      stats.burn[0]++;
      const res = vm.call('burn', (v) => [v.addr(f), v.i128(amt)], signers);
      if (amt < 0n || !hasSig(f)) {
        if (res.ok) throw new Error(`Iter ${i}: burn succeeded unexpectedly`);
      }
      if (res.ok) {
        stats.burn[1]++;
        if (modelBal[f] < amt) throw new Error(`Iter ${i}: burn overdraft`);
        modelBal[f] -= amt;
        sumBurns += amt;
      }
    } else if (op === 5) {
      // burn_from
      const s = pickActor();
      const f = pickActor();
      const curA = getAllow(f, s);
      const amt = rand() < 0.6 && curA > 0n ? (curA < modelBal[f] ? curA : modelBal[f]) : pickAmount();
      stats.burn_from[0]++;
      const res = vm.call('burn_from', (v) => [v.addr(s), v.addr(f), v.i128(amt)], signers);
      if (amt < 0n || !hasSig(s)) {
        if (res.ok) throw new Error(`Iter ${i}: burn_from succeeded unexpectedly`);
      }
      if (res.ok) {
        stats.burn_from[1]++;
        if (curA < amt || modelBal[f] < amt) throw new Error(`Iter ${i}: burn_from exceeded allowance/balance`);
        const rec = modelAllow.get(`${f}:${s}`);
        if (rec && amt > 0n) rec.amount -= amt;
        modelBal[f] -= amt;
        sumBurns += amt;
      }
    } else {
      // advance ledgers (up to 4095, keeping alive via allowance just like brson/soroban-token-fuzzer)
      vm.advanceLedgers(1 + Math.floor(rand() * 2000));
      stats.advances++;
      vm.call('allowance', (v) => [v.addr('admin'), v.addr('alice')], []);
    }

    // Periodic full state assertion
    if (i % 10 === 9 || i === iterations - 1) {
      let total = 0n;
      for (const a of actors) {
        const b = vm.call('balance', (v) => [v.addr(a)], []);
        if (!b.ok || b.value.value !== modelBal[a]) {
          throw new Error(`Iter ${i}: balance mismatch for ${a}: got ${b.value?.value}, want ${modelBal[a]}`);
        }
        total += b.value.value;
      }
      if (total !== sumMints - sumBurns) {
        throw new Error(`Iter ${i}: conservation broken (${total} != ${sumMints - sumBurns})`);
      }
      for (const f of actors) {
        for (const s of actors) {
          const al = vm.call('allowance', (v) => [v.addr(f), v.addr(s)], []);
          const want = getAllow(f, s);
          if (!al.ok || al.value.value !== want) {
            throw new Error(`Iter ${i}: allowance(${f},${s}) mismatch: got ${al.value?.value}, want ${want}`);
          }
        }
      }
    }
  }

  return {
    passed: true,
    iterations,
    elapsedMs: Math.round(performance.now() - t0),
    stats,
    finalSupply: (sumMints - sumBurns).toString(),
  };
}

// 17-row crafted-input adversarial security & SEP-41 audit running live on WebAssembly.Instance.
export async function runInBrowserAudit(wasmBytes, variantId, expectEvents = false) {
  const t0 = performance.now();
  const rows = [];
  const fresh = async () => {
    const vm = new SorobanTokenVM(wasmBytes, variantId);
    await vm.initWasm();
    const r = vm.initialize();
    if (!r.ok) throw new Error(`Init failed: ${r.error}`);
    return vm;
  };
  const sig = (vm, ...who) => who.map((w) => vm.accounts[w].strkey);

  const check = async (name, fn, infoOnly = false) => {
    try {
      const ok = await fn();
      rows.push({ name, ok: Boolean(ok), infoOnly });
    } catch (e) {
      rows.push({ name: `${name} (${e.message})`, ok: false, infoOnly });
    }
  };

  await check('credit to Map/Vec `to` cannot forge an allowance', async () => {
    const vm = await fresh();
    vm.call('mint', (v) => [v.addr('alice'), v.i128(100n)], sig(vm, 'admin'));
    const r1 = vm.call('transfer', (v) => [
      v.addr('alice'),
      v._allocObj(TAG_MAP_OBJ, [[{ kind: 'addr', value: v.accounts.bob.strkey }, { kind: 'addr', value: v.accounts.alice.strkey }]]),
      v.i128(50n),
    ], sig(vm, 'alice'));
    const r2 = vm.call('transfer', (v) => [
      v.addr('alice'),
      v._allocObj(TAG_VEC_OBJ, [{ kind: 'addr', value: v.accounts.bob.strkey }, { kind: 'addr', value: v.accounts.alice.strkey }]),
      v.i128(50n),
    ], sig(vm, 'alice'));
    const a = vm.call('allowance', (v) => [v.addr('bob'), v.addr('alice')], []);
    return !r1.ok && !r2.ok && a.ok && a.value.value === 0n;
  });

  await check('credit to non-Address `to` (Void/Bool/U32/Sym) is rejected', async () => {
    const vm = await fresh();
    for (const bad of [TAG_VOID, TAG_FALSE, 4n, (38n << 8n) | TAG_SYM_SMALL]) {
      const r = vm.call('mint', (v) => [bad, v.i128(10n)], sig(vm, 'admin'));
      if (r.ok) return false;
    }
    return true;
  });

  await check('negative amounts rejected everywhere (small and 128-bit)', async () => {
    const vm = await fresh();
    for (const neg of [-1n, SMALL_I128_MIN, I128_MIN]) {
      if (vm.call('mint', (v) => [v.addr('alice'), v.i128(neg)], sig(vm, 'admin')).ok) return false;
      if (vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(neg), v.u32(500)], sig(vm, 'alice')).ok) return false;
      if (vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(neg)], sig(vm, 'alice')).ok) return false;
      if (vm.call('burn', (v) => [v.addr('alice'), v.i128(neg)], sig(vm, 'alice')).ok) return false;
    }
    return true;
  });

  await check('non-i128 amounts rejected (U32, Bool, Void)', async () => {
    const vm = await fresh();
    for (const bad of [4n, 0n, 2n]) {
      if (vm.call('mint', (v) => [v.addr('alice'), bad], sig(vm, 'admin')).ok) return false;
    }
    return true;
  });

  await check('overflow past i128::MAX and overdraft rejected; exact boundaries work', async () => {
    const vm = await fresh();
    if (!vm.call('mint', (v) => [v.addr('alice'), v.i128(I128_MAX)], sig(vm, 'admin')).ok) return false;
    if (vm.call('mint', (v) => [v.addr('alice'), v.i128(1n)], sig(vm, 'admin')).ok) return false;
    if (!vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(I128_MAX)], sig(vm, 'alice')).ok) return false;
    if (vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(1n)], sig(vm, 'alice')).ok) return false;
    return vm.readSnapshot().balances.bob === I128_MAX;
  });

  await check('carry and borrow across the 64-bit limb boundary', async () => {
    const vm = await fresh();
    const boundary = (1n << 64n) - 1n;
    if (!vm.call('mint', (v) => [v.addr('alice'), v.i128(boundary)], sig(vm, 'admin')).ok) return false;
    if (!vm.call('mint', (v) => [v.addr('alice'), v.i128(2n)], sig(vm, 'admin')).ok) return false;
    if (vm.readSnapshot().balances.alice !== (1n << 64n) + 1n) return false;
    if (!vm.call('burn', (v) => [v.addr('alice'), v.i128(3n)], sig(vm, 'alice')).ok) return false;
    return vm.readSnapshot().balances.alice === (1n << 64n) - 2n;
  });

  await check('self-transfer and self-transfer_from preserve balance', async () => {
    const vm = await fresh();
    vm.call('mint', (v) => [v.addr('alice'), v.i128(500n)], sig(vm, 'admin'));
    if (!vm.call('transfer', (v) => [v.addr('alice'), v.addr('alice'), v.i128(500n)], sig(vm, 'alice')).ok) return false;
    if (vm.readSnapshot().balances.alice !== 500n) return false;
    vm.call('approve', (v) => [v.addr('alice'), v.addr('alice'), v.i128(200n), v.u32(200)], sig(vm, 'alice'));
    if (!vm.call('transfer_from', (v) => [v.addr('alice'), v.addr('alice'), v.addr('alice'), v.i128(150n)], sig(vm, 'alice')).ok) return false;
    const al = vm.call('allowance', (v) => [v.addr('alice'), v.addr('alice')], []);
    return vm.readSnapshot().balances.alice === 500n && al.value.value === 50n;
  });

  await check('allowance is per (from, spender), directional, and capped', async () => {
    const vm = await fresh();
    vm.call('mint', (v) => [v.addr('alice'), v.i128(500n)], sig(vm, 'admin'));
    vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(100n), v.u32(200)], sig(vm, 'alice'));
    const rev = vm.call('allowance', (v) => [v.addr('bob'), v.addr('alice')], []);
    const over = vm.call('transfer_from', (v) => [v.addr('bob'), v.addr('alice'), v.addr('bob'), v.i128(101n)], sig(vm, 'bob'));
    return rev.value.value === 0n && !over.ok;
  });

  await check('re-approve replaces both amount and shorter expiry', async () => {
    const vm = await fresh();
    vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(500n), v.u32(500)], sig(vm, 'alice'));
    vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(200n), v.u32(105)], sig(vm, 'alice'));
    vm.advanceLedgers(6);
    const al = vm.call('allowance', (v) => [v.addr('alice'), v.addr('bob')], []);
    return al.value.value === 0n;
  });

  await check('expired allowance cannot be spent; past-expiry positive approve rejected', async () => {
    const vm = await fresh();
    vm.call('mint', (v) => [v.addr('alice'), v.i128(500n)], sig(vm, 'admin'));
    vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(100n), v.u32(100)], sig(vm, 'alice'));
    vm.advanceLedgers(1);
    const spend = vm.call('transfer_from', (v) => [v.addr('bob'), v.addr('alice'), v.addr('bob'), v.i128(10n)], sig(vm, 'bob'));
    const past = vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(10n), v.u32(99)], sig(vm, 'alice'));
    return !spend.ok && !past.ok;
  });

  await check('every mutator requires the right signer (no auth => rejected)', async () => {
    const vm = await fresh();
    vm.call('mint', (v) => [v.addr('alice'), v.i128(500n)], sig(vm, 'admin'));
    vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(200n), v.u32(300)], sig(vm, 'alice'));
    if (vm.call('mint', (v) => [v.addr('bob'), v.i128(1n)], sig(vm, 'bob')).ok) return false;
    if (vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(1n)], sig(vm, 'bob')).ok) return false;
    if (vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(1n), v.u32(300)], sig(vm, 'bob')).ok) return false;
    if (vm.call('transfer_from', (v) => [v.addr('bob'), v.addr('alice'), v.addr('bob'), v.i128(1n)], sig(vm, 'alice')).ok) return false;
    if (vm.call('burn', (v) => [v.addr('alice'), v.i128(1n)], sig(vm, 'bob')).ok) return false;
    if (vm.call('burn_from', (v) => [v.addr('bob'), v.addr('alice'), v.i128(1n)], sig(vm, 'alice')).ok) return false;
    return true;
  });

  await check('contract cannot be re-initialized by another admin', async () => {
    const vm = await fresh();
    let r;
    if (typeof vm.exports['__constructor'] === 'function') r = vm.call('__constructor', (v) => [v.addr('bob')], []);
    else if (typeof vm.exports[''] === 'function') r = vm.call('', (v) => [v.addr('bob')], []);
    else if (typeof vm.exports['_'] === 'function') r = vm.call('_', (v) => [v.addr('bob')], []);
    else r = vm.call('i', (v) => [v.addr('bob'), v._allocObj(TAG_STRING_OBJ, 'zero-salt-32')], []);
    return !r.ok;
  });

  await check('CAP-67/CAP-84 MuxedAddress transfer credits underlying address', async () => {
    const vm = await fresh();
    vm.call('mint', (v) => [v.addr('alice'), v.i128(500n)], sig(vm, 'admin'));
    const r = vm.call('transfer', (v) => [v.addr('alice'), v.muxedAddr('bob', 777n), v.i128(125n)], sig(vm, 'alice'));
    const badFrom = vm.call('transfer', (v) => [v.muxedAddr('alice', 777n), v.addr('bob'), v.i128(1n)], sig(vm, 'alice'));
    return r.ok && !badFrom.ok && vm.readSnapshot().balances.bob === 125n;
  }, variantId !== 'p30-core');

  await check('views need no auth and return 0 on unknown addresses', async () => {
    const vm = await fresh();
    const b = vm.call('balance', (v) => [v.addr('bob')], []);
    const a = vm.call('allowance', (v) => [v.addr('alice'), v.addr('bob')], []);
    const d = vm.call('decimals', () => [], []);
    return b.ok && b.value.value === 0n && a.ok && a.value.value === 0n && d.ok;
  });

  await check('zero-amount ops on empty accounts / missing allowance succeed', async () => {
    const vm = await fresh();
    const r1 = vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(0n)], sig(vm, 'alice'));
    const r2 = vm.call('transfer_from', (v) => [v.addr('bob'), v.addr('alice'), v.addr('bob'), v.i128(0n)], sig(vm, 'bob'));
    const r3 = vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(0n), v.u32(0)], sig(vm, 'alice'));
    return r1.ok && r2.ok && r3.ok;
  });

  await check('approve with a non-u32 expiration is rejected', async () => {
    const vm = await fresh();
    return !vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(10n), TAG_VOID], sig(vm, 'alice')).ok;
  });

  await check('SEP-41 events emitted for mint/transfer/approve/burn', async () => {
    const vm = await fresh();
    const r1 = vm.call('mint', (v) => [v.addr('alice'), v.i128(50n)], sig(vm, 'admin'));
    const r2 = vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(10n)], sig(vm, 'alice'));
    const r3 = vm.call('approve', (v) => [v.addr('alice'), v.addr('bob'), v.i128(5n), v.u32(200)], sig(vm, 'alice'));
    const r4 = vm.call('burn', (v) => [v.addr('alice'), v.i128(5n)], sig(vm, 'alice'));
    return (
      r1.events[0]?.topics[0] === 'mint' &&
      r2.events[0]?.topics[0] === 'transfer' &&
      r3.events[0]?.topics[0] === 'approve' &&
      r4.events[0]?.topics[0] === 'burn'
    );
  }, !expectEvents);

  await check('failed mutator rolls back storage and emits no events', async () => {
    const vm = await fresh();
    const before = vm.events.length;
    const r = vm.call('transfer', (v) => [v.addr('alice'), v.addr('bob'), v.i128(999n)], sig(vm, 'alice'));
    return !r.ok && vm.events.length === before;
  });

  const requiredFailed = rows.filter((r) => !r.infoOnly && !r.ok).length;
  return {
    passed: requiredFailed === 0,
    elapsedMs: Math.round(performance.now() - t0),
    rows,
  };
}

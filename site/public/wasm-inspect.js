// Pure-JS WebAssembly binary inspector tailored for Soroban contracts.

const SECTION_NAMES = {
  0: 'Custom',
  1: 'Type',
  2: 'Import',
  3: 'Function',
  4: 'Table',
  5: 'Memory',
  6: 'Global',
  7: 'Export',
  8: 'Start',
  9: 'Element',
  10: 'Code',
  11: 'Data',
};

const HOST_FN_NAMES = {
  'l._': 'put_contract_data',
  'l.0': 'has_contract_data',
  'l.1': 'get_contract_data',
  'l.2': 'del_contract_data',
  'l.7': 'extend_contract_data_ttl',
  'l.8': 'extend_current_contract_instance_and_code_ttl',
  'l.a': 'get_contract_id',
  'a.0': 'require_auth',
  'a.2': 'address_to_strkey',
  'x.0': 'obj_cmp',
  'x.1': 'contract_event',
  'x.3': 'get_ledger_sequence',
  'x.7': 'get_current_contract_address',
  'x.8': 'get_max_live_until_ledger',
  'm._': 'map_new',
  'm.0': 'map_put',
  'v._': 'vec_new',
  'v.6': 'vec_push_back',
  'v.8': 'vec_front',
  'v.9': 'vec_back',
  'i.6': 'obj_from_i128_pieces',
  'i.7': 'obj_to_i128_lo64',
  'i.8': 'obj_to_i128_hi64',
};

function readUleb(bytes, pos) {
  let result = 0;
  let shift = 0;
  while (pos < bytes.length) {
    const b = bytes[pos++];
    result |= (b & 0x7f) << shift;
    if ((b & 0x80) === 0) return [result >>> 0, pos];
    shift += 7;
  }
  throw new Error('Truncated LEB128');
}

function readStr(bytes, pos) {
  const [len, next] = readUleb(bytes, pos);
  const end = next + len;
  if (end > bytes.length) throw new Error('Truncated UTF-8 string');
  const text = new TextDecoder().decode(bytes.subarray(next, end));
  return [text, end];
}

export function inspectWasm(bytes) {
  if (bytes.length < 8) throw new Error('Too short to be a WASM module');
  const magic =
    bytes[0] === 0x00 &&
    bytes[1] === 0x61 &&
    bytes[2] === 0x73 &&
    bytes[3] === 0x6d;
  const version = bytes[4] | (bytes[5] << 8) | (bytes[6] << 16) | (bytes[7] << 24);
  if (!magic || version !== 1) throw new Error('Invalid WASM magic or version');

  const sections = [{ id: -1, name: 'Header', totalBytes: 8, offset: 0 }];
  const types = [];
  const imports = [];
  const funcTypeIds = [];
  const exports = [];
  let envMeta = null;

  let pos = 8;
  while (pos < bytes.length) {
    const start = pos;
    const id = bytes[pos++];
    const [size, payloadStart] = readUleb(bytes, pos);
    const payloadEnd = payloadStart + size;
    if (payloadEnd > bytes.length) throw new Error(`Section ${id} exceeds EOF`);
    const totalBytes = payloadEnd - start;

    let label = SECTION_NAMES[id] || `Section ${id}`;
    let p = payloadStart;

    if (id === 0) {
      const [cname, cnext] = readStr(bytes, p);
      label = `Custom (${cname})`;
      if (cname === 'contractenvmetav0' && payloadEnd - cnext >= 12) {
        const dv = new DataView(bytes.buffer, bytes.byteOffset + cnext, 12);
        envMeta = {
          kind: dv.getUint32(0, false),
          protocol: dv.getUint32(4, false),
          preRelease: dv.getUint32(8, false),
          bytes: totalBytes,
        };
      }
    } else if (id === 1) {
      const [count, n0] = readUleb(bytes, p);
      p = n0;
      for (let i = 0; i < count; i++) {
        p++; // 0x60
        const [pCount, n1] = readUleb(bytes, p);
        p = n1 + pCount;
        const [rCount, n2] = readUleb(bytes, p);
        p = n2 + rCount;
        types.push({ params: pCount, results: rCount });
      }
    } else if (id === 2) {
      const [count, n0] = readUleb(bytes, p);
      p = n0;
      for (let i = 0; i < count; i++) {
        const [mod, n1] = readStr(bytes, p);
        const [field, n2] = readStr(bytes, n1);
        const kind = bytes[n2];
        const [typeIdx, n3] = readUleb(bytes, n2 + 1);
        p = n3;
        const key = `${mod}.${field}`;
        imports.push({
          index: i,
          module: mod,
          field,
          kind,
          typeIdx,
          arity: types[typeIdx]?.params ?? 0,
          hostName: HOST_FN_NAMES[key] || key,
        });
      }
    } else if (id === 3) {
      const [count, n0] = readUleb(bytes, p);
      p = n0;
      for (let i = 0; i < count; i++) {
        const [tIdx, n1] = readUleb(bytes, p);
        p = n1;
        funcTypeIds.push(tIdx);
      }
    } else if (id === 7) {
      const [count, n0] = readUleb(bytes, p);
      p = n0;
      for (let i = 0; i < count; i++) {
        const [name, n1] = readStr(bytes, p);
        const kind = bytes[n1];
        const [idx, n2] = readUleb(bytes, n1 + 1);
        p = n2;
        const tIdx =
          idx < imports.length ? imports[idx].typeIdx : funcTypeIds[idx - imports.length];
        exports.push({
          name,
          kind,
          funcIdx: idx,
          arity: types[tIdx]?.params ?? null,
        });
      }
    }

    sections.push({ id, name: label, totalBytes, offset: start });
    pos = payloadEnd;
  }

  return {
    totalBytes: bytes.length,
    validWasm: WebAssembly.validate(bytes),
    sections,
    types,
    imports,
    definedFunctions: funcTypeIds.length,
    exports,
    envMeta,
  };
}

export async function sha256Hex(bytes) {
  const digest = await crypto.subtle.digest('SHA-256', bytes);
  return Array.from(new Uint8Array(digest))
    .map((b) => b.toString(16).padStart(2, '0'))
    .join('');
}

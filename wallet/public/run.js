// The operating system that pq.wasm runs on: a few files, sockets, a clock and randomness. See the wasm part of src/sys.c.
// Each run is a new program in new memory, as on a command line. This file is also the web worker that the page talks to.

// Runs one command. disk holds the files by name, say gets what the program prints, and open connects to a host: it gets the
// host's name, the socket to fill, and what to call when something changed there. Resolves to the exit status.
export async function run(module, args, disk, say, open) {
  const files = new Map(), names = [], text = new TextEncoder(), read = new TextDecoder();
  let next = 3, wake = () => {}, asleep = null, wasm;
  const bytes = (p, n) => new Uint8Array(wasm.memory.buffer, p, n);
  const string = p => { const b = new Uint8Array(wasm.memory.buffer); return read.decode(b.slice(p, b.indexOf(0, p))); };
  const file = f => { files.set(next, f); return next++; };
  const ready = (p, n) => { // what poll() reports: 1 there is something to read, 4 it can be written to
    const v = new DataView(wasm.memory.buffer, p, 8 * n);
    let count = 0;
    for (let i = 0; i < n; i++) {
      const f = files.get(v.getInt32(8 * i, true)), wants = v.getInt16(8 * i + 4, true);
      const has = f ? (f.in.length || f.ended ? 1 : 0) | (f.opened || f.ended ? 4 : 0) : 0;
      v.setInt16(8 * i + 6, has & wants, true);
      if (has & wants) count++;
    }
    return count;
  };
  const sys = {
    exit(code) { throw { code }; },
    open(path) { const b = disk[string(path)]; return b ? file({ in: b.length ? [b] : [], ended: true }) : -1; },
    create(path) {
      const name = string(path);
      if (disk[name]) return -1;
      disk[name] = new Uint8Array();
      return file({ in: [], send(b) { disk[name] = new Uint8Array([...disk[name], ...b]); } });
    },
    close(fd) { files.get(fd)?.close?.(); files.delete(fd); },
    read(fd, p, n) {
      const f = files.get(fd), first = f?.in[0];
      if (!first) return f?.ended ? 0 : -1;
      const part = first.subarray(0, n);
      bytes(p, n).set(part);
      if (part.length < first.length) f.in[0] = first.subarray(part.length); else f.in.shift();
      return part.length;
    },
    write(fd, p, n) {
      const b = bytes(p, n).slice();
      if (fd < 3) say(read.decode(b)); else files.get(fd).send(b);
      return n;
    },
    random(p, n) { crypto.getRandomValues(bytes(p, n)); },
    clock: id => id ? performance.now() : Date.now(),
    lookup(ip, p) { const host = string(p); if (!names.includes(host)) names.push(host); bytes(ip, 4).set([0, 0, 0, names.indexOf(host) + 1]); return 1; },
    socket: () => file({ in: [] }),
    connect(fd, address) { Object.assign(files.get(fd), open(names[bytes(address, 16)[7] - 1], files.get(fd), () => wake())); return -1; },
    error: fd => files.get(fd)?.failed ? 1 : 0,
    // The only call that waits. The program puts its stack aside, main() returns, and calling main() again puts it back.
    poll(p, n, ms) {
      if (asleep) { asleep = null; wasm.asyncify_stop_rewind(); return ready(p, n); }
      const count = ready(p, n);
      if (count || ms <= 0) return count;
      asleep = new Promise(done => { const t = setTimeout(done, ms); wake = () => { clearTimeout(t); done(); }; });
      wasm.asyncify_start_unwind(aside);
      return 0;
    },
  };
  wasm = (await WebAssembly.instantiate(module, { sys })).exports;
  const free = wasm.memory.grow(3) * 65536, aside = free + 65536; // one page for the arguments, two for the stack
  let at = free + 4 * (args.length + 2);
  const words = ['pq', ...args].map(a => { const b = text.encode(a + '\0'), p = at; bytes(p, b.length).set(b); at += b.length; return p; });
  new Uint32Array(wasm.memory.buffer, free, words.length).set(words);
  new Uint32Array(wasm.memory.buffer, aside, 2).set([aside + 8, aside + 131072]);
  try {
    for (;;) {
      const code = wasm.main(words.length, free);
      if (!asleep) return code;
      wasm.asyncify_stop_unwind();
      await asleep;
      wasm.asyncify_start_rewind(aside);
    }
  } catch (e) {
    if (e.code === undefined) throw e;
    return e.code;
  } finally {
    for (const f of files.values()) f.close?.();
  }
}

// Answers the HTTP request that the program writes to a socket with fetch.
export function http(host, f, wake) {
  const stop = new AbortController();
  return { opened: true, close: () => stop.abort(), async send(request) {
    try {
      const r = await fetch(`https://${host}${new TextDecoder().decode(request).split(' ')[1]}`, { signal: stop.signal, cache: 'no-cache' });
      f.in.push(new TextEncoder().encode(`HTTP/1.0 ${r.status} \r\n\r\n`));
      for (const from = r.body.getReader(); ;) {
        const { done, value } = await from.read();
        if (done) break;
        f.in.push(value); wake();
      }
    } catch { f.failed = true; }
    f.ended = true; wake();
  } };
}

function peer(host, f, wake) { // the Worker passes the bytes on, see worker.js
  const s = new WebSocket(`${location.origin.replace('http', 'ws')}/peer/${host}`);
  s.binaryType = 'arraybuffer';
  s.onopen = () => { f.opened = true; wake(); };
  s.onmessage = m => { f.in.push(new Uint8Array(m.data)); wake(); };
  s.onclose = () => { f.ended = true; wake(); };
  s.onerror = () => { f.failed = true; };
  return { send: b => s.send(b), close: () => s.close() };
}
if (globalThis.WorkerGlobalScope) {
  let module;
  const load = () => module ??= WebAssembly.compileStreaming(fetch('pq.wasm')).catch(e => { module = null; throw e; }); // and again, if that failed
  load().catch(() => {});
  onmessage = async ({ data: { id, args, disk } }) => {
    let code = -1;
    try {
      code = await run(await load(), args, disk, said => postMessage({ id, said }), (host, ...rest) => (host.startsWith('core-') ? peer : http)(host, ...rest));
    } catch (e) { postMessage({ id, said: `error: ${e.message}\n` }); }
    postMessage({ id, code, disk });
  };
}

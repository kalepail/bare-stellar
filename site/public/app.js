import {
  decodeBase2048,
  parseTweet,
  extractUrls,
  decompressBrotli,
} from './vendor.js';
import { inspectWasm, sha256Hex } from './wasm-inspect.js';
import { SorobanTokenVM, runInBrowserFuzzer, runInBrowserAudit } from './soroban-vm.js';

const $ = (id) => document.getElementById(id);
const PEOPLE = ['admin', 'alice', 'bob'];
const I128_MAX = (1n << 127n) - 1n;
const U64_MAX = (1n << 64n) - 1n;

const SECTION_FILLS = {
  Header: 'header',
  Type: 'type',
  Import: 'import',
  Function: 'function',
  Export: 'export',
  Code: 'code',
  Custom: 'custom',
};

const state = {
  token: null,
  liveTweet: null,
  decodedWasm: null,
  genuine: false,
  vm: null,
  busy: false,
  run: 0,
  lastBalances: null,
  expiries: new Map(),
  verdicts: new Map(),
  source: '',
};

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

function bytesToBase64(u8) {
  let bin = '';
  for (let i = 0; i < u8.length; i++) bin += String.fromCharCode(u8[i]);
  return btoa(bin);
}

const fmt = (n) => Number(n).toLocaleString('en-US');
const messageOf = (err) => err?.message || String(err);
// Host errors quote 56-character addresses. The ends are enough to tell them apart.
const shorten = (text) => text.replace(/\b([GC][A-Z0-9]{7})[A-Z0-9]{40,}([A-Z0-9]{4})\b/g, '$1…$2');

// Let the browser paint a "running" state before a synchronous fuzz loop blocks the thread.
const nextPaint = () => new Promise((resolve) => {
  const done = () => setTimeout(resolve, 0);
  if (document.visibilityState === 'visible') requestAnimationFrame(done);
  else done();
});

function replayLanding(node) {
  node.classList.remove('is-landing');
  void node.offsetWidth;
  node.classList.add('is-landing');
}

/* ── Sandbox log ───────────────────────── */

function logTrace(level, tag, text, detail = '', refused = false) {
  const box = $('trace-box');
  box.querySelector('.trace-empty')?.remove();
  const line = el('div', `trace-line ${level}`);
  line.append(el('b', '', tag), el('span', '', text));
  if (detail) line.append(el('small', refused ? 'refusal' : '', detail));
  box.appendChild(line);
  box.scrollTop = box.scrollHeight;
}

// The log shrinks when the verdict or the permissions above it grow. Keep the newest line in view.
new ResizeObserver(() => { $('trace-box').scrollTop = $('trace-box').scrollHeight; }).observe($('trace-box'));

function setLastCall(status, text, detail = '') {
  $('last-call').dataset.state = status;
  $('last-text').textContent = text;
  $('last-detail').textContent = detail;
}

function requireContract() {
  if (state.vm) return true;
  replayLanding($('vm-broken'));
  logTrace('err', 'NO VM', 'Restore the revised contract before making a call.');
  return false;
}

/* ── Page 1: pipeline, stamps, bytes ───── */

function setStage(id, status, chip, value) {
  const node = $(`stage-${id}`);
  node.dataset.state = status;
  node.querySelector('[data-chip]').textContent = chip;
  if (value === undefined) return;
  node.querySelector('.stage-num > span').textContent = value;
  node.querySelector('.stage-num small').hidden = value === 'Nope' || value === '—';
}

function setStamp(status, word, note) {
  const stamp = $('hero-stamp');
  // The stamp slams down when someone changes the result, not on the first load.
  const changed = stamp.dataset.state !== 'idle' && (stamp.dataset.state !== status || $('stamp-word').textContent !== word);
  stamp.dataset.state = status;
  $('stamp-word').textContent = word;
  $('stamp-note').textContent = note;
  if (changed) replayLanding(stamp);
}

function setBadge(status, text) {
  $('sha-badge').dataset.state = status;
  $('sha-badge').textContent = text;
}

function setFact(id, text, bad = false) {
  $(id).textContent = text;
  $(id).className = bad ? 'err' : '';
}

// The header is on screen everywhere, so it says what the rest of the page is running.
function setStatus(status, text) {
  $('live-status').dataset.state = status;
  $('live-status').title = text;
  $('live-status-text').textContent = text;
}

function measurePost(text, note = '') {
  const parsed = parseTweet(text);
  const urls = extractUrls(text);
  const isNfc = text.normalize('NFC') === text;
  const referenceTweet = state.token.tweet;
  const edited = text.trim() !== referenceTweet.trim();
  // Only flag links or non-NFC Unicode when something is wrong; otherwise keep it to one clean line.
  const bits = [`${parsed.weightedLength} / 280`];
  if (note) bits.push(note);
  else if (urls.length > 0) bits.push(`${urls.length} link${urls.length === 1 ? '' : 's'}`);
  else if (!isNfc) bits.push('non-NFC');
  else if (edited) bits.push('edited');
  else bits.push('revised build');
  $('tweet-meta').textContent = bits.join(' · ');
  $('tweet-meta').className = `tweet-meta ${parsed.valid && !note && urls.length === 0 && isNfc ? '' : 'err'}`;

  if (!parsed.valid) setStage('post', 'bad', "won't post", parsed.weightedLength);
  else if (edited) setStage('post', 'note', 'edited', parsed.weightedLength);
  else setStage('post', 'ok', 'fits', parsed.weightedLength);
  return parsed;
}

function renderSectionBar(info) {
  const bar = $('byte-bar');
  const legend = $('byte-legend');
  bar.replaceChildren();
  legend.replaceChildren();
  bar.classList.remove('is-empty');
  $('sec-crypto').textContent = `Where the ${info.totalBytes} bytes go`;
  for (const s of info.sections) {
    const key = s.name.startsWith('Custom') ? 'Custom' : s.name;
    const fill = `fill-${SECTION_FILLS[key] || 'other'}`;
    const label = key === 'Custom' ? 'Protocol' : s.name;
    const seg = el('div', `byte-seg ${fill}`);
    seg.style.flex = `${s.totalBytes} 1 0`;
    seg.title = `${s.name}: ${s.totalBytes} B`;
    bar.appendChild(seg);

    const item = el('li');
    item.append(el('span', `swatch ${fill}`), el('span', '', label), el('b', '', `${s.totalBytes}`));
    legend.appendChild(item);
  }
  bar.setAttribute('aria-label', `WASM sections: ${info.sections.map((s) => `${s.name} ${s.totalBytes} bytes`).join(', ')}`);
}

function renderNoBytes(where, reason) {
  $('sec-crypto').textContent = 'No contract bytes to show';
  $('byte-bar').replaceChildren();
  $('byte-bar').classList.add('is-empty');
  $('byte-bar').setAttribute('aria-label', 'No WASM sections');
  $('byte-legend').replaceChildren(el('li', 'why-empty', `${where} stopped: ${reason}`));
}

/* ── Decode, verify, boot ──────────────── */

async function decodeAndVerify({ asked = false, note = '' } = {}) {
  clearTimeout(liveTimer);
  const { token } = state;
  if (!token) return;
  const run = ++state.run;
  const tweetText = $('tweet-input').value;
  fitTweet();
  const parsed = measurePost(tweetText, note);

  let step = 'packed';
  let where = 'Base2048';
  try {
    const packed = decodeBase2048(tweetText.trim());
    setStage('packed', 'ok', 'decoded', packed.length);
    step = 'wasm';
    where = 'Brotli';
    const wasmBytes = decompressBrotli(packed);
    where = 'WASM check';
    const info = inspectWasm(wasmBytes);
    const digest = await sha256Hex(wasmBytes);
    if (run !== state.run) return;
    const genuine = digest === token.expectedSha256;

    state.decodedWasm = genuine && parsed.valid ? wasmBytes : null;
    state.genuine = genuine;
    $('bytes').dataset.state = genuine ? 'ok' : 'bad';
    setStage('wasm', genuine ? 'ok' : 'bad', genuine ? 'hash ok' : 'altered', wasmBytes.length);
    setBadge(genuine ? 'ok' : 'bad', genuine ? 'match' : 'mismatch');
    setFact('kv-sha', digest, !genuine);
    setFact('kv-validate', String(info.validWasm), !info.validWasm);
    setFact('kv-meta', info.envMeta ? `Protocol ${info.envMeta.protocol}` : 'no protocol stamp', !info.envMeta);
    setFact('kv-surface', `${info.exports.length} exports / ${info.imports.length} imports`);
    renderSectionBar(info);
    $('tweet-input').classList.toggle('is-invalid', !parsed.valid || !genuine);
    if (genuine && parsed.valid) setStamp('ok', 'Verified', 'revised SHA-256 match');
    else if (genuine) setStamp('bad', 'Too long', "won't fit in a post");
    else setStamp('bad', 'Blocked', digest === token.publishedSha256 ? 'original post is vulnerable' : 'SHA-256 mismatch');

    // Only the reviewed revision may enter the VM or any test runner.
    if (!genuine || !parsed.valid) {
      state.vm = null;
      state.lastBalances = null;
      state.expiries.clear();
      resetVerdicts();
      setStage('vm', 'skip', 'blocked', 'Off');
      setStatus('bad', 'Revised token required');
      setBroken(true, 'Only the revised 280-character contract can run here. Reset to restore it.');
      setLastCall('idle', 'Reset to run the revised contract.');
      for (const person of PEOPLE) {
        $(`bal-${person}`).textContent = '—';
        $(`delta-${person}`).textContent = '';
      }
      $('vm-meta').textContent = 'Not running';
      $('allowances-box').replaceChildren(el('p', '', 'Not running'));
      if (asked) showChecked();
      if (!state.busy) clearReport();
      return;
    }

    // Boot the verified revised bytes that were just decoded.
    step = 'vm';
    where = 'Startup';
    const vm = new SorobanTokenVM(wasmBytes);
    await vm.initWasm();
    if (run !== state.run) return;
    const initRes = vm.initialize();
    if (!initRes.ok) throw new Error(`setup call failed: ${initRes.error}`);
    state.vm = vm;
    state.lastBalances = null;
    state.expiries.clear();
    resetVerdicts();
    setStage('vm', 'ok', 'booted', 'On');
    setStatus('ok', 'Revised token running');
    setBroken(false, '');
    logTrace(
      'info',
      'BOOT',
      `${token.id}, ${wasmBytes.length} B, SHA-256 verified revised build`,
      'The constructor named the admin (CAP-58)'
    );
    setLastCall('idle', 'Nobody owns anything yet. Mint Alice some coins to start.');
    refreshVmUI({ showDelta: false });
  } catch (err) {
    if (run !== state.run) return;
    failFrom(step, where, messageOf(err));
  }
  if (asked) showChecked();
  if (!state.busy) clearReport();
}

// Pressing "Decode & Verify" on an already good post still has to look like something happened.
function showChecked() {
  replayLanding($('hero-stamp'));
  ['post', 'packed', 'wasm', 'vm'].forEach((id, i) => {
    $(`stage-${id}`).style.setProperty('--wait', `${i * 90}ms`);
    replayLanding($(`stage-${id}`));
  });
}

function failFrom(step, where, reason) {
  state.vm = null;
  if (step !== 'vm') {
    state.decodedWasm = null;
    state.genuine = false;
    $('bytes').dataset.state = 'bad';
    renderNoBytes(where, reason);
    setBadge('bad', 'nothing to hash');
    setFact('kv-sha', `expected ${state.token.expectedSha256}`, true);
    for (const id of ['kv-validate', 'kv-meta', 'kv-surface']) setFact(id, '—');
  }
  const chips = { packed: 'unreadable', wasm: 'corrupted', vm: 'failed' };
  const order = ['packed', 'wasm', 'vm'];
  const at = order.indexOf(step);
  order.forEach((id, i) => {
    if (i === at) setStage(id, 'bad', chips[id], id === 'vm' ? 'Off' : 'Nope');
    else if (i > at) setStage(id, 'skip', 'skipped', id === 'vm' ? 'Off' : '—');
  });
  $('tweet-input').classList.add('is-invalid');
  setStamp('bad', 'Busted', step === 'vm' ? "won't boot" : "won't unpack");
  setStatus('bad', 'Token stopped');
  for (const p of PEOPLE) {
    $(`bal-${p}`).textContent = '—';
    $(`bal-${p}`).removeAttribute('title');
    $(`delta-${p}`).textContent = '';
    $(`delta-${p}`).className = 'delta';
  }
  state.lastBalances = null;
  state.expiries.clear();
  resetVerdicts();
  $('vm-meta').textContent = 'Not running';
  $('allowances-box').replaceChildren(el('p', '', 'Not running'));
  setBroken(true, step === 'vm' ? "The changed post unpacks but won't start." : 'The post was changed, so there is no contract to call.');
  setLastCall('idle', 'Nothing is running. Restore the revision to use the token.');
  logTrace('err', 'STOPPED', 'The post no longer turns into a contract', `${where}: ${reason}`, true);
}

function setBroken(on, text) {
  $('vm-broken').hidden = !on;
  if (on) $('vm-broken-text').textContent = text;
}

function restorePost() {
  if (!state.token) return;
  $('tweet-input').value = state.token.tweet;
  return decodeAndVerify();
}

// The post shows in full at every width. Browsers without field-sizing need the height set by hand.
const sizesItself = CSS.supports('field-sizing', 'content');
function fitTweet() {
  if (sizesItself) return;
  const box = $('tweet-input');
  box.style.height = 'auto';
  box.style.height = `${box.scrollHeight + box.offsetHeight - box.clientHeight}px`;
}

/* ── Page 2: balances, calls, attacks ──── */

function activeSigners() {
  if (!state.vm) return [];
  return PEOPLE.filter((p) => $(`sig-${p}`).checked).map((p) => state.vm.accounts[p].strkey);
}

function formatBig(v) {
  if (v === I128_MAX) return 'i128::MAX';
  const s = v.toString();
  if (s.replace('-', '').length <= 7) return Number(v).toLocaleString('en-US').replace('-', '−');
  const digits = s.replace('-', '');
  return `${v < 0n ? '−' : ''}${digits[0]}.${digits.slice(1, 3)}e${digits.length - 1}`;
}

const nameOf = (who) => state.vm.accounts[who].label;

function refreshVmUI({ showDelta = true } = {}) {
  if (!state.vm) return null;
  const snap = state.vm.readSnapshot();
  $('vm-meta').replaceChildren(
    el('span', '', `Ledger #${fmt(snap.ledgerSeq)}`),
    el('span', '', `stored to #${fmt(snap.instanceLiveUntil)}`),
  );

  for (const p of PEOPLE) {
    const bal = snap.balances[p];
    $(`bal-${p}`).textContent = formatBig(bal);
    $(`bal-${p}`).title = bal.toString();
    const diff = state.lastBalances ? bal - state.lastBalances[p] : 0n;
    const chip = $(`delta-${p}`);
    const show = showDelta && diff !== 0n;
    chip.textContent = show ? formatBig(diff) : '';
    chip.className = show ? `delta ${diff > 0n ? 'up' : 'down'}` : 'delta';
  }
  state.lastBalances = { ...snap.balances };

  const box = $('allowances-box');
  box.replaceChildren();
  if (snap.allowances.length === 0) box.appendChild(el('p', '', 'None yet'));
  for (const a of snap.allowances) {
    const row = el('p', 'allowance-row');
    const until = state.expiries.get(`${a.from}:${a.spender}`);
    row.append(
      `${nameOf(a.spender)} may spend `,
      el('strong', '', formatBig(a.amount)),
      ` of ${nameOf(a.from)}'s${until === undefined ? '' : `, to ledger #${fmt(until)}`}`
    );
    box.appendChild(row);
  }
  return snap;
}

function reportCall(label, res, detail = '') {
  if (res.ok) {
    const topics = res.events?.[0]?.topics?.[0];
    logTrace('ok', 'OK', label, detail || (topics ? `Event sent: ${topics}` : ''));
    setLastCall('ok', `Worked: ${label}`, detail);
  } else {
    const why = shorten(res.error);
    logTrace('err', 'REFUSED', label, why, true);
    setLastCall('bad', `Refused: ${label}`, why);
  }
  refreshVmUI();
}

function callApprove(label, from, spender, amount, exp, sigs) {
  const res = state.vm.call('approve', (m) => [m.addr(from), m.addr(spender), m.i128(amount), m.u32(exp)], sigs);
  if (res.ok) state.expiries.set(`${from}:${spender}`, exp);
  reportCall(label, res);
}

const muxedNote = (who) => `In ${nameOf(who)}'s balance. The ID is just a tag.`;

function runVmQuickAction(action) {
  if (action === 'reset-vm') return void (state.vm ? decodeAndVerify() : requireContract());
  if (!requireContract()) return;
  const vm = state.vm;
  const sigs = activeSigners();

  if (action === 'mint-alice') {
    reportCall('mint(alice, 1000)', vm.call('mint', (m) => [m.addr('alice'), m.i128(1000n)], sigs));
  } else if (action === 'transfer-ab') {
    reportCall('transfer(alice → bob, 250)', vm.call('transfer', (m) => [m.addr('alice'), m.addr('bob'), m.i128(250n)], sigs));
  } else if (action === 'transfer-mux') {
    reportCall('transfer(alice → bob#777, 100)', vm.call('transfer', (m) => [m.addr('alice'), m.muxedAddr('bob', 777n), m.i128(100n)], sigs), muxedNote('bob'));
  } else if (action === 'approve-ab') {
    const exp = vm.ledgerSeq + 10;
    callApprove(`approve(alice, bob, 500, ledger ${exp})`, 'alice', 'bob', 500n, exp, sigs);
  } else if (action === 'tfrom-ab') {
    reportCall('transfer_from(bob, alice→bob, 100)', vm.call('transfer_from', (m) => [m.addr('bob'), m.addr('alice'), m.addr('bob'), m.i128(100n)], sigs));
  } else if (action === 'burn-alice') {
    reportCall('burn(alice, 50)', vm.call('burn', (m) => [m.addr('alice'), m.i128(50n)], sigs));
  } else if (action === 'advance-20') {
    const before = vm.readSnapshot().allowances.length;
    const seq = vm.advanceLedgers(20);
    const gone = before - refreshVmUI().allowances.length;
    const expired = gone > 0 ? `${gone} spending permission${gone === 1 ? '' : 's'} ran out.` : 'No permissions ran out.';
    logTrace('info', 'TIME', `Moved ahead 20 ledgers, to #${fmt(seq)}`, expired);
    setLastCall('idle', `Now at ledger #${fmt(seq)}. ${expired}`);
  }
}

/* Attacks run on a scratch copy of storage, so a blocked one leaves the balances as they were. */

const saveVm = (vm) => ({
  storage: [0, 1, 2].map((t) => new Map(vm.storage[t])),
  events: vm.events.length,
  liveUntil: vm.instanceLiveUntil,
});

function restoreVm(vm, saved) {
  saved.storage.forEach((entries, t) => { vm.storage[t] = entries; });
  vm.events.length = saved.events;
  vm.instanceLiveUntil = saved.liveUntil;
}

function runAttack(kind) {
  if (!requireContract()) return;
  const vm = state.vm;
  const who = (name) => [vm.accounts[name].strkey];
  const saved = saveVm(vm);
  let label = kind;
  let setup = '';
  let res;

  if (kind === 'forge-allowance') {
    // Alice needs a coin to send, or the call fails for the dull reason that she is broke.
    if (vm.readSnapshot().balances.alice < 1n) {
      vm.call('mint', (m) => [m.addr('alice'), m.i128(1n)], who('admin'));
      setup = 'Lent Alice 1 coin for the try. ';
    }
    // Pass Map{alice: bob} as `to`, so a careless contract would write an allowance entry.
    label = 'transfer(alice → Map{alice: bob}, 1)';
    res = vm.call(
      'transfer',
      (m) => {
        const forgedKey = m._allocObj(76n, [
          [{ kind: 'addr', value: m.accounts.alice.strkey }, { kind: 'addr', value: m.accounts.bob.strkey }],
        ]);
        return [m.addr('alice'), forgedKey, m.i128(1n)];
      },
      who('alice')
    );
  } else if (kind === 'overflow-max') {
    const topUp = I128_MAX - vm.readSnapshot().balances.bob;
    if (topUp > 0n) {
      vm.call('mint', (m) => [m.addr('bob'), m.i128(topUp)], who('admin'));
      setup = 'Filled Bob to i128::MAX for the try. ';
    }
    label = 'mint(bob, 1) on top of i128::MAX';
    res = vm.call('mint', (m) => [m.addr('bob'), m.i128(1n)], who('admin'));
  } else if (kind === 'negative-amt') {
    label = 'mint(alice, -1)';
    res = vm.call('mint', (m) => [m.addr('alice'), m.i128(-1n)], who('admin'));
  } else if (kind === 'unauth-mint') {
    label = 'mint(bob, 999999), signed only by Bob';
    res = vm.call('mint', (m) => [m.addr('bob'), m.i128(999999n)], who('bob'));
  } else if (kind === 'reinit') {
    label = '__constructor(bob), a second setup';
    res = vm.call('__constructor', (m) => [m.addr('bob')], who('bob'));
  } else if (kind === 'past-approve') {
    const past = Math.max(0, vm.ledgerSeq - 1);
    label = `approve(alice, bob, 100, ledger ${past}), already past`;
    res = vm.call('approve', (m) => [m.addr('alice'), m.addr('bob'), m.i128(100n), m.u32(past)], who('alice'));
  }

  const blocked = !res.ok;
  const why = blocked ? shorten(res.error) : '';
  if (blocked) restoreVm(vm, saved);
  logTrace(
    blocked ? 'ok' : 'err',
    blocked ? 'BLOCKED' : 'BREACH',
    label,
    blocked ? `${setup}Host said ${why}` : 'The contract accepted it.',
    blocked
  );
  state.verdicts.set(kind, blocked);
  const card = document.querySelector(`[data-attack="${kind}"]`);
  setLastCall(blocked ? 'ok' : 'bad', `${blocked ? 'Attack blocked' : 'Attack got through'}: ${card.querySelector('.attack-name').textContent}`, why);
  const verdict = card.querySelector('[data-verdict]');
  card.dataset.state = blocked ? 'ok' : 'bad';
  verdict.hidden = false;
  verdict.dataset.state = blocked ? 'ok' : 'bad';
  verdict.textContent = blocked ? 'Blocked' : 'Got in';
  replayLanding(verdict);
  updateTally();
  refreshVmUI();
}

function resetVerdicts() {
  state.verdicts.clear();
  for (const v of document.querySelectorAll('[data-verdict]')) v.hidden = true;
  for (const card of document.querySelectorAll('[data-attack]')) delete card.dataset.state;
  updateTally();
}

function updateTally() {
  const results = [...state.verdicts.values()];
  const blocked = results.filter(Boolean).length;
  $('attack-count').textContent = `${blocked}/6`;
  $('attack-tally').dataset.state = blocked < results.length ? 'bad' : blocked === 6 ? 'ok' : 'idle';
}

// Which fields each method uses, named after what the method does with them.
const CALL_FIELDS = {
  mint: { a: 'To' },
  transfer: { a: 'From', b: 'To', mux: true },
  approve: { a: 'From', b: 'Spender', exp: true },
  transfer_from: { a: 'Spender', b: 'From', c: 'To' },
  burn: { a: 'From' },
  burn_from: { a: 'Spender', b: 'From' },
};

function readCallForm() {
  return {
    fn: $('call-fn').value,
    a: $('call-actor-a').value,
    b: $('call-actor-b').value,
    c: $('call-actor-c').value,
    exp: Number($('call-exp').value) || 0,
    mux: $('call-fn').value === 'transfer' ? $('call-mux').value.trim() : '',
    amount: $('call-amount').value.trim(),
  };
}

function callLabel({ fn, a, b, c, exp, mux, amount }) {
  const n = amount || '?';
  return {
    mint: `mint(${a}, ${n})`,
    transfer: `transfer(${a} → ${b}${mux ? `#${mux}` : ''}, ${n})`,
    approve: `approve(${a}, ${b}, ${n}, ledger ${exp})`,
    transfer_from: `transfer_from(${a}, ${b}→${c}, ${n})`,
    burn: `burn(${a}, ${n})`,
    burn_from: `burn_from(${a}, ${b}, ${n})`,
  }[fn];
}

function syncCallFields() {
  const use = CALL_FIELDS[$('call-fn').value];
  for (const field of document.querySelectorAll('[data-field]')) {
    const key = field.dataset.field;
    field.hidden = !use[key];
    if (typeof use[key] === 'string') field.querySelector('label').textContent = use[key];
  }
  $('call-preview').textContent = callLabel(readCallForm());
}

function parseField(input, errorId, parse) {
  try {
    const value = parse(input.value.trim());
    input.removeAttribute('aria-invalid');
    $(errorId).hidden = true;
    return value;
  } catch {
    input.setAttribute('aria-invalid', 'true');
    $(errorId).hidden = false;
    input.focus({ preventScroll: true });
    return null;
  }
}

function wholeNumber(raw) {
  if (!raw) throw new Error('empty');
  return BigInt(raw);
}

function runCustomCall(event) {
  event.preventDefault();
  const form = readCallForm();
  const amt = parseField($('call-amount'), 'call-amount-err', wholeNumber);
  if (amt === null) return;
  let muxId = null;
  if (form.mux) {
    muxId = parseField($('call-mux'), 'call-mux-err', (raw) => {
      const id = wholeNumber(raw);
      if (id < 0n || id > U64_MAX) throw new Error('range');
      return id;
    });
    if (muxId === null) return;
  }
  if (!requireContract()) return;

  const { fn, a, b, c, exp } = form;
  const label = callLabel(form);
  const sigs = activeSigners();
  if (amt < -(1n << 127n) || amt > I128_MAX) {
    logTrace('err', 'REFUSED', label, 'Bigger than an i128 can hold, so it never reached the contract.', true);
    setLastCall('bad', 'That amount is bigger than an i128 can hold.');
    return;
  }
  if (fn === 'approve') return callApprove(label, a, b, amt, exp, sigs);
  const args = {
    mint: (m) => [m.addr(a), m.i128(amt)],
    transfer: (m) => [m.addr(a), muxId === null ? m.addr(b) : m.muxedAddr(b, muxId), m.i128(amt)],
    transfer_from: (m) => [m.addr(a), m.addr(b), m.addr(c), m.i128(amt)],
    burn: (m) => [m.addr(a), m.i128(amt)],
    burn_from: (m) => [m.addr(a), m.addr(b), m.i128(amt)],
  }[fn];
  reportCall(label, state.vm.call(fn, args, sigs), muxId === null ? '' : muxedNote(b));
}

/* ── Page 3: test runners ──────────────── */

const RUNNER_IDS = ['btn-browser-fuzz', 'btn-browser-fuzz-5k', 'btn-browser-audit', 'btn-hostcheck'];

function setRunnerButtonsDisabled(disabled) {
  $('check').classList.toggle('is-busy', disabled);
  for (const id of RUNNER_IDS) $(id).disabled = disabled;
}

function setRunner(status, text) {
  $('runner-status').dataset.state = status;
  $('runner-status').textContent = text;
}

function clearReport() {
  const empty = el('div', 'report-empty');
  empty.append(el('strong', '', 'Results print here.'), el('p', '', 'A fuzz run fires random calls at the token and checks every balance against a model. The audit tries hand-made tricks.'));
  $('report').replaceChildren(empty);
  setRunner('idle', 'Ready');
}

function showReport(title, status, body) {
  const nodes = [el('p', `report-title ${status}`, title)];
  if (typeof body === 'string') nodes.push(el('pre', '', body));
  else if (body) {
    const list = el('ul', 'report-rows');
    list.setAttribute('role', 'list');
    for (const [tag, text, detail, cls] of body) {
      const row = el('li', cls || '');
      const cell = el('span', '', text);
      if (detail) cell.appendChild(el('small', '', detail));
      row.append(el('b', '', tag), cell);
      list.appendChild(row);
    }
    nodes.push(list);
  }
  $('report').replaceChildren(...nodes);
  $('report').scrollTop = 0;
}

const tokenName = () => (state.genuine ? state.token.id : `altered ${state.token.id}`);

// Shared shell for every runner: one at a time, visible progress, errors on the page.
async function withRunner(label, job) {
  if (state.busy || !state.token) return;
  if (!state.decodedWasm) {
    setRunner('bad', 'Revised token required');
    showReport('Only the verified revised contract can be tested. Reset to restore it.', 'err');
    const fix = el('button', 'btn btn-small', 'Restore revision');
    fix.type = 'button';
    fix.addEventListener('click', restorePost);
    $('report').append(fix);
    return;
  }
  state.busy = true;
  setRunnerButtonsDisabled(true);
  setRunner('note', 'Running');
  showReport(`Running ${label}…`, 'busy');
  await nextPaint();
  try {
    await job();
  } catch (err) {
    setRunner('bad', 'FAIL');
    showReport(`FAIL: ${label}`, 'err', messageOf(err));
  } finally {
    state.busy = false;
    setRunnerButtonsDisabled(false);
  }
}

function runBrowserFuzzN(iters) {
  const name = tokenName();
  return withRunner(`${fmt(iters)} random calls on ${name}`, async () => {
    const r = await runInBrowserFuzzer(state.decodedWasm, iters);
    const names = ['mint', 'approve', 'transfer', 'transfer_from', 'burn', 'burn_from'];
    const rows = names.map((n) => ['OK', `${n}: ${fmt(r.stats[n][0])} tried, ${fmt(r.stats[n][1])} accepted, the rest refused`]);
    rows.push(['OK', `ledger moved forward ${fmt(r.stats.advances)} times`]);
    setRunner('ok', `PASS in ${fmt(r.elapsedMs)} ms`);
    showReport(`PASS: ${name}, ${fmt(r.iterations)} random calls, every balance correct`, 'ok', rows);
  });
}

function runAudit() {
  const name = tokenName();
  return withRunner(`the security audit on ${name}`, async () => {
    const r = await runInBrowserAudit(state.decodedWasm, state.token.hasEvents);
    const rows = r.rows.map((row) => {
      const check = row.name.replace(/`([^`]+)`/g, '“$1”');
      return [
        row.infoOnly ? 'INFO' : row.ok ? 'PASS' : 'FAIL',
        row.infoOnly && !row.ok ? `${check}: left out by design` : check,
        '',
        row.infoOnly ? 'info' : row.ok ? '' : 'err',
      ];
    });
    const required = r.rows.filter((row) => !row.infoOnly);
    const passed = required.filter((row) => row.ok).length;
    setRunner(r.passed ? 'ok' : 'bad', `${r.passed ? 'PASS' : 'FAIL'} in ${fmt(r.elapsedMs)} ms`);
    showReport(`${r.passed ? 'PASS' : 'FAIL'}: ${name}, ${passed} of ${required.length} required checks`, r.passed ? 'ok' : 'err', rows);
  });
}

// Only offered when server.mjs runs on this machine.
function runHostcheck() {
  const label = `the Protocol 30 host check on ${tokenName()}`;
  return withRunner(label, async () => {
    const resp = await fetch('/api/hostcheck', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ wasmBase64: bytesToBase64(state.decodedWasm) }),
    });
    const data = await resp.json();
    // The tool prints the temp folder it wrote the bytes to. Only the file name means anything here.
    const output = ([data.stdout, data.stderr].filter(Boolean).join('\n').trim() || data.error || 'No output.').replace(/\/\S+\/(?=decoded\.wasm)/g, '');
    setRunner(data.ok ? 'ok' : 'bad', data.ok ? `PASS in ${fmt(data.ms)} ms` : 'FAIL');
    showReport(data.ok ? 'PASS: uploaded, deployed and called on a native Protocol 30 host' : `FAIL: ${label}`, data.ok ? 'ok' : 'err', output);
  });
}

/* ── Page 3: source viewer ─────────────── */

// WAT: keywords/opcodes get .k, $identifiers and "strings" get .s, and ;; comments get .c.
const WAT_RULE = /(\b(?:module|type|import|func|param|result|export|call|select|if|then|else|br_if|drop|local\.(?:get|tee)|i64\.(?:const|add|or|xor|shr_s|lt_u|eqz|ne|ctz|extend8_s|extend_i32_u))|@custom\b)|(\$[a-zA-Z0-9_]+|"(?:\\.|[^"])*")/g;

function highlightLine(line) {
  const li = document.createElement('li');
  const commentAt = line.indexOf(';;');
  const code = commentAt === -1 ? line : line.slice(0, commentAt);
  let at = 0;
  for (const m of code.matchAll(WAT_RULE)) {
    li.append(code.slice(at, m.index), el('span', m[1] ? 'k' : 's', m[0]));
    at = m.index + m[0].length;
  }
  li.append(code.slice(at));
  if (commentAt !== -1) li.append(el('span', 'c', line.slice(commentAt)));
  return li;
}

async function showSource() {
  const { sourceUrl, sourceFile } = state.token;
  try {
    const resp = await fetch(sourceUrl);
    if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
    state.source = (await resp.text()).trimEnd();
    $('source-code').replaceChildren(...state.source.split('\n').map(highlightLine));
  } catch (err) {
    $('source-code').replaceChildren(el('li', '', `Could not load ${sourceFile} (${messageOf(err)}). Refresh to try again.`));
  }
}

/* ── Boot ──────────────────────────────── */

async function fetchLiveTweet({ fresh = false } = {}) {
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), 4500);
  try {
    try {
      const resp = await fetch(`/api/tweet${fresh ? '?fresh=1' : ''}`, {
        signal: ctrl.signal,
        cache: fresh ? 'no-store' : 'default',
      });
      if (resp.ok && (resp.headers.get('content-type') || '').includes('application/json')) {
        const data = await resp.json();
        if (data?.ok && data.text) return data;
      }
    } catch {
      // Fall through to CORS-enabled mirror if /api/tweet is unavailable.
    }
    const id = state.token?.tweetId || '2136113908167365118';
    const resp = await fetch(`https://api.fxtwitter.com/kalepail/status/${id}`, { signal: ctrl.signal });
    if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
    const data = await resp.json();
    const raw = data?.tweet?.raw_text;
    const range = raw?.display_text_range;
    const text = Array.isArray(range) && range.length === 2
      ? Array.from(String(raw.text || '')).slice(range[0], range[1]).join('').trim()
      : String(data?.tweet?.text || '').trim();
    if (!text) throw new Error('empty tweet text');
    return {
      ok: true,
      source: 'FxTwitter mirror',
      url: `https://x.com/kalepail/status/${id}`,
      id,
      authorName: data?.tweet?.author?.name || 'Tyler van der Hoeven',
      authorHandle: '@kalepail',
      postedAt: 'December 24, 2026',
      text,
    };
  } finally {
    clearTimeout(timer);
  }
}

function showToken(token) {
  state.token = token;
  const size = `${token.rawBytes} B`;
  const protocol = `Protocol ${token.protocol}`;
  $('bar-name').textContent = token.id;
  $('bar-size').textContent = size;
  $('bar-protocol').textContent = protocol;
  if (token.tweetUrl) $('bar-post').href = token.tweetUrl;
  $('read-title').textContent = token.sourceFile;
  $('source-stats').textContent = [size, `${token.importsCount} host calls`, `${token.localsCount} locals`, protocol].join(' · ');
  $('tweet-input').value = token.tweet;
  decodeAndVerify();
  showSource();
}

async function loadToken() {
  // server.mjs only listens on this machine, so a public host is never asked for its API.
  if (['localhost', '127.0.0.1', '[::1]'].includes(location.hostname)) {
    try {
      const resp = await fetch('/api/status');
      if (resp.ok && (resp.headers.get('content-type') || '').includes('application/json')) {
        const { tools, token } = await resp.json();
        if (token) return { token, hostcheck: Boolean(tools?.hostcheck) };
      }
    } catch {
      // A plain static server has no API. Use the manifest, like the public site does.
    }
  }
  const resp = await fetch('./manifest.json');
  if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
  return { token: (await resp.json()).token, hostcheck: false };
}

async function boot() {
  clearReport();
  try {
    const { token, hostcheck } = await loadToken();
    $('btn-hostcheck').hidden = !hostcheck;
    showToken(token);
    fetchLiveTweet().then((live) => {
      state.liveTweet = live;
      const matches = live.text.trim() === token.publishedTweet.trim();
      logTrace(matches ? 'ok' : 'err', 'HISTORY', `Checked ${live.authorHandle}'s original post`, matches ? 'Archived bytes match. The X check did not load its code.' : 'The live post differs from the archive. The X check did not load its code.');
    }).catch(() => null);
  } catch (err) {
    setStatus('bad', "Couldn't load the post");
    setStamp('bad', 'Offline', 'refresh to retry');
    logTrace('err', 'OFFLINE', 'The post did not load. Refresh to try again.', messageOf(err), true);
  }
}

/* ── Events ────────────────────────────── */

let liveTimer = 0;

function markTab(listId, isOn) {
  for (const tab of $(listId).querySelectorAll('[role="tab"]')) {
    const on = isOn(tab);
    tab.setAttribute('aria-selected', String(on));
    tab.tabIndex = on ? 0 : -1;
  }
}

// Tabs: click, plus arrow keys, Home and End.
function wireTabs(listId, onSelect) {
  const list = $(listId);
  const tabs = [...list.querySelectorAll('[role="tab"]')];
  list.addEventListener('click', (e) => {
    const tab = e.target.closest('[role="tab"]');
    if (tab) onSelect(tab);
  });
  list.addEventListener('keydown', (e) => {
    const at = tabs.indexOf(document.activeElement);
    if (at === -1) return;
    const to = { ArrowRight: at + 1, ArrowLeft: at - 1, Home: 0, End: tabs.length - 1 }[e.key];
    if (to === undefined) return;
    e.preventDefault();
    const next = tabs[(to + tabs.length) % tabs.length];
    next.focus();
    onSelect(next);
  });
}
wireTabs('bench-tabs', (tab) => {
  markTab('bench-tabs', (t) => t === tab);
  for (const name of ['use', 'attack', 'custom']) $(`panel-${name}`).hidden = name !== tab.dataset.panel;
});

$('btn-decode').addEventListener('click', () => decodeAndVerify({ asked: true }));

// Typing in the post re-checks it on its own after a short pause.
$('tweet-input').addEventListener('input', () => {
  if (!state.token) return;
  fitTweet();
  measurePost($('tweet-input').value);
  setStamp('idle', 'Checking', 'revised hash pending');
  setStatus('idle', 'Checking revised text');
  clearTimeout(liveTimer);
  liveTimer = setTimeout(decodeAndVerify, 500);
});

$('btn-corrupt').addEventListener('click', () => {
  const cur = $('tweet-input').value;
  if (!state.token || cur.length < 10) return;
  const idx = Math.floor(cur.length / 2);
  const flipped = cur[idx] === 'A' ? 'B' : 'A';
  $('tweet-input').value = cur.slice(0, idx) + flipped + cur.slice(idx + 1);
  decodeAndVerify({ note: `#${idx + 1} is now ${flipped}` });
});

$('btn-fetch-x').addEventListener('click', async () => {
  const btn = $('btn-fetch-x');
  if (!state.token || btn.disabled) return;
  btn.disabled = true;
  const prev = btn.textContent;
  btn.textContent = 'Pulling…';
  try {
    const live = await fetchLiveTweet({ fresh: true });
    state.liveTweet = live;
    const matches = live.text.trim() === state.token.publishedTweet.trim();
    logTrace(matches ? 'ok' : 'err', 'HISTORY', `Checked ${live.authorHandle}'s original post`, matches ? 'Archived bytes match. The X check did not load its code.' : 'The live post differs from the archive. The X check did not load its code.');
    btn.textContent = prev;
    flashLabel(btn, 'Checked');
  } catch (err) {
    btn.textContent = prev;
    flashLabel(btn, 'X failed');
    logTrace('err', 'LIVE X', 'Could not fetch live post from X', messageOf(err), true);
  } finally {
    btn.disabled = false;
  }
});
$('btn-reset').addEventListener('click', restorePost);
$('btn-restore-vm').addEventListener('click', restorePost);

function flashLabel(btn, text) {
  btn.dataset.label ||= btn.textContent;
  btn.textContent = text;
  clearTimeout(btn.flashTimer);
  btn.flashTimer = setTimeout(() => { btn.textContent = btn.dataset.label; }, 1600);
}

async function copyText(btn, text) {
  try {
    await navigator.clipboard.writeText(text);
    flashLabel(btn, 'Copied');
  } catch {
    flashLabel(btn, 'Copy blocked');
  }
}
$('btn-copy').addEventListener('click', () => copyText($('btn-copy'), $('tweet-input').value));
$('btn-source-copy').addEventListener('click', () => copyText($('btn-source-copy'), state.source));

$('btn-download').addEventListener('click', () => {
  if (!state.decodedWasm) return flashLabel($('btn-download'), 'Nothing to save');
  const url = URL.createObjectURL(new Blob([state.decodedWasm], { type: 'application/wasm' }));
  const a = document.createElement('a');
  a.href = url;
  a.download = `${state.genuine ? '' : 'altered-'}${state.token.id}.wasm`;
  a.click();
  flashLabel($('btn-download'), 'Saved');
  setTimeout(() => URL.revokeObjectURL(url), 1000);
});

for (const btn of document.querySelectorAll('[data-action]')) {
  btn.addEventListener('click', () => runVmQuickAction(btn.dataset.action));
}
for (const btn of document.querySelectorAll('[data-attack]')) {
  btn.addEventListener('click', () => runAttack(btn.dataset.attack));
}
for (const btn of document.querySelectorAll('[data-amount]')) {
  btn.addEventListener('click', () => {
    $('call-amount').value = btn.dataset.amount;
    syncCallFields();
  });
}
for (const p of PEOPLE) {
  $(`sig-${p}`).addEventListener('change', (e) => {
    if (!state.vm) return;
    const text = `${nameOf(p)} ${e.target.checked ? 'signs again' : 'stopped signing'}`;
    logTrace('info', 'SIGNERS', text);
    setLastCall('idle', e.target.checked ? `${text}.` : `${text}. Try a call that needs them.`);
  });
}
$('panel-custom').addEventListener('submit', runCustomCall);
$('panel-custom').addEventListener('input', syncCallFields);
syncCallFields();

$('btn-browser-fuzz').addEventListener('click', () => runBrowserFuzzN(1000));
$('btn-browser-fuzz-5k').addEventListener('click', () => runBrowserFuzzN(5000));
$('btn-browser-audit').addEventListener('click', runAudit);
$('btn-hostcheck').addEventListener('click', runHostcheck);

$('btn-clear-trace').addEventListener('click', () => {
  $('trace-box').replaceChildren(el('p', 'trace-empty', 'Log cleared. Press anything and it shows up here.'));
});

// Mark the sheet you are reading in the header.
const navLinks = [...document.querySelectorAll('#site-nav a')];
const sheetWatcher = new IntersectionObserver((entries) => {
  for (const entry of entries) {
    if (!entry.isIntersecting) continue;
    for (const a of navLinks) {
      if (a.hash === `#${entry.target.id}`) a.setAttribute('aria-current', 'true');
      else a.removeAttribute('aria-current');
    }
  }
}, { rootMargin: '-45% 0px -54% 0px' });
for (const a of navLinks) sheetWatcher.observe(document.querySelector(a.hash));

if (!sizesItself) new ResizeObserver(fitTweet).observe($('tweet-card'));

boot();

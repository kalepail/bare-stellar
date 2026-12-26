// What the wallet's page believes: wallet/public/app.js keeps a balance and a list out of what it was told, in whatever order that comes, and
// however often the page is closed in between. And what worker.js answers when the archive has the balance, does not have it, or fails.
//   node tests/page.mjs     A few seconds. Needs ./build.sh and wallet/build.sh. Asks nobody anything: the ledgers and the archive are made up here. tests/ledgers.py reads the real ones.
import { readFileSync, writeFileSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { gzipSync, zstdCompressSync } from 'node:zlib';

process.chdir(new URL('..', import.meta.url).pathname);
const read = file => readFileSync(file, 'utf8'), between = (s, a, b) => { const i = s.indexOf(a), j = s.indexOf(b, i); if (i < 0 || j < 0) throw new Error(`the page has no "${i < 0 ? a : b}" any more`); return s.slice(i, j); };
let failed = 0, seed = Number(process.env.SEED ?? 1);
const check = (what, good, more = '') => { console.log(good ? 'ok    ' + what : `FAIL  ${what} ${more}`); failed += !good; };
const below = n => { seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff; return (seed >> 8) % n; };

// ---- the page's own functions, cut out of it -------------------------------------------------------------------------

const APP = read('wallet/public/app.js');
const pageOf = app => new Function(`const FAUCET = '${APP.match(/FAUCET = '(\w+)'/)[1]}';\n${between(app, 'const LEDGER_MS', '\n// What can be sent')}\n${between(app, 'const XLM =', '\n// ---- the program')}\n${between(app, 'const last = (said', '\n// What became')}\n${between(app, '// What became', '\n// ---- what is kept')}
${between(app, 'const total =', '\n// ---- making a wallet')}\nlet W; const load = () => W, save = w => { W = w; }, stop = () => {}, $ = () => ({});\n${between(app, '// What came of an item', '\n// Whatever spends')}
return { outcome, proven, balance, tokenOf, looked, take, read, settle, kindOf, unitsOf, plain, number, sum, cut, became: (w, ...what) => { W = w; became(...what); } };`)();
const page = pageOf(APP);

// ---- one wallet's life -----------------------------------------------------------------------------------------------

// Ledgers go by. Money comes in, this browser pays, somebody else pays with a backup key. The page is open, closed, cut short in the middle of
// a payment, or finds that too much has happened and asks the archive. Or a payment's command is still at work, here or in another tab. Whenever it is up to date, it has to show what the wallet really has.
const US = 'C' + 'A'.repeat(55), THEM = 'G' + 'B'.repeat(55);
function life(page, steps, tell) {
  let ledger = 1000, id = 0;
  const truth = [{ at: ledger, amount: 0n }];                     // every change of the balance that really happened
  const had = at => truth.reduce((sum, x) => x.at <= at ? sum + x.amount : sum, 0n);
  const move = (amount, hash) => truth.push({ at: ledger, amount, hash, who: THEM });
  let w = { items: [], tokens: [{ id: 'own', read: { ledger, amount: '0' } }], read: { ledger, amount: '0' } };
  const coins = [], coinsAt = (at, more) => coins.reduce((sum, x) => x.at <= at || more?.(x) ? sum + x.amount : sum, 0n); // the same for another token, whose transfers nobody proves
  const proof = (from, to) => {                                    // as `pq moved` says it, the newest first
    let s = '';
    for (let n = to; n >= from; n--) {
      for (const x of truth) if (x.at === n && x.amount) s += `${x.amount > 0n ? 'received' : 'sent'} ${x.amount > 0n ? x.amount : -x.amount} stroops ${x.amount > 0n ? 'from' : 'to'} ${x.who} in transaction ${x.hash}\n`;
      s += `that is all of ledger ${n}\n`;
    }
    return s;
  };
  const hash = () => createHash('sha256').update(`${++id}`).digest('hex');
  const wrong = [], hashes = new Map(); // by item: the payment that was really sent
  const atWork = [], ended = [];                                   // payments whose command has not ended, and those where it has said what came of them
  const look = why => {
    const own = truth.filter(x => x.at > w.read.ledger && w.items.some(i => i.hash === x.hash && i.state === 'confirmed')); // it knows of these already
    const shows = page.balance(w), is = own.reduce((sum, x) => sum + x.amount, had(w.read.ledger));
    if (shows !== is) wrong.push(`${why}: shows ${shows}, has ${is}`);
  };
  ledger++; move(BigInt(5e9), hash()); ledger++;
  for (let step = 0; step < steps && !wrong.length; step++) {
    const what = below(10), n = BigInt(1 + below(5) * 1000);
    if (what < 3) move(n, hash());
    else if (what === 3) move(-n, hash());                        // from somewhere else
    else if (what < 7) {                                           // this browser pays
      const h = hash(), until = ledger + below(8), item = { id, kind: 'sent', to: THEM, amount: String(-n), at: id, state: 'sending', hash: h, until }, goes = below(4) > 0;
      w.items.unshift(item); hashes.set(id, h);
      if (goes) move(-n, h);
      const how = below(4);
      if (how === 0) page.cut(item);
      else if (how === 1) atWork.push({ id, ledger, until, state: goes ? 'confirmed' : 'failed' });
      else Object.assign(item, { ledger, state: goes ? 'confirmed' : 'failed' });
    }
    else if (what === 7) coins.push({ at: ledger, amount: n });   // somebody sends coins of the other token, and this browser sends some, as many as it might send of XLM
    else if (what === 8) {
      const h = hash(), goes = below(4) > 0, item = { id, kind: 'sent', to: THEM, token: 'own', amount: String(-n), at: id, state: 'sending', hash: h, until: ledger + below(8) };
      w.items.unshift(item);
      if (goes) coins.push({ at: ledger, amount: -n, hash: h });
      if (below(3)) Object.assign(item, { ledger, state: goes ? 'confirmed' : 'failed' }); else page.cut(item);
      if (item.state === 'lost') wrong.push('the page thinks it can find a payment of another token later');
    }
    ledger += 1 + below(3);
    for (const x of [...atWork]) {                                 // it learns the ledger, then what came of it, and ends. If it failed, only after its last ledger
      const item = w.items.find(i => i.id === x.id);
      if (!x.sent) { if (below(2)) { x.sent = true; if (item.state !== 'confirmed') Object.assign(item, { ledger: x.ledger, state: 'sent' }); } }
      else if (below(3) === 0) { page.became(w, x.id, x.state, false); x.shared = true; } // another tab looked it up
      else if (ledger > x.until || x.state === 'confirmed') { page.became(w, x.id, x.state); atWork.splice(atWork.indexOf(x), 1); if (!x.shared) ended.push(x); }
    }
    const open = Math.min(...w.items.filter(x => x.state === 'sent').map(x => x.ledger)); // the page counts nothing as read from there on
    if (below(4) === 0) {                                          // the archive says how many of those there are
      const t = w.tokens[0], now = ledger - 1 - below(20), changes = coins.filter(x => x.at > t.read.ledger && x.at <= now);
      page.looked(t, { ledger: now, amount: changes.length ? String(coinsAt(now)) : null });
      const known = x => w.items.some(i => i.hash === x.hash && x.hash && i.state === 'confirmed'), shows = page.balance(w, page.tokenOf(w, 'own')), is = coinsAt(t.read.ledger, known);
      if (shows !== is) wrong.push(`the other token at ledger ${now}: shows ${shows}, has ${is}`);
    }
    if (below(3)) continue;
    if (below(3) === 0) ledger += below(300);                      // nobody looked for a while
    const last = ledger - 1;
    w = JSON.parse(JSON.stringify(w));                             // as it is kept
    if (last - w.read.ledger > 100) {                              // too much to go through: the archive says what there is, if that changed
      const now = last - below(64), asked = w.asked ?? 0, moved = truth.some(x => x.at > asked && x.at <= now);
      if (now > w.read.ledger && now < open) {
        page.settle(w, { ledger: now, at: id + 0.5, amount: moved ? String(had(now)) : null, changed: moved ? Math.max(...truth.filter(x => x.at <= now).map(x => x.at)) : null });
        if (!atWork.length) look(`the archive's answer at ledger ${now}`);
      }
    }
    if (last - w.read.ledger <= 100 && last > w.read.ledger) {
      const from = w.read.ledger + 1, to = from + below(last - from + 1);
      page.take(w, proof(from, to), last); if (below(3) === 0) page.take(w, proof(from, to), last); // the same twice does nothing
      page.read(w, Math.max(w.read.ledger, Math.min(to, open - 1)));
      if (w.items.some(x => x.state === 'lost' && x.until <= w.read.ledger)) wrong.push(`a payment that was cut short is still open after its last ledger`);
      if (!atWork.length) look(`all transfers up to ledger ${to}`);
    }
  }
  for (const x of w.items) {                                       // what is called failed did not happen, and what is called confirmed did
    const real = [...truth, ...coins].some(t => t.hash === x.hash);
    if (x.hash && x.kind === 'sent' && ((x.state === 'failed' && real) || (x.state === 'confirmed' && !x.told && !real))) wrong.push(`a payment is called ${x.state}, and it ${real ? 'happened' : 'did not'}`);
    const mine = x.kind === 'sent' && hashes.get(x.id), alike = [...truth, ...coins].some(t => (x.told || t.amount === BigInt(x.amount)) && t.at <= x.until && t.at > x.until - 8); // that much moved at that time, so nobody could tell
    if (mine && x.state === 'confirmed' && ![...truth, ...coins].some(t => t.hash === mine) && !alike) wrong.push('a payment that did not happen is taken for another one');
  }
  if (ended.some(x => { const i = w.items.find(i => i.id === x.id); return i.state !== x.state || i.hash !== hashes.get(x.id); })) wrong.push('a command said what came of its payment, and the page says something else');
  if (new Set(w.items.map(x => x.line).filter(Boolean)).size !== w.items.filter(x => x.line).length) wrong.push('a transfer is in the list twice');
  if (wrong.length && tell) console.log('      ' + wrong[0]);
  return !wrong.length;
}
const lives = (page, tell) => { seed = Number(process.env.SEED ?? 1); let bad = 0; for (let i = 0; i < 3000 && (tell || !bad); i++) bad += !life(page, 40, tell && !bad); return bad; };
const bad = lives(page, true);
check('3,000 wallets: whenever the page is up to date it shows what the wallet has, and calls nothing failed that happened', !bad, `${bad} do not`);

// The same with the page broken on purpose
for (const [what, old, now] of [
  ['a payment that failed counts', "x.state === 'sent' || x.state === 'confirmed'", 'true'],
  ['one that is confirmed does not', "x.state === 'sent' || x.state === 'confirmed'", "x.state === 'sent'"],
  ['what was read counts again', 'x.ledger > read.ledger', 'true'],
  ['another token counts as XLM', 'w.items.filter(x => !x.token && counts(x)', 'w.items.filter(x => counts(x)'],
  ['XLM counts as another token', 'x.token === id && counts(x)', 'counts(x)'],
  ['what the archive says of a token counts twice', "t.read = { ledger: now.ledger, amount: now.amount ?? t.read.amount };", "t.read = { ledger: t.read.ledger, amount: now.amount ?? t.read.amount };"],
  ['an interrupted payment is called failed, though as much came in', 'now.changed > x.until - WINDOW', 'more()'],
  ['any transfer of that size is taken for one that was interrupted', "x.state === 'lost' && fits(x, ledger)", "x.state === 'lost' && ledger <= x.until"],
  ['what came of a payment changes a proven transfer', 'if (!x || !state || x.line) return;', 'if (!x || !state) return;'],
  ['a transfer from another device is taken for one that is still being sent', "x.state === 'lost' && fits", "x.state !== 'confirmed' && fits"],
  ['the same transfer is taken twice', 'if (w.items.some(x => x.line === line)) continue;', ''],
  ['its own payment is listed as another one', 'if (known) Object.assign', 'if (false) Object.assign'],
  ['an interrupted payment stays open', "x.state === 'lost' && x.until <= ledger", 'false'],
  ['an interrupted payment is given up too early', "x.state === 'lost' && x.until <= ledger", "x.state === 'lost'"],
  ["the archive's difference is left out", "w.read.amount = String(now.amount ?? had);", ''],
  ['no change in the archive means nothing is there', 'String(now.amount ?? had)', "String(now.amount ?? '0')"],
]) {
  if (APP.split(old).length !== 2) { check(`broken on purpose: ${what}`, false, 'the page does not have that any more'); continue; }
  check(`noticed when broken on purpose: ${what}`, lives(pageOf(APP.replace(old, () => now))) > 0);
}

// What the archive says of a payment of 5 that was cut short and could be in the ledgers up to 111, if the last change was in that ledger
const after = (changed, amount) => { const w = { items: [{ kind: 'sent', to: THEM, amount: '-5', state: 'lost', until: 111 }], read: { ledger: 100, amount: '100' } }; page.settle(w, { ledger: 255, at: 1, changed, amount }); return w.items.find(x => x.kind === 'sent').state; };
check('an interrupted payment is only confirmed by a change in the ledgers it was good for', after(108, '95') === 'confirmed' && after(250, '95') === 'unknown' && after(103, '95') !== 'confirmed' && after(108, '90') === 'unknown' && after(null, null) === 'failed');

// Anybody can send tiny amounts, and a browser only keeps so much
{
  const w = { items: [], read: { ledger: 0, amount: '100' }, tokens: [] };
  for (let n = 1; n <= 300; n++) { page.take(w, Array.from({ length: 50 }, () => `received 1 stroops from ${THEM} in transaction ${'a'.repeat(64)}\n`).join('') + `that is all of ledger ${n}\n`, 300); }
  page.read(w, 150); page.read(w, 300);
  check('15,000 payments of nearly nothing are all counted, and the newest are kept', page.balance(w) === 15100n && w.items.length === 200 && w.items[0].ledger === 300, `${page.balance(w)} ${w.items.length}`);
}

// ---- the form, and what it sends --------------------------------------------------------------------------------------

// With as much of a page around it as it needs. kept: the wallet, says: what the program says, one piece after the other. code: how it ends, or null
// if the page is closed before. meanwhile: what other tabs do before it is this one's turn
function form(kept, says = [], code = 0, meanwhile, lock = x => x) {
  const ui = {}, sent = [], ways = {}, $ = id => ui[id] ??= { value: '', options: [], hasAttribute: () => false, setAttribute() {}, removeAttribute() {}, focus() {}, parentNode: { style: { setProperty() {} } }, replaceChildren(...o) { this.options = o; this.value = ''; } };
  const page = new Function('$', 'load', 'save', 'pq', 'Option', 'addEventListener', 'navigator', `let backup, making, working = new Set(); const keyFile = () => ({}), show = () => draw(), change = f => { const w = load(); f(w); save(w); };
    ${between(APP, "const NAME", '\n// What can be sent')}\n${between(APP, 'const XLM =', '\n// ---- the program')}\n${between(APP, 'const last = (said', '\n// ---- what is kept')}
    ${between(APP, 'const total =', '\n// ---- making a wallet')}\n${between(APP, 'const unreachable', '\nasync function ask')}\n${between(APP, 'function wrong(', '\n// ---- a backup')}\n${between(APP, 'const OWN =', '\nlet making')}
    function draw() { const w = load();\n${between(APP, "  const choices = [XLM", "  $('available')")} }\n${between(APP, 'const mint =', '\nconst make =')}\nlet swapping, nextTokens;\n${between(APP, 'const add = (', '\nconst held')}\n${between(APP, 'const swap = async', '\n// What the pool')}\nreturn { draw, became, mint, swap };`)($, () => structuredClone(kept), w => { Object.assign(kept, structuredClone(w)); },
    async (args, disk, hear) => { sent.push(args.join(' ')); ways.more = more => hear(says.join('') + more); says.forEach((_, i) => hear?.(says.slice(0, i + 1).join(''))); await new Promise(done => setTimeout(done)); return code === null ? new Promise(() => {}) : { code, said: says.join('') }; }, class { constructor(text, value) { Object.assign(this, { text, value }); } }, () => {}, { locks: { request: async (_, f) => { await meanwhile?.(); const held = Promise.resolve(f()); lock(held); return held; } } });
  page.draw();
  return { $, sent, ...page, more: x => ways.more(x), async pay(token, amount) { $('what').value = token; $('what').onchange(); $('to').value = G; $('amount').value = amount; $('amount').oninput(); }, async submit() { $('send').onsubmit({ preventDefault() {} }); await new Promise(done => setTimeout(done, 5)); return $('said').textContent; } };
}
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const M = 'MAIH3ULLFQ4DGSECF2AR555KZ4KNDGEKN4AFI4SU2M7B43MGK3QJYAAAAAAAAAAAA7DG2', WMAX = 'WB72QEI3MTD4MGWTDHYWMEMN55SGTQVX2QGDAVW7PRZRWJFGNAVXH7777777777774PE6'; // G with the number 7, and C with the highest
const G = 'GAIH3ULLFQ4DGSECF2AR555KZ4KNDGEKN4AFI4SU2M7B43MGK3QJZNSR', C = 'CB72QEI3MTD4MGWTDHYWMEMN55SGTQVX2QGDAVW7PRZRWJFGNAVXGIC7', USD = `USD:${THEM}`;
const [, POOL] = APP.match(/^const POOL = '(C\w{55})'/m), [, USDC] = APP.match(/^const USDC = '(\S+)'/m);
check('the page and the program know the same pool and the same USDC', [`// ${POOL}\n`, `"${USDC}"`].every(x => readFileSync(new URL('../pq/pq.c', import.meta.url), 'utf8').includes(x)));
const h = c => c.repeat(64), sent = (n, until) => `sending ${h(n)}, good until ledger ${until}\n`, said = (n, at) => `included in ledger ${at}\nto check it later: pq result ${at} ${h('f')} ${h(n)}\n`;
const rich = () => ({ address: US, secret: '', items: [], read: { ledger: 100, amount: '1000000000' }, tokens: [{ id: USD, at: C, label: 'USD', name: 'USD', read: { ledger: 100, amount: '200000000' } }, { id: 'own', at: C, label: 'Your token', name: 'coins', read: { ledger: 100, amount: '10000000000' } }] });
const OTHER = 'CB7QVK4ON4MXGVIHHUUZAYGWXHE72BE56L5EWS75OCBX5PYEVC5GNORB', OTHER0 = 'WB7QVK4ON4MXGVIHHUUZAYGWXHE72BE56L5EWS75OCBX5PYEVC5GMAAAAAAAAAAAAAXKQ'; // and with the number 0
const works = 'succeeded, fee 5 stroops\n', fails = 'failed, fee 5 stroops\n', theirs = 'somebody else sent what was signed here, in ledger 6. It counts once, but it may be theirs that did\n', before = `the same was already ${said('a', 5)}`, archived = 'something it needs was archived, so it did nothing, fee 5 stroops. Trying again, and bringing it back\n';
{
  let w = rich(), f = form(w, [sent('a', 7), said('a', 5), works]);
  await f.pay(USD, '2.5'); const button = f.$('go').textContent.replace('\u00a0', ' '), text = await f.submit();
  check('what is chosen and typed is what is sent, and the button says so', button === 'Send 2.5 USD to GAIH3ULL…K3QJZNSR' && f.sent[0] === `send key ${USD} ${G} 25000000` && w.items[0].token === USD && w.items[0].amount === '-25000000' && w.items[0].state === 'confirmed' && text === 'Sent 2.5 USD to GAIH3ULL…K3QJZNSR.', JSON.stringify([button, f.sent, w.items, text]));
  w = rich(); f = form(w, [sent('a', 7), said('a', 5), works]);
  await f.pay('', '5'); await f.submit();
  check('and without a token it is XLM', f.sent[0] === `pay key ${G} 50000000` && w.items[0].token === undefined);
  w = rich(); f = form(w); await f.pay(USD, '5'); w.tokens.shift(); f.draw();
  check('if the chosen token is taken off the list, nothing is sent in its place', f.$('what').value === '' && f.$('amount').value === '' && f.$('go').textContent === 'Send' && (await f.submit(), !f.sent.length));
  w = rich(); f = form(w); await f.pay(USD, '5'); w.tokens.pop(); f.draw();
  check('if another one is, what was typed stays', f.$('what').value === USD && f.$('amount').value === '5');
  w = rich(); f = form(w, [before, works]); await f.pay('own', '5');
  check('the same payment twice within a minute is sent once, and the page says so', /wasn’t sent again/.test(await f.submit()) && !w.items.length);
  w = rich(); f = form(w, [before, archived, sent('b', 15), said('b', 12), works]); await f.pay('own', '5');
  check('but if the first one did nothing and the program sends another, that one counts', (await f.submit()).startsWith('Sent 5 coins') && w.items[0]?.state === 'confirmed' && w.items[0].hash === h('b') && w.items[0].ledger === 12, JSON.stringify(w.items));
  const lost = async to => { const f = form({ ...rich(), own: `C${'B'.repeat(55)}`, address: OTHER }); await f.pay('', '5'); f.$('to').value = to; await f.submit(); return !f.sent.length && /What is sent there is lost/.test(f.$('to-error').textContent); };
  check('nor to a token itself, whatever is sent', await lost(C) && await lost(WMAX) && await lost(page.tokenOf(rich()).at));
  const typed = to => { f = form(rich()); f.$('amount').value = '5'; f.$('to').value = to; f.$('to').oninput(); return [f.$('to-error').textContent, f.$('go').textContent.replace('\u00a0', ' ')]; };
  const wrong = G.replace('Q', 'R'), key = 'SACQLR34F634EPEVCDRMFQ7QLW6USJXIBV2VV6JNG3Q5LA66ILUPSXRZ';
  check('a wrong address is noticed when it is pasted, but not while one is typed', /isn’t a complete address/.test(typed(wrong)[0]) && /isn’t a complete address/.test(typed(`${M.slice(0, -1)}A`)[0]) && !typed(M)[0] && !typed(OTHER0)[0] && /What is sent there is lost/.test(typed(WMAX)[0]) && !typed(M.slice(0, 68))[0] && !typed(WMAX.slice(0, 56))[0] && /secret key/.test(typed(key)[0]) && !typed(G.slice(0, 55))[0] && !typed(` ${G}\n`)[0]);
  check('and the button names only somebody who can be paid', typed(G)[1] === 'Send 5 XLM to GAIH3ULL…K3QJZNSR' && typed(M)[1] === `Send 5 XLM to MAIH3ULL…${M.slice(-8)}` && [wrong, `${M.slice(0, -1)}A`, key, '', G.slice(0, 55)].every(to => typed(to)[1] === 'Send 5 XLM'));
  w = rich(); f = form(w, [sent('a', 15) + said('a', 12)]); await f.pay(USD, '5'); f.$('to').value = M; await f.submit();
  check('an address with a number is given to the program whole, and kept so', same(f.sent, [`send key ${USD} ${M} 50000000`]) && w.items[0].to === M, f.sent.join('; '));
  f = form({ ...rich(), address: C }); await f.pay('', '5'); f.$('to').value = WMAX; await f.submit();
  check('and one that is this wallet with a number is still this wallet', !f.sent.length && /this wallet’s own/.test(f.$('to-error').textContent));
  w = rich(); w.tokens[1].read.amount = '-5'; f = form(w); await f.pay('own', '7'); await f.submit();
  check('and nothing is sent from less than nothing', !f.sent.length);
  // The same again. If the page knows what came of the last one, it says that this is one more. If not, it says what it said before, so only one can count
  w = rich(); f = form(w, [sent('a', 7), said('a', 5)], 3); await f.pay(USD, '5'); await f.submit();
  f = form(w, [sent('b', 7), said('b', 6), works]); await f.pay(USD, '5'); await f.submit(); await f.pay(USD, '5'); await f.submit(); await f.pay(USD, '6'); await f.submit(); await f.pay('', '5'); await f.submit(); await f.pay(USD, '5'); f.$('to').value = OTHER; await f.submit(); await f.mint(); await f.mint();
  check('the same again is sent as one more, and anything else is not', same(f.sent, [`send key ${USD} ${G} 50000000 after 5`, `send key ${USD} ${G} 50000000 after 6`, `send key ${USD} ${G} 60000000`, `pay key ${G} 50000000`, `send key ${USD} ${OTHER} 50000000`, 'mint key 10000000000', 'mint key 10000000000 after 6']), f.sent.join('; '));
  w = rich(); w.read.amount = w.tokens[0].read.amount = '1000000000000'; let wrongly = '';
  const last = {}, ways = [ // how a payment in ledger n can go: what the program says, how it ends, and whether the page then knows what came of it. Without that: nothing was sent
    [() => [], 1], [n => ['the same was already ' + said('a', n)], 1], [n => [sent('a', n + 3)], 3, false], [n => [sent('a', n + 3), said('a', n), works], 0, true],
    [n => [sent('a', n + 3), said('a', n), 'failed, fee 5 stroops\n'], 1, true], [n => [sent('a', n + 3), said('a', n)], 3, true], [n => [sent('a', n + 3), said('a', n)], 3, false]];
  for (let n = 1000; n < 1600 && !wrongly; n++) {
    const token = [USD, ''][below(2)], amount = String(5 + below(2)), key = token + amount, [says, code, known] = ways[below(ways.length)], expected = last[key]?.known ?? last[key]?.after;
    f = form(w, says(n), code); await f.pay(token, amount); await f.submit();
    if (!f.sent[0]?.endsWith(` ${amount}0000000${expected ? ` after ${expected}` : ''}`)) wrongly = `${f.sent[0]}, and not after ${expected}`;
    if (known === false && says(n).length > 1) f.became(w.items[0].id, 'failed', false); // it failed, but until its window ends somebody else can use what was signed
    if (known !== undefined) last[key] = { after: expected, ...known && { known: n } };
  }
  check('whatever came of the ones before: never a new number while one like it is in doubt, and always one once it is not', !wrongly, wrongly);
  // Pressed while another tab is still sending just that. It is decided by what was known then
  const going5 = more => ({ id: 1, kind: 'sent', to: G, token: USD, amount: '-50000000', state: 'sending', hash: h('a'), until: 7, ...more });
  w = rich(); w.items = [going5()]; f = form(w, [before], 1, () => { Object.assign(w.items[0], { state: 'sent', ledger: 5 }); }); await f.pay(USD, '5');
  check('the same payment pressed in two tabs is a second try, though the first is through when it is its turn', /wasn’t sent again/.test(await f.submit()) && same(f.sent, [`send key ${USD} ${G} 50000000`]) && w.items.length === 1, f.sent.join());
  w = rich(); f = form(w, [], 0, () => { w.address = OTHER; }); await f.pay('', '5'); await f.submit();
  check('nothing is sent from another wallet than the one it was asked for', !f.sent.length && !f.$('go').disabled && !w.items.length);
  w = rich(); w.items = [going5({ state: 'failed', ledger: 5 })]; f = form(w, [before], 1); await f.pay(USD, '5'); await f.submit();
  check('if only a ledger says that one failed, its own command may still be at work', same(f.sent, [`send key ${USD} ${G} 50000000`]));
  // The program finds out what came of one that was cut short, when it is asked for again
  for (const [came, state] of [[works, 'confirmed'], ['failed, fee 5 stroops\n', 'failed'], ['', 'unknown']]) {
    w = rich(); w.items = [going5({ state: 'unknown' })]; f = form(w, [sent('b', 7), before, came], came ? 1 : 3); await f.pay(USD, '5'); const text = await f.submit();
    const now = same(w.items.map(x => [x.id, x.state, x.hash]), [[1, state, h('a')]]);
    f = form(w, [sent('c', 7), said('c', 6), works]); await f.pay(USD, '5'); await f.submit();
    check(`it is refused, and the last one is now ${state}, so the next is ${came ? 'one more' : 'still a second try'}`, /wasn’t sent again/.test(text) && now && f.sent[0].endsWith(came ? ' after 5' : ' 50000000'), JSON.stringify([text, w.items, f.sent]));
  }
  // It failed, but nobody saw whether somebody else sent what was signed for it since
  for (const says of [[sent('a', 7), said('a', 5), fails], [sent('a', 7), said('a', 5), fails, theirs], [before, fails]]) {
    w = rich(); if (says[0] === before) w.items = [going5({ state: 'unknown' })]; f = form(w, says, 3); await f.pay(USD, '5'); await f.submit(); const now = w.items.map(x => x.state).join();
    f = form(w, [sent('c', 7), said('c', 6), works]); await f.pay(USD, '5'); await f.submit();
    check('one that failed, but may still be paid by somebody else, is in doubt at once', now === 'unknown' && f.sent[0].endsWith(' 50000000'), JSON.stringify([now, f.sent]));
  }
  // The last one is in doubt, did nothing after all, and the one that the program sends for it is not accepted. Or that one goes through
  w = rich(); w.items = [going5({ state: 'unknown' })]; f = form(w, [before, archived, sent('b', 15)], 1); await f.pay(USD, '5');
  check('if a second try is not accepted, it says so, and the next one can be sent', /didn’t accept this/.test(await f.submit()) && !f.$('go').disabled && same(w.items.map(x => x.id), [1]), JSON.stringify([f.$('said').textContent, w.items]));
  // The first is sent once more by itself, and gets into a later ledger than the second, which is in doubt
  w = rich(); f = form(w, [sent('a', 7), said('a', 5), archived], null); await f.pay(USD, '5'); await f.submit(); const f1 = f; await new Promise(done => setTimeout(done, 5));
  f = form(w, [sent('b', 15)], 3); await f.pay(USD, '5'); await f.submit(); const second1 = f.sent[0]; w.items[0].state = 'unknown'; f1.more(sent('c', 15) + said('c', 9)); page.take(w, '', 9);
  f = form(w, [sent('d', 15)], 3); await f.pay(USD, '5'); await f.submit();
  check('a third asks for the second again, though the first is in a later ledger', w.items.at(-1).ledger === 9 && second1.endsWith(' after 5') && f.sent[0].endsWith(' after 5'), JSON.stringify([second1, f.sent, w.items.map(x => [x.id, x.at, x.state, x.ledger])]));
  // What is typed while something is sent stays, and what failed is called by its name, also if it is off the list
  w = rich(); f = form(w, [sent('a', 7), said('a', 5), works]); await f.pay('', '5'); const going = f.submit(); f.$('to').value = OTHER; await going;
  check('what is typed for the next one stays', f.$('to').value === OTHER && f.$('amount').value === '5');
  w = rich(); f = form(w, [sent('a', 7), said('a', 5), works]); await f.pay('', '5'); const going2 = f.submit(); f.$('what').value = USD; await going2;
  check('also if it is only another token', f.$('to').value === G && f.$('amount').value === '5');
  w = rich(); f = form(w, [before], 1); await f.pay('', '5'); const going3 = f.submit(); f.$('amount').value = '44'; const refused = await going3;
  check('and then a refusal says which one it is about', refused.startsWith('5 XLM to GAIH3ULL…K3QJZNSR: Exactly this'), refused);
  for (const [says, code, text] of [[[sent('a', 7), theirs], 3, '5 XLM to GAIH3ULL…K3QJZNSR: Exactly this'], [[sent('a', 7)], 3, '5 XLM to GAIH3ULL…K3QJZNSR: The connection broke'], [[sent('a', 7), said('a', 5), works], 0, 'Sent 5 XLM to GAIH3ULL…K3QJZNSR.']]) {
    w = rich(); f = form(w, says, code); await f.pay('', '5'); const going4 = f.submit(); f.$('amount').value = '44'; const told = await going4;
    check('and so does whatever else is said then', told.startsWith(text) && f.$('amount').value === '44', told);
  }
  w = rich(); f = form(w, [before], 1); await f.pay('', '5'); const refused1 = await f.submit();
  check('it always does, as the form can be changed later too', refused1.startsWith('5 XLM to GAIH3ULL…K3QJZNSR: Exactly this'), refused1);
  w = rich(); f = form(w, [], 0, () => { w.address = OTHER; }); await f.pay('', '5'); const nothing = await f.submit();
  check('if another tab has made another wallet meanwhile, it says nothing', nothing === '' && !f.sent.length, nothing);
  // Activity's time is when the wallet began with it. When it was confirmed is not always known, so it doesn't claim to say that
  const clock = new Function(`${between(APP, 'function time(', '\n// ----')}\nreturn time;`)();
  const shown = new Function('x', 'n', `${between(APP, 'function time(', '\n// ----')}\nconst state = {};\n${between(APP, 'state.textContent = {', '\n    return li;')}\nreturn state.textContent;`);
  check('the time stands before what came of it', shown({ state: 'confirmed', at: 0 }, 0n) === `${clock(0)}, confirmed` && shown({ state: 'confirmed', told: true, at: 0 }, 0n) === `${clock(0)}, according to Stellar’s archive`, shown({ state: 'confirmed', at: 0 }, 0n));
  const no = more => shown({ kind: 'sent', to: G, hash: h('a'), state: 'failed', at: 0, ...more }, -50000000n);
  check('and who says that it did not go through, if that is only the archive', no({ told: true }).startsWith('Didn’t go through, according to Stellar’s archive.') && no({}).startsWith('Didn’t go through.'), no({ told: true }));
  w = rich(); f = form(w, [sent('a', 7), said('a', 5), works]); await f.pay('', '5'); f.submit(); await f.submit();
  check('a second press while it is being sent does nothing, and then the form is empty', f.sent.length === 1 && !f.$('to').value && !f.$('amount').value && !f.$('go').disabled);
  { // the lock is what the next one waits for
    const order = [], g = form(rich(), [sent('a', 7), 'included in ledger 5\n'], null, undefined, p => p.then(() => order.push('next'))), soon = () => new Promise(done => setTimeout(done, 5));
    g.mint().then(() => order.push('asked')); await soon(); const early = order.join();
    g.more(said('a', 5).split('\n')[1] + '\n'); await soon();
    check('the next command waits until the ledger after this one is there, and whoever asked for this one does not', early === 'asked' && order.join() === 'asked,next', `${early} | ${order}`); }
  let opened = 0; w = rich(); f = form(w, [sent('a', 7), 'included in ledger 5\n', { toString() { if (!opened++) w.items[0].state = 'unknown'; return said('a', 5).split('\n')[1] + '\n'; } }], 3); await f.pay(USD, '5'); await f.submit(); // a tab that is opened just then thinks that nobody works on it
  check('what can be looked up is looked up, whatever another tab took it for', w.items[0].state === 'sent' && w.items[0].header === h('f'), JSON.stringify(w.items));
  w = rich(); w.items = [{ id: 1, kind: 'sent', to: G, token: USD, amount: '-50000000', state: 'sent' }]; w.tokens = []; f = form(w); f.became(1, 'failed');
  check('and what failed has its own name when its token is off the list', f.$('said').textContent.startsWith('5 USD to '), f.$('said').textContent);
  w = null; const begin = new Function('load', 'save', `${between(APP, 'const begin =', '\nconst total')}\nreturn begin;`)(() => w, x => { w = x; }); begin({ secret: 'one' }); begin({ secret: 'two' });
  check('a wallet is never put in the place of another one', w.secret === 'one');
  // What came of a payment can be known after the next one was sent
  w = rich(); w.items = [{ id: 1, kind: 'sent', to: G, amount: '-5000000', state: 'sent' }, { id: 2, kind: 'sent', to: G, token: USD, amount: '-50000000', state: 'sent' }]; f = form(w);
  f.became(1, 'failed'); const first1 = f.$('said').textContent; f.became(2, 'failed');
  w = rich(); w.items = [{ id: 1, kind: 'sent', to: G, amount: '-5', state: 'sent' }]; const g = form(w); g.$('said').textContent = 'Sent'; g.became(1, 'confirmed');
  check('if a payment fails, it says which one, and nothing if it did not', g.$('said').textContent === 'Sent' && first1 === '0.5 XLM to GAIH3ULL…K3QJZNSR didn’t go through.' && f.$('said').textContent === '5 USD to GAIH3ULL…K3QJZNSR didn’t go through.', first1);
  // A swap is a payment to the pool
  const press = async (amount, ...way) => { w = rich(); w.read.amount = amount; f = form(w, ...way); await f.swap(); await new Promise(done => setTimeout(done, 5)); return [f.sent, w.items.map(x => [x.to, x.amount, x.state]), f.$('swap-said').textContent]; };
  const swapped = await press('500000000', [sent('a', 7), said('a', 5), 'succeeded, fee 5 stroops\n']);
  check('a swap asks for at least 10 USDC for 50 XLM, and is listed as what was paid', same(swapped.slice(0, 2), [['swap key 500000000 100000000'], [[POOL, '-500000000', 'confirmed']]]) && swapped[2].startsWith('Sent.'), JSON.stringify(swapped));
  check('USDC is on the list then', w.tokens.at(-1).id === USDC && w.tokens.length === 3);
  await press('500000000', [sent('a', 7), said('a', 5), 'failed, fee 5 stroops\n'], 1);
  check('one that fails is said to have failed below the list, and not under the form', w.items[0].state === 'failed' && f.$('swap-said').textContent.startsWith('The swap didn’t') && !f.$('said').textContent, JSON.stringify([w.items, f.$('swap-said').textContent, f.$('said').textContent]));
  const poor = await press('499999999'); check('and not without 50 XLM', !poor[0].length && !poor[1].length && poor[2] === 'You need 50 XLM for this.', JSON.stringify(poor));
  // The wallet's own token. Making it fails if there is one already, and then there is nothing to say about it. Making more fails if there is none
  const own = (kind, amount) => { const w = rich(); w.items = [{ id: 1, kind, state: 'sent', ...kind === 'mint' && { token: 'own', amount: '1000' } }]; w.tokens[1].read.amount = amount; form(w).became(1, 'failed'); return `${w.items.length} ${w.tokens.length}`; };
  check('a token that was there already stays, and one that never was does not', own('token', '0') === '0 2' && own('mint', '0') === '1 1' && own('mint', '7') === '1 2');
  // What the wallet signs is good without the transaction around it. So if that failed, somebody else can still send it, until it expires
  const state = async (token, says, code, later) => { const w = rich(), f = form(w, says, code); await f.pay(token, '5'); await f.submit(); if (later) f.became(w.items[0].id, later, !!w.items[0].over); return w.items[0].state; };
  const first = [sent('a', 7), said('a', 5)], late = 'whether it worked is not known yet\n';
  check('a payment is only called failed when nobody else can send it any more', await state(USD, [...first, fails], 1) === 'failed' && await state(USD, [...first, fails], -1) === 'unknown' && await state(USD, [...first, late], 3, 'failed') === 'failed');
  check('if somebody else did, or the page was closed before, it says that it does not know', await state(USD, [...first, archived, theirs], 3, 'failed') === 'unknown' && await state(USD, [...first, fails, theirs], 3, 'failed') === 'unknown' && await state('', [...first, fails, theirs], 3, 'failed') === 'lost'
    && await state(USD, [...first, archived], null, 'failed') === 'unknown' && await state('', [...first, fails], null, 'failed') === 'lost');
  w = rich(); f = form(w, [...first, archived, sent('b', 15)], 1); await f.pay('own', '5'); await f.submit();
  check('if the first one did nothing and the next never got into a ledger, it says so', w.items[0]?.state === 'failed' && f.$('said').textContent === '5 coins to GAIH3ULL…K3QJZNSR didn’t go through.', `${w.items[0]?.state} ${f.$('said').textContent}`);
  w = rich(); f = form(w, [theirs], 3); await f.pay('own', '5');
  check('if somebody else has just sent what was signed for the same payment, that is not a broken connection', /wasn’t sent again/.test(await f.submit()) && !w.items.length, f.$('said').textContent);
  for (const [token, doubt] of [['own', 'unknown'], ['', 'lost']]) {
    w = rich(); f = form(w, [sent('a', 7), theirs], 3); await f.pay(token, '5');
    check('nor if they did while it was being sent, and then it stays in Activity', /wasn’t sent again/.test(await f.submit()) && same(w.items.map(x => x.state), [doubt]), JSON.stringify([f.$('said').textContent, w.items]));
  }
  w = rich(); f = form(w, [sent('a', 7)], 3); await f.pay('own', '5');
  check('and a broken connection is still called one', /connection broke.*Please check/.test(await f.submit()) && w.items[0].state === 'unknown', f.$('said').textContent);
  check('and what is proven to have worked, worked', await state(USD, [...first, works], 0) === 'confirmed' && await state(USD, [...first, late], 3, 'confirmed') === 'confirmed' && await state(USD, [...first, archived, theirs], 3, 'confirmed') === 'confirmed');
}

// ---- making a wallet ---------------------------------------------------------------------------------------------------

{
  // answers: what the faucet does with each request, in turn. says: what the program says each time
  const setUp = (w, answers, says) => { const ui = {}, stub = { load: () => structuredClone(w), change: f => f(w), $: id => ui[id] ??= {}, show() {}, became() {}, keep() {}, scrollTo() {}, setTimeout: f => setImmediate(f), keyFile: () => ({}), unreachable: 'unreachable',
    navigator: { locks: { request: (_, f) => f() } }, fetch: async url => { asked.push(url.slice(-1)); return answers.shift()(); }, pq: async (args, disk, hear) => { const said = says.shift(); if (said) hear(said); } }, asked = [];
    return { setup: new Function(...Object.keys(stub), `const NAME = '', working = new Set();\n${between(APP, 'const last = (said', '\n// ---- what is kept')}\n${between(APP, 'async function gift', '\n// A wallet is paid for')}\nreturn setup;`)(...Object.values(stub)), ui, asked }; };
  const yes = () => ({ ok: true }), no = () => ({ ok: false, text: async () => 'busy' }), had = () => ({ ok: false, text: async () => 'account already funded to starting balance' }), start = () => ({ payer: 'P', address: 'A', secret: '', items: [], funded: {} });
  let w = start(), late, s = setUp(w, [no, () => new Promise(done => { late = done; }), no, no, yes], [sent('a', 7) + said('a', 6)]);
  const first = s.setup(); await new Promise(done => setTimeout(done, 20)); const early = s.ui['setup-error'].textContent; late(yes()); await first;
  check('another try is only offered once the faucet has answered everything', !early && /faucet/.test(s.ui['setup-error'].textContent) && s.ui.again.hidden === false && same(w.items.map(x => x.kind), ['faucet']));
  s.asked.length = 0; await s.setup();
  check('and it asks only for what is missing, for the same wallet', same(s.asked, ['P']) && w.made && w.address === 'A' && same(w.items.map(x => x.kind), ['made', 'faucet']), JSON.stringify([s.asked, w.items]));
  w = start(); s = setUp(w, [yes, yes, yes, had], ['', sent('a', 7) + said('a', 6)]); await s.setup(); const failed1 = s.ui['setup-error'].textContent; s.asked.length = 0; await s.setup();
  check("if the wallet couldn't be made, the faucet is asked again, as the network may have been cleared, and what it gives is listed once", failed1 === 'unreachable' && same(s.asked, ['P', 'A']) && w.made && same(w.items.map(x => x.kind), ['made', 'faucet']), JSON.stringify([s.asked, w.items]));
  // The faucet's answer is no proof: pending until proven by a ledger or told by the archive, with whatever real amount it gave, once
  const fitem = w.items.find(x => x.kind === 'faucet'), shown = new Function('x', 'n', `${between(APP, 'function time(', '\n// ----')}\nconst state = {};\n${between(APP, 'state.textContent = {', '\n    return li;')}\nreturn state.textContent;`);
  const pend = () => ({ items: [structuredClone(fitem)], read: { ledger: 100, amount: '0' }, tokens: [] });
  const w0 = pend(); page.read(w0, 150); page.settle(w0, { ledger: 260, at: 1, changed: null, amount: null });
  const w1 = pend(), FAUCET = APP.match(/FAUCET = '(\w+)'/)[1], proof5k = `received 7 stroops from ${THEM} in transaction ${h('c')}\nthat is all of ledger 106\nreceived 50000000000 stroops from ${FAUCET} in transaction ${h('a')}\nthat is all of ledger 105\n`;
  page.take(w1, proof5k, 106); page.take(w1, proof5k, 106); page.read(w1, 106); page.settle(w1, { ledger: 260, at: 2, changed: 106, amount: '50000000007' });
  page.take(w1, `received 100 stroops from ${THEM} in transaction ${h('b')}\nthat is all of ledger 261\n`, 261);
  const w2 = pend(); page.settle(w2, { ledger: 260, at: 2, changed: 105, amount: '50000000000' }); page.settle(w2, { ledger: 324, at: 3, changed: 300, amount: '50000000100' });
  const pendingState = fitem.state !== 'confirmed' && fitem.state !== 'sending' && !(fitem.state === 'sent' && !fitem.header);
  check("the faucet's answer is pending and counts only once proven or told, with the real amount",
    pendingState && !!shown(fitem, 0n) && page.balance(pend()) === 0n && page.balance(w0) === 0n && w0.items[0].state !== 'confirmed'
    && page.balance(w1) === 50000000107n && w1.items.filter(x => x.kind === 'faucet').length === 1 && w1.items.find(x => x.kind === 'faucet').amount === '50000000000' && w1.items.find(x => x.kind === 'faucet').state === 'confirmed' && !w1.items.find(x => x.kind === 'faucet').told
    && page.balance(w2) === 50000000100n && w2.items.filter(x => x.kind === 'faucet').length === 1 && w2.items.find(x => x.kind === 'faucet').amount === '50000000000' && w2.items.find(x => x.kind === 'faucet').told === true && w2.items.some(x => x.kind === 'received' && x.amount === '100'),
    JSON.stringify([fitem, shown(fitem, 0n), String(page.balance(pend())), String(page.balance(w0)), String(page.balance(w1)), w1.items, String(page.balance(w2)), w2.items]));
}

// ---- restoring a wallet ------------------------------------------------------------------------------------------------

{
  // key: secret, at: optional wallet address, keys: /keys response (array, null, or 'error'), balance: /balance response, recent: in /ledgers
  const S = 'SACQLR34F634EPEVCDRMFQ7QLW6USJXIBV2VV6JNG3Q5LA66ILUPSXRZ', X = 'X' + 'A'.repeat(52) + 'AAA';
  const XHEX = '00'.repeat(32);
  const tryOpen = async ({ at = '', keys = [XHEX], amount = '100', recent = false } = {}) => {
    const ui = {}, asked = []; let opened = null, gifted = 0;
    const $ = id => ui[id] ??= { value: at ? `${S}\n${at}` : S, hasAttribute: () => false, setAttribute() {}, removeAttribute() {}, focus() {}, onclick() {} };
    const stub = { $, keyFile: () => ({}), pq: async () => ({ code: 0, said: `account ${G}\nkey     ${X}\ntoken   ${OTHER}\nwallet  ${at || C}\n` }),
      ask: async path => { asked.push(path); if (path.startsWith('/keys/')) { if (keys === 'error') throw new Error('500'); return { keys }; } if (path === '/ledgers') return recent ? { 101: [(at || C).slice(0, 8)] } : { 101: [] }; return { ledger: 100, amount }; },
      gift: async () => { gifted++; }, begin: w => { opened = w; }, refresh() {}, keep() {}, knownOwn: async () => {}, scrollTo() {} };
    new Function(...Object.keys(stub), `const XLM = { at: 'XLM' };\n${between(APP, 'function kindOf', '\nfunction time')}\n${between(APP, 'const unreachable', '\nasync function ask')}\n${between(APP, 'const look =', "\n$('create').onclick")}\n${between(APP, "$('restore').onsubmit", '\n// ---- sending')}\n${between(APP, 'function wrong(', '\nfunction checkTo')}`)(...Object.values(stub));
    await $('restore').onsubmit({ preventDefault() {} });
    return { opened, gifted, err: ui['secret-error'].textContent, asked };
  };
  const [okBackup, badBackup, nullBackup, nullFirst, badFirst, okFirst, errKeys, noXlm] = await Promise.all([
    tryOpen({ at: C, keys: [XHEX] }), tryOpen({ at: C, keys: ['11'.repeat(32)] }), tryOpen({ at: C, keys: null }),
    tryOpen({ keys: null, amount: null, recent: true }), tryOpen({ keys: ['11'.repeat(32)] }), tryOpen({ keys: [XHEX] }), tryOpen({ at: C, keys: 'error' }), tryOpen({ at: C, amount: null }),
  ]);
  check('a key that the wallet does not obey does not open it, nor ask the faucet, and errors say unreachable',
    !!okBackup.opened && okBackup.gifted === 1 && !badBackup.opened && !badBackup.gifted && /6/.test(badBackup.err) && !nullBackup.opened && !nullBackup.gifted && /6/.test(nullBackup.err)
    && !!nullFirst.opened && !nullFirst.gifted && !badFirst.opened && /6/.test(badFirst.err) && !!okFirst.opened && !errKeys.opened && !errKeys.gifted && /Can’t reach/.test(errKeys.err) && noXlm.opened?.read.amount === '0',
    JSON.stringify([okBackup, badBackup, nullBackup, nullFirst, badFirst, okFirst, errKeys].map(r => [!!r.opened, r.gifted, r.err])));
}

// ---- one look at what happened ----------------------------------------------------------------------------------------

// w: the wallet, said: what the program says, ledgers: the newest there are, or null if the site gives no answer, archive: its newest. What it asks for, and what is left
async function look(w, said, ledgers, archive = 191, silent, code = 0, meanwhile) { // silent: the token that gets no answer. code: how the program ends. meanwhile: what another tab does while it runs
  let stopped = false;
  const asked = [], stub = { load: () => structuredClone(w), save: x => { w = x; }, change: f => f(w), doubt: null, stop: () => { stopped = true; }, document: {}, working: new Set(), show() {}, $: () => ({}),
    pq: async args => { asked.push(args[0]); meanwhile?.(w); return { code, said }; }, ask: async path => { asked.push(path); if (silent && path.includes(silent)) throw new Error(); if (path !== '/ledgers') return { ledger: archive, at: 0, changed: null, amount: null }; if (!ledgers) throw new Error(); return Object.fromEntries(ledgers.map(n => [n, []])); } };
  const { refresh, unit } = new Function(...Object.keys(stub), `let backup, making, swapping; const XLM = {}, unreachable = '';\n${between(APP, 'const NAME', '\n// What can be sent')}\n${between(APP, 'const last = (said', '\n// ---- what is kept')}\n${between(APP, 'const total =', '\n// ---- addresses')}
    ${between(APP, '// What came of an item', '// Whatever spends')}\n${between(APP, 'const look =', '\nasync function open')}\n${between(APP, 'const OWN =', '\nlet making')}\n${between(APP, 'const add = (', '\nconst mint =')}\n${between(APP, 'async function swapped', "\n$('token').oninput")}\n${between(APP, 'const taken =', '\n// ---- what is on')}\nreturn { refresh, unit };`)(...Object.values(stub));
  await refresh(); await new Promise(done => setTimeout(done));
  return { w, asked, unit, stopped };
}
{
  const ledgers = Array.from({ length: 100 }, (_, i) => 101 + i), item = more => ({ ...rich(), made: true, items: [{ id: 1, kind: 'sent', to: G, token: USD, amount: '-5', state: 'sent', until: 107, ledger: 105, hash: h('a'), header: h('f'), ...more }] });
  const states = await Promise.all([{}, { over: true }, { token: undefined }].map(async more => (await look(item(more), 'failed, fee 5 stroops\n', ledgers)).w.items[0].state));
  check('a page that was closed too early looks up what came of a payment, and calls it failed only if nobody can send it any more. One in XLM it looks for in the ledgers', states.join() === 'unknown,failed,lost', states.join());
  const ahead = () => ({ ...item(), read: { ledger: 5000, amount: '1' } }), again = await look(ahead(), '', ledgers);
  check('it asks what to do with its wallet if the network seems to have begun again, and not if there is no answer', again.stopped && again.w.read.ledger === 5000 && !(await look(ahead(), '', null)).stopped && !(await look(ahead(), '', [])).stopped);
  const stays = await Promise.all([5100, 4930, 4001].map(async archive => { const r = await look(ahead(), '', ledgers, archive); return r.stopped ? 'stopped' : r.w.read.ledger; }));
  check('nor if only the list of ledgers is far behind, and the archive is not, or less so', stays.every(n => n === 5000), String(stays));
  const asks = async n => (await look({ ...rich(), made: true }, '', ledgers.slice(0, n))).asked.filter(x => x.startsWith('/balance')).length;
  check('it asks for tokens only when there can be something newer', await asks(64) === 0 && await asks(65) === 2);
  const two = rich(); two.tokens[0].at = US;
  const some = (await look({ ...two, made: true }, '', ledgers, 191, `/${US}/${US}`)).w.tokens;
  check('if one token gets no answer, the others still do', some[0].read.ledger < 191 && some.slice(1).every(t => t.read.ledger === 191), some.map(t => t.read.ledger).join());
  check('and a wallet that is a little ahead of the list is kept', (await look({ ...item(), read: { ledger: 1199, amount: '1' } }, '', ledgers, 5)).stopped === false);
  // A swap: what the pool gave is looked up in the ledger's file, once, and only until the archive's answer is newer
  const swap = more => ({ ...rich(), made: true, tokens: [{ id: USDC, at: US, name: 'USDC', read: { ledger: 190, amount: '5' } }], items: [{ id: 1, kind: 'sent', swap: true, to: POOL, amount: '-500000000', state: 'confirmed', at: 9, ledger: 195, hash: h('a'), ...more }] });
  const gave = `received 7 stroops of USDC from ${POOL} in transaction ${h('b')}\nreceived 209761222 stroops of USDC from ${POOL} in transaction ${h('a')}\nthat is all of ledger 195\n`;
  const one = await look(swap(), gave, ledgers), two2 = await look(one.w, gave, ledgers), got = one.w.items[0];
  check('what a swap gave is listed once, and counts', one.w.items.length === 2 && got.kind === 'received' && got.token === USDC && got.amount === '209761222' && got.ledger === 195 && page.balance(one.w, one.w.tokens[0]) === 209761227n && two2.w.items.length === 2 && !two2.asked.includes('moved'), JSON.stringify(one.w.items));
  const not = await Promise.all([swap({ ledger: 190 }), swap({ state: 'sent' }), swap({ state: 'failed' }), swap({ swap: undefined }), swap({ told: true }), { ...swap(), tokens: [] }].map(async w => { const r = await look(w, gave, ledgers); return r.w.items.length === 1 && !r.asked.includes('moved'); }));
  check('and not if the archive has it already, it did not happen, it was no swap, or USDC is off the list', not.every(Boolean), String(not));
  check('if the ledger is not there yet, or not all of it, nothing is made up', (await look(swap(), '', ledgers)).w.items.length === 1 && (await look(swap(), gave, ledgers, 191, undefined, 1)).w.items.length === 1);
  check('two tabs that look at once list it once, and a wallet that was made meanwhile does not get it', (await look(swap(), gave, ledgers, 191, undefined, 0, w => w.items.unshift({ ...got }))).w.items.length === 2 && (await look(swap(), gave, ledgers, 191, undefined, 0, w => { w.items = []; })).w.items.length === 0);
  const { unit } = await look({ ...rich(), made: true }, '', ledgers);
  check('an asset is called by its code, and any other token coins', same(unit(USD), { name: 'USD' }) && same(unit(C), { name: 'coins' }));
}

// ---- taking a token off the list ----------------------------------------------------------------------------------------

{
  const press = async (does, token, off) => { let w = rich(); const ui = {}, did = [], $ = id => ui[id] ??= { firstElementChild: { focus() {} } }; w.tokens.push({ id: USDC, at: US });
    const add = new Function('$', 'change', 'document', 'make', 'mint', 'swap', 'USDC', `${between(APP, 'const add = (', '\nconst held')}\n${between(APP, "$('token-list').onclick", "\n$('about-swap')")}\nreturn add;`)($, f => f(w), {}, f => f, () => did.push('mint'), () => did.push('swap'), USDC);
    $('token-list').onclick({ target: { dataset: { does, token }, ariaDisabled: off } }); const after = structuredClone(w); add({ id: 'own', at: 'its own' }, {});
    return { ids: after.tokens.map(t => t.id), away: !!after.away, did, back: !w.away && w.tokens.some(t => t.id === 'own') }; };
  const own = await press('remove', 'own'), usdc = await press('remove', USDC);
  check('any token can be taken off the list, and the wallet knows that it still has its own one, until that is shown again', same([own.ids, own.away, own.back, usdc.ids, usdc.away], [[USD, USDC], true, true, [USD, 'own'], false]), JSON.stringify([own, usdc]));
  const [mint, swap, busy, link] = await Promise.all([press('mint', 'own'), press('swap', USDC), press('remove', USDC, 'true'), press()]);
  check('its other links make more or swap, and do nothing while that is under way', same([mint.did, swap.did, busy.did, link.did], [['mint'], ['swap'], [], []]) && [mint, swap, busy, link].every(x => x.ids.length === 3), JSON.stringify([mint, swap, busy, link]));
}

// ---- the key is only removed by whoever it belongs to -------------------------------------------------------------------

{
  // kept: what the browser has, draws: whether the page can show it, code and said: what `pq address` answers when the page is opened
  const start = async (kept, draws, code, said) => { const ui = {}, all = {}; let gone = false, w = structuredClone(kept);
    const stub = { localStorage: { length: kept ? 1 : 0 }, load: () => structuredClone(w), change: f => { if (w) f(w); }, fresh: () => { gone = true; }, draw: () => { if (!draws) throw new Error('no'); }, document: { documentElement: {} }, keyFile: () => ({}), pq: async () => ({ code, said }),
      $: id => ui[id] ??= { contains: x => all[id] === x, append: x => { all[id] = x; } } };
    await new Function(...Object.keys(stub), `let doubt = null;\nconst stop = (...why) => { doubt = why; show(); };\n${between(APP, 'function show()', '\nfunction draw()')}\nreturn (async () => { show();\n${between(APP, 'const kept = load()', '\n// A payment that no tab')} })();`)(...Object.values(stub));
    return { gone, asks: ui.doubt?.hidden === false && all.doubt === ui['this-key'], w }; };
  const say = (own, addr) => `account ${G}\nkey     X${'A'.repeat(55)}\ntoken   ${own}\nwallet  ${addr}\n`;
  const mk = () => ({ secret: 'S', address: C, own: OTHER, away: true, read: { ledger: 10, amount: '5' },
    tokens: [{ id: 'own', at: OTHER, read: { ledger: 10, amount: '9' } }, { id: USD, at: US, read: { ledger: 10, amount: '7' } }],
    items: [{ id: 1, kind: 'mint', token: 'own', amount: '100', ledger: 11, state: 'confirmed' }, { id: 2, kind: 'token', state: 'confirmed' }, { id: 3, kind: 'sent', to: G, amount: '-1', ledger: 11, state: 'confirmed' }] });
  const [same1, badDraw, fail1, fail2, ownOnly, addrDiff] = await Promise.all([
    start(mk(), true, 0, say(OTHER, C)), start(mk(), false, 0, say(OTHER, C)), start(mk(), true, 1, 'error'), start(mk(), true, -1, ''),
    start(mk(), true, 0, say(US, C)), start(mk(), true, 0, say(OTHER, US)),
  ]);
  check('the page never deletes a key by itself: only own differing updates own and clears old token items, address differing stops and leaves Copy/Remove',
    [same1, badDraw, fail1, fail2, ownOnly, addrDiff].every(r => !r.gone)
    && !same1.asks && badDraw.asks && !fail1.asks && !fail2.asks && !ownOnly.asks && addrDiff.asks
    && ownOnly.w.own === US && !ownOnly.w.away && same(ownOnly.w.tokens.map(t => t.id), [USD]) && same(ownOnly.w.items.map(x => x.id), [3])
    && page.balance(ownOnly.w, { id: 'own', read: { ledger: 0, amount: '0' } }) === 0n,
    JSON.stringify([same1.gone, ownOnly, addrDiff.gone, addrDiff.asks]));
  // Backup copy wording: alone does not hide $('others') nor claim only one key exists
  const ui = {}, $ = id => ui[id] ??= { replaceChildren() {} };
  const body = between(APP, "  const added = w.items.find(x => x.kind === 'key')", "\n  $('own').hidden");
  new Function('$', 'w', 'backup', 'adding', 'chip', body)($, { items: [{ kind: 'made' }] }, null, false, () => {});
  check('a browser that made a wallet does not hide the backup warning or claim only one key exists',
    !ui.others?.hidden && !/only one key/i.test(ui['backup-about'].textContent), JSON.stringify([ui.others?.hidden, ui['backup-about'].textContent]));
  // brief() shows 8 + 8, and _headers sets Cross-Origin-Opener-Policy: same-origin under /*
  const btn = { replaceChildren(...parts) { this.parts = parts; } };
  new Function('document', `${between(APP, 'const brief =', '\n// An address')}\nreturn brief;`)({ createElement: () => ({}) })(btn, G);
  const topHeaders = read('wallet/public/_headers').split(/\n(?=\/)/)[0];
  check('chips show 8 + 8 and _headers keeps openers and plain http away',
    btn.parts[0] === G.slice(0, 8) && btn.parts[2] === G.slice(-8) && /^\s+Cross-Origin-Opener-Policy:\s*same-origin$/m.test(topHeaders) && /^\s+Strict-Transport-Security:\s*max-age=31536000$/m.test(topHeaders), JSON.stringify([btn.parts, topHeaders]));
}
{
  const w = { items: [{ kind: 'sent', to: THEM, amount: '-5', state: 'lost', until: 111 }], read: { ledger: 100, amount: '100' }, tokens: [] }, proven = structuredClone(w);
  page.settle(w, { ledger: 255, at: 1, changed: null, amount: null }); page.read(proven, 120);
  check('if only the archive says that a payment did not go through, that is marked, and if the ledgers do, it is not', w.items[0].state === 'failed' && w.items[0].told === true && proven.items[0].state === 'failed' && !proven.items[0].told, JSON.stringify([w.items, proven.items]));
}

// ---- what the program says, and what people type -----------------------------------------------------------------------

check('also if the program says why it tries again', same(page.outcome(sent('a', 7) + 'another transaction of this account used that sequence number, so it did nothing. Trying again\n' + sent('b', 15)), { hash: h('b'), until: 15 }));
check('an outcome is that of the last transaction', same(page.outcome(sent('a', 7) + said('a', 5) + 'something it needs was archived, so it did nothing, fee 5 stroops. Trying again, and bringing it back\n' + sent('b', 15)), { hash: h('b'), until: 15 })
  && same(page.outcome(sent('a', 7) + said('a', 5)), { hash: h('a'), until: 7, ledger: 5, header: h('f') }) && same(page.outcome(''), {}));
check('and only what was proven counts', page.proven(sent('a', 7) + said('a', 5)) === null && page.proven('succeeded, fee 5 stroops\n') === 'confirmed' && page.proven('x\nfailed, fee 5 stroops\n') === 'failed'
  && page.proven('it needed more than it had asked for, so it did nothing, fee 5 stroops. Trying again with twice as much\n') === null);
{ // cut short. The program does not show a number, so for an address with one only the same transaction will do
  const found = (to, hash) => { const w = { items: [{ kind: 'sent', to, amount: '-5', state: 'sending', until: 111, hash: h('b') }], read: { ledger: 100, amount: '100' }, tokens: [] }; page.cut(w.items[0]);
    page.take(w, `sent 5 stroops to ${G} in transaction ${hash}\nthat is all of ledger 105\n`, 105); page.read(w, 120); return w.items.map(x => `${x.state} ${x.to}`).sort(); };
  check('a payment that was cut short is found again, but no other is taken for it', same([found(G, h('a')), found(THEM, h('a')), found(M, h('b')), found(M, h('a'))],
    [[`confirmed ${G}`], [`confirmed ${G}`, `failed ${THEM}`], [`confirmed ${M}`], [`confirmed ${G}`, `unknown ${M}`]]), JSON.stringify([found(M, h('b')), found(M, h('a'))]));
}
let typos = 0, tried = 0;
for (const a of [G, C, M, WMAX]) for (let i = 0; i < a.length; i++) for (const c of 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567') if (a[i] !== c) { tried++; typos += page.kindOf(a.slice(0, i) + c + a.slice(i + 1)) !== null; }
check(`addresses: all kinds are known, and every wrong letter is noticed`, page.kindOf(G) === 'G' && page.kindOf(C) === 'C' && page.kindOf(M) === 'M' && page.kindOf(WMAX) === 'W' && page.kindOf(M.slice(0, 56)) === null && page.kindOf('') === null && page.kindOf(G.slice(1)) === null && !typos, `${typos} of ${tried}`);
check('amounts: what is typed is what is sent', [['1', 10000000n], ['0.5', 5000000n], ['.5', 5000000n], ['5.', 50000000n], ['2,50', 25000000n], ['0.0000001', 1n], ['123456789012', 1234567890120000000n], [' 7 ', 70000000n],
  ['', null], ['.', null], ['1,000', null], ['1.00000001', null], ['1e5', null], ['-1', null], ['1 000', null], ['0x10', null], ['1234567890123', null]].every(([s, n]) => page.unitsOf(s) === n));
let back = true;
for (let i = 0; i < 20000; i++) { const n = BigInt(below(1e6)) * BigInt(below(1e6)) * BigInt(10 ** below(7)); back &&= page.unitsOf(page.plain(n)) === n && page.number(n).replaceAll(',', '') === page.plain(n); }
back &&= page.number(-5000000n) === '0'; // it sent what came in a moment ago, and has not seen that yet
check('and what is shown can be typed again: 20,000 amounts', back && page.sum(123450000000n, { name: 'coins' }) === '12,345 coins' && page.sum(10000000n, { name: 'coins' }) === '1 coin' && page.sum(1000000000n, { name: 'coins' }) === '100 coins' && page.sum(15000000n, { name: 'USDC' }) === '1.5 USDC');

// ---- worker.js, with an archive that is made up ------------------------------------------------------------------------

crypto.DigestStream = class extends WritableStream { constructor() { const h = createHash('sha256'); let done; super({ write(b) { h.update(b); }, close() { done(h.digest()); } }); this.digest = new Promise(r => { done = r; }); } };
const WORKER = read('wallet/worker.js').replace(/import .* 'cloudflare:sockets';/, '');
const { default: worker, balanceKey, instanceKey } = await import('data:text/javascript,' + encodeURIComponent(WORKER + 'export { balanceKey, instanceKey };'));
const u32 = n => { const b = Buffer.alloc(4); b.writeUInt32BE(n); return b; }, words = (...n) => Buffer.concat(n.map(u32));
const XLM = 'CDLZFC3SYJYDZT7K67VZ75HPJVIEUVNIXF47ZG2FB2RMQQVU2HHGCYSC', T = OTHER, MONEY = Buffer.from(balanceKey(XLM, C)), COINS = Buffer.from(balanceKey(T, C)), ITSELF = Buffer.from(instanceKey(T));
const row = body => Buffer.concat([u32((0x80000000 | body.length) >>> 0), body]);
const value = (key, ledger, n) => row(Buffer.concat([words(0, ledger, 6, 0), key, words(17, 1, 3, 15, 6), Buffer.from('amount\0\0'), words(10, 0, 0, 0), u32(n), Buffer.alloc(40), words(0)]));
const gone = key => row(Buffer.concat([words(1, 6, 0), key])), about = row(words(0xffffffff, 30, 0));
const other = ledger => value(Buffer.concat([MONEY.subarray(0, -5), Buffer.of(MONEY.at(-5) ^ 1 + below(255)), MONEY.subarray(-4)]), ledger, 77);
// levels: what is in each of the 22 pairs of files, from the newest, as [live, archived] lists of rows
async function answer(address, since, levels, { broken, limit = 1000, damaged, token = XLM, cache, path = `balance/${token}/${address}/${since}`, ip = '' } = {}) {
  const files = {}, none = '0'.repeat(64), list = [];
  const add = rows => { if (!rows?.length) return none; const b = Buffer.concat([about, ...rows]), name = createHash('sha256').update(b).digest('hex'); files[name] = gzipSync(damaged ? Buffer.concat([b, words(0)]) : b); return name; };
  for (let i = 0; i < 22; i++) list.push((levels[i] ?? []).map(add));
  const pairs = side => Array.from({ length: 11 }, (_, i) => ({ curr: list[2 * i][side] ?? none, snap: list[2 * i + 1][side] ?? none }));
  let read = 0, asked = 0;
  const limited = [];
  globalThis.caches = { default: { match: async k => cache?.get(k)?.clone(), put: async (k, r) => { cache?.set(k, r); } } };
  globalThis.fetch = async url => {
    if (broken?.(url)) return new Response('<html>busy</html>', { status: 503 });
    if (url.endsWith('stellar-history.json')) return Response.json({ currentLedger: 6500031, currentBuckets: pairs(0), hotArchiveBuckets: pairs(1) }, { headers: { 'Last-Modified': 'Thu, 24 Dec 2026 12:00:00 GMT' } });
    read++; return new Response(files[url.match(/bucket-(\w+)/)[1]]);
  };
  const ok = which => ({ limit: async ({ key }) => { limited.push([which, key]); return { success: ++asked <= limit }; } });
  const r = await worker.fetch(new Request(`https://x.test/${path}`, { headers: ip ? { 'CF-Connecting-IP': ip } : {} }), { LIMIT: ok('LIMIT'), LARGE: ok('LARGE'), ALL: ok('ALL') }, { waitUntil: p => p });
  return { status: r.status, read, limited, ...r.ok && await r.json() };
}
const L = 6500000, refuses = f => f.then(() => false, () => true);
check('the Worker: the newest value counts, not an older one', (await answer(C, 0, { 1: [[other(L), value(MONEY, L, 5)]], 12: [[value(MONEY, L - 90000, 9)]] })).amount === '5');
check('one that was archived is found, and one that came back counts again', (await answer(C, 0, { 14: [[other(L - 9)], [value(MONEY, L - 99, 7)]] })).amount === '7'
  && (await answer(C, 0, { 2: [[value(MONEY, L, 8)], [gone(MONEY)]], 14: [[other(L - 9)], [value(MONEY, L - 99, 7)]] })).amount === '8');
check('one that only moved to the other list has not changed to nothing', (await answer(C, 0, { 3: [[gone(MONEY)], [value(MONEY, L - 5, 6)]], 15: [[value(MONEY, L - 99, 6)]] })).amount === '6');
check('without one, it says that nothing changed', (await answer(C, 0, { 1: [[other(L)]], 21: [[other(L - 70000)]] })).amount === null);
const early = await answer(C, L - 50, { 1: [[other(L)]], 11: [[other(L - 60)]], 12: [[value(MONEY, L - 90000, 9)]] });
check('it stops where all that follows is older than what the page knows', early.amount === null && early.read === 2, JSON.stringify(early));
check('it reads nothing if the page is newer than the archive', (await answer(C, 6500031, { 1: [[value(MONEY, L, 5)]] })).read === 0);
check('if the archive cannot be read, or a file is damaged, it says no amount', await refuses(answer(C, 0, { 1: [[value(MONEY, L, 5)]] }, { broken: () => true })) && await refuses(answer(C, 0, { 1: [[value(MONEY, L, 5)]] }, { broken: u => u.includes('bucket') }))
  && await refuses(answer(C, 0, { 1: [[value(MONEY, L, 5)]] }, { damaged: true })));
check('too many questions are turned away, also in the middle', (await answer(C, 0, {}, { limit: 0 })).status === 429 && (await answer(C, 0, { 12: [[value(MONEY, L - 90000, 9)]] }, { limit: 2 })).status === 429);
check('and so is what is no address or no ledger', (await Promise.all([[G, 0], [C, 'x'], [C + 'A', 0], [C, 0, { token: G }], [C, 0, { path: 'token/' + G }], [C, 0, { path: 'token' }], [C, 0, { path: `balance/${XLM}/${C}` }], [C, 0, { path: `balance/${XLM}/${C}/0/x` }], [C, 0, { path: `token/${T}/x` }], [C, 0, { path: 'ledgers/x' }], [C, 0, { path: 'constructor' }]].map(a => answer(a[0], a[1], {}, a[2])))).every(r => r.status === 400 || r.status === 404));
const every = Array.from({ length: 22 }, (_, i) => i);
check('it looks in every one of the 22 pairs of files', await every.reduce(async (ok, i) => await ok && (await answer(C, 0, { [i]: [[value(MONEY, L, 100 + i)]] })).amount === String(100 + i) && (await answer(C, 0, { [i]: [null, [value(MONEY, L, 200 + i)]] })).amount === String(200 + i), true));
const cache = new Map(), far = { 13: [[value(MONEY, L - 9000, 9)]] }, spelled = C.slice(0, -1) + (C.at(-1) === 'A' ? 'B' : 'A'); // the last letter only checks the others
const [once, twice, other1, odd] = [await answer(C, 0, far, { cache }), await answer(C, 0, far, { cache }), await answer(T, 0, far, { cache }), await answer(spelled, 0, far, { cache })];
check('what was found in a large file is kept, for that address alone, however it is written', once.amount === '9' && once.read === 1 && twice.amount === '9' && twice.read === 0 && other1.amount === null && other1.read === 1 && odd.amount === '9' && odd.read === 0 && cache.size === 2, JSON.stringify([once, twice, other1, odd, cache.size]));
const coins = (ledger, n) => row(Buffer.concat([words(0, ledger, 6, 0), COINS, words(10), Buffer.from(n.toString(16).padStart(32, '0'), 'hex'), words(0)]));
const of = await answer(C, 0, { 1: [[value(MONEY, L, 5), coins(L - 3, 2n ** 70n + 5n)]] }, { token: T });
check('another token: its own balance, however large, and since when it is that', of.amount === String(2n ** 70n + 5n) && of.changed === L - 3 && (await answer(C, 0, { 1: [[value(MONEY, L, 5)]] }, { token: T })).amount === null);
const instance = code => row(Buffer.concat([words(0, L, 6, 0), ITSELF, words(19, 0), Buffer.from(code, 'hex'), words(0, 0)])), CODE = WORKER.match(/TOKEN_CODE = '(\w{64})'/)[1];
const is = async rows => (await answer(C, 0, { 1: [rows] }, { path: `token/${T}` })).ours;
check('a token is ours if it has our code, and nothing else is', await is([instance(CODE)]) === true && await is([instance('00'.repeat(32))]) === false && await is([]) === false && await is([value(MONEY, L, 5)]) === false
  && await is([row(Buffer.concat([words(0, L, 6, 0), ITSELF, words(19, 1, 0, 0)]))]) === false);
check('and that is the code of coins/coins.wasm, and of the program', createHash('sha256').update(readFileSync('coins/coins.wasm')).digest('hex') === CODE && Buffer.from(read('pq/pq.c').match(/TOKEN\[32\] = \{.*?\n(.*?)\}/s)[1].split(',').map(Number)).toString('hex') === CODE);
// /keys/ADDRESS: the keys in a wallet's instance, bounded and not using old 48-byte cache entries
const WCODE = createHash('sha256').update(readFileSync('wallet/public/contracts/209.wasm')).digest('hex');
const WINSTANCE = (ks, { code = WCODE, count = ks.length, val = words(13, 0), head = words(1, 1, 1, 17, 1) } = {}) =>
  row(Buffer.concat([words(0, L, 6, 0), ITSELF, words(19, 0), Buffer.from(code, 'hex'), head, u32(count), ...ks.map(k => Buffer.concat([words(13, 32), Buffer.from(k, 'hex'), val])), words(0)]));
const k1 = '11'.repeat(32), k2 = '22'.repeat(32), many = Array.from({ length: 20 }, (_, i) => i.toString(16).padStart(2, '0').repeat(32)), tooMany = Array.from({ length: 200 }, (_, i) => i.toString(16).padStart(4, '0').repeat(16));
const askKeys = (rows, more = {}) => answer(C, 0, { 1: [rows] }, { path: `keys/${T}/0`, ...more });
check('/keys returns the wallet keys for valid instances, null otherwise, throws if longer than kept, and checks address and limits',
  same((await askKeys([WINSTANCE([k1, k2])])).keys, [k1, k2]) && (await askKeys([WINSTANCE([k1, k2])])).changed === L && same((await askKeys([WINSTANCE(many)])).keys, many)
  && (await askKeys([])).keys === null && (await askKeys([WINSTANCE([k1], { code: CODE })])).keys === null
  && (await askKeys([WINSTANCE([k1], { val: words(13, 1, 0) })])).keys === null && (await askKeys([WINSTANCE([k1], { count: 2 })])).keys === null
  && await refuses(askKeys([WINSTANCE(tooMany)]))
  && (await answer(C, 0, {}, { path: `keys/${G}/0` })).status === 400 && (await answer(C, 0, {}, { path: 'keys' })).status === 404
  && (await answer(C, 0, {}, { path: `keys/${T}/0`, limit: 0 })).status === 429
  && WORKER.match(/WALLET_CODE = '(\w{64})'/)?.[1] === WCODE && createHash('sha256').update(Buffer.from(read('pq/pq.c').match(/PQ\[209\] = \{([^}]+)\}/s)[1].split(',').filter(s => s.trim()).map(Number))).digest('hex') === WCODE);
{ // old /found/<pair>/<key> cache entries were cut at 48 bytes and must not be reused
  const stale = new Map(), body = Buffer.concat([about, WINSTANCE([k1])]), bhash = createHash('sha256').update(body).digest('hex');
  const oldKey = `https://x.test/found/${bhash},${'0'.repeat(64)}/${ITSELF.toString('hex')}`;
  stale.set(oldKey, Response.json({ oldest: L, changed: L, value: '00'.repeat(48) }));
  const freshKeys = await answer(C, 0, { 13: [[WINSTANCE([k1])]] }, { path: `keys/${T}/0`, cache: stale });
  check('old 48-byte cache entries are not used for /keys', same(freshKeys.keys, [k1]) && freshKeys.read === 1, JSON.stringify([freshKeys, [...stale.keys()]]));
}
{ // IPv6 /64 limiter on both LIMIT and LARGE, and full IPv4
  const keyOf = async ip => (await answer(C, 0, { 12: [[value(MONEY, L - 90000, 9)]] }, { ip })).limited;
  const same64 = await Promise.all(['2001:db8:0:1::1', '2001:db8:0:1:abcd::2', '2001:db8:0:1:2:3:4:5', '2001:db8::1:0:0:0:3'].map(keyOf));
  const [other64, lead, z1, z2, v4a, v4b] = await Promise.all(['2001:db8:0:2::1', '2001::1:2:3:4:5', '::1', '::2', '192.0.2.1', '192.0.2.2'].map(keyOf));
  const both = l => l.some(([w]) => w === 'LIMIT') && l.some(([w]) => w === 'LARGE') && new Set(l.filter(([w]) => w !== 'ALL').map(([, k]) => k)).size === 1 ? l[0][1] : null;
  check('both limiters use the /64 of IPv6, and the whole IPv4 address',
    same64.every(l => both(l) === '2001:db8:0:1') && both(other64) === '2001:db8:0:2' && both(lead) === '2001:0:0:1'
    && both(z1) === both(z2) && both(z1) !== both(lead) && both(v4a) === '192.0.2.1' && both(v4b) === '192.0.2.2',
    JSON.stringify([same64.map(both), both(other64), both(lead), both(z1), both(v4a)]));
}
{ // one limit for all visitors together, asked only after the visitor's own
  const all = async ip => (await answer(C, 0, { 12: [[value(MONEY, L - 90000, 9)]] }, { ip })).limited, [a, b] = await Promise.all(['192.0.2.1', '192.0.2.2'].map(all));
  check('all visitors together have a limit for large reads, and one who is over their own does not use it up', [a, b].every(l => l.some(([w]) => w === 'ALL') && l.every(([w], i) => w !== 'ALL' || l[i - 1][0] === 'LARGE')) && new Set([...a, ...b].filter(([w]) => w === 'ALL').map(([, k]) => k)).size === 1
    && !(await answer(C, 0, {}, { limit: 1 })).limited.some(([w]) => w === 'ALL') && /"name": "ALL"/.test(read('wallet/wrangler.jsonc')));
  const later = await answer(C, 0, { 1: [[WINSTANCE([k1])]], 12: [[other(L - 90000)]] }, { path: `keys/${T}/6500031` });
  check('the keys are only looked for if they can have changed', later.keys === null && later.read === 0 && later.ledger === 6500031, JSON.stringify(later));
}
{ // how many keys count: asked for from the wallet's first ledger on, or since the last answer, and shown
  const ask1 = async (w, answer, last) => { const asked = []; w = { address: C, items: [], ...w }; await new Function('load', 'ask', 'change', 'LEDGER_MS', `${between(APP, 'async function count(', '\nconst mint')}\nreturn count;`)(() => w, async p => { asked.push(p.split('/').at(-1)); return answer; }, f => f(w), 5000)(last); return [asked.join(), w.keys ?? null]; };
  const items = [{ kind: 'made', ledger: 150 }], two = { ledger: 200, at: 1e6, changed: 190, keys: ['a', 'b'] }, none = { ledger: 200, at: 1e6, changed: null, keys: null }, keys = { ledger: 100, at: 4, count: 2 }, now = { ledger: 200, count: 2, at: 950000 };
  check('it asks how many keys count and since when, not again before there is something newer, notices one that was replaced, and keeps what it knows if nothing changed', JSON.stringify(await Promise.all([ask1({}, two, 201), ask1({ items }, two, 220), ask1({ items }, two, 210), ask1({ keys }, none, 201), ask1({ keys }, two, 201), ask1({ keys }, two, 164)]).then(l => l.map(([p, k]) => [p, k && [k.ledger, k.count, k.at]])))
    === JSON.stringify([['0', now], ['149', now], ['', null], ['100', { ...keys, ledger: 200 }], ['100', now], ['', keys]].map(([p, k]) => [p, k && [k.ledger, k.count, k.at]])));
  const says = keys => { const ui = {}; new Function('$', 'w', 'time', between(APP, '  const keys = w.keys?.count;', "\n  $('own').hidden"))(id => ui[id] ??= {}, { keys }, () => 'noon'); return ui.count; };
  check('and says it', says().hidden && says({ ledger: 1 }).hidden && !says({ count: 1 }).hidden && /^1 key opens this wallet. That last changed around noon/.test(says({ count: 1 }).textContent) && !/wasn’t you/.test(says({ count: 1 }).textContent) && /^3 keys open this wallet. They last changed around noon.*wasn’t you/.test(says({ count: 3 }).textContent));
}
// The list of ledgers. A page that was told of none would think that the network is a new one, and forget its wallet
let files = 0;
const list = async (file, times = 1) => { globalThis.fetch = async (url, how) => ++files && url.includes('list-type') ? new Response('<Key>x/FF--6500000.xdr.zst</Key><Key>x/FE--6500001.xdr.zst</Key>') : file(url, how); const { default: worker } = await import('data:text/javascript,' + encodeURIComponent(WORKER + `// ${Math.random()}`)); const once = async () => (await worker.fetch(new Request('https://x.test/ledgers'), {}, { waitUntil: p => p })).json(); while (--times) await once().catch(() => {}); return once(); };
const file = () => new Response(zstdCompressSync(Buffer.concat([MONEY.subarray(0, -4), words(1)]))), none = () => new Response('busy', { status: 503 });
check('a list of ledgers, also if one cannot be read', Object.keys(await list(url => url.includes('FE') ? none() : file())).join() === '6500000' && (await list(file))[6500001][0] === C.slice(0, 8));
check('but if none can be read there is no answer, and the page takes no answer for one', await refuses(list(none)) && await refuses(new Function('ask', `${between(APP, 'const newest', '\nconst touches')}\nreturn newest;`)(async () => ({}))()));
{
  const real = AbortSignal.timeout; let never = 0; AbortSignal.timeout = ms => real.call(AbortSignal, ms / 100);
  const some = await Promise.race([list((url, { signal } = {}) => url.includes('FE') ? new Promise((_, no) => { never++; signal?.addEventListener('abort', () => no(signal.reason)); }) : file()), new Promise(done => setTimeout(done, 1000))]);
  check('nor does one that never comes hold up the others', never === 1 && Object.keys(some ?? {}).join() === '6500000'); AbortSignal.timeout = real;
}
files = 0;
check('and it does not ask again at once', await refuses(list(none, 5)) && files === 3, String(files));
{ // many visitors at the same moment
  let lists = 0, now = Date.now();
  const clock = Date.now; Date.now = () => now;
  const { default: worker } = await import('data:text/javascript,' + encodeURIComponent(WORKER + '// many')), ask = async () => (await worker.fetch(new Request('https://x.test/ledgers'), {}, { waitUntil: p => p })).json();
  globalThis.fetch = async url => url.includes('list-type') ? (lists++, new Response(`<Key>x/FF--${6500000 + lists}.xdr.zst</Key>`)) : file();
  await ask(); now += 1001;
  const all = await Promise.all(Array.from({ length: 50 }, ask)), newest = all.filter(l => l[6500002]).length; Date.now = clock;
  check('while one visitor gets the newest list, the others get the last one', lists === 2 && newest === 1 && all.every(l => l[6500001] || l[6500002]), `${lists} ${newest}`);
}
{ // passing on to a validator
  const Real = Response; globalThis.Response = class { constructor(body, { status, webSocket } = {}) { Object.assign(this, { status, webSocket }); } };
  const passed = [], back = []; let here, closed, read, to;
  globalThis.WebSocketPair = class { constructor() { closed = 0; const on = {}; here = { on, accept() {}, addEventListener: (type, f) => { on[type] = f; }, send: b => back.push(b), close: () => { closed++; } }; return { 0: 'page', 1: here }; } };
  globalThis.connect = at => { to = at; return { writable: { getWriter: () => ({ write: async b => { passed.push(b); } }) }, readable: { pipeTo: s => { read = s.getWriter(); return new Promise(() => {}); } }, close: async () => {} }; };
  const open = (host = 'core-testnet1.stellar.org', origin = 'https://x.test', upgrade = 'websocket') => worker.fetch({ url: `https://x.test/peer/${host}`, headers: { get: k => ({ Origin: origin, Upgrade: upgrade })[k] } }, { LIMIT: { limit: async () => ({ success: true }) } }, {});
  const say = data => here.on.message({ data }), large = new ArrayBuffer(2 ** 20);
  const r = await open(); say(Uint8Array.of(1, 2, 3).buffer); await read.write(Uint8Array.of(4));
  check('it passes bytes on to a validator and back', r.status === 101 && r.webSocket === 'page' && to.hostname === 'core-testnet1.stellar.org' && to.port === 11625 && passed.length === 1 && String(passed[0]) === '1,2,3' && String(back[0]) === '4' && !closed);
  check('only for this page, and only to those three', (await open(undefined, 'https://y.test')).status === 403 && (await open('example.com')).status === 403 && (await open(undefined, undefined, 'x')).status === 426);
  await open(); passed.length = 0; for (let i = 0; i < 4; i++) say(large); const enough = passed.length === 4 && !closed; say(new ArrayBuffer(1));
  check('not without end', enough && closed === 1 && passed.length === 4, `${passed.length} ${closed}`);
  await open(); passed.length = 0; say('5'); // Uint8Array takes that for a length
  check('and no text, which would be as much memory as it names', closed === 1 && !passed.length, `${closed} ${passed[0]?.length}`);
  globalThis.Response = Real;
}
{ // the program itself, as the page runs it, and a backup key: what is shown to be saved has to be what the wallet is told to obey
  const { run } = await import('../wallet/public/run.js'), module = await WebAssembly.compile(readFileSync('wallet/public/pq.wasm')), text = b => new TextDecoder().decode(b);
  const pq = async (args, disk = {}) => { let said = ''; const code = await run(module, args, disk, s => { said += s; }, () => { throw new Error('nobody is to be asked'); }); return { code, said, disk }; };
  const [a, b] = [await pq(['keygen', 'key']), await pq(['keygen', 'key'])], native = file => { writeFileSync('build/page-key', file, { mode: 0o600 }); return execFileSync('build/pq', ['address', 'build/page-key'], { encoding: 'utf8' }); };
  check('pq.wasm makes a new key each time, and says the same about it as build/pq', !a.code && !b.code && text(a.disk.key) !== text(b.disk.key) && (await pq(['address', 'key'], a.disk)).said === a.said && native(a.disk.key) === a.said && native(b.disk.key) === b.said, a.said);
  const parts = {}, sent = [], address = a.said.match(/\bC\w{55}/)[0]; let shown = null;
  new Function('$', 'pq', 'load', 'send', 'navigator', 'saw', `const NAME = '', unreachable = 'x', show = () => { if (backup) saw(backup.text); }, copies = () => {};\n${between(APP, 'let backup = null', '\n// ---- other tokens')}`)(id => parts[id] ??= { focus() {} }, pq,
    () => ({ address }), async (item, words) => { sent.push(words); return { ok: true }; }, { locks: { request: (name, f) => f() } }, text => { shown = text; });
  await parts['make-key'].onclick(); await parts['add-key'].onclick();
  const saved = (await pq(['address', 'key'], { key: new TextEncoder().encode(shown) })).said;
  check('a backup key: the one that is shown is the one that is added, and it opens this wallet', same(sent, [['allow', 'key', saved.match(/\bX\w{55}/)?.[0]]]) && saved.match(/\bC\w{55}/)[0] === address && saved.match(/\bG\w{55}/)[0] !== a.said.match(/\bG\w{55}/)[0], JSON.stringify(sent));
}
{ // the page says that a browser may delete the key, unless the browser has promised not to
  const line = APP.match(/^navigator\.storage.*$/m)[0], says = async storage => { const note = { hidden: false }; new Function('navigator', '$', line)({ storage }, () => note); await new Promise(done => setTimeout(done)); return !note.hidden; };
  check('the page says that the browser may delete the key, unless the browser has promised to keep it', same(await Promise.all([says({ persist: async () => true }), says({ persist: async () => false }), says({ persist: async () => { throw new Error('no'); } }), says()]), [false, true, true, true]) && /<span id="fleeting">/.test(read('wallet/public/index.html')));
}
console.log(failed ? 'FAILED' : 'all passed');
process.exit(failed ? 1 : 0);

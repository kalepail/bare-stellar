// What the wallet's page believes: wallet/public/app.js keeps a balance and a list out of what it was told, in whatever order that comes, and
// however often the page is closed in between. And what worker.js answers when the archive has the balance, does not have it, or fails.
//   node tests/page.mjs     A few seconds. Asks nobody anything: the ledgers and the archive are made up here. tests/ledgers.py reads the real ones.
import { readFileSync } from 'node:fs';
import { createHash, randomBytes } from 'node:crypto';
import { gzipSync, zstdCompressSync } from 'node:zlib';
import { execFileSync } from 'node:child_process';

process.chdir(new URL('..', import.meta.url).pathname);
const read = file => readFileSync(file, 'utf8'), between = (s, a, b) => { const i = s.indexOf(a), j = s.indexOf(b, i); if (i < 0 || j < 0) throw new Error(`the page has no "${i < 0 ? a : b}" any more`); return s.slice(i, j); };
let failed = 0, seed = Number(process.env.SEED ?? 1);
const check = (what, good, more = '') => { console.log(good ? 'ok    ' + what : `FAIL  ${what} ${more}`); failed += !good; };
const below = n => { seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff; return (seed >> 8) % n; };

// ---- the page's own functions, cut out of it -------------------------------------------------------------------------

const APP = read('wallet/public/app.js');
const pageOf = app => new Function(`${between(app, 'const LEDGER_MS', '\n// What can be sent')}\n${between(app, 'const XLM =', '\n// ---- the program')}\n${between(app, 'const last = (said', '\n// What became')}\n${between(app, '// What became', '\n// ---- what is kept')}
${between(app, 'const total =', '\n// ---- making a wallet')}\n${between(app, 'const cut =', '\n// Runs a command')}\nreturn { outcome, proven, balance, tokenOf, looked, take, read, settle, kindOf, unitsOf, plain, number, sum, cut };`)();
const page = pageOf(APP);

// ---- one wallet's life -----------------------------------------------------------------------------------------------

// Ledgers go by. Money comes in, this browser pays, somebody else pays with a backup key. The page is open, closed, cut short in the middle of
// a payment, or finds that too much has happened and asks the archive. Whenever it is up to date, it has to show what the wallet really has.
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
  const look = why => {
    const own = truth.filter(x => x.at > w.read.ledger && w.items.some(i => i.hash === x.hash && i.kind === 'sent' && i.state === 'confirmed')); // it knows of these already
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
      if (below(3)) Object.assign(item, { ledger, state: goes ? 'confirmed' : 'failed' });
      else page.cut(item);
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
      if (now > w.read.ledger) {
        page.settle(w, { ledger: now, at: id, amount: moved ? String(had(now)) : null, changed: moved ? Math.max(...truth.filter(x => x.at <= now).map(x => x.at)) : null });
        look(`the archive's answer at ledger ${now}`);
      }
    }
    if (last - w.read.ledger <= 100 && last > w.read.ledger) {
      const from = w.read.ledger + 1, to = from + below(last - from + 1);
      page.take(w, proof(from, to), last); if (below(3) === 0) page.take(w, proof(from, to), last); // the same twice does nothing
      page.read(w, to);
      look(`all transfers up to ledger ${to}`);
    }
    if (w.items.some(x => x.state === 'lost' && x.until <= w.read.ledger)) wrong.push(`a payment that was cut short is still open after its last ledger`);
  }
  for (const x of w.items) {                                       // what is called failed did not happen, and what is called confirmed did
    const real = [...truth, ...coins].some(t => t.hash === x.hash);
    if (x.hash && x.kind === 'sent' && ((x.state === 'failed' && real) || (x.state === 'confirmed' && !x.told && !real))) wrong.push(`a payment is called ${x.state}, and it ${real ? 'happened' : 'did not'}`);
    const mine = x.kind === 'sent' && hashes.get(x.id), alike = [...truth, ...coins].some(t => (x.told || t.amount === BigInt(x.amount)) && t.at <= x.until && t.at > x.until - 8); // that much moved at that time, so nobody could tell
    if (mine && x.state === 'confirmed' && ![...truth, ...coins].some(t => t.hash === mine) && !alike) wrong.push('a payment that did not happen is taken for another one');
  }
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
  ['what was read counts again', '(x.ledger ?? Infinity) > read.ledger', 'true'],
  ['another token counts as XLM', 'w.items.filter(x => !x.token && counts(x)', 'w.items.filter(x => counts(x)'],
  ['XLM counts as another token', 'x.token === id && counts(x)', 'counts(x)'],
  ['a payment of another token is taken for one in XLM', '!x.line && !x.token && x.amount', '!x.line && x.amount'],
  ['what the archive says of a token counts twice', "t.read = { ledger: now.ledger, amount: now.amount ?? t.read.amount };", "t.read = { ledger: t.read.ledger, amount: now.amount ?? t.read.amount };"],
  ['an interrupted payment is called failed, though as much came in', 'now.changed > x.until - WINDOW', 'more()'],
  ['any transfer of that size is taken for one that was interrupted', 'x.state !== \'confirmed\' && fits(x, ledger)', 'x.state !== \'confirmed\' && ledger <= x.until'],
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
// if the page is closed before
function form(kept, says = [], code = 0) {
  const ui = {}, sent = [], $ = id => ui[id] ??= { value: '', options: [], hasAttribute: () => false, setAttribute() {}, removeAttribute() {}, focus() {}, parentNode: { style: { setProperty() {} } }, replaceChildren(...o) { this.options = o; this.value = ''; } };
  const page = new Function('$', 'load', 'save', 'pq', 'Option', 'addEventListener', 'navigator', `let backup, making, working = new Set(); const keyFile = () => ({}), show = () => draw(), change = f => { const w = load(); f(w); save(w); };
    ${between(APP, "const NAME", '\n// What can be sent')}\n${between(APP, 'const XLM =', '\n// ---- the program')}\n${between(APP, 'const last = (said', '\n// ---- what is kept')}
    ${between(APP, 'const total =', '\n// ---- making a wallet')}\n${between(APP, 'const unreachable', '\nasync function ask')}\n${between(APP, 'function wrong(', '\n// ---- a backup')}\n${between(APP, 'const OWN =', '\nlet making')}
    function draw() { const w = load();\n${between(APP, "  const choices = [XLM", "  $('available')")} }\nreturn { draw, became };`)($, () => structuredClone(kept), w => { Object.assign(kept, structuredClone(w)); },
    async (args, disk, hear) => { sent.push(args.join(' ')); says.forEach((_, i) => hear?.(says.slice(0, i + 1).join(''))); return code === null ? new Promise(() => {}) : { code, said: says.join('') }; }, class { constructor(text, value) { Object.assign(this, { text, value }); } }, () => {}, { locks: { request: (_, f) => f() } });
  page.draw();
  return { $, sent, ...page, async pay(token, amount) { $('what').value = token; $('what').onchange(); $('to').value = G; $('amount').value = amount; $('amount').oninput(); }, async submit() { $('send').onsubmit({ preventDefault() {} }); await new Promise(done => setTimeout(done, 5)); return $('said').textContent; } };
}
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const G = 'GAIH3ULLFQ4DGSECF2AR555KZ4KNDGEKN4AFI4SU2M7B43MGK3QJZNSR', C = 'CB72QEI3MTD4MGWTDHYWMEMN55SGTQVX2QGDAVW7PRZRWJFGNAVXGIC7', USD = `USD:${THEM}`;
const h = c => c.repeat(64), sent = (n, until) => `sending ${h(n)}, good until ledger ${until}\n`, said = (n, at) => `included in ledger ${at}\nto check it later: pq result ${at} ${h('f')} ${h(n)}\n`;
const rich = () => ({ address: US, secret: '', items: [], read: { ledger: 100, amount: '1000000000' }, tokens: [{ id: USD, at: C, label: 'USD', name: 'USD', digits: 7, read: { ledger: 100, amount: '200000000' } }, { id: 'own', at: C, label: 'Your token', name: 'coins', digits: 0, read: { ledger: 100, amount: '1000' } }] });
const works = 'succeeded, fee 5 stroops\n', before = `the same was already ${said('a', 5)}`, archived = 'something it needs was archived, so it did nothing, fee 5 stroops. Trying again, and bringing it back\n';
{
  let w = rich(), f = form(w, [sent('a', 7), said('a', 5), works]);
  await f.pay(USD, '2.5'); const button = f.$('go').textContent.replace('\u00a0', ' '), text = await f.submit();
  check('what is chosen and typed is what is sent, and the button says so', button === 'Send 2.5 USD to GAIH…ZNSR' && f.sent[0] === `send key ${USD} ${G} 25000000` && w.items[0].token === USD && w.items[0].amount === '-25000000' && w.items[0].state === 'confirmed' && text.startsWith('Sent 2.5 USD to'), JSON.stringify([button, f.sent, w.items, text]));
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
  w = rich(); f = form(w); await f.pay('own', '5'); f.$('to').value = C; await f.submit();
  check('nor to the token itself', !f.sent.length && f.$('to-error').textContent === 'That is the token itself. What is sent there is lost.');
  const typed = to => { f = form(rich()); f.$('amount').value = '5'; f.$('to').value = to; f.$('to').oninput(); return [f.$('to-error').textContent, f.$('go').textContent.replace('\u00a0', ' ')]; };
  const wrong = G.replace('Q', 'R'), M = `M${'A'.repeat(68)}`, key = 'SACQLR34F634EPEVCDRMFQ7QLW6USJXIBV2VV6JNG3Q5LA66ILUPSXRZ';
  check('a wrong address is noticed when it is pasted, but not while one is typed', /isn’t a complete address/.test(typed(wrong)[0]) && /M… addresses/.test(typed(M)[0]) && /secret key/.test(typed(key)[0]) && !typed(G.slice(0, 55))[0] && !typed(` ${G}\n`)[0]);
  check('and the button names only somebody who can be paid', typed(G)[1] === 'Send 5 XLM to GAIH…ZNSR' && [wrong, M, key, '', G.slice(0, 55)].every(to => typed(to)[1] === 'Send 5 XLM'));
  const note = async (token, to) => { w = rich(); w.tokens[0].id = `USD:${G}`; w.tokens.push({ ...w.tokens[0], id: USD }); f = form(w); await f.pay(token, '5'); f.$('to').value = to; f.$('to').oninput(); return /only gets USD if/.test(f.$('to-note').textContent); };
  check('it is said before sending that an account has to have added an asset, and only then', await note(USD, G) && !await note(USD, C) && !await note(USD, wrong) && !await note('own', G) && !await note('', G) && !await note(`USD:${G}`, G));
  w = rich(); w.tokens[1].read.amount = '-5'; f = form(w); await f.pay('own', '7'); await f.submit();
  check('and nothing is sent from less than nothing', !f.sent.length);
  // The wallet's own token. Making it fails if there is one already, and then there is nothing to say about it. Making more fails if there is none
  const own = (kind, amount) => { const w = rich(); w.items = [{ id: 1, kind, state: 'sent', ...kind === 'mint' && { token: 'own', amount: '1000' } }]; w.tokens[1].read.amount = amount; form(w).became(1, 'failed'); return `${w.items.length} ${w.tokens.length}`; };
  check('a token that was there already stays, and one that never was does not', own('token', '0') === '0 2' && own('mint', '0') === '1 1' && own('mint', '7') === '1 2');
  // What the wallet signs is good without the transaction around it. So if that failed, somebody else can still send it, until it expires
  const state = async (token, says, code, later) => { const w = rich(), f = form(w, says, code); await f.pay(token, '5'); await f.submit(); if (later) f.became(w.items[0].id, later, !!w.items[0].over); return w.items[0].state; };
  const first = [sent('a', 7), said('a', 5)], fails = 'failed, fee 5 stroops\n', theirs = 'somebody else sent what was signed here, in ledger 6. It counts once, but it may be theirs that did\n', late = 'whether it worked is not known yet\n';
  check('a payment is only called failed when nobody else can send it any more', await state(USD, [...first, fails], 1) === 'failed' && await state(USD, [...first, fails], -1) === 'sent' && await state(USD, [...first, late], 3, 'failed') === 'failed');
  check('if somebody else did, or the page was closed before, it says that it does not know', await state(USD, [...first, archived, theirs], 3, 'failed') === 'unknown' && await state(USD, [...first, fails, theirs], 3, 'failed') === 'unknown' && await state('', [...first, fails, theirs], 3, 'failed') === 'lost'
    && await state(USD, [...first, archived], null, 'failed') === 'unknown' && await state('', [...first, fails], null, 'failed') === 'lost');
  check('and what is proven to have worked, worked', await state(USD, [...first, works], 0) === 'confirmed' && await state(USD, [...first, late], 3, 'confirmed') === 'confirmed' && await state(USD, [...first, archived, theirs], 3, 'confirmed') === 'confirmed');
}

// ---- one look at what happened ----------------------------------------------------------------------------------------

// w: the wallet, said: what the program says, ledgers: the newest there are, or null if the site gives no answer. What it asks for, and what is left
async function look(w, said, ledgers) {
  const asked = [], stub = { load: () => structuredClone(w), save: x => { w = x; }, change: f => f(w), fresh: () => { w = null; }, document: {}, working: new Set(), show() {}, $: () => ({}),
    pq: async args => { asked.push(args[0]); return { code: 0, said }; }, ask: async path => { asked.push(path); if (path !== '/ledgers') return { ledger: 191, at: 0, changed: null, amount: null }; if (!ledgers) throw new Error(); return Object.fromEntries(ledgers.map(n => [n, []])); } };
  const { refresh, unit } = new Function(...Object.keys(stub), `let backup, making; const XLM = {}, unreachable = '';\n${between(APP, 'const NAME', '\n// What can be sent')}\n${between(APP, 'const last = (said', '\n// ---- what is kept')}\n${between(APP, 'const total =', '\n// ---- addresses')}
    ${between(APP, '// What came of an item', '// Runs a command')}\n${between(APP, 'const look =', '\nasync function open')}\n${between(APP, 'const OWN =', '\nlet making')}\n${between(APP, 'const add = (', '\nconst mint =')}\n${between(APP, 'const taken =', '\n// ---- what is on')}\nreturn { refresh, unit };`)(...Object.values(stub));
  await refresh();
  return { w, asked, unit };
}
{
  const ledgers = Array.from({ length: 100 }, (_, i) => 101 + i), item = more => ({ ...rich(), made: true, items: [{ id: 1, kind: 'sent', to: G, token: USD, amount: '-5', state: 'sent', until: 107, ledger: 105, hash: h('a'), header: h('f'), ...more }] });
  const states = await Promise.all([{}, { over: true }, { token: undefined }].map(async more => (await look(item(more), 'failed, fee 5 stroops\n', ledgers)).w.items[0].state));
  check('a page that was closed too early looks up what came of a payment, and calls it failed only if nobody can send it any more. One in XLM it looks for in the ledgers', states.join() === 'unknown,failed,lost', states.join());
  check('it forgets its wallet if the network has begun again, and not if there is no answer', (await look({ ...item(), read: { ledger: 5000, amount: '1' } }, '', ledgers)).w === null && (await look({ ...item(), read: { ledger: 5000, amount: '1' } }, '', null)).w !== null && (await look({ ...item(), read: { ledger: 5000, amount: '1' } }, '', [])).w !== null);
  const asks = async n => (await look({ ...rich(), made: true }, '', ledgers.slice(0, n))).asked.filter(x => x.startsWith('/balance')).length;
  check('it asks for tokens only when there can be something newer', await asks(64) === 0 && await asks(65) === 2);
  const { unit } = await look({ ...rich(), made: true }, '', ledgers);
  check('an asset has 7 digits, and a token like ours none', same(unit(USD), { name: 'USD', digits: 7 }) && same(unit(C), { name: 'coins', digits: 0 }));
}

// ---- what the program says, and what people type -----------------------------------------------------------------------

check('an outcome is that of the last transaction', same(page.outcome(sent('a', 7) + said('a', 5) + 'something it needs was archived, so it did nothing, fee 5 stroops. Trying again, and bringing it back\n' + sent('b', 15)), { hash: h('b'), until: 15 })
  && same(page.outcome(sent('a', 7) + said('a', 5)), { hash: h('a'), until: 7, ledger: 5, header: h('f') }) && same(page.outcome(''), {}));
check('and only what was proven counts', page.proven(sent('a', 7) + said('a', 5)) === null && page.proven('succeeded, fee 5 stroops\n') === 'confirmed' && page.proven('x\nfailed, fee 5 stroops\n') === 'failed'
  && page.proven('it needed more than it had asked for, so it did nothing, fee 5 stroops. Trying again with twice as much\n') === null);
let typos = 0, tried = 0;
for (const a of [G, C]) for (let i = 0; i < 56; i++) for (const c of 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567') if (a[i] !== c) { tried++; typos += page.kindOf(a.slice(0, i) + c + a.slice(i + 1)) !== null; }
check(`addresses: both kinds are known, and every wrong letter is noticed`, page.kindOf(G) === 'G' && page.kindOf(C) === 'C' && page.kindOf('') === null && page.kindOf(G.slice(1)) === null && !typos, `${typos} of ${tried}`);
check('amounts: what is typed is what is sent', [['1', 10000000n], ['0.5', 5000000n], ['.5', 5000000n], ['5.', 50000000n], ['2,50', 25000000n], ['0.0000001', 1n], ['123456789012', 1234567890120000000n], [' 7 ', 70000000n],
  ['', null], ['.', null], ['1,000', null], ['1.00000001', null], ['1e5', null], ['-1', null], ['1 000', null], ['0x10', null], ['1234567890123', null]].every(([s, n]) => page.unitsOf(s, 7) === n)
  && [['5', 5n], ['9223372036854775808', 2n ** 63n], ['5.', 5n], ['0', 0n], ['1.5', null], ['1,5', null], ['1,000', null], ['12345678901234567890', null], ['', null]].every(([s, n]) => page.unitsOf(s, 0) === n));
let back = true;
for (let i = 0; i < 20000; i++) { const n = BigInt(below(1e6)) * BigInt(below(1e6)) * BigInt(10 ** below(7)); for (const d of [0, 7]) back &&= page.unitsOf(page.plain(n, d), d) === n && page.number(n, d).replaceAll(',', '') === page.plain(n, d); }
check('and what is shown can be typed again: 20,000 amounts', back && page.sum(12345n, { digits: 0, name: 'coins' }) === '12,345 coins' && page.sum(1n, { digits: 0, name: 'coins' }) === '1 coin' && page.sum(100n, { digits: 0, name: 'coins' }) === '100 coins' && page.sum(15000000n, { digits: 7, name: 'USDC' }) === '1.5 USDC');

// ---- worker.js, with an archive that is made up ------------------------------------------------------------------------

crypto.DigestStream = class extends WritableStream { constructor() { const h = createHash('sha256'); let done; super({ write(b) { h.update(b); }, close() { done(h.digest()); } }); this.digest = new Promise(r => { done = r; }); } };
const WORKER = read('wallet/worker.js').replace(/import .* 'cloudflare:sockets';/, '');
const { default: worker, balanceKeys, instanceKey } = await import('data:text/javascript,' + encodeURIComponent(WORKER + 'export { balanceKeys, instanceKey };'));
const u32 = n => { const b = Buffer.alloc(4); b.writeUInt32BE(n); return b; }, words = (...n) => Buffer.concat(n.map(u32));
const XLM = 'CDLZFC3SYJYDZT7K67VZ75HPJVIEUVNIXF47ZG2FB2RMQQVU2HHGCYSC', T = 'CB7QVK4ON4MXGVIHHUUZAYGWXHE72BE56L5EWS75OCBX5PYEVC5GNORB', [MONEY] = balanceKeys(XLM, C).map(Buffer.from), COINS = Buffer.from(balanceKeys(T, C)[1]), ITSELF = Buffer.from(instanceKey(T));
const row = body => Buffer.concat([u32((0x80000000 | body.length) >>> 0), body]);
const value = (key, ledger, n) => row(Buffer.concat([words(0, ledger, 6, 0), key, words(17, 1, 3, 15, 6), Buffer.from('amount\0\0'), words(10, 0, 0, 0), u32(n), Buffer.alloc(40), words(0)]));
const gone = key => row(Buffer.concat([words(1, 6, 0), key])), about = row(words(0xffffffff, 30, 0));
const other = ledger => value(Buffer.concat([MONEY.subarray(0, -5), randomBytes(1), MONEY.subarray(-4)]), ledger, 77);
// levels: what is in each of the 22 pairs of files, from the newest, as [live, archived] lists of rows
async function answer(address, since, levels, { broken, limit = 1000, damaged, token = XLM, cache, path = `balance/${token}/${address}/${since}` } = {}) {
  const files = {}, none = '0'.repeat(64), list = [];
  const add = rows => { if (!rows?.length) return none; const b = Buffer.concat([about, ...rows]), name = createHash('sha256').update(b).digest('hex'); files[name] = gzipSync(damaged ? Buffer.concat([b, words(0)]) : b); return name; };
  for (let i = 0; i < 22; i++) list.push((levels[i] ?? []).map(add));
  const pairs = side => Array.from({ length: 11 }, (_, i) => ({ curr: list[2 * i][side] ?? none, snap: list[2 * i + 1][side] ?? none }));
  let read = 0, asked = 0;
  globalThis.caches = { default: { match: async k => cache?.get(k)?.clone(), put: async (k, r) => { cache?.set(k, r); } } };
  globalThis.fetch = async url => {
    if (broken?.(url)) return new Response('<html>busy</html>', { status: 503 });
    if (url.endsWith('stellar-history.json')) return Response.json({ currentLedger: 6500031, currentBuckets: pairs(0), hotArchiveBuckets: pairs(1) }, { headers: { 'Last-Modified': 'Thu, 24 Dec 2026 12:00:00 GMT' } });
    read++; return new Response(files[url.match(/bucket-(\w+)/)[1]]);
  };
  const ok = { limit: async () => ({ success: ++asked <= limit }) };
  const r = await worker.fetch(new Request(`https://x.test/${path}`), { LIMIT: ok, LARGE: ok }, { waitUntil: p => p });
  return { status: r.status, read, ...r.ok && await r.json() };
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
check('and that is the code of token/token.wat, and of the program', createHash('sha256').update(execFileSync('wat2wasm', ['token/token.wat', '--output=-'])).digest('hex') === CODE && Buffer.from(read('pq/pq.c').match(/TOKEN\[32\] = \{.*?\n(.*?)\}/s)[1].split(',').map(Number)).toString('hex') === CODE);
// The list of ledgers. A page that was told of none would think that the network is a new one, and forget its wallet
let files = 0;
const list = async (file, times = 1) => { globalThis.fetch = async url => ++files && url.includes('list-type') ? new Response('<Key>x/FF--6500000.xdr.zst</Key><Key>x/FE--6500001.xdr.zst</Key>') : file(url); const { default: worker } = await import('data:text/javascript,' + encodeURIComponent(WORKER + `// ${Math.random()}`)); const once = async () => (await worker.fetch(new Request('https://x.test/ledgers'), {}, { waitUntil: p => p })).json(); while (--times) await once().catch(() => {}); return once(); };
const file = () => new Response(zstdCompressSync(Buffer.concat([MONEY.subarray(0, -4), words(1)]))), none = () => new Response('busy', { status: 503 });
check('a list of ledgers, also if one cannot be read', Object.keys(await list(url => url.includes('FE') ? none() : file())).join() === '6500000' && (await list(file))[6500001][0] === C.slice(0, 8));
check('but if none can be read there is no answer, and the page takes no answer for one', await refuses(list(none)) && await refuses(new Function('ask', `${between(APP, 'const newest', '\nconst touches')}\nreturn newest;`)(async () => ({}))()));
files = 0;
check('and it does not ask again at once', await refuses(list(none, 5)) && files === 3, String(files));
console.log(failed ? 'FAILED' : 'all passed');
process.exit(failed ? 1 : 0);

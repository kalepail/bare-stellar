// The page. Everything it does with the network is one command of the program in pq/, which runs in a web worker (run.js).
const $ = id => document.getElementById(id);
const NAME = 'bare-wallet', FAUCET = 'GAIH3ULLFQ4DGSECF2AR555KZ4KNDGEKN4AFI4SU2M7B43MGK3QJZNSR', EXPLORER = 'https://stellar.expert/explorer/testnet/';
const LEDGER_MS = 5000, WINDOW = 8; // a transaction is good for so many ledgers at most
// What can be sent, all with 7 digits after the point. id: how the program calls it, `at` its contract. XLM needs no id.
const XLM = { name: 'XLM', label: 'XLM', at: 'CDLZFC3SYJYDZT7K67VZ75HPJVIEUVNIXF47ZG2FB2RMQQVU2HHGCYSC' };

// ---- the program -------------------------------------------------------------------------------

const running = new Map(), log = []; // log: what each command said, by its number
const working = new Set(); // items whose own command is still proving what came of them
let program;
const pulse = () => $('watch').classList.toggle('busy', running.size > 0);
const brief = (b, s) => { const dots = document.createElement('span'); dots.textContent = '…'; b.replaceChildren(s.slice(0, 8), dots, s.slice(-8)); };
// An address, a key or a hash: short, and a press copies all of it
const chip = s => { const b = document.createElement('button'); b.type = 'button'; brief(b, s); b.title = `Copy ${s}`; b.dataset.id = s; return b; };
const copies = failed => async e => {
  const b = e.target.closest('button'), s = b?.dataset.id;
  if (!s) return;
  try { await navigator.clipboard.writeText(s); b.textContent = 'Copied'; } catch { b.textContent = 'Failed'; failed?.(); }
  setTimeout(() => brief(b, s), 1500);
};
// Adds what a command said to the log, and stays at the end, unless somebody has scrolled up to read. Only whole lines are final, so that a button in one stays what it is.
function write(id, said) {
  const box = $('log'), end = box.scrollHeight - box.scrollTop - box.clientHeight < 40;
  if (id === 0 && !log[0]) box.textContent = '';
  log[id] = (log[id] ?? '') + said;
  const part = box.children[id] ?? box.appendChild(document.createElement('div')), rest = part.lastChild?.data ?? '';
  part.lastChild?.remove();
  const text = rest + said, whole = text.lastIndexOf('\n') + 1;
  for (const [i, s] of text.slice(0, whole).split(/\b([A-Z][A-Z2-7]{55}(?:[A-Z2-7]{13})?|[0-9a-f]{64})\b/).entries()) {
    part.append(i % 2 ? chip(s) : s);
  }
  part.append(document.createTextNode(text.slice(whole)));
  if (end) box.scrollTop = box.scrollHeight;
}
$('log').onclick = copies();
$('watch').ontoggle = () => { $('log').scrollTop = $('log').scrollHeight; };
$('watch').onkeydown = e => { if (e.key === 'Escape' && $('watch').open) { $('watch').open = false; $('watch').firstElementChild.focus(); } };
function start() {
  program = new Worker('run.js', { type: 'module' });
  program.onmessage = ({ data: { id, said, code, disk } }) => {
    const r = running.get(id);
    if (said === undefined) { running.delete(id); pulse(); return r.done({ code, disk, said: r.said }); }
    r.said += said; write(id, said);
    r.hear?.(r.said);
  };
  program.onerror = () => { program = null; for (const r of running.values()) r.done({ code: -1, said: r.said }); running.clear(); pulse(); }; // it could not be loaded. The next command tries again
}
start();
// Runs a command to its end. hear gets everything it has said so far, whenever it says more.
const pq = (args, disk, hear) => new Promise(done => {
  const id = log.length;
  write(id, `$ pq ${args.join(' ')}\n`);
  running.set(id, { said: '', done, hear }); pulse();
  if (!program) start();
  program.postMessage({ id, args, disk });
});
const keyFile = secret => ({ key: new TextEncoder().encode(secret + '\n') });
const last = (said, pattern) => [...said.matchAll(pattern)].at(-1);
// What became of the last transaction that a command sent. until: the last ledger it can be in.
function outcome(said) {
  said = said.slice(said.lastIndexOf('\nsending ') + 1);
  const [, hash, until] = last(said, /^sending ([0-9a-f]{64}), good until ledger (\d+)\n/gm) ?? [], ledger = last(said, /included in ledger (\d+)/g)?.[1];
  const check = last(said, /: pq result \d+ ([0-9a-f]{64}) ([0-9a-f]{64})/g);
  return { ...hash && { hash, until: +until }, ...ledger && { ledger: +ledger }, ...check && { header: check[1], hash: check[2] } };
}
const again = said => said.lastIndexOf('already included') > said.lastIndexOf('\nsending '); // it was sent before, and not by this command. It may still send another
const proven = said => /^succeeded,/m.test(said) ? 'confirmed' : /^failed,/m.test(said) ? 'failed' : null;

// ---- what is kept in this browser ----------------------------------------------------------------

// secret: what is in the key file, so the secret key, and for a backup key a second line with the wallet's address
// address (the wallet), payer (the account for fees), made (it is on the network), paid (the ledger until which it can pay, see keep),
// funded (by the faucet), tried (hash of the first try to make it: if setting up was cut short, a later one fails because that one worked)
// read: { ledger, amount }: what the wallet had after that ledger. All that happened later is in items
// tokens: others than XLM, like XLM above, each with a read of its own. own: where the wallet's own token is, once it makes one
// away: its own token exists, but was taken off the list
// keys: how many count, about when that last changed, and the ledger of the archive's answer that says so
// asked: the ledger of the archive's last answer. The next one says what changed since then, also if the hints left something out
// items: { id, kind, to, from, token, amount, at, state, hash, until, ledger, header, line, told }, newest first. token: its id. amount is in
// the smallest unit, less than 0 if sent. line: which proven transfer it is. told: not proven here, it follows from the archive's answer.
// over: see became. after: see send. swap: it was paid to Soroswap for USDC.
// Only what was paid in XLM can be found in the ledgers later, and only if the address had no number, because the program does not show it. If anything else was cut short, its state is unknown
// The key is only removed by whoever it belongs to.
const load = () => JSON.parse(localStorage.getItem(NAME));
const restart = () => { sending = ''; adding = making = swapping = false; location.reload(); };
const fresh = () => { localStorage.clear(); restart(); };
let doubt = null; // why this wallet can't be shown: a title and a text
const stop = (...why) => { doubt = why; show(); };
const save = w => { localStorage.setItem(NAME, JSON.stringify(w)); show(); };
const change = f => { const w = load(); if (w) { f(w); save(w); } };
const begin = w => { if (!load()) save(w); }; // meanwhile another one can have been made, here or in another tab, and nobody has its key yet
const total = items => items.reduce((sum, x) => sum + BigInt(x.amount ?? 0), 0n);
const counts = x => x.state === 'sent' || x.state === 'confirmed';
const balance = (w, { id, read } = w) => BigInt(read.amount) + total(w.items.filter(x => x.token === id && counts(x) && x.ledger > read.ledger));
const looked = (t, now) => { if (now.ledger > t.read.ledger) t.read = { ledger: now.ledger, amount: now.amount ?? t.read.amount }; }; // the archive's answer
const fits = (x, ledger) => ledger > x.until - WINDOW && ledger <= x.until; // a payment is only good for these ledgers
const tokenOf = (w, id) => w.tokens.find(t => t.id === id) ?? { ...XLM, read: w.read };

// Takes in transfers that the program has proven, if it got to the end of their ledger. last: the newest ledger there is.
function take(w, said, last) {
  let lines = [];
  for (const text of said.split('\n')) {
    const line = text.match(/^(received|sent) (\d+) stroops (?:from|to) (\S+) in transaction ([0-9a-f]{64})$/), end = text.match(/^that is all of ledger (\d+)$/);
    if (line) lines.push(line);
    if (!end) continue;
    for (const [i, [, kind, n, who, hash]] of lines.entries()) {
      const line = `${end[1]} ${i}`, amount = kind === 'sent' ? `-${n}` : n, ledger = +end[1], same = w.items.filter(x => !x.line && x.amount === amount);
      if (w.items.some(x => x.line === line)) continue;
      const known = same.find(x => x.hash === hash) ?? same.find(x => x.to === who && x.state === 'lost' && fits(x, ledger))
        ?? (kind === 'received' && who === FAUCET ? w.items.find(x => x.kind === 'faucet' && !x.ledger) : null); // a command that is still at work will say itself which one is its own
      if (known) Object.assign(known, { line, hash, ledger, amount, state: 'confirmed' });
      else w.items.push({ id: line, line, kind, [kind === 'sent' ? 'to' : 'from']: who, amount, hash, ledger, state: 'confirmed', at: Date.now() - (last - ledger) * LEDGER_MS });
    }
    lines = [];
  }
  w.items.sort((a, b) => b.at - a.at);
}
// Counts everything up to a ledger as read. A payment that was cut short and is not in any ledger it was good for didn't go through.
function read(w, ledger) {
  const amount = BigInt(w.read.amount) + total(w.items.filter(x => !x.token && counts(x) && x.ledger > w.read.ledger && x.ledger <= ledger));
  w.read = { ledger, amount: String(amount) };
  for (const x of w.items) if (x.state === 'lost' && x.until <= ledger) x.state = 'failed';
  w.items = w.items.filter((x, i) => i < 200 || !x.line || x.ledger > ledger); // anybody can send a lot of tiny amounts, and a browser keeps 5 MB
}
// Takes in what the archive says the wallet had, when too much has happened since the last time to go through it all. What this
// browser's payments don't explain came from, or went, elsewhere.
function settle(w, now) {
  if (now.ledger <= w.read.ledger) return;
  const had = w.read.amount;
  const more = () => BigInt(now.amount ?? had) - BigInt(w.read.amount), lost = w.items.filter(x => x.state === 'lost' && x.until - WINDOW < now.ledger); // those that can be in it
  read(w, now.ledger);
  for (const x of lost) if (fits(x, now.changed) && more() === BigInt(x.amount)) { Object.assign(x, { state: 'confirmed', ledger: Math.min(x.until, now.ledger), told: true }); w.read.amount = now.amount; }
  // Another one may be part of the difference, or as much came in as it sent. But not if nothing has changed since before it was sent.
  for (const x of lost) if (!x.told && now.changed > x.until - WINDOW) x.state = 'unknown';
  for (const x of lost) if (x.state === 'failed') x.told = true;
  if (more()) {
    const gift = more() > 0n && w.items.find(x => x.kind === 'faucet' && !x.ledger);
    if (gift) Object.assign(gift, { amount: String(more()), state: 'confirmed', ledger: now.ledger, told: true });
    else w.items.unshift({ id: now.at, kind: more() > 0n ? 'received' : 'elsewhere', amount: String(more()), at: now.at, state: 'confirmed', ledger: now.ledger, told: true });
  }
  w.read.amount = String(now.amount ?? had);
  w.asked = now.ledger;
}

// ---- addresses and amounts -----------------------------------------------------------------------

// 'G', 'C' or 'S' if s is a whole one without a typing mistake. 'M' and 'W' are 'G' and 'C' with a number, which says who is meant if many share that address.
function kindOf(s) {
  if (!/^([GCS][A-Z2-7]{55}|[MW][A-Z2-7]{68})$/.test(s)) return null;
  const bits = [...s].map(c => 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'.indexOf(c).toString(2).padStart(5, '0')).join('');
  const b = bits.match(/.{8}/g).map(x => parseInt(x, 2)), n = b.length - 2;
  let sum = 0;
  for (const x of b.slice(0, n)) { sum ^= x << 8; for (let i = 8; i--;) sum = (sum << 1 ^ (sum & 0x8000 ? 0x1021 : 0)) & 0xffff; }
  return sum === (b[n] | b[n + 1] << 8) && !(b[0] & 7) && !+bits.slice(8 * b.length) ? s[0] : null;
}
// Whether two addresses are the same but for a number. These letters have all of the key but its last 4 bits, and neither the kind nor the number. Nobody can make a key that is so much like another.
const samePlace = (a, b) => a.slice(1, 52) === b.slice(1, 52);
const hexOf = s => [...s].map(c => 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'.indexOf(c).toString(2).padStart(5, '0')).join('').slice(8, 264).match(/.{4}/g).map(b => parseInt(b, 2).toString(16)).join('');
// An amount as people write it, in the smallest unit.
function unitsOf(s) {
  const m = s.trim().replace(/^(\d*),(\d{1,2}|\d{4,7})$/, '$1.$2').match(/^(\d*)\.?(\d*)$/);
  return m && m[1] + m[2] && m[1].length < 13 && m[2].length < 8 ? BigInt(m[1] + m[2].padEnd(7, '0')) : null;
}
const plain = n => { const s = String(n).padStart(8, '0'); return `${s.slice(0, -7)}.${s.slice(-7)}`.replace(/\.?0+$/, ''); };
const number = n => plain(n < 0n ? 0n : n).replace(/^\d+/, d => BigInt(d).toLocaleString('en-US'));
const sum = (n, t) => `${number(n)} ${n === 10000000n && t.name === 'coins' ? 'coin' : t.name}`;
const short = a => `${a.slice(0, 8)}…${a.slice(-8)}`;
function time(at) {
  const d = new Date(at), today = d.toDateString() === new Date().toDateString();
  return d.toLocaleString([], { ...!today && { month: 'short', day: 'numeric' }, hour: 'numeric', minute: '2-digit' });
}

// ---- making a wallet -----------------------------------------------------------------------------

const unreachable = 'Can’t reach Stellar’s test network. Please check your connection and your device’s clock, then try again.';
async function ask(path) {
  const r = await fetch(path, { signal: AbortSignal.timeout(60000) }); // nothing else is looked up meanwhile
  if (!r.ok) throw new Error(path);
  return r.json();
}
// What the wallet has in the newest state of the ledger in the archive, up to 6 minutes old, or null if that has not changed after
// the ledger since.
const look = (address, since, token = XLM.at) => ask(`/balance/${token}/${address}/${since}`);
// The newest 100 ledgers, and for each one the start of the address of every wallet it touched. Only a hint where to look.
const newest = async () => {
  const all = Object.entries(await ask('/ledgers'));
  if (!all.length) throw new Error('/ledgers'); // not known, which is not the same as a new network
  return new Map(all.map(([n, names]) => [+n, names]));
};
const touches = (names, address) => names.includes(address.slice(0, 8));
async function open(secret, disk = keyFile(secret)) {
  const [, payer, name, own, address] = (await pq(['address', 'key', 'own'], disk)).said.match(/^account (G\w{55})\nkey     (X\w{55})\ntoken   (C\w{55})\nwallet  (C\w{55})$/m);
  return { w: { secret, payer, own, address, items: [], tokens: [], funded: {} }, name };
}
$('create').onclick = async () => {
  $('create').disabled = $('have').disabled = true; $('create-error').textContent = '';
  try {
    const { disk } = await pq(['keygen', 'key'], {}), { w } = await open(new TextDecoder().decode(disk.key).trim());
    begin({ ...w, read: { ledger: Math.max(...(await newest()).keys()), amount: '0' } }); // nobody can have paid a new key yet
    setup();
  } catch { $('create-error').textContent = unreachable; show(); }
  $('create').disabled = $('have').disabled = false;
};
async function gift(address, tries = 3) {
  const r = await fetch(`https://friendbot.stellar.org/?addr=${address}`, { signal: AbortSignal.timeout(30000) }).catch(() => null);
  if (!r?.ok && !/already funded/.test(await r?.text())) {
    if (!--tries) throw new Error('faucet');
    await new Promise(done => setTimeout(done, 3000 + 3000 * Math.random())); // not all at the same moment, if it turned many away
    return gift(address, tries);
  }
}
async function fund(who) {
  await gift(load()[who]);
  change(w => {
    w.funded[who] = true;
    if (who === 'address' && !w.items.length) w.items.unshift({ id: 1, kind: 'faucet', at: Date.now(), state: 'pending' });
  });
}
const setup = () => navigator.locks.request(NAME, async () => { // one browser tab at a time
  if (load()?.made !== undefined) return;
  $('setup-error').textContent = ''; $('again').hidden = true; show();
  const asked = await Promise.allSettled(['payer', 'address'].filter(who => !load().funded[who]).map(fund));
  if (asked.some(x => x.reason)) return failed('The test faucet isn’t answering. Please try again in a minute.');
  working.add(2);
  const made = await new Promise(done => pq(['wallet', 'key'], keyFile(load().secret), said => {
    const now = outcome(said);
    if (now.hash) change(w => { w.tried ??= now.hash; });
    if (!now.header) return;
    change(w => {
      const x = w.items.find(x => x.id === 2);
      w.made = true;
      if (x) Object.assign(x, now); else w.items.unshift({ id: 2, kind: 'made', at: Date.now(), state: 'sent', ...now });
    });
    became(2, proven(said));
    done(true);
  }).then(() => { working.delete(2); done(false); }));
  if (!made) { change(w => { w.funded = {}; }); return failed(unreachable); } // the test network may have been cleared. If not, the faucet says that it did it already
  setTimeout(keep, 60000); // not at once, because the first payment would have to wait for it
  scrollTo(0, 0);
  function failed(why) { $('setup-error').textContent = why; $('again').hidden = false; show(); }
});
// A wallet is paid for until some ledger, and cannot pay after it. A new one has 7 days. So this pays for 180, the most there is, whenever
// less than half of that is left, and brings the wallet back if it was too late.
const DAY = 17280; // in ledgers
const keep = () => navigator.locks.request(NAME, async () => {
  const { made, paid, read, address, secret } = load() ?? {};
  if (!made || paid > read.ledger + 90 * DAY) return;
  const { code, said } = await pq(['renew', 'key', '180'], keyFile(secret));
  if (!code) change(w => { if (w.address === address) w.paid = outcome(said).ledger + 180 * DAY; });
});
$('again').onclick = setup;

$('have').onclick = () => { $('choose').hidden = true; $('restore').hidden = false; $('secret').focus(); };
$('back').onclick = () => { $('choose').hidden = false; $('restore').hidden = true; $('have').focus(); };
$('restore').onsubmit = async e => {
  e.preventDefault();
  const text = $('secret').value.replace(/\s/g, ''), key = text.slice(0, 56), at = text.slice(56); // the field drops the end of a line
  if (kindOf(key) !== 'S' || (at && kindOf(at) !== 'C')) return wrong('secret', 'That isn’t a complete key. A secret key starts with S and has 56 characters. A backup key has 112.');
  wrong('secret', '');
  $('open').disabled = $('back').disabled = true; $('open').textContent = 'Looking for your wallet…';
  try {
    const { w, name } = await open(at ? `${key}\n${at}` : key), [read, { keys }] = await Promise.all([look(w.address, 0), ask(`/keys/${w.address}/0`)]);
    if (read.amount === null && (keys || [...(await newest()).values()].some(names => touches(names, w.address)))) read.amount = '0'; // it never had any, or it is newer than that
    if (read.amount === null) wrong('secret', 'There’s no wallet for this key. If it’s a backup key, please paste all of it. Otherwise, you can create a new wallet.');
    else if (keys ? !keys.includes(hexOf(name)) : at) wrong('secret', 'This wallet doesn’t obey this key. If it was added in the last few minutes, try again in about 6.');
    else { if (at) await gift(w.payer); begin({ ...w, read, made: true }); refresh(); keep(); knownOwn().catch(() => {}); $('secret').value = ''; $('back').onclick(); scrollTo(0, 0); }
  } catch { wrong('secret', unreachable); }
  $('open').disabled = $('back').disabled = false; $('open').textContent = 'Open wallet';
};

// ---- sending -------------------------------------------------------------------------------------

function wrong(id, why) {
  $(`${id}-error`).textContent = why;
  if (why) { $(id).setAttribute('aria-invalid', true); $(id).focus(); } else $(id).removeAttribute('aria-invalid');
  return !why;
}
function checkTo() {
  const to = $('to').value.replace(/\s/g, ''), kind = kindOf(to);
  $('to').value = to;
  return !to ? 'Enter the address to send to.' : kind === 'S' ? 'That is a secret key, not an address. Don’t share it with anybody.'
    : !kind ? 'That isn’t a complete address. Check for missing or wrong characters.' : samePlace(to, load().address) ? 'That is this wallet’s own address.' : [XLM.at, load().own, ...load().tokens.map(t => t.at)].some(at => at && samePlace(to, at)) ? 'That is a token, and not somebody who has some. What is sent there is lost.' : '';
}
const chosen = () => tokenOf(load(), $('what').value || undefined);
const most = t => { const n = balance(load(), t); return n < 0n ? 0n : n >> 63n ? 2n ** 63n - 1n : n; }; // in one payment
function checkAmount(t) {
  const n = unitsOf($('amount').value), all = most(t);
  return n === null ? 'Enter an amount like 5 or 2.50, without commas.' : n === 0n ? 'Enter an amount above 0.' : n > all ? `That’s more than the ${sum(all, t)} you have.` : '';
}
$('what').onchange = () => { wrong('amount', ''); show(); label(); };
$('faucet').onclick = () => { $('to').value = FAUCET; wrong('to', ''); label(); $('amount').focus(); };
$('all').onclick = () => { $('amount').value = plain(most(chosen())); wrong('amount', ''); label(); $('amount').focus(); };
$('to').onkeydown = e => { if (e.key === 'Enter') { e.preventDefault(); $('amount').focus(); } };
$('to').onblur = () => { if ($('to').value && !checkTo()) wrong('to', ''); };
$('amount').oninput = () => { if ($('amount').hasAttribute('aria-invalid')) wrong('amount', ''); label(); };
$('to').oninput = () => { // said at once if a whole address was pasted, and not while somebody still types
  const to = $('to').value.replace(/\s/g, ''), why = to.length < (/^[MW]/.test(to) ? 69 : 56) ? '' : checkTo();
  if (why || $('to').hasAttribute('aria-invalid')) wrong('to', why);
  label();
};
let sending = '';
function label() {
  const n = unitsOf($('amount').value), to = $('to').value.replace(/\s/g, ''), kind = kindOf(to);
  $('go').textContent = sending || (n ? `Send ${sum(n, chosen()).replace(' ', '\u00a0')}${kind && kind !== 'S' ? ` to ${short(to)}` : ''}` : 'Send');
  $('go').disabled = !!sending;
}
$('send').onsubmit = async e => {
  e.preventDefault();
  if (sending) return;
  $('said').textContent = '';
  const t = chosen(), badAmount = checkAmount(t), badTo = checkTo(); // the first wrong field gets the focus
  wrong('amount', badAmount);
  if (!wrong('to', badTo) || badAmount) return;
  const to = $('to').value, amount = $('amount').value, n = unitsOf(amount);
  sending = 'Connecting…'; label();
  const said = await send({ kind: 'sent', to, token: t.id, amount: String(-n) }, [...t.id ? ['send', 'key', t.id] : ['pay', 'key'], to, String(n)],
    `Sent ${sum(n, t)} to ${short(to)}.`, 'Exactly this was sent a moment ago, so it wasn’t sent again. Please check your balance and Activity before you try again.');
  sending = '';
  const same = $('to').value === to && $('amount').value === amount && $('what').value === (t.id ?? ''); // or the next one is being typed
  if (said.ok && same) $('to').value = $('amount').value = '';
  $('said').textContent = said.ledger || !said.text ? said.text : `${sum(n, t)} to ${short(to)}: ${said.text}`; // the form can be changed later too
  label();
};
// What came of an item, proven. over: nobody can use any more what the wallet signed for it. Until then, one that failed can still be paid
// by somebody else, who sends the same signature again.
function became(id, state, over = true) {
  const w = load(), x = w?.items.find(x => x.id === id);
  if (!x || !state || x.line) return; // by now it can stand for a transfer that is proven
  if (state === 'failed' && !over && ['sent', 'mint', 'key'].includes(x.kind)) { cut(x); return save(w); }
  if (x.kind === 'made' && state === 'failed') { if (x.hash === w.tried) return stop('This wallet couldn’t be made.', 'Stellar’s test network didn’t accept it. You can remove it and create another.'); state = 'confirmed'; }
  Object.assign(x, { state, over });
  if (x.kind === 'token' && state === 'failed') w.items = w.items.filter(i => i !== x); // the wallet has one already
  if (x.kind === 'mint' && state === 'failed') w.tokens = w.tokens.filter(t => t.id !== 'own' || balance(w, t)); // or it has none after all
  save(w);
  if (x.swap && state === 'failed') $('swap-said').textContent = 'The swap didn’t go through, so you still have the XLM.';
  else if (x.kind === 'sent' && state === 'failed') $('said').textContent = `${sum(-BigInt(x.amount), x.token ? unit(x.token) : XLM)} to ${short(x.to)} didn’t go through.`; // another one may have been sent since
}
const cut = x => { x.state = x.kind === 'sent' && !x.token && !/^[MW]/.test(x.to) ? 'lost' : 'unknown'; }; // nobody is working on it any more
// Whatever spends or changes something goes through here, one at a time in all tabs. twice: what to say if it was sent already.
// To the program, the same again within a minute is a second try, unless it is told `after` which ledger. So it is, if that is known. If the last
// one was in doubt when this was asked for, this one says what that one said, and then only one of them can count.
async function send(item, args, sent, twice) {
  const { address, items } = load(), x = item.amount && items.find(x => ['kind', 'swap', 'to', 'token', 'amount'].every(k => x[k] === item[k]));
  const after = x && ((counts(x) || (x.state === 'failed' && x.over)) && x.ledger || x.after);
  if (after) { item.after = after; args.push('after', String(after)); }
  // The next one waits a ledger longer than whoever asked for this one. Before that, it could miss this one, take the same number, and lose its whole window
  return new Promise((done, fail) => navigator.locks.request(NAME, () => load()?.address === address ? new Promise(free => carryOut(item, args, sent, twice, free).then(done)) : done({ text: '' })).catch(fail)); // or the wallet was removed meanwhile
}
// Runs the command and lists it in Activity. Resolves when it is in a ledger, or never will be. The program goes on until it has proven what came of it.
const carryOut = (item, args, sent, twice, free) => new Promise(done => {
  const id = Date.now(), { secret } = load();
  const set = fields => change(w => { const x = w.items.find(x => x.id === id); if (x && x.state !== 'confirmed') Object.assign(x, fields); });
  const drop = why => { change(w => { w.items = w.items.filter(x => x.id !== id); }); done({ text: why }); };
  let hash, ledger, before, told;
  working.add(id);
  change(w => w.items.unshift({ id, ...item, at: id, state: 'sending' }));
  pq(args, keyFile(secret), said => {
    const now = outcome(said);
    if (now.header) free();
    if (again(said)) return;
    if (now.hash !== hash) { // kept before it is sent. The program sends another one only if this one can no longer count
      ({ hash } = now); ledger = undefined;
      set({ state: 'sending', ledger, header: undefined, ...now });
      if (sending) { sending = 'Sending…'; label(); }
    }
    if (now.ledger && !ledger) {
      ledger = now.ledger;
      set({ ...now, state: 'sent' });
      told = true;
      done({ ok: true, text: sent, ledger });
    } else if (now.header) set({ ...now, state: 'sent' }); // whatever a tab that was opened meanwhile took it for
    if (proven(said) === 'confirmed') became(id, 'confirmed');
  }).then(({ code, said }) => {
    working.delete(id); free();
    if (again(said) && proven(said)) change(w => { const now = outcome(said), x = w.items.find(x => x.hash === now.hash); if (x) { Object.assign(x, now); before = x.id; } }); // so now it is known what came of that one
    if (before) became(before, proven(said), code === 1);
    if (again(said) || said.startsWith('somebody else sent')) return drop(twice); // or somebody else had what this wallet signed for it
    if (proven(said) === 'failed') return became(id, 'failed', code === 1); // 1: it has waited until nobody can use it
    if (outcome(said).header) return set({ over: /^whether it worked is not known yet$/m.test(said) });
    if (!outcome(said).hash) drop(`${unreachable} Nothing was sent.`);
    else if (!ledger && code === 1) told ? became(id, 'failed') : drop('Stellar’s test network didn’t accept this, so nothing has changed. You can try again.'); // of an earlier one, this page has said that it was sent
    else { change(w => { const x = w.items.find(x => x.id === id); if (x) cut(x); }); done({ ok: true, text: /^somebody else sent/m.test(said) ? twice : 'The connection broke while sending. Please check your balance and Activity before you try again.' }); }
  });
});
addEventListener('beforeunload', e => { if (sending || adding || making || swapping) e.preventDefault(); });

// ---- a backup key --------------------------------------------------------------------------------

// The wallet obeys the key in this browser and one more. Adding one turns off every other. It is never stored here, only shown until
// it is added.
let backup = null, adding = false;
$('make-key').onclick = async () => {
  $('backup-error').textContent = ''; adding = true; show(); // or a second press puts another key in the place of the first
  const { disk, said } = await pq(['keygen', 'new', load().address], {}), key = said.match(/^key     (X\w{55})$/m)?.[1];
  adding = false;
  if (!key) { $('backup-error').textContent = unreachable; return show(); }
  backup = { text: new TextDecoder().decode(disk.new).trim(), key };
  show(); $('new-key').focus();
};
const whole = () => { if (backup) { backup = { ...backup, whole: true }; show(); } }; // it is shown only once, so if it can't be copied, all of it is there to be written down
$('new-key').onclick = copies(whole);
$('new-key').oncopy = e => { if (backup) { e.clipboardData.setData('text/plain', backup.text); e.preventDefault(); } }; // whoever selects it gets all of it too
$('drop-key').onclick = () => { backup = null; $('backup-error').textContent = ''; show(); $('make-key').focus(); };
$('add-key').onclick = async () => {
  $('backup-error').textContent = '';
  adding = true; show();
  const said = await send({ kind: 'key' }, ['allow', 'key', backup.key], '', 'Another change of keys was sent a moment ago. Please wait about a minute, then try again.');
  adding = false;
  if (said.ok) backup = null;
  $('backup-error').textContent = said.ok ? '' : said.text;
  show();
};

// ---- other tokens --------------------------------------------------------------------------------

// The program knows how two kinds keep their balances, and has to: every asset of Stellar's, and OpenZeppelin's token in coins/, which every wallet can
// have one of its own of. Nothing here proves what others send. The archive says it, and this page adds what it sent itself since then.
const OWN = { id: 'own', name: 'coins', label: 'Your token' };
const USDC = 'USDC:GBBD47IF6LWK7P7MDEVSCWR7DPUWV3NY3DTQEVFL4NAT4AQH3ZLLFLA5'; // https://developers.circle.com/stablecoins/usdc-contract-addresses
// Soroswap's pool of XLM and USDC. For Activity a swap is a payment to it, and what it gives for that is received from it. See pq.c, which has the same address.
const POOL = 'CCBX3NZTCQLQFSPG7HBOKL4P2RVPOPVFHDNRTOSCCJWBTPL2GHEH7RQS', SWAP = 500000000n, LEAST = 100000000n;
const USDC_AT = 'CBIELTK6YBZJU5UP2WWQEUCYKLPU6AUNZ2BQ4WWFEIE3USCIHMXQDAMA'; // its contract
const unit = id => ({ name: id.includes(':') ? id.split(':')[0] : 'coins' });
let making = false, swapping = false;
const add = (token, read) => change(w => { if (token.id === 'own') delete w.away; if (!w.tokens.some(t => t.at === token.at)) w.tokens.push({ ...token, read }); });
const held = async token => { const { ledger, amount } = await look(load().address, 0, token.at); add(token, { ledger, amount: amount ?? '0' }); };
async function knownOwn() { // if the wallet has made one before
  const { own } = load(), { ours } = await ask(`/token/${own}`);
  if (ours) await held({ ...OWN, at: own });
}
const lookAgain = last => Promise.all(load().tokens.filter(t => last > t.read.ledger + 64).map(async ({ at, read }) => { // there is a newer state every 64 ledgers
  const now = await look(load().address, read.ledger, at);
  change(w => { const t = w.tokens.find(t => t.at === at); if (t) looked(t, now); });
}));
// How many keys count, and since when. Whoever has one can add or replace others, and nothing else would show that. Only that writes to the wallet's
// own entry, a payment does not. A wallet made here is only looked for from then on.
async function count(last) {
  const { address, keys: known, items } = load(), since = known?.ledger ?? (items.find(x => x.kind === 'made')?.ledger ?? 1) - 1;
  if (last <= since + 64) return;
  const { ledger, at, changed, keys } = await ask(`/keys/${address}/${since}`);
  if (ledger > since) change(w => { if (w.address === address) w.keys = { ...known, ledger, ...keys && { count: keys.length, at: at - (ledger - changed) * LEDGER_MS } }; });
}
const mint = () => send({ kind: 'mint', token: 'own', amount: '10000000000' }, ['mint', 'key', '10000000000'], '', 'This was already asked for a moment ago, so no more were made. Please check your balance and Activity before you try again.');
const make = f => async () => {
  if (making) return;
  making = true; $('own-error').textContent = ''; show();
  const said = await f().catch(() => ({ text: unreachable }));
  making = false; $('own-error').textContent = said.ok ? '' : said.text; show(); toLast();
};
const toLast = () => { if (document.activeElement === document.body) $('token-list').lastElementChild?.querySelector('a').focus({ preventScroll: true }); }; // what had the focus is gone, and this is new
$('make-token').onclick = make(async () => {
  if (load().away) { await held({ ...OWN, at: load().own }); return { ok: true }; }
  const said = await send({ kind: 'token' }, ['token', 'key'], '', 'This was already asked for a moment ago. Please wait about a minute, then try again.');
  if (!said.ledger) return { ok: load().tokens.some(t => t.id === 'own'), text: said.text }; // another tab may have made it
  add({ ...OWN, at: load().own }, { ledger: 0, amount: '0' }); nextTokens = 0; // the archive says what else it has, if it was there before
  return mint();
});
const swap = async () => {
  if (swapping) return;
  if (balance(load()) < SWAP) { $('swap-said').textContent = `You need ${sum(SWAP, XLM)} for this.`; return; }
  swapping = true; $('swap-said').textContent = '';
  add({ id: USDC, at: USDC_AT, ...unit(USDC), label: `USDC of ${short(USDC.split(':')[1])}` }, { ledger: 0, amount: '0' }); nextTokens = 0; // as with a token of its own
  const said = await send({ kind: 'sent', swap: true, to: POOL, amount: String(-SWAP) }, ['swap', 'key', String(SWAP), String(LEAST)], 'Sent. Your USDC will show here once this is confirmed.',
    'This was already asked for a moment ago, so it wasn’t done again. Please check Activity before you try again.');
  swapping = false; $('swap-said').textContent = said.text; show();
};
// What the pool gave for each swap, from the ledger's file, unless the archive's answer for USDC is newer and has it in it. false: not all is known yet.
async function swapped() {
  const { address, tokens, items } = load(), usdc = tokens.find(t => t.id === USDC), listed = (items, x) => items.some(i => i.token === USDC && i.hash === x.hash);
  let all = true;
  for (const x of items) if (usdc && x.swap && x.state === 'confirmed' && !x.told && x.ledger > usdc.read.ledger && !listed(items, x)) {
    const { code, said } = await pq(['moved', address, String(x.ledger), String(x.ledger), USDC], {}), got = said.match(new RegExp(`^received (\\d+) stroops of USDC from ${POOL} in transaction ${x.hash}$`, 'm'));
    if (code || !got) { all = false; continue; }
    change(w => { // another tab may have been first, or the wallet is another one now
      const i = w.items.findIndex(i => i.id === x.id && i.hash === x.hash);
      if (!swapping) $('swap-said').textContent = ''; // it said that this would come
      if (i >= 0 && !listed(w.items, x)) w.items.splice(i, 0, { id: `${x.hash} ${USDC}`, kind: 'received', from: POOL, token: USDC, amount: got[1], at: x.at, state: 'confirmed', ledger: x.ledger, hash: x.hash });
    });
  }
  return all;
}
$('token').oninput = () => { if ($('token').hasAttribute('aria-invalid')) wrong('token', ''); };
$('usdc').onclick = () => { $('token').value = USDC; wrong('token', ''); $('add-token').focus(); };
$('add').onsubmit = async e => {
  e.preventDefault();
  const id = $('token').value.replace(/\s/g, '').replace('-', ':'), [code, issuer] = id.split(':'); // explorers write it with a -
  if (id.includes(':') ? !/^[A-Za-z0-9]{1,12}$/.test(code) || kindOf(issuer) !== 'G' || id.split(':').length > 2 : kindOf(id) !== 'C')
    return wrong('token', 'That isn’t complete. It’s either a code, a colon and the issuer’s address, or an address that starts with C.');
  wrong('token', '');
  $('add-token').disabled = true; $('add-token').textContent = 'Adding it…';
  try {
    const at = (await pq(['address', 'key', id], keyFile(load().secret))).said.match(/^token   (C\w{55})$/m)[1], { own, tokens } = load();
    if (at === XLM.at || tokens.some(t => t.at === at)) wrong('token', 'You have that one already.');
    else if (!issuer && !(await ask(`/token/${at}`)).ours) wrong('token', 'This wallet can’t send that token. If it’s an asset with a code and an issuer, please add it by those. If somebody just made it with this wallet, try again in about 6 minutes.');
    else {
      await held(at === own ? { ...OWN, at } : { id, at, ...unit(id), label: `${issuer ? code : 'Coins'} of ${short(issuer ?? at)}` });
      $('token').value = ''; document.activeElement?.blur(); $('other').open = false; show(); toLast();
    }
  } catch { wrong('token', unreachable); }
  $('add-token').disabled = false; $('add-token').textContent = 'Add';
};

// ---- finding out what happened -------------------------------------------------------------------

const taken = new Set(); // ledgers whose transfers are taken in, though an earlier one is still missing
const PAUSE = 2000; // between two looks. While something is wrong it doubles each time, up to a minute
let trouble = false, looking = false, pause = PAUSE, next = 0, nextTokens = 0;
async function refresh() {
  if (looking || doubt || !load()?.made || document.hidden) return;
  looking = true;
  let stuck = false, soon = false;
  try {
    // A payment is proven by the command that sent it, unless the page was closed or the ledger's file came late.
    for (const x of load().items) if (x.state === 'sent' && x.header && !working.has(x.id)) {
      const state = proven((await pq(['result', String(x.ledger), x.header, x.hash], {})).said);
      became(x.id, state, !!x.over);
      stuck ||= !state;
    }
    const seen = await newest(), w = load(), first = Math.min(...seen.keys()), last = Math.max(...seen.keys());
    if (last < w.read.ledger - 1000) { // Stellar has cleared its test network, if its archive has begun again too. If not, only this list is behind
      if ((await look(w.address, w.read.ledger)).ledger < w.read.ledger - 1000) return stop('Is this wallet gone?', 'It looks as if Stellar has cleared its test network, and every wallet on it. It does that from time to time. If you’re not sure, try again later.');
      throw new Error('/ledgers');
    }
    if (w.read.ledger + 1 < first) {
      const now = await look(w.address, w.asked ?? 0);
      if (!w.items.some(x => x.state === 'sent' && x.ledger <= now.ledger)) change(w => settle(w, now));
      soon = load().read.ledger > w.read.ledger; // the rest is new enough to go through
      stuck ||= !soon;
    } else {
      // Ledgers that touched this wallet, and all that a payment that was cut short can be in.
      const until = Math.max(...w.items.filter(x => x.state === 'lost').map(x => x.until));
      const here = [...seen.keys()].filter(n => n > w.read.ledger && !taken.has(n) && (n <= until || touches(seen.get(n), w.address)));
      if (here.length) {
        const { code, said } = await pq(['moved', w.address, String(here[0]), String(here.at(-1))], {});
        stuck ||= code !== 0;
        change(w => take(w, said, last));
        for (const [, n] of said.matchAll(/^that is all of ledger (\d+)$/gm)) taken.add(+n);
      }
      change(w => {
        let n = w.read.ledger;
        while (seen.has(n + 1) && (taken.has(n + 1) || !here.includes(n + 1)) && !w.items.some(x => x.state === 'sent' && x.ledger === n + 1)) n++;
        read(w, n);
      });
    }
    stuck ||= !await swapped();
    if (Date.now() > nextTokens) { nextTokens = Date.now() + 60000; await Promise.all([lookAgain(last), count(last).catch(() => {})]); } // most of the time, there is no newer state yet
    trouble = false;
  } catch { trouble = stuck = true; }
  pause = stuck ? Math.min(2 * pause, 60000) : PAUSE;
  next = soon ? 0 : Date.now() + pause;
  looking = false;
  show();
}

// ---- what is on the screen -----------------------------------------------------------------------

let all = false;
function show() {
  if (!doubt) try { return draw(); } catch (e) {
    if (!localStorage.length) throw e;
    doubt = ['This page can’t show your wallet.', 'Something it has kept about it is damaged, or the page has a mistake. The money isn’t affected. If trying again doesn’t help, copy the secret key, remove the wallet and open it again with that key.'];
  }
  for (const id of ['start', 'setup', 'wallet']) $(id).hidden = true;
  document.documentElement.className = '';
  $('doubt').hidden = false;
  [$('doubt-what').textContent, $('doubt-why').textContent] = doubt;
  if (!$('doubt').contains($('this-key'))) $('doubt').append($('this-key'));
}
function draw() {
  const w = load(), where = !w ? 'start' : w.made ? 'wallet' : 'setup';
  for (const id of ['start', 'setup', 'wallet']) $(id).hidden = id !== where;
  $('watch').hidden = where === 'start';
  document.documentElement.className = where === 'wallet' ? '' : 'yellow';
  if (where === 'setup') {
    const at = w.funded.payer && w.funded.address ? 2 : 1, stopped = !$('again').hidden;
    [...$('steps').children].forEach((li, i) => { li.className = i < at ? 'done' : i === at && !stopped ? 'now' : ''; li.setAttribute('aria-current', i === at ? 'step' : 'false'); });
  }
  if (where !== 'wallet') return;
  const has = number(balance(w));
  $('balance').textContent = has;
  $('also').hidden = !w.tokens.length; $('also').firstChild.textContent = `and ${w.tokens.map(t => sum(balance(w, t), t)).join(', ')}`;
  $('which').hidden = !w.tokens.length;
  const choices = [XLM, ...w.tokens].map(t => new Option(t.label, t.id ?? '')), what = $('what').value;
  if (choices.map(o => o.text).join() !== [...$('what').options].map(o => o.text).join()) {
    $('what').replaceChildren(...choices);
    if (choices.some(o => o.value === what)) $('what').value = what; else { $('what').value = $('amount').value = ''; label(); } // it was meant for a token that is gone
  }
  const t = chosen();
  $('available').textContent = sum(balance(w, t), t);
  $('unit').textContent = t.name; $('unit').parentNode.style.setProperty('--unit', t.name.length);
  $('faucet').hidden = !!t.id?.includes(':'); // it only takes assets that it has asked for
  $('usdc').hidden = $('like-usdc').hidden = w.tokens.some(t => t.id === USDC);
  $('balance').parentNode.style.setProperty('--digits', Math.max(5, has.length));
  $('checked').textContent = trouble ? 'Can’t check for new money right now. Trying again.'
    : `${w.items.some(x => x.kind === 'made') ? '' : 'What this wallet had when you opened it here is according to Stellar’s archive. '}Money sent to you usually shows up within 30 seconds.`;
  $('address').textContent = w.address;
  $('contract').href = `${EXPLORER}contract/${w.address}`;
  const added = w.items.find(x => x.kind === 'key'), busy = added?.state === 'sending' || added?.state === 'sent';
  const alone = !added && w.items.some(x => x.kind === 'made'); // this browser made the wallet and has not added a backup
  $('backup-idle').hidden = !!backup; $('backup-new').hidden = !backup;
  if ($('new-key').backup !== backup) { // it stays as it is while nothing about it changes, so that a button in it does too
    const [secret, address] = backup?.text.split(/\s+/) ?? [];
    $('new-key').replaceChildren(...!backup ? [] : backup.whole ? [backup.text] : ['Secret key  ', chip(secret), '\nWallet      ', chip(address)]);
    $('new-key').className = backup?.whole ? 'whole' : ''; $('new-key').backup = backup;
  }
  $('add-key').disabled = $('drop-key').disabled = adding;
  $('add-key').textContent = adding ? 'Adding it…' : 'I’ve saved it, add it';
  $('make-key').disabled = busy || adding;
  $('make-key').textContent = added?.state === 'confirmed' ? 'Replace it' : 'Make one';
  $('backup-use').hidden = added?.state !== 'confirmed';
  $('backup-about').textContent = busy ? 'Adding it. This usually takes about 10 seconds.' : added?.state === 'confirmed' ? 'Added.'
    : added?.state === 'unknown' ? 'This page can’t tell whether the last one was added, so please make another.' : added ? 'The last one wasn’t added. You can make another.'
    : alone ? 'No backup key was added here. Without one, losing this key loses the money. A backup key opens the wallet too.'
    : 'If you make one, only that key and the one in this browser will open the wallet. Any other key stops working.';
  const keys = w.keys?.count;
  $('count').hidden = !keys;
  if (keys) $('count').textContent = `${keys === 1 ? '1 key opens' : `${keys} keys open`} this wallet. ${keys === 1 ? 'That' : 'They'} last changed around ${time(w.keys.at)}, according to Stellar’s archive, which can be a few minutes behind.${keys > 1 ? ' If that wasn’t you, make a new backup key. That turns off all but the new one and the one in this browser.' : ''}`;
  $('own').hidden = w.tokens.some(t => t.id === 'own');
  $('own-away').hidden = !w.away; $('own-about').hidden = !!w.away;
  $('make-token').disabled = making;
  $('make-token').textContent = w.away ? 'Show' : making ? 'Making it…' : 'Make';
  const tokens = $('token-list').cloneNode();
  tokens.append(...w.tokens.map(t => {
    const li = $('token-item').content.cloneNode(true), a = li.querySelector('a'), [does, ask, remove] = li.querySelectorAll('button'), own = t.id === 'own', busy = own ? making : t.id === USDC && swapping;
    a.textContent = t.label; a.href = `${EXPLORER}contract/${t.at}`;
    li.querySelector('span').textContent = sum(balance(w, t), t);
    does.textContent = own ? (busy ? 'Making 1,000 more…' : 'Make 1,000 more') : busy ? 'Swapping…' : `Swap ${sum(SWAP, XLM)} for USDC`;
    does.dataset.does = own ? 'mint' : 'swap'; remove.dataset.does = 'remove';
    remove.setAttribute('aria-label', `Remove ${t.label} from this list`);
    for (const b of [does, remove]) { b.dataset.token = t.id; if (busy) b.setAttribute('aria-disabled', 'true'); } // not disabled, or it would lose the focus
    if (t.id !== USDC) { ask.remove(); if (!own) does.remove(); }
    return li;
  }));
  if (!tokens.isEqualNode($('token-list'))) {
    const { does, token } = document.activeElement?.dataset ?? {};
    $('token-list').replaceChildren(...tokens.childNodes);
    if (token) [...$('token-list').querySelectorAll('button')].find(b => b.dataset.token === token && b.dataset.does === does)?.focus({ preventScroll: true });
  }
  $('nothing').hidden = w.items.length > 0;
  $('more').hidden = all || w.items.length <= 6;
  $('more').textContent = `Show all ${w.items.length}`;
  const list = $('items').cloneNode();
  list.append(...w.items.slice(0, all ? undefined : 6).map(x => {
    const li = $('item').content.cloneNode(true), a = li.querySelector('a'), state = li.querySelector('.state'), n = BigInt(x.amount ?? 0);
    a.textContent = { sent: x.swap ? (x.state === 'confirmed' ? 'Swapped for USDC' : 'Swap for USDC') : `Sent to ${short(x.to ?? '')}`, faucet: 'From the test faucet', made: 'Wallet created', key: x.state === 'confirmed' ? 'Backup key added' : 'New backup key', received: x.token ? 'Received for XLM' : x.from ? `Received from ${short(x.from)}` : 'Received', elsewhere: 'Sent from somewhere else', token: x.state === 'confirmed' ? 'Your token made' : 'Your token', mint: 'More of your token' }[x.kind];
    if (x.hash && (x.ledger || x.state === 'unknown')) a.href = `${EXPLORER}tx/${x.hash}`;
    const t = x.token ? unit(x.token) : XLM, size = n > 0n ? n : -n;
    if (n) li.querySelector('.what span').textContent = (n > 0n ? '+' : '−') + sum(size, t);
    state.className = `state ${x.state}`;
    state.textContent = {
      sending: 'Sending…', pending: 'Checking that it went through…', sent: 'Sent. Checking that it went through…', confirmed: `${time(x.at)}, ${x.told ? 'according to Stellar’s archive' : 'confirmed'}`, lost: 'Interrupted. In about a minute, this will say whether it went through.',
      unknown: `Interrupted. This page can’t tell whether it ${x.kind === 'key' ? 'was added' : 'went through'}. The link above may tell you.`,
      failed: !x.hash ? 'Interrupted before it was sent.' : `Didn’t go through${x.told ? ', according to Stellar’s archive' : ''}.${x.swap ? ` ${sum(SWAP, XLM)} may be worth less than ${sum(LEAST, unit(USDC))} on Soroswap now, or this browser’s key may have been replaced.` : x.token?.includes(':') && /^[GM]/.test(x.to) ? ` An account only gets ${t.name} if it has added it before.` : !x.token && /^[GM]/.test(x.to) && n > -10000000n ? ' An address that nobody has used yet needs at least 1 XLM.' : ' This browser’s key may have been replaced, and then it no longer works.'}`,
    }[x.state];
    return li;
  }));
  if (!list.isEqualNode($('items'))) $('items').replaceChildren(...list.childNodes); // or a link could lose the focus
}
$('more').onclick = () => { all = true; show(); };
$('token-list').onclick = e => {
  const { does, token } = e.target.dataset;
  if (!does || e.target.ariaDisabled) return;
  if (does === 'mint') return make(mint)();
  if (does === 'swap') return swap();
  change(w => { w.tokens = w.tokens.filter(t => t.id !== token); if (token === 'own') w.away = true; }); // what it has of it stays in the wallet
  if (token === USDC) $('swap-said').textContent = '';
  if (document.activeElement === document.body) $('other').firstElementChild.focus({ preventScroll: true });
};
$('about-swap').onbeforetoggle = e => { // below the ? that opens it, and inside the window
  const at = $('token-list').querySelector('.ask')?.getBoundingClientRect(), { style } = $('about-swap');
  if (e.newState !== 'open' || !at) return;
  style.left = `${Math.max(20, Math.min(at.left - 40, document.documentElement.clientWidth - 320)) + scrollX}px`; style.top = `${at.bottom + 10 + scrollY}px`;
};
for (const b of document.querySelectorAll('[data-copy]')) {
  const text = b.textContent;
  b.onclick = async () => {
    try { await navigator.clipboard.writeText({ ...load(), backup: backup?.text, log: log.join('\n') }[b.dataset.copy]); b.textContent = 'Copied'; } catch { b.textContent = 'Couldn’t copy'; if (b.dataset.copy === 'backup') whole(); }
    setTimeout(() => { b.textContent = text; }, 2000);
  };
}
const sure = on => { $('sure').hidden = !on; $('remove').hidden = on; $(on ? 'keep' : 'remove').focus(); };
$('remove').onclick = () => sure(true);
$('keep').onclick = () => sure(false);
$('really').onclick = fresh;
$('reload').onclick = restart;

addEventListener('storage', e => { // another tab changed something, or removed the wallet, or makes one. If that fails there, this tab goes on with it
  if (!e.key) return restart();
  show();
  if (!e.oldValue) setup();
});
document.addEventListener('visibilitychange', refresh);
setInterval(() => { if (Date.now() >= next) refresh(); }, 250);
show();
navigator.storage?.persist?.().then(kept => { $('fleeting').hidden = kept; }).catch(() => {}); // unless the browser promises to keep the key, the page says that it may not
// The wallet's address and its token's follow from the key and the contracts. If only the token's changed, drop the old one from the view;
// if the wallet's changed, stop and let the owner copy or remove the key.
const kept = load();
if (kept) {
  const { code, said } = await pq(['address', 'key', 'own'], keyFile(kept.secret));
  const [, own, address] = !code && said.match(/^token   (C\w{55})\nwallet  (C\w{55})$/m) || [];
  if (address && address !== kept.address) stop('This key now has another wallet.', 'Wallets have new addresses, usually because Stellar has cleared its test network. Copy the secret key if you still need it, then remove this wallet to start over.');
  else if (own && own !== kept.own) change(w => {
    if (w.address !== kept.address) return;
    w.own = own; delete w.away;
    w.tokens = w.tokens.filter(t => t.id !== 'own');
    w.items = w.items.filter(x => x.token !== 'own' && x.kind !== 'token');
  });
}
// A payment that no tab is working on any more was cut short. Without a hash it was never sent.
navigator.locks.request(NAME, { ifAvailable: true }, lock => {
  if (lock) change(w => {
    for (const x of w.items) if (x.state === 'sending' || (x.state === 'sent' && !x.header)) { if (x.hash) cut(x); else x.state = 'failed'; }
  });
}).then(() => { if (!doubt && load()) return load().made ? keep() : setup(); });
refresh();

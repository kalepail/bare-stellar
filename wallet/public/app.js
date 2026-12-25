// The page. Everything it does with the network is one command of the program in pq/, which runs in a web worker (run.js).
const $ = id => document.getElementById(id);
const NAME = 'bare-wallet', FAUCET = 'GAIH3ULLFQ4DGSECF2AR555KZ4KNDGEKN4AFI4SU2M7B43MGK3QJZNSR', EXPLORER = 'https://stellar.expert/explorer/testnet/';
const LEDGER_MS = 5000;

// ---- the program -------------------------------------------------------------------------------

const program = new Worker('run.js', { type: 'module' }), running = new Map(), log = []; // log: what each command said, by its number
const working = new Set(); // items whose own command is still proving what came of them
program.onmessage = ({ data: { id, said, code, disk } }) => {
  const r = running.get(id);
  if (said === undefined) { running.delete(id); return r.done({ code, disk, said: r.said }); }
  r.said += said; log[id] += said;
  $('log').textContent = log.join('\n');
  r.hear?.(r.said);
};
// Runs a command to its end. hear gets everything it has said so far, whenever it says more.
const pq = (args, disk, hear) => new Promise(done => {
  const id = log.push(`$ pq ${args.join(' ')}\n`) - 1;
  running.set(id, { said: '', done, hear });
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
const proven = said => /^succeeded,/m.test(said) ? 'confirmed' : /^failed,/m.test(said) ? 'failed' : null;

// ---- what is kept in this browser ----------------------------------------------------------------

// secret: what is in the key file, so the secret key, and for a backup key a second line with the wallet's address
// address (the wallet), payer (the account for fees), made (it is on the network), paid (the ledger until which it can pay, see keep),
// funded (by the faucet), tried (hash of the first try to make it: if setting up was cut short, a later one fails because that one worked)
// read: { ledger, stroops }: what the wallet had after that ledger. All that happened later is in items
// asked: the ledger of the archive's last answer. The next one says what changed since then, also if the hints left something out
// items: { id, kind, to, from, amount, at, state, hash, until, ledger, header, line, told }, newest first. amount is in stroops, less than
// 0 if sent. line: which proven transfer it is. told: not proven here, it follows from the archive's answer. A change of keys has no
// amount, and if it was cut short, nothing here can say whether it counts, so its state is then unknown
// This is a demo that only goes forward. Whatever does not fit this page, this contract or this network is thrown away.
const load = () => JSON.parse(localStorage.getItem(NAME));
const fresh = () => { sending = ''; adding = false; localStorage.clear(); location.reload(); };
const save = w => { localStorage.setItem(NAME, JSON.stringify(w)); show(); };
const change = f => { const w = load(); if (w) { f(w); save(w); } };
const total = items => items.reduce((sum, x) => sum + BigInt(x.amount ?? 0), 0n);
const counts = x => x.state === 'sent' || x.state === 'confirmed';
const balance = w => BigInt(w.read.stroops) + total(w.items.filter(x => counts(x) && (x.ledger ?? Infinity) > w.read.ledger));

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
      const known = same.find(x => x.hash === hash) ?? same.find(x => x.kind === 'faucet' || (x.to === who && x.state !== 'confirmed' && ledger <= x.until));
      if (known) Object.assign(known, { line, hash, ledger, state: 'confirmed' });
      else w.items.push({ id: line, line, kind, [kind === 'sent' ? 'to' : 'from']: who, amount, hash, ledger, state: 'confirmed', at: Date.now() - (last - ledger) * LEDGER_MS });
    }
    lines = [];
  }
  w.items.sort((a, b) => b.at - a.at);
}
// Counts everything up to a ledger as read. A payment that was cut short and is not in any ledger it was good for didn't go through.
function read(w, ledger) {
  const stroops = BigInt(w.read.stroops) + total(w.items.filter(x => counts(x) && x.ledger > w.read.ledger && x.ledger <= ledger));
  w.read = { ledger, stroops: String(stroops) };
  for (const x of w.items) if (x.state === 'lost' && x.until <= ledger) x.state = 'failed';
}
// Takes in what the archive says the wallet had, when too much has happened since the last time to go through it all. What this
// browser's payments don't explain came from, or went, elsewhere.
function settle(w, now) {
  if (now.ledger <= w.read.ledger) return;
  const gift = w.items.find(x => x.kind === 'faucet');
  if (gift && now.stroops !== null) gift.ledger ??= now.ledger; // the first money there was
  const had = w.read.stroops;
  const more = () => BigInt(now.stroops ?? had) - BigInt(w.read.stroops), lost = w.items.filter(x => x.state === 'lost' && x.until <= now.ledger);
  read(w, now.ledger);
  for (const x of lost) if (more() === BigInt(x.amount)) { Object.assign(x, { state: 'confirmed', ledger: x.until, told: true }); w.read.stroops = now.stroops; }
  if (more()) {
    for (const x of lost) if (!x.told) x.state = 'unknown'; // it may be part of the difference
    w.items.unshift({ id: now.at, kind: more() > 0n ? 'received' : 'elsewhere', amount: String(more()), at: now.at, state: 'confirmed', ledger: now.ledger, told: true });
  }
  w.read.stroops = String(now.stroops ?? had);
  w.asked = now.ledger;
}

// ---- addresses and amounts -----------------------------------------------------------------------

// 'G', 'C' or 'S' if s is a whole one without a typing mistake.
function kindOf(s) {
  if (!/^[A-Z2-7]{56}$/.test(s)) return null;
  const bits = [...s].map(c => 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'.indexOf(c).toString(2).padStart(5, '0')).join('');
  const b = bits.match(/.{8}/g).map(x => parseInt(x, 2));
  let sum = 0;
  for (const x of b.slice(0, 33)) { sum ^= x << 8; for (let i = 8; i--;) sum = (sum << 1 ^ (sum & 0x8000 ? 0x1021 : 0)) & 0xffff; }
  return sum === (b[33] | b[34] << 8) ? { 48: 'G', 16: 'C', 144: 'S' }[b[0]] ?? null : null;
}
function stroopsOf(s) {
  const m = s.trim().replace(/^(\d*),(\d{1,2}|\d{4,7})$/, '$1.$2').match(/^(\d*)\.?(\d*)$/);
  return m && m[1] + m[2] && m[1].length < 13 && m[2].length <= 7 ? BigInt(m[1] + m[2].padEnd(7, '0')) : null;
}
const plain = n => `${n / 10000000n}.${String(n % 10000000n).padStart(7, '0')}`.replace(/\.?0+$/, '');
const xlm = n => plain(n).replace(/^\d+/, d => BigInt(d).toLocaleString('en-US'));
const short = a => `${a.slice(0, 4)}…${a.slice(-4)}`;
function time(at) {
  const d = new Date(at), today = d.toDateString() === new Date().toDateString();
  return d.toLocaleString([], { ...!today && { month: 'short', day: 'numeric' }, hour: 'numeric', minute: '2-digit' });
}

// ---- making a wallet -----------------------------------------------------------------------------

const unreachable = 'Can’t reach Stellar’s test network. Please check your connection and your device’s clock, then try again.';
async function ask(path) {
  const r = await fetch(path);
  if (!r.ok) throw new Error(path);
  return r.json();
}
// The wallet's money in the newest state of the ledger in the archive, up to 6 minutes old, or null if it has not changed after
// the ledger since.
const look = (address, since) => ask(`/balance/${address}/${since}`);
// The newest 100 ledgers, and for each one the start of the address of every wallet it touched. Only a hint where to look.
const newest = async () => new Map(Object.entries(await ask('/ledgers')).map(([n, names]) => [+n, names]));
const touches = (names, address) => names.includes(address.slice(0, 8));
async function open(secret, disk = keyFile(secret)) {
  const [, payer, address] = (await pq(['address', 'key'], disk)).said.match(/^account (G\w{55})\nkey     X\w{55}\nwallet  (C\w{55})$/m);
  return { secret, payer, address, items: [], funded: {} };
}
$('create').onclick = async () => {
  $('create').disabled = true; $('create-error').textContent = '';
  try {
    const { disk } = await pq(['keygen', 'key'], {}), w = await open(new TextDecoder().decode(disk.key).trim());
    save({ ...w, read: { ledger: Math.max(...(await newest()).keys()), stroops: '0' } }); // nobody can have paid a new key yet
    setup();
  } catch { $('create-error').textContent = unreachable; show(); }
  $('create').disabled = false;
};
async function gift(address, tries = 3) {
  const r = await fetch(`https://friendbot.stellar.org/?addr=${address}`).catch(() => null);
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
    if (who === 'address') w.items.unshift({ id: 1, kind: 'faucet', amount: '100000000000', at: Date.now(), state: 'confirmed' });
  });
}
const setup = () => navigator.locks.request(NAME, async () => { // one browser tab at a time
  if (load()?.made !== undefined) return;
  $('setup-error').textContent = ''; $('again').hidden = true;
  try {
    await Promise.all(['payer', 'address'].filter(who => !load().funded[who]).map(fund));
  } catch { return failed('The test faucet isn’t answering. Please try again in a minute.'); }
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
  if (!made) return failed(unreachable);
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
$('again').onclick = () => { localStorage.clear(); $('setup-error').textContent = ''; $('again').hidden = true; $('create').onclick(); };

$('have').onclick = () => { $('choose').hidden = true; $('restore').hidden = false; $('secret').focus(); };
$('back').onclick = () => { $('choose').hidden = false; $('restore').hidden = true; $('have').focus(); };
$('restore').onsubmit = async e => {
  e.preventDefault();
  const text = $('secret').value.replace(/\s/g, ''), key = text.slice(0, 56), at = text.slice(56); // the field drops the end of a line
  if (kindOf(key) !== 'S' || (at && kindOf(at) !== 'C')) return wrong('secret', 'That isn’t a complete key. A secret key starts with S and has 56 characters. A backup key has 112.');
  wrong('secret', '');
  $('open').disabled = true; $('open').textContent = 'Looking for your wallet…';
  try {
    const w = await open(at ? `${key}\n${at}` : key), read = await look(w.address, 0);
    if (read.stroops === null && [...(await newest()).values()].some(names => touches(names, w.address))) read.stroops = '0'; // it is newer than that
    if (read.stroops === null) wrong('secret', 'There’s no wallet for this key. If it’s a backup key, please paste all of it. Otherwise, you can create a new wallet.');
    else { if (at) await gift(w.payer); save({ ...w, read, made: true }); refresh(); keep(); $('secret').value = ''; $('back').onclick(); scrollTo(0, 0); }
  } catch { wrong('secret', unreachable); }
  $('open').disabled = false; $('open').textContent = 'Open wallet';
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
    : /^M[A-Z2-7]{68}$/.test(to) ? 'This wallet can’t send to M… addresses. Ask for one that starts with G or C.'
    : !kind ? 'That isn’t a complete address. Check for missing or wrong characters.' : to === load().address ? 'That is this wallet’s own address.' : '';
}
function checkAmount() {
  const n = stroopsOf($('amount').value), most = balance(load());
  return n === null ? 'Enter an amount like 5 or 2.50, without commas.' : n === 0n ? 'Enter an amount above 0.' : n > most ? `That’s more than the ${xlm(most)} XLM you have.` : '';
}
$('faucet').onclick = () => { $('to').value = FAUCET; wrong('to', ''); $('amount').focus(); };
$('all').onclick = () => { $('amount').value = plain(balance(load())); wrong('amount', ''); label(); $('amount').focus(); };
$('to').onkeydown = e => { if (e.key === 'Enter') { e.preventDefault(); $('amount').focus(); } };
$('to').onblur = () => { if ($('to').value && !checkTo()) wrong('to', ''); };
$('amount').oninput = () => { if ($('amount').hasAttribute('aria-invalid')) wrong('amount', ''); label(); };
$('to').oninput = () => { if ($('to').hasAttribute('aria-invalid')) wrong('to', ''); };
let sending = '';
function label() {
  const n = stroopsOf($('amount').value);
  $('go').textContent = sending || (n ? `Send ${xlm(n)} XLM` : 'Send');
  $('go').disabled = !!sending;
}
$('send').onsubmit = async e => {
  e.preventDefault();
  if (sending) return;
  $('said').textContent = '';
  const badAmount = checkAmount(), badTo = checkTo(); // the first wrong field gets the focus
  wrong('amount', badAmount);
  if (!wrong('to', badTo) || badAmount) return;
  const to = $('to').value, n = stroopsOf($('amount').value);
  sending = 'Connecting…'; label();
  const said = await navigator.locks.request(NAME, () => send({ kind: 'sent', to, amount: String(-n) }, ['pay', 'key', to, String(n)],
    `Sent ${xlm(n)} XLM to ${short(to)}.`, 'You sent exactly this a moment ago, so it wasn’t sent again. To repeat it, wait about a minute.'));
  sending = '';
  if (said.ok) { $('to').value = $('amount').value = ''; }
  $('said').textContent = said.text;
  label();
};
// What came of an item, proven.
function became(id, state) {
  const w = load(), x = w?.items.find(x => x.id === id);
  if (!x || !state) return;
  if (x.kind === 'made' && state === 'failed') { if (x.hash === w.tried) return fresh(); state = 'confirmed'; }
  x.state = state;
  save(w);
  if (x.kind === 'sent' && state === 'failed') $('said').textContent = 'That payment didn’t go through.';
}
const cut = x => { x.state = x.kind === 'key' ? 'unknown' : 'lost'; }; // nobody is working on it any more
// Runs a command that spends or changes something, and lists it in Activity. Resolves when it is in a ledger, or never will be. The
// program goes on until it has proven what came of it. twice: what to say if it was sent already.
const send = (item, args, sent, twice) => new Promise(done => {
  const id = Date.now(), { secret } = load();
  const set = fields => change(w => { const x = w.items.find(x => x.id === id); if (x && x.state !== 'confirmed') Object.assign(x, fields); });
  const drop = why => { change(w => { w.items = w.items.filter(x => x.id !== id); }); done({ text: why }); };
  let hash, ledger;
  working.add(id);
  change(w => w.items.unshift({ id, ...item, at: id, state: 'sending' }));
  pq(args, keyFile(secret), said => {
    const now = outcome(said);
    if (/already included/.test(said)) return drop(twice);
    if (now.hash !== hash) { // kept before it is sent. The program sends another one only if this one can no longer count
      ({ hash } = now); ledger = undefined;
      set({ state: 'sending', ledger, header: undefined, ...now });
      if (sending) { sending = 'Sending…'; label(); }
    }
    if (now.ledger && !ledger) {
      ledger = now.ledger;
      set({ ...now, state: 'sent', at: Date.now() });
      done({ ok: true, text: sent });
    } else if (now.header) set({ header: now.header });
    became(id, proven(said));
  }).then(({ code, said }) => {
    working.delete(id);
    if (outcome(said).header || /already included/.test(said)) return;
    if (!outcome(said).hash) drop(`${unreachable} Nothing was sent.`);
    else if (!ledger && code === 1) drop('Stellar’s test network didn’t accept this, so nothing has changed. You can try again.');
    else { change(w => { const x = w.items.find(x => x.id === id); if (x) cut(x); }); done({ ok: true, text: 'The connection broke while sending. Activity will show whether it went through.' }); }
  });
});
addEventListener('beforeunload', e => { if (sending || adding) e.preventDefault(); });

// ---- a backup key --------------------------------------------------------------------------------

// The wallet obeys the key in this browser and one more. Adding one turns off every other. It is never stored here, only shown until
// it is added.
let backup = null, adding = false;
$('make-key').onclick = async () => {
  $('backup-error').textContent = '';
  const { disk, said } = await pq(['keygen', 'new', load().address], {}), key = said.match(/^key     (X\w{55})$/m)?.[1];
  if (!key) { $('backup-error').textContent = unreachable; return; }
  backup = { text: new TextDecoder().decode(disk.new).trim(), key };
  show(); $('new-key').focus();
};
$('drop-key').onclick = () => { backup = null; show(); $('make-key').focus(); };
$('add-key').onclick = async () => {
  $('backup-error').textContent = '';
  adding = true; show();
  const said = await navigator.locks.request(NAME, () => send({ kind: 'key' }, ['allow', 'key', backup.key], '', 'The keys were changed a moment ago. Please wait about a minute, then try again.'));
  adding = false;
  if (said.ok) backup = null;
  $('backup-error').textContent = said.ok ? '' : said.text;
  show();
};

// ---- finding out what happened -------------------------------------------------------------------

const taken = new Set(); // ledgers whose transfers are taken in, though an earlier one is still missing
const PAUSE = 2000; // between two looks. While something is wrong it doubles each time, up to a minute
let trouble = false, looking = false, pause = PAUSE, next = 0;
async function refresh() {
  if (looking || !load()?.made || document.hidden) return;
  looking = true;
  let stuck = false, soon = false;
  try {
    // A payment is proven by the command that sent it, unless the page was closed or the ledger's file came late.
    for (const x of load().items) if (x.state === 'sent' && x.header && !working.has(x.id)) {
      const state = proven((await pq(['result', String(x.ledger), x.header, x.hash], {})).said);
      became(x.id, state);
      stuck ||= !state;
    }
    const seen = await newest(), w = load(), first = Math.min(...seen.keys()), last = Math.max(...seen.keys());
    if (last < w.read.ledger - 1000) return fresh(); // Stellar has cleared its test network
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
    trouble = false;
  } catch { trouble = stuck = true; }
  pause = stuck ? Math.min(2 * pause, 60000) : PAUSE;
  next = soon ? 0 : Date.now() + pause;
  looking = false;
  show();
}

// ---- what is on the screen -----------------------------------------------------------------------

let all = false;
function show() { try { draw(); } catch (e) { if (!localStorage.length) throw e; fresh(); } }
function draw() {
  const w = load(), where = !w ? 'start' : w.made ? 'wallet' : 'setup';
  for (const id of ['start', 'setup', 'wallet']) $(id).hidden = id !== where;
  document.documentElement.className = where === 'wallet' ? '' : 'yellow';
  if (where === 'setup') {
    const at = w.funded.payer && w.funded.address ? 2 : 1, stopped = !$('again').hidden;
    [...$('steps').children].forEach((li, i) => { li.className = i < at ? 'done' : i === at && !stopped ? 'now' : ''; li.setAttribute('aria-current', i === at ? 'step' : 'false'); });
  }
  if (where !== 'wallet') return;
  const has = xlm(balance(w));
  $('balance').textContent = $('available').textContent = has;
  $('balance').parentNode.style.setProperty('--digits', Math.max(5, has.length));
  $('checked').textContent = trouble ? 'Can’t check for new money right now. Trying again.' : 'Money sent to you usually shows up within 30 seconds.';
  $('address').textContent = w.address;
  $('contract').href = `${EXPLORER}contract/${w.address}`;
  const added = w.items.find(x => x.kind === 'key'), busy = added?.state === 'sending' || added?.state === 'sent';
  const alone = !added && w.items.some(x => x.kind === 'made'); // this browser made the wallet, so no other key counts yet
  $('others').hidden = alone;
  $('backup-idle').hidden = !!backup; $('backup-new').hidden = !backup;
  $('new-key').textContent = backup?.text ?? '';
  $('add-key').disabled = $('drop-key').disabled = adding;
  $('add-key').textContent = adding ? 'Adding it…' : 'I’ve saved it, add it';
  $('make-key').disabled = busy;
  $('make-key').textContent = added?.state === 'confirmed' ? 'Replace it' : 'Make a backup key';
  $('backup-use').hidden = added?.state !== 'confirmed';
  $('backup-about').textContent = busy ? 'Adding it. This usually takes about 10 seconds.' : added?.state === 'confirmed' ? `Added, ${time(added.at)}.`
    : added?.state === 'unknown' ? 'This page can’t tell whether the last one was added, so please make another.' : added ? 'The last one wasn’t added. You can make another.'
    : alone ? 'This wallet has only one key. If you lose it, you lose the money. A backup key opens the wallet too.'
    : 'If you make one, only that key and the one in this browser will open the wallet. Any other key stops working.';
  $('nothing').hidden = w.items.length > 0;
  $('more').hidden = all || w.items.length <= 6;
  $('more').textContent = `Show all ${w.items.length}`;
  const list = $('items').cloneNode();
  list.append(...w.items.slice(0, all ? undefined : 6).map(x => {
    const li = $('item').content.cloneNode(true), a = li.querySelector('a'), state = li.querySelector('.state'), n = BigInt(x.amount ?? 0);
    a.textContent = { sent: `Sent to ${short(x.to ?? '')}`, faucet: 'From the test faucet', made: 'Wallet created', key: x.state === 'confirmed' ? 'Backup key added' : 'New backup key', received: x.from ? `Received from ${short(x.from)}` : 'Received', elsewhere: 'Sent from somewhere else' }[x.kind];
    if (x.hash && x.ledger) a.href = `${EXPLORER}tx/${x.hash}`;
    if (n) li.querySelector('.what span').textContent = n > 0n ? `+${xlm(n)}` : `−${xlm(-n)}`;
    state.className = `state ${x.state}`;
    state.textContent = {
      sending: 'Sending…', sent: 'Sent. Checking that it went through…', confirmed: `${x.told ? 'According to Stellar’s archive' : 'Confirmed'}, ${time(x.at)}`, lost: 'Interrupted. In about a minute, this will say whether it went through.',
      unknown: `Interrupted. This page can’t tell whether it ${x.kind === 'key' ? 'was added' : 'went through'}.`,
      failed: !x.hash ? 'Interrupted before it was sent.' : `Didn’t go through.${x.to?.[0] === 'G' && n > -10000000n ? ' An address that nobody has used yet needs at least 1 XLM.' : ' If this key has been replaced, it no longer works.'}`,
    }[x.state];
    return li;
  }));
  if (!list.isEqualNode($('items'))) $('items').replaceChildren(...list.childNodes); // or a link could lose the focus
}
$('more').onclick = () => { all = true; show(); };
for (const b of document.querySelectorAll('[data-copy]')) {
  const text = b.textContent;
  b.onclick = async () => {
    try { await navigator.clipboard.writeText({ ...load(), backup: backup?.text }[b.dataset.copy]); b.textContent = 'Copied'; } catch { b.textContent = 'Couldn’t copy'; }
    setTimeout(() => { b.textContent = text; }, 2000);
  };
}
const sure = on => { $('sure').hidden = !on; $('key-actions').hidden = on; $(on ? 'keep' : 'remove').focus(); };
$('remove').onclick = () => sure(true);
$('keep').onclick = () => sure(false);
$('really').onclick = fresh;

addEventListener('storage', show); // another tab changed something
document.addEventListener('visibilitychange', refresh);
setInterval(() => { if (Date.now() >= next) refresh(); }, 250);
show();
navigator.storage?.persist?.();
// The address follows from the key and the contract. If the program finds another one today, the contract is a new one. (A backup key
// brings its address along, so there it can't tell.)
const kept = load();
if (kept) {
  const { code, said } = await pq(['address', 'key'], keyFile(kept.secret));
  if (code >= 0 && !said.includes(kept.address)) fresh(); // less than 0: the program itself could not be loaded
}
// A payment that no tab is working on any more was cut short. Without a hash it was never sent.
navigator.locks.request(NAME, { ifAvailable: true }, lock => {
  if (lock) change(w => {
    for (const x of w.items) if (x.state === 'sending' || (x.state === 'sent' && !x.header)) { if (x.hash) cut(x); else x.state = 'failed'; }
  });
}).then(() => { if (load()) return load().made ? keep() : setup(); });
refresh();

//! Input sources: directed edge cases, model-biased random, raw arbitrary bytes.
//! Everything here builds ordinary `Input` values the fuzzer itself could reach.
use arbitrary::{Arbitrary, Unstructured};
use soroban_token_fuzzer::addrgen::{AddressGenerator, AddressType};
use soroban_token_fuzzer::input::*;
use soroban_token_fuzzer::util::SmartI128;
use Command::*;

pub const DAY: u32 = 17280;
pub const MAX_TTL: u32 = 6_312_000;
const MAX: i128 = i128::MAX;
const MIN: i128 = i128::MIN;
const ALL: [bool; 3] = [true; 3];

/// Decision source: a PRNG, or libFuzzer's bytes (zeros once they run out).
pub enum Rng<'a> {
    Seed(u64),
    Bytes(&'a [u8]),
}
impl Rng<'_> {
    fn take(b: &mut &[u8], n: usize) -> u64 {
        let k = n.min(b.len());
        let v = b[..k].iter().fold(0, |v, x| v << 8 | *x as u64);
        *b = &b[k..];
        v
    }
    pub fn next(&mut self) -> u64 {
        let s = match self {
            Rng::Bytes(b) => return Self::take(b, 8),
            Rng::Seed(s) => s,
        };
        *s = s.wrapping_add(0x9E37_79B9_7F4A_7C15);
        let mut z = *s;
        z = (z ^ (z >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
        z = (z ^ (z >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
        z ^ (z >> 31)
    }
    pub fn below(&mut self, n: u64) -> u64 {
        match self {
            // One byte per small choice keeps libFuzzer's mutations local.
            Rng::Bytes(b) if n <= 256 => Self::take(b, 1) % n,
            Rng::Bytes(b) if n <= 65536 => Self::take(b, 2) % n,
            _ => self.next() % n,
        }
    }
    fn pick<T: Copy>(&mut self, xs: &[T]) -> T {
        xs[self.below(xs.len() as u64) as usize]
    }
}

fn mint(to: usize, a: i128) -> Command {
    Mint(MintInput { amount: SmartI128(a), to_account_index: to, auths: ALL })
}
fn approve(from: usize, sp: usize, a: i128, exp: u32) -> Command {
    Approve(ApproveInput { amount: SmartI128(a), expiration_ledger: exp, from_account_index: from, spender_account_index: sp, auths: ALL })
}
fn xfer(from: usize, to: usize, a: i128) -> Command {
    Transfer(TransferInput { amount: SmartI128(a), from_account_index: from, to_account_index: to, auths: ALL })
}
fn xfer_from(sp: usize, from: usize, to: usize, a: i128) -> Command {
    TransferFrom(TransferFromInput { amount: SmartI128(a), spender_account_index: sp, from_account_index: from, to_account_index: to, auths: ALL })
}
fn burn(from: usize, a: i128) -> Command {
    Burn(BurnInput { amount: SmartI128(a), from_account_index: from, auths: ALL })
}
fn burn_from(sp: usize, from: usize, a: i128) -> Command {
    BurnFrom(BurnFromInput { amount: SmartI128(a), spender_account_index: sp, from_account_index: from, auths: ALL })
}
fn ap_xfer(from: usize, sp: usize, to: usize, a: i128, exp: u32) -> Command {
    ApproveAndTransferFrom(ApproveAndTransferFromInput { amount: SmartI128(a), expiration_ledger: exp, from_account_index: from, spender_account_index: sp, to_account_index: to, auths: ALL })
}
fn ap_burn(from: usize, sp: usize, a: i128, exp: u32) -> Command {
    ApproveAndBurnFrom(ApproveAndBurnFromInput { amount: SmartI128(a), expiration_ledger: exp, from_account_index: from, spender_account_index: sp, to_account_index: 0, auths: ALL })
}
fn set_auths(c: &mut Command, a: [bool; 3]) {
    match c {
        Mint(i) => i.auths = a,
        Approve(i) => i.auths = a,
        TransferFrom(i) => i.auths = a,
        Transfer(i) => i.auths = a,
        BurnFrom(i) => i.auths = a,
        Burn(i) => i.auths = a,
        ApproveAndTransferFrom(i) => i.auths = a,
        ApproveAndBurnFrom(i) => i.auths = a,
    }
}
fn tx(adv: u32, commands: Vec<Command>) -> Transaction {
    Transaction { commands, advance_ledgers: adv }
}
fn types(mask: u64) -> [AddressType; 3] {
    [0, 1, 2].map(|i| if mask >> i & 1 == 0 { AddressType::Account } else { AddressType::Contract })
}
fn input(seed: u64, mask: u64, transactions: Vec<Transaction>) -> Input {
    Input { address_generator: AddressGenerator { address_seed: seed, address_types: types(mask) }, transactions }
}

/// The hand-written scenarios, by name.
fn scenarios() -> Vec<(String, Vec<Transaction>)> {
    let mut v: Vec<(String, Vec<Transaction>)> = vec![];
    let mut add = |n: &str, t: Vec<Transaction>| v.push((n.to_string(), t));

    add("lifecycle", vec![
        tx(5, vec![mint(0, 1000), xfer(0, 1, 300), approve(1, 2, 200, 100), xfer_from(2, 1, 0, 50), burn_from(2, 1, 50), burn(1, 100)]),
        tx(1, vec![xfer_from(2, 1, 2, 100), burn(2, 100)]),
    ]);
    add("self_transfer", vec![tx(1, vec![mint(0, 100), xfer(0, 0, 100), xfer(0, 0, 1), xfer(0, 0, 101), xfer(0, 0, 0)])]);
    add("self_transfer_max", vec![tx(1, vec![mint(1, MAX), xfer(1, 1, MAX), approve(1, 1, MAX, 50), xfer_from(1, 1, 1, MAX)])]);
    add("self_spender", vec![tx(1, vec![mint(1, 100), approve(1, 1, 60, 50), xfer_from(1, 1, 2, 60), xfer_from(1, 1, 2, 1), xfer_from(1, 1, 1, 0)])]);
    add("spender_is_recipient", vec![tx(1, vec![mint(1, 100), approve(1, 2, 60, 50), xfer_from(2, 1, 2, 60), xfer_from(2, 1, 1, 1)])]);
    add("transfer_from_to_self", vec![tx(1, vec![mint(1, 100), approve(1, 2, 60, 50), xfer_from(2, 1, 1, 60), xfer_from(2, 1, 1, 1)])]);
    add("allowance_direction", vec![tx(1, vec![mint(0, 9), mint(1, 9), approve(0, 1, 5, 50), xfer_from(0, 1, 0, 5), xfer_from(1, 0, 1, 5)])]);
    add("overflow_mint", vec![tx(1, vec![mint(0, MAX), mint(0, 1), mint(0, MAX), mint(0, 0)])]);
    add("overflow_transfer", vec![tx(1, vec![mint(0, MAX), mint(1, MAX), xfer(0, 1, 1), xfer(0, 1, MAX), xfer(1, 0, 1), xfer(0, 2, MAX), xfer(1, 2, 1)])]);
    add("overflow_transfer_from", vec![tx(1, vec![mint(0, MAX), mint(1, 1), approve(0, 2, MAX, 50), xfer_from(2, 0, 1, MAX), xfer_from(2, 0, 1, MAX - 1)])]);
    for (n, a) in [("neg1", -1), ("min", MIN), ("neg_2_64", -(1i128 << 64)), ("neg_2_55", -(1i128 << 55) - 1)] {
        add(&format!("negative_{n}"), vec![tx(1, vec![
            mint(0, 500), mint(1, 500), approve(0, 1, 100, 50),
            mint(0, a), approve(0, 1, a, 50), xfer(0, 1, a), xfer(0, 0, a), xfer_from(1, 0, 2, a), burn(0, a), burn_from(1, 0, a),
            ap_xfer(0, 1, 2, a, 50), ap_burn(0, 1, a, 50),
        ])]);
    }
    add("zero_amounts", vec![tx(1, vec![
        xfer(0, 1, 0), xfer_from(1, 0, 2, 0), burn_from(1, 0, 0), burn(0, 0), mint(0, 0), approve(0, 1, 0, 0), xfer_from(1, 0, 2, 0),
    ])]);
    add("zero_allowance_ttl", vec![
        tx(3, vec![mint(0, 10), approve(0, 1, 5, 40), xfer_from(1, 0, 2, 0), burn_from(1, 0, 0), xfer_from(1, 0, 2, 5), xfer_from(1, 0, 2, 0)]),
        tx(20, vec![approve(0, 1, 5, 30_000), xfer_from(1, 0, 2, 0)]),
        tx(20, vec![xfer_from(1, 0, 2, 0), xfer_from(1, 0, 2, 0)]),
        tx(1, vec![approve(0, 1, 0, 0), xfer_from(1, 0, 2, 0)]),
    ]);
    for miss in 0..3usize {
        let mut a = ALL;
        a[miss] = false;
        let mut c = vec![mint(0, 90), mint(1, 90), mint(2, 90)];
        for f in 0..3 {
            for t in 0..3 {
                c.push(approve(f, t, 20, 90));
            }
        }
        let mut d = vec![];
        for f in 0..3 {
            for t in 0..3 {
                for mut x in [approve(f, t, 9, 90), xfer(f, t, 3), xfer_from(t, f, (f + 1) % 3, 3), burn(f, 1), burn_from(t, f, 1), mint(t, 1)] {
                    set_auths(&mut x, a);
                    d.push(x);
                }
            }
        }
        add(&format!("missing_auth_{miss}"), vec![tx(1, c), tx(1, d)]);
    }
    let mut c = vec![mint(0, 50), approve(0, 1, 20, 90), mint(0, 5), approve(0, 1, 5, 90), xfer(0, 1, 5), xfer_from(1, 0, 2, 5), burn(0, 5), burn_from(1, 0, 5)];
    c[2..].iter_mut().for_each(|x| set_auths(x, [false; 3]));
    add("no_auth_at_all", vec![tx(1, c)]);
    for d in [0u32, 1, 14, 15, 16, 17, 4094, 4095, 4096, DAY] {
        // approve at ledger 10 so that `expiration < now` is expressible
        add(&format!("expiry_plus_{d}"), vec![
            tx(10, vec![mint(0, 100)]),
            tx(d.max(1), vec![approve(0, 1, 50, 10 + d), xfer_from(1, 0, 2, 10)]),
            tx(1, vec![xfer_from(1, 0, 2, 10), burn_from(1, 0, 10)]),
            tx(1, vec![xfer_from(1, 0, 2, 10), approve(0, 1, 7, 10 + d + 50), xfer_from(1, 0, 2, 7)]),
        ]);
    }
    add("expiry_past", vec![tx(10, vec![mint(0, 100)]), tx(1, vec![
        approve(0, 1, 50, 9), xfer_from(1, 0, 2, 10), approve(0, 1, 50, 0), xfer_from(1, 0, 2, 10), approve(0, 1, 0, 9), approve(0, 1, 0, 0),
    ])]);
    add("expiry_past_over_live", vec![tx(10, vec![mint(0, 100), approve(0, 1, 50, 500)]), tx(1, vec![
        approve(0, 1, 40, 3), xfer_from(1, 0, 2, 10), approve(0, 1, 0, 3), xfer_from(1, 0, 2, 1),
    ])]);
    for (n, e) in [("max_ttl", MAX_TTL - 1), ("max_ttl_plus_1", MAX_TTL), ("i32max", i32::MAX as u32), ("u32max", u32::MAX)] {
        add(&format!("expiry_{n}"), vec![tx(1, vec![mint(0, 100), approve(0, 1, 50, e), xfer_from(1, 0, 2, 10)]), tx(DAY, vec![xfer_from(1, 0, 2, 10)]), tx(DAY, vec![xfer_from(1, 0, 2, 10), burn_from(1, 0, 20)])]);
    }
    add("allowance_overwrite", vec![tx(1, vec![
        mint(0, 100), approve(0, 1, 50, 90), approve(0, 1, 10, 80), xfer_from(1, 0, 2, 11), xfer_from(1, 0, 2, 10), approve(0, 1, 5, 99), approve(0, 1, 0, 99), xfer_from(1, 0, 2, 1),
    ])]);
    add("allowance_atomic", vec![tx(1, vec![mint(0, 5), approve(0, 1, 50, 90), xfer_from(1, 0, 2, 6), burn_from(1, 0, 6), xfer_from(1, 0, 2, 5)]), tx(1, vec![mint(0, 45), xfer_from(1, 0, 2, 45)])]);
    add("insufficient", vec![tx(1, vec![xfer(0, 1, 1), burn(0, 1), mint(0, 5), xfer(0, 1, 6), burn(0, 6), xfer(0, 1, 5), burn(0, 1), burn_from(1, 1, 1)])]);
    for k in [54u32, 55, 56, 62, 63, 64, 65, 126] {
        let p = 1i128 << k;
        add(&format!("limb_2_{k}"), vec![
            tx(1, vec![mint(0, p - 1), mint(0, 1), xfer(0, 1, p - 1), mint(1, 1), xfer(1, 0, 1), burn(0, 1), approve(1, 2, p, 90), xfer_from(2, 1, 0, 1), xfer_from(2, 1, 0, p - 2)]),
            tx(1, vec![mint(2, p), xfer(2, 1, p), burn(1, p - 1), burn(1, 1), burn_from(2, 1, 1)]),
        ]);
    }
    add("limb_borrow", vec![tx(1, vec![mint(0, 1 << 64), burn(0, 1), mint(1, (1 << 64) + 5), xfer(1, 2, 6), approve(1, 0, (3 << 64) + 1, 90), xfer_from(0, 1, 2, 2), burn_from(0, 1, u64::MAX as i128 - 9)])]);
    add("composite_commands", vec![tx(1, vec![mint(0, 100), ap_xfer(0, 1, 2, 30, 60), ap_burn(0, 1, 30, 60), ap_xfer(0, 0, 0, 40, 60), ap_xfer(0, 1, 2, 41, 60), ap_burn(2, 2, 30, 60)])]);
    add("idle_40_days", [vec![tx(1, vec![mint(0, 7), mint(1, 1 << 70), approve(1, 0, 9, 200_000)])], vec![tx(DAY, vec![]); 40], vec![tx(1, vec![xfer(0, 1, 7), xfer(1, 2, 1 << 70), xfer_from(0, 1, 2, 1)])]].concat());
    add("hop_boundaries", [4094, 4095, 4096, 8190, 8191, 1, 16, 17].into_iter().map(|a| tx(a, vec![mint(0, 1), xfer(0, 1, 1), approve(1, 2, 1, 100_000), xfer_from(2, 1, 0, 1)])).collect());
    add("empty_then_work", vec![tx(DAY, vec![]), tx(DAY, vec![]), tx(1, vec![mint(2, 5), xfer(2, 0, 5)])]);
    v
}

/// Every scenario for all 8 Account/Contract address combinations.
pub fn directed() -> Vec<(String, Input)> {
    let mut out = vec![];
    for (n, t) in scenarios() {
        for m in 0..8 {
            out.push((format!("d:{n}:{m}"), input(1_000 + m * 7, m, t.clone())));
        }
    }
    let life = scenarios().swap_remove(0).1;
    out.push(("d:seed_min:7".into(), input(10, 7, life.clone())));
    out.push(("d:seed_max:7".into(), input(u64::MAX - 3, 7, life)));
    // Longer than max_entry_ttl (6_312_000 ledgers): nothing survives on one bump.
    let mut t = vec![tx(1, vec![mint(0, 7), mint(1, 9)])];
    t.extend(vec![tx(DAY, vec![]); 370]);
    t.push(tx(1, vec![xfer(0, 1, 7), xfer(1, 2, 16)]));
    out.push(("d:idle_past_max_ttl:5".into(), input(77, 5, t)));
    out
}

/// Random transactions steered by a rough model so calls often succeed or miss by one.
pub fn structured(seed: u64) -> Input {
    model(Rng::Seed(seed))
}

pub fn model(mut r: Rng) -> Input {
    let (mut bal, mut alw) = ([0i128; 3], [[0i128; 3]; 3]);
    let mut now = 0u32;
    let n_tx = 1 + r.below(8);
    let mut txs = vec![];
    for _ in 0..n_tx {
        let mut cs = vec![];
        for _ in 0..r.below(10) {
            let (f, t, s) = (r.below(3) as usize, r.below(3) as usize, r.below(3) as usize);
            let hint = r.pick(&[bal[f], alw[f][s], bal[f] / 2, MAX - bal[t]]);
            let a = match r.below(20) {
                0..=6 => 1 + r.below(1000) as i128,
                7..=10 => hint,
                11 => hint.saturating_add(1),
                12 => hint.saturating_sub(1),
                13 | 14 => 0,
                15 => { let n = -(r.next() as i128); r.pick(&[-1, MIN, n]) }
                16 => r.pick(&[MAX, MAX - 1]),
                17 => (1i128 << r.pick(&[55, 56, 63, 64, 126])) + r.below(3) as i128 - 1,
                _ => (((r.next() as u128) << 64 | r.next() as u128) >> (1 + r.below(127))) as i128,
            };
            let exp = match r.below(12) {
                0..=4 => now.saturating_add(r.below(40) as u32),
                5 | 6 => now.saturating_add(r.below(60_000) as u32),
                7 => now.saturating_sub(1),
                8 => now.saturating_add(MAX_TTL - 1),
                9 => now.saturating_add(MAX_TTL),
                10 => r.pick(&[0, u32::MAX]),
                _ => r.next() as u32,
            };
            let ok = a >= 0;
            let mut c = match r.below(16) {
                0..=3 => { if ok { bal[f] = bal[f].saturating_add(a) } mint(f, a) }
                4 | 5 => { if ok { alw[f][s] = a } approve(f, s, a, exp) }
                6..=8 => { if ok && a <= bal[f] { bal[f] -= a; bal[t] = bal[t].saturating_add(a) } xfer(f, t, a) }
                9 | 10 => { if ok && a <= bal[f] && a <= alw[f][s] { bal[f] -= a; alw[f][s] -= a; bal[t] = bal[t].saturating_add(a) } xfer_from(s, f, t, a) }
                11 => { if ok && a <= bal[f] { bal[f] -= a } burn(f, a) }
                12 | 13 => { if ok && a <= bal[f] && a <= alw[f][s] { bal[f] -= a; alw[f][s] -= a } burn_from(s, f, a) }
                14 => ap_xfer(f, s, t, a, exp),
                _ => ap_burn(f, s, a, exp),
            };
            set_auths(&mut c, [0; 3].map(|_| r.below(12) != 0));
            cs.push(c);
        }
        let adv = match r.below(8) {
            0..=2 => 1 + r.below(20) as u32,
            3 => r.pick(&[4094, 4095, 4096, 8190, 8191]),
            4 => DAY,
            _ => 1 + r.below(DAY as u64) as u32,
        };
        now += adv;
        txs.push(tx(adv, cs));
    }
    if txs.iter().all(|t| t.commands.is_empty()) {
        txs[0].commands.push(mint(0, 1));
    }
    let (s, m) = (10 + r.next() % (u64::MAX - 12), r.below(8));
    input(s, m, txs)
}

/// The distribution libFuzzer starts from: `Input::arbitrary` over random bytes.
pub fn raw(seed: u64) -> Option<Input> {
    let mut r = Rng::Seed(seed ^ 0x5241_57);
    let n = 64 + r.below(4033) as usize;
    let bytes: Vec<u8> = (0..n).map(|_| r.next() as u8).collect();
    Input::arbitrary(&mut Unstructured::new(&bytes)).ok()
}

/// Greedy shrink: drop transactions, then commands, then shorten the waits.
pub fn shrink(mut i: Input, fails: impl Fn(&Input) -> bool) -> Input {
    loop {
        let mut progress = false;
        let mut k = 0;
        while k < i.transactions.len() {
            let mut c = i.clone();
            c.transactions.remove(k);
            if fails(&c) { i = c; progress = true } else { k += 1 }
        }
        for t in 0..i.transactions.len() {
            let mut k = 0;
            while k < i.transactions[t].commands.len() {
                let mut c = i.clone();
                c.transactions[t].commands.remove(k);
                if fails(&c) { i = c; progress = true } else { k += 1 }
            }
            if i.transactions[t].advance_ledgers != 1 {
                let mut c = i.clone();
                c.transactions[t].advance_ledgers = 1;
                if fails(&c) { i = c; progress = true }
            }
        }
        if !progress {
            return i;
        }
    }
}

//! token-fuzz-harness <wasm|native|example> [iters] [options]
use soroban_token_fuzzer::{fuzz_token, Config, Input};
use std::cell::RefCell;
use std::collections::BTreeMap;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering::Relaxed};
use std::sync::Mutex;
use std::time::Instant;
use token_fuzz_harness::{audit, exports, gen, panic_text, preflight, rescue_budget, ExampleOps, Stats, Target};

const USAGE: &str = "usage: token-fuzz-harness <file.wasm|native|example> [iters=2000] [options]
  (the target may also come from TOKEN_WASM_PATH)
  --seed N       base seed for the random stages (default 1)
  --threads N    worker threads (default 6)
  --case ID      replay one case (d:name:mask, s:seed, r:seed) with a backtrace
  --all          keep going after a failure instead of stopping
  --no-audit     skip the checks fuzz_token does not make
env: TOKEN_INIT=auto|none|name:admin,salt,u32:7,str:X   TOKEN_REREGISTER=preserve|replace
     TOKEN_BUDGET=default|unlimited
exit: 0 pass, 1 fuzzer failure, 2 vacuous pass, 3 unusable target";

enum What {
    Native,
    Example,
    Wasm(Target),
}

impl What {
    fn config(&self, s: Option<Rc<RefCell<Stats>>>) -> Config {
        match self {
            What::Native => Config::native(),
            What::Example => Config::contract(ExampleOps),
            What::Wasm(t) => t.config(s),
        }
    }
}

thread_local!(static AT: RefCell<Option<String>> = const { RefCell::new(None) });

/// Err(location + message) if fuzz_token panicked.
fn run(w: &What, i: &Input, s: Option<Rc<RefCell<Stats>>>) -> Result<(), String> {
    AT.with(|a| *a.borrow_mut() = None);
    catch_unwind(AssertUnwindSafe(|| fuzz_token(w.config(s), i.clone()))).map(|_| ()).map_err(|p| {
        let at = AT.with(|a| a.borrow_mut().take()).unwrap_or_default();
        format!("{at}: {}", panic_text(&p))
    })
}

fn by_id(id: &str) -> Option<Input> {
    match id.split_once(':')? {
        ("d", _) => gen::directed().into_iter().find(|(n, _)| n == id).map(|x| x.1),
        ("s", n) => Some(gen::structured(n.parse().ok()?)),
        ("r", n) => gen::raw(n.parse().ok()?),
        _ => None,
    }
}

/// Drop the host's event log and backtrace; `--case` prints them in full.
fn brief(e: &str) -> String {
    e.lines().take_while(|l| !l.starts_with("Event log")).collect::<Vec<_>>().join(" ").trim().to_string()
}

fn die(code: i32, m: String) -> ! {
    eprintln!("{m}");
    std::process::exit(code)
}

fn main() {
    let (mut pos, mut seed, mut threads, mut case) = (vec![], 1u64, 6usize, None);
    let (mut all, mut do_audit) = (false, true);
    let mut args = std::env::args().skip(1);
    while let Some(a) = args.next() {
        let mut val = || args.next().unwrap_or_else(|| die(3, USAGE.into()));
        match a.as_str() {
            "--seed" => seed = val().parse().unwrap_or_else(|_| die(3, USAGE.into())),
            "--threads" => threads = val().parse().unwrap_or_else(|_| die(3, USAGE.into())),
            "--case" => case = Some(val()),
            "--all" => all = true,
            "--no-audit" => do_audit = false,
            s if s.starts_with('-') => die(3, USAGE.into()),
            _ => pos.push(a),
        }
    }
    // `<iters>` alone is allowed when the path comes from the environment.
    if let Ok(p) = std::env::var("TOKEN_WASM_PATH") {
        if pos.first().map_or(true, |a| a.parse::<u64>().is_ok()) {
            pos.insert(0, p);
        }
    }
    let Some(name) = pos.first().cloned() else { die(3, USAGE.into()) };
    let iters: u64 = pos.get(1).map_or(2000, |s| s.parse().unwrap_or_else(|_| die(3, USAGE.into())));

    std::panic::set_hook(Box::new(|i| {
        let l = i.location().map(|l| {
            let f = l.file();
            let f = f.find("soroban-").map_or(f, |k| &f[k..]);
            format!("{f}:{}", l.line())
        });
        AT.with(|a| *a.borrow_mut() = l);
        rescue_budget();
        if std::env::var_os("RUST_BACKTRACE").is_some() {
            eprintln!("{i}\n{}", std::backtrace::Backtrace::force_capture());
        }
    }));

    let load = || match name.as_str() {
        "native" => What::Native,
        "example" => What::Example,
        p => What::Wasm(Target::from_path(p).unwrap_or_else(|e| die(3, format!("UNUSABLE: {e}")))),
    };
    let what = load();
    println!("target    {name}");
    if let What::Wasm(t) = &what {
        println!("size      {} bytes, {} function exports", t.wasm.len(), exports(&t.wasm).unwrap().len());
        let b = if t.unlimited_budget { "unlimited" } else { "default" };
        println!("init      {:?}   reregister {:?}   budget {b}", t.init, t.reregister);
        let bad = preflight(&t.wasm).unwrap();
        if !bad.is_empty() {
            die(3, format!("UNUSABLE: {}", bad.join("; ")));
        }
        // One bare registration, so a rejected module is reported once, clearly.
        let r = catch_unwind(AssertUnwindSafe(|| {
            use soroban_sdk::testutils::Address as _;
            let e = soroban_sdk::Env::default();
            t.register(&e, &soroban_sdk::Address::generate(&e));
        }));
        if let Err(p) = r {
            die(3, format!("UNUSABLE: host rejected the module or its initializer:\n{}", panic_text(&p)));
        }
    }

    if let Some(id) = case {
        std::env::set_var("RUST_BACKTRACE", "1");
        let i = by_id(&id).unwrap_or_else(|| die(3, format!("no such case {id}")));
        println!("{i:#?}");
        match run(&what, &i, None) {
            Ok(()) => println!("PASS {id}"),
            Err(e) => die(1, format!("FAIL {id}\n{e}")),
        }
        return;
    }

    let mut work = gen::directed();
    let n_dir = work.len();
    work.reverse(); // popped from the end: directed cases first
    let work = Mutex::new(work);
    let (next, stop) = (AtomicUsize::new(0), AtomicBool::new(false));
    let fails: Mutex<BTreeMap<String, (usize, String)>> = Mutex::new(BTreeMap::new());
    let total = Mutex::new((Stats::default(), 0u64, 0u64));
    let t0 = Instant::now();
    std::thread::scope(|sc| {
        for _ in 0..threads.max(1) {
            // Unnamed threads on purpose: Env writes test_snapshots/*.json on drop
            // from any named thread other than "main".
            sc.spawn(|| {
                let w = load();
                let st = Rc::new(RefCell::new(Stats::default()));
                let (mut ran, mut raw) = (0, 0);
                while !stop.load(Relaxed) {
                    let d = work.lock().unwrap().pop();
                    let (id, i) = match d {
                        Some(x) => x,
                        None => {
                            let k = next.fetch_add(1, Relaxed) as u64;
                            if k >= iters {
                                break;
                            }
                            let s = seed.wrapping_mul(1_000_003).wrapping_add(k);
                            // 3 model-biased inputs for each raw one
                            if k % 4 == 3 {
                                match gen::raw(s) {
                                    Some(i) => { raw += 1; (format!("r:{s}"), i) }
                                    None => continue,
                                }
                            } else {
                                (format!("s:{s}"), gen::structured(s))
                            }
                        }
                    };
                    ran += 1;
                    if let Err(e) = run(&w, &i, Some(st.clone())) {
                        let mut f = fails.lock().unwrap();
                        let key = e.split(['\n']).next().unwrap().to_string();
                        // Assertion values differ per input; group by location.
                        let key = key.split(": ").next().unwrap().to_string();
                        f.entry(key).or_insert((0, id)).0 += 1;
                        if !all {
                            stop.store(true, Relaxed);
                        }
                    }
                }
                let mut t = total.lock().unwrap();
                t.0.merge(&st.borrow());
                t.1 += ran;
                t.2 += raw;
            });
        }
    });
    let dt = t0.elapsed().as_secs_f64();
    let (stats, ran, raw) = total.into_inner().unwrap();
    let fails = fails.into_inner().unwrap();
    println!("ran       {ran} inputs ({n_dir} directed available, {raw} raw-bytes) in {dt:.1}s = {:.0}/s", ran as f64 / dt);

    for (at, (n, id)) in &fails {
        let i = by_id(id).unwrap();
        let same = |c: &Input| run(&what, c, None).err().map_or(false, |e| e.starts_with(at.as_str()));
        let small = gen::shrink(i, same);
        println!("\nFAIL      {n}x at {at}   first case {id}");
        println!("reason    {}", brief(&run(&what, &small, None).unwrap_err()));
        println!("minimal   {:?} seed={}", small.address_generator.address_types, small.address_generator.address_seed);
        for t in &small.transactions {
            for c in &t.commands {
                println!("            {c:?}");
            }
            println!("            -- advance {} ledgers", t.advance_ledgers);
        }
    }

    let mut code = !fails.is_empty() as i32;
    if let What::Wasm(t) = &what {
        println!("\ncoverage  method          attempts  succeeded  succeeded(amount!=0)");
        for (m, c) in &stats.calls {
            println!("          {m:<14} {:>9} {:>10} {:>10}", c.0, c.1, c.2);
        }
        println!("          keep-alive hops {}", stats.keepalives);
        let dead = stats.never_succeeded();
        if code == 0 && !dead.is_empty() {
            println!("\nVACUOUS   never succeeded with a non-zero amount: {}", dead.join(", "));
            code = 2;
        }
        if do_audit {
            println!("\naudit     (NOT checked by fuzz_token; does not affect the verdict)");
            for (n, r) in audit::run(t) {
                let s = match r {
                    Ok(true) => "yes".into(),
                    Ok(false) => "NO".into(),
                    Err(e) => format!("PANIC {}", e.lines().next().unwrap_or("")),
                };
                println!("          {n:<64} {s}");
            }
        }
    }
    println!("\nVERDICT   {}", ["PASS", "FAIL", "VACUOUS PASS (fuzz_token accepted it, but it never did anything)"][code as usize]);
    std::process::exit(code);
}

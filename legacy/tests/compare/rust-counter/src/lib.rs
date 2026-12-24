#![no_std]
use soroban_sdk::{contract, contractimpl, symbol_short, Env};
#[contract]
pub struct Counter;
#[contractimpl]
impl Counter {
    pub fn increment(env: Env) -> u32 {
        let next: u32 = env.storage().instance().get(&symbol_short!("count")).unwrap_or(0u32) + 1;
        env.storage().instance().set(&symbol_short!("count"), &next);
        next
    }
}

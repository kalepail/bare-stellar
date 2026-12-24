#![no_std]
use soroban_sdk::{contract, contracterror, contractimpl, symbol_short, Address, Env};
#[contracterror]
#[derive(Copy, Clone, Debug, Eq, PartialEq)]
#[repr(u32)]
pub enum Error { NotAdmin = 1, Insufficient = 2 }
#[contract]
pub struct Token;
fn held(env: &Env, who: &Address) -> i128 { env.storage().persistent().get(who).unwrap_or(0) }
#[contractimpl]
impl Token {
    pub fn __constructor(env: Env, who: Address) { env.storage().instance().set(&symbol_short!("admin"), &who); }
    pub fn mint(env: Env, by: Address, to: Address, n: i128) -> Result<(), Error> {
        by.require_auth();
        if n < 0 { panic!() }
        let admin: Address = env.storage().instance().get(&symbol_short!("admin")).unwrap();
        if by != admin { return Err(Error::NotAdmin); }
        let supply = Self::total(env.clone()) + n;
        env.storage().instance().set(&symbol_short!("supply"), &supply);
        env.storage().persistent().set(&to, &(held(&env, &to) + n));
        #[allow(deprecated)]
        env.events().publish((symbol_short!("mint"), to), n);
        Ok(())
    }
    pub fn transfer(env: Env, from: Address, to: Address, n: i128) -> Result<(), Error> {
        from.require_auth();
        if n < 0 { panic!() }
        let have = held(&env, &from);
        if have < n { return Err(Error::Insufficient); }
        env.storage().persistent().set(&from, &(have - n));
        env.storage().persistent().set(&to, &(held(&env, &to) + n));
        #[allow(deprecated)]
        env.events().publish((symbol_short!("transfer"), from, to), n);
        Ok(())
    }
    pub fn balance_of(env: Env, who: Address) -> i128 { held(&env, &who) }
    pub fn total(env: Env) -> i128 { env.storage().instance().get(&symbol_short!("supply")).unwrap_or(0) }
}

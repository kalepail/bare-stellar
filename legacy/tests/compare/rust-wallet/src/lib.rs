// lang/wire/owned.wire, written the usual way: holds a token, pays it out when its owner agrees.
#![no_std]
use soroban_sdk::{contract, contractimpl, symbol_short, token::TokenClient, Address, Env, Symbol};

const OWNER: Symbol = symbol_short!("owner");

#[contract]
pub struct Wallet;

#[contractimpl]
impl Wallet {
    pub fn __constructor(env: Env, owner: Address) {
        env.storage().instance().set(&OWNER, &owner);
    }
    pub fn pay(env: Env, token: Address, to: Address, amount: i128) {
        let owner: Address = env.storage().instance().get(&OWNER).unwrap();
        owner.require_auth();
        TokenClient::new(&env, &token).transfer(&env.current_contract_address(), &to, &amount);
    }
}

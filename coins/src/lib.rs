// SPDX-License-Identifier: MIT
// Compatible with OpenZeppelin Stellar Soroban Contracts ^0.8.0
#![no_std]

use soroban_sdk::{
    Address, contract, contractimpl, Env, MuxedAddress, String, Symbol, Vec
};
use stellar_access::ownable::{self as ownable, Ownable};
use stellar_macros::only_owner;
use stellar_tokens::fungible::{Base, burnable::FungibleBurnable, Compose, FungibleToken};

#[contract]
pub struct Coins;

#[contractimpl]
impl Coins {
    pub fn __constructor(e: &Env, owner: Address) {
        Base::set_metadata(e, 7, String::from_str(e, "Coins"), String::from_str(e, "COINS"));
        ownable::set_owner(e, &owner);
    }

    #[only_owner]
    pub fn mint(e: &Env, account: Address, amount: i128) {
        <Self as FungibleToken>::ContractType::mint(e, &account, amount);
    }
}

#[contractimpl(contracttrait)]
impl FungibleToken for Coins {
    type ContractType = Compose<(Base,)>;

}

//
// Extensions
//

#[contractimpl(contracttrait)]
impl FungibleBurnable for Coins {}

//
// Utils
//

#[contractimpl(contracttrait)]
impl Ownable for Coins {}

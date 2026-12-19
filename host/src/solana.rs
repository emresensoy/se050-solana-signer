//! Solana devnet side: RPC client (devnet only), transactions signed by the board.

use std::time::{Duration, Instant};

use anyhow::{anyhow, bail, Context, Result};
use ed25519_dalek::VerifyingKey;
use solana_commitment_config::CommitmentConfig;
use solana_rpc_client::rpc_client::RpcClient;
use solana_sdk::{message::Message, pubkey::Pubkey, signature::Signature, transaction::Transaction};

use spl_associated_token_account_interface::{
    address::get_associated_token_address_with_program_id, instruction::create_associated_token_account_idempotent,
};

use crate::board::Board;

pub const DEVNET_URL: &str = "https://api.devnet.solana.com";
/// Genesis hash of Solana devnet. Any other cluster (mainnet!) is refused.
const DEVNET_GENESIS: &str = "EtWTRABZaYq6iMfeYKouRu166VU2xqa1wcaWoxPkrZBG";
pub const LAMPORTS_PER_SOL: u64 = 1_000_000_000;
/// Circle's devnet USDC. The firmware knows this mint and its decimals; other mints are refused.
pub const USDC_DEVNET_MINT: Pubkey = Pubkey::from_str_const("4zMMC9srt5Ri5X14GAgXhaHii3GnPAEERYPJgZJDncDU");
pub const USDC_DECIMALS: u8 = 6;

pub fn devnet_client(url: &str) -> Result<RpcClient> {
    let client = RpcClient::new_with_commitment(url.to_string(), CommitmentConfig::confirmed());
    let genesis = client.get_genesis_hash().with_context(|| format!("RPC {url}: getGenesisHash"))?;
    if genesis.to_string() != DEVNET_GENESIS {
        bail!("{url} is not Solana devnet (genesis {genesis}); this demo sends to devnet only");
    }
    Ok(client)
}

pub fn board_pubkey(board: &mut Board) -> Result<Pubkey> {
    Ok(Pubkey::new_from_array(board.pubkey()?))
}

/// Have the board sign `message` and check the signature before it is used: the SE050 is known
/// to return invalid signatures without an error for over-long input (see firmware se050.h).
pub fn sign_with_board(board: &mut Board, signer: &Pubkey, message: Message) -> Result<Transaction> {
    let bytes = message.serialize();
    let sig = board.sign(&bytes)?;
    let key = VerifyingKey::from_bytes(&signer.to_bytes()).map_err(|_| anyhow!("signer key is not valid"))?;
    key.verify_strict(&bytes, &ed25519_dalek::Signature::from_bytes(&sig))
        .map_err(|_| anyhow!("board signature does not verify; not sending"))?;
    Ok(Transaction { signatures: vec![Signature::from(sig)], message })
}

pub fn explorer_tx(sig: &Signature) -> String {
    format!("https://explorer.solana.com/tx/{sig}?cluster=devnet")
}

pub fn airdrop(client: &RpcClient, to: &Pubkey, lamports: u64) -> Result<Signature> {
    let sig = client.request_airdrop(to, lamports).map_err(|e| {
        anyhow!("{e}\nThe public devnet faucet is often rate limited; request SOL for {to} at https://faucet.solana.com")
    })?;
    let deadline = Instant::now() + Duration::from_secs(60);
    while Instant::now() < deadline {
        if client.confirm_transaction(&sig)? {
            return Ok(sig);
        }
        std::thread::sleep(Duration::from_secs(2));
    }
    bail!("airdrop {sig} not confirmed within 60 s")
}

pub fn send_sol(client: &RpcClient, board: &mut Board, to: &Pubkey, lamports: u64) -> Result<Signature> {
    let from = board_pubkey(board)?;
    let balance = client.get_balance(&from)?;
    if balance < lamports {
        bail!("balance is {} SOL, less than the amount", format_units(balance, 9));
    }
    let ix = solana_system_interface::instruction::transfer(&from, to, lamports);
    let blockhash = client.get_latest_blockhash()?;
    let message = Message::new_with_blockhash(&[ix], Some(&from), &blockhash);
    let tx = sign_with_board(board, &from, message)?;
    Ok(client.send_and_confirm_transaction(&tx)?)
}

/// Transfer devnet USDC from the board's associated token account to the one of wallet `to`.
///
/// The message always carries an ATA CreateIdempotent before TransferChecked: it creates the
/// recipient's account if it is missing (the board pays the rent), and otherwise it makes the
/// chain check that the destination really is `to`'s USDC account, the wallet the board shows.
pub fn send_usdc(client: &RpcClient, board: &mut Board, to: &Pubkey, amount: u64) -> Result<Signature> {
    let from = board_pubkey(board)?;
    let mint = USDC_DEVNET_MINT;
    let token_program = spl_token::id();
    let decimals = client.get_token_supply(&mint)?.decimals;
    if decimals != USDC_DECIMALS {
        bail!("USDC mint reports {decimals} decimals, expected {USDC_DECIMALS}");
    }

    let source = ata(&from);
    let have: u64 = client
        .get_token_account_balance(&source)
        .map_err(|_| anyhow!("the board has no USDC account; get devnet USDC for {from} at https://faucet.circle.com"))?
        .amount
        .parse()?;
    if have < amount {
        bail!("USDC balance is {}, less than the amount", format_units(have, USDC_DECIMALS.into()));
    }

    let dest = ata(to);
    match client.get_account_with_commitment(to, CommitmentConfig::confirmed())?.value {
        Some(acc) if acc.owner == token_program => {
            bail!("{to} is a token account; give the recipient's wallet address")
        }
        _ => {}
    }
    if client.get_account_with_commitment(&dest, CommitmentConfig::confirmed())?.value.is_none() {
        println!("recipient has no USDC account yet: it is created, the board pays the rent");
    }

    let ixs = [
        create_associated_token_account_idempotent(&from, to, &mint, &token_program),
        spl_token::instruction::transfer_checked(&token_program, &source, &mint, &dest, &from, &[], amount, decimals)?,
    ];
    let blockhash = client.get_latest_blockhash()?;
    let message = Message::new_with_blockhash(&ixs, Some(&from), &blockhash);
    let tx = sign_with_board(board, &from, message)?;
    Ok(client.send_and_confirm_transaction(&tx)?)
}

/// The owner's USDC associated token account (classic SPL Token program).
fn ata(owner: &Pubkey) -> Pubkey {
    get_associated_token_address_with_program_id(owner, &USDC_DEVNET_MINT, &spl_token::id())
}

pub fn usdc_balance(client: &RpcClient, owner: &Pubkey) -> Result<u64> {
    let ata = ata(owner);
    match client.get_token_account_balance(&ata) {
        Ok(b) => Ok(b.amount.parse()?),
        Err(_) => Ok(0),
    }
}

/// Parse a decimal amount ("1.5") into base units with `decimals` fraction digits.
pub fn parse_units(s: &str, decimals: u32) -> Result<u64> {
    let (whole, frac) = s.split_once('.').unwrap_or((s, ""));
    if whole.is_empty() && frac.is_empty()
        || !whole.chars().all(|c| c.is_ascii_digit())
        || !frac.chars().all(|c| c.is_ascii_digit())
    {
        bail!("bad amount {s:?}");
    }
    if frac.len() > decimals as usize {
        bail!("amount {s:?} has more than {decimals} decimals");
    }
    let scale = 10u64.pow(decimals);
    let whole: u64 = if whole.is_empty() { 0 } else { whole.parse()? };
    let frac: u64 = if frac.is_empty() { 0 } else { format!("{frac:0<width$}", width = decimals as usize).parse()? };
    let units = whole.checked_mul(scale).and_then(|w| w.checked_add(frac)).ok_or_else(|| anyhow!("amount too large"))?;
    if units == 0 {
        bail!("amount must be greater than zero");
    }
    Ok(units)
}

pub fn format_units(units: u64, decimals: u32) -> String {
    let scale = 10u64.pow(decimals);
    let frac = format!("{:0width$}", units % scale, width = decimals as usize);
    let frac = frac.trim_end_matches('0');
    if frac.is_empty() { (units / scale).to_string() } else { format!("{}.{frac}", units / scale) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn units_round_trip() {
        assert_eq!(parse_units("1.5", 9).unwrap(), 1_500_000_000);
        assert_eq!(parse_units("0.000000001", 9).unwrap(), 1);
        assert_eq!(parse_units(".25", 6).unwrap(), 250_000);
        assert_eq!(parse_units("2", 6).unwrap(), 2_000_000);
        assert!(parse_units("0", 9).is_err());
        assert!(parse_units("1.0000000001", 9).is_err());
        assert!(parse_units("1,5", 9).is_err());
        assert!(parse_units("-1", 9).is_err());
        assert_eq!(format_units(1_500_000_000, 9), "1.5");
        assert_eq!(format_units(2_000_000, 6), "2");
    }
}

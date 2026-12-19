//! Solana devnet side: RPC client (devnet only), transactions signed by the board.

use std::time::{Duration, Instant};

use anyhow::{anyhow, bail, Context, Result};
use ed25519_dalek::VerifyingKey;
use solana_commitment_config::CommitmentConfig;
use solana_rpc_client::rpc_client::RpcClient;
use solana_sdk::{message::Message, pubkey::Pubkey, signature::Signature, transaction::Transaction};

use crate::board::Board;

pub const DEVNET_URL: &str = "https://api.devnet.solana.com";
/// Genesis hash of Solana devnet. Any other cluster (mainnet!) is refused.
const DEVNET_GENESIS: &str = "EtWTRABZaYq6iMfeYKouRu166VU2xqa1wcaWoxPkrZBG";
pub const LAMPORTS_PER_SOL: u64 = 1_000_000_000;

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

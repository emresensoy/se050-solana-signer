mod board;
mod solana;

use anyhow::{anyhow, bail, Result};
use clap::{Parser, Subcommand};
use ed25519_dalek::{Signature, VerifyingKey};
use rand::Rng;
use solana_sdk::{hash::Hash, message::Message, pubkey::Pubkey};

use board::Board;
use solana::{DEVNET_URL, LAMPORTS_PER_SOL};

/// SE050 signer: Solana devnet transactions signed inside an NXP SE050.
#[derive(Parser)]
#[command(version)]
struct Cli {
    /// Board port: COM7, /dev/ttyACM0, or tcp:<host>:<port> for a serial bridge
    #[arg(short, long, env = "SE050_SIGNER_PORT")]
    port: String,

    /// Solana RPC endpoint; it must be devnet (checked by genesis hash)
    #[arg(long, env = "SE050_SIGNER_RPC", default_value = DEVNET_URL)]
    rpc_url: String,

    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Show firmware version and SE050 applet version, config and UID
    Info,
    /// Generate the Ed25519 signer key inside the SE050 (no-op if it exists)
    Keygen,
    /// Show the board's public key as a base58 Solana address
    Address,
    /// Have the board sign transfer messages (never sent) and verify them with ed25519-dalek
    Verify {
        /// Number of messages (each one is approved on the board)
        #[arg(short, long, default_value_t = 3)]
        rounds: usize,
    },
    /// Request devnet SOL for the board's address
    Airdrop {
        /// Amount in SOL
        #[arg(default_value = "1")]
        sol: String,
    },
    /// Send SOL on devnet, signed by the board
    SendSol {
        /// Recipient address (base58)
        to: Pubkey,
        /// Amount in SOL, e.g. 0.01
        amount: String,
    },
    /// Send devnet USDC, signed by the board; creates the recipient's token account if needed
    SendUsdc {
        /// Recipient wallet address (base58), not a token account
        to: Pubkey,
        /// Amount in USDC, e.g. 1.5
        amount: String,
    },
}

fn main() -> Result<()> {
    let cli = Cli::parse();
    let mut board = Board::open(&cli.port)?;
    match cli.command {
        Command::Info => {
            println!("{}", board.command("VERSION")?);
            println!("{}", board.command("INFO")?);
        }
        Command::Keygen => println!("{}", board.command("KEYGEN")?),
        Command::Address => println!("{}", solana::board_pubkey(&mut board)?),
        Command::Verify { rounds } => verify(&mut board, rounds)?,
        Command::Airdrop { sol } => {
            let lamports = solana::parse_units(&sol, 9)?;
            let client = solana::devnet_client(&cli.rpc_url)?;
            let me = solana::board_pubkey(&mut board)?;
            println!("airdrop {} SOL to {me}", solana::format_units(lamports, 9));
            let sig = solana::airdrop(&client, &me, lamports)?;
            println!("balance {} SOL", solana::format_units(client.get_balance(&me)?, 9));
            println!("{}", solana::explorer_tx(&sig));
        }
        Command::SendSol { to, amount } => {
            let lamports = solana::parse_units(&amount, 9)?;
            let client = solana::devnet_client(&cli.rpc_url)?;
            println!("send {} SOL to {to}", solana::format_units(lamports, 9));
            let sig = solana::send_sol(&client, &mut board, &to, lamports)?;
            println!("confirmed {sig}");
            println!("{}", solana::explorer_tx(&sig));
        }
        Command::SendUsdc { to, amount } => {
            let decimals = solana::USDC_DECIMALS.into();
            let units = solana::parse_units(&amount, decimals)?;
            let client = solana::devnet_client(&cli.rpc_url)?;
            println!("send {} USDC to {to}", solana::format_units(units, decimals));
            let sig = solana::send_usdc(&client, &mut board, &to, units)?;
            println!("confirmed {sig}");
            println!("{}", solana::explorer_tx(&sig));
            let me = solana::board_pubkey(&mut board)?;
            println!("board USDC balance {}", solana::format_units(solana::usdc_balance(&client, &me)?, decimals));
        }
    }
    Ok(())
}

/// Sign SOL transfer messages to random recipients with a random blockhash: the firmware decodes
/// and shows them, but they can never land on any cluster.
fn verify(board: &mut Board, rounds: usize) -> Result<()> {
    let signer = solana::board_pubkey(board)?;
    let pubkey = signer.to_bytes();
    println!("public key  {}", hex::encode(pubkey));
    println!("address     {signer}");
    let key = VerifyingKey::from_bytes(&pubkey).map_err(|_| anyhow!("board public key is not a valid Ed25519 point"))?;

    let mut rng = rand::rng();
    for i in 0..rounds {
        let to = Pubkey::new_from_array(rng.random());
        let lamports = rng.random_range(1..=5 * LAMPORTS_PER_SOL);
        let ix = solana_system_interface::instruction::transfer(&signer, &to, lamports);
        let mut msg =
            Message::new_with_blockhash(&[ix], Some(&signer), &Hash::new_from_array(rng.random())).serialize();
        println!("round {:>2}  board should show {} SOL to {to}", i + 1, solana::format_units(lamports, 9));

        let sig_bytes = board.sign(&msg)?;
        let sig = Signature::from_bytes(&sig_bytes);
        if key.verify_strict(&msg, &sig).is_err() {
            diagnose_byte_order(&pubkey, &sig_bytes, &msg);
            bail!("round {}: signature does NOT verify", i + 1);
        }
        // A changed message must fail, or the check above proves nothing.
        let last = msg.len() - 1;
        msg[last] ^= 0x01;
        if key.verify_strict(&msg, &sig).is_ok() {
            bail!("round {}: signature also verifies for a modified message", i + 1);
        }
        msg[last] ^= 0x01;
        if i == 0 {
            // The SE050 itself returns both values little-endian. Show that this raw order does not
            // verify, so the conversion to RFC 8032 order is what makes the signature valid.
            let raw_ok = native_order_verifies(&pubkey, &sig_bytes, &msg);
            println!(
                "SE050 raw little-endian order: {}",
                if raw_ok { "also verifies (unexpected)" } else { "does not verify, conversion required" }
            );
        }
        println!("round {:>2}  {} bytes  verify OK", i + 1, msg.len());
    }
    println!("all {rounds} signatures verify (RFC 8032, verify_strict)");
    Ok(())
}

/// Undo the RFC 8032 conversion (reverse the key and each signature half) and verify.
fn native_order_verifies(pubkey: &[u8; 32], sig: &[u8; 64], msg: &[u8]) -> bool {
    let mut p = *pubkey;
    p.reverse();
    let mut s = *sig;
    s[..32].reverse();
    s[32..].reverse();
    VerifyingKey::from_bytes(&p).is_ok_and(|k| k.verify_strict(msg, &Signature::from_bytes(&s)).is_ok())
}

/// Report which byte order of the public key and signature would have verified.
fn diagnose_byte_order(pubkey: &[u8; 32], sig: &[u8; 64], msg: &[u8]) {
    let rev = |b: &[u8]| b.iter().rev().copied().collect::<Vec<u8>>();
    let pub_variants = [("as sent", pubkey.to_vec()), ("reversed", rev(pubkey))];
    let mut halves = rev(&sig[..32]);
    halves.extend(rev(&sig[32..]));
    let sig_variants = [("as sent", sig.to_vec()), ("R,S each reversed", halves), ("whole reversed", rev(sig))];
    for (pn, p) in &pub_variants {
        for (sn, s) in &sig_variants {
            let (Ok(k), Ok(s)) =
                (VerifyingKey::from_bytes(p.as_slice().try_into().unwrap()), Signature::from_slice(s))
            else {
                continue;
            };
            if k.verify_strict(msg, &s).is_ok() {
                eprintln!("byte order that verifies: public key {pn}, signature {sn}");
                return;
            }
        }
    }
    eprintln!("no byte order variant verifies");
}

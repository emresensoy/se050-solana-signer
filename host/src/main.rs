mod board;

use anyhow::{bail, Result};
use clap::{Parser, Subcommand};
use ed25519_dalek::{Signature, VerifyingKey};
use rand::Rng;

use board::{Board, MAX_MSG_LEN};

/// SteBriTra signer: Solana devnet transactions signed inside an NXP SE050.
#[derive(Parser)]
#[command(version)]
struct Cli {
    /// Board port: COM7, /dev/ttyACM0, or tcp:<host>:<port> for a serial bridge
    #[arg(short, long, env = "STEBRITRA_PORT")]
    port: String,

    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Show the board's public key as a base58 Solana address
    Address,
    /// Have the board sign random messages and verify them with ed25519-dalek
    Verify {
        /// Number of random messages (each one is approved on the board)
        #[arg(short, long, default_value_t = 3)]
        rounds: usize,
    },
}

fn main() -> Result<()> {
    let cli = Cli::parse();
    let mut board = Board::open(&cli.port)?;
    match cli.command {
        Command::Address => {
            println!("{}", bs58::encode(board.pubkey()?).into_string());
        }
        Command::Verify { rounds } => verify(&mut board, rounds)?,
    }
    Ok(())
}

fn verify(board: &mut Board, rounds: usize) -> Result<()> {
    let pubkey = board.pubkey()?;
    println!("public key  {}", hex::encode(pubkey));
    println!("address     {}", bs58::encode(pubkey).into_string());
    let key = VerifyingKey::from_bytes(&pubkey)
        .map_err(|_| anyhow::anyhow!("board public key is not a valid Ed25519 point"))?;

    let mut rng = rand::rng();
    for i in 0..rounds {
        // Always cover the shortest and longest message the SE050 accepts.
        let len = match i {
            0 => 1,
            1 => MAX_MSG_LEN,
            _ => rng.random_range(1..=MAX_MSG_LEN),
        };
        let mut msg = vec![0u8; len];
        rng.fill(&mut msg[..]);

        let started = std::time::Instant::now();
        let sig_bytes = board.sign(&msg)?;
        let elapsed = started.elapsed();
        let sig = Signature::from_bytes(&sig_bytes);

        if key.verify_strict(&msg, &sig).is_err() {
            diagnose_byte_order(&pubkey, &sig_bytes, &msg);
            bail!("round {}: signature over {len} bytes does NOT verify", i + 1);
        }
        // A changed message must fail, or the check above proves nothing.
        msg[0] ^= 0x01;
        if key.verify_strict(&msg, &sig).is_ok() {
            bail!("round {}: signature also verifies for a modified message", i + 1);
        }
        msg[0] ^= 0x01;
        if i == 0 {
            // The SE050 itself returns both values little-endian. Show that this raw order does not
            // verify, so the firmware's conversion to RFC 8032 order is what makes the signature valid.
            let raw_ok = native_order_verifies(&pubkey, &sig_bytes, &msg);
            println!(
                "SE050 raw little-endian order: {}",
                if raw_ok { "also verifies (unexpected)" } else { "does not verify, conversion required" }
            );
        }
        println!("round {:>2}  {len:>3} bytes  signed in {:>4} ms  verify OK", i + 1, elapsed.as_millis());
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
            let (Ok(k), Ok(s)) = (
                VerifyingKey::from_bytes(p.as_slice().try_into().unwrap()),
                Signature::from_slice(s),
            ) else {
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

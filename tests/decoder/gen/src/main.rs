//! Test vectors for the firmware's Solana message decoder, built with the same crates as the
//! host CLI. Output lines: "<name> <expected> <hex message>"; see ../txtest.c.

use solana_sdk::{hash::Hash, instruction::Instruction, message::Message, pubkey::Pubkey};
use spl_associated_token_account_interface::{
    address::get_associated_token_address_with_program_id as ata,
    instruction::{create_associated_token_account, create_associated_token_account_idempotent},
};

const USDC: Pubkey = Pubkey::from_str_const("4zMMC9srt5Ri5X14GAgXhaHii3GnPAEERYPJgZJDncDU");

fn hex(b: &[u8]) -> String {
    b.iter().map(|x| format!("{x:02x}")).collect()
}

fn main() {
    let board = Pubkey::new_from_array([7; 32]);
    let to = Pubkey::new_from_array([9; 32]);
    let other = Pubkey::new_from_array([5; 32]);
    let fake_mint = Pubkey::new_from_array([8; 32]);
    let blockhash = Hash::new_from_array([3; 32]);
    let tp = spl_token::id();

    let msg = |ixs: &[Instruction], payer: &Pubkey| Message::new_with_blockhash(ixs, Some(payer), &blockhash).serialize();
    let create = |wallet: &Pubkey, mint: &Pubkey| create_associated_token_account_idempotent(&board, wallet, mint, &tp);
    let xfer = |mint: &Pubkey, dest: &Pubkey, amount: u64, decimals: u8| {
        spl_token::instruction::transfer_checked(&tp, &ata(&board, mint, &tp), mint, dest, &board, &[], amount, decimals)
            .unwrap()
    };
    let usdc_dest = ata(&to, &USDC, &tp);
    let sol = solana_system_interface::instruction::transfer(&board, &to, 1_500_000_000);
    let out = |name: &str, expect: &str, m: &[u8]| println!("{name} {expect} {}", hex(m));

    println!("signer - {}", hex(board.as_ref()));

    // Accepted shapes.
    out("sol", &format!("OK:1500000000:{}", hex(to.as_ref())), &msg(&[sol.clone()], &board));
    out(
        "usdc",
        &format!("OK:2500000:{}", hex(to.as_ref())),
        &msg(&[create(&to, &USDC), xfer(&USDC, &usdc_dest, 2_500_000, 6)], &board),
    );

    // SOL transfers that must be rejected.
    out("sol_twice", "Unknown_program", &msg(&[sol.clone(), sol.clone()], &board));
    out("sol_other_payer", "Other_signers", &msg(&[sol.clone()], &other));
    let from_other = solana_system_interface::instruction::transfer(&other, &to, 1);
    out("sol_from_other", "Not_this_signer", &msg(&[from_other], &other));
    let mut trailing = msg(&[sol.clone()], &board);
    trailing.push(0);
    out("sol_trailing_byte", "Trailing_bytes", &trailing);
    let mut cut = msg(&[sol.clone()], &board);
    cut.pop();
    out("sol_truncated", "Bad_instruction", &cut);
    let mut versioned = msg(&[sol.clone()], &board);
    versioned.insert(0, 0x80);
    out("sol_versioned", "Versioned_message", &versioned);
    let assign = solana_system_interface::instruction::assign(&board, &other);
    out("system_assign", "Unsupported_tx", &msg(&[assign], &board));

    // Token transfers that must be rejected.
    out(
        "usdc_other_dest",
        "Bad_token_recipient",
        &msg(&[create(&to, &USDC), xfer(&USDC, &ata(&other, &USDC, &tp), 1, 6)], &board),
    );
    out(
        "unknown_mint",
        "Unknown_token",
        &msg(&[create(&to, &fake_mint), xfer(&fake_mint, &ata(&to, &fake_mint, &tp), 1, 6)], &board),
    );
    out("bad_decimals", "Bad_decimals", &msg(&[create(&to, &USDC), xfer(&USDC, &usdc_dest, 1, 9)], &board));
    out(
        "create_not_idempotent",
        "Bad_ATA_create",
        &msg(&[create_associated_token_account(&board, &to, &USDC, &tp), xfer(&USDC, &usdc_dest, 1, 6)], &board),
    );
    let unchecked = spl_token::instruction::transfer(&tp, &ata(&board, &USDC, &tp), &usdc_dest, &board, &[], 1).unwrap();
    out("transfer_unchecked", "Unsupported_token_ix", &msg(&[create(&to, &USDC), unchecked], &board));
    out("transfer_without_create", "Unknown_program", &msg(&[xfer(&USDC, &usdc_dest, 1, 6)], &board));
    let other_authority =
        spl_token::instruction::transfer_checked(&tp, &ata(&other, &USDC, &tp), &USDC, &usdc_dest, &other, &[], 1, 6)
            .unwrap();
    out("usdc_other_authority", "Other_signers", &msg(&[create(&to, &USDC), other_authority], &board));
}

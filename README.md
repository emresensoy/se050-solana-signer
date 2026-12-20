# SE050 Solana signer

[![test](https://github.com/emresensoy/se050-solana-signer/actions/workflows/test.yml/badge.svg)](https://github.com/emresensoy/se050-solana-signer/actions/workflows/test.yml)

A hardware signer for Solana **devnet** built on the EserLink Core Board v1.0. An NXP SE050C1
secure element generates an Ed25519 key inside the chip and signs Solana transactions. The private
key never leaves the chip. Before the chip signs, the board decodes each transaction and shows the
amount and recipient on its screen. The user then approves it with a button.

This is a proof of work: it runs on devnet only and refuses any other cluster.

![Demo: the board shows a USDC transfer, a button press signs it, a 2 s hold rejects the next one](docs/media/se050-demo.webp)

*Demo (27 s). Left: the board, filmed with a phone. Right: the host CLI, recorded at the same
time. Full-quality video: [docs/media/se050-demo.mp4](docs/media/se050-demo.mp4).*


Demo transactions, all signed inside the SE050:

| What | Explorer |
|------|----------|
| 0.01 SOL to a new address | [gG9Nse2d…Qa1Vv](https://explorer.solana.com/tx/gG9Nse2dsfJ7ixPtTXJfGAgoeZKM24s61j2ix7628ydXLsVrwnWsxry9FfksSP8f7S7vP8EPhWX4eMCWs4Qa1Vv?cluster=devnet) |
| 1 USDC, creates the recipient's token account | [4MRz7ud4…kJy53](https://explorer.solana.com/tx/4MRz7ud4AiNFhNR5eQGZt7uEPkJGeuu6FqoBtSzZ23T7hPZvmGFvqpibBbgVbnxuMripCxCDA3rHYLwdAtakJy53?cluster=devnet) |
| 0.5 USDC to an existing token account | [5vHc4R1K…BdebZu](https://explorer.solana.com/tx/5vHc4R1K2cswEr8QDCe8YNhNMu5Lhv5hWGS26AFBK3vWHjfz81bLqgNXAL8uf86aKmiZeLP5Sox8Wpq1uKBdebZu?cluster=devnet) |
| 1 USDC to another new address | [2W5bK3ks…gckZKt](https://explorer.solana.com/tx/2W5bK3kschCigVyrdcS9YKwTGjrSfDawGK5UmthDyTx3asDg5ZeN6oFSAgB77XuVQMQa8aQH4wwSp72QDRgckZKt?cluster=devnet) |
| 1 USDC, recorded in the demo video | [3pEs7c44…9dJrmxg](https://explorer.solana.com/tx/3pEs7c44DJXFsJq6aipHt6kjQNcWTqc9i25qj7YshLfLFuoDQsnBJv1m5xdGCsFqtntLZLrGKFbD47P1s9dJrmxg?cluster=devnet) |

Board address: `FZS92uEGjFprDfDA4uuDTNS9RWRJSFuf8f8uAHkxV2of`

## Hardware

| Part | Use |
|------|-----|
| ESP32-S3-WROOM-1-N16R8 | MCU. Native USB (GPIO19/20) is the command console. |
| NXP SE050C1 (applet 3.1.1), I2C 0x48 | Generates and holds the Ed25519 key, signs (PureEdDSA). |
| 1.8" ST7735 TFT, 128x160 | Approval screen. |
| WS2812B | Status LED: blue ready, yellow waiting for approval, green signed, red rejected or error. |
| USER button (SW3) | Short press: sign. Hold 2 s: reject. |

The pin map, traced from the board schematic, is in [docs/PINMAP.md](docs/PINMAP.md).

## Architecture

```
 PC: se050-signer CLI (Rust)                  EserLink Core Board
+--------------------------+   USB CDC    +-------------------------------------------+
| build tx (solana-sdk,    | -----------> | ESP32-S3 firmware (ESP-IDF)               |
|   spl-token, ATA)        |  SIGN <hex>  |  1. decode the Solana message             |
| RPC: devnet only         |              |     (unknown shape -> reject)             |
|   (genesis hash check)   |              |  2. show amount + recipient on the TFT    |
| verify signature         | <----------- |  3. wait for USER: press = sign           |
|   (ed25519-dalek)        |  OK <sig>    |  4. SE050: EdDSA sign over I2C (T=1)      |
| send + explorer link     |              |        |                                  |
+--------------------------+              |  +-----v------------------------------+   |
                                          |  | NXP SE050C1: Ed25519 key 0x53420001 |   |
                                          |  | generated on chip, never exported   |   |
                                          |  +-------------------------------------+   |
                                          +-------------------------------------------+
```

- **Firmware** (`firmware/`, PlatformIO + ESP-IDF 6.1):
  - NXP Plug&Trust middleware v04.08.02, ported to the ESP-IDF I2C master driver (T=1 over I2C). The submodule is at `firmware/components/plug-and-trust/nxp`; the port is in `firmware/components/plug-and-trust/port`.
  - A transaction decoder (`solana_tx.c`), the approval UI (`ui.c`, `display.c`) and a line-based console (`main.c`).
- **Host** (`host/`, Rust): the CLI `se050-signer`. It builds transactions, gets the board to sign them, verifies each signature, sends them to devnet and prints the explorer link.

### What the board signs

The board signs only messages it can decode and show in full. All other messages are rejected, and the reason appears on the screen.

| Shape | Screen |
|-------|--------|
| System Program `Transfer` from the board's address | `SEND SOL?` amount, recipient |
| ATA `CreateIdempotent` + SPL Token `TransferChecked`, mint devnet USDC | `SEND USDC?` amount, recipient wallet |

Every accepted message must meet these rules:
- It is a legacy message.
- The board's key is the only signer and the fee payer.
- It has no extra instructions.
- It has no trailing bytes.

The USDC shape always includes `CreateIdempotent`, which does two things:
- It creates the recipient's token account if it is missing; the board pays the rent.
- It makes the chain check that the destination is the associated token account of the wallet on the screen. If it is not, the whole transaction fails.

The firmware cannot derive that address itself. With this check, the wallet on the screen is bound to the account that receives the tokens.

### Security properties

- **The private key never leaves the SE050.**
  - The key is generated inside the chip (`KEYGEN`, object `0x53420001`) and has no export path.
  - The ESP32 flash holds no secret.
  - No key material is logged. The public key and signatures are public and are printed only on request.
- **Nothing is signed without approval on the device.**
  - Every `SIGN` shows the decoded transfer and waits for the button.
  - A 2 s hold or a 30 s timeout rejects the request.
  - Without a working display, `SIGN` is refused.
- **Devnet only.** The CLI checks the RPC's genesis hash against devnet before any transaction.
- **Every signature is verified before it is sent.** The host checks each board signature with `ed25519-dalek` `verify_strict`.

### Byte order (RFC 8032)

The SE050 returns the Ed25519 public key, and each 32-byte half (R, S) of a signature, in
little-endian order. NXP's SSS layer reverses them into RFC 8032 order: `fsl_sss_se05x_apis.c`
does this in the key export and in `sss_se05x_asymmetric_sign`. The firmware passes the result on
unchanged.

`se050-signer verify` shows both sides on the first message:
- the converted signature passes `verify_strict`;
- the raw SE050 order does not verify.

If the order is ever wrong, `verify` reports which variant would have verified.

### Message length limit: 872 bytes

The SE050C1 (applet 3.1.1) signs PureEdDSA messages of 1 to 872 bytes:
- From 875 bytes up, it rejects the command.
- At 873 and 874 bytes, it returns signatures that do not verify, without reporting an error.

These limits were measured on this board. The APDU buffer is 892 bytes; a 7-byte extended header and 13 bytes of TLV overhead leave 872 bytes for the message.

The firmware and the host both enforce 872. A SOL transfer is 150 bytes and a USDC transfer is 320 bytes.

## Setup

You need:
- [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html), or VS Code with the PlatformIO extension
- [rustup](https://rustup.rs). `host/rust-toolchain.toml` selects Rust 1.98.1, which `solana-rpc-client` 4.4 requires; rustup downloads it on the first build.
- Git

```
git clone --recursive https://github.com/emresensoy/se050-solana-signer.git
cd se050-solana-signer
```

If the repository was cloned without `--recursive`, get the submodule with `git submodule update --init`.

### Build and flash the firmware

Connect the board's USB-C port. The board shows up as a USB serial port: `COM7` (or another
number) on Windows, `/dev/ttyACM0` on Linux.

```
pio run -d firmware -t upload --upload-port COM7          # Windows
pio run -d firmware -t upload --upload-port /dev/ttyACM0  # Linux
```

If the upload does not start, use download mode:
1. Hold **BOOT** (SW2).
2. Press and release **RESET** (SW1).
3. Release BOOT.
4. Run the command again.
5. Press RESET after flashing.

On start-up, the screen shows `SE050 Signer` and the LED turns blue.

### Build the host CLI

```
cd host
cargo build --release
```

The binary is `host/target/release/se050-signer` (`se050-signer.exe` on Windows). Give the port with
`--port`, or set it once in the `SE050_SIGNER_PORT` environment variable:

```
set SE050_SIGNER_PORT=COM7             # Windows cmd
export SE050_SIGNER_PORT=/dev/ttyACM0  # Linux
```

On Linux, your user needs access to the port (the `dialout` group, or `uucp` on some
distributions).

## Demo

```
se050-signer info           # firmware 0.8.0, applet=3.1.1 config=6fff ... uid=...
se050-signer keygen         # "created 0x53420001" the first time, then "exists 0x53420001"
se050-signer address        # base58 Solana address of the SE050 key
se050-signer verify         # 3 transfer messages with a random blockhash (never sent):
                            # approve each on the board, then the host checks each signature
se050-signer airdrop 1      # 1 devnet SOL to the board's address
se050-signer send-sol <recipient> 0.01
se050-signer send-usdc <recipient wallet> 1
```

- **Approving:** For each signature, the screen shows `SEND SOL?` or `SEND USDC?` with the amount and the recipient. Press USER briefly to sign, or hold it for 2 s to reject.
- **Faucet limits:** The public devnet faucet is often rate limited. If `airdrop` fails, request SOL for the board's address at <https://faucet.solana.com>.
- **USDC:** Get devnet USDC (mint `4zMMC9srt5Ri5X14GAgXhaHii3GnPAEERYPJgZJDncDU`) from <https://faucet.circle.com>; select Solana Devnet.
- **RPC:** `--rpc-url` (or `SE050_SIGNER_RPC`) selects another RPC endpoint. It must serve devnet.

A 30-second video script for this demo is in [docs/DEMO_VIDEO.md](docs/DEMO_VIDEO.md).

### Board console

The console is line-based, on the native USB port. Every reply starts with `OK ` or `ERR `. Lines
starting with `EVT` and ESP-IDF log lines are informational.

| Command | Reply |
|---------|-------|
| `PING` | `OK PONG` |
| `VERSION` | `OK se050-signer <version>` |
| `INFO` | `OK applet=… config=… securebox=… uid=…` |
| `KEYGEN` | `OK created 0x53420001` or `OK exists 0x53420001` |
| `PUBKEY` | `OK <64 hex>`: public key, RFC 8032 order |
| `SIGN <hex>` | `OK <128 hex>` after approval, or `ERR unsupported message: …`, `ERR rejected on the device`, `ERR not approved within 30 s` |
| `I2CSCAN` | `OK I2C 0x48` |
| `HELP` | list of commands |

## Tests

`tests/decoder` tests the firmware's transaction decoder on the PC (Linux, macOS, or WSL on
Windows), with no board connected:

```
cd tests/decoder
make test      # decode vectors.txt, then fuzz under AddressSanitizer and UBSan
make vectors   # regenerate vectors.txt (needs Rust)
```

`vectors.txt` contains messages built with `solana-sdk` and `spl-token`, the same crates the CLI
uses:
- the two accepted shapes, with their expected amount and recipient;
- 14 messages the board must reject, each with the expected reason. Examples: another destination
  account, an unknown mint, wrong decimals, an unchecked transfer, another signer, a versioned
  message, trailing bytes, a truncated message.

After the vectors, 200,000 random changes and truncations of each accepted message run under the
sanitizers. The decoder must never read out of bounds or crash.

The host's unit tests run with `cargo test` in `host/`.

GitHub Actions ([.github/workflows/test.yml](.github/workflows/test.yml)) runs on every push and
pull request:
- the decoder test, which also checks that `vectors.txt` matches the generator;
- the host build and unit tests on Linux and Windows (the Windows run keeps `se050-signer.exe` as a
  build artifact);
- the firmware build with PlatformIO.

## Limits and next steps

- **Plain SE050 session.** I2C traffic between the ESP32 and the SE050 is not encrypted or authenticated. Someone with physical access to the I2C bus could ask the SE050 for signatures without pressing the button. Someone who can reflash the ESP32 could also remove the approval step. The next steps are:
  - a Platform SCP03 session with keys provisioned for this board, and a key policy that allows signing only within that session;
  - ESP32 secure boot and flash encryption, so that neither the firmware nor the SCP03 keys can be replaced or read. This firmware writes no secret to flash, so it does not need them yet.
- **The key cannot be recovered.** There is no seed phrase or backup by design. If the SE050 or object `0x53420001` is lost, so is the address. This is acceptable for devnet; real funds would need a second signer, such as a multisig.
- **Narrow decoder.** It handles legacy messages only (no v0 or address lookup tables), SOL transfers, and devnet USDC transfers. Each new transaction type needs decoder code and a screen.
- **Unchecked blockhash.** The board does not check the recent blockhash.

## License

MIT, see [LICENSE](LICENSE). Third-party parts:
- NXP Plug&Trust middleware (submodule): BSD 3-Clause, see `firmware/components/plug-and-trust/nxp/LICENSE.txt`.
- Terminus Font bitmaps: SIL Open Font License 1.1, see `firmware/src/fonts/OFL.txt`.

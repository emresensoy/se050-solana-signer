//! Line protocol client for the signer firmware.
//!
//! The host sends one command per line. The board answers with a line that starts with
//! `OK ` or `ERR `; every other line (boot log, middleware log, `EVT ...`) is ignored.

use std::io::{ErrorKind, Read, Write};
use std::net::TcpStream;
use std::time::{Duration, Instant};

use anyhow::{anyhow, bail, Context, Result};
use sha2::{Digest, Sha256};

pub const PUBKEY_LEN: usize = 32;
pub const SIG_LEN: usize = 64;
/// Largest message the SE050 accepts for PureEdDSA (see firmware `SE050_EDDSA_MAX_MSG_LEN`).
pub const MAX_MSG_LEN: usize = 872;

const READ_SLICE: Duration = Duration::from_millis(50);
const REPLY_TIMEOUT: Duration = Duration::from_secs(10);
/// The board waits up to 30 s for the user to approve a signature on the device.
const SIGN_TIMEOUT: Duration = Duration::from_secs(45);

trait Link: Read + Write + Send {}
impl<T: Read + Write + Send> Link for T {}

pub struct Board {
    link: Box<dyn Link>,
    pending: Vec<u8>,
}

impl Board {
    /// `port` is a serial port (`COM7`, `/dev/ttyACM0`) or `tcp:<host>:<port>` for a serial bridge.
    pub fn open(port: &str) -> Result<Self> {
        let link: Box<dyn Link> = if let Some(addr) = port.strip_prefix("tcp:") {
            let s = TcpStream::connect(addr).with_context(|| format!("connect {addr}"))?;
            s.set_read_timeout(Some(READ_SLICE))?;
            Box::new(s)
        } else {
            let mut s = serialport::new(port, 115_200)
                .timeout(READ_SLICE)
                .open()
                .with_context(|| format!("open {port}"))?;
            // On the ESP32-S3 USB Serial/JTAG, RTS drives the chip reset and DTR the boot strap:
            // keep both released so opening the port does not reset the board.
            s.write_request_to_send(false)?;
            s.write_data_terminal_ready(false)?;
            Box::new(s)
        };
        let mut board = Board { link, pending: Vec::new() };
        board.sync()?;
        Ok(board)
    }

    /// Wait until the firmware answers PING (it may still be booting).
    fn sync(&mut self) -> Result<()> {
        let deadline = Instant::now() + Duration::from_secs(5);
        loop {
            self.pending.clear();
            match self.command_timeout("PING", Duration::from_millis(700)) {
                Ok(r) if r == "PONG" => return Ok(()),
                _ if Instant::now() < deadline => continue,
                Ok(r) => bail!("unexpected PING reply: {r}"),
                Err(e) => return Err(e.context("board does not answer PING")),
            }
        }
    }

    /// Send a command and return the text after `OK `.
    pub fn command(&mut self, cmd: &str) -> Result<String> {
        self.command_timeout(cmd, REPLY_TIMEOUT)
    }

    fn command_timeout(&mut self, cmd: &str, timeout: Duration) -> Result<String> {
        self.link.write_all(cmd.as_bytes())?;
        self.link.write_all(b"\n")?;
        self.link.flush()?;
        let deadline = Instant::now() + timeout;
        loop {
            let line = self.read_line(deadline)?;
            if let Some(rest) = line.strip_prefix("OK ") {
                return Ok(rest.to_string());
            }
            if let Some(rest) = line.strip_prefix("ERR ") {
                bail!("board: {rest}");
            }
        }
    }

    fn read_line(&mut self, deadline: Instant) -> Result<String> {
        loop {
            if let Some(pos) = self.pending.iter().position(|&b| b == b'\n') {
                let raw: Vec<u8> = self.pending.drain(..=pos).collect();
                return Ok(String::from_utf8_lossy(&raw).trim().to_string());
            }
            if Instant::now() >= deadline {
                bail!("timeout waiting for the board");
            }
            let mut buf = [0u8; 512];
            match self.link.read(&mut buf) {
                Ok(0) => bail!("board connection closed"),
                Ok(n) => self.pending.extend_from_slice(&buf[..n]),
                Err(e) if matches!(e.kind(), ErrorKind::TimedOut | ErrorKind::WouldBlock) => {}
                Err(e) => return Err(e.into()),
            }
        }
    }

    pub fn pubkey(&mut self) -> Result<[u8; PUBKEY_LEN]> {
        decode_fixed(&self.command("PUBKEY")?)
    }

    /// PureEdDSA signature over `msg`, computed inside the SE050 after the user approves it on
    /// the device (short press of USER; a 2 s hold rejects).
    pub fn sign(&mut self, msg: &[u8]) -> Result<[u8; SIG_LEN]> {
        if msg.is_empty() || msg.len() > MAX_MSG_LEN {
            bail!("message is {} bytes; the SE050 signs 1..={MAX_MSG_LEN}", msg.len());
        }
        let digest = Sha256::digest(msg);
        eprintln!(
            "approve on the board: {} bytes, SHA-256 {} {} ... (press USER to sign, hold 2 s to reject)",
            msg.len(),
            hex::encode(&digest[..8]),
            hex::encode(&digest[8..16])
        );
        decode_fixed(&self.command_timeout(&format!("SIGN {}", hex::encode(msg)), SIGN_TIMEOUT)?)
    }
}

fn decode_fixed<const N: usize>(hex_str: &str) -> Result<[u8; N]> {
    let bytes = hex::decode(hex_str.trim()).context("board reply is not hex")?;
    bytes
        .try_into()
        .map_err(|b: Vec<u8>| anyhow!("board reply is {} bytes, expected {N}", b.len()))
}

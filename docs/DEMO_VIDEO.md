# 30-second demo video script

The recorded video is [docs/media/se050-demo.mp4](media/se050-demo.mp4).

Setup:
- Screen recording of a terminal, with the board next to the keyboard.
- Camera close enough that the TFT text is readable.
- The terminal uses a large font.

Before recording:
- Fund the board with devnet SOL and USDC.
- Choose a recipient wallet address.
- Set `SE050_SIGNER_PORT`, so commands have no `--port`.

| Time | Picture | On-screen text / voice-over |
|------|---------|-----------------------------|
| 0–4 s | Board close-up: TFT shows `SE050 Signer`, the address, blue LED. | "An NXP SE050 secure element on our EserLink board holds a Solana key. The private key never leaves the chip." |
| 4–9 s | Terminal: `se050-signer info`, then `se050-signer address`. Applet 3.1.1 and the base58 address appear. | "The key was generated inside the chip. This is its devnet address." |
| 9–15 s | Terminal: `se050-signer send-usdc <wallet> 1`. Cut to the board: yellow LED, `SEND USDC?`, `1`, recipient address. | "The board decodes the transaction and shows the amount and the recipient before it signs." |
| 15–19 s | Finger presses USER. TFT turns green `SIGNED`, LED green. | "One press, and the SE050 signs." |
| 19–25 s | Terminal: `confirmed …` and the explorer link. Browser: Solana Explorer on devnet, transaction successful, 1 USDC transfer. | "Signed in hardware, sent to Solana devnet, confirmed." |
| 25–30 s | Board: send a second request, hold USER for 2 s, TFT red `REJECTED`. Terminal: `rejected on the device`. End card: repository URL. | "Hold the button and nothing is signed. Open source, MIT: github.com/emresensoy/se050-solana-signer" |

Notes:
- If the faucet or RPC is slow, cut the wait. Do not speed up the board footage.
- For the reject shot (25–30 s), use `send-sol <wallet> 0.01` so the screen text differs from the first request.
- Record on devnet only. The explorer URL must end in `?cluster=devnet`.

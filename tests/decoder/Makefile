# Host test for the firmware's Solana message decoder. Needs gcc or clang with sanitizers
# (Linux, macOS, or WSL on Windows). `make vectors` also needs Rust.

CC     ?= cc
SRC    := ../../firmware/src
CFLAGS := -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -I$(SRC)

.PHONY: test vectors clean

test: txtest
	./txtest vectors.txt

txtest: txtest.c $(SRC)/solana_tx.c $(SRC)/solana_tx.h
	$(CC) $(CFLAGS) txtest.c $(SRC)/solana_tx.c -o $@

# Regenerate vectors.txt from solana-sdk / spl-token (the same crates the host CLI uses).
vectors:
	cargo run --quiet --release --locked --manifest-path gen/Cargo.toml > vectors.txt

clean:
	rm -f txtest

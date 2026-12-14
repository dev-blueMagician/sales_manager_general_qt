# Monocypher (vendored)

[Monocypher](https://monocypher.org) 4.0.2, by Loup Vaillant and the contributors in [AUTHORS.md](AUTHORS.md),
dual licensed CC0-1.0 or BSD-2-Clause ([LICENCE.md](LICENCE.md)). It is the program's only source of cryptography.

The files were copied unchanged from `monocypher-4.0.2.tar.gz`, downloaded from monocypher.org on 2026-12-06. The
archive matched its published SHA-512
(`bf275d4c53ff94af6cdc723a4e002e9f080f4d1436c86c76bb37870b34807f1d7b32331d8ff8a1aeb369e946f3769021e03e63efac25b82efc5abf54dc084714`).

| File | From the archive | SHA-256 |
| --- | --- | --- |
| `monocypher.c` | `src/` | `afe2b098c8569577a84488e0b98d276d1fba6506adea68bb9241a52111734c59` |
| `monocypher.h` | `src/` | `f78bb31255cfb7beba66afd2137f5194c8a025cf40488b6cc1e295234d43f374` |
| `monocypher-ed25519.c` | `src/optional/` | `7c9b16056cbd27521919e8a6f56a228808b9e718afc42e3d33f28c08e5abdee2` |
| `monocypher-ed25519.h` | `src/optional/` | `bd546edcd468d64e28caa3dbf4b1d6bfad7435c0ce994723fd81aae26405121b` |
| `LICENCE.md` | top level | `5f8360e4c06ddcc584bdb4b210c6af824c4bb301e6a9a521869b6d90795ca4b3` |
| `AUTHORS.md` | top level | `75a4d04559754a1016006f2c0e194cc7b459583cf9b1e2ce4ec10c74cb3de578` |

What the program uses:

- Ed25519 with SHA-512 (`crypto_ed25519_*`) for licence keys and password reset codes
- Argon2id (`crypto_argon2`) for passwords, PINs and the key generator's passphrase
- XChaCha20-Poly1305 (`crypto_aead_lock`, `crypto_aead_unlock`) for the key generator's private key file
- BLAKE2b (`crypto_blake2b`) for the machine code
- `crypto_wipe` to clear secrets from memory.

To upgrade, replace the four source files from a new release, update this table, and run the tests.

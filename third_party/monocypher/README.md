# Monocypher (vendored)

- Upstream: https://github.com/LoupVaillant/Monocypher
- Version: 4.0.2 (commit 0d85f98c9d9b0227e42cf795cb527dff372b40a4)
- Licence: BSD-2-Clause or CC0-1.0, see LICENCE.md
- Files: `src/monocypher.{c,h}` and `src/optional/monocypher-ed25519.{c,h}`, unmodified.

ironboot uses only `crypto_ed25519_check` (RFC 8032 Ed25519 verification) and
the incremental SHA-512 API. Cryptography is the one part of a secure
bootloader that should never be home-made; Monocypher was chosen because it is
small, audited (Cure53, 2020), dependency-free and portable to Cortex-M.

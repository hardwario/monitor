# ADR-0284 — AES-128-CCM through OpenSSL 3 libcrypto, runtime-loaded; shipped on Windows and macOS

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Context

The STICKER owner and vendor channels are AES-128-CCM (RFC 3610, 16 B tag, 9 B nonce
`serial ‖ counter ‖ dir`, AAD = 8 B header). Qt has no AES; on Windows and macOS Qt uses the OS TLS, so OpenSSL is
usually absent there. Linux always has `libcrypto.so.3`.

## Options considered

1. OpenSSL 3 libcrypto: system on Linux, bundled (dynamic) in the Windows and macOS packages (chosen).
2. OpenSSL from the system only; encrypted NFC unavailable when missing.
3. mbedTLS, static via CPM.
4. Own AES implementation (rejected: never write own crypto).

## Decision

- A small `libs/crypto` module exposes `[[nodiscard]] std::expected<…, Error> aesCcmEncrypt/Decrypt(key, nonce,
  aad, data)` with fixed parameters (AES-128, M=16, L=6). Only it touches libcrypto, through runtime-loaded EVP
  functions with own declarations (ADR-0028 pattern), RAII wrappers for `EVP_CIPHER_CTX`.
- Lookup: Linux `libcrypto.so.3` from the system; Windows `libcrypto-3-x64.dll` and macOS `libcrypto.3.dylib` next to
  the executable, shipped in the installer / app bundle. Minimum OpenSSL 3.0, checked at load.
- The shipped OpenSSL build is pinned (version + hash) in the packaging scripts; its Apache-2.0 licence goes into the
  third-party notices. It is a binary, so it is fetched at packaging time, never committed (CLAUDE.md, ADR-0006 spirit).
- Key material lives in zeroised buffers (`SecretKey` type, ADR-0286).

## Consequences

- Packaging (plan 0015 scripts, Windows installer, macOS bundle and notarisation) gains one library; a security update
  of OpenSSL means a Monitor release on Windows/macOS.
- Unit tests use the firmware / Manager-app golden vectors (owner key `00..0f`, vendor key `10..1f`).

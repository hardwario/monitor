# ADR-0504 — Shipped OpenSSL libcrypto: OpenSSL 3.5 LTS, built from the official source in CI

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (plan 0073, preparing 2.1.0-alpha.1)
- **Amends:** ADR-0342 (names the source and version line of the "pinned OpenSSL build")

## Context

ADR-0342 ships OpenSSL 3 libcrypto in the Windows and macOS packages, pinned by version and SHA-256, but does not say
where the binary comes from. Plan 0041 step 15 was never implemented: `release.yml` does not set `HWIO_LIBCRYPTO`, so
the Windows and macOS packages of 2.1.0-alpha.1 would have no libcrypto and every encrypted STICKER function would
fail with `dependency.crypto_not_found`. The macOS and Windows CI test jobs fail for the same reason (131 failing
STICKER tests on macOS, and the job timed out).

## Options considered

Source:
1. Build libcrypto from the official openssl.org source tarball in CI, SHA-256 pinned (chosen).
2. Prebuilt third-party binaries (Windows: FireDaemon; macOS: Homebrew bottles), SHA-256 pinned.

Version line:
1. OpenSSL 3.5 LTS, latest 3.5.x patch (chosen; supported until April 2030).
2. The newest 3.x release.

## Decision

- OpenSSL **3.5 LTS**, one pinned patch release (version and SHA-256 of the source tarball in one place in the
  repository, verified before building).
- Built from the official tarball in GitHub Actions by a script in the repository: libcrypto only (`no-shared` is not
  used; only the shared libcrypto is kept, no libssl, no apps, no tests installed).
  - macOS: universal `libcrypto.3.dylib` (arm64 + x86_64, `lipo`), minimum macOS as the app, install name
    `@rpath/libcrypto.3.dylib`; signed with the app.
  - Windows: `libcrypto-3-x64.dll` for x64, MSVC ABI.
- The build is cached by version + script hash. The release packaging jobs pass it as `HWIO_LIBCRYPTO` with its
  SHA-256 and `HWIO_OPENSSL_VERSION`; the macOS and Windows CI test jobs use the same build so the encrypted STICKER
  tests run there too.
- Nothing is committed: the source and the binary are fetched / built at CI time (CLAUDE.md, ADR-0006 spirit).

## Consequences

- No trust in a third-party binary builder; a cache miss costs one OpenSSL build per OS (minutes).
- A security fix in OpenSSL 3.5 means bumping the pinned patch release and a Monitor release on Windows and macOS
  (ADR-0342).
- OpenSSL's licence (Apache-2.0) stays in the third-party notices.

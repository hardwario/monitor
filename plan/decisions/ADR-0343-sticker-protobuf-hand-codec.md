# ADR-0343 — Hand-written protobuf codec for the STICKER `app_config.proto` (config_version 4)

- **Status:** Accepted
- **Date:** 2026-11-06
- **Decided by:** Matej Strnad (STICKER NFC planning session, plans [0041](../features/0041-sticker-nfc-backend-cli.md)–[0043](../features/0043-sticker-nfc-gui-tools.md))

## Context

Mailbox payloads are protobuf `Command` / `Response` from the firmware's `app/src/app_config.proto` (v2.0.0,
identical to the Manager app's vendored copy). Options were the protobuf C++ runtime, nanopb (Python at build time) or
a hand codec.

## Decision

- `libs/sticker` contains a hand-written proto3 wire codec (varint, zigzag, length-delimited, fixed32/64) and typed
  C++ structs for the messages used, with bounded sizes (frame ≤ 256 B, repeated fields capped by the schema limits).
  Unknown fields are skipped, never an error.
- The `.proto` and `app_config.yml` of v2.0.0 are vendored as reference text under `libs/sticker/schema/` with
  their source commit; a unit test checks that every field number used by the codec matches the vendored `.proto`
  (parsed by a tiny test-only reader), so a schema bump is caught.
- Golden byte vectors from `docs/mailbox.md` §4.4 and the Manager tests are unit tests.
- Only `config_version == 4` is accepted; another value is `sticker.unsupported_config_version`.

## Consequences

- No new runtime dependency and no build-time Python; schema changes need code changes (deliberately reviewed).

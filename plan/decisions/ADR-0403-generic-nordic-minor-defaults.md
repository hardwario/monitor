# ADR-0403 — Generic Nordic chips: minor defaults

- **Status:** Accepted
- **Date:** 2026-11-23
- **Decided by:** pending (plan 0057, D15)

## Context

Small behaviours where py-hardwario 1.7.2's `device` commands and Monitor's CHESTER commands differ.

## Options considered / Decision (proposed, each item can be changed alone)

- (a) `erase` without `--all` erases the code flash on **every** family, also nRF91 (py-hardwario `device`,
  `hardwario/device/cli.py:50-63`; Monitor's `chester lte erase` erases all, as py-hardwario's `chester lte erase`).
- (b) `flash` accepts a 32-hex CHESTER catalog ID (py-hardwario downloads it for every family, `cli.py:16-24`).
- (c) `modem-flash` accepts a Nordic modem zip only (py-hardwario: `.zip` only); a CHESTER bundle is refused with a
  hint to `hwio chester lte flash`.
- (d) `console --device NAME` is accepted but must be the J-Link name of one of the family's parts.
- (e) No `--mcp`, `--mcp-listen`, `--mcp-token` on the console (as `chester app console`; `hwio mcp` instead).
- (f) Automatic J-Link speed (ADR-0090) instead of pynrfjprog's fixed default.
- (g) `hashPrefixIsLog = false`: lines starting with `#` are shell output (no HARDWARIO firmware assumed).

## Consequences

Items (c)–(f) are listed as deviations in `plan/0006-cli.md`.

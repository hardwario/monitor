# ADR-0470 — `hwio sticker config get` hides the LoRaWAN keys unless asked

- **Status:** Accepted
- **Date:** 2026-12-07
- **Decided by:** Matej Strnad (2026-12-07, answer "Hide unless asked" during the implementation of plan
  [0068](../features/0068-sticker-batch-changes-and-device-database.md)). Amends ADR-0346 (CLI `hwio sticker`);
  follows ADR-0469 (LoRaWAN keys are never a command-line argument).

## Context

`hwio sticker config get` printed the four LoRaWAN keys (`lrw_nwkkey`, `radio_appkey`, `lrw_nwkskey`, `lrw_appskey`;
`Setting::secret`) in plain text on standard output and in `--json`. A terminal scroll-back, a CI log or a pasted
output then carries the keys. ADR-0469 already keeps them out of command-line arguments.

## Decision

- `hwio sticker config get` shows the four LoRaWAN keys as hidden (a fixed marker, the same on the terminal and in
  `--json`; never part of the key) and says once on stderr how to get them.
- They are given only when asked: `--with-keys` (standard output and `--json`), or `--out FILE` (the configuration
  export in the Manager format always contains them, so that the file can be applied again with `config set --from` /
  a template).
- Every other CLI output that shows a configuration (`batch scan`, reports, the change log, `db show --log`) stays
  without keys, as before. MCP stays redacted (ADR-0347). The GUI Configuration page is unchanged.

## Consequences

- A script that read the keys from `config get` must add `--with-keys` (never released: STICKER support starts in 2.1).
- The hidden marker must not be accepted by `config set` as a value.

# ADR-0467 — Saved STICKERs: Manager-format CSV import with a review, export with a key choice, export reminder

- **Status:** Proposed
- **Date:** 2026-12-04
- **Decided by:** Matej Strnad (2026-12-04, answers to plan [0068](../features/0068-sticker-batch-changes-and-device-database.md)); Accepted when the plan is approved; D11, D12, D13, D16. Keeps ADR-0350.

## Decision

- **Format:** the Manager's `serial,name,secret_key[,vendor_key][,tags]` (RFC 4180, tags separated by `;`); import
  accepts what `KeyStore` accepted (any column order, unknown columns ignored, `previous_secret_key`).
- **Import** shows a review before anything is stored (new / updated / skipped rows with reasons). Rows whose secret
  key differs from the saved one are listed and the user chooses for the whole import: use the file's keys or keep the
  saved ones; a replaced key is kept as the previous key. An empty name or key never erases a saved one; tags are united.
- **Export** asks each time: with keys (plain-text warning) or without; vendor keys are a separate tick, off by
  default; tags on by default.
- **Delete** of rows that have keys asks with a confirmation that names the loss and suggests exporting first.
- **Guard against loss:** Settings shows the date of the last export with keys and how many keys were added or
  changed since; Doctor reports a database or key protection that cannot be opened. No automatic copies of keys.

## Consequences

- Files move both ways between Monitor and the Manager app.
- An export with keys is the only backup and the only way to another computer; it is plain text by design of the format.

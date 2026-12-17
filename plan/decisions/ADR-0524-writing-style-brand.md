# ADR-0524 — Brand writing style in five languages: app, CLI, docs, release notes

- **Status:** Accepted
- **Date:** 2026-12-14
- **Decided by:** Matej Strnad (interview of 2026-12-14, plan [0081](../features/0081-brand-manual.md) D7, D14). Amends ADR-0027 (glossary gains brand naming and typography rules).

## Context

The manual (p56–58) sets voice, naming and typographic rules for English and Czech; it is silent on German, Polish
and Slovak.

## Options considered

- All five languages (chosen) vs. English and Czech only.
- App, CLI and docs (chosen) vs. app strings only.

## Decision

- Applies to GUI strings, CLI English human-readable output, `hwio::Error` texts, docs in all five languages,
  release notes and `i18n/GLOSSARY.md`.
- HARDWARIO and product families always in capitals; names are never declined, pluralised or made possessive in any
  language ("zařízení CHESTER").
- Sentence case; no exclamation marks; no em dash; "approx." not a tilde; non-breaking space before units and %, and as
  thousands separator; decimal comma in cs / de / pl / sk; absolute dates and 24-hour time; US spelling, no serial
  comma; Czech "vy" lowercase.
- `--json` output and machine-readable columns are not changed.
- A string check in CI flags em dashes, "Hardwario", trailing "!" and listed declined name forms.

## Consequences

- Every `.ts` file and every doc page changes once; translators rephrase sentences to avoid declining names.

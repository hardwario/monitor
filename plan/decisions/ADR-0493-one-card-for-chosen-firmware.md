# ADR-0493 — One card for the chosen firmware

- **Status:** Accepted
- **Date:** 2026-12-09
- **Decided by:** Matej Strnad (2026-12-09: "Approve D1–D18") (plan [0073](../features/0073-test-feedback-2026-12-09.md), D17). Amends ADR-0166.

## Context

After a catalog ID is entered, the catalog lookup row and the downloaded-file summary row both start with the
same name and look like two firmwares (Freelo 34540592).

## Options considered

1. **Hide the lookup row after the download.** Partial.
2. **One card: title, detail line, status badge; lookup row only until the download is done.** Chosen.

## Decision

- Card title: catalog name and version, or the file name; detail line: source, upload date, format, size; address
  range from Advanced; badge for downloading / checked / failed.

## Consequences

- `SourceCard.qml` and `FirmwareSourceViewModel` texts change; QML tests updated.

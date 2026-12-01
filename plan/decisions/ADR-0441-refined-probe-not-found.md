# ADR-0441 — An empty probe list is explained everywhere: probe.driver_missing and a refined probe.not_found

- **Status:** Accepted
- **Date:** 2026-11-13
- **Decided by:** Matej Strnad (plan [0047](../features/0047-jlink-usb-presence-diagnostics.md), D2 and D4)

## Context

`probe.not_found` always says "The USB cable is disconnected or the J-Link is not powered." With the
USB scan of ADR-0370, Monitor can tell three cases apart when the library lists no probe: no SEGGER
device on USB, a SEGGER device without a working driver (Windows), and a SEGGER device with a working
driver that the library does not list.

## Options considered

- **Where:** only in the checks (`hwio doctor`, `hwio diag report`, setup and connect wizards); also in
  every place that reports `probe.not_found` (GUI connect error panel, `hwio jlink list`, console, flash).
- **"Connected but not listed":** the same code `probe.not_found` with another cause and suggestion;
  a new code `probe.not_listed`.

## Decision

- Everywhere: whenever an empty probe list becomes an error, the USB scan runs once and the error is refined.
- A new error code `probe.driver_missing` (`ErrorCode::ProbeDriverMissing`) for a SEGGER device whose
  driver is missing or reports a problem (Windows).
- "Connected but not listed" stays `probe.not_found`, with its own cause and suggestion; no new code.

## Consequences

- The scanner interface lives where `libs/device` can use it (`libs/core`), injected into the places
  that turn an empty list into `probe.not_found`; it is not called when probes are listed.
- `probe.driver_missing` needs an entry in the error table, a docs anchor in all five languages and
  translations.
- Scripts that check `probe.not_found` keep working; only the driver case gets a new code.

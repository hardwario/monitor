# ADR-0534 — The clock of the session worker can be injected

- **Status:** Accepted
- **Date:** 2026-12-31
- **Decided by:** Matej Strnad (plan 0083, D3)

## Context

`jlink::Clock` exists so that tests can run timeouts on simulated time, and `JLinkProbe` and `RttChannel` take one. The
session worker always used `SystemClock`. The `ConnectTimeout` tests therefore measured real time and failed when a CI
runner stalled (three CI runs, Windows and macOS).

## Options considered

1. Inject the clock into the session worker; the tests run on `FakeClock`.
2. Keep real time and use a larger margin. Failures become rarer, not impossible.

## Decision

Option 1. `OpenHooks` and `WorkerConfig` (both internal) carry an optional clock; without one the worker uses
`SystemClock`. No public interface changes.

## Consequences

- The connect timeout formula is checked exactly, whatever the load of the machine, and without waiting.
- Waits on the command queue stay in real time; a test on simulated time must not depend on them.
- The test's clock must outlive the session, because the worker thread uses it.

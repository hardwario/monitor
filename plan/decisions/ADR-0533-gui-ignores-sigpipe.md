# ADR-0533 — The GUI ignores SIGPIPE

- **Status:** Accepted
- **Date:** 2026-12-31
- **Decided by:** Matej Strnad (plan 0083, D2)

## Context

On Linux and macOS a write to a pipe whose reader is gone raises SIGPIPE, and its default action ends the process. The
CLI ignores the signal (review R32). The GUI did not: started as `hwio-monitor 2>&1 | head`, it was killed at the next
log line (exit code 141), without closing its device sessions.

## Options considered

1. Ignore SIGPIPE in the GUI, as the CLI does.
2. Ignore it only in the Qt Quick tests, where it was found.

## Decision

Option 1. The GUI ignores SIGPIPE from the start of `main()` to the end of the process. The write then fails with
`EPIPE`, which the caller handles or ignores like any other failed write. The Qt Quick test program does the same.

## Consequences

- A closed output pipe no longer ends the application; only the log lines for that pipe are lost.
- Code that writes to a pipe or a socket must check the result; it cannot rely on the signal.
- Windows has no SIGPIPE; nothing changes there.

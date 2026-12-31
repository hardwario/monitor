# 0083 — Fix four unstable tests

- **Status:** In progress (approved by the user 2026-12-31; verified on Linux, Windows and macOS CI open)
- **Milestone:** maintenance (needed by plan 0082: a flaky test makes the night red, no exceptions)
- **Author:** Claude, for Matej Strnad (2026-12-29)
- **Related ADRs:** ADR-0357 (relay thread), ADR-0166/0170 (command tree cache), ADR-0034 (session timing);
  new: ADR-0533 (GUI ignores SIGPIPE), ADR-0534 (session clock can be injected)
- **Depends on:** nothing. `strnad/impl-0073-j1-power-down` changes `session_worker.cpp` and
  `session_internal.h` too (other lines), see D4.

## Context

The nightly workflow (plan 0082) runs every test several times. Four tests fail now and then. All numbers below were
measured on `93531700`, Linux, preset `linux-tsan`. "Forced" means the suspected order of events was provoked with a
temporary change or a signal; those changes are not in the tree.

### 1. `RemoteCli.JoinShowsTheLinesOfAMobileAppHost`: data race in `hwio` (product code)

`RelayWorker::handleSocketIo()` moves the event payload into the event queue, but its local `packet->data` still shares
the same implicitly shared JSON container. The relay thread drops that reference when the function returns, while the
main thread may already read the payload in `rawSyncStats()`. The reference count is atomic inside Qt, so we know of no
wrong behaviour for users; TSan cannot see the ordering inside the uninstrumented Qt library.

| Run | Failed |
|---|---|
| unmodified, idle machine, 5 in parallel | 0 of 200 |
| unmodified, busy machine, 5 in parallel | 5 of 100 here; 17 of 100 in the session that reported it |
| forced: relay thread waits 30 ms after `post()` | 40 of 40, stack with `rawSyncStats` |
| forced, and `packet->data` released before `post()` | 0 of 60 |

The sending direction has the same pattern: `RelayClient::emitEvent()` queues a `QJsonValue` its caller still holds.
No failure of it was seen.

### 2a. `tst_gui.tst_mcp`: `QTestData::~QTestData()` against the probe scanner (test code)

Qt Test's message handler reads the tag of the current data row for every log message, also from other threads, and the
main thread deletes that row when it ends: a real use-after-free in the test program. `tst_gui.cpp` already has the
cure (`routeWorkerThreadMessages()`), but each test file must call it and only 3 of 29 do. Seen in 2 of 21 normal runs.

### 2b. `tst_gui.tst_mcp`: SIGPIPE and a hang (tool, Qt Test; the application is affected too)

- The only pipe this process writes to is the input of `llvm-symbolizer`, which TSan starts to match suppressions.
  When the symbolizer is gone, TSan's next write raises SIGPIPE. Qt Test handles SIGPIPE as a crash: it prints
  "=== Stack trace ===" and starts `gdb` on the process, which hangs.
- Forced (symbolizer killed): the reported output and hang, in `test_tabBadgeCancelAndInputHint`. With SIGPIPE ignored:
  3 of 3 runs pass. **Not known:** why the symbolizer ended in the original runs (0 of 21 here, no out-of-memory kill in
  the kernel log).
- **The real application can be hit, by another pipe.** `hwio-monitor` leaves SIGPIPE at its default action. Started
  with its error output piped to a program that ends (`hwio-monitor 2>&1 | head`), it was killed at its next log line
  (exit code 141), without closing sessions. The CLI has ignored SIGPIPE since review R32.

### 3. `ConsoleViewModelTest.LearnsLazilyWhenReadingOnConnectIsOff`: shared cache folder (test isolation)

All test processes use one command tree cache on disk (`CommandTreeCache::defaultDirectory()`) and the tests of this
class use the same firmware name. Another process can store the tree between `forgetCachedTree()` and the connect; then
nothing has to be read and line 474 fails.

| Run next to `LearnsTheCommandTreeOnConnect` | Failed |
|---|---|
| shared folder | 3 of 12, all at line 474 |
| own folder each | 0 of 12 |

### 4. `ConnectTimeout.MarginCoversOtherDelays`: real time on a busy CI runner (test design)

The test needs about 0.8 s and allows 1.415 s of real time. In CI run 50145931385 it took 6.0 s and reported "not
connected within 1415 ms". The group failed the same way in runs 45229611829 (Windows) and 45382374318 (macOS, three
tests). Forced (process stopped for 1.3 s): the same message, 3 of 3. No wait in this path explains 6 s, so a stall of
the runner is the likely cause; the log cannot prove it. Longer timeouts would only make it rarer.

## Goals / Non-goals

- Goal: remove the cause of each failure. No retries, no new suppressions, no longer timeouts.
- Non-goal: other tests that measure real time; plan 0082 itself.

## User experience

No visible change, except that the GUI no longer ends when its output pipe closes (D2).

## CLI

None.

## Design

1. `libs/remote/src/relay_client.cpp`: build the `RelayIncomingEvent`, clear `packet->data`, then `post()`.
   With D1: `emitEvent()` encodes the packet on the calling thread and `RelaySend` carries only the finished text, so no
   JSON is shared between the threads. The queue bounds stay the same.
2. a) Every `tst_*.qml` calls `testSupport.routeWorkerThreadMessages()` first in `initTestCase()`. The loop in
   `app/gui/tests/CMakeLists.txt` stops the configure with an error for a file without the call.
   b) `tst_gui.cpp` ignores SIGPIPE in `qmlEngineAvailable()` (Qt Test installs its handler before that; POSIX only).
   With D2: the GUI ignores SIGPIPE at the start of `main()`.
3. `AppOptions::commandTreeDirectory` (empty = the default folder), passed on through `ConsoleContext`. The GUI tests use
   a folder in their temporary directory; `forgetCachedTree()` is no longer needed and is removed.
4. With D3: `OpenHooks::clock` and `WorkerConfig::clock` (default `SystemClock`). The `ConnectTimeout` tests run on the
   existing `FakeClock`, `ScriptedApi` delays advance that clock, and the simulated time of the attempt is compared with
   the formula: longer than without the tested term, not longer than the timeout. A stall can no longer change it.

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user) | ADR |
|---|---|---|---|---|
| D1 | The sending direction of the relay | **a)** fix it now with the same idea (recommended); b) only the direction that failed | **a** (2026-12-31) | — |
| D2 | SIGPIPE in the real GUI | **a)** ignore it, as the CLI does (recommended); b) only in the tests | **a** (2026-12-31) | 0533 |
| D3 | `ConnectTimeout` tests | **a)** simulated time, small change in the session worker (recommended); b) keep real time with a larger margin, rarer but not fixed | **a** (2026-12-31) | 0534 |
| D4 | Order with `impl-0073-j1-power-down` | **a)** do D3 now; J1 changes other lines of the same two files, so a merge should be simple (recommended); b) wait for J1 to be merged | **a** (2026-12-31) | — |

## Implementation steps

- [x] S1 Relay payloads (1, D1)
- [x] S2 Message routing in all Qt Quick test files, with the configure check (2a)
- [x] S3 SIGPIPE in `tst_gui` and the GUI (2b, D2), with a test that a closed error output does not end the GUI
- [x] S4 Command tree folder (3)
- [x] S5 Simulated clock (4, D3)
- [ ] S6 Verification, ADRs, plan status (done on Linux; Windows and macOS CI open)

## Tests and verification

- 1: 100 runs next to the same load that gave 5 of 100, and 40 with the temporary 30 ms wait: 0 failures. The wait is removed again.
- 2: `tst_mcp` 100 times, 5 at once: 0 failures; 3 runs with the symbolizer killed pass.
- 3: 100 runs under load, next to the other tests of the class: 0 failures.
- 4: the `ConnectTimeout` tests 100 times, and with the process stopped for 1.3 s: 0 failures. Removing one term from
  the formula must still fail its test. **Windows can only be confirmed in CI.**
- Full `linux-debug` and `linux-tsan` ctest, `linux-tidy` without findings, `clang-format`, `all_qmllint`.

### Results (2026-12-31, Linux)

- 1: 100 of 100 under load (load average about 24); 40 of 40 with the temporary 30 ms wait, which is removed again.
- 2: `tst_mcp` 100 of 100, 5 at once, no data race and no SIGPIPE; 3 of 3 with the symbolizer killed.
- 3: 100 of 100 in four processes next to `LearnsTheCommandTreeOnConnect`, all with the same home folder.
- 4: all 8 `ConnectTimeout` tests 100 times each without a failure. `MarginCoversOtherDelays` 60 of 60 in each of three
  processes that were stopped for 1.3 s. Each term removed from the formula makes its own test fail.
- Full ctest: `linux-tsan` 0 of 2316 failed (21 skipped), `linux-debug` 0 of 2395 failed (17 skipped); the skipped
  tests need hardware, another platform or a folder of test files, or are disabled in that build.
- `linux-tidy`: no findings.
- `clang-format`, `all_qmllint`, `check-includes.sh` and `check-lfs.sh --untracked` pass.
- Not checked: Windows and macOS (CI), the hardware tests (`console_hil_test` is only compiled).

## Risks and open points

- If the symbolizer ends during a TSan run, suppressions that match by function name may no longer match, and the run
  can report a known Qt race. The run then fails with a report instead of hanging.

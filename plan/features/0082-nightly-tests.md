# 0082 — Nightly tests without hardware

- **Status:** In progress (2026-12-28, phases A and B written); approved 2026-12-28, Matej Strnad: "Approve as recommended" (N1–N6); N3 "Night is red until fixed"
- **Milestone:** none (test infrastructure; no change of the product)
- **Author:** Claude, for Matej Strnad, 2026-12-28
- **Related ADRs:** ADR-0531 (nightly run), ADR-0532 (reporting); existing ADR-0125, ADR-0140, ADR-0152, ADR-0530
- **Depends on:** nothing. Plan 0073 S1 (J1) adds its own regression tests to the normal suite.

## Context

Freelo 38089237 (due 2026-12-28): a structure for regular tests without hardware that also cover the complete UI, run
in the evening when `main` got a commit, and open for weekly tests with real hardware (Freelo 38089238, due
2027-01-08). The draft named there (`plan/features/0029-nightly-tests.md` on the local branch
`v2/nightly-tests-plan`) is neither on GitHub nor on the author's machine; this plan is written without it. If it
turns up, its 14 open questions are to be compared with the table below.

What `ci.yml` does on every pull request and push to `main` (run 50145931385, 2026-12-17, about 90 minutes in total):

| Job | Build | Test |
|---|---|---|
| linux debug / release / coverage | 11–17 min | 12–17 min |
| linux asan / tsan | 22 / 11 min | 22 / 21 min |
| linux tidy | 58 min | 17 min |
| macos debug / asan / release | 12 / 15 / 30 min | 29 / 35 / 20 min |
| windows debug / release | 11 / 14 min | 33 / 18 min |
| linux fuzz | 1 min | 2 × 1 min + 10 min |

What it does not do:

1. **Every test runs once.** A race or timing fault that shows in one run of twenty is found by chance and looks like
   a broken commit. The last run on `main` failed that way: `ConnectTimeout.MarginCoversOtherDelays`, windows-debug.
2. **The screenshot tests never run.** The five `tst_*screenshots*.qml` files and the screenshot cases of the wizard
   tests skip themselves without `HWIO_SCREENSHOT_DIR`, which CI does not set.
3. **The real `hwio-monitor` binary is never driven.** The QML tests load the main window in a test process.
4. **Fuzzing is a smoke run**, and its corpus is thrown away each time.
5. **Nothing runs for long.** Growing memory or a stalled console after an hour would not be noticed.

## Goals / Non-goals

Goals: find rare failures before a tester does; run the whole UI on three systems; one place that says whether the
last night was good; an obvious place to add the hardware jobs.

Non-goals: repeating what CI already does once per push (tidy, lint, coverage, packages); comparing screenshots pixel
by pixel; tests with hardware (outline in "Later: weekly hardware tests"); a merge gate.

## User experience

No change of the product. For developers: one GitHub issue "Nightly tests are failing" while the last run is red.

## CLI

none

## Design

### Workflow `.github/workflows/nightly.yml`

- Triggers: `schedule` `23 19 * * *` (UTC: 20:23 in winter, 21:23 in summer in Czechia; off the full hour, when GitHub
  delays scheduled runs) and `workflow_dispatch` (inputs: `force`, `fuzz_minutes`, `repeat`).
- `schedule` runs only from the file on `main`, and GitHub disables it in a public repository after 60 days without
  activity. The last point does no harm: no commits, no run.
- `concurrency`: own group `nightly-${{ github.ref }}`, `cancel-in-progress: false`.
- Permissions: `contents: read` for the workflow; `actions: read` only for `gate`; `issues: write` only for `report`,
  which checks out only `tools/nightly` and builds nothing.
- Third-party actions: only those already used by `ci.yml`, with the same pinned commits.

| Job | Runs | Limit |
|---|---|---|
| `gate` | Skips everything when the last scheduled run that ended with success or failure had the same commit | 5 min |
| `stress` (matrix) | N1, N2: tests repeated in random order | 290 min |
| `ui` (matrix) | N3: screenshot tests and the start of the real application | 60 min |
| `fuzz` (matrix) | N4: one job per target | 90 min |
| `soak` | N5: long console and session run | 90 min |
| `report` | Opens, updates or closes the issue; `if: always()` unless the gate skipped | 5 min |

**`gate`.** `gh run list --workflow nightly.yml --branch main --event schedule --status completed`, first entry with
conclusion `success` or `failure`; same `headSha` → `run=false`. A cancelled run does not count. `workflow_dispatch`
with `force`, or any API error, → `run=true`: when in doubt it tests.

**`stress`.** The presets of `ci.yml`, built the same way, then
`ctest --preset X --schedule-random --repeat until-fail:N -LE "hil|package"`. A test must pass N times in a row; no
retry hides a failure. The order is random so that dependencies between tests show. No `--parallel`: many tests measure
time. JUnit output (`--output-junit`) goes to the artifacts, and `report` reads the failed names from it.

**`ui`.** For Linux, Windows and macOS (debug preset):
1. All `qml` tests with `HWIO_SCREENSHOT_DIR` set and `QT_QUICK_BACKEND=software`. The images are an artifact for
   people to look at.
2. `tools/nightly/gui-smoke.py` (Python standard library only, like `translation_lint.py`): starts the built
   `hwio-monitor` with a fresh settings directory, the fake J-Link and a fake BLE scenario, lets it run 60 s, and
   fails when it exits early, writes a QML error or a Qt critical message, or does not end within 15 s when asked to.
   Linux under `xvfb-run`; Windows and macOS on the runner's desktop.

**`fuzz`.** `http_parser_fuzz`, `json_rpc_fuzz`, `catalog_page_fuzz`, each in its own job. The corpus is kept between
nights in the Actions cache, merged with `-merge=1` before saving, bounded to 50 MB per target. Crashing inputs are an
artifact. Turning one into a regression test stays manual, through a pull request.

**`soak`.** New test binary `hwio_soak_tests` in `tests/soak`, label `soak`, skipped unless `HWIO_SOAK_MINUTES` is set
(the pattern of the `hil` tests). linux-release-like build with test overrides, so that memory numbers are not those of
a sanitizer:
- `Soak.ConsoleStream`: the fake J-Link prints continuously; the history stays at its documented bound, no line is
  lost without its marker, resident memory after the first 5 minutes grows by less than 10 %.
- `Soak.ReconnectLoop`: open, attach, disconnect, close in a loop; thread and file-handle counts return to their start.
- `Soak.BleReconnectLoop`: the same with the fake BLE backend.

### Reporting (ADR-0532)

One issue with the title "Nightly tests are failing" and the label `nightly`, found by label.

| Last run | Open issue | Action |
|---|---|---|
| red | no | open it: commit, link to the run, failed jobs and test names |
| red | yes | comment with the same content |
| green | yes | comment "green again" with the link, close |
| green | no | nothing |

The repository is public: names, commit and links only, at most 50 test names, never log text. Test names are put
into the text by a script that reads files, never by `${{ }}` inside a shell command. No secrets are needed.

### Later: weekly hardware tests (outline, Freelo 38089238, own plan)

`hil.yml` on the self-hosted runner of ADR-0140: the existing `hil` tests, the PPK2 measurement of J1 (H0 of plan
0073), a longer soak on a real CHESTER. It can reuse `gate` and `report` with another label, so both are written as
scripts in `tools/nightly/` with parameters. ADR-0140 allows only manual runs and release tags; a schedule needs a new
ADR. Whether the runner exists is not known to the author.

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user) | ADR |
|---|---|---|---|---|
| N0 | When | evening if `main` changed / every push / every evening | **Evening, if main changed** (2026-12-28) | ADR-0531 |
| N0b | Report | one GitHub issue / Actions status only / Freelo | **One GitHub issue** (2026-12-28) | ADR-0532 |
| N0c | Scope | plan then daily / plan only / daily and weekly | **Plan, then daily tests**; weekly outlined (2026-12-28) | ADR-0531 |
| N1 | Presets that repeat | **a)** linux-asan, linux-tsan, windows-debug, macos-debug; b) the two Linux ones | **a, as recommended** (2026-12-28) | ADR-0531 |
| N2 | Repetitions | **a)** 3 on Linux and macOS, 5 on windows-debug (33 min each, about 3 h); b) 2 everywhere | **a, as recommended** (2026-12-28) | ADR-0531 |
| N3 | A test that fails only sometimes | **a)** the night is red until it is fixed; b) a list of known flaky tests that are reported but do not make it red | **a, as recommended** (2026-12-28) | ADR-0531 |
| N4 | Fuzz time per target | **a)** 60 min; b) 20 min | **a, as recommended** (2026-12-28) | ADR-0531 |
| N5 | Soak tests (new test code) | **a)** in this plan as phase B, 60 min; b) later | **a, as recommended** (2026-12-28) | ADR-0531 |
| N6 | Screenshots | **a)** an artifact kept 14 days, no comparison; b) compared with committed images (Git LFS, updated by hand) | **a, as recommended** (2026-12-28) | ADR-0531 |

Runner cost: the repository is public, so GitHub's standard runners are free. The limit is concurrency: macOS runners
are few, therefore one macOS stress job, not three.

## Implementation steps

Phase A (workflow; no product or test code changed):
- [x] A1 `tools/nightly/gate.sh`, `tools/nightly/report.py` with tests of their decision tables (label `cmake`,
      run by the normal suite; `gh` replaced by a fake)
- [x] A2 `nightly.yml` with `gate`, `stress`, `fuzz`, `report`: ran on GitHub with the temporary `push` trigger. The toolchain steps are in `.github/actions/nightly-setup`; `nightly_tools` checks that its versions
      and pinned actions are those of `ci.yml` / `release.yml`. The fuzz run is `tools/nightly/fuzz.sh`
- [x] A3 `ui` job, `tools/nightly/gui-smoke.py`: the 29 screenshot tests pass and the application starts and ends on
      Linux, macOS and Windows (second run)
- [x] A4 `CLAUDE.md` commands and `packaging/README.md` or `tools/nightly/README.md`: how to run each part locally

Phase B:
- [x] B1 `tests/soak` and the `soak` job: 60 minutes pass on GitHub. Its three tests
      run at the same time (`--parallel 3`): three times 60 minutes do not fit into the 90 minutes of the job

First run on GitHub (52470668016, 2026-12-29, 2 h 57 min): `soak`, `fuzz`, linux-asan and linux-tsan green, five legs
red, no failure at random. Causes, all in the tests (fixed 2026-12-30; test code changed, not foreseen in phase A):
- macos-debug and windows-debug `stress`: `FlashByCatalogId`, `LteFlashDesignatedFirmware` and
  `DirectFlashOfThePreparedFirmware` expect a firmware that is not cached, but the cache there is the user's and still
  had the one of the repetition before. They use a new ID or content in every run now.
- `ui`, all three systems: `tst_flash` `test_backups` clicked before the row was laid out and hit the button beside it.
  Seen only with Qt 6.8.3 and the software renderer; not reproduced locally (Qt 6.10). The test waits for the layout now.
- `ui`, Windows: `gui-smoke.py` looked for the application in `app/gui`; there it is in the build directory itself.

Second run on GitHub (52738717794, 2026-12-30, 3 h 28 min): all 13 jobs green. The tests of windows-debug `stress` took
190 of their 200 minutes. The limits are now 250 minutes for the tests and 290 for the job, instead of fewer repetitions
(Matej Strnad, 2026-12-31).

- [x] Remove the temporary `push` trigger from `nightly.yml` before the merge
- [ ] After the merge: the three runs on `main` described below

## Tests and verification

- The normal suite passes; `gate` and `report` tests cover: no earlier run, same commit, new commit, cancelled run, API
  error; and the four rows of the reporting table, a hostile test name, more than 50 names.
- Locally on Linux: the screenshot tests, the GUI smoke, each fuzz target for 1 min, the soak tests with 2 min.
- Before the merge, `schedule` and `workflow_dispatch` do not work: both need the file on `main`. The branch therefore
  carried a temporary `push` trigger for itself, with `report` in dry-run mode, removed in the last commit.
- After the merge: one manual run with `force`; then a scheduled run with a new commit and one without (skipped).
- Done when these three runs behaved as described. A red result with a real finding counts as working.

## Risks and open points

- **R1** The first nights will probably be red: `ConnectTimeout.MarginCoversOtherDelays` depends on time and has
  already failed on Windows. With N3 a it has to be fixed, not retried.
- **R2** The screenshot tests have never run in CI, on Windows and macOS possibly never at all.
- **R3** Starting the GUI on the hosted macOS and Windows desktops may not be reliable. If so, that step stays on Linux
  only and the plan is amended.
- **R4** Repeating one test three times is weak evidence for rare races; the runs add up over the nights.
- **R5** GitHub may delay or drop scheduled runs under load. The next evening then covers the commits.

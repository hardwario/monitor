# Nightly tests without hardware (plan/features/0082, ADR-0531, ADR-0532)

`.github/workflows/nightly.yml` runs in the evening (19:23 UTC) when `main` has a commit that was not tested yet, or
by hand (Actions, Nightly, "Run workflow"). A red night opens or comments the issue "Nightly tests are failing" (label
`nightly`); the next green one closes it. A test that fails only sometimes stays red until it is fixed.

| Job | What | Where to look when it is red |
|---|---|---|
| `gate` | `gate.sh`: skips the night when the last scheduled run had the same commit | the reason is in its log |
| `stress` | every test 3 times (Windows 5 times) in random order | job log; artifact `result-stress-*` (JUnit) |
| `ui` | Qt Quick tests with screenshots, then the real application for a minute | artifact `screenshots-*`, 14 days |
| `fuzz` | 60 minutes per target | artifact `fuzz-artifacts-*`: the crashing input |
| `soak` | `tests/soak`: 60 minutes of console stream and of reconnecting | job log |
| `report` | `report.py`: the GitHub issue; on another branch than `main` it only prints | |

A crashing fuzz input becomes a regression test by hand, through a pull request.

## Locally

```sh
# stress: one test or a group, many times
ctest --preset linux-tsan --schedule-random --repeat until-fail:20 -R 'DeviceSession' -LE 'hil|package'

# ui: the images of all screenshot tests; the application (QT_QPA_PLATFORM=offscreen: without a window)
mkdir -p /tmp/shots
HWIO_SCREENSHOT_DIR=/tmp/shots QT_QUICK_BACKEND=software ctest --preset linux-debug -L qml
QT_QPA_PLATFORM=offscreen tools/nightly/gui-smoke.py --build-dir build/linux-debug --seconds 10

# fuzz: target, minutes, corpus directory, directory for crashing inputs
cmake --preset linux-fuzz && cmake --build --preset linux-fuzz
tools/nightly/fuzz.sh json_rpc_fuzz 1 /tmp/corpus /tmp/crashes

# soak: an optimised build; the second option is needed at every configure
cmake --preset linux-release -DHWIO_TEST_OVERRIDES=ON -DHWIO_ALLOW_TEST_OVERRIDES_IN_RELEASE=ON
cmake --build --preset linux-release --target hwio_soak_tests
HWIO_SOAK_MINUTES=2 ctest --preset linux-release -L soak --parallel 3 --verbose

# gate and report: their tests (also the CTest `nightly_tools`); without --write report.py changes nothing
python3 -I tools/nightly/nightly_test.py
```

`gui-smoke.py` uses temporary settings and data directories, so an application you have running is not touched. On
Windows that is not possible; there it runs only with `--allow-real-profile`, meant for CI. The soak tests are part of
every test build and are skipped without `HWIO_SOAK_MINUTES`; they measure on Linux only.

The Qt and LLVM versions and the pinned actions of `nightly.yml` and `.github/actions/nightly-setup` must be those of
`ci.yml`; `nightly_tools` fails when they differ.

# 0073 — Release 2.1.0-alpha.1 (STICKER support)

- **Status:** Done (decisions taken 2026-12-08 by Matej Strnad; 2.1.0-alpha.1 published 2026-12-10 as a
  pre-release without the hardware smoke test, by the user's decision)
- **Milestone:** 2.1
- **Author:** Matej Strnad (with Claude)
- **Related ADRs:** ADR-0500 (release branch `release/2.1`), ADR-0501 (alpha offered through the update check),
  ADR-0502 (alpha.1 scope), ADR-0503 (alpha release gate), ADR-0504 (OpenSSL 3.5 LTS built from source),
  ADR-0505 (key file write retried);
  ADR-0125, ADR-0135, ADR-0116, ADR-0259
- **Depends on:** 0041, 0043, 0058, 0068 (STICKER), 0069 (2.0.0 rc.7 line)

## Context

STICKER support (NFC configuration over PC/SC, the STICKER tools in the GUI, flashing over J-Link, batch changes and
the saved-STICKER database) is implemented on `strnad/sticker-support-c12656` and is too big for 2.0.0, which is in
its release candidates. Staff who work with STICKERs want it now. 2.1.0-alpha.1 gives them a signed build without
touching the 2.0.0 release line.

## Goals / Non-goals

Goals
- A signed, tagged pre-release `v2.1.0-alpha.1` for Linux, macOS and Windows built by the release workflow
  (ADR-0125) with everything of 2.0.0 rc.7 plus STICKER.
- A long-lived branch `release/2.1` that keeps receiving 2.0 fixes until 2.0.0 is out.

Non-goals
- WIMBER (0070, 0071) and multiline paste for Excel data (0072): a later alpha (ADR-0502).
- The full RC gate of ADR-0135 (two weeks, manual matrix, HIL): it applies from 2.1.0-rc.1.
- Changes to the update check.

## User experience

No product change in this plan. Release notes `packaging/release-notes/v2.1.0-alpha.1.md` (HARDWARIO Monitor, never
"Monitor 2", ADR-0237):
- what is new since 2.0.0-rc.7: STICKER over NFC (reader requirements), STICKER tools, STICKER flashing over J-Link,
  batch changes, saved STICKERs (keys in a database protected by the system keychain, CSV import / export in the
  Manager's format, migration of an existing key file), `hwio sticker …` and the MCP tools;
- that it is an **alpha**: STICKER features may change before 2.1.0; how to go back to 2.0.0-rc.x (install it over
  2.1.0-alpha.1; settings are compatible, schema 3 on both lines; the STICKER database stays in place and is used
  again by the next 2.1 build);
- known issues: macOS entitlement for the keychain not added and Qt Multimedia plugins not shipped (0068 E3
  deviations), anything else found by the gate;
- documentation links point to the tag `v2.1.0-alpha.1`, not to `main`, which still documents 2.0.

## CLI

None (`hwio --version` prints `2.1.0-alpha.1` from the tag, ADR-0131 / `cmake/HWioVersion.cmake`).

## Design

Branches
- `strnad/release-2.1-alpha` = `strnad/sticker-support-c12656` (incl. 0068 E5) + merge of `strnad/impl-0069-rc7`
  (`170a7e1e`), pushed as `release/2.1`; `ci.yml` also runs on pushes to `release/**`, so the whole CI matrix
  (tidy, sanitizers, macOS, Windows) runs on GitHub instead of locally.
- 2.0 work keeps landing on `main` / the rc branches; each 2.0 RC is merged forward into `release/2.1` (merge commits,
  no cherry-picks). When 2.0.0 ships, `release/2.1` is merged into `main` and the branch is deleted.
- Numbering: features and ADRs are allocated from one sequence across both lines; the merge reports any duplicate.

Update check (ADR-0501)
- Running a 2.0.0-rc.x, `update/includePrerelease` defaults to true (0016), so RC testers will be offered
  2.1.0-alpha.1. This is accepted: the audience is staff (ADR-0135). The release notes say how to stay on / go back to
  2.0.0-rc.x (Settings → About → turn off pre-releases does not hide it once installed; they reinstall rc.x).
- 2.0.0-rc.7 and later RCs, once published, are lower than 2.1.0-alpha.1 and are not offered to alpha users; alpha
  users get 2.0 fixes only through the next 2.1 alpha.

## Decisions requiring user confirmation

| Question | Options | Decision (by user) | ADR |
|---|---|---|---|
| Where the alpha lives | `release/2.1` branch, tag there / merge into `main` | `release/2.1`, `main` stays 2.0 (2026-12-08) | ADR-0500 |
| Alpha offered to RC testers | publish and accept / keep draft / wait for 2.0.0 | publish as GitHub pre-release, accept the offer (2026-12-08) | ADR-0501 |
| Scope | STICKER + rc.7 only / + Excel paste / + Excel + WIMBER | STICKER + rc.7 only (2026-12-08) | ADR-0502 |
| Gate | reduced alpha gate / + fix 0068 deviations / full RC gate | reduced gate, 0068 deviations as known issues (2026-12-08) | ADR-0503 |

## Implementation steps

- [x] R1 Finish 0068 E5 on `strnad/sticker-support-c12656` (`config get` hides LoRaWAN keys, ADR-0470).
- [x] R2 Merge `strnad/impl-0069-rc7` into `strnad/release-2.1-alpha` (from the STICKER tip); conflicts resolved,
      duplicate ADR / plan numbers reported.
      Done: `0bec2439` + fix-ups `0ddae593` (STICKER erase through `flashOf()`, 12 rc.7 strings translated per
      language); no new duplicate numbers.
- [x] R3 Merge R1 into `strnad/release-2.1-alpha` (`c3315210`; linux-debug ctest 2890/2890, 0 unfinished
      translations).
- [x] R3b Push `release/2.1` with the `release/**` CI trigger. First run red; fixed in `40f10f72`: Qt 6.8
      lupdate lost the namespace after `enum X : type` (STICKER view models) and skipped a `translate()` with a cast
      as `%n` argument; MSVC STL `ranges::find` iterator; a release-only unused test helper; `<QStringLiteral>`.
- [x] R4 Docs links: the app already links `v2.1.0-alpha.1` to the docs at its tag (ADR-0259, no code change);
      the release notes link to `blob/v2.1.0-alpha.1/docs/…` instead of `blob/main/…`; check that they resolve.
- [x] R5 Release notes `packaging/release-notes/v2.1.0-alpha.1.md` (links to the tag); roadmap row.
- [x] R5b OpenSSL libcrypto for Windows and macOS (plan 0041 step 15, ADR-0342, ADR-0504; decided 2026-12-09):
      a CI script builds libcrypto of the pinned OpenSSL 3.5 LTS release from the official tarball (macOS universal
      dylib, Windows x64 DLL), cached; `release.yml` packaging passes `HWIO_LIBCRYPTO` / `_SHA256` /
      `HWIO_OPENSSL_VERSION`; the macOS and Windows CI test jobs use the same build. Found by the third CI run:
      131 STICKER tests failed on macOS (libcrypto not found) and the job timed out.
      *Done:* OpenSSL 3.5.10 (`packaging/openssl/openssl.env`, `build-libcrypto.sh` / `.ps1`); Windows uses OpenSSL's
      VC-WIN64A (MSVC `cl` + NASM 2.16.03, pinned): OpenSSL has no x64 clang-cl configuration. `ci.yml`: jobs
      `libcrypto-macos` / `libcrypto-windows` (cache: hash of `packaging/openssl/`), test jobs configure with
      `HWIO_TEST_LIBCRYPTO` (copied next to every executable of the build tree, all build types), the package jobs
      ship and check it. `release.yml` builds it in the `macos` / `windows` jobs without the Actions cache
      (review L-5, as Qt) instead of restoring it. Verified on Linux only (script, YAML, linux-debug); the macOS and
      Windows parts are first checked by CI.
- [x] R5c Remaining CI findings of the third run: `readability-implicit-bool-conversion` on QPointer (fixed in
      `520511f5`, 94 places), `key_store.cpp` move-only row for the MSVC STL (fixed), `NusLinkTest.DropDuringPairing*`
      expecting `ble.pairing_failed` on macOS where `isPaired()` is unknown (2.0 line test; macOS gives
      `ble.connect_failed`).
      *BLE part:* macOS expectations (designed NusLink behaviour: the drop keeps its code, no retry) in
      `NusLinkTest.DropDuringPairingIsPairingFailed` (`ble.connect_failed`), `DropDuringPairingDoesNotRetry`
      (`ble.disconnected`), `FakeBleCli.PairingDropReportsPairingFailed` and `BleGuiTest.PairingDropShowsPair`
      (`ble.connect_failed`); Linux / Windows unchanged. Open until a macOS CI run confirms it.
      `SessionWorker.ResetReportsConnectedAfterBootQuiet` (9 of 10 shell lines, J-Link fake timing) is not a
      libcrypto or platform-expectation failure: watch it for flakiness.
- [x] R5d The key file write is retried for 1 s (ADR-0505, decided 2026-12-09 after the Windows CI found a test
      reading `keys.csv` while it was replaced: Windows refuses the rename then).
- [x] R6 Gate (below) on the commit to be tagged: CI run 48527240387 green on `08a56f28` (all jobs, macOS
      included, which confirms R5c). **Not done:** the STICKER hardware smoke test and the downgrade check; the user
      decided on 2026-12-10 to publish without them. Do them before alpha.2.
- [x] R7 Tag `v2.1.0-alpha.1` on `08a56f28`, annotated and unsigned (user's decision 2026-12-10); release
      workflow run 48557631305 green, signed and notarized assets (.deb, AppImage, DMG, MSI, portable ZIP,
      SHA256SUMS); published as a pre-release on 2026-12-10 15:30 UTC.

## Tests and verification (alpha gate, ADR-0503)

- CI green on the tagged commit: Linux build + tests, macOS and Windows builds, ASan + UBSan, TSan, clang-tidy (0
  findings), clang-format, `all_qmllint`, `check-lfs`, `check-includes`.
- `check_translations`: 0 unfinished entries in cs, de, pl, sk.
- STICKER smoke test with real hardware on Linux and Windows from the release assets: read and write a configuration
  over NFC, batch change of two STICKERs, saved STICKERs (add, import a Manager CSV, export), flash a STICKER over
  J-Link; one CHESTER console + flash for regression.
- Downgrade check: install 2.0.0-rc.x over 2.1.0-alpha.1 on one OS; settings open, no error.
- Release-workflow spot checks of `packaging/RELEASE.md` §4 (checksums, attestations, signatures).

## Risks and open points

- RC testers updating to the alpha unintentionally (ADR-0501); mitigated by the release notes.
- 2.0 fixes after rc.7 must be merged forward before each 2.1 alpha.
- The two 0068 E3 deviations may break the keychain on macOS or sounds on all OSes; checked in the smoke test.

- Open from the merge: order of the device picker (now CHESTER, STM32 chip, STICKER, Nordic chip); a possibly flaky
  `ConsoleViewModelTest.LearnsLazilyWhenReadingOnConnectIsOff` (shared command-tree cache between test processes).
- Open from 0068 E5: `config get --out` now writes the LoRaWAN keys (ADR-0470 vs ADR-0350); `param get` /
  `lrw-keys` still print keys; the `--json` sentence in `sticker-nfc.md` is outdated.

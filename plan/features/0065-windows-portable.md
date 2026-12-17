# 0065 — Windows portable ZIP: HARDWARIO Monitor without installing

- **Status:** In progress (approved 2026-11-30; implementation started 2026-11-30)
- **Milestone:** 2.0.0-rc.6 (D3), or the first release after this plan is merged
- **Author:** Claude, for Matej Strnad ("Could we try to make Windows portable version?", 2026-11-30)
- **Related ADRs:** new: **ADR-0444** (portable ZIP as
  the second Windows package), **ADR-0445** (where a portable copy keeps its data), **ADR-0446** (how a portable copy
  identifies itself), **ADR-0447** (one running app per user across copies). Existing: ADR-0117 (per-machine MSI;
  amended by ADR-0444), ADR-0122 (CLI on PATH; amended for the ZIP), ADR-0125 (release assets; amended), ADR-0443
  (plan 0064, no debug symbols on the release), ADR-0224 (sign jobs run packaging tools only), ADR-0120 (signing),
  ADR-0116 (update check notifies only), ADR-0002 and ADR-0119 (Qt dynamic and replaceable), ADR-0006 (no vendor
  binaries), ADR-0018 (application identity), ADR-0025 (settings INI, user scope), ADR-0030 (per-session J-Link
  library copies), ADR-0123 (crash dumps).
- **Depends on:** plan 0064 / pull request 4 (it edits the same lines of `release.yml`, `packaging/README.md` and
  `packaging/RELEASE.md`; this plan is implemented on top of it). Plan 0015 (MSI, installed tree, sign jobs) and
  plan 0016 (update check) are done.

## Context

The only Windows package is the per-machine MSI (ADR-0117). It needs administrator rights; ADR-0117 records that
"users without them cannot install v2 on Windows". A ZIP that is extracted and started covers those users, a quick
try of a release candidate next to an installed version, and a copy carried on a USB stick.

What exists today (read on `origin/main` at `3bdece6a`):

- `cmake --install build/windows-package --prefix <dir>` already gives a self-contained, relocatable tree:
  `hwio-monitor.exe`, `hwio.exe`, the Qt DLLs, `plugins/`, `qml/`, `translations/`, `licenses/`, `qt.conf` and the
  MSVC runtime DLLs app-local (`cmake/HWioPackaging.cmake`, `_hwio_install_msvc_runtime`). The MSI is that tree packed
  by CPack WIX (`packaging/windows/build-msi.ps1`); the release signs the two executables in the tree first
  (`sign-windows`, ADR-0224).
- Beyond copying the tree, the MSI adds only: the Start-menu shortcut (AppUserModelID `com.hardwario.monitor`), the
  optional desktop shortcut, the install folder on the system `PATH`, three marker values under
  `HKLM\Software\HARDWARIO\Monitor`, and the uninstall entry (`packaging/windows/wix/features.wxs`). The app itself
  reads nothing of that and writes nothing into the registry (the only registry access is reading SEGGER's install
  path, `libs/hw/jlink/src/library_locator.cpp:235`). The process sets its AppUserModelID itself
  (`app/gui/src/platform_win.cpp:20`).
- All data is per user and found through Qt's standard locations, at about 14 separate call sites (table in
  Design). There is no central path function and no override.
- The package kind is compiled in (`HWIO_PACKAGE_KIND`: `dev`, `appimage`, `deb`, `macos-bundle`, `msi`) and is read at
  these places: `hwio --version --json` (`"package"`), Settings › About, the diagnostic report
  (`libs/diag/src/report.cpp:219`), the update service (`dev` = no automatic check,
  `app/gui/src/update_service.cpp:111`), and `app/gui/src/install_paths.cpp` (licence folder, CLI path, "`hwio` is on
  the PATH" for `deb` and `msi`).

The old app (version 1) had no portable form.

## Goals / Non-goals

**Goals**
1. A release asset `hwio-monitor-<v>-windows-x64-portable.zip`: extract anywhere, start `hwio-monitor.exe` or
   `hwio.exe`, no administrator rights, nothing written outside the user's profile (or outside the folder, D1).
2. The same signed executables as in the MSI; the ZIP is covered by `SHA256SUMS` and the build provenance attestation.
3. A portable copy says what it is (About, `hwio --version --json`, diagnostic report) and never claims that `hwio`
   is on the `PATH`.
4. A portable copy and an installed copy on one computer never open the same J-Link or the same Bluetooth device at
   once.
5. CI builds the ZIP on every pull request and starts both executables from the extracted ZIP.
6. Install docs in five languages, release notes text, a manual verification matrix.

**Non-goals**
- A portable form for macOS or Linux (the DMG and the AppImage already run without installing).
- Bundling SEGGER J-Link Software, its USB driver or nRF Util (ADR-0006, ADR-0016). They stay separate installs.
- An in-app updater, or the app replacing its own folder (ADR-0116).
- A per-user MSI, MSIX, winget, Scoop or PortableApps.com packaging.
- A CLI-only archive (ADR-0122: the CLI ships with the GUI).

## User experience

1. Download `hwio-monitor-<v>-windows-x64-portable.zip` from the release page.
2. Extract it (Explorer **Extract all**, 7-Zip, `tar -xf`). The ZIP holds one top folder
   `hwio-monitor-<v>-windows-x64\`, so nothing is spilled into the download folder.
3. Start `hwio-monitor.exe`. `hwio.exe` is used with its full path, or the user adds the folder to their own `PATH`.

What differs from the installed app, and is said in the docs:

- No Start-menu entry, no desktop shortcut, no uninstall entry, `hwio` not on the `PATH`. Removing = deleting the
  folder (and the data, D1).
- **Settings › About** shows `HARDWARIO Monitor <v> (zip)` (name per D2) and the full path of `hwio.exe` under
  **Command line**, as on macOS, without "is on the PATH".
- **SmartScreen:** Explorer's **Extract all** marks every extracted file as downloaded, so the first start of
  `hwio-monitor.exe` may show "Windows protected your PC" while the release is new, exactly as the MSI does today
  (**More info → Run anyway**). The executables carry the HARDWARIO a.s. signature, which the dialog shows as the
  publisher. A ZIP file itself cannot carry an Authenticode signature; its integrity is checked with `SHA256SUMS` or
  `gh attestation verify`.
- **Updating:** the update banner and **Check now** work as in every package (notify only, **Download** opens the
  release page). The user downloads the new ZIP, extracts it into a **new** folder and deletes the old one;
  extracting over an old copy can leave files of the old version behind. With D1 (a) there is nothing to move.
- **J-Link:** SEGGER J-Link Software 8.00 or newer and its USB driver are still installed separately, and that
  installer needs administrator rights. On a computer where nobody can install it, a portable copy works over
  Bluetooth, joins remote support sessions and shows the docs, but has no J-Link console and cannot flash; the setup
  wizard already explains the missing J-Link Software.
- **AI assistants (MCP):** a client configured with the full path of `hwio.exe` must be reconfigured when the folder
  moves or the stick gets another drive letter (**Settings › AI assistants** shows the current path).

No new screen, dialog or translatable text with D1 (a): About's only PATH sentence is shown when `cliOnPath` is true
(`app/gui/qml/settings/AboutSection.qml:115`) and is simply absent for the ZIP. D1 (b) or (c) adds one error and one
line in About (Design).

## CLI

No new command or option. `hwio --version --json` reports `"package":"zip"` (name per D2) from a portable copy.
Exit codes unchanged.

## Design

### 1. The archive (ADR-0444)

- **Name:** `hwio-monitor-<v>-windows-x64-portable.zip`, `<v>` as in the MSI name (ADR-0125).
- **Contents:** one top folder `hwio-monitor-<v>-windows-x64/` with the installed tree as it is in the MSI (the two
  signed executables, Qt DLLs, `plugins/`, `qml/`, `translations/`, `licenses/`, `qt.conf`, `vcruntime140*.dll`,
  `msvcp140*.dll`), plus what D2 needs (the marker file) and `README.txt` (English, about 15 lines: start
  `hwio-monitor.exe`, J-Link Software is separate, where the data is, how to update and remove, link to
  `docs/en/install.md`). Qt stays dynamic and replaceable (ADR-0002, ADR-0119): the DLLs sit next to the executables.
- **Built by** a new `packaging/windows/build-zip.ps1 -Tree <installed tree> -Version <v> -OutDir <dir>`: copies the
  tree into a staging folder with the top folder name, adds the marker and `README.txt`
  (`packaging/windows/portable/`), and packs it with `cmake -E tar cf <zip> --format=zip` (CMake is already required;
  no compiler, no install script, no new tool — the rule of ADR-0224). It fails when `hwio-monitor.exe` or `hwio.exe`
  is missing, and prints the ZIP path, like `build-msi.ps1`.
- **Checked by** `packaging/windows/check-zip.ps1 -Zip <zip> -Tree <tree>`: extracts the ZIP into a temporary
  folder and compares the SHA-256 of both executables with the tree's. `package-windows` runs it on the unsigned
  tree on every pull request, `sign-windows` on the signed one, so the release-only part is the upload.
- **Signing:** the ZIP is built in `sign-windows` **after** "Sign the executables", from the same tree as the MSI, so
  the executables in the ZIP are the signed ones. The verify step also extracts the ZIP and checks that
  `hwio-monitor.exe` and `hwio.exe` inside have the same SHA-256 as the two in the signed tree (already verified as
  valid, HARDWARIO a.s., timestamped). Qt DLLs and the MSVC runtime keep their vendors' signatures. No second
  signing request.
- **Release:** `sign-windows` uploads the ZIP in the artifact `release-windows` next to the MSI; `publish` adds it to
  the "Every package" list. `sha256sum *` and `subject-path: dist/*` then cover it without a change: one more line
  in `SHA256SUMS` and one more attested subject. A release has five packages plus `SHA256SUMS` (after plan 0064).

### 2. Identity of a portable copy (D2, ADR-0446)

Recommended: **the same binaries as the MSI plus a marker file**. The ZIP adds an empty file `portable` next to the
executables. New in `libs/core` (`hwio/core/version.h`):

```cpp
// The package kind of this copy: buildInfo().packageKind, except on Windows when the file
// "portable" is next to the executable: then "zip". Resolved once (first call), thread-safe.
[[nodiscard]] std::string_view packageKind();

namespace detail {
// Pure rule, unit-tested on every OS.
[[nodiscard]] std::string_view resolvePackageKind(std::string_view compiled, bool windows, bool markerPresent);
}
```

The executable's folder comes from the OS (`GetModuleFileNameW`, wrapped in one Windows source file of `libs/core`),
not from `QCoreApplication`, so the function also works before the application object exists (early `--version`).
Every reader of `buildInfo().packageKind` listed in Context switches to `hwio::packageKind()`. In
`app/gui/src/install_paths.cpp`: the licence folder of `zip` is `licenses` next to the executable (as `msi`; today's
fallback `../licenses` would be wrong), `cliCommand()` returns the full path (as `msi`), `cliOnPath()` is `false` for
`zip`. `HWIO_PACKAGE_KINDS` and the configure checks do not change: no build is configured as `zip`.

Why not a compiled kind (the alternative of D2): a second link of both executables gives a second pair of binaries
to sign and verify, a second pair of `.pdb` files to keep for crash dumps (ADR-0123, plan 0064), and an MSI and a ZIP
whose executables differ. The Linux precedent (one build tree configured as `deb` and as `appimage`, ADR-0121) has no
signing step and no symbol files per package.

### 3. Where the data goes (D1, ADR-0445)

Today, on Windows (all through Qt, which asks the system for the known folders; the `APPDATA` and `LOCALAPPDATA`
environment variables are, to my knowledge of Qt 6.8's Windows code, not consulted — to be confirmed by the
implementation agent on the Windows runner before anything relies on it):

| Data | Today (Windows) | Code | Secret / shared between copies |
|---|---|---|---|
| Settings `Monitor.ini` | `%APPDATA%\HARDWARIO\Monitor.ini` | `libs/core/src/settings.cpp:216` | shared by GUI and CLI |
| MCP token `mcp-token` | `%LOCALAPPDATA%\HARDWARIO\Monitor` (AppConfigLocation) | `libs/mcp/src/token.cpp:170` | **secret**, owner-only ACL is enforced |
| Application logs | `…\Monitor\logs` | `libs/core/src/log.cpp:338` | |
| Crash dumps | `…\Monitor\crashes` | `libs/core/src/crash_handler.cpp:65` | |
| Console files, command history | `…\Monitor\console` | `console_file_sink.cpp:259`, `command_history.cpp:109` | may hold device secrets (redacted by default) |
| Application backups | `…\Monitor\backups` | `libs/device/src/application_backup.cpp:207` | |
| Firmware cache | `…\Monitor\firmware-cache` | `libs/firmware/src/firmware_cache.cpp:104` | up to 500 MiB |
| Command trees | `…\Monitor\command-trees` | `libs/device/src/command_tree_cache.cpp:70` | cache |
| MCP cache | `…\Monitor\cache\mcp` (CacheLocation) | `libs/mcp_tools/src/tools_context.cpp:53` | cache |
| J-Link library copies | `…\Monitor\jlink-instances` | `libs/hw/jlink/src/jlink_library.cpp:399` | copies of SEGGER's DLL, one per session (ADR-0030) |
| Probe and BLE locks | `…\Monitor\locks` | `libs/device/src/probe_lock.cpp:84`, `ble_lock.cpp` | **must be shared by every copy** |
| GUI single-instance lock, pipe | `…\Monitor\gui.lock`, pipe `hwio-monitor-<user>` | `app/gui/src/single_instance.cpp:53` | D5 |

**D1 (a), recommended: a portable copy uses the same per-user locations as an installed copy.** "Portable" then
means "no installer, no administrator rights, runs from any folder". No product code beyond section 2. A portable and
an installed copy share settings, history, the firmware cache and the MCP token; a settings file written by a newer
version is opened read-only by an older one (ADR-0025, existing `settings.newer_schema` behaviour). The docs say
that deleting the folder leaves the data in the profile and name the two folders to delete.

Reasons for the recommendation: it is the only variant without a change under every library at the
release-candidate stage of 2.0.0; the locks stay shared without a special case; the MCP token keeps its owner-only
ACL (FAT and exFAT sticks have no ACLs, and `TokenStore::secure()` returns the token file error when the ACL cannot
be applied, `libs/mcp/src/token.cpp:196`); SEGGER's DLL is not copied onto a stick for every session; no console
file or token travels on a stick that can be lost.

Its cost: the copy is portable, the data is not. On a USB stick every computer starts with its own settings,
history and firmware cache, and leaves its logs, console files and MCP token in that computer's profile.
`docs/*/install.md` and `docs/*/privacy.md` ("What is stored where") say so.

**D1 (b): a `data\` folder next to the executables, always.** Everything of the table moves under
`<folder>\data\` (settings `data\Monitor.ini`, the rest under `data\`), **except** the probe and BLE locks, which
stay in the profile so that every copy on the computer sees them, and the J-Link library copies, which stay in the
profile too (speed, and no vendor DLLs left on a stick). Needs:

- A new `libs/core` module `hwio/core/data_paths.h`, the single source of every path above:
  ```cpp
  struct DataPaths {
      std::filesystem::path settingsFile, config, data, cache, machineLocal; // machineLocal: locks, jlink-instances
      bool portable = false;
  };
  [[nodiscard]] const DataPaths& dataPaths();            // resolved in initApplicationIdentity()
  ```
  and the call sites of the table switched to it (QtCore only, ADR-0004). Tests keep their explicit directories.
- A folder that cannot be written (a read-only stick, a folder under `C:\Program Files`): new error
  `data.portable_folder_not_writable` — *"The data folder next to the app cannot be written."* / why / *"Move the
  HARDWARIO Monitor folder to a place where you can write, for example Documents."* The GUI shows it at start and
  quits; `hwio` exits with the I/O exit code. No silent fallback to the profile (data would split in two places).
  Translations in four languages and the id in every `docs/<lang>/troubleshooting.md`.
- On a volume without ACLs the MCP token cannot be protected: the MCP server stays off there with the existing
  token error; documented.
- The single-instance pipe name must then include a hash of the data folder (D5).
- `docs/*/privacy.md` "What is stored where" gets the portable column; About shows the data folder.

**D1 (c): profile by default, `data\` only when the user creates the folder.** The mechanism of (b), switched on by
the existence of `data\` next to the executables; the ZIP ships without it and the docs describe it as "portable
data mode". The default user gets (a); the cost and the risks are those of (b).

### 4. Two copies on one computer (D5, ADR-0447)

Today the single-instance lock and the pipe are per user, so starting a portable copy while an installed copy runs
(or the other way round) brings the running window forward instead of starting the second app, also when the two
are different versions. Recommended: **keep it** — one HARDWARIO Monitor window per user, whatever copy; the two
would otherwise compete for the MCP port, the settings file and the probes. The docs say "close the other HARDWARIO
Monitor first". `hwio.exe` of any copy keeps working next to a running GUI as today (probe locks).

Version 1 is not touched; a portable version 2 behaves next to it as the installed version 2 does today.

### 5. Update check (plan 0016)

Unchanged logic. `zip` is not `dev`, so the automatic check runs. The banner's **Download** opens the release page,
where the ZIP is listed next to the MSI. No text change: the banner does not name a package format.

### 6. CI and release workflow

- `ci.yml` `package-windows`, after "MSI from the installed tree": `build-zip.ps1` on the same tree; extract the ZIP
  into a **different** path with a space and a diacritic (`$env:RUNNER_TEMP\portable test ž\`); from there
  `hwio.exe --version --json` must report `"package":"zip"` and `hwio-monitor.exe --self-test` must exit 0 (with
  `QT_QPA_PLATFORM=offscreen`, Qt search paths unset, `HWIO_NO_CRASH_HANDLER=1`, as the installed-tree step does);
  the tree used for the MSI must still report `"package":"msi"`. The ZIP is uploaded in the `package-windows`
  artifact (7 days).
- `Packaging.InstalledTreeSelfTest` (ctest, `dev` builds): unchanged for the plain tree. A second test
  `Packaging.PortableTreeSelfTest` on Windows presets copies the installed tree to a sibling folder, adds the marker
  and expects `"package":"zip"` and a passing `--self-test`; it depends on the first one through the existing
  fixture pattern (`RUN_SERIAL`, label `package`). On Linux and macOS it is not registered.
- `release.yml`: `sign-windows` gains "Portable ZIP from the signed tree" and the hash comparison in the verify step
  and uploads both files; `publish` gains the ZIP in the presence list. The header comment and the job names say so.
  Nothing new runs in the environment `signing` except `cmake -E tar` and this repository's two scripts.

### 7. Docs and release notes

- `docs/{en,cs,de,pl,sk}/install.md`: the ZIP in the package table, a section "Windows without installing (portable
  ZIP)" with the points of User experience; `README.md` package table; `docs/*/privacy.md`: one sentence under
  "What is stored where" (a portable copy uses the same folders; deleting its folder leaves them), the portable
  column with D1 (b)/(c). Other pages that assume the MSI (`Program Files`, `hwio` on the `PATH`): `docs/en/cli.md`,
  `docs/en/mcp.md` and `docs/*/troubleshooting.md` are checked and get the full-path form where needed.
- `packaging/README.md` (package table, Windows section, CI section), `packaging/RELEASE.md` (asset list, the matrix
  line, spot check `Get-FileHash` / `gh attestation verify` for the ZIP).
- Release notes: the text below goes into the notes file of the release that first carries the ZIP. This plan does
  not create `packaging/release-notes/v2.0.0-rc.6.md`; the session that owns rc.6 adds it.
  > **Windows without installing.** New: `hwio-monitor-<v>-windows-x64-portable.zip`. Extract it anywhere and start
  > `hwio-monitor.exe`; no administrator rights are needed. It has no Start-menu entry and does not put `hwio` on the
  > `PATH`. SEGGER J-Link Software is still installed separately. See Install.
- The product name rule (ADR-0237) and `product_name_check` apply to all of it.

### Limits and bounds

No new buffer, queue or cache. The ZIP is about the size of the MSI's content (the Qt runtime); GitHub release assets
allow 2 GiB.

## Decisions requiring user confirmation

| # | Question | Options | Decision (by user) | ADR |
|---|---|---|---|---|
| D1 | Where does a portable copy keep settings, logs, console files, the firmware cache, the MCP token and crash dumps? | **(a) In the user's profile, the same places as the installed app; "portable" = no installer, no admin rights. Cost: nothing travels with a USB stick — every computer starts with its own settings, and logs, console files and the MCP token stay in that computer's profile (recommended: no change under the libraries before 2.0.0, token and console files stay protected, locks shared)**; (b) always in `data\` next to the executables (locks and J-Link library copies stay in the profile); needs the central `DataPaths` module, a new error and translations; (c) profile by default, `data\` when the user creates that folder | (a), as recommended (2026-11-30) | ADR-0445 |
| D2 | How does a portable copy know it is one? | **(a) Same signed binaries as the MSI; an empty file `portable` in the ZIP switches the reported kind to `zip` at run time (recommended: one build, one signing, one set of `.pdb`)**; (b) a compiled kind (`HWIO_PACKAGE_KIND=zip`): second link, second pair of signatures and symbols, as Linux does for deb/AppImage; (c) no distinction, it reports `msi` (About would wrongly say `hwio` is on the PATH) | (a), as recommended (2026-11-30) | ADR-0446 |
| D2a | Name of the kind shown in About, `--version --json` and the diagnostic report | **(a) `zip` (kinds are named after the format: `msi`, `deb`, `appimage`) (recommended)**; (b) `portable`; (c) `windows-zip` | (a), as recommended (2026-11-30) | ADR-0446 |
| D3 | Is the ZIP an official release asset, and from when? | **(a) A release asset from 2.0.0-rc.6 on, called "new, please test" in the rc.6 notes; it stays for 2.0.0 only if the manual matrix passes (recommended: a release candidate is the place to try it, and signing only happens in the release workflow). Risk: the ZIP steps of `sign-windows` run for the first time on a real tag; a bug there needs a new commit and a new tag and holds back the MSI too, so everything except the upload is first exercised by `package-windows`**; (b) first only the unsigned CI artifact of `package-windows` (7 days), a release asset after a later decision; (c) from 2.0.0 final on, not in rc.6 | (a), as recommended (2026-11-30) | ADR-0444 |
| D4 | The ZIP's executables are signed? | **(a) Yes: the very same signed `hwio-monitor.exe` and `hwio.exe` as in the MSI; the ZIP itself cannot be signed and is covered by `SHA256SUMS` and the attestation (recommended)**; (b) unsigned ZIP (SmartScreen shows "Unknown publisher"; not recommended) | (a), as recommended (2026-11-30) | ADR-0444 |
| D5 | A portable copy is started while an installed copy runs (or the reverse) | **(a) As today: one window per user, the running one comes forward (recommended)**; (b) each copy is its own single instance (pipe and lock named by the folder); two GUIs then share the settings file and compete for the MCP port | (a), as recommended (2026-11-30) | ADR-0447 |
| D6 | Archive name and layout | **(a) `hwio-monitor-<v>-windows-x64-portable.zip` with one top folder `hwio-monitor-<v>-windows-x64\` and a short English `README.txt` (recommended)**; (b) `hwio-monitor-<v>-windows-x64.zip`; (c) files at the top level of the ZIP, no folder | (a), as recommended (2026-11-30) | ADR-0444 |
| D7 | Does the plan say anything about administrator-free J-Link use? | **(a) No: docs state plainly that J-Link Software and its driver need an administrator once; a portable copy without it works over Bluetooth and in remote support only (recommended)**; (b) investigate a J-Link setup without admin rights in a separate plan | (a), as recommended (2026-11-30) | ADR-0444 |

## Implementation steps

Order assumes the recommendations; steps marked *(D1 b/c)* exist only with those options. One implementation agent
(`model: "opus"`, effort medium), on a branch from `main` after pull request 4 is merged. Builds and tests run as
`nice -n 19 ionice -c 3 … --parallel 5`, one preset at a time.

- [x] 1. ADR-0444 … ADR-0447 written as Accepted with the user's decisions; ADR-0117, ADR-0122, ADR-0125 and
      ADR-0224 (the sign job's tool list gains `cmake -E tar`) have an "amended by" line (2026-11-30, with the
      approval). The implementation agent sets the plan status to In progress.
- [x] 2. `libs/core`: `hwio::packageKind()` and `detail::resolvePackageKind()`, unit tests (all combinations, marker
      only on Windows). Readers switched: `app/cli` (`--version`), `libs/diag/src/report.cpp`,
      `app/gui/src/update_service.cpp`, `settings_view_model.cpp`, `install_paths.cpp` (licence folder, `cliCommand`,
      `cliOnPath`), with tests for the `zip` cases of `install_paths`.
- [x] 3. `packaging/windows/build-zip.ps1`, `check-zip.ps1`, `packaging/windows/portable/README.txt`, the marker.
- [x] 4. `cmake/HWioPackaging.cmake` + `cmake/HWioInstalledTreeTest.cmake`: `Packaging.PortableTreeSelfTest`
      (Windows).
- [x] 5. `ci.yml` `package-windows`: build the ZIP, extract elsewhere, the two checks, upload.
- [x] 6. `release.yml`: `sign-windows` (ZIP from the signed tree, hash comparison, upload), `publish` (presence
      list), header comment.
- [ ] 7. *(D1 b/c)* `hwio/core/data_paths.h`, the call sites of the table, the error
      `data.portable_folder_not_writable`, the
      pipe name, About line, translations (cs, de, pl, sk; 0 unfinished), `docs/*/troubleshooting.md`,
      `docs/*/privacy.md`.
- [x] 8. Docs: `docs/*/install.md` (five languages), `README.md`, `packaging/README.md`, `packaging/RELEASE.md`.
      Done (2026-11-30): `docs/{en,cs,de,pl,sk}/install.md`, `docs/*/privacy.md`, `docs/en/cli.md`, `docs/en/mcp.md`,
      `README.md`, `packaging/README.md` (release part checked against `release.yml`), `packaging/RELEASE.md`
      (asset list, matrix gate, spot checks; on top of plan 0064). `docs/*/troubleshooting.md` checked: no change
      needed.
- [ ] 9. Release notes text handed to the release that first carries the ZIP.
- [ ] 10. Verification below; results recorded here; status → Done.

## Tests and verification

**Automated**
- Unit: `resolvePackageKind` (Linux, macOS, Windows × marker × each compiled kind); `install_paths` for `zip`.
- Linux: `linux-debug` build and `ctest`, `linux-tidy` with zero findings, ASan + UBSan and TSan presets,
  `clang-format`, `all_qmllint`, `check_translations` (no new entries with D1 (a)), `tools/check-lfs.sh`,
  `tools/check-includes.sh`, `product_name_check`.
- Windows (CI only): `Packaging.PortableTreeSelfTest`; `package-windows` extracts the ZIP into a path with a space
  and a diacritic and runs both executables from it; the MSI tree still reports `msi`.
- A release dry run is not possible outside a tag (environment `signing`): the first real run is the next release
  candidate's tag; a failed `sign-windows` is fixed and rerun (`gh run rerun <id> --failed`) before the draft is
  published.

**Manual matrix** (on the first release candidate that carries the ZIP; results recorded in this plan)

| # | Check | Windows 10 22H2 | Windows 11 |
|---|---|---|---|
| 1 | Download with Edge, **Extract all**, start `hwio-monitor.exe`: SmartScreen text and publisher recorded; app starts | | |
| 2 | Extract with 7-Zip and with `tar -xf`: starts without a SmartScreen dialog (recorded) | | |
| 3 | Standard user without administrator rights, J-Link Software present: console, flash, `hwio jlink list` | | |
| 4 | Standard user, **no** J-Link Software: setup wizard explains it; Bluetooth console and remote support join work (recorded what works) | | |
| 5 | Folder path with spaces and diacritics (`C:\Users\<user>\Plocha\Monitor přenosný\`) | | |
| 6 | From a USB stick (exFAT and NTFS); the same stick on a second computer with another drive letter | | |
| 7 | Read-only folder or write-protected stick: app starts (D1 a) / the error of D1 b | | |
| 8 | Next to an installed MSI of the same and of an older version: D5 behaviour; both open the same J-Link → the second gets "probe in use" | | |
| 9 | Next to version 1 installed | | |
| 10 | About shows `(zip)` and the full `hwio.exe` path; `hwio --version --json`; diagnostic report says `zip` | | |
| 11 | Update banner with an older portable copy (pre-release channel): **Download** opens the release page | | |
| 12 | `Get-FileHash` against `SHA256SUMS`; `gh attestation verify <zip> --repo hardwario/monitor`; `signtool verify /pa` on both extracted executables | | |
| 13 | Defender scan of the extracted folder; start time from a stick recorded | | |
| 14 | Delete the folder while nothing runs; the docs' "what stays in the profile" matches | | |

## Risks and open points

- **J-Link without administrator rights is not solved.** The main audience of a portable copy (no admin rights)
  still needs an administrator once for J-Link Software and its USB driver. The docs must say so in the first
  paragraph, otherwise the ZIP promises more than it gives (D7).
- **ADR-0224 was decided by Pavel Hübner** (HARDWARIO's signing convention). The ZIP adds an archive step and a
  check script to `sign-windows`, no new secret and no new signing request; he should see ADR-0444 before the first
  tag that uses it.
- **Two Windows packages to verify per release** (the matrix grows; `RELEASE.md` gate).
- **SmartScreen and the downloaded mark:** behaviour for executables extracted from a ZIP is recorded in the
  matrix, not assumed; if it is clearly worse than the MSI's, D3 is revisited before 2.0.0.
- **Extracting over an older copy** leaves stale files; the versioned top folder and the docs steer away from it.
  Not detected by the app.
- **Timing against rc.6:** pull requests 25 and 26 and plan 0064 are in flight; this plan touches none of their
  product files but shares `release.yml` and the packaging docs with plan 0064. If rc.6 is tagged before this is
  merged, the ZIP first appears in the release after it.
- **`APPDATA` in the installed-tree self-test:** `cmake/HWioInstalledTreeTest.cmake` sets `APPDATA` and
  `LOCALAPPDATA` to isolate the test; if Qt on Windows ignores them (to be confirmed), the Windows run uses the
  runner's real profile. Harmless on CI; a follow-up outside this plan unless D1 (b)/(c) is chosen, where the tests
  need real isolation.
- **Marker file (D2 a):** a user who deletes `portable` gets a copy that calls itself `msi` (About then says `hwio`
  is on the PATH). Cosmetic; documented in `README.txt` ("do not remove").

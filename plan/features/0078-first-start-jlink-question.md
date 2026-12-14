# 0078 — First start: "Will you use a J-Link?"

- **Status:** In progress (implementation on `strnad/impl-0078-jlink-question-127bb7`, cut from `release/2.1`, 2026-12-11).
  Approved 2026-12-11, Matej Strnad: "Approve 0078"; U1–U5 and D1–D21 as answered on 2026-12-11.
- **Milestone:** release **2.1** (user, 2026-12-11)
- **Author:** Claude, for Matej Strnad, 2026-12-11 (interview of 2026-12-11)
- **Related ADRs:** ADR-0506 (first-start question), ADR-0507 (J-Link off hides the J-Link UI), ADR-0508 (auto-detect
  by OS hot-plug notifications), all Accepted 2026-12-11; ADR-0514 (hot-plug monitor in `libs/core`, amends ADR-0508); ADR-0517 (J-Link off hides the offer for the run, D22, amends ADR-0507 / ADR-0508). They amend (the plans stay frozen): ADR-0392 (mode
  question in the setup wizard, D-5 "Welcome at once, no J-Link check", plan 0056), ADR-0071 (when the setup wizard
  opens), ADR-0359 / ADR-0361 (user modes, hidden setting revealed for one visit, plan 0045), ADR-0081 (a new tab
  opens in the last transport). Builds on: ADR-0006 (vendor software from the user's installation), ADR-0072 /
  ADR-0185 (USB access step), ADR-0249 (connect wizard is J-Link only), ADR-0254 (language on Welcome), ADR-0370 /
  ADR-0441 (USB presence scan; D18 adds OS hot-plug notifications), ADR-0386 / ADR-0387 (views), ADR-0388 (fresh start).
- **Depends on:** plans 0008 (first-run setup), 0045 (user modes, Done), 0047 (J-Link USB presence), 0053 (fresh
  start), 0056 (wizards as views) — all on this branch. NFC parts: plan 0042 (STICKER over NFC, branch
  `strnad/sticker-support-c12656`; merged on `release/2.1`, see Re-verification). Related drafts: 0071 (WIMBER serial transport), 0079 (NFC reader
  capability check).

## Context

The user asked (2026-12-11): *"at first run, ask if the app will be used with jlink, or not"*.

Today every user is treated as a J-Link user:

| Fact | Where |
|---|---|
| The setup wizard's steps are Welcome · J-Link Software · USB (Linux) · nRF Util · J-Link · Done; all but Welcome and Done serve J-Link use: `usb-access` is the SEGGER udev rule (ADR-0185), `nrfutil` programs the modem through a J-Link, `probe` lists probes. Only `probes` and `probe-firmware` formally `dependsOn` `jlink-software`; `usb-access`, `nrfutil`, `probe-holders` run without it | `app/gui/src/wizard/setup_wizard.cpp:178-190`, `libs/diag/src/environment.cpp:637-690` (`dependsOn` at `:673,682`) |
| `DiagWorker`: one thread, bounded queue `maxQueued = 12` sized for 8 tabs' wizards + global wizard + StartupCheck + report collect / save; requests are check-id lists or the report; a new request replaces a pending one of the same requester, a full queue drops the oldest | `app/gui/src/workers/diag_worker.h:3-22,32-40` |
| A later start runs the `jlink-software` check and opens Welcome "J-Link Software is needed" when it fails and `setup/showAtStart` is true (ADR-0071) | `app/gui/src/startup_check.cpp:29-37,63-64,90-127` |
| The `jlink-software` check locates **and loads** the library (own copy, `ProbeEnumerator::load`) | `libs/diag/src/environment.cpp:118-139` |
| First start: no check, Welcome at once with the mode cards (plan 0056 D-5 (A), ADR-0392) | `startup_check.cpp:58-61`, plan 0056 § StartupCheck |
| `AppViewModel`'s constructor already does a **file-system-only** `locateLibrary` (no library call) for the Settings placeholder | `app/gui/src/viewmodels/app_view_model.cpp:274-278` |
| Locator precedence: `--jlink-library` > `$HWIO_JLINK_LIBRARY` > `jlink/libraryPath` > auto-discovery; an override that does not exist is an error, never replaced by discovery | `libs/hw/jlink/include/hwio/hw/jlink/library_locator.h:5-14,68-69` |
| A new tab opens in J-Link unless `ui/lastTransport` is `ble` (ADR-0081); `configure()` and leaving a remote tab force J-Link | `device_tab_view_model.cpp:118-124, 385-388, 897-900` |
| Choose device: the [J-Link \| Bluetooth] switch is shown only when Bluetooth exists; otherwise the J-Link view only | `app/gui/qml/pages/ChooseDevicePage.qml:34-35,56-62,113-121` |
| The Flash page is per tab, `needsOperations` (already disabled on Bluetooth tabs); shortcuts `flash.start` / `flash.browse` | `app/gui/src/pages/flash_settings_pages.cpp:82-94,143-150`, `page_registry.h:37-39` |
| Settings sections `jlink` and `nrfutil` (minimum mode Advanced) | `flash_settings_pages.cpp:114-127` |
| Help menu: Setup wizard…, Connect a device… (J-Link only, ADR-0249), Troubleshoot connection…, Flash firmware (guided)… | `app/gui/qml/shell/HelpMenu.qml:31,38,45,52`, `connect_wizard.h:4` |
| Errors carry an optional wizard (`FirstRunSetup`, `ConnectDevice`, `FlashFirmware`, `Troubleshooting`, `BlePairing`, `LteUpdate`, `LrwUpdate`) | `libs/core/include/hwio/core/error.h:167-175,542` |
| USB presence of SEGGER devices (VID 0x1366) **without** J-Link Software: Linux sysfs, Windows cfgmgr32 (a J-Link without the SEGGER driver is listed with driver Missing); **macOS: no scan** | `libs/core/include/hwio/core/usb_probe_scanner.h:7-9,30,50-63` (plan 0047, ADR-0370) |

A Bluetooth-only CHESTER user (or a STICKER / NFC user) meets J-Link everywhere: a setup wizard that insists on
SEGGER software, a "J-Link Software is needed" wizard at later starts (until "Don't show at start"), an empty probe
list on Choose device, a Flash page and J-Link settings they cannot use.

### Re-verification on `release/2.1` (2026-12-11, implementation)

The `file:line` citations above were written against `strnad/impl-0069-rc7`. On `release/2.1` every cited fact holds;
only line numbers moved (e.g. `app_view_model.cpp:296` for the constructor lookup, `environment.cpp:896-1000` for
`dependsOn`, `device_tab_view_model.cpp:146` `restoreLastTransport()`, `:322` / `:695` / `:1238` forcing J-Link).
One difference: **plan 0042 (NFC) is already merged here** (`DeviceTabViewModel::nfcAvailable`, the
[J-Link | Bluetooth | NFC] switch of `ChooseDevicePage.qml`). The design already names NFC ("tab opens on Bluetooth (or
NFC)", D16 "no Bluetooth and no NFC"), so `defaultLocalTransport()` includes NFC from the start; no design change.

A full re-check (2026-12-11) found these differences. **Decided by the user, 2026-12-11: all five recommendations accepted** ("Accept all (Recommended)"); R5 is recorded in ADR-0514.

| # | Difference on `release/2.1` | Affects | Decision (user, 2026-12-11) |
|---|---|---|---|
| R1 | STICKER "Update firmware over J-Link…" (plan 0058 C4) opens a J-Link tab through `AppViewModel::openJLinkTab` → `DeviceTabViewModel::chooseJLinkDevice()` (`device_tab_view_model.cpp:317-327`), from `qml/sticker/InfoPage.qml:157-162`, `shell/PageHost.qml:201-202` (`sticker.legacy_firmware`) and `shell/NfcReaderList.qml:216`. Not in the D11 table; it bypasses `setTransport()`. | steps 5, 6 | keep it reachable while off (D13 spirit, like MCP `connect`, D14): the tab it opens is a J-Link tab and keeps its J-Link view (D17 extended to that choosing tab) |
| R2 | D16 cannot trigger in the shipped app: `bluetoothAvailable` / `nfcAvailable` mean "the service exists" (`AppOptions::bluetooth` / `nfc` default true, `app_view_model.h:93,97`), not "an adapter / reader is present". | step 5 | keep D16 as written on these properties (reachable in builds / tests without the services); no adapter detection |
| R3 | There is no `docs/<lang>/settings.md`; Settings and Modes are in `getting-started.md` § Settings (`docs/en/getting-started.md:78,93`). Release notes are `packaging/release-notes/v*.md`. | step 9 | the switch goes into `getting-started.md` § Settings; release notes in the next 2.1 notes file |
| R4 | The Welcome body says "…ready to work with CHESTER over a J-Link probe" (`setup_wizard.cpp:317-318`), next to the new question. | step 4 | drop "over a J-Link probe" from the Welcome text |
| R5 | `cfgmgr32` is linked only to `hwio_core` (`libs/core/CMakeLists.txt:53-55`), next to the USB scanner and its portable parsing (`usb_probe_cfgmgr.{h,cpp}`); ADR-0508 puts `IUsbHotplugMonitor` in `libs/diag`, "already linked". Also: no window-activation observer exists in `AppViewModel` yet (only `attachWindow`), contrary to "already sees activation" — mechanical, an observer is added. | step 8b | `IUsbHotplugMonitor` in `libs/core` next to `IUsbProbeScanner` (a new ADR amends ADR-0508's location); the `jlink-presence` check stays in `libs/diag` |

## Goals / Non-goals

**Goals**
1. At the first start, ask once **"Will you use a J-Link?"** — unless J-Link Software is already installed (then
   J-Link is on, no question).
2. Answer **No J-Link**: the setup wizard skips the J-Link Software step (and later starts never warn that it is
   missing); J-Link is hidden in the UI: Choose device shows Bluetooth (and NFC where present) first / only; the
   J-Link view, Flash and the J-Link settings are hidden until J-Link is turned on.
3. Turn it back on with a switch in **Settings › General**, and **auto-detect**: the app offers to turn it on when
   J-Link Software gets installed or a J-Link is plugged in.
4. Upgrading users with J-Link Software keep today's behaviour; upgrading users without it are asked once (D7). Texts in en, cs, de, pl, sk; docs in five languages.

**Non-goals**
- A multi-choice "which hardware do you have" question (not chosen by the user, 2026-12-11).
- Any change to the CLI or to the MCP tools (D14): the setting is GUI presentation, like the user mode (plan 0045
  § CLI "None").
- Uninstalling or unloading anything; the setting does not delete `jlink/*` values.

## User experience

### First start (fresh install)

Design (D1, D2, D6, D7, decided 2026-12-11); the states:

| `setup/completedVersion` | `ui/mode` | `ui/useJLink` | Software found | J-Link question on Welcome | Stored |
|---|---|---|---|---|---|
| missing (fresh, rc.3 upgrade — 0056 (a) / (b)) | any | missing | yes | no | `on` when Welcome is left |
| missing (fresh, rc.3 upgrade) | any | missing | no | **yes** | the answer |
| missing (rc.4 with a mode — 0056 (c)) | chosen | missing | no | **yes** (they never finished setup) — part of D7 | the answer |
| present, `ui/mode` missing (0056 D-3) | missing | missing | yes | no (U2 wins over D7) | `on` when Welcome is left |
| present, `ui/mode` missing (0056 D-3) | missing | missing | no | **yes**, once (D7) | the answer |
| present (2.0 upgrade) | chosen | missing | yes | no, Welcome does not open (U2 wins over D7) | `on` at this start |
| present (2.0 upgrade) | chosen | missing | no | **yes, once** (D7): Welcome opens **without** the mode block (as Help › Setup wizard…, 0056 D-2 (A)) and with the J-Link question, in place of the "J-Link Software is needed" variant for this start; it opens even when "Don't show at start" is set | the answer, on any exit (D4) |
| any | any | present | any | only via Help › Setup wizard… (D12) | — |

```
StartupCheck.run():  not completed (setup/completedVersion or ui/mode missing), or ui/useJLink missing (D7)
   └─ quick lookup: locateLibrary(locatorOptions()) — file system only, no library load (D1, D2)
        found      -> ui/useJLink = on (stored), Welcome without the J-Link question
        not found  -> Welcome with the J-Link question
```

Recommended placement (D3 (A)): a block on Welcome below the mode cards, same pattern as the mode block of plan 0056:

```
Will you use a J-Link?                                         (sub-heading)
 ( ) Yes — I connect devices with a SEGGER J-Link probe.
 ( ) No — I use Bluetooth (or NFC) only.
You can change it at any time in Settings › General.
```

**Yes** is preselected (D4). The choice is applied and stored when Welcome is left in any way ([Next], [Skip setup],
×, Esc, Cancel), as the mode (plan 0056 D-4). Steps that follow:

| Answer | Setup steps (Linux / other) |
|---|---|
| Yes (or found) | Welcome · J-Link Software · USB · nRF Util · J-Link · Done (unchanged) |
| No | recommended D5 (A): Welcome · Done. Done says: "J-Link is turned off. Turn it on in Settings › General when you get one." [Connect a device] on Done is replaced by the Choose device page on Bluetooth (the connect wizard is J-Link only, ADR-0249). |

### Later starts

| `ui/useJLink` | Start-up |
|---|---|
| on | as today: `jlink-software` check, "J-Link Software is needed" variant (ADR-0071) |
| off | no check, no library load, never "J-Link Software is needed"; the auto-detect watcher runs (below) |

The "J-Link Software is needed" variant gets a link "I don't use a J-Link" that turns J-Link off and closes the
wizard (D10, recommended).

### What "J-Link off" hides (D11)

| Item | J-Link off |
|---|---|
| Choose device: [J-Link \| Bluetooth \| NFC] switch, J-Link view, probe scan | J-Link button and view hidden; tab opens on Bluetooth (or NFC); the probe scanner never runs, so the library is never loaded |
| Flash page (rail), shortcuts Ctrl+Return / Ctrl+O | hidden on local tabs |
| Device bar "Choose another probe" (J-Link tabs) | only on Bluetooth: "Choose another device" (as today) |
| Settings › J-Link, Settings › nRF Util | hidden (as by the mode), revealed for one visit by an error link (D13) |
| Help › Connect a device…, Flash firmware (guided)… | hidden |
| Help › Troubleshoot connection… | kept (it has Bluetooth topics) |
| Help › Setup wizard… | kept: Welcome shows the J-Link question again (not only at the first start) so it is a second way to turn it on (D12) |
| "Update J-Link firmware" view | not reachable (no probe list) |
| Remote-support tabs (plan 0044) | unchanged: a joined tab shows what the host offers (D15) |

The user mode and J-Link combine: a section or row is shown when the mode shows it **and** (it is not a J-Link item
**or** J-Link is on). Basic mode's description ("Watch the console and flash firmware…") stays; D8 asks about the
wording.

When Bluetooth is not available (`DeviceTabViewModel::bluetoothAvailable` false, `device_tab_view_model.h:204`) and
there is no NFC, J-Link off would leave Choose device empty: recommended D16 (A) — Choose device shows an empty state
"No Bluetooth adapter found. Turn on J-Link in Settings › General to use a J-Link probe." with [Turn on J-Link].

### Settings › General

A new row below Mode, every mode:

**J-Link** — switch "Use a SEGGER J-Link probe" with the line "Off: J-Link pages and settings are hidden; Monitor
does not look for J-Link Software at start."

Turning it **on**: everything appears at once; when J-Link Software is not found (the quick lookup), the setup wizard
opens at the J-Link Software step (as from a `dependency.jlink_not_found` error, `SetupWizard::startStepFor`) — D9.
Turning it **off** while a J-Link tab is open or busy: D17.

### Auto-detect (J-Link off)

While J-Link is off and `ui/offerJLink` is true, the app listens for the operating system's USB hot-plug
notification (Linux, Windows, macOS) and reacts when a SEGGER device (USB vendor 0x1366) arrives. J-Link Software has
no such event, so the quick lookup runs at start and whenever the window is activated (D18). The first time either
appears (per run), a non-modal banner on top of the page area (not a toast: it waits for an answer):

> J-Link detected. Turn on J-Link support? [Turn on] [Not now] [Don't ask again]

| Found | Text |
|---|---|
| J-Link Software | "J-Link Software is installed. Turn on J-Link support?" |
| SEGGER USB device | "A J-Link probe is connected. Turn on J-Link support?" |

Turning J-Link off hides the offer for the rest of that run (D22, ADR-0517). [Turn on] = the Settings switch on (with D9). [Not now] = no offer until the next start. [Don't ask again] =
`ui/offerJLink = false` (the Settings switch is still there). Present at start counts as "appeared" — e.g. J-Link
Software installed between two runs, or a probe already plugged in (USB scan on Linux and Windows). Design: D18.

## CLI

No J-Link on/off in the CLI (D14). The one backend addition, the `jlink-presence` check, is listed by `hwio doctor`
(human and `--json`, existing envelope) like every environment check — recommended D21 (A); no new command.

## Design

The interfaces below are the **recommended design** under D1–D21; nothing in this section is decided before
approval.

### Settings keys (D6)

| Key | Type | Meaning |
|---|---|---|
| `ui/useJLink` | string `on` \| `off`, `oneOf` validator; missing = not asked | the answer / the Settings switch |
| `ui/offerJLink` | bool, default true | auto-detect offers ("Don't ask again" writes false) |

Registered next to `ui/mode` in `AppViewModel`. Read-only settings (`settings.newer_schema`): no setup wizard (as
today), so no question; J-Link on for the run.

### `JLinkUseController` (new, GUI, mirrors `UiModeController`)

`app/gui/src/viewmodels/jlink_use_controller.{h,cpp}`, QObject owned by `AppViewModel` (Qt parent, documented at
creation), GUI thread only.

```cpp
class JLinkUseController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled NOTIFY enabledChanged)   // missing key -> D7
    Q_PROPERTY(bool asked READ asked NOTIFY enabledChanged)       // key present
    Q_PROPERTY(bool offer READ offer NOTIFY offerChanged)          // banner visible
    Q_PROPERTY(QString offerText READ offerText NOTIFY offerChanged)
public:
    JLinkUseController(SettingsStore& store, std::function<bool()> softwarePresent, QObject* parent);
    [[nodiscard]] bool enabled() const noexcept;
    [[nodiscard]] bool asked() const noexcept;
    Q_INVOKABLE void setEnabled(bool on);   // stores; a write error as UiModeController (writeFailed)
    Q_INVOKABLE void acceptOffer();          // setEnabled(true) + D9
    Q_INVOKABLE void dismissOffer(bool forever);
signals:
    void enabledChanged();
    void offerChanged();
    void softwareNeeded();                   // on, software not found: AppViewModel opens setup at "jlink"
};
```

`softwarePresent` = `locateLibrary(AppViewModel::locatorOptions()).has_value()` (the existing quick lookup of
`app_view_model.cpp:276`); tests inject their own.

### Users of the controller

- `StartupCheck::decide(completed, jlinkEnabled, jlinkOk, showAtStart)`: `!completed` → Welcome (unchanged);
  `!jlinkEnabled` → None **without** running the `jlink-software` check. `run()` does the quick lookup before Welcome
  when the key is missing (D1).
- `SetupWizard`: `Q_PROPERTY(bool jlinkChoice …)` (Welcome, snapshot at start, like `modeChoice`),
  `Q_PROPERTY(bool jlinkSelected …)`, `Q_INVOKABLE void selectJLink(bool)`; applied in the same places as the mode
  (Welcome left, `aboutToClose`). `stepIds()` drops `jlink`, `usb`, `nrfutil`, `probe` while J-Link is off (D5), and
  recomputes when the choice changes on Welcome. Started from an error, the error's step is kept even when off (D13).
  `qml/wizard/SetupStep.qml` shows the block below the mode cards (object names `jlinkChoice_yes` / `_no`).
- `DeviceTabViewModel`: one helper `defaultLocalTransport()` = J-Link when enabled, else Bluetooth (else NFC, else
  J-Link with the D16 empty state); used at `:118-124` and `:897-900`; `setTransport("jlink")` refused while off;
  `configure()` (`:385`, probe picker and MCP `connect`) unchanged — MCP may still open a J-Link tab (D14).
  Property `jlinkAvailable` for QML.
- `PageRegistry` (D20 (A)): `PageDescriptor` and `SettingsSectionDescriptor` get `bool needsJLink = false` (Flash
  page, `jlink` and `nrfutil` sections true); `SettingsViewModel::sections` filters by mode **and** J-Link, the
  ADR-0361 reveal still applies (D13). A page with `needsJLink` is shown on a tab when J-Link is on **or** the tab's
  transport is J-Link (D17: a J-Link tab opened before the switch-off or by MCP `connect` keeps Flash and "Choose
  another probe"). Shortcuts follow their page's visibility.
- `HelpMenu.qml` binds `visible` of the J-Link entries to `AppViewModel.jlinkUse.enabled`; no logic in QML.
- `ErrorPanel`: when J-Link is off and the error's wizard is J-Link-only (ConnectDevice, FlashFirmware, LteUpdate,
  LrwUpdate, FirstRunSetup at a J-Link step), the panel adds [Turn on J-Link] next to "Help me fix this" (D13).

### Auto-detect watcher (D18 (C), decided 2026-12-11)

Two parts, both backend (headless, no QtGui): the check in `libs/diag`, the monitor in `libs/core` next to `IUsbProbeScanner` (ADR-0514, R5):

1. **`jlink-presence` environment check**: `locateLibrary` (file system only) + `IUsbProbeScanner::scan()`, **never
   loads the library**, `dependsOn = {}`; result "J-Link Software: found / not found · SEGGER USB devices: N" (N bounded
   by `maxUsbProbeDevices`), status Ok always (information, not a problem). It is requested with the StartupCheck's
   requester at start and when the window is activated (`AppViewModel` already sees activation), one request in
   flight; StartupCheck runs no other check while J-Link is off, so the `DiagWorker` queue (`maxQueued = 12`) keeps
   its size and a wizard's request is never replaced, only the watcher's own pending one. A failing USB scan (macOS
   `io.read_failed`, cfgmgr32) counts as "no device", logged once at debug level. Listed by `hwio doctor` (D21).
2. **`IUsbHotplugMonitor`** (new interface, one implementation per OS, a fake for tests): reports "a USB device with
   vendor 0x1366 arrived" and nothing else; bounded (one pending event, later ones coalesce).
   - **Linux:** a `NETLINK_KOBJECT_UEVENT` socket (kernel uevents; no libudev, no new dependency) read through a
     `QSocketNotifier` on the owner thread; `add` events of `usb_device` with `ID_VENDOR_ID` / `PRODUCT=1366/…` match.
     If the socket cannot be opened (sandbox), fall back to the start / activation check only, logged once.
   - **Windows:** `CM_Register_Notification` for `GUID_DEVINTERFACE_USB_DEVICE` (cfgmgr32, already linked for the USB
     scan, ADR-0370); the symbolic link `VID_1366` matches. The callback runs on a system thread: it only sets an
     atomic flag and posts a queued call (no Qt object is touched from the callback; nothing throws), and
     `CM_Unregister_Notification` in the RAII owner's destructor.
   - **macOS:** IOKit `IOServiceAddMatchingNotification` (`kIOFirstMatchNotification`, matching the class `IOUSBHostDevice`; the handler reads `idVendor` and reports only
     0x1366 — implementation 2026-12-14, after a review: Apple's USB matching rules may not accept `idVendor` alone;
     not yet confirmed by the user, to be checked on a Mac)
     on an `IONotificationPort` with a private dispatch queue (`IONotificationPortSetDispatchQueue`), so no run loop
     is needed on a Qt worker thread; the handler drains the iterator and posts a queued call. New link dependencies:
     the IOKit and CoreFoundation frameworks (system frameworks, no vendor SDK). This also gives macOS plug detection,
     which the USB scan does not (ADR-0370).
   The monitor runs only while J-Link is off and offers are on; it is stopped and joined (RAII) when J-Link is turned
   on, offers are turned off, or the app quits. `JLinkUseController` raises the offer on the first event or the first
   positive check per run.

### Errors

No new `hwio::Error` codes. Existing `dependency.jlink_not_found` is what D9 opens the setup wizard for. A failed write
of `ui/useJLink` reports the existing settings write error; the choice applies for this run.

### Translations and docs

New strings (context `SetupWizard`, `JLinkUseController`, `GeneralSection`, `ChooseDevicePage`) in cs, de, pl, sk;
glossary: "turn on J-Link support". Docs: `docs/<lang>/getting-started.md` (the question), `settings.md` (the switch),
`bluetooth.md` (Bluetooth-only use); release notes.

#### Release-notes entry (for the next 2.1 notes file)

**J-Link optional**
- At the first start the setup wizard asks **Will you use a J-Link?** (not when the J-Link Software is found). **No** shortens the setup to Welcome and Done; Choose device then opens on Bluetooth (or NFC). After an update from 2.0 without the J-Link Software it is asked once.
- **Settings › General › J-Link** (**Use a SEGGER J-Link probe**) turns J-Link off or on at any time. Off hides the J-Link view of Choose device, the Flash page, the J-Link and nRF Util settings and the J-Link guides of the Help menu, and the app no longer asks for the J-Link Software at start. Turning it on without the J-Link Software opens the setup wizard at its J-Link Software step. See [Getting started](https://github.com/hardwario/monitor/blob/v<VERSION>/docs/en/getting-started.md#jlink).
- While J-Link is off, installing the J-Link Software or plugging in a J-Link brings a banner **Turn on J-Link support?** with **Turn on**, **Not now** and **Don't ask again** (on macOS only for a probe plugged in while the app runs).
- `hwio doctor` has a new check `jlink-presence` ("J-Link Software: found · SEGGER USB devices: N") that looks for the J-Link Software and connected J-Links without loading the library.

## Decisions requiring user confirmation

| # | Question | Options | Recommendation / Decision | ADR |
|---|---|---|---|---|
| U1 | Ask at the first start whether a J-Link will be used | — | **Yes** (user, 2026-12-11) | ADR-0506 |
| U2 | Skip the question when J-Link Software is already installed | — | **Skip** ("but also skip it, if jlink SW is already installed", user, 2026-12-11) | ADR-0506 |
| U3 | What "No J-Link" does | — | Setup skips the J-Link Software step, later starts don't warn; J-Link hidden: Choose device Bluetooth (+NFC) first / only; J-Link pages, Flash and probe settings hidden until turned on (user, 2026-12-11) | ADR-0506, ADR-0507 |
| U4 | How to turn it back on | — | Switch in Settings › General **and** auto-detect offer when J-Link Software is installed or a J-Link is plugged in (user, 2026-12-11) | ADR-0507, ADR-0508 |
| U5 | A multi-choice "which hardware do you have" question | — | **Not chosen** (user, 2026-12-11) | ADR-0506 |
| D1 | How "installed" is known before Welcome — conflicts with 0056 D-5 (A) "Welcome at once, no J-Link check" | (A) the file-system lookup `locateLibrary` on the GUI thread, no library load (precedent `app_view_model.cpp:276`; D-5 removed the wait for the DiagWorker check, not a file lookup); (B) run the `jlink-software` check first (up to 5 s, reverses D-5); (C) open Welcome at once with the question and hide it when the check arrives (layout jumps) | **(A)** quick file lookup (user, 2026-12-11) | ADR-0506 |
| D2 | What counts as "installed", and what is stored then | (A) `locateLibrary` succeeds (any version; a set but missing override counts as not installed); `on` is stored when Welcome is left; (B) the full check passes (loadable, ≥ 8.00) | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0506 |
| D3 | Where the question is | (A) a block on Welcome below the mode cards; (B) its own step after Welcome | **(A)** on Welcome below the mode cards (user, 2026-12-11) | ADR-0506 |
| D4 | Preselection and what Skip setup / Cancel / × store | (A) Yes preselected, stored on any exit (as the mode, 0056 D-4); (B) nothing stored on exit, ask again next start | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0506 |
| D5 | Setup steps after "No" | (A) Welcome · Done (all of jlink, usb, nrfutil, probe depend on J-Link); (B) only the J-Link Software step skipped (user's literal words) | **(A)** Welcome · Done (user, 2026-12-11) | ADR-0506 |
| D6 | Storage | (A) `ui/useJLink` `on`/`off`, missing = not asked + `ui/offerJLink` bool; (B) `jlink/enabled` bool (the `jlink/` group belongs to the hidden J-Link section) | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0506 |
| D7 | Upgrading users (`setup/completedVersion` present, no `ui/useJLink`); rc.4 users with a mode but no `completedVersion` | (A) completed setup = J-Link on, no question; not completed = asked like a fresh install (state table); (B) ask every upgrading user once | **Upgrading users are asked once, but the skip rule of U2 wins**: an upgrading user whose J-Link Software is found is not asked (`on` is stored); one without it is asked once, even after a completed setup; rc.4 users with a mode but no completed setup as a fresh install (user, 2026-12-11; not (A) or (B) as written) | ADR-0506 |
| D8 | Rename / reword Basic mode text that mentions flashing | (A) keep; (B) a variant without flashing while J-Link is off | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0507 |
| D9 | Turning on when J-Link Software is missing | (A) open the setup wizard at the J-Link Software step; (B) only turn on (the Choose device panel shows "J-Link Software not found") | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0507 |
| D10 | "J-Link Software is needed" variant at a later start | (A) add "I don't use a J-Link" (turns off, closes); (B) unchanged ("Don't show at start" only) | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0506 |
| D11 | Exactly what is hidden (table § What "J-Link off" hides) | the table as written; or a smaller set (Choose device only) | **the table** (user, 2026-12-11) | ADR-0507 |
| D12 | Help › Setup wizard… while set | (A) Welcome always shows the J-Link question (prefilled); (B) only at the first start | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0506 |
| D13 | Errors and guides that link to J-Link while off | (A) still reachable (ADR-0361 spirit: reveal the section, the wizard opens) plus [Turn on J-Link] on the panel; (B) hide "Help me fix this"; (C) [Turn on J-Link] only | **(A)** reachable + [Turn on J-Link] (user, 2026-12-11) | ADR-0507 |
| D14 | CLI and MCP | (A) unaffected (presentation only; an MCP `connect` may still open a J-Link tab); (B) MCP J-Link tools refuse while off | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0507 |
| D15 | Remote-support tabs while off | (A) unchanged, show what the host offers; (B) hide Flash there too | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0507 |
| D16 | J-Link off and no Bluetooth (and no NFC) | (A) Choose device empty state with [Turn on J-Link]; (B) ignore the setting and show J-Link | **(A)** empty state with [Turn on J-Link] (user, 2026-12-11) | ADR-0507 |
| D17 | J-Link tabs while off (open before the switch-off, or opened by MCP `connect`) | (A) per tab: a tab whose transport is J-Link keeps Flash and "Choose another probe" until it chooses another device; busy is never interrupted; (B) refuse turning off while a J-Link tab exists | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0507 |
| D18 | Auto-detect trigger and thread | (A) a `jlink-presence` check at start + every 10 s while the window is active, on `DiagWorker` with the StartupCheck requester, one in flight; (B) only at start and window activation; (C) an OS hot-plug notification (new platform code) | **(C) OS hot-plug notifications on Linux, Windows and macOS, plus the quick lookup of J-Link Software at start and when the window is activated; no timer** (user, 2026-12-11: "isnt there some sort of system interupt?", then chose OS events + focus check) | ADR-0508 |
| D19 | The offer's form and "Don't ask again" | (A) banner with [Turn on] [Not now] [Don't ask again] (`ui/offerJLink`); (B) a toast with [Turn on] only, once per run | **(A)** banner (user, 2026-12-11) | ADR-0508 |
| D20 | Mechanism for hiding | (A) own `JLinkUseController` + `needsJLink` flag on page / section descriptors, per-tab rule (a J-Link tab keeps its J-Link items); (B) fold into `UiModeController` as a pseudo-mode filter | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0507 |
| D21 | CLI surface of the new backend check | (A) `jlink-presence` shown by `hwio doctor`, no new command; (B) a new `hwio jlink detect`; (C) none (GUI-only helper outside `libs/diag`) | **(A)** (user, 2026-12-11: recommendation accepted) | ADR-0508 |
| D22 | The offer right after the user turns J-Link off (Settings, Welcome "No", "I don't use a J-Link") while J-Link Software is found or a J-Link is plugged in (found in implementation, 2026-12-14) | (A) hide the offer for the rest of that run; the next start follows ADR-0508; (B) keep it (offer at once, every start) | **(A)** "Hide for the run" (user, 2026-12-14) | ADR-0517 |

## Implementation steps

- [x] 1. After approval (not an implementation step): ADRs (amend ADR-0392 D-5 / ADR-0071 for the start-up decision, ADR-0359 / ADR-0361 for the
      J-Link visibility filter, ADR-0081 for the default transport); plan status Approved.
- [x] 2. Keys `ui/useJLink`, `ui/offerJLink`; `JLinkUseController` with injected `softwarePresent`; unit tests
      (missing / on / off, upgrade D7, read-only settings, write failure).
- [x] 3. `StartupCheck`: quick lookup before Welcome (D1, D2), `decide()` with `jlinkEnabled`, no check while off;
      decision-table tests.
- [x] 4. `SetupWizard`: J-Link block on Welcome (D3, D4, D12), `stepIds()` per D5, Done texts, "I don't use a J-Link"
      in the JLinkNeeded variant (D10); `SetupStep.qml`; C++ and Qt Quick tests.
- [x] 5. `DeviceTabViewModel::defaultLocalTransport()` and `jlinkAvailable`; `ChooseDevicePage.qml` switch / views and
      the D16 empty state; tests that the probe scanner never loads the library while off.
- [x] 6. `needsJLink` on `PageDescriptor` / `SettingsSectionDescriptor`; rail, Settings sections, shortcuts, Help menu,
      device bar; reveal for one visit kept (D13); `ErrorPanel` [Turn on J-Link].
- [x] 7. Settings › General row (switch), D9 hand-off to the setup wizard, D17 behaviour.
- [x] 8. `jlink-presence` check in `libs/diag` (unit tests with a temporary search root and a fake
      `IUsbProbeScanner`; asserts the library is never loaded); `hwio doctor` lists it (CLI end-to-end, D21); the
      check at start and on window activation, and the banner (D18, D19) — GUI part: `JLinkWatcher` (owned by
      `StartupCheck`, its requester; owns the `IUsbHotplugMonitor`), tests in `jlink_watcher_test.cpp`.
- [x] 8b. `IUsbHotplugMonitor` with Linux (netlink uevent), Windows (`CM_Register_Notification`) and macOS (IOKit,
      dispatch queue) implementations and a fake; RAII start / stop; unit tests of the event parsing (Linux uevent
      text, Windows symbolic link, macOS matching parameters and vendor check) and of coalescing (D18). Windows and macOS
      shims are not compiled on Linux: CI (macOS, Windows) builds them; the macOS part needs the manual check.
- [x] 9. `update_translations`, cs / de / pl / sk, glossary; docs en / cs / de / pl / sk; release notes.
- [ ] 10. Verification below; plan status Done. **Automated part passed 2026-12-14** (HEAD `1584de98`): `linux-debug` ctest
      2960 / 2960; full ASan + UBSan 2959 / 2959, no report; full TSan 2876 / 2877 — the one failure is an intermittent
      data race in `libs/remote` (`RemoteCli.HostSendsItsCommandTreeAndLearnsForTheJoiner`, `relay_client.cpp` /
      `tunnel.cpp`), code this plan does not touch, passing 3 / 3 on rerun; clang-tidy zero findings; clang-format,
      qmllint, `check_translations` (0 unfinished cs / de / pl / sk), `tools/check-lfs.sh`, `tools/check-includes.sh`
      clean; Welcome with both blocks fits 960 x 600 in en / cs / de / pl / sk (`tst_jlink_use.qml`). **Open:** the
      Windows and macOS hot-plug code (`usb_hotplug_monitor_win.cpp`, `_mac.cpp`) is reviewed but not compiled on
      Linux (CI); the manual checks of § Tests and verification (Linux, Windows, macOS, real J-Link). Status stays In progress until they pass.

## Tests and verification

- **Unit (GoogleTest):** `JLinkUseController` states; `StartupCheck::decide` table (completed × enabled × jlinkOk ×
  showAtStart); `SetupWizard::stepIds` for on / off / from error on Linux, macOS, Windows; `detectJLink` with a
  temporary SEGGER tree via the `jlink-presence` check, a missing override (D2), a fake scanner with 0 / 1 / 65 devices and a failing scan.
- **Qt Quick:** Welcome shows the J-Link block only when not found; leaving Welcome by each exit stores the choice;
  off hides Flash, J-Link / nRF Util sections, Help entries, the J-Link button; a deep link reveals the section for
  one visit; Settings switch on / off; the banner buttons; the D16 empty state.
- **No library load while off:** a test with the fake J-Link library counts loads (`ProbeScanner` attempts,
  `jlink-software` check runs) over a start and a Choose device visit: zero.
- **Tests set their own lookup:** the existing setup tests set `$HWIO_JLINK_LIBRARY` (`setup_wizard_test.cpp:437,680`);
  the new lookup is injected so "found" / "not found" is explicit in every test.
- `linux-debug`, ASan + UBSan, TSan (the watcher on `DiagWorker`), clang-tidy zero findings, clang-format, qmllint,
  `check_translations` 0 unfinished.
- **Queue:** a test with all 8 tabs' wizards, the global wizard and repeated window activations shows no wizard
  request is dropped (`requestDropped`) by the watcher.
- **Hot-plug:** the fake monitor fires 0 / 1 / 100 events (coalesced to one offer); stop during an event (TSan);
  the Linux socket failing to open falls back without an error shown.
- **Manual (Linux, Windows, macOS):** fresh profile without J-Link Software → question; answer No → Welcome · Done,
  Choose device on Bluetooth, no Flash; install J-Link Software → banner; plug a J-Link (Linux, Windows) → banner;
  plug a J-Link on macOS → banner; turn on → setup at the J-Link step when needed; fresh profile with J-Link
  Software → no question; upgrade profile with `setup/completedVersion` and J-Link Software → unchanged; the same
  without J-Link Software → Welcome with the J-Link question once (D7).

## Risks and open points

- **D-5 / ADR-0392 amendment:** the quick lookup runs on the GUI thread before Welcome. On Windows it reads the
  registry and lists `%ProgramFiles%\SEGGER`; expected well under 50 ms, but a slow network-mapped `ProgramFiles` is
  conceivable. The existing constructor lookup (`app_view_model.cpp:276`) already pays this cost, so its result can be
  reused rather than repeated.
- **macOS:** no USB scan (ADR-0370), so a probe already plugged in at start is not seen; plugging it in while the app
  runs is (IOKit notification, D18).
- **Hot-plug code is new platform code on three OSes** (D18): Linux netlink may be blocked in a sandbox (Flatpak,
  open question 7), hence the fallback; the macOS IOKit part needs a manual check on real hardware.
- **Windows without the SEGGER driver:** the probe appears with driver Missing — that is exactly the "plugged in, no
  software" case; turning on then opens the J-Link Software step (D9).
- **Flash page and serial firmware update:** plan 0071 plans a WIMBER firmware update over USB serial; a Flash page
  marked `needsJLink` would hide it. When 0071 lands, `needsJLink` must become "J-Link-only actions" rather than the
  whole page.
- **NFC and serial:** NFC (plan 0042) is on another branch and plan 0071 plans a USB serial transport; both count as
  "not J-Link" and stay visible when off. Whoever merges them adds them to `defaultLocalTransport()`.
- **Support instructions** ("open the Flash page") fail for a No-J-Link user; the docs say where the switch is.
- **Two questions on Welcome** (mode + J-Link) make it longer; the Welcome view must still fit at the minimum window
  size in every language (plan 0073 S7 style check).
- Amends frozen plans 0045, 0056 (and 0008's start-up behaviour) only through ADR-0506, ADR-0507 and ADR-0508.

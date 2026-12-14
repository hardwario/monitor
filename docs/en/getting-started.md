# Getting started

[Documentation](index.md) › Getting started

HARDWARIO Monitor shows the console and the log of HARDWARIO CHESTER devices and flashes their firmware, over a
SEGGER J-Link probe. The console also works over Bluetooth LE ([Bluetooth LE](bluetooth.md)). The MCP server for AI
assistants is available in the command line (`hwio`, see [MCP server](mcp.md)).

Before you start, install the app and the SEGGER J-Link Software ([Installing](install.md)). Without a J-Link (for
example Bluetooth only) you do not need the J-Link Software: answer **No** to **Will you use a J-Link?** at the first
start ([J-Link on or off](#jlink)).

## The device

CHESTER has two MCUs, called **targets**:

| Target | MCU | What you can do |
|---|---|---|
| `app` | the application MCU (nRF52840) | console and log (RTT), flash, erase, reset, recover |
| `lte` | the LTE MCU (nRF9160 or nRF9151) | flash the LTE firmware and the modem firmware, erase, reset, recover; it has no console |

Connect the J-Link to the computer over USB and to the CHESTER's programming connector, and power the CHESTER with
batteries or through its USB-C power input.

## Connect

1. Start **HARDWARIO Monitor**. The first tab, **New device**, shows **Choose a device to connect** with the J-Link
   probes connected to this computer. The list refreshes every two seconds. (With [J-Link off](#jlink) it opens on
   [Bluetooth](bluetooth.md).)
2. Pick the probe. A probe already open in another tab shows **In use (tab N)**; choosing it switches to that tab. A
   probe held by another program shows **In use by another program** and cannot be chosen.
3. Under **Device**, keep **CHESTER** and choose the target: **app** or **lte**.
4. Press **Connect**.

The device bar at the top of the tab shows the probe, the target and the state: **Connecting…**, **Connected ·
3.30 V** (with the target voltage), **Reconnecting…**, or **Disconnected — reason**. **Connect** and **Disconnect**
(<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>D</kbd>) are on the right, and <kbd>F4</kbd> reconnects.

If no probe is found, the page says **No J-Link probe found** and whether the J-Link Software was found. Check the
USB cable, and on Linux the udev rule ([Installing](install.md#usb-access-to-the-j-link)). `hwio doctor` checks all of
it.

**Guide me** on that page, or **Not sure how to connect? Guide me** below the probe list, opens the Connect
wizard: it helps you choose the probe, connect the cable and the power, checks the connection and then connects the
tab.

### Connection options

**⋯** (**Advanced**) in the device bar holds the options of this probe. HARDWARIO Monitor remembers them per probe
serial number. They apply on the next connect.

| Option | Default | Meaning |
|---|---|---|
| **Automatic speed** | on | The J-Link picks the speed. Off: **J-Link speed (kHz)**, 5 to 50000 |
| **RTT latency (ms)** | 0 (the device's value, 50 ms for CHESTER) | How often the console is read |
| **Auto-reconnect** | on | Connect again by itself after the link drops |
| **Reset on connect** | off | Reset the device when connecting |
| **Save console to log file** | on | Write a [console file](console.md#console-files) |

Probes without their own options use the defaults in **Settings → J-Link**.

## Tabs

Each device is a tab; up to 8 can be open. <kbd>Ctrl</kbd>+<kbd>T</kbd> or **+** opens a new tab,
<kbd>Ctrl</kbd>+<kbd>W</kbd> closes it (middle-click on a tab does too), <kbd>Ctrl</kbd>+<kbd>Tab</kbd> and
<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Tab</kbd> switch. If an operation is running in the tab, closing it asks first.

The rail on the left switches the pages of the tab: **Console** (<kbd>Ctrl</kbd>+<kbd>1</kbd>) and **Flash**
(<kbd>Ctrl</kbd>+<kbd>2</kbd>). **Settings** (<kbd>Ctrl</kbd>+<kbd>,</kbd>) opens as a tab of its own.

The app always starts with one **New device** tab (**Choose a device to connect**); the tabs of the last session are
not reopened.

Only one window of the app runs at a time. Starting it again brings the open window to the front.

## Pages

- [Console](console.md): the device's shell and log, search, filter, history, batch files, console files.
- [Flashing](flashing.md): application and LTE firmware, erase, recover, reset.

## Settings

| Section | What is there |
|---|---|
| **General** | **Mode** (Basic, Advanced, Expert), **J-Link** ([on or off](#jlink)), **Language** (System, English, Čeština, Deutsch, Polski, Slovenčina), **Theme** (System, Light, Dark) |
| **Console** | font size, timestamps, line wrap, command suggestions, command history, console files and their folder |
| **J-Link** | the J-Link library (**Automatic** or **Custom path**) and the default connection options |
| **nRF Util** | the nRF Util program (**Automatic** or **Custom path**), needed only for the LTE modem firmware |
| **AI assistants (MCP)** | the [MCP server](mcp.md) for AI assistants |
| **Expert** | the [support server](remote-support.md#settings) |
| **About** | the version (with **Copy** for support), the [update check](privacy.md#update-check), the `hwio` command of this installation, licences, links |

Changes apply immediately.

<a id="modes"></a>
### Modes

The **Mode** decides how much Settings shows. At the first start (and once after updating from 2.0.0-rc.3 or older)
the first step of the setup wizard, **Welcome**, asks **How do you want to use HARDWARIO Monitor?**: click a mode, or
select it with <kbd>↑</kbd> / <kbd>↓</kbd>. **Advanced** is preselected; if you had **Show expert maintenance
actions** on in an older version, **Expert** is. The selected mode is stored when you leave the step in any way:
**Next**, **Skip setup**, **Cancel**, **×** or <kbd>Esc</kbd>. Change it at any time in **Settings › General › Mode**.

| Shown | Basic | Advanced | Expert |
|---|---|---|---|
| **General**: Mode, Language, Theme | ✓ | ✓ | ✓ |
| **Console**: font size, timestamps, line wrap, console files, log folder | ✓ | ✓ | ✓ |
| **Console**: command suggestions, reading the command list, **Remember commands**, **Clear history** | | ✓ | ✓ |
| **J-Link**: Library, Default speed, Auto-reconnect | | ✓ | ✓ |
| **J-Link**: RTT latency, Reset on connect | | | ✓ |
| **nRF Util**, **AI assistants (MCP)** | | ✓ | ✓ |
| **Expert**: Support server | | | ✓ |
| **About**, with **Include pre-releases** in Advanced and Expert | ✓ | ✓ | ✓ |
| **Flash › Maintenance**: **Erase everything…**, **Recover…**, the LTE MCU | | | ✓ |

A mode only hides settings: a hidden setting keeps its value and is still used (for example a custom J-Link library
path in Basic mode). When an error or a guide opens a setting that the mode hides (**Open Settings**), it is shown
for that visit with the note "Shown because it was needed."; the mode does not change.

<a id="jlink"></a>
### J-Link on or off

HARDWARIO Monitor also works without a J-Link, for example with CHESTER over [Bluetooth LE](bluetooth.md) or STICKER
over [NFC](sticker-nfc.md). Then you can turn J-Link off, and the app hides everything that needs it.

**At the first start**, the **Welcome** step of the setup wizard asks **Will you use a J-Link?** below the modes:

- **Yes — I connect devices with a SEGGER J-Link probe.** (preselected): the setup wizard goes on with the J-Link
  Software, USB access (Linux), nRF Util and the J-Link.
- **No — I use Bluetooth (or NFC) only.**: the setup wizard has only **Welcome** and **Done**, which says "J-Link is
  turned off. Turn it on in Settings › General when you get one." The **New device** tab then opens on Bluetooth.

The answer is stored when you leave **Welcome** in any way, like the mode. The question is not asked when the J-Link
Software is found on the computer: J-Link is then on. After an update from an older version on a computer without
the J-Link Software, it is asked once. **Help › Setup wizard…** asks it again. At a later start with J-Link on and
the J-Link Software missing, the setup wizard shows **J-Link Software is needed**; its link **I don't use a J-Link**
turns J-Link off and closes the wizard.

**Settings › General › J-Link**: the switch **Use a SEGGER J-Link probe**, in every mode. When it is off:

- **Choose a device to connect** has no J-Link view: **Connect via** offers Bluetooth (and NFC) only, and the app does
  not look for J-Link probes.
- The **Flash** page is hidden. A tab that already uses a J-Link keeps it until you choose another device.
- **Settings › J-Link** and **Settings › nRF Util** are hidden (an error that needs them still opens them for that
  visit, like a setting the mode hides).
- **Help › Connect a device…** and **Help › Flash firmware (guided)…** are hidden.
- At start the app does not look for the J-Link Software and never shows **J-Link Software is needed**.

Turning it on shows everything again at once. If the J-Link Software is not found, the setup wizard opens at its
**J-Link Software** step. An error about a J-Link while it is off offers **Turn on J-Link** next to **Help me fix
this**.

While J-Link is off, the app notices when you install the J-Link Software or plug in a J-Link, and asks once per run in
a banner above the page: "J-Link Software is installed. Turn on J-Link support?" or "A J-Link probe is connected. Turn
on J-Link support?"

- **Turn on**: turns the switch on (as above).
- **Not now**: no question until the next start.
- **Don't ask again**: the app stops asking; the switch in **Settings › General** stays.

A probe that is already plugged in when the app starts counts too on Linux and Windows. On macOS the app sees a J-Link
only when you plug it in while the app runs.

## Help

**Help** at the bottom of the rail:

- **Keyboard shortcuts (F1)**: every shortcut of the app (also <kbd>Ctrl</kbd>+<kbd>/</kbd>).
- **Setup wizard…**: checks the J-Link Software, USB access (Linux), nRF Util and the probes.
- **Connect a device…**: the Connect wizard (probe, cable, power, a live check, connect).
- **Troubleshoot connection…**: choose the problem; the wizard runs checks and guides you step by step.
- **Flash firmware (guided)…**: flashes application firmware step by step ([Flashing](flashing.md)).

**Connect a device…** and **Flash firmware (guided)…** are hidden while [J-Link is off](#jlink).
These three work on the current device tab (from the Settings tab: on the device tab shown last). They work with a
device connected to this computer: on a [support session](remote-support.md#join-a-session) tab they do not
open and say so.
- **Create diagnostic report…**: a zip file for HARDWARIO support ([Privacy](privacy.md#diagnostic-report)).
- **Documentation ↗**: these pages on GitHub, for the installed version of the app and in the app language (English
  where a page is not translated).

<a id="guides-and-views"></a>
### Guides and other views

Guides (the setup, Connect, Troubleshooting and guided flash wizards and **Update LTE firmware…**), the diagnostic
report, the keyboard shortcuts, the J-Link firmware update, **Join support session…** and **Share with support…** open
in the page area of the tab, next to the rail; the tabs and the rail stay. **×** or <kbd>Esc</kbd> closes them and the page shown before comes back. Switching to
another tab closes them too, except while they work (the report collecting, the J-Link firmware being written).

While a guide runs you can open the other pages of the tab, for example the console: **Wizard** at the top of the rail
(and a small badge on the device tab) brings the guide back where it was. Every device tab can run its own guide.
While the Connect, Troubleshooting or guided flash wizard is open, **Choose another device** of that tab waits until
you close it: the wizard chooses the tab's device. Connect and disconnect stay available, and the wizard follows them.

The setup wizard covers the page area of every tab while it is open. A guide that runs in a tab goes on underneath
(its badge stays) and is shown again when the setup wizard closes. Other guides start only after the setup wizard is
closed (**Finish or close the setup wizard first.**).

When something fails, the app shows what happened, the probable cause (**Probably:**) and what to do
(**What to do:**). **Details** shows the error code; [Troubleshooting](troubleshooting.md) lists every code.
**Learn more ↗** opens the entry of the error code on that page in your browser.

## Command line

Everything the app does with a J-Link is also a command:

```sh
hwio jlink list                       # the connected probes
hwio chester app console              # the console of the application MCU
hwio chester app flash firmware.hex
hwio doctor                           # check the installation
```

See [Command line](cli.md).

`hwio-monitor --version` prints the version of the desktop app and `hwio-monitor --help` its options; neither opens
a window. On Windows the text appears in the Command Prompt or PowerShell window you started it from.

# Installing HARDWARIO Monitor

[Documentation](index.md) › Installing

HARDWARIO Monitor is one package per operating system. Each package holds the desktop app (`hwio-monitor`) and the
command-line tool (`hwio`). You also need **SEGGER J-Link Software** for the J-Link probe and, only for the LTE
modem firmware, **Nordic nRF Util**. Neither is included in the packages; HARDWARIO Monitor uses them from your
installation.

## Download

Get the latest release from the [releases page][releases].

| System | File |
|---|---|
| Windows 10 22H2 or newer, 64-bit | `hwio-monitor-<version>-windows-x64.msi` |
| Windows 10 22H2 or newer, 64-bit, without installing ([portable ZIP](#windows-without-installing-portable-zip)) | `hwio-monitor-<version>-windows-x64-portable.zip` |
| macOS 13.3 or newer, Apple silicon and Intel | `hwio-monitor-<version>-macos-universal.dmg` |
| Ubuntu 24.04 or newer, Debian 13 or newer | `hardwario-monitor_<version>_amd64.deb` |
| Ubuntu 22.04 or newer and other Linux distributions with glibc 2.35 or newer, x86-64 | `hwio-monitor-<version>-x86_64.AppImage` |

Every release also has a `SHA256SUMS` file. To check a download:

```sh
sha256sum -c SHA256SUMS --ignore-missing
```

## Windows

1. Run the MSI. It installs for all users into `C:\Program Files\HARDWARIO\Monitor` and asks for administrator
   rights.
2. In the feature list:
   - **Add hwio to PATH** (on): the `hwio` command works in new terminals.
   - **Desktop shortcut** (off): a shortcut on the desktop.
3. Start **HARDWARIO Monitor** from the Start menu.

The installer is signed by HARDWARIO a.s. While a new release is still unknown to Microsoft SmartScreen, Windows may
warn before it runs: choose **More info → Run anyway**.

Installing a newer version replaces the older one; settings are kept. An older version cannot be installed over a
newer one ("A newer version of HARDWARIO Monitor is already installed."): uninstall first. Uninstall from
**Settings → Apps**.

Silent install, for example with the desktop shortcut:

```bat
msiexec /i hwio-monitor-<version>-windows-x64.msi /qn ADDDESKTOPSHORTCUT=1
```

<a id="windows-without-installing-portable-zip"></a>
## Windows without installing (portable ZIP)

Without administrator rights, to try a release next to the installed version, or to carry HARDWARIO Monitor on a USB
stick, use `hwio-monitor-<version>-windows-x64-portable.zip`. **SEGGER J-Link Software is still installed separately,
and its installer needs administrator rights once** (see [SEGGER J-Link Software](#segger-j-link-software)). Without
it, the portable copy works over Bluetooth, joins remote support sessions and shows the documentation, but it has no
J-Link console and cannot flash; the setup wizard explains what is missing.

1. Extract the ZIP (Explorer **Extract all**, 7-Zip or `tar -xf`). It holds one folder,
   `hwio-monitor-<version>-windows-x64`.
2. Start `hwio-monitor.exe` in that folder.
3. Run `hwio.exe` with its full path, or add the folder to your own `PATH`. **Settings → About → Command line** shows
   the full path.

What is different from the installed app:

- No Start-menu entry, no desktop shortcut, no uninstall entry, and `hwio` is not on the `PATH`. **Settings → About**
  shows `(zip)` after the version.
- **Extract all** marks the extracted files as downloaded, so while a release is new the first start may show the
  SmartScreen warning, as the installer does: choose **More info → Run anyway**. `hwio-monitor.exe` and `hwio.exe` are
  signed by HARDWARIO a.s. The ZIP itself cannot be signed: check it with `SHA256SUMS` (in PowerShell,
  `Get-FileHash <file>` shows the hash) or with `gh attestation verify <file> --repo hardwario/monitor`.
- Settings, logs, console files, the firmware cache and the MCP token stay in your Windows profile, in the same
  folders as with the installed app ([What is stored where](privacy.md#what-is-stored-where)). A portable and an
  installed copy share them. On a USB stick, nothing of this travels with the stick: every computer keeps its own.
- One HARDWARIO Monitor window runs per user, whichever copy: starting the portable copy while the installed app runs
  (or the other way round) brings the running window to the front. Close the other HARDWARIO Monitor first.
  `hwio.exe` works next to a running app as usual.
- **Updating:** the update notice and **Check now** work as in the installed app; **Download** opens the release
  page. Extract the new ZIP into a **new** folder and delete the old folder. Do not extract over the old folder: files
  of the old version could stay behind. Your data stays where it is.
- An AI assistant set up with the full path of `hwio.exe` must be set up again when the folder moves or the USB stick
  gets another drive letter (**Settings → AI assistants** shows the current path).
- **Removing:** delete the folder. Your data stays in `%APPDATA%\HARDWARIO` and `%LOCALAPPDATA%\HARDWARIO\Monitor`;
  delete those two folders too if you want.
- Do not delete the file `portable` in the folder: it tells HARDWARIO Monitor that it is the portable copy.

## macOS

1. Open the DMG and drag **HARDWARIO Monitor** to **Applications**.
2. Start it from Applications. The app is signed by HARDWARIO and notarized by Apple, so it opens without a warning.

The `hwio` command is inside the app bundle and is not on the `PATH`. **Settings → About → Command line** shows its
path and a command that creates a link, which you can copy:

```sh
sudo ln -s '/Applications/HARDWARIO Monitor.app/Contents/MacOS/hwio' /usr/local/bin/hwio
```

**Bluetooth:** the first time you open the Bluetooth view of the app, or run the first `hwio ble` command, macOS asks
for Bluetooth access. For `hwio` macOS gives the permission to the app you run it from, usually Terminal. If you
declined, allow it in **System Settings → Privacy & Security → Bluetooth**.

To update, replace the app in Applications with the new one. To uninstall, move it to the Bin.

## Linux

### .deb (Ubuntu 24.04+, Debian 13+)

```sh
sudo apt install ./hardwario-monitor_<version>_amd64.deb
```

The package installs into `/opt/hardwario-monitor`, puts `hwio-monitor` and `hwio` into `/usr/bin`, adds the app to the
desktop menu, and installs the udev rule for J-Link probes (`/usr/lib/udev/rules.d/60-hardwario-jlink.rules`). It
depends on `bluez` for Bluetooth. Remove it with `sudo apt remove hardwario-monitor`.

### AppImage (Ubuntu 22.04+ and other distributions)

```sh
chmod +x hwio-monitor-<version>-x86_64.AppImage
./hwio-monitor-<version>-x86_64.AppImage
```

The AppImage holds both programs. It starts the command-line tool when `hwio` is the first argument, or when it is
started through a link named `hwio`:

```sh
./hwio-monitor-<version>-x86_64.AppImage hwio jlink list
ln -s "$PWD/hwio-monitor-<version>-x86_64.AppImage" ~/.local/bin/hwio
```

Without FUSE (some containers and minimal systems), add `--appimage-extract-and-run` or set
`APPIMAGE_EXTRACT_AND_RUN=1`. The AppImage does not update itself and does not install the udev rule: see the next
section.

<a id="usb-access-to-the-j-link"></a>
### USB access to the J-Link

The .deb installs this rule. With the AppImage, install it once:

```sh
echo 'SUBSYSTEM=="usb", ATTR{idVendor}=="1366", TAG+="uaccess"' | sudo tee /etc/udev/rules.d/60-hardwario-jlink.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
```

Then unplug the J-Link and plug it in again. The rule gives the probe to the user logged in at the computer, not to
every account. A user connected only over SSH has no such login and needs a rule of their own.

SEGGER's installer may add `/etc/udev/rules.d/99-jlink.rules` with `MODE="0666"`, which lets every account on the
computer use the probe. `hwio doctor` warns about it ([usb.world_accessible](troubleshooting.md#usb.world_accessible)).
Remove that rule, or its `MODE`, if you do not want that; a J-Link Software update may install it again.

### Bluetooth

Bluetooth uses BlueZ. If it is not running: `sudo systemctl start bluetooth`. Pairing needs a program that asks for
the passkey (a pairing agent), usually the desktop's Bluetooth settings. See [Bluetooth LE](bluetooth.md#pairing).

<a id="segger-j-link-software"></a>
## SEGGER J-Link Software

Install **J-Link Software and Documentation Pack 8.00 or newer** from the SEGGER website. HARDWARIO Monitor finds it
in the default locations:

| System | Searched |
|---|---|
| Windows | the install path in the registry (`SOFTWARE\SEGGER\J-Link`), `C:\Program Files\SEGGER\JLink*` |
| macOS | `/Applications/SEGGER/JLink`, `/Applications/SEGGER/JLink_V*` |
| Linux | `/opt/SEGGER/JLink`, `/opt/SEGGER/JLink_V*` |

When several versions are installed, the newest is used. To use another copy, choose **Custom path** in
**Settings → J-Link → Library**, or for the command line pass `--jlink-library PATH` or set `HWIO_JLINK_LIBRARY`.
The order is: `--jlink-library`, then `HWIO_JLINK_LIBRARY`, then the setting, then the default locations. A path
that does not exist is an error; HARDWARIO Monitor then does not fall back to the default locations.

<a id="nordic-nrf-util-lte-modem-firmware-only"></a>
## Nordic nRF Util (LTE modem firmware only)

nRF Util updates the modem firmware of the LTE MCU. Everything else works without it. In the app, **Download nRF
Util ↗** opens the right download for your computer.

**Windows**

1. Download [nrfutil.exe][nrfutil-win] into your **Downloads** folder.
2. Open PowerShell in the Downloads folder (`cd $HOME\Downloads`) and run:

   ```powershell
   .\nrfutil.exe install device
   ```

Alternatively run `winget install --id NordicSemiconductor.nrfutil` and then `nrfutil install device` in a new terminal.
If Windows reports that `VCRUNTIME140.dll` is missing (or `nrfutil.exe` exits without any output), install the
[Microsoft Visual C++ Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe), or use winget, which installs it automatically.

**macOS**

1. Download [nrfutil][nrfutil-mac] (one file for Intel and Apple silicon) into your **Downloads** folder.
2. Open Terminal and run:

   ```sh
   cd ~/Downloads
   chmod +x nrfutil
   ./nrfutil install device
   ```

   If macOS says that nrfutil cannot be opened, open **System Settings › Privacy & Security**, click **Open Anyway**
   for nrfutil and run `./nrfutil install device` again. Alternatively run
   `xattr -d com.apple.quarantine nrfutil` in the same Terminal first.

**Linux**

1. Download nrfutil for [x86-64][nrfutil-linux] or [ARM64][nrfutil-linux-arm] into your **Downloads** folder.
2. Open a terminal and run:

   ```sh
   cd ~/Downloads
   chmod +x nrfutil
   ./nrfutil install device
   ```

The first run needs the internet: nrfutil installs itself and its `device` command into `.nrfutil` in your home
folder (`~/.nrfutil/bin`, on Windows `%USERPROFILE%\.nrfutil\bin`). HARDWARIO Monitor finds it there by itself; you
do not need to change the `PATH`. Then click **Check again** in **Settings → nRF Util**, or run `hwio doctor`. You
can delete the downloaded file afterwards. Other systems: [nRF Util download page][nrfutil-page].

**Advanced.** HARDWARIO Monitor looks for nRF Util in **Settings → nRF Util → Path** (or `--nrfutil PATH`, or
`HWIO_NRFUTIL`), then on the `PATH`, then in `~/.nrfutil/bin` (`%USERPROFILE%\.nrfutil\bin` on Windows) and
`/usr/local/bin`. If it is too old: `~/.nrfutil/bin/nrfutil self-upgrade` / `~/.nrfutil/bin/nrfutil upgrade device` (Windows: `& "$HOME\.nrfutil\bin\nrfutil.exe" self-upgrade` / `& "$HOME\.nrfutil\bin\nrfutil.exe" upgrade device`).

[nrfutil-win]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/x86_64-pc-windows-msvc/nrfutil.exe
[nrfutil-mac]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/universal-apple-darwin/nrfutil
[nrfutil-linux]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/x86_64-unknown-linux-gnu/nrfutil
[nrfutil-linux-arm]: https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/aarch64-unknown-linux-gnu/nrfutil
[nrfutil-page]: https://www.nordicsemi.com/Products/Development-tools/nrf-util

## Check the installation

```sh
hwio doctor
```

`hwio doctor` checks the J-Link Software, nRF Util, USB access to the J-Link (Linux), other programs that hold a
probe, the connected probes and their firmware, the settings and log folders, and Bluetooth. Every problem comes with
what to do. In the app, the same checks are part of the diagnostic report (**Help → Create diagnostic report…**), and
**Settings → J-Link** and **Settings → nRF Util** show what was found.

Next: [Getting started](getting-started.md).

[releases]: https://github.com/hardwario/monitor/releases/latest

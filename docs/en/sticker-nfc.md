# STICKER over NFC

[Documentation](index.md) › STICKER over NFC

HARDWARIO Monitor configures HARDWARIO STICKER through an NFC reader connected to the computer, with the functions
of the HARDWARIO Manager mobile app. It talks to the STICKER firmware 2.0 over its NFC mailbox. The firmware cannot be
updated over NFC (STICKER has no bootloader for it); flash it over J-Link: see
[Updating STICKER firmware](sticker-firmware.md).

- The **desktop app** shows the device info, runs commands and edits the configuration, including the alarms
  ([In the desktop app](#desktop-app)).
- The **command line** (`hwio sticker`, `hwio nfc`) also reads the history and handles the 1-Wire slots, the LoRaWAN
  keys and key changes ([Command line](#command-line)).
- **AI assistants** get read-only MCP tools ([MCP server](mcp.md)).

<a id="nfc-reader"></a>
## The NFC reader

You need a PC/SC reader that supports ISO 15693 (NFC-V) with the PC/SC "transparent exchange". The **ACS ACR1552**
is tested; other readers may work and show **untested** in `hwio nfc readers`.

- **Windows, macOS:** the smart-card service is part of the system. Connect the reader.
- **Linux:** install the smart-card service and the CCID driver, then re-plug the reader:

  ```sh
  sudo apt install pcscd libccid
  ```

  The Debian package of HARDWARIO Monitor installs them for you. If `hwio doctor` reports **NFC reader access**,
  unplug the reader and plug it in again (the service needs access rights it gets only on a new connection).

Check the reader:

```sh
hwio nfc readers
```

The ACR1552 shows two entries; the one with **PICC** is the NFC slot (the **SAM** slot is for smart-card modules).
Place the STICKER flat on the reader, the NFC antenna side down. STICKER needs a battery: the NFC mailbox works only
while the device is powered.

<a id="lift-and-replace"></a>
The STICKER firmware wakes up when the NFC field of the reader appears, so Monitor sometimes has to restart the
field: after the STICKER restarts (`--save`, restart, reset and key commands) and after about two minutes without an
answer. Only on the ACR1552 does Monitor switch the field off and on for it; on other readers this can make the reader
lose the tag until it is unplugged (seen on an ACS ACR1581). On those readers Monitor asks instead: when the app (in
the tab's device bar and in the progress of the running command) or the command line shows **Lift the STICKER and
place it back.**, lift the STICKER for a moment and put it back on the reader. `hwio nfc readers` shows the method in
the column **FIELD RECOVERY** (`rf-off-on` or `ask-user`).

<a id="desktop-app"></a>
## In the desktop app

<a id="connect-via-nfc"></a>
### Connect via NFC

1. In a **New device** tab, choose **Connect via** › **NFC**. **Read a STICKER** lists the NFC readers connected to
   this computer with **Tag present** or **No tag**; the list refreshes by itself. A single reader is selected for
   you; a reader that another tab uses shows **In use (tab N)**.
2. Place the STICKER on the reader. The status line goes from **Place the STICKER on the reader.** to **Reading
   STICKER…**, and the STICKER opens in the tab.

Without a reader the page says **No NFC reader** with **Run checks**, which opens the diagnostic report (it also
checks the smart-card service). A STICKER placed on the reader later opens its own tab; a STICKER that already has a
tab comes back to that tab.

<a id="sticker-tab"></a>
### The STICKER tab

The tab is named after the STICKER (its name from the [key file](#key-file), for example **STICKER · Front door**).
Its pages are **Info**, **Commands** and **Configuration** (<kbd>Ctrl</kbd>+<kbd>1</kbd>, <kbd>Ctrl</kbd>+<kbd>2</kbd>,
<kbd>Ctrl</kbd>+<kbd>3</kbd>).

The **device bar** at the top shows the reader and the state of the STICKER: **On the reader**, **Reading STICKER…**,
**Waiting for the STICKER to restart (up to 2 min)…**, **Lift the STICKER and place it back.**
([why](#lift-and-replace)), **Not on the reader — place it back to continue** or **Stopped — read the STICKER
again**. It has two buttons:

- **Read again** reads the STICKER on the reader again; the pages show the new values.
- **Choose another device** takes the tab back to **Choose a device**.

When you lift the STICKER off the reader, the tab keeps the data it read and shows it read only. Place the same
STICKER back and the tab reads it again by itself, also after a cancelled command. Another STICKER placed on the
reader opens in its own tab.

<a id="info-page"></a>
### Info

- The first card shows **Name**, **Serial number**, **Firmware**, **Configuration version**, **Claim** (**Open for
  claiming** or **Not open for claiming**), **Battery** and **Last fault**, and the status flags of the STICKER as
  chips (for example **Low battery** or **Time not set**). **Read again** reads it again; **Update firmware over
  J-Link…** opens [Updating STICKER firmware](sticker-firmware.md) in a new tab.
- **Radio** shows the state of the LoRaWAN link and its counters.
- **Sensors** shows the values after **Measure now**. The STICKER reads every sensor and also transmits the values
  over LoRaWAN.

<a id="commands-page"></a>
### Commands

The commands are in three groups:

| Group | Commands |
|---|---|
| **Tools** | **Sync time**, **Sample data**, **LoRaWAN join**, **Buzzer** |
| **Maintenance** | **Save settings**, **Reboot**, **Reset counters**, **Calibration mode** |
| **Reset** | **Device reset**, **LoRaWAN reset**, **Factory reset** |

Each row says what the command does. The commands of **Maintenance** and **Reset** ask first and name the
consequence, for example **The STICKER restarts and loses its LoRaWAN session.** for **LoRaWAN reset**. The result
appears under the command. After a command that restarts the STICKER, the page waits up to about two minutes for it
to answer again (**Waiting for the STICKER to restart (up to 2 min)…**, with **Cancel**). While a command runs,
closing the tab asks first.

<a id="configuration-page"></a>
### Configuration

The page reads the configuration of the STICKER when the tab opens; **Read from device** reads it again. The settings
are in the sections **LoRaWAN**, **Measurement & reporting**, **Sensors**, **History**, **Alarms** and **Keys**.

- A changed setting is highlighted and shows the value on the STICKER (**On the device: 900 s**). An invalid value
  shows what is allowed (for example **Enter a whole number from 60 to 86400.**) and blocks saving.
- **History** chooses the **Recorded values** (up to 24) and estimates how long the STICKER keeps them (**The
  STICKER keeps about … of history.**).
- **Keys** shows the LoRaWAN keys masked; **Show** reveals a key on this page and makes it editable.
- The bar at the bottom shows **No changes** or **Changed settings: N** and **NFC messages to write: N**.
  **Revert to read values** drops the changes. **Save to device** writes only the changed settings; the STICKER
  stores them and restarts. Nothing is sent to the STICKER before **Save to device**.

<a id="alarms"></a>
**Alarms** lists the alarm rules of the STICKER (up to 16), each with a switch that turns it on or off, **Edit** and
**Delete**. **Add alarm** and **Edit** open a guide in the tab with three steps: **Sensor** (a built-in sensor or a
1-Wire slot), **Value** (the measured value to watch) and **Condition** (for example the lower and upper limit and
how long the value must stay outside them). Its last button, **Add alarm** or **Apply changes**, changes the form
only; the alarm is written with **Save to device**. While the guide is open, the other pages of the tab can still be
looked at. **Delete** asks first; the STICKER keeps the alarm until **Save to device**.

<a id="unsaved-changes"></a>
Unsaved changes (also an alarm guide that is open) are not lost silently. **Read from device**, **Revert to read
values**, closing the tab, **Choose another device** and quitting HARDWARIO Monitor ask **Discard** or **Stay**
first. Leaving the **Configuration** page asks only when settings were changed. Switching to another tab or to
Settings keeps the changes and does not ask.

<a id="unknown-sticker"></a>
### A STICKER that is not in the key file

Without its secret key, the tab shows **STICKER N is not in the key file** with **Choose key file…** and what can be
read without a key: **Serial number**, **Firmware**, **Configuration version** and **Claim** (with the claim token
while the claim window is open). Once you choose a key file that contains the STICKER, the tab opens its pages.

<a id="key-file"></a>
## The key file

Everything beyond the serial number and firmware version is encrypted with the device's secret key. Monitor reads
the keys from a CSV file in the format of the HARDWARIO Manager app:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (decimal) is required; `name`, `secret_key`, `vendor_key` (32 hexadecimal digits each; `0x`, spaces, `:`
  and `-` are allowed) and `tags` (separated by `;`) are optional. Other columns are kept.
- In the desktop app choose the file in **Settings › STICKER** (**Key file**, **Browse…**; shown in every mode). The
  section shows **Devices in the key file: N** and the lines it could not use. HARDWARIO Monitor loads the file again
  when it changes on disk; **Load again** does it at once.
- On the command line give the file with `--keys FILE` or the environment variable `HWIO_STICKER_KEYS`.
- When Monitor changes a key (`hwio sticker set-key`, `vendor-reset`), it writes the file **before** it sends the
  command: a backup `FILE.bak`, the new key in `secret_key` and the old one in a `previous_secret_key` column. The
  previous key is removed once the STICKER answers with the new key. If the file cannot be written, the command is
  not sent.

<a id="key-file-security"></a>
**The key file contains secret keys in plain text.** Anyone with the file can configure or reset your devices. Keep
it on an encrypted disk, do not send it by e-mail, and give it only to people who manage the devices. Monitor never
writes the keys anywhere else: not into logs, diagnostic reports, `--json` output or the MCP tools.

<a id="command-line"></a>
## Command line

```sh
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info --keys ~/stickers.csv                  # status, battery, alarms
hwio sticker config get --keys ~/stickers.csv
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save --keys ~/stickers.csv
hwio sticker history --keys ~/stickers.csv
hwio sticker command sample --keys ~/stickers.csv
```

Settings are named `<section>.<name>` as in the STICKER firmware (`hwio sticker config get` lists them). Without
`--save` the changes stay staged until the next restart; `--save` stores them and the STICKER restarts. Monitor waits
for it to answer again (up to about two minutes); keep the STICKER on the reader, or lift it and place it back when
the command line asks for it ([why](#lift-and-replace)).

Commands that restart, reset or change keys ask before they run; add `--yes` in scripts. See
[Command line](cli.md#sticker-over-nfc-hwio-sticker) for every command.

<a id="trouble"></a>
## When something does not work

| Message | What to do |
|---|---|
| The smart-card service (PC/SC) is not available. | Linux: install `pcscd` and `libccid`, re-plug the reader, run `hwio doctor`. |
| No NFC reader is connected. | Connect the reader; on Linux re-plug it after installing `libccid`. |
| No STICKER on the reader. | Place the STICKER flat on the reader, antenna side down; give it a few seconds. |
| The STICKER does not respond. | Check the battery; after inserting it, wait a few seconds. |
| This STICKER runs firmware 1.4 … | [Update the firmware over J-Link](sticker-firmware.md) (**Update over J-Link…** in the app), or use the Manager app on Android. |
| The STICKER firmware does not answer. | The firmware 2.0 hangs: remove the battery, insert it again and place the STICKER back on the reader. |
| The STICKER was not lifted and placed back. | Lift the STICKER when the command line asks for it, place it back and try again. |
| The STICKER was moved away from the reader. | Keep it on the reader. If it lay on the reader the whole time, unplug the reader and plug it in again. |
| The STICKER rejected the command. | The key in the key file is not the device's key. Check that the file is current. |
| The STICKER did not answer. | Try again; if it repeats, check the key. |

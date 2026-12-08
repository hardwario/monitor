# STICKER over NFC

[Documentation](index.md) › STICKER over NFC

> Available from HARDWARIO Monitor 2.1.

HARDWARIO Monitor configures HARDWARIO STICKER through an NFC reader connected to the computer, with the functions
of the HARDWARIO Manager mobile app. It talks to the STICKER firmware 2.0 over its NFC mailbox. The firmware cannot be
updated over NFC (STICKER has no bootloader for it); flash it over J-Link: see
[Updating STICKER firmware](sticker-firmware.md).

- The **desktop app** shows the device info, runs commands and edits the configuration, including the alarms
  ([In the desktop app](#desktop-app)). Its **Tools** page reads the history, handles the 1-Wire slots, the LoRaWAN
  keys and key changes, applies configuration templates and reads or changes many STICKERs one after another
  ([Tools](#tools), [STICKER templates](#templates)).
- **Saved STICKERs** keeps the STICKERs Monitor has read and their secret keys, protected on this computer; CSV files
  in the format of the HARDWARIO Manager app import and export them ([Saved STICKERs](#saved-stickers)).
- The **command line** (`hwio sticker`, `hwio nfc`) does the same from a terminal or a script
  ([Command line](#command-line)).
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

The tab is named after the STICKER (its name in [Saved STICKERs](#saved-stickers), for example **STICKER · Front
door**).
Its pages are **Info**, **Commands**, **Configuration** and **Tools** (<kbd>Ctrl</kbd>+<kbd>1</kbd> to
<kbd>Ctrl</kbd>+<kbd>4</kbd>).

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
  J-Link…** opens [Updating STICKER firmware](sticker-firmware.md) in a new tab; **Show in Saved STICKERs** opens
  its row in [Saved STICKERs](#saved-stickers).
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
- **Export…** saves the configuration read from the STICKER (not the unsaved changes) to a JSON or CSV file in the
  format of the HARDWARIO Manager app. **Import…** loads such a file into the form (the entry of this STICKER, or the
  only entry of the file); it changes the form only, so check the changes and press **Save to device**. A file from
  older firmware is converted, and the page lists what was converted.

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

<a id="tools"></a>
### Tools

The **Tools** page lists the tools of the STICKER tab. **Batch**, **History**, **1-Wire slots**, **LoRaWAN keys** and
**Debug tools** open as pages of their own with **Back**; **Apply template**, **Change secret key** and **Vendor
reset** open a guide in the tab. A batch run or a history download that is running continues when you switch to
another page or tab.

- **Batch** works on many STICKERs placed on the reader one after another, in two modes, **Read** and **Change**. Each
  STICKER is listed once by its serial number (placed again, its row is refreshed), with **Name**, **Firmware** and
  **Result**. **Stop** ends the run; **Clear list** empties the list (it holds at most 1000 STICKERs). While the run
  goes on, STICKERs placed on the reader do not open tabs.
  - **Read** reads every STICKER: press **Start reading**, then place the STICKERs on the reader. Every STICKER read is
    added to [Saved STICKERs](#saved-stickers). A STICKER without a saved key is listed but its configuration cannot be
    read. **Export all…** saves the configurations of the list to a JSON or CSV file (never keys).
  - **Change** changes selected settings on each STICKER. It starts with a blank configuration form: fill in only what
    should change. A filled-in setting is ticked (a switch or a choice is selected by ticking it); untick a setting to
    leave it out. **Fill from template** (with the template chosen next to it) and **Fill from file…** (a JSON or CSV
    configuration file) fill the form; settings that cannot be changed in a batch are listed as left out. The alarm
    table is one setting: **Replace all alarms with the ones below (N)** replaces all alarms of each STICKER with the
    listed ones, which are added and edited with the same guide as on the **Configuration** page. 1-Wire sensor
    addresses and slot types cannot be selected; set them one STICKER at a time with **1-Wire slots**. DevEUI, JoinEUI,
    DevAddr and the four LoRaWAN keys belong to one STICKER, so they are not in the form either: **Fill from template**
    and **Fill from file…** leave them out and name them (**Not taken over, they belong to one STICKER: …**); change
    them one STICKER at a time on the **Configuration** page. The form shows
    **Settings to change on every STICKER: N**; **Start** begins the run; after **Stop**, **Change the selection** goes
    back to the form.

    Then place the STICKERs one after another, lifting each one before the next. Each STICKER is read first and only the
    settings that differ are written; the STICKER saves them and restarts (the tool does not wait for the restart). The
    row and a coloured signal show the result:
    - **Settings changed: N. The STICKER restarts.**
    - **Already has these settings.** (nothing written). Place a STICKER again to check that it has the settings.
    - **Not confirmed — place it again to check.**
    - A failed row says what went wrong and **What to do: …**, for example when no key of the STICKER is saved or the
      key is wrong, it has firmware 1.4 or an unsupported configuration version, or it refuses a value. The run
      continues with the next STICKER; only an error of the reader stops it.

    The counters show **Changed N · Already set N · Failed N** (a STICKER that is not confirmed counts as failed).
    With **Batch sound** on (**Settings › STICKER**, off by default) each result also plays a short sound, one when the
    STICKER is done (changed or already set) and another when it failed, so you need not look at the screen. Every
    result is recorded in [Saved STICKERs](#saved-stickers) (the STICKER's last result and its change log).
    **Export report…** saves a CSV file with the serial number, name, result, names of the changed settings, error id
    and time of each STICKER; it never contains keys or setting values.
- **Apply template** writes a [template](#templates) to the STICKER on the reader in five steps: **Template**
  (choose it), **Read** (the configuration of the STICKER), **Review** (every setting of the template, **On the
  STICKER** and in the **Template**, the changed ones first), **Write** and **Result**. **Write to the STICKER**
  saves the changed settings and the STICKER restarts; when nothing changes, there is nothing to write. When the
  STICKER refuses a setting, the result names it.
- **History** reads the measurement history of the STICKER: **Read history** (later **Read again**) reads it page by
  page with progress; **Cancel** stops and keeps the pages read so far. Reading the whole history can take a few
  minutes; keep the STICKER on the reader. The page shows a **Summary** (records, interval, oldest and newest
  record, whether the clock was synchronised), a chart for each recorded value and a table, newest first (at most
  4000 records). **Export CSV…** saves it.
- **1-Wire slots** shows the four slots of the 1-Wire sensors: **Read slots** reads them, **Scan the bus** lists the
  1-Wire devices connected to the STICKER. **To N** assigns a found device to slot N (it leaves another slot it was
  in), **Clear** empties a slot, **Swap with N** swaps two neighbouring slots. **Save to device** writes the changed
  slots and the STICKER restarts; **Revert** drops the changes. Unsaved slots are not lost silently: **Back**, **Read
  slots**, closing the tab, **Choose another device** and quitting HARDWARIO Monitor ask **Discard** or **Stay**
  first.
- **LoRaWAN keys** reads the LoRaWAN keys of the STICKER on the reader (**Read keys**) and collects several STICKERs
  in a list (at most 100; reading a STICKER again replaces its entry). The keys are masked until you press **Show**.
  **Copy** copies all of them, **Export…** saves them to a JSON, CSV or text file, **Clear list** empties the list.
  The keys give access to the LoRaWAN traffic of the STICKERs: export or copy them only to hand them to your network
  server ([key security](#key-file-security)).
- **Change secret key** gives the STICKER a new secret key; use it when the current key may be known to others.
- **Vendor reset** wipes everything but the serial number and the vendor token, gives the STICKER a new secret key
  and restarts it; use it when the secret key is lost or the STICKER goes to a new owner. It needs the vendor key of
  the STICKER in [Saved STICKERs](#saved-stickers).

  Both guides go **About**, **Confirm**, **Progress** and **Result**. The new key is saved in
  [Saved STICKERs](#saved-stickers) **before** it is sent; if it cannot be saved, nothing is sent to the STICKER. The
  result says which key is valid now: the new one, the old one, or not known yet (Saved STICKERs then keep both keys
  and show **Key change not finished**; **Read device info** checks the STICKER). While the key is being sent, the
  guide cannot be cancelled. After a key change, [export the keys](#backup) again.
- **Debug tools** are listed only in Expert [mode](getting-started.md#modes). **Re-arm claim** opens the claim window
  of the STICKER again and **Write claim code** writes a claim code (32 hexadecimal digits); both ask first and the
  STICKER restarts. **Raw NFC console** (**Open console**) stops the STICKER session and sends raw ISO 15693 frames
  (**Frame to send**, **Send**); lock commands are refused because they make the tag read-only for ever. **Close
  console** reads the STICKER again.

<a id="templates"></a>
### STICKER templates

A template is a part of a STICKER configuration (LoRaWAN basics, intervals, sensors, history, alarms; never keys)
that you apply to other STICKERs. The files are compatible with the HARDWARIO Manager app. The page **STICKER
templates** is in the rail (also without a STICKER) and opens like Settings.

- **Folder** shows where the templates are kept; **Change…** chooses another folder, **Default** goes back to the
  default one (also in **Settings › STICKER**).
- **New template**: enter a **Name** and choose where the values come from: **From the STICKER** (reads the
  configuration of the STICKER of an open tab), **From its configuration form** (the values of that tab's
  **Configuration** page, also those not saved yet), **Empty**, or a **Hex string** shared from the Manager app
  (**Add from hex**). **Import…** adds a template file; a template of the same name is replaced after you confirm.
- Each template has **Edit**, **Rename**, **Export…**, **Copy hex** and **Delete** (asks first; the file is deleted
  from the folder).
- **Edit** opens the template with the sections of the **Configuration** page. A template carries only the values
  set in it: empty a number to leave it out; applying the template changes only these settings. Alarms are added and
  changed with the same guide as on the **Configuration** page. **Save template** stores it, **Revert** drops the
  changes; **Back** with unsaved changes asks **Discard** or **Stay**.
- A template from older firmware is converted; the page lists what was converted.

To write a template to a STICKER, use **Apply template** on the [Tools](#tools) page; for many STICKERs, use
**Batch** in the **Change** mode with **Fill from template**.

<a id="unknown-sticker"></a>
### A STICKER without a saved key

Without its secret key, the tab shows **No key of STICKER N is saved** and what can be read without a key: **Serial
number**, **Firmware**, **Configuration version** and **Claim** (with the claim token while the claim window is open).
**Add its key…** opens [Saved STICKERs](#saved-stickers) with the serial number filled in; you can also import a file
that contains the STICKER. Then **Read again** opens the tab's pages.

<a id="saved-stickers"></a>
<a id="key-file"></a>
## Saved STICKERs

Everything beyond the serial number and firmware version is encrypted with the device's secret key. HARDWARIO Monitor
keeps the STICKERs it has read or you added, with their keys, in its own database on this computer. The page **Saved
STICKERs** is in the rail (also without a STICKER), next to **STICKER templates**.

- The table shows **Name**, **Serial number**, **Tags**, **Firmware**, **Last seen** and **Key**: **Key saved**,
  **No key** or **Key change not finished**. Search by name, serial number or tag; click a column header to sort.
- Every STICKER read in the app, on the command line or by an AI assistant is added, also one without a key, so that
  you can find it and give it its key later.
- **Add…** saves a STICKER: its serial number, a name, tags and the secret key (32 hexadecimal digits), optionally
  the vendor key. Keys are saved encrypted and never shown again; they can only be replaced.
- **Rename**, **Tags** and **Delete…** change the selected STICKERs. Deleting asks first: the keys are deleted too,
  and without its key a STICKER cannot be configured over NFC. Export them first if you may need them.
- **Change log** lists what Monitor read from or wrote to the selected STICKER: the firmware and the settings that
  changed, never keys. **Settings › STICKER › Change log** chooses how long entries are kept (**30 days**, **60
  days**, **90 days** or **Off (no age limit)**; at most 200 entries per STICKER).

**Settings › STICKER** shows how many STICKERs are saved and how many have a key (**Open** opens the page), how the
keys are protected, and the last export with keys.

<a id="key-protection"></a>
### How the keys are protected

The keys in the database are encrypted with one master key. Monitor keeps the master key in the **system keychain**
(Windows Credential Manager, macOS Keychain, the Secret Service of the Linux desktop, for example GNOME Keyring or
KWallet). Where no keychain is available when the database is created, it keeps the master key in a key file in
Monitor's data folder that only your user account can read; Settings and `hwio doctor` then say **less protected**.
**Protect with the system keychain** in **Settings › STICKER** moves it to the keychain once one is available.

The keys can be used only where the master key can be read: in your desktop session on this computer. In an SSH
session or on another user account the keychain may not be reachable; Monitor then says **The saved STICKER keys
cannot be unlocked.** and still reads what needs no key. A new computer, a reinstalled system or a deleted keychain
entry make the saved keys unreadable: only your export is left then ([backup](#backup)).

<a id="import-export"></a>
### Import and export

**Import…** reads a CSV file in the format of the HARDWARIO Manager app, for example its export or a key file you
used before:

```csv
serial,name,secret_key,vendor_key,tags
2162165630,Front door,000102030405060708090a0b0c0d0e0f,,office;floor-1
```

- `serial` (decimal) is required; `name`, `secret_key`, `vendor_key` (32 hexadecimal digits each; `0x`, spaces, `:`
  and `-` are allowed) and `tags` (separated by `;`) are optional. Other columns are ignored.
- Before anything is changed, the import shows what it would do: **New: N · Updated: N · Unchanged: N · Skipped: N**,
  the lines it cannot use and why, and the saved STICKERs for which the file has a different key. For those, choose
  once for the whole import: **Keep the saved keys** (preselected) or **Use the file's keys** (the replaced key is
  kept as the previous key). A name or a key missing in the file never removes a saved one; tags are added.
- **Export…** writes a CSV file `saved-stickers-<date>.csv` that the Manager app can import: **Without keys**
  (default) or **With keys**, **Vendor keys** (off) and **Tags** (on), of all saved STICKERs or the selected ones.

When HARDWARIO Monitor 2.1 starts for the first time and a key file was chosen in an earlier version, it imports that
file once into the empty database and says so. The file itself is not changed; you can delete it once you have an
export with keys in a safe place.

<a id="backup"></a>
### Backup

The database is the only copy of the keys on this computer. Keep a copy: **Export…** with **With keys** and
**Vendor keys** ticked and all saved STICKERs. Settings and `hwio doctor` remind you when keys were added or changed
since the last such export. To restore, import the file on the new computer.

<a id="key-file-security"></a>
**An export with keys contains the secret keys in plain text.** Anyone with the file can configure or reset your
devices. Keep it on an encrypted disk, do not send it by e-mail, and give it only to people who manage the devices.
Monitor never writes the keys anywhere else: not into logs, diagnostic reports, the change log, `--json` output or the
MCP tools.

The same care applies to the files of **LoRaWAN keys** (**Export…**, **Copy**): they contain the LoRaWAN keys in
plain text. Templates and the app's configuration exports leave the keys out. On the command line,
`hwio sticker config get` hides the LoRaWAN keys unless you add `--with-keys`; `--out FILE` writes them into the
configuration export, so that `hwio sticker config set --from FILE` can apply the file again. Keep such a file as safe as
the keys.

<a id="command-line"></a>
## Command line

```sh
hwio sticker db import ~/stickers.csv                    # once: the keys into Saved STICKERs
hwio sticker basic-info                                  # serial and firmware, no key needed
hwio sticker info                                        # status, battery, alarms
hwio sticker config get
hwio sticker config set application.interval_report=900 lorawan.lrw_region=EU868 --save
hwio sticker history
hwio sticker command sample
hwio sticker batch change application.interval_report=900 --report report.csv
hwio sticker db list                                     # the saved STICKERs, never keys
hwio sticker db export backup.csv --with-keys --vendor-keys
```

The command line uses the same [Saved STICKERs](#saved-stickers) as the app. Keys are never given as arguments (the
shell history would keep them): `hwio sticker db add SERIAL --secret-key-file FILE` reads a key from a file or, with
`-`, from the standard input.

Settings are named `<section>.<name>` as in the STICKER firmware (`hwio sticker config get` lists them). Without
`--save` the changes stay staged until the next restart; `--save` stores them and the STICKER restarts. Monitor waits
for it to answer again (up to about two minutes); keep the STICKER on the reader, or lift it and place it back when
the command line or the app asks for it ([why](#lift-and-replace)).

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
| The STICKER was not lifted and placed back. | Lift the STICKER when the app or the command line asks for it, place it back and try again. |
| The STICKER was moved away from the reader. | Keep it on the reader. If it lay on the reader the whole time, unplug the reader and plug it in again. |
| The STICKER rejected the command. | The saved key is not the device's key. Check the key in [Saved STICKERs](#saved-stickers). |
| The STICKER did not answer. | Try again; if it repeats, check the key. |
| There is no key for this STICKER. | Add its key in [Saved STICKERs](#saved-stickers), or import a file that contains it. |
| The database of saved STICKERs cannot be opened. | Run `hwio doctor` (**Saved STICKERs**). Restore from your last [export with keys](#backup). |
| The saved STICKER keys cannot be unlocked. | Start Monitor in your desktop session; or import your exported keys again ([how the keys are protected](#key-protection)). |

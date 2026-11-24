# STICKER over NFC

[Documentation](index.md) › STICKER over NFC

HARDWARIO Monitor configures HARDWARIO STICKER through an NFC reader connected to the computer, with the functions
of the HARDWARIO Manager mobile app: device info, commands, the configuration, history, 1-Wire slots, LoRaWAN keys
and key changes. It talks to the STICKER firmware 2.0 over its NFC mailbox. The firmware cannot be updated over NFC
(STICKER has no bootloader for it); flash it over J-Link.

This version offers STICKER over NFC on the command line (`hwio sticker`, `hwio nfc`) and as read-only MCP tools;
the desktop app follows in a later version.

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
lose the tag until it is unplugged (seen on an ACS ACR1581). On those readers the command line asks instead: when it
prints **Lift the STICKER and place it back.**, lift the STICKER for a moment and put it back on the reader. `hwio nfc
readers` shows the method in the column **FIELD RECOVERY** (`rf-off-on` or `ask-user`).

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
- Give the file with `--keys FILE` or the environment variable `HWIO_STICKER_KEYS`.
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
| This STICKER runs firmware 1.4 … | Update the firmware over J-Link, or use the Manager app on Android. |
| The STICKER firmware does not answer. | The firmware 2.0 hangs: remove the battery, insert it again and place the STICKER back on the reader. |
| The STICKER was not lifted and placed back. | Lift the STICKER when the command line asks for it, place it back and try again. |
| The STICKER was moved away from the reader. | Keep it on the reader. If it lay on the reader the whole time, unplug the reader and plug it in again. |
| The STICKER rejected the command. | The key in the key file is not the device's key. Check that the file is current. |
| The STICKER did not answer. | Try again; if it repeats, check the key. |

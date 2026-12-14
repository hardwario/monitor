# Updating STICKER firmware

[Documentation](index.md) › Updating STICKER firmware

> Available from HARDWARIO Monitor 2.1.

STICKER has no bootloader, so its firmware cannot be updated over NFC or over the radio. HARDWARIO Monitor flashes it
over a SEGGER J-Link connected to the STICKER's SWD connector. Flashing keeps the serial number, the keys and the
configuration of the STICKER.

To configure a STICKER (info, commands, configuration), use an NFC reader instead: see
[STICKER over NFC](sticker-nfc.md).

<a id="not-verified"></a>
> **Not yet verified on a real STICKER.** STICKER flashing in HARDWARIO Monitor has been tested with simulated
> hardware only. Not yet confirmed on a real STICKER: the second connection attempt with the J-Link holding the reset
> line ("connect under reset"), the 60-second window for waking a sleeping STICKER ([below](#sleeping-sticker)), and
> that a flash from HARDWARIO Monitor keeps the serial number and keys (HARDWARIO has confirmed it for flashing with
> J-Link Commander).

<a id="what-you-need"></a>
## What you need

- A SEGGER J-Link and the J-Link Software ([Installing](install.md#segger-j-link-software)).
- A cable to the STICKER's **10-pin SWD connector JP1** (1.27 mm pitch, pin 1 = VDD).
- A **charged battery** in the STICKER: the J-Link takes the STICKER's supply voltage from pin 1, so the STICKER
  must be powered.

Close other programs that use the J-Link (for example J-Link Commander) before you flash: only one program can use
it at a time.

<a id="flash-in-the-app"></a>
## Flashing in the desktop app

1. In a **New device** tab, choose **Connect via** › **J-Link**, pick the probe, choose **STICKER** under
   **Device** and press **Connect**. The tab has the pages **Console** and **Flash**. If **Connect via** has no
   **J-Link**, turn it on in **Settings › General › J-Link** ([J-Link on or off](getting-started.md#jlink)).

   From a STICKER tab of the [NFC reader](sticker-nfc.md#sticker-tab), **Update firmware over J-Link…** on the
   **Info** page (or **Update over J-Link…** when the STICKER runs firmware 1.4) opens a new tab on **Connect via
   J-Link** with **STICKER** preselected and the Connect guide, whose **Cable** step shows the STICKER connection.
2. Open the **Flash** page. Step 1 has one card, **STICKER firmware**:
   - **STICKER 2.0.0 (recommended)** is preselected: the release firmware from
     [hardwario/sticker-firmware](https://github.com/hardwario/sticker-firmware). It is downloaded on first use,
     checked against its SHA-256 and kept in the cache.
   - In the **Expert** [mode](getting-started.md#modes) the list also offers **STICKER debug 2.0.0** (with a
     console over J-Link) and **STICKER provisioning 2.0.0**.
   - **Use your own file…** takes a `.hex` file, or a `.bin` file with its start address (default `0x08000000`).

   The card always says **Flashing keeps the serial number, keys and configuration of the STICKER.**, and the link
   **Updating from firmware 1.4? ↗** leads to the [checklist below](#updating-from-firmware-1-4).
3. Press **Flash**. The progress shows the steps; when the STICKER sleeps, see
   [A sleeping STICKER](#sleeping-sticker).
4. The result says, for example, **STICKER flashed with 2.0.0.** and **Disconnect the J-Link and reinsert the
   battery: with the probe attached the STICKER cannot sleep and drains its battery.**

Flashing erases only the flash pages the new firmware is written to. The last 16 KiB of the flash
(`0x0803C000`–`0x0803FFFF`) hold the serial number, the secret key, the claim token, the LoRaWAN keys and the
configuration; HARDWARIO Monitor never writes them when it flashes. A file with data in that range is refused with
"This file would overwrite the STICKER's identity and settings (0x0803C000-0x0803FFFF). Use a STICKER firmware
image." ([`firmware.out_of_range`](troubleshooting.md#firmware.out_of_range)). There is no **Erase the whole chip
first** option for a STICKER.

A firmware file has no version information, so HARDWARIO Monitor cannot tell an older firmware from a newer one.
Flash only firmware that is meant for your STICKER; going back from 2.0.0 to an older version is not supported.

The release firmware has no console. Only the debug and provisioning firmware have one, on the **Console** page;
there HARDWARIO Monitor hides the secret values (keys and tokens) that the firmware prints.

<a id="sleeping-sticker"></a>
## A sleeping STICKER

A STICKER with the release firmware sleeps most of the time and then does not answer the J-Link. When the first
connection fails, HARDWARIO Monitor tries once more with the J-Link holding the reset line. If the STICKER still does
not answer, the page says:

**The STICKER is asleep. Remove the battery and insert it again — Monitor keeps trying for 60 seconds.**

with **Still trying for N s** and **Cancel**. Remove the battery, insert it again, and the flash starts as soon as
the STICKER answers. When the 60 seconds pass without an answer, the flash fails with
[`target.connect_failed`](troubleshooting.md#target.connect_failed): check the cable and the battery and try again.

The same way helps a STICKER whose firmware hangs (it no longer reacts over NFC or the radio): flash it again. The
serial number, keys and configuration stay.

After flashing, **disconnect the J-Link and reinsert the battery**. While the probe is attached, the STICKER cannot
sleep and drains its battery.

<a id="updating-from-firmware-1-4"></a>
## Updating from firmware 1.4

Firmware 2.0 changes how the STICKER is configured. Before you update a STICKER from firmware 1.4, go through this
list:

- [ ] **Update the HARDWARIO Manager app** on your phone together with the firmware. HARDWARIO Monitor reads and
      configures a STICKER over NFC only with firmware 2.0 or newer.
- [ ] **Kept:** the serial number, the secret key and the LoRaWAN identity and keys (DevEUI, AppKey). The STICKER does
      not need to be provisioned again.
- [ ] **Back to their defaults:** the radio link-check settings and the capabilities of the GP pins. Set them again
      on the [Configuration page](sticker-nfc.md#configuration-page).
- [ ] **Set again:** the alarm rules, the 1-Wire sensor types and the history channels (**Recorded values**).
- [ ] **The stored history is lost:** the history starts empty after the update. Read what you need before you
      update.
- [ ] **Old NFC records:** the NFC memory still holds the records that firmware 1.4 wrote, including the claim token
      in plain text, until they are cleared. Firmware 2.0 does not remove them by itself. On the debug firmware
      the console command `nfc clear` clears them; HARDWARIO Monitor has no separate function for it.
- [ ] **No way back:** going back from 2.0.0 to 1.4 is not supported.

<a id="maintenance"></a>
## Maintenance

**Maintenance — STICKER** at the bottom of the **Flash** page offers, by [mode](getting-started.md#modes):

| Action | Does | Mode | Asks first |
|---|---|---|---|
| **Reset** | Restarts the STICKER | every mode | no |
| **Erase firmware (keeps identity)** | Erases the firmware (`0x08000000`–`0x0803BFFF`); the serial number, keys and configuration stay | Advanced, Expert | no |
| **Erase everything (factory-blank)…** | Erases the whole chip | Expert | yes, typed |

**Erase everything (factory-blank)…** makes the STICKER factory-blank. It erases the **serial number**, the **secret
key**, the **claim token**, the **LoRaWAN keys**, the **configuration** and the **firmware**. Only HARDWARIO can
provision the STICKER again; this cannot be undone. The question asks you to type the word **erase** before
**Erase everything** can be pressed (in another language of the app, the word in that language; the question shows
it).

A STICKER with read-out protection cannot be unlocked by HARDWARIO Monitor yet: unlocking an STM32WL chip has not
been verified on real chips. The app does not offer **Unlock**, and the command line stops with
[`target.unlock_not_available`](troubleshooting.md#target.unlock_not_available). Firmware 2.0.0 does not turn on
read-out protection; if your STICKER is protected anyway, contact HARDWARIO support.

<a id="command-line"></a>
## Command line

The same over the command line, with `hwio sticker app` (the J-Link commands; `hwio sticker` without `app` talks to
the STICKER over NFC):

```sh
hwio sticker app info                           # chip ID, flash size, read-out protection level
hwio sticker app flash                          # STICKER 2.0.0 release (downloaded, SHA-256 checked)
hwio sticker app flash my-firmware.hex
hwio sticker app flash --wait-for-wake 120      # keep trying up to 120 s while the STICKER sleeps
hwio sticker app reset
hwio sticker app erase                          # firmware only, the identity stays
hwio sticker app erase --all                    # factory-blank; asks and says what is lost
hwio sticker app console                        # debug or provisioning firmware only
```

`--wait-for-wake` takes 0 to 300 seconds (default 60). See
[Command line](cli.md#sticker-app) for every option.

<a id="ai-assistants-mcp"></a>
## AI assistants (MCP)

An AI assistant connected through [MCP](mcp.md) can flash a STICKER over J-Link (also the prepared STICKER 2.0.0
release), reset it and erase its firmware with the identity kept, each after your consent as for a CHESTER. It
cannot:

- erase the whole chip or unlock it: these requests are refused before any question is asked;
- read the last 16 KiB of the flash, where the STICKER keeps its serial number, keys and configuration;
- see the secret values on the console of the debug firmware: they are hidden, and commands that set a key, a token
  or the serial number, or that erase the STICKER's settings, are not sent.

See [MCP server](mcp.md#allowing-changes) for the details.

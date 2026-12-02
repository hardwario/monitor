# 0058 — STICKER firmware over J-Link (`sticker` profile target, STM32WL family)

- **Status:** In progress (2026-12-01: phases A and B implemented on branch `strnad/impl-0058-sticker-jlink`, see
  [Implementation notes](#implementation-notes-2026-12-01); A5's download check, Phase 0, C and D open). Approved
  2026-11-24 (Matej Strnad: "approve both as recommended" — all decisions as recommended; D12 and D20 are questions to
  the user and stay open)
- **Amendment 2026-12-01 — Approved (Matej Strnad, 2026-12-01):** MCP limits (D21, D22; ADR-0452, ADR-0453), the
  build order and the gated unlock (D23; ADR-0454); MCP `flash` without a file on STICKER `app` and CHESTER `lrw`
  (point 8, "Keep for both"); see [Amendment 2026-12-01](#amendment-2026-12-01). Passages
  touched by it are marked "2026-12-01".
- **Milestone:** release **2.1**, not 2.0.0 (user decision 2026-12-01: "it will be part of 2.1"); D19 is thereby decided as "a later release". Was: proposed
  2.0.0-rc.6 together with the STICKER NFC plans (decision D19)
- **Author:** Matej Strnad (with Claude), 2026-11-24
- **Related ADRs:** ADR-0015, ADR-0031, ADR-0032, ADR-0038, ADR-0098, ADR-0101, ADR-0160, ADR-0165, ADR-0233,
  ADR-0236 (expert maintenance actions), ADR-0359 (user modes), ADR-0380 (cable illustrations); on branch `strnad/impl-0039-stm32-ccb9fd` (PR #18): ADR-0274 … ADR-0281, ADR-0353; on branch
  `strnad/impl-0041-sticker-nfc-281818` (local, not pushed): ADR-0340, ADR-0345 … ADR-0349. Proposed here:
  ADR-0405 … ADR-0410; *2026-12-01:* ADR-0452, ADR-0453, ADR-0454, ADR-0458; ADR-0416 (STICKER secret rules, plan 0059)
- **Depends on (*2026-12-01*):** plans 0039 and 0040 are on `main`; plan 0041 is merged with `main` on branch
  `strnad/sticker-support-c12656`, where this plan is implemented. Original text:
- **Depends on (2026-11-24):** plan 0039 (STM32 framework) and 0040 (prepared STM32 firmware, redirect rule ADR-0281), both on PR #18,
  not on `main`; plan 0041 (creates the `sticker` profile) and, for the GUI links between the tabs, plan 0042. The
  relative links below resolve only once those branches are merged.

## Context

The user asked (2026-11-24): *"can we also prepare flashing stickers?"*. ADR-0340 decided that STICKER is configured
over NFC and never flashed over NFC (no bootloader; NFC DFU was removed on purpose, sticker-firmware #239) and left "a
STICKER J-Link profile" as a possible separate plan. This is that plan.

STICKER has one MCU, an **STM32WLE5CC** (Cortex-M4 + sub-GHz radio, 256 KiB flash, 64 KiB RAM). The firmware
(`hardwario/sticker-firmware`, public, Apache-2.0, Zephyr) is a flat image linked from the flash base; the only update
path is SWD with a J-Link (`make flash` = `west flash` with `--device=STM32WLE5CC --speed=4000 --reset-after-load`).
Today this needs a Zephyr workspace or J-Link Commander. HARDWARIO's own bench uses J-Link Commander `loadfile`
(sector erase only), because a mass erase wipes the device identity.

Plan 0039 built the STM32 framework for **STM32L0** only (its G7: "another STM32 family later = one family entry +
its parts, by a new plan"). STM32WL is the first second family. As shown under "Design", WL is **not** a data-only
addition: its flash interface and option-byte sequence are those of the STM32L4 line, not of L0.

The most important difference from CHESTER: **the STICKER identity lives in the same flash as the firmware.** The
`storage` partition (Zephyr NVS settings, 16 KiB at `0x0803C000`) holds the serial number, the secret key (AES-128,
NFC channel), the claim token, the LoRaWAN DevEUI / AppKey and the configuration. A firmware flash that erases only
the sectors of the image keeps it; a mass erase (also the one an RDP level 1 → 0 regression does) makes the unit
factory-blank, and only HARDWARIO's provisioning process can write a serial and keys back.

### Facts verified for this plan

| # | Fact | Source |
|---|---|---|
| F1 | MCU is STM32WLE5CC; the board includes `st/wl/stm32wle5Xc.dtsi`; the J-Link runner uses `--device=STM32WLE5CC --speed=4000 --reset-after-load`. | sticker-firmware v2.0.0 (`df27e86`): `boards/sticker/sticker.dts:9`, `boards/sticker/board.cmake:7` |
| F2 | Flash 256 KiB at `0x08000000`. | Zephyr `dts/arm/st/wl/stm32wle5Xc.dtsi:15-16` (chester workspace; same file name in the sticker Zephyr fork, not checked out locally); stm32-metapac 21.0.0 `chips/stm32wle5cc/metadata.rs:11-12` |
| F3 | Flash page (erase unit) 2 KiB, write unit 8 bytes (double word), **erased value `0xFF`** (L0: `0x00`). | stm32-metapac 21.0.0 `chips/stm32wle5cc/metadata.rs:14-16` (third-party, generated from ST data) |
| F4 | RAM: SRAM1 32 KiB at `0x20000000`, SRAM2 32 KiB at `0x20008000`. | stm32-metapac `chips/stm32wle5cc/metadata.rs` (memory regions SRAM1 / SRAM2) |
| F5 | Flash map: `code` 208 KiB at offset `0x0` (read-only), `history` 32 KiB at `0x34000`, `storage` 16 KiB at `0x3C000`. Identical in v1.4.0 and v2.0.0. | `boards/sticker/sticker.dts:237-282`; `git show v1.4.0:boards/sticker/sticker.dts` lines 258-277 |
| F6 | Image budget: release `CONFIG_FLASH_LOAD_SIZE=0x34000` (history ring in flash); debug `0x3C000` (history in RAM, image may use the history pages). The linker fails the build on overflow; an image that leaks into a runtime-written region makes the device hard-fault on the next boot, "recoverable only by mass erase". | `app/prj.conf:78`, `app/debug.conf:120-121`, `boards/sticker/sticker.dts:242-253` |
| F7 | NVS (`storage`) holds identity + config and is shared by debug and release builds; reflashing code does not lose provisioning. A bare J-Link `erase` "wipes NVS (serial/keys/DevAddr/claim_token → factory-blank device)". The bench flashes with J-Link Commander `loadfile` (sector erase only). | `doc/automated-test-playbook.md:141-145, 150-170, 364-366, 1842` |
| F8 | A real debug → release reflash with `loadfile` kept serial, DevEUI / AppKey (successful OTAA join) — 2026-08-11. | `doc/automated-test-playbook.md:495-510` |
| F9 | Production line: flash the **provisioning** image (debug + `provisioning.conf`, RTT shell), write identity, keys and configuration into NVS over the RTT shell, then flash the **release** image **without an erase**. Debug and release must come from the same commit. | `app/provisioning.conf:1-12` |
| F10 | Build flavours: release (`CONFIG_PM=y`, no shell, no RTT), debug (`debug.conf`: RTT console + shell on RTT buffer 0, log on RTT buffer 1, `CONFIG_PM=n`, empty RTT prompt), provisioning (debug + provisioning). | `app/prj.conf:31`, `app/debug.conf:12-16, 36-40, 48-55, 74`, `.github/workflows/build.yml:30, 100-106` |
| F11 | Release / PM builds sleep in Stop2 and are **SWD-unreachable**; the bench retries the flash every 1 s for up to ~3 min and asks the operator to power-cycle so the flash catches the boot window. The bench notes "NRST is not wired". With SWD attached the unit cannot stay in Stop2 / Shutdown. | `doc/automated-test-playbook.md:177-178, 1845-1849` |
| F12 | `west flash` hangs on the post-flash reset on this board (the image lands anyway); J-Link is exclusive (stop RTT tools before flashing). | `doc/automated-test-playbook.md:171-176, 1840-1844` |
| F13 | SWD connector **JP1**: 2 × 5, 1.27 mm SMT header (footprint `BCH-P-SMT-1.27MM-2X5-E07`), Cortex Debug 10-pin pinout: 1 VDD, 2 SWDIO, 3 / 5 GND, 4 SWCLK, 10 RESET (pin 7 keyed); test pads TP12 (SWDIO), TP22 (SWCLK), TP13 (RESET, 100 nF to GND). No Tag-Connect. | `doc/hio-sticker-sch-r2.1.pdf` page 1, block "SWD" (rendered and read 2026-11-24) |
| F14 | No bootloader, no image signature check, no anti-downgrade; SWD is the only update path, by design. | sticker-firmware `README.md:245-268` |
| F15 | Read-out protection: the v2.0.0 release review lists "B-1 RDP" as **separate work** (not done in v2.0.0). The "RDP on in production" lines in the repository are about the P2P Northbridge / Hub, not STICKER. | `doc/plan/509 - v2.0.0 release review fixes.md:129`; `doc/plan/470 - Northbridge-Hub link protocol.md:280` |
| F16 | Release v2.0.0 (2026-10-19, latest, not a pre-release) assets with GitHub-published SHA-256: `hio-sticker-v2.0.0-release.hex` 542 568 B `b8e44421fec9becc1814685b327e862669bfa701490025537e5b06860c3fa3b0`; `-debug.hex` 678 672 B `31cfe6b5321e28abac6f2bbeeccad0f72accc4e05314657d8f3a29d44d365478`; `-provisioning.hex` 652 326 B `124463501eb35a7adda71650bab8491c24947d9b8dbbeac493b08095d042db5b`; `SHA256SUMS` 294 B. URL pattern `https://github.com/hardwario/sticker-firmware/releases/download/v2.0.0/<name>`. Repository public, Apache-2.0. | `gh release view v2.0.0 -R hardwario/sticker-firmware --json assets`, `gh repo view` (2026-11-24, read only; nothing downloaded) |
| F17 | v1.4.0 assets: `hio-sticker-v1.4.0-release.hex` 431 921 B, `-debug.hex` 681 351 B (no provisioning image). Releases v1.0.0 … v2.0.0 exist. | `gh release list` / `gh release view v1.4.0` (2026-11-24) |
| F18 | 1.4 → 2.0 over SWD (no erase) keeps DevEUI / AppKey (NVS keys unchanged); **not kept**: `radio-link-check-*` (back to defaults), GP-pin capabilities (back to `none`), alarm rules / 1-Wire type ids / `history-channels` (re-provision), stored history (restarts empty). The old NDEF records with the plaintext claim token stay in the NFC EEPROM until cleared (`nfc clear` on debug, or an empty NDEF message). The Manager app must be updated with the firmware. **No supported downgrade** from 2.0.0. | `doc/version 2.0.md:237-280` |
| F19 | DBGMCU_IDCODE at `0xE0042000` (DEV_ID bits 11:0, REV_ID bits 31:16). | sticker-firmware `id.jlink:1` (`mem32 0xE0042000 1`); stm32-metapac `chips/stm32wle5cc/pac.rs:338`, `peripherals/dbgmcu_wl.rs:599-617` |
| F20 | **DEV_ID `0x497`** ("STM32WLE/WL5x", max flash 256 KiB), flash registers at `0x58004000`, **F_SIZE at `0x1FFF75E0`**, OTP `0x1FFF7000` (1 KiB). | OpenOCD in zephyr-sdk 1.0.1 hosttools (`usr/bin/openocd`): the `stm32l4x` driver's part table entry parsed from the binary (string "STM32WLE/WL5x" → `{0x497, …, 256, 0, 0x58004000, 0x1FFF75E0, 0x1FFF7000, 0x400}`), 2026-11-24 |
| F21 | OpenOCD drives STM32WL with its **`stm32l4x`** flash driver (flash bank `0x08000000`, OTP `0x1FFF7000`); SWD DP ID `0x6BA02477`. | `…/share/openocd/scripts/target/stm32wlx.cfg:63-66, 81-82` |
| F22 | WL FLASH registers (base `0x58004000`): ACR +0x00, KEYR +0x08, OPTKEYR +0x0C, SR +0x10, CR +0x14, ECCR +0x18, OPTR +0x20, WRP / PCROP +0x24…0x38. CR: PG 0, PER 1, MER 2, STRT 16, **OPTSTRT 17**, **OBL_LAUNCH 27**, **OPTLOCK 30**, **LOCK 31**. SR: OPTVERR 15, **BSY 16**, CFGBSY 18. OPTR: **RDP bits 7:0**, ESE 8, BOR_LEV 9-11, nBOOT0 27 … | stm32-metapac `chips/stm32wle5cc/pac.rs:336`, `peripherals/flash_wl.rs:22-55` (offsets), `:633-773` (CR), `:943-1116` (OPTR), `:1386-1520` (SR) |
| F23 | RDP values `0xAA` level 0, `0xBB` (any other) level 1, `0xCC` level 2; flash keys `0x45670123` / `0xCDEF89AB`, option keys `0x08192A3B` / `0x4C5D6E7F`. | ST `stm32l4xx_hal_flash.h:237-239, 489-498` (in `~/src/chester-d1/Drivers`) — an **L4** header; applying it to WL rests on F21 (same driver) and is confirmed in Phase 0 |
| F24 | 96-bit unique ID at `0x1FFF7590`. | stm32-metapac `chips/stm32wle5cc/pac.rs:293` |
| F25 | J-Link 9.84 knows `STM32WLE5CC` (also C8, CB, J8, JB and `…Ux` / `…Ix` variants) and ships `Script/PCode_DevPro_ST_STM32WL.pex`. | `strings /opt/SEGGER/JLink/libjlinkarm.so.9.84.0`; `/opt/SEGGER/JLink_V984/Script/` |
| F26 | 0041's `sticker.legacy_firmware` error already says "Update the firmware over J-Link, or configure it with the HARDWARIO Manager app on Android." The 0041 `sticker` profile has `.targets = {}` (ADR-0345) and a power hint "Insert a charged battery into STICKER." | branch `strnad/impl-0041-sticker-nfc-281818`: `plan/features/0041-…md:80`, `libs/device/src/profiles/sticker.cpp` |
| F27 | The plan-0039 code is L0-shaped: `jlink::Stm32Protection` has PECR / PEKEYR / OPTR offsets and one `optionBytes` word address; `programRdpLevel0()` writes that word and sets OBL_LAUNCH in PECR; the level-2 guard in `writeStm32()` is keyed on `address == optionBytes`; `stm32Target()` hard-codes `stm32l0Family`, the L0 peripheral / write-denied ranges and `EraseScope::All`. | branch `strnad/impl-0039-stm32-ccb9fd`: `libs/hw/jlink/include/hwio/hw/jlink/programmer.h:75-135`, `libs/hw/jlink/src/programmer.cpp:470-560`, `libs/device/src/profiles/stm32_parts.h` |
| F28 | The firmware programs no option bytes (no RDP / option-byte code in `app/src`). | `grep -rniE 'option.?byte\|FLASH_OPTR\|HAL_FLASH_OB' app/src` → no match (v2.0.0) |
| F29 | The Manager app docs contain no STICKER firmware-update notes (only CHESTER DFU); `mailbox.md` covers the v1.4 → v1.5/2.0 protocol change only. | `~/src/manager/docs/*.md` grep for firmware / update / flash / J-Link (2026-11-24) |

### Not verified — assumptions for Phase 0

| # | Assumption | Why it matters | Phase 0 step |
|---|---|---|---|
| U1 | DEV_ID reads `0x497` and F_SIZE `0x0100` (256) on a real STICKER; IDCODE readable while the CPU runs (as on L0). | wrong-chip check | P0.1 |
| U2 | WL RDP regression: unlock KEYR, unlock OPTKEYR, write OPTR with RDP = `0xAA` (other bits kept), set CR.OPTSTRT, wait SR.BSY = 0, set CR.OBL_LAUNCH → the chip mass-erases user flash and resets. Exact preconditions (CFGBSY, ESE, PCROP_RDP) from RM0461. | unlock path; bricking risk | P0.4 |
| U3 | The production RDP level of shipped STICKERs (F15 suggests level 0). | whether Unlock is ever needed for a STICKER | P0.2 + user |
| U4 | J-Link library on an RDP 1 STM32WL in no-GUI mode: asks through the unsecure dialog hook (answered NO, as on L0) and never mass-erases on its own. | silent identity loss | P0.4 |
| U5 | The JP1 RESET pin reaches NRST, so connect-under-reset can catch a release unit in Stop2 (the bench says "NRST is not wired" — maybe only on the bench adapter). Whether JP1 is populated on production units, and which cable fits (J-Link 10-pin 1.27 mm Cortex adapter / a J-Link with a native 10-pin 1.27 mm connector). | reachability UX, connection guide | P0.3 + user |
| U6 | The J-Link flash loader for `STM32WLE5CC` erases only the 2 KiB pages an image touches (bench practice F7 says yes) and `JLINK_EraseChip` erases the whole 256 KiB. | identity preservation | P0.5 |
| U7 | The release hex has records only in `0x08000000`–`0x08034000`, debug / provisioning only below `0x0803C000`; none touches `storage`. Measured in step A5 (download with the user's OK, SHA-256 against F16). | storage-range check | A5 |
| U8 | Zephyr RTT buffer names on debug builds are "Terminal" (0) and "Logger" (1), as on CHESTER; J-Link finds the control block in the 64 KiB RAM (the address moves between builds, `app/Makefile` RTT_ADDR note). | console on debug firmware (D14) | P0.6 |
| U9 | WL peripheral ranges for target memory access (ADR-0160): APB / AHB peripherals, `0x58000000` block; deny the FLASH interface `0x58004000`–`0x58004400`, FPB, SCS. From RM0461. | M6 memory writes | P0.1 |
| U10 | A range erase "firmware only" (pages `0x08000000`–`0x0803C000`) can be done with the loader (program a `0xFF` image, or a J-Link sector-erase command) in reasonable time. | D11 | P0.5 |

## Goals / Non-goals

**Goals**

- G1 The `sticker` profile (0041) gets one J-Link target **`app`** ("STICKER", STM32WLE5CC): identification,
  flash, verify, reset; prepared firmware; connection guide for JP1 (ADR-0405).
- G2 **STM32WL** becomes the second family of the plan-0039 framework: family data + a second option-byte method
  (L4-style OPTR register + OPTSTRT), the RDP-2 guard for both methods, family-specific memory ranges and erased value,
  generic curated parts for single-core STM32WLE4 / WLE5 (ADR-0406).
- G3 **The identity is never lost by accident**: normal flashing erases only the pages the image touches; any image
  that writes into `storage` is refused; mass erase and unlock are explicit, behind the Expert mode, and say plainly
  that the unit becomes factory-blank (ADR-0407).
- G4 Prepared firmware **STICKER 2.0.0 release** pinned with its SHA-256, downloaded on first use like lora-modem
  (ADR-0408).
- G5 Release firmware in Stop2 is reachable: connect under reset when wired, otherwise a guided "reinsert the battery"
  retry window; after flashing, a hint to disconnect the probe (ADR-0410).
- G6 CLI `hwio sticker app …`, MCP through the existing target tools, same consent (ADR-0409).
- G7 The NFC side links to it: `sticker.legacy_firmware` (FW 1.4) offers **Update over J-Link…**.

**Non-goals**

- No NFC firmware update, no bootloader (ADR-0340 stands).
- No provisioning (writing serial, secret key, claim token, LoRaWAN keys over the RTT shell). The provisioning image
  is not offered in Basic / Advanced mode; a production-line flow is a possible later plan.
- No backup / restore of the `storage` partition to disk (it holds secrets); no NVS parsing over SWD (the serial is
  read over NFC, not over SWD).
- No dual-core STM32WL5x parts (CM0+ on AP 1); no option-byte editor beyond RDP 1 → 0; RDP level 2 is never written.
- No version detection of a hex file (the image has no header) and therefore no automatic downgrade block; the
  downgrade warning is text.

## User experience

### Entry points

- **Connect via J-Link → device list**: "STICKER" appears next to CHESTER and the generic devices (Add device picker,
  ADR-0050). Connecting opens a **J-Link STICKER tab** (keyed by probe, like CHESTER) with **Flash** and
  **Maintenance**, plus **Console** when D14 = yes (decision D2).
- **NFC STICKER tab (0042)**: the Info page gets a link **Update firmware over J-Link…**; the legacy-firmware error
  (`sticker.legacy_firmware`) gets the button **Update over J-Link…**. Both open Connect via J-Link with STICKER
  preselected and the connection guide (D17). The NFC tab stays as it is: a J-Link tab cannot know the serial.

### Connection guide (wizard step / card note)

"Connect the J-Link to the 10-pin SWD connector of the STICKER (1.27 mm, pin 1 = VDD, marked …). Insert a charged
battery: the J-Link needs the STICKER's supply on pin 1." Illustration slot `sticker-swd-cable` (placeholder, Git LFS,
photo from HARDWARIO, D20). Below 1.8 V the firmware stays off (sticker-firmware #496); the existing voltage check
(`minTargetMillivolts`) names the battery.

### Flash page

- Step 1, one card **STICKER firmware**: "STICKER 2.0.0 (recommended)" preselected; in Expert mode also
  "STICKER 2.0.0 debug (console over J-Link)" and "STICKER 2.0.0 provisioning" (D7); **Use your own file…** (`.hex`;
  `.bin` with address `0x08000000`, D-default of ADR-0280).
- The card always shows: "Flashing keeps the serial number, keys and configuration of the STICKER." and a link
  **Updating from firmware 1.4?** to the docs checklist (F18: update the Manager app, clear the old NFC records,
  re-enter link-check / GP-pin / alarm settings, history restarts, no downgrade) (D18).
- No "Erase the whole chip first" option for STICKER (D8).
- Progress: Connecting (with the Stop2 handling below) → Identifying → Programming → Verifying → Resetting.
- Result: "STICKER flashed with 2.0.0. Disconnect the J-Link and reinsert the battery: with the probe attached the
  STICKER cannot sleep and drains its battery." (G5)

### A release STICKER does not answer (Stop2)

Connect fails with the existing `target.connect_failed`. For the `sticker` target the page then shows (D13):

1. If Phase 0 shows that RESET is wired: Monitor retries with **connect under reset** once, silently.
2. Otherwise / then: "The STICKER is asleep. Remove the battery and insert it again — Monitor keeps trying for
   60 seconds." with a countdown and Cancel; the flash starts as soon as the chip answers (bounded retry, 1 s period).

The same text is the **hung-firmware recovery hint**: a STICKER that no longer reacts to NFC or radio is reflashed
the same way, and the identity stays.

### Wrong chip, protected chip

- Wrong chip: `target.wrong_chip` as in 0039 ("The connected chip is STM32L0 cat. 5 (ID 0x447), not STICKER
  (STM32WLE5, ID 0x497).") without the **Use …** switch (a STICKER target has one chip).
- RDP level 1: `target.protected` with the STICKER text "This STICKER is read-out protected. Unlocking erases the whole
  chip, **including its serial number, keys and configuration**; HARDWARIO must provision it again." [Unlock…] only in
  Expert mode (D10); the confirmation is typed ("erase") and never pre-checked (ADR-0038).
- RDP level 2: `target.permanently_protected` (0039).

### Maintenance (sticker target)

- **Reset** (all modes).
- **Erase firmware (keeps identity)** — Advanced and Expert: erases `0x08000000`–`0x0803C000` (code and history), keeps
  `storage` (D11, if P0.5 makes it practical; otherwise not offered).
- **Erase everything (factory-blank)…** and **Unlock (erases everything)…** — Expert only, typed confirmation naming
  what is lost: serial number, secret key, claim token, LoRaWAN keys, configuration (D10).

## CLI

ADR-0409. The `hwio sticker` group already holds the NFC commands of 0041 (`hwio sticker info` = NFC `get_info`), so
the J-Link commands get the target word **`app`**, mirroring `hwio chester app …`:

```
hwio sticker app info [--json]                      # DEV_ID, REV_ID, flash size, RDP level (read only)
hwio sticker app flash [FILE] [--address ADDR] [--wait-for-wake SECONDS]
                                                    # no FILE: prepared STICKER 2.0.0 release
hwio sticker app reset [--halt]
hwio sticker app erase [--all] [--yes]              # default: firmware only (keeps identity);
                                                    # --all: factory-blank, always asks (ADR-0038)
hwio sticker app unlock [--yes]                     # RDP 1 -> 0, factory-blank, asks
hwio sticker app console                            # only with D14 = yes (debug firmware)
```

Common probe options (`--serial`, `--speed`) as `hwio chester app`. `erase` without `--all` uses the target's
`defaultErase` (= `Code`, which for STICKER keeps `storage`), as `hwio chester app erase`; `--all` prints what is lost
even with `--yes`. Under the `app` word `info` does not clash with the NFC `hwio sticker info`. `--wait-for-wake` (default 60, max 300) is the Stop2 retry window; the CLI prints
"The STICKER is asleep: remove the battery and insert it again…" once. The generic `hwio stm32 … --chip
stm32wle5-256k` works too, with the generic texts and no storage protection (it does not know the chip is a STICKER).
Exit codes and `--json` errors as plan 0006.

## Design

### Profile (libs/device, ADR-0405)

- `profiles/sticker.cpp` (from 0041) gets `.targets = {stickerApp}`; `stickerApp` is built with a generalised
  `stm32Target()` from the part `stm32wle5-256k` plus:
  - `connectionGuide = stickerGuide` (JP1 text + illustration slot),
  - `designatedFirmware` = STICKER 2.0.0 release (+ Expert-mode alternatives, D7) — the plan-0040 entry type,
    `cacheTag = "sticker"`,
  - `rttTerminal = "Terminal"`, `rttLogger = "Logger"`, `shellPrompt = ""` only with D14 = yes (U8),
  - `flash = {0x08000000, 0x0803C000}` (writable), **`preserved = {{0x0803C000, 0x08040000}}`** (new field, ADR-0407),
  - `defaultErase = EraseScope::Code` (the scope of `erase` without `--all`; for STICKER it means the writable
    `flash` range, `storage` kept — see "Erase scopes"),
  - `connectUnderReset = Fallback` and `wakeRetry = 60 s` (new fields, ADR-0410).
- `checkFlashWrite()`: a record in a `preserved` range → `firmware.out_of_range` with the STICKER text "This file would
  overwrite the STICKER's identity and settings (0x0803C000–0x0803FFFF). Use a STICKER firmware image." No override.
- A profile-invariants test: every target with `preserved` ranges has `defaultErase = Code`, no `preserved` range
  overlaps `flash`, and its erase-all / unlock operations carry `destroysIdentity` (Expert only in the GUI).
- `DeviceSession` / `ConsoleSession`: unchanged; the J-Link STICKER tab uses `consoleTargetId = "app"` (ADR-0233).
  NFC sessions (`NfcKey`) and J-Link sessions (`ProbeKey`) of the same device are independent; the session registry
  does not try to pair them.

### STM32 framework: STM32WL family (libs/hw/jlink, libs/device, ADR-0406)

- `jlink::Stm32Protection` becomes family data with an **option-byte method**:
  ```cpp
  enum class Stm32OptionMethod : std::uint8_t {
      OptionWord,     // L0: write the word (value | ~value << 16) at optionBytes, PECR.OBL_LAUNCH
      OptrRegister,   // L4 / WL / G0: write FLASH_OPTR, CR.OPTSTRT, wait SR.BSY, CR.OBL_LAUNCH
  };
  struct Stm32Protection {
      std::string_view family;              // "STM32L0", "STM32WL"
      Stm32OptionMethod method;
      std::uint32_t idcodeAddress, flashSizeAddress, flashInterface;
      std::uint32_t keyOffset, optKeyOffset, srOffset, crOffset, optrOffset; // L0: keyOffset = PEKEYR, crOffset = PECR
      std::array<std::uint32_t, 2> keys, optKeys;
      std::uint32_t lockMask, optLockMask, optStartMask, oblLaunchMask, busyMask, errorMask, optionErrorMask;
      std::uint32_t optionBytes;            // L0 only (0 for OptrRegister)
      std::uint8_t erasedValue;             // L0 0x00, WL 0xFF
      std::optional<firmware::AddressRange> dataEepromArea; // L0 only
  };
  ```
  The L0 values are kept bit-for-bit (renaming only; the 0039 tests must pass unchanged).
- `JLinkProgrammer::programRdpLevel0()` dispatches on `method`. The new WL sequence (U2): halt; clear SR errors;
  unlock CR with `keys` if LOCK; unlock options with `optKeys` if OPTLOCK; read OPTR; write OPTR with byte 0 = `0xAA`
  and the other bits kept; set OPTSTRT; wait BSY (bounded, `optionWriteTimeout`); set OBL_LAUNCH; the device layer
  closes / reopens the probe and re-identifies (0039 `runUnlock`).
- **RDP-2 guard for both methods**: `writeStm32()` refuses any write whose target is the option word (L0) **or the
  OPTR register** (WL) with byte 0 = `0xCC`; a unit test covers both and an `OPTR` write through the M6 memory-write
  path is denied by `writeDenied` (the FLASH interface range) anyway.
- `stm32Target()` takes the family's ranges: `peripherals` / `writeDenied` per family (WL: FLASH `0x58004000`–
  `0x58004400` denied, U9), `defaultErase` as a parameter.
- Curated parts (`stm32_parts.h`), family STM32WL, DEV_ID `0x497`, single core only:
  `stm32wle5-64k` (`STM32WLE5C8`), `stm32wle5-128k` (`STM32WLE5CB`), `stm32wle5-256k` (`STM32WLE5CC`, hint "e.g.
  HARDWARIO STICKER — connect it as STICKER to keep its identity"), flash at `0x08000000`, RAM 64 KiB (U-checked for
  the smaller parts in P0.1 from the J-Link device list; if not confirmable, only the 256 KiB entry ships). WLE4 shares
  DEV_ID and banks and is named in the hints. `maxStm32Parts` (32) still holds.
- `.bin` handling and the "Keep data EEPROM" option are hidden for families without `dataEepromArea`.

### Erase scopes (ADR-0407)

`EraseScope` (0039: `Code`, `All`; `defaultErase` is the scope of `erase` without `--all`) gets no new value:

- **Flashing** already erases only the pages the image touches (J-Link flash loader, as on CHESTER; U6). No
  "Erase the whole chip first" option is shown for a target with `preserved` ranges.
- `EraseScope::Code` for an STM32 target with `preserved` ranges (D11): erases `flash` (writable range, `storage`
  excluded) — by programming the family's erased value (`0xFF` on WL, like the nRF `eraseCode` path) over the range
  (bounded: 240 KiB) unless P0.5 finds a direct sector-erase call; verify reads back `0xFF`. For STM32 targets
  without `preserved` ranges `Code` behaves as in 0039.
- `EraseScope::All`: `JLINK_EraseChip`; for a target with `preserved` ranges the operation carries
  `destroysIdentity = true`, which the GUI turns into the Expert-only typed confirmation and the CLI into a
  mandatory confirmation (`--yes` accepted, but the text is printed).

### Prepared firmware (libs/firmware, ADR-0408)

- `DesignatedFirmware{.name = "STICKER", .version = "2.0.0", .url = …/v2.0.0/hio-sticker-v2.0.0-release.hex,
  .sha256 = b8e44421…3fa3b0, .kind = AppHex, .cacheTag = "sticker"}`; Expert-mode alternatives `debug` and
  `provisioning` with their digests (F16). Downloads follow the GitHub redirect rule of ADR-0281.
- The digest in the profile is the GitHub-published one; step A5 downloads each asset once (with the user's OK),
  checks it against the digest and `SHA256SUMS`, and confirms the address range (U7) in a unit test fixture-free way
  (the test checks the profile entry, not the file).
- A newer STICKER release = a one-line profile change in a small plan (as LTE firmware, ADR-0165); no catalog lookup.

### Reachability (libs/device, ADR-0410)

- `connectUnderReset = Fallback`: on a failed connect, one retry with the J-Link reset strategy "connect under reset"
  (`JLINKARM_SetResetType` / `ExecCommand("SetResetType …")`, P0.3); off if P0.3 shows RESET is not wired.
- `wakeRetry`: the operation stays in **Connecting** and retries every 1 s up to the bound (60 s GUI, CLI
  `--wait-for-wake`), emitting `ProgramPhase::WaitingForWake` with the remaining time; cancellable through the
  existing `std::stop_token`. Only for targets that declare it (STICKER).
- After a successful flash of a release image the operation result carries `hint = DisconnectProbe` → the result text
  of G5.

### MCP (ADR-0409)

- No new tools: the existing `flash`, `reset`, `erase` tools (and 0039's `stm32_info`) work on a STICKER session —
  `device = "jlink:<SN>"`, `target = "app"`, profile `sticker` given to `connect` (ADR-0098) — with the same consent
  categories as for CHESTER (ADR-0101). `flash` without a file uses the prepared release image.
- `erase` with its full-chip option and `stm32_unlock` on a target with `preserved` ranges are **refused over MCP**
  with the existing `mcp.tool_not_allowed` ("Erasing a STICKER's identity is only possible in the app or the CLI.");
  the exact argument names follow the tools as merged from 0039. The NFC
  `sticker_*` tools stay read-only (ADR-0347 unchanged).

### Errors (new or extended)

| Code | When | What to do |
|---|---|---|
| `firmware.out_of_range` (STICKER text) | image records in `storage` | Use a STICKER firmware image |
| `target.connect_failed` (STICKER hint) | no answer after the wake window | Reinsert the battery, check the cable and the battery |
| `target.protected` (STICKER text) | RDP 1 | Unlock in Expert mode — factory-blank, HARDWARIO re-provisioning |
| `mcp.tool_not_allowed` (STICKER text) | full erase / unlock of a STICKER over MCP | Use the app or the CLI |

### Bounds

Wake retry 60 s GUI, ≤ 300 s CLI, 1 s period; option-byte wait `optionWriteTimeout` (0039); unlock timeout 60 s;
Firmware-only erase ≤ 240 KiB; curated parts ≤ 32.

## Decisions requiring user confirmation

| # | Question | Options | Recommendation | Decision (by user) | ADR |
|---|---|---|---|---|---|
| D1 | Where does STICKER flashing live? | (a) J-Link target `app` on the existing `sticker` profile; (b) only an STM32WLE5 part in the generic STM32 device; (c) both | (a) + the generic part as a by-product (c): "new device = profile", and only the profile can protect the identity | **as recommended** (2026-11-24) | ADR-0405 |
| D2 | Tab model | (a) separate J-Link STICKER tab (Flash, Maintenance, [Console]); NFC tab links to it; (b) one tab with two transports (NFC + J-Link); (c) Flash page inside the NFC tab | (a): a J-Link session cannot learn the serial, so pairing tabs would guess; links keep it one click | **as recommended** (2026-11-24) | ADR-0405 |
| D3 | How STM32WL enters the framework | (a) family data + an option-byte method enum (OptionWord / OptrRegister), new WL sequence; (b) STICKER-only special code; (c) J-Link's built-in unsecure | (a): reusable for G0 / L4 later; (c) would let J-Link mass-erase on its own | **as recommended** (2026-11-24) | ADR-0406 |
| D4 | Which WL parts in the generic STM32 device | (a) WLE4 / WLE5 single core 64 / 128 / 256 KiB; (b) only 256 KiB; (c) none — WL family data only, used by the STICKER target, no generic WL chip; (d) also dual-core WL5x | (a) if P0.1 confirms the J-Link names, else (b); (c) is the smallest scope and the only option that closes the generic path to a STICKER mass erase; never (d) here | **as recommended** (2026-11-24) | ADR-0406 |
| D5 | The generic `stm32wle5-256k` chip connected to a STICKER (only if D4 ≠ c) | (a) allowed, generic texts, hint "connect it as STICKER to keep its identity"; (b) detect STICKER and block | (a): the app cannot tell a STICKER from any WLE5; choose D4 = (c) if this risk is not acceptable | **as recommended** (2026-11-24) | ADR-0406 |
| D6 | Source of the firmware | (a) pinned 2.0.0 release asset + SHA-256 in the profile; (b) latest GitHub release at run time; (c) user's file only | (a), like lora-modem: reproducible and verified; a new release = small plan | **as recommended** (2026-11-24) | ADR-0408 |
| D7 | Which flavours are offered | (a) release prepared; debug + provisioning in Expert mode; (b) release only; (c) all three for everyone | (a): debug is useful for support (console), provisioning only for HARDWARIO staff | **as recommended** (2026-11-24) | ADR-0408 |
| D8 | Erase scope of a normal flash | (a) only touched pages, no "erase whole chip first" option; (b) keep the 0039 option with a warning | (a): it is how HARDWARIO's bench flashes and it keeps the identity | **as recommended** (2026-11-24) | ADR-0407 |
| D9 | Image that writes into `storage` | (a) refuse, no override; (b) warn and allow | (a): no official image does it (U7); a mistake would make the unit factory-blank | **as recommended** (2026-11-24) | ADR-0407 |
| D10 | Mass erase and unlock on a STICKER | (a) Expert mode only, typed confirmation naming serial / keys / claim token / config, refused over MCP; (b) Advanced mode with confirmation; (c) not offered for STICKER | (a): a full erase is needed only for an RDP 1 unit or a corrupted `storage` (F6's code / history corruption is fixed by a reflash or the firmware-only erase — checked in HIL D5); dangerous for everyone else | **as recommended** (2026-11-24) | ADR-0407 |
| D11 | "Erase firmware (keeps identity)" | (a) offer (range erase, if P0.5 makes it practical); (b) not offered; (c) backup storage to memory, mass erase, restore | (a); (c) only works at RDP 0 where (a) suffices, and it handles secrets | **as recommended** (2026-11-24) | ADR-0407 |
| D12 | Production RDP level of STICKER (question to the user) | level 0 / level 1 / unknown | — (Phase 0 reads it from a production unit; the design handles both) | open: awaiting the user's answer | — |
| D13 | Release firmware asleep in Stop2 | (a) connect under reset if wired, then guided battery reinsertion with a 60 s retry; (b) only the guided retry; (c) only an error text | (a), (b) if P0.3 shows RESET is not wired | **as recommended** (2026-11-24) | ADR-0410 |
| D14 | RTT console on the J-Link STICKER tab | (a) yes, for debug / provisioning firmware, release shows "This firmware has no console"; (b) no console (Flash / Maintenance only) | (a): helps support with debug builds; expected to be profile data only (the empty RTT prompt means commands end by the 300 ms silence rule of ADR-0175), confirmed in P0.6 | **as recommended** (2026-11-24) | ADR-0405 |
| D15 | CLI naming | (a) `hwio sticker app info|flash|erase|unlock|reset|console`; (b) only `hwio stm32 … --chip stm32wle5-256k`; (c) `hwio sticker flash …` | (a): mirrors `hwio chester app`, no clash with the NFC `hwio sticker info`; (c) clashes | **as recommended** (2026-11-24) | ADR-0409 |
| D16 | MCP | (a) existing tools on the STICKER session (target `app`), full erase / unlock refused; (b) also allow full erase with `confirm: true`; (c) no MCP for STICKER | (a): flash and reset are routine, identity loss is not an AI-client action | **as recommended** (2026-11-24) | ADR-0409 |
| D17 | Links from the NFC side | (a) `sticker.legacy_firmware` button + Info-page link "Update firmware over J-Link…"; (b) text only | (a) | **as recommended** (2026-11-24) | ADR-0410 |
| D18 | 1.4 → 2.0 guidance | (a) link "Updating from firmware 1.4?" on the card to a docs checklist (F18) + "no downgrade" sentence; (b) a post-flash checklist step; (c) nothing | (a): Monitor cannot know the previous version over SWD | **as recommended** (2026-11-24) | ADR-0410 |
| D19 | Release | (a) 2.0.0-rc.6 with the STICKER NFC plans (needs 0039 merged in rc.5); (b) a later 2.0.x | (a) if 0039 / 0041 are merged before rc.6 is cut, else (b) | **as recommended** (2026-11-24) | — |
| D21 | *2026-12-01:* full erase / unlock of a generic STM32WL chip over MCP (a STICKER connected as the generic chip) | (a) MCP refuses them for the whole STM32WL family; (b) no generic WL part (D4 c); (c) as approved | (a) | **(a)** (2026-12-01, "Refuse over MCP") | ADR-0452 |
| D22 | *2026-12-01:* MCP on the debug console of the J-Link STICKER tab (`config show` prints the secret key) | (a) redact output and refuse secret-setting / identity-destroying commands (ADR-0416 lists); (b) no MCP console on that tab; (c) no console at all | (a) | **(a)** (2026-12-01, "Redact and refuse") | ADR-0453 |
| D23 | *2026-12-01:* build phases A–C before Phase 0? | (a) yes, the STM32WL unlock switched off until P0.4; (b) yes, everything; (c) wait for Phase 0 | (a) | **(a)** (2026-12-01, "Yes, unlock gated") | ADR-0454 |
| D24 | *2026-12-01:* MCP `read_memory` of the STICKER `storage` area (0x0803C000–0x0803FFFF: secret key, tokens, LoRaWAN keys) | (a) refuse on the STICKER target and on the generic STM32WLE5 chip; (b) STICKER target only; (c) leave readable | (a) | **(a)** (2026-12-01, "Refuse on both") | ADR-0458 |
| D20 | Connection guide and cable (question to the user) | is JP1 populated on production units; which cable (J-Link 10-pin 1.27 mm / adapter); photo for `sticker-swd-cable` | — (needed for the guide text; placeholder until then) | open: awaiting the user's answer | ADR-0405 |

## Implementation steps

### Phase 0 — HIL spike (a STICKER with FW 2.0.0 debug and one with release, a J-Link with a 10-pin 1.27 mm cable; read-only first, nothing committed except notes)

- [ ] P0.1 IDCODE, F_SIZE, FLASH_OPTR, FLASH_SR on a running debug unit and a halted one (U1); J-Link device names
      for the 64 / 128 KiB parts from `ExpDevListXML` (D4); WL peripheral map for ADR-0160 ranges (U9).
- [ ] P0.2 RDP level of a production unit (U3, D12) — user provides the unit.
- [ ] P0.3 Release unit in Stop2: plain connect, connect under reset (is JP1 pin 10 on NRST?), battery reinsertion
      timing (U5, D13).
- [ ] P0.4 On a **spare / sacrificial** unit only, with the user's OK: RDP 0 → 1 (`0xBB`) → 0 with our sequence
      (U2); J-Link library behaviour on RDP 1 (U4). Never `0xCC`.
- [ ] P0.5 Flash-loader erase scope (U6): dump `storage` (RDP 0, kept on the developer machine only, never in the
      repository: it holds secrets), flash the release hex, compare `storage`; range-erase method (U10).
- [ ] P0.6 RTT on debug firmware: buffer names, control block found by the J-Link search, command end with the empty
      prompt (U8).
- [ ] P0.7 Reset after load: does our reset + go after flashing hang or leave a non-booting unit (the bench saw both
      with `west flash` and with rttt's `flash`, F12)? Which reset strategy works.
- [ ] P0.8 SWD speed: board runner 4000 kHz, rttt 1000 kHz, Monitor automatic (ADR-0090) — does automatic work, or
      does the target need a cap.
- [ ] P0.9 On the RDP 1 unit (P0.4 only): does attaching the debugger fault the running firmware until a power cycle
      (L4-style behaviour — verify, do not assume)? If yes, `info` on a locked unit is not harmless and says so.
- [ ] P0.10 Wake window: how long a release unit takes from battery insertion to Stop2 (the bench retries up to
      ~3 min); set the GUI default (60 s proposed) and the CLI maximum from it.

### Phase A — framework and backend

- [x] A1 `Stm32Protection` with `Stm32OptionMethod`; L0 values renamed only; RDP-2 guard for both methods; 0039 tests
      green unchanged.
- [x] A2 WL option-byte sequence in `JLinkProgrammer`; fake J-Link STM32WL model (`"family": "stm32wl"`: IDCODE `0x497`,
      OPTR / OPTSTRT / OBL_LAUNCH, mass erase on regression, `0xFF` erased, Stop2 = no answer until "battery
      reinserted", connect under reset); tests for every path.
- [x] A3 Family-specific ranges and erased value in `stm32Target()`; WL parts in `stm32_parts.h`; invariants test.
- [x] A4 Profile: `preserved` ranges, `EraseScope::Code` over the writable range, `destroysIdentity`, `connectUnderReset`,
      `wakeRetry`; `sticker:app` target; `checkFlashWrite` rule; tests.
- [ ] A5 Prepared firmware entries (download once with the user's OK, SHA-256 vs F16 and `SHA256SUMS`, address range
      U7 recorded in the notes); tests for the entries. *2026-12-01: the entries (F16 digests) and their tests are
      done; the one-time download check is open (it needs the user's OK; nothing was downloaded).*
- [x] A6 `ProgramPhase::WaitingForWake`, result hint `DisconnectProbe`, error texts (EN source).

### Phase B — CLI and MCP

- [x] B1 `hwio sticker app info|flash|reset|erase|unlock[|console]`; end-to-end tests on the fake J-Link (flash
      keeps `storage`, storage-range refusal, wake retry, erase scopes, unlock).
- [x] B2 MCP: target addressing, refusal of full erase / unlock for `preserved` targets; tests; `plan/0004-mcp.md`.

### Phase C — GUI

- [x] C1 Device picker entry STICKER (J-Link); tab with Flash / Maintenance [/ Console].
- [x] C2 Flash card, Stop2 waiting state with countdown, result hint, 1.4 link (docs page section).
- [x] C3 Maintenance actions by user mode; typed confirmations.
- [x] C4 NFC tab links (needs 0042): legacy-firmware button, Info-page link, preselection in Connect via J-Link.
- [ ] C5 Qt Quick tests; translations (cs, de, pl, sk; 0 unfinished); docs page "Updating STICKER firmware" in five
      languages, with the 1.4 → 2.0 checklist. *2026-12-01: the Qt Quick and ViewModel tests and the docs page
      (`docs/<lang>/sticker-firmware.md`, five languages) are done; the UI translations (cs / de / pl / sk catalogs)
      are open (see "Phase C" and "Docs" in the implementation notes). 2026-12-02: the UI translations are done
      (0 unfinished in cs / de / pl / sk); the docs name the translated confirmation word. All parts of C5 are done; the box is left for the user to tick.*

### Phase D — HIL

- [ ] D1 Flash release over debug and debug over release on a provisioned unit; the serial / keys survive (read over
      NFC with 0041 before and after; OTAA join after).
- [ ] D2 Release unit asleep: GUI and CLI wake flow.
- [ ] D3 Storage-range refusal with a crafted file (fake only; no write).
- [ ] D4 Unlock on the sacrificial unit only (if P0.4 was done) — the unit then needs HARDWARIO re-provisioning.
- [ ] D5 A unit whose image leaked into the history pages (debug image over release history) boots again after a
      reflash / firmware-only erase without a full erase (checks D10's rationale).

## Tests and verification

- Unit: family data for L0 unchanged; WL sequence and both RDP-2 guards; `checkFlashWrite` with `preserved`; erase
  scopes; profile invariants (no `preserved` target with `defaultErase = All`); wake retry bounds and cancellation.
- CLI end-to-end and MCP tests on the fake J-Link STM32WL model; Qt Quick tests for the card, the waiting state and
  the Expert-only actions.
- ASan + UBSan, TSan, clang-tidy, clang-format, qmllint, translations (CI).
- HIL Phase D on Linux; one flash each from Windows and macOS (manual).

## Risks and open points

- Option-byte facts come from an L4 HAL header and a parsed OpenOCD table (F20–F23), not from RM0461; a wrong unlock
  sequence can brick a chip. P0.4 is done on a sacrificial unit, and RDP 2 is guarded in code for both methods.
- Every mass erase makes a STICKER factory-blank, and Monitor cannot re-provision it. The design keeps those actions
  behind Expert mode and typed confirmations; the support process for a blank unit is HARDWARIO's.
- Reachability of release units depends on U5; without connect under reset the UX relies on battery reinsertion.
- The order of merges matters: 0039 (PR #18) → 0041 (branch not pushed yet) → 0058; the NFC links (C4) need 0042. If
  0058 were implemented before 0041, it would have to create the `sticker` profile itself (targets only) and 0041 add
  `nfc` — not recommended.
- No version in the hex: a user's own older file is flashed without a downgrade block (text warning only, F18).
- Post-flash reset on this board hung with `west flash` and rttt's `flash` once left a non-booting image (F12); rttt
  is Monitor's behavioural reference for RTT, so P0.7 must settle the reset strategy before Phase C.
- 0041 numbers its ADRs ADR-0340 … 0351; this plan's ADR-0405 amends ADR-0345 ("the STICKER profile has no targets").

## Amendment 2026-12-01

- **Status:** Approved (2026-12-01, Matej Strnad: D21 "Refuse over MCP", D22 "Redact and refuse", D23 "Yes, unlock
  gated"). ADR-0452, ADR-0453, ADR-0454 (Accepted).
- **Why:** two parts of the approved plan met the user's STICKER rules (identity-destroying operations are never
  offered over MCP or remote support; secrets are never returned over MCP), and no hardware session for Phase 0 is
  planned yet.

### Changes to the design

1. **MCP, full erase and unlock (D21, ADR-0452).** `TargetProfile::refuseFullEraseOverMcp`: set for `sticker:app` and
   for every generic STM32WL part. MCP refuses `stm32_erase` with `erase_all`, `erase` with scope `all`,
   `stm32_unlock`, and a flash with "erase the whole chip first" on such a target with `mcp.tool_not_allowed`, before
   any consent prompt. This replaces "refused on a target with `preserved` ranges" in "MCP" above (the STICKER target
   is still covered). GUI and CLI are unchanged.
2. **MCP, console secrets (D22, ADR-0453).** The `sticker` `app` target carries the ADR-0416 data
   (`sensitiveCommandPrefixes`, `sensitiveOutputPrefixes`, `refuseRemoteSensitive`, `remoteRefusedSetters`,
   `remoteRefusedCommands`; lists in plan 0059 "STICKER secrets"). For a local device whose console target has
   `refuseRemoteSensitive`, every MCP tool and resource that returns console lines, command results or command history
   returns them through `ConsoleRedaction`, and a command that `refusedFromRemote` matches is not sent
   (`mcp.tool_not_allowed`, an audit line in the console). The console file and the command history of that tab are
   redacted by the existing mechanisms as soon as the profile data exists. Sharing the tab stays gated (plan 0059 A0).
3. **Order and the gated unlock (D23, ADR-0454).** Phases A–C are built on the fake J-Link before Phase 0.
   `Stm32Protection::unlockVerified` (L0 `true`, WL `false`); the device layer refuses the unlock on an unverified
   family with `target.unlock_not_available`; the GUI hides **Unlock** there; `target.protected` on such a chip
   explains that the unlock is not available yet. The WL option-byte sequence is implemented and tested at the
   programmer level and, with a test-only profile, at the device level.
4. **Unverified until Phase 0** (built from the plan's assumption or its stated fallback; each is data or one small
   switch to correct after the spike): only the generic part `stm32wle5-256k` ships (D4 fallback, P0.1); connect under
   reset is `Fallback` (P0.3); RTT buffer names `Terminal` / `Logger` and the empty prompt (P0.6); reset after
   flashing as for STM32L0 (P0.7); automatic SWD speed (P0.8); wake window 60 s (P0.10); "Erase firmware" programs
   `0xFF` over the writable range (P0.5); DEV_ID `0x497` / F_SIZE (P0.1).
5. **Prepared firmware (A5):** the profile entries carry the GitHub-published SHA-256 values of F16. The one-time
   download check (digest against the file and `SHA256SUMS`, address ranges U7) needs the user's OK and is listed with
   the hardware steps until then.
6. **Milestone:** release 2.1 (user decision 2026-12-01); the work stays on its own branch, away from the 2.0.0
   release candidates, until the user says how 2.1 work is integrated. No release ships this plan before Phase 0 and
   Phase D are done (ADR-0454).
7. **MCP never reads a STICKER's `storage` (D24, ADR-0458).** `TargetProfile::mcpUnreadable`: the `preserved` range
   on `sticker:app` and the same last 16 KiB (0x0803C000–0x08040000) on the generic `stm32wle5-256k`, both also
   through the flash's boot alias at 0x00000000 (0x0003C000–0x00040000). Every MCP tool or resource that returns or
   saves target memory (`read_memory` inline and `to_file`, `read_pib`, `read_uicr`) refuses a request that overlaps
   such a range with `mcp.tool_not_allowed`, before any consent prompt and without reading. GUI and CLI unchanged.
8. **MCP `flash` without a file uses the prepared firmware wherever one exists (decided by Matej Strnad
   2026-12-01, "Keep for both").** `flash` with none of `path`, `catalog_id`, `prepared_id` flashes the target's
   prepared Intel HEX firmware - the STICKER `app` target (STICKER 2.0.0 release) **and** CHESTER `lrw`
   (lora-modem for CHESTER) - through the designated download and its cache, with the same flash consent. A target
   without a prepared Intel HEX (CHESTER `app`; CHESTER `lte`, whose prepared firmware is an LTE bundle for
   `flash_lte`) answers `usage.invalid_argument`. This confirms the behaviour built under "Follow-up (2026-12-01)";
   tests `StickerTools.FlashWithoutASourceUsesThePreparedFirmware`,
   `Stm32Tools.ChesterLrwFlashWithoutASourceUsesThePreparedLoraModem` (also `lte` refused),
   `JLinkTools.FlashArgumentRules` (CHESTER `app` refused); `docs/en/mcp.md` and `plan/0004-mcp.md` name both.

### Additional implementation steps (2026-12-01)

- [x] A7 `Stm32Protection::unlockVerified`, `target.unlock_not_available` (texts en + cs/de/pl/sk), device-layer
      refusal; tests (WL refused, L0 unchanged, test profile with the flag set runs the WL path). *2026-12-01: the
      English texts only; cs / de / pl / sk (catalogs and troubleshooting pages) are open, see the notes.*
- [x] A8 ADR-0416 profile data on `sticker:app`; profile tests (console file and history redaction of
      `config secret-key <hex>` and of the command forms; `refusedFromRemote` for every listed command).
- [x] B3 MCP: `refuseFullEraseOverMcp` refusals (STICKER target and generic STM32WL part; STM32L0 unchanged);
      console redaction and command refusal on a `refuseRemoteSensitive` local target; tests with the fake J-Link
      STICKER debug scenario (`config show` output never contains the key bytes in any MCP reply); `docs/en/mcp.md`
      and `plan/0004-mcp.md`.
- [x] B4 MCP: memory reads overlapping `mcpUnreadable` refused; tests.
- [x] C6 GUI: no **Unlock** action for a target of an unverified family; `target.protected` text for it.

### Tests added (2026-12-01)

- Profile invariants: every STM32WL target and every target with `preserved` ranges has `refuseFullEraseOverMcp`.
- MCP: each refused tool call on the STICKER target and on the generic STM32WL chip answers `mcp.tool_not_allowed`
  and reaches neither the consent prompt nor the device (fake J-Link call log); the same calls on an STM32L0 chip work
  as before.
- MCP console: a scripted `config show` on the fake debug STICKER — no reply of any console tool or resource contains
  a secret value; `config secret-key 0011…` and `settings erase` from an AI client are not sent.

## Implementation notes (2026-12-01)

Phases A and B (without A5's download check) on branch `strnad/impl-0058-sticker-jlink`, built and tested on the fake
J-Link only (no hardware was used). Phase 0, C and D are not started.

### What was built

- **A1** `jlink::Stm32Protection` gained `Stm32OptionMethod` (`OptionWord`, `OptrRegister`), `optStartMask`,
  `erasedValue` and `unlockVerified`. The L0 field names (`pecrOffset`, `peKeyOffset`, `peKeys`, `peLockMask`, …) were
  **kept** and documented as "PECR (OptrRegister: CR)" etc., so that the plan-0039 data and its tests stay unchanged
  bit for bit (renaming them would have changed the 0039 test sources). `dataEepromArea` stayed an `AddressRange`
  (empty for STM32WL) instead of `std::optional`, for the same reason and because the GUI reads it. The RDP-2 guard
  is `stm32WritesRdpLevel2()`: every programmer write refuses 0xCC in bits 7:0 of the option word (OptionWord) and of
  FLASH_OPTR (any method); unit-tested for both. `identify()` of an OptrRegister family reads no option word.
- **A2** `JLinkProgrammer::programRdpLevel0()` runs the WL sequence (clear SR errors, KEYR, OPTKEYR, FLASH_OPTR with
  RDP 0xAA and the other bits kept, CR.OPTSTRT, wait BSY, CR.OBL_LAUNCH with OPTSTRT cleared). Mock-register tests in
  `libs/hw/jlink/tests/stm32wl_programmer_test.cpp`. The fake J-Link has an STM32WL model (`"family": "stm32wl"`:
  IDCODE 0x497 at 0xE0042000, F_SIZE, the L4-style FLASH interface, mass erase to 0xFF on a regression, 0xFF erased
  flash, `"asleepUntilMs"` for Stop2 and `"resetWired"` for connect under reset via `ExecCommand("SetResetType = 2")`).
- **A3** `stm32_parts.h`: the STM32WL family data, `Stm32FamilyData` per part (protection, memory-write ranges,
  `refuseFullEraseOverMcp`), the part `stm32wle5-256k` (`STM32WLE5CC`, DEV_ID 0x497, 256 KiB, RAM 64 KiB),
  `stm32Target()` with the family's ranges and a `defaultErase` parameter. The `stm32` profile has 10 targets now
  (plan-0039 tests that counted 9 parts were adjusted: `stm32 chips` list size, the L0 part table counts L0 parts).
- **A4** `TargetProfile` gained `preserved`, `connectUnderReset` (`ConnectUnderReset::Off | Fallback`), `wakeRetry`,
  `refuseFullEraseOverMcp` and `expertFirmware`; helpers `erasesWholeChip()`, `destroysIdentity()`,
  `checkUnlockAvailable()`. `sticker:app` is built from `stm32Target()` (flash 0x08000000–0x0803C000, preserved
  0x0803C000–0x08040000, `defaultErase = Code`, RTT `Terminal` / `Logger`, empty prompt, guide slot
  `sticker-swd-cable`). `checkFlashWrite()` refuses any record in a preserved range first ("This file would
  overwrite the STICKER's identity and settings (0x0803C000-0x0803FFFF). Use a STICKER firmware image.").
  `EraseScope::Code` on an STM32 target with preserved ranges programs 0xFF over `flash` (`eraseCode()`) and reads it
  back (≤ 240 KiB); without preserved ranges it is the 0039 mass erase. A flash with `eraseAll` on a target with
  preserved ranges is refused (usage.invalid_argument). The wake window lives in the session worker
  (`wakeTarget()`): after a failed connect one connect under reset (Fallback), then `WaitingForWake` with
  elapsed / total seconds and one connect attempt a second (no-power readings during the window count as "asleep");
  `SessionOptions::wakeWindow` overrides the target's 60 s (bounded by `maxWakeWindow` = 300 s). Flash / erase /
  reset / unlock / memory operations and `identifyTarget` use it. Tests: `libs/device/tests/sticker_profile_test.cpp`,
  `sticker_jlink_test.cpp` (real sessions on the fake: flash keeps `storage`, the storage refusal, both erase scopes,
  the wake window and its end, connect under reset, the gated unlock, and the WL unlock path with a test-only profile
  whose family has `unlockVerified = true`).
- **A5 (partly)** `designatedFirmware` = STICKER 2.0.0 release, `expertFirmware` = debug and provisioning, all with the
  F16 SHA-256 values, `cacheTag = "sticker"`, `AppHex`; tested as data. Nothing was downloaded.
- **A6** `ProgramPhase::WaitingForWake` (`"waitingForWake"`; GUI step title "Waiting for the device to wake"),
  `plannedPhasesWithWake()`, `OperationResult::hint` with `OperationHint::DisconnectProbe` (set after a successful
  flash of a target with a wake window; `operationHintText()`), the STICKER `target.protected` and
  `target.connect_failed` (wake window ended) texts, all English source texts (`QT_TRANSLATE_NOOP`).
- **A7** `Stm32Protection::unlockVerified` (L0 true, WL false), the new error `target.unlock_not_available` (default
  texts of ADR-0454, English anchor in `docs/en/troubleshooting.md`), refused in `runUnlock()` before the chip is
  touched, in `hwio sticker app unlock` / `hwio stm32 unlock` before the question; `target.protected` of an unverified
  family offers no unlock.
- **A8** ADR-0416 lists on `sticker:app`: `sensitiveCommandPrefixes` (the 7 secret `config` keys and
  `settings vendor-reset`), `sensitiveOutputPrefixes` (the 7 keys), `refuseRemoteSensitive`, `remoteRefusedSetters`
  (`config serial-number`, `config nonce-counter`), `remoteRefusedCommands` (`settings erase / vendor-reset /
  factory-reset`, `nfc write / clear / regw`). Tests of `refusedFromRemote()` for every listed command and of the
  console-file / history redaction (`ConsoleRedaction`, `matchSensitiveCommand`).
- **B1** `hwio sticker app info|flash|reset|erase|unlock|console` (`app/cli/src/sticker_app_commands.cpp`); `flash`
  without FILE downloads the prepared release (`chesterCatalog()` designated download, as `chester lrw`),
  `--wait-for-wake` 0–300 (default 60), `--json` `"hint": "disconnectProbe"`; `erase` = firmware only, `erase --all`
  prints what is lost also with `--yes`; the console is the `chester app console` code made reusable
  (`registerConsoleCommand()` / `ConsoleTarget`). End-to-end tests `app/cli/tests/sticker_app_e2e_test.cpp`.
- **B2 / B3** MCP: no new tools. `fullEraseRefused()` refuses on `refuseFullEraseOverMcp` targets, before any consent
  and without reaching the device: `stm32_erase` (the whole tool: it is always a full erase - the ADR names
  `erase_all`, which this tool does not have), `erase` whenever `erasesWholeChip()` (so also scope `code` on the
  generic STM32WL chip, which is a mass erase there), `stm32_unlock`, `stm32_flash` with `erase_all`. Console:
  `visibleLine()` / `visibleCommand()` apply `ConsoleRedaction` for a local console whose target has
  `refuseRemoteSensitive` (read_terminal, read_log, wait_for_state, send_command output and echoed command, the
  resources); `checkLocalCommand()` refuses `send_command` / `wait_for_state` commands that `refusedFromRemote()`
  matches (`mcp.tool_not_allowed`, an audit marker, no consent). Tests `libs/mcp_tools/tests/sticker_jlink_tools_test.cpp`
  (every JSON-RPC message of the console calls and the resources is searched for the key bytes). `docs/en/mcp.md`,
  `docs/en/cli.md`, `plan/0004-mcp.md` updated.

### Deviations and mechanical choices

- Field names of `Stm32Protection` kept (see A1); `dataEepromArea` not made optional.
- `hint = DisconnectProbe` is set after every successful flash of a target with a wake window (the STICKER), not
  only for "a release image": the image has no version (Non-goals) and the hint is true for every image.
- The connect-under-reset call is `JLinkProbe::selectConnectUnderReset()` = `ExecCommand("SetResetType = 2")`
  (and `"SetResetType = 0"` when the retry failed), one function marked unverified (P0.3).
- `minTargetMillivolts` of `sticker:app` stays 1000 mV (stm32Target's value); the plan names no other.
- The GUI only got what the build and its tests need now that STICKER has a J-Link target: the phase title, the
  illustration slot `sticker-swd-cable` (a placeholder SVG in Git LFS, the `stm32-swd-cable` frame, D20 open). The
  STICKER now appears where the GUI lists profiles with J-Link targets; Phase C has not been designed into it.
- MCP texts are plain English (ADR-0103), as the other MCP errors.
- `target.unlock_not_available` maps to `target.recover_failed` for rc.4 peers (libs/remote baseline, as
  `target.unlock_failed`).
- Pre-existing tests changed because the `sticker` profile has a target now and the `stm32` profile a tenth chip:
  `Profiles.VendorInvariants` (STM32 targets with preserved ranges: `defaultErase = Code`, RTT allowed, flash +
  preserved = part size), `Profiles.EveryProfileIsConsistent` (an NFC profile may have targets),
  `Profiles.StickerIsAnNfcProfileWithoutTargets` (renamed `…WithOneJLinkTarget`), `Stm32Profile.Stm32L0PartTable`
  (counts the L0 parts), `Stm32Cli.ChipsListsTheCuratedParts` (10 chips), `ProbePickerTest.OneProfileAndTheConsoleTarget`
  (3 profiles) and `ProbePickerTest.Stm32DeviceHasAChipChoice` (10 chips).
- The echo of `settings vendor-reset <key>` on the empty-prompt shell is redacted by the existing echo rule; no
  output prefix was added for it (tested).

### Open questions

- ~~The `storage` range is readable over MCP~~ - decided 2026-12-01 (D24, ADR-0458) and built: MCP refuses
  reads that overlap `mcpUnreadable` (B4). The CLI and GUI memory reads still read it (as decided).
- **GUI before Phase C.** STICKER now has a J-Link target, so the device picker lists it and its Flash page shows what
  the STM32 page shows: "Erase the whole chip first" (the backend refuses it for a preserved target), **Erase chip…**
  in Maintenance with the STM32 confirmation (it works: it makes the STICKER factory-blank, not yet Expert-only /
  typed as D10 wants) and **Unlock (erase)…** (the backend refuses it with target.unlock_not_available). Phase C (C1,
  C3, C6) changes this.
- ~~MCP `flash` without a file~~ - built 2026-12-01 as the MCP section says: `flash` with none of `path`,
  `catalog_id`, `prepared_id` flashes the target's prepared firmware (`designatedFirmwareOf()`, an Intel HEX) through
  `FirmwareCatalog::downloadDesignated()` and its cache, the path `hwio sticker app flash` without FILE uses; the
  result names it as `prepared` ("STICKER 2.0.0") and carries the `hint`. A target without a prepared Intel HEX
  answers usage.invalid_argument; two sources stay invalid. On a customer's device a source is still required. Note:
  CHESTER `lrw` (prepared lora-modem) gets the same behaviour through this rule - kept for both by the user
  (2026-12-01, amendment point 8).
- **Translations and other-language docs**: `target.unlock_not_available` makes `I18n.ErrorTextsDifferFromEnglishInCzech`,
  `I18n.EveryLanguageTranslatesErrorTexts` and `DocsAnchors.EveryErrorIdHasAnAnchorInEveryLanguage` fail until the
  cs / de / pl / sk catalogs (`update_translations`) and the four other `troubleshooting.md` files get the entry; both
  were out of scope of this step. All new user-visible strings are marked; the `.ts` catalogs are stale.
- `send_command` refusals name STICKER in their text (ADR-0453 wording); only the STICKER has `refuseRemoteSensitive`.

### Unverified until Phase 0 (as implemented)

| Item | Implemented as | Phase 0 |
|---|---|---|
| Generic STM32WL parts | only `stm32wle5-256k` (D4 fallback) | P0.1 |
| Identification | DEV_ID 0x497 at 0xE0042000, F_SIZE 0x1FFF75E0, OPTR RDP byte at 0x58004020 | P0.1 |
| WL memory-write ranges | peripherals 0x40000000–0x40030000, 0x48000000–0x48002000, 0x58000000–0x58010000, PPB; denied FLASH 0x58004000–0x58004400, FPB, SCS | P0.1 (U9) |
| Unlock | sequence implemented and tested on the mock / fake; switched off (`unlockVerified = false`, `target.unlock_not_available`) | P0.4 |
| Connect under reset | `Fallback`, `SetResetType = 2` | P0.3 |
| RTT | buffers `Terminal` / `Logger`, empty prompt | P0.6 |
| Reset after flashing | as for STM32L0 (reset, go) | P0.7 |
| SWD speed | automatic | P0.8 |
| Wake window | 60 s (CLI 0–300 s) | P0.10 |
| Erase firmware | 0xFF programmed over 0x08000000–0x0803C000, read back | P0.5 |
| Prepared firmware | F16 digests; download check (A5) not done | A5 |

### Follow-up (2026-12-01): D24 and MCP `flash` without a file

- **B4 / ADR-0458:** `mcpUnreadable` on `sticker:app` and `stm32wle5-256k` (also the boot alias 0x0003C000–0x00040000,
  which reads the same 16 KiB - stated in the ADR), `mcpUnreadableOverlap()`, the MCP check in `read_memory` (inline
  and `to_file`, before the dump file is created) and `read_pib` / `read_uicr`. The fake J-Link got a `"readLog"`
  file of its memory reads; the MCP test proves that a refused read reads nothing. Other paths checked: the flash
  verify detail names one byte of the image's own range (an image never writes `storage`), the firmware-only erase
  verifies the writable range only, resources carry no memory, remote devices have no `read_memory`.
- **MCP `flash` without a file:** see the open questions above (built). For a target with preserved ranges the
  `flash` tool also checks the image against them before the consent prompt (the worker checks again).

### Phase C (2026-12-01, GUI; built and tested on the fake J-Link only)

C1-C4 and C6 and the tests of C5; the C5 translations (cs / de / pl / sk) and the docs page "Updating STICKER
firmware" are open. Every new user-visible string is marked translatable in English only (`update_translations` was
not run; `check_translations` reports stale catalogs until then).

**What was built**

- **C1** The device picker already lists STICKER (a profile with a J-Link target). The J-Link STICKER tab is an
  ordinary J-Link tab (`sticker`, console target `app`) with the pages Console and Flash; Maintenance is the Flash
  page's maintenance section (the existing layout). `FlashViewModel::kindAllowed`: a tab whose console target is an
  STM32 has only the STM32 card (it showed the CHESTER Application and LTE cards before).
- **C2** The card "STICKER firmware" (`kinds()`): `FirmwareSourceViewModel` gives the STM32 kind the two sources of
  the LTE / LoRaWAN cards when its target has prepared firmware - "STICKER 2.0.0 (recommended)" preselected, in
  Expert mode also the `expertFirmware` images (`designatedChoices`, `designatedChoice`; each choice its own entry
  of the designated map, key `app#1` / `app#2`; an alternative is reset to the recommended one outside Expert mode)
  and "Use your own file…". The card always shows "Flashing keeps the serial number, keys and configuration of the
  STICKER." and the link "Updating from firmware 1.4? ↗" (`updateGuideText` / `updateGuideUrl`). No "Erase the whole
  chip first" (`eraseChipAvailable` false for a target with preserved ranges; `setEraseChip(true)` refused; the
  flash request never sets `eraseAll` there) and no "Keep data EEPROM" (STM32WL has no data EEPROM). The download
  of a profile without a catalog page goes through `FirmwareServices::designatedCatalog()` (a catalog without base
  URL; the designated download needs only the cache). Wake window: `waitingForWake`, `wakeText` ("The STICKER is
  asleep. Remove the battery and insert it again — Monitor keeps trying for 60 seconds."), `wakeCountdownText`
  ("Still trying for 42 s"), Cancel also for a reset; the planned phases come from `plannedPhasesWithWake()`.
  Result: "STICKER flashed with 2.0.0." for prepared firmware (own file: "Firmware flashed and verified in N s.")
  and `resultHintText` = `operationHintText(DisconnectProbe)` on its own line.
- **C3** Maintenance on a target with preserved ranges: [Reset] in every mode (no [Reset and halt]: the plan lists
  Reset only), [Erase firmware (keeps identity)] in Advanced and Expert mode (`EraseScope::Code`), [Erase everything
  (factory-blank)…] in Expert mode only. Its confirmation names Serial number, Secret key, Claim token, LoRaWAN keys,
  Configuration, Firmware and is typed: `ConfirmDialog` got `confirmPrompt` / `typedText` / `typedAccepted` (the field
  is cleared whenever the dialog opens); `FlashViewModel::confirm(typed)` runs only when `confirmationAccepts(typed)`
  (the word `erase`, translatable, trimmed, case-insensitive). The invokables `eraseAll()`, `recover()`,
  `requestConfirmation()`, `confirm()`, `setEraseChip()`, `triggerCustomAction()` and `revealRecover()` are all
  checked in the view model: no path erases the whole chip of a STICKER in Basic or Advanced mode, and in Expert mode
  only the typed confirmation does.
- **C4** `sticker.legacy_firmware` offers [Update over J-Link…] in the NFC picker and in the tab's error panel
  (`NfcPickerViewModel::readErrorActionText`, `StickerTabViewModel::errorActionText`; it replaces the panel's Retry,
  which cannot help); the Info page has [Update firmware over J-Link…]. Both call
  `DeviceTabViewModel::updateStickerOverJLink()` → `AppViewModel::openJLinkTab("sticker")`: a new tab on Connect via
  J-Link with STICKER preselected (not stored as `ui/lastTransport`) and the Connect wizard opened with
  `{"profile": "sticker"}` (`ConnectWizard::prepare`): its probe picker has STICKER preselected and its Cable step is
  the STICKER guide (`sticker-swd-cable`). The NFC tab stays as it is.
- **C6** No Unlock for a family whose unlock is not verified (`checkUnlockAvailable()`): `recoverAvailable()`,
  `errorCustomActionText()` / `triggerCustomAction()` and the target.protected hand-off (`revealRecover`) offer
  nothing there; `target.protected` already says "Unlocking this chip is not available yet; contact HARDWARIO
  support." (A7). This also hides Unlock on the generic `stm32wle5-256k` chip (ADR-0454: "the GUI does not show
  Unlock for such a target"); its generic [Erase chip…] is unchanged (D5).
- Share with support stays unavailable on the J-Link STICKER tab (plan 0059 A0 guard, unchanged; tested).
- Docs topic `DocsTopic::StickerFirmwareUpdate` (QML id `sticker-firmware-update`) in the central table.

**Tests** `app/gui/tests/viewmodels/sticker_jlink_gui_test.cpp` (`StickerJLinkGui.*`: the card, the wake window and
its Cancel, `MaintenanceActionsPerMode` - every action and invokable in Basic, Advanced and Expert mode with the fake's
`storage` read back after each, the typed confirmation, the firmware-only erase keeping `storage`, no Unlock, the
generic STM32WL chip, no sharing), `StickerGuiTest.LegacyFirmwareOffersTheUpdateOverJLink` /
`InfoPageLinkOpensTheUpdateOverJLink`, `app/gui/tests/tst_sticker_jlink.qml` (card, Expert alternatives, waiting
state, result hint, Cancel, actions per mode, typed confirmation dialog, no Unlock, Share disabled). No network: the
prepared firmware comes from a local `HttpFixture` (test-only `HWIO_DESIGNATED_URL` / `HWIO_DESIGNATED_SHA256`, set
before the application exists; unique bytes so the cache never serves it; the tests check the fixture's request
count, and a download from github.com would fail the overridden SHA-256).

**Deviations and mechanical choices**

- The docs topic points to `sticker-nfc.md` (the STICKER page, no anchor) until the page "Updating STICKER
  firmware" exists: a topic naming a missing page fails `DocsAnchors.EveryTopicAnchorExistsInEveryLanguage`. The
  docs step changes that one table row.
- The Expert alternatives are titled from the profile entries ("STICKER debug 2.0.0", "STICKER provisioning 2.0.0"),
  not "STICKER 2.0.0 debug (console over J-Link)" as the plan's example.
- "Keep data EEPROM" is hidden for every STM32 family without a data EEPROM (also the generic STM32WL chip), as the
  Design section says.

**Open (not decided / not done)**

- D14's "This firmware has no console" for a release STICKER on the Console page and what Connect shows for a
  release unit asleep in Stop2 were not designed here (unverified until P0.6 / P0.3); the tab behaves as any J-Link
  tab whose target does not answer or has no RTT.
- The Connect wizard's Power step keeps its `chester-power` illustration for STICKER (existing code; the power hint
  text is the STICKER's).
- ~~C5 translations and the docs page~~ (done 2026-12-02); Phase 0 and D.

### Docs (2026-12-01, C5 docs part)

- New page `docs/<lang>/sticker-firmware.md` "Updating STICKER firmware" (en, cs, de, pl, sk; in each `index.md`):
  what is needed (J-Link, JP1 10-pin 1.27 mm, charged battery), the GUI flow (Connect via J-Link → STICKER, the
  links from the NFC tab, the Flash card with STICKER 2.0.0 / the Expert images / own file), identity kept and the
  storage refusal, a sleeping STICKER (reinsert the battery, 60 s), disconnecting the J-Link afterwards, the
  checklist "Updating from firmware 1.4" (F18), Maintenance by mode (Erase everything destroys serial number,
  secret key, claim token, LoRaWAN keys, configuration; only HARDWARIO can provision again), Unlock not available,
  `hwio sticker app …`, the MCP limits; a short note lists what is not verified on hardware (connect under reset,
  the wake window, identity kept by a Monitor flash).
- `DocsTopic::StickerFirmwareUpdate` → `sticker-firmware#updating-from-firmware-1-4` (the card's link is "Updating
  from firmware 1.4?"); `StickerJLinkGui` checks the URL.
- `troubleshooting.md` (five languages): `target.unlock_not_available` in cs / de / pl / sk; STICKER paragraphs
  under `target.connect_failed`, `target.protected`, `sticker.legacy_firmware`, `firmware.out_of_range`; the
  sentence "A STICKER is expected to be delivered without read-out protection" replaced by the verified F28 fact.
  `flashing.md`: a note on the generic STM32WLE5 chip.
- Facts stated from the plan, not from code: F18 (what 1.4 → 2.0 keeps and loses; `nfc clear` on the debug
  firmware - Monitor has no own function to clear the old NFC records). D20 (JP1 populated on production units,
  cable) stays open; the page names only the connector as the profile's guide does.

**Translations and docs (2026-12-02)** — `update_translations` found 832 new entries per language (plans 0042, 0043,
0058 together); all translated in cs / de / pl / sk (`check_translations`: 0 unfinished, catalogs fresh;
`translation_lint.py` clean). The confirmation word of "Erase everything (factory-blank)" is translated (smazat /
löschen / wymazać / vymazať, user decision 2026-12-01). `i18n/GLOSSARY.md` has rows for the new STICKER terms
(template, Scan many, 1-Wire slot, vendor reset, factory-blank, wake window, …). Docs: `sticker-nfc.md` describes the
Tools page, the STICKER templates page and configuration Export / Import in five languages, its intro no longer says
history / 1-Wire / LoRaWAN keys / key changes are command-line only; the STICKER pages and their `index.md` entries
say "Available from HARDWARIO Monitor 2.1"; the UI labels named by the cs / de / pl / sk docs are the catalogs'
texts. `tst_sticker.qml` `test_footersFitAt960x600` runs in English and Czech. No `%n` plurals were introduced
(counts are worded as "Count: %1"-style phrases). Screenshots are open.

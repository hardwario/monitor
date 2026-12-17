# 0057 — Generic Nordic device (py-hardwario `device nrf51|nrf52|nrf53|nrf54h|nrf54l|nrf91`)

- **Status:** In progress (approved 2026-11-23, Matej Strnad: "Approve as recommended" — all decisions D1 to D18 as
  recommended; A1–A4 done 2026-11-23; 2026-11-29: `origin/main` after 2.0.0-rc.5 and pull request 24 (plan 0060
  phase B) merged into the branch — the branch's new error texts use `setText()` (plan 0050), the `lrw` target and
  STM32 parts use the part-range model, nothing else changed)
- **Milestone:** 2.0.0 (step 1, proposed); step 2 per family after its hardware check (D5a–D5c)
- **Author:** Matej Strnad (with Claude), 2026-11-23
- **Related ADRs:** ADR-0006, ADR-0015, ADR-0016, ADR-0017, ADR-0024, ADR-0032, ADR-0034, ADR-0035, ADR-0036,
  ADR-0038, ADR-0039, ADR-0040, ADR-0050, ADR-0057, ADR-0090, ADR-0098, ADR-0099, ADR-0101, ADR-0160, ADR-0186,
  ADR-0233, ADR-0359; from plan 0039: ADR-0274, ADR-0275, ADR-0280; proposed here: ADR-0395 … ADR-0404
- **Depends on:** [0039](0039-stm32-flashing.md) (branch `strnad/impl-0039-stm32-ccb9fd`, not merged yet: `ChipVendor`,
  the extended `ChipPart`, the "Chip" picker in Add device, `changeTarget`, the **Use <found chip>** action),
  [0003](0003-m2-flashing.md) (flash pipeline, recover), [0013](0013-m6-mcp-core-cli.md) (target operations, MCP),
  [0045](0045-user-modes.md) (user modes)
- **To update when approved:** `plan/0006-cli.md` (command tree row `device …`, deviations), `plan/0004-mcp.md` (tool
  table), `plan/roadmap.md`, `plan/0002-legacy-inventory.md` (parity checklist)

## Context

User decision 2026-11-23 (Matej Strnad): *"Monitor should do all it [py-hardwario] can do"*; generic Nordic chips are
wanted in 2.0.0. py-hardwario 1.7.2 has a command group `hardwario device <family>` for six Nordic families. Monitor
today flashes only the two CHESTER MCUs (nRF52840 `app`, nRF9151 / nRF9160 `lte`) and has the `device …` row in
`plan/0006-cli.md` as "later / no (needs device profiles)". This plan adds a generic **Nordic chip** device, built the
way plan 0039 built the generic STM32 device: data in a device profile (ADR-0032), one backend used by CLI, GUI and
MCP.

Monitor's constraints stay: SEGGER JLinkARM library only (ADR-0015; py-hardwario uses nrfjprog, Monitor never does),
nRF Util only for nRF91 modem firmware (ADR-0016), `hwio::Error` everywhere, translations en + cs / de / pl / sk.

### What py-hardwario 1.7.2 really does (read 2026-11-23)

Source: `../py-hardwario` at tag `v1.7.2` (commit `9c002ce`). File references are `path:line`.

**Command tree** (`hardwario/device/cli.py`):

- `hardwario device <family>` for `nRF51, nRF52, nRF53, nRF54H, nRF54L, nRF91`, lower-cased as group names
  (`cli.py:258-259`, `cli.py:238`). Group options `--jlink-sn / -n` and `--jlink-speed` (default
  `DEFAULT_JLINK_SPEED_KHZ` = pynrfjprog's default) (`cli.py:239-243`).
- Every family: `flash`, `erase`, `reset`, `console` (`cli.py:246-249`). Only `nRF91`: `pib read`, `pib write`,
  `modem-flash` (`cli.py:251-253`).
- `flash [--halt] [HEX_FILE_OR_ID]` (`cli.py:27-47`): a 32-character hex string is downloaded from
  `https://firmware.hardwario.com/chester/<id>/hex` (the **CHESTER** catalog, for every family; `cli.py:16-24`);
  without an argument the first of `build/` or `build/zephyr/` × `merged.hex`, `zephyr.hex`,
  `merged_chester_nrf52840.hex` (`chester/utils.py:15-25`). Flow (`device/nrfjprog.py:135-157`): `sys_reset`, `halt`,
  `erase_file(ERASE_SECTOR)` (UICR not erased), `program_file`, `verify_file`, `sys_reset`, `go` (or `halt`).
- `erase [--all]` (`cli.py:50-63`): without `--all` `erase_flash()` = `disable_bprot()` + `erase_page` over every
  page of every CODE memory descriptor (`device/nrfjprog.py:127-133`); with `--all` pynrfjprog `erase_all()` ("all
  code and UICR flash"). **No confirmation.** Default for **every** family, also nRF91, is the code-only erase
  (Monitor's `chester lte erase` erases all, because py-hardwario's `chester lte erase` calls `erase_all`,
  `chester/cli/lte.py:74-88`).
- `reset [--halt]` (`cli.py:66-78`): `sys_reset`, then `halt` when asked (the CPU otherwise runs after `sys_reset`).
- `console` (`cli.py:81-131`): options `--reset`, `--latency` (50), `--history-file`, `--console-file`, `--device`
  (J-Link device name), `--mcp/--no-mcp`, `--mcp-listen`, `--mcp-token`, `--auto-reconnect`. Without `--device` the
  name comes from `get_chip_name()` (`device/nrfjprog.py:165-176`): the nrfjprog `DeviceVersion` name without its
  last `_…` suffix, `NRF9120_xxAA` mapped to `NRF9151_XXCA`. RTT through pylink + rttt `PyLinkRTTConnector` with
  **default buffer indexes** (terminal 0, logger 1; no names passed, `cli.py:116-118`; rttt 1.11.0
  `connectors/pylink_rtt.py:16`, 1.11.0 is the copy read here — py-hardwario requires rttt ≥ 1.9.2).
- `modem-flash ZIP_FILE` (`cli.py:134-149`): only `.zip`; calls the **same** `program()` as `flash`, i.e. nrfjprog's
  `erase_file` / `program_file` / `verify_file` on the modem zip (pynrfjprog 10.24.2 `LowLevel.py:2349-2358`:
  `program_file` supports `.zip` "to upgrade modem firmware on nRF91 devices"). Same mechanism as
  `chester lte flash` (`chester/cli/lte.py:46-61`).
- `pib read [--json]` (`cli.py:169-192`): 128 bytes at UICR + `0x108` (nRF91, `device/nrfjprog.py:184`), decoded as PIB
  version 2, "nrf" layout (`common/pib.py`), printed with the claim token and BLE passkey.
- `pib write` (`cli.py:194-228`): options `--vendor-name` (default `HARDWARIO`), `--product-name` (default
  **`NRF91`** = `family.upper()`), `--hw-variant` (''), `--hw-revision` (`R0.1`), `--serial-number` (no default),
  `--claim-token` ('' → **a random 32-hex token is generated**, `cli.py:211-212`), `--ble-passkey` (`123456`),
  `--halt`; every option **prompts** when missing (click `prompt=True`). Validation only by `common/pib.py` setters
  (no product list lookup, unlike `chester app pib write`). Flow: **`recover()`** (erases the whole chip, ~30 s),
  program `resources/nrf91_disable_ap_protect.hex` (bare `program_file`), then `write_uicr_pib`:
  `sys_reset`, `halt`, 128 B written at UICR + `0x108` (no UICR erase on nRF91), `sys_reset`, `go` / `halt`
  (`cli.py:218-226`, `device/nrfjprog.py:192-208`). **The application firmware is gone afterwards.**

**Family check** (`device/nrfjprog.py:70-117`): nrfjprog opens with family UNKNOWN, `read_device_family()` and
compares `self.device_family.upper()` with it (`:108-110`), then `select_family`. So `device nrf52 …` on an nRF91 fails
with "An incorrect MCU was detected …". There is no part check inside a family, no protection handling (a protected
chip fails inside nrfjprog), no `recover` command (recover only inside `nrf91 pib write`) and no coprocessor
selection anywhere (`grep -rn coprocessor hardwario/` is empty): on nRF53 everything runs on nrfjprog's default
coprocessor, the **application core**.

**The "Invalid MCU support only for NRF52 and NRF91" path** (`device/nrfjprog.py:178-186`): `get_uicr_pib_address()`
supports NRF52 (UICR + `0x80`) and NRF91 (UICR + `0x108`). Under `hardwario device` it is **unreachable**: the `pib`
group exists only for nRF91 (`cli.py:251`) and `open()` has already enforced the family. The NRF52 branch is dead
code there (`chester app pib` uses `chester/nrfjprog.py:21-40` instead).

**What works per family** (verified = read in code / J-Link 9.84 device list; "generated" = the command exists
because of the loop in `cli.py:258`, its success depends on nrfjprog and was not proven):

| Family | flash / erase / reset | console without `--device` | pib, modem-flash |
|---|---|---|---|
| nRF51 | generated (nrfjprog DLL family NRF51 exists, pynrfjprog `Parameters.py:315`) | **broken**: `NRF51xxx_xxAA` (from `NRF51xxx_xxAA_REV3`) is not a J-Link 9.84 device name (list has `nRF51822_xxAA`, `nRF51422_xxAA`, …) | — |
| nRF52 | same code path as `chester app` (nrfjprog), not run for this plan | J-Link names exist for every nRF52 part (`NRF52xxx_xxAA` / `_xxAB`) | — (dead NRF52 PIB branch) |
| nRF53 | generated; **application core only** | name exists: `NRF5340_xxAA` is a J-Link alias of `nRF5340_xxAA_APP` | — |
| nRF54L | generated (pynrfjprog 10.24.2 knows only `NRF54L15_xxAA_ENGA`, `Parameters.py:392`) | **broken**: `NRF54L15_xxAA` is not a J-Link name (`nRF54L15_M33`) | — |
| nRF54H | generated; nrfjprog needs the Secure Domain firmware to restart local domains (pynrfjprog `config.toml:52-68`) | **broken**: `NRF54H20_xxAA` is not a J-Link name (`nRF54H20_APP`, `_RADIO`, `_SECURE`, …) | — |
| nRF91 | same code path as `chester lte` (nrfjprog), not run for this plan | J-Link names exist (`NRF9160_xxAA`, `NRF9120_xxAA` → `NRF9151_XXCA`) | `pib` uses the PIB code of `chester app pib`; `modem-flash` the nrfjprog modem DFU as `chester lte flash`; not run for this plan |

### Facts verified for this plan

| Fact | Source |
|---|---|
| py-hardwario command tree, options and flows above | `../py-hardwario` v1.7.2, files and lines as cited |
| pynrfjprog families `NRF51=0, NRF52=1, NRF53=53, NRF54H=544, NRF54L=541, NRF91=91`; coprocessors `CP_APPLICATION, CP_MODEM, CP_NETWORK, CP_PPR, CP_FLPR` | pynrfjprog 10.24.2 `Parameters.py:309-322`, `:454-464` (venv `~/.sticker-tester-v2/tester/.venv`) |
| nrfjprog (CLI) writes UICR APPROTECT after erasing "devices with hardened ap-protection" (`write_uicr_approtect = true`) and installs an unlock image after `--recover` (`install_unlock_image = true`) | pynrfjprog 10.24.2 `config.toml:73-85` |
| J-Link 9.84 device names and flash banks (excerpt): `nRF51822_xxAA` 256 KiB + UICR `0x10001000`/1 KiB; `nRF52805/810/811_xxAA` 192 KiB, `nRF52820_xxAA` 256 KiB, `nRF52832_xxAA` 512 KiB, `nRF52832_xxAB` 256 KiB, `nRF52833_xxAA` 512 KiB, `nRF52840_xxAA` 1 MiB (+ UICR `0x10001000`/4 KiB, + QSPI `0x12000000`); `nRF5340_xxAA_APP` (aliases `nRF5340`, `nRF5340_xxAA`) flash 1 MiB, UICR `0x00FF8000`/`0x100` + OTP `0x00FF8100`/`0x300`; `nRF5340_xxAA_NET` flash `0x01000000`/256 KiB, UICR `0x01FF8000`/2 KiB, RAM `0x21000000`; `nRF54L15_M33` RRAM `0x0`/`0x17D000` + UICR pieces from `0x00FFD000`; `nRF54L05/L10/LM20A/LM20B/LS05A/LS05B/LV10A/LC10A_M33` exist; `nRF54H20_APP / _RADIO / _SECURE / _FLPR / _PPR` (APP flash `0x0E030000`/`0x1D0000`); `nRF9160_xxAA` UICR `0x00FF8000`/`0x38` + OTP `0x00FF8108`/`0x2F8`; `nRF9151_xxCA`, `nRF9161_xxCA`, `nRF9131_xxCA` 1 MiB + OTP `0x00FF8108`/`0x2F8` | `JLinkExe` 9.84 `ExpDevListXML` (2026-11-23), dumped to the scratchpad, not committed |
| FICR INFO.PART: nRF52840 `0x10000100`; nRF5340 app `0x00FF020C`, net `0x01FF020C`; nRF9120-die MDK `0x00FF020C` (values `0x9120, 0x9131, 0x9151, 0x9160, 0x9161`); nRF9160 MDK names `0x00FF0140` SIPINFO.PARTNO (values `0x9131, 0x9151, 0x9160, 0x9161`); nRF54L15 `0x00FFC31C` (values `0x54B15, 0x54B10, 0x54B05`); nRF51 has **no** INFO.PART (FICR CONFIGID `0x1000005C`, CODESIZE `0x10000014`) | nrfx MDK 8.76.1 in `../../chester/modules/hal/nordic/nrfx/bsp/stable/mdk/` (`*.svd`, `nrf52805_bitfields.h:1449-1452`, `nrf52820_bitfields.h:1521-1523`, `nrf9120_bitfields.h:5626-5630`, `nrf9160_bitfields.h:5583-5586`, `nrf54l15_types.h:9635-9637`) |
| Flash / NVM controllers (for `writeDenied`, ADR-0160): nRF51 NVMC `0x4001E000`; nRF5340 app NVMC `0x40039000` / `0x50039000`, net NVMC `0x41080000`; nRF54L15 RRAMC secure `0x5004B000` (ERASEALL at `+0x540`); UICR bases nRF5340 app `0x00FF8000`, nRF54L15 `0x00FFD000` (OTP `0x00FFD500`); nRF5340 app UICR APPROTECT `0x00FF8000`, SECUREAPPROTECT `+0x1C`, OTP `+0x100`; net UICR APPROTECT `0x01FF8000` | same MDK (`nrf51.h:1227-1230`, `nrf5340_application.h:3696-3827`, `nrf5340_network.h:1935-1972`, `nrf54l15_global.h:74-109`) |
| UICR "debug open" values: nRF52840 / nRF52833 UICR.APPROTECT `0x10001208` `Enabled 0x00`, `HwDisabled 0x5A` (hardware + software controlled devices), `Disabled 0xFF` (hardware-only devices); hardened nRF52 revisions = MDK `nrf52_configuration_249()` over FICR `0x10000130` / `0x10000134` (`nrf52_erratas.h:13158ff`); nRF5340 app `Unprotected = 0x50FA50FA`; nRF9120 `HwUnprotected = 0x50FA50FA`; nRF54L15 PROTECT0/1 `Unprotected = 0xFFFFFFFF`; nRF51 RBPCONF `0x10001004` PALL `Disabled = 0xFF` | MDK `nrf52840_bitfields.h:17494-17496`, `nrf52833_bitfields.h:15508-15510`, `nrf5340_application_bitfields.h:18297`, `nrf9120_bitfields.h:16058`, `nrf54l15_types.h:41983`, `nrf51_bitfields.h:5940` |
| Monitor today: `TargetProfile` holds `flash`, `ram`, `uicr`, `jlinkDevice` per target; `ChipPart` = FICR part → J-Link name; `identifyTarget()` connects with the target's name and reconnects as the exact part's name (`libs/device/src/flash_workflows.cpp:288-312`); identify reads FICR of the configured families and, when FICR is unreadable, the CTRL-AP IDR at the family's AP index (`libs/hw/jlink/src/programmer.cpp:118-161`); CHESTER families: nRF52 FICR `0x10000100`, CTRL-AP 1; nRF91 FICR `0x00FF0140`, CTRL-AP 4 (`libs/device/src/profiles/chester.cpp:33-42`; assumed by the profile — plan 0003 Phase 0 items 0.4 / 0.5 are still unticked, the code comments say "to confirm") | Monitor `main` at `0c8638e` |
| Monitor RTT resolves buffers **by name only** (`RttNames{terminal, logger}`, `libs/hw/jlink/include/hwio/hw/jlink/rtt_channel.h:86-89`) | Monitor `main` |
| Monitor's PIB code only decodes (`libs/device/include/hwio/device/pib.h:43`); no encoder, no PIB / UICR write operation exists | Monitor `main` |
| Monitor modem update: `nrfutil device program --firmware <zip> --serial-number <SN>` — no family argument, so not CHESTER-specific | `libs/hw/nrfutil/include/hwio/hw/nrfutil/nrfutil.h:13`, `libs/hw/nrfutil/src/nrfutil.cpp:359` |
| CHESTER-specific code paths a generic profile must pass: GUI `FirmwareSourceViewModel` kinds `app` / `lte` (`firmware_source_view_model.cpp:100-138`), `FlashViewModel` looks up targets `app` and `lte` (`flash_view_model.cpp:191-192`), `ProbePickerViewModel` (`probe_picker_view_model.cpp:154-158`), wizards (`flash_wizard.cpp:211,752`), MCP `flash_lte` forces target `lte` (`libs/mcp_tools/src/tools/firmware_tools.cpp:418`) | Monitor `main` |

### Assumptions not verified (need hardware — Phase 0 per family)

| # | Assumption | Family | Why it matters |
|---|---|---|---|
| A1 | nRF5340: CTRL-AP of the app core at AP index 2, net core at AP index 3; nRF54L15: CTRL-AP at AP index 2; ERASEALL / ERASEALLSTATUS / APPROTECTSTATUS at the same register offsets as nRF52 / nRF91 | nRF53, nRF54L | `identify` of a protected chip and `recover` write to these APs |
| A2 | The J-Link library releases the nRF5340 network core (RESET.NETWORK.FORCEOFF) when connecting as `nRF5340_xxAA_NET` | nRF53 | network core programming without our own register writes |
| A3 | `JLINK_EraseChip` on nRF5340 erases only the core of the connected device name | nRF53 | `erase --all` scope |
| A4 | The J-Link flash loader programs nRF54L RRAM and its UICR like flash (BeginDownload / EndDownload) and a `0xFF` fill works as "erase code" | nRF54L | Monitor's `eraseCode` writes `0xFF` through the loader |
| A5 | nRF51: identification by CPUID (Cortex-M0) + FICR CONFIGID HWID; read-back protection (RBPCONF PALL) is lifted by an NVMC ERASEALL written over SWD (J-Link "unlock") | nRF51 | `identify` / `recover` have no CTRL-AP on nRF51 |
| A6 | nRF54H20 cannot be programmed through the J-Link library alone without Nordic's Secure Domain firmware / IronSide tooling (nrfjprog `config.toml:52-68`: MPC rules, local domains restarted by SDFW after reset) | nRF54H | decides D5c |
| A7 | On "hardened APPROTECT" chips (nRF52840 build code F/rev 3, nRF5340, nRF91x1) a J-Link `EraseChip` / CTRL-AP ERASEALL leaves a chip that locks again at the next reset unless UICR APPROTECT is written "unprotected" **and** the firmware opens the port (Zephyr does with `CONFIG_NRF_APPROTECT_USE_UICR`) | nRF52, nRF53, nRF91, nRF54L | D9; ADR-0039 already handles nRF91 with the disable image |
| A8 | Whether the nrfjprog **DLL** (not only the CLI) honours `config.toml`; i.e. whether py-hardwario's `erase --all` writes UICR APPROTECT | all | parity of D9 |
| A9 | The value read at `0x00FF0140` on nRF9161 / nRF9131 (the CHESTER profile **assumes** the nRF9151 answers `0x9120` there; the nRF9160 MDK names `0x00FF0140` SIPINFO.PARTNO with values `0x9131/0x9151/0x9160/0x9161`, the nRF9120-die MDK has no register at `0x00FF0140` and INFO.PART at `0x00FF020C`) — this also concerns the existing CHESTER `lte` target, see Risks | nRF91 | parts list of the generic nrf91 target |
| A10 | Writing the 128-byte PIB into the nRF91 UICR OTP through the J-Link flash loader (bank `0x00FF8108`/`0x2F8`) after `recover` succeeds and reads back | nRF91 | `pib write` implementation (py-hardwario uses nrfjprog `write(…, control=True)`) |
| A11 | On nRF52 revisions **without** hardened APPROTECT, any UICR.APPROTECT value other than `0xFF` (also `0x5A`) enables protection | nRF52 | D9 must not write `0x5A` there |
| A12 | Zephyr (and SEGGER's default RTT setup) names up / down buffer 0 `Terminal`; non-HARDWARIO firmware has no `Logger` | all | D7 |

## Goals / Non-goals

**Goals**

- G1 A generic **Nordic chip** device (profile `nrf`, ADR-0395) whose targets are the py-hardwario families; the user
  picks the family, Monitor identifies the exact part from FICR and connects with its J-Link name.
- G2 CLI `hwio device <family> flash | erase | reset | console` and, for `nrf91`, `pib read | pib write | modem-flash`,
  with py-hardwario's option names (ADR-0396); Monitor's usual additions (`recover`, `--yes`, `--json`, target
  operations) where they already exist for CHESTER.
- G3 GUI: the family in Add device, the console tab, the Flash page with one firmware card (plus the modem card on
  nRF91), Maintenance; nRF91 PIB write in Expert mode (ADR-0402).
- G4 MCP: the existing tools work on the family targets; one new tool `write_pib` (ADR-0401).
- G5 Families delivered in steps (ADR-0397): **step 1 = nRF52 + nRF91** (data close to the CHESTER targets);
  **step 2 = nRF53 (app core), nRF54L, nRF51**, each only after its own Phase 0 on a board the user provides.
  **nRF54H**: the CLI group exists and says clearly that the family is not supported yet (D5a–D5c).
- G6 A PIB **encoder** and a "write PIB" device operation that the separate CHESTER plan of D16 (`chester app pib write`) reuses.

**Non-goals**

- No nrfjprog, no pynrfjprog behaviour that needs it (nrfjprog's QSPI, `--memwr` etc.).
- No nRF53 network core in step 2 unless D6 chooses it (py-hardwario never touches it).
- No `--mcp`, `--mcp-listen`, `--mcp-token` on `device … console` (same as `chester app console` today; MCP is
  `hwio mcp` / the GUI server). Listed as a deviation in `plan/0006-cli.md`.
- No `chester app pib write` / `chester app uicr write` here (D16 → a separate plan, next free number).
- No free-form J-Link device names for flashing (curated parts, as ADR-0275 for STM32); `--device` only for the
  console (D15).

## User experience

### Add device

The profile picker gets **Nordic chip** (ADR-0402), shown in every mode like plan 0039's "STM32 chip" (D13). Its target picker is
labelled **Chip family** and lists the shipped families: "nRF52 (nRF52805 … nRF52840)", "nRF91 (nRF9160, nRF9151,
nRF9161)", later "nRF53 (nRF5340, application core)", "nRF54L (nRF54L05 / L10 / L15)", "nRF51". The hint line names
the parts the entry covers. Connect opens a normal tab: **Console** (RTT), **Flash**, **Maintenance**.

### Console

RTT console as for CHESTER (ADR-0034): buffers `Terminal` / `Logger` by name, falling back to buffer 0 (terminal)
and 1 (logs, optional) when the names are not there (D7, ADR-0398). No `info show` probing, no device-command
learning unless the firmware answers like a Zephyr shell (existing behaviour, unchanged). Console files are named
`nrf-<family>-…` (ADR-0200 rule: profile ids contain no `-`).

### Flash page

- One card **Firmware for <family>** (`.hex`; a CHESTER catalog ID is accepted for py-hardwario parity, D15).
  Options as the CHESTER app card: halt after flash, allow UICR records (ADR-0036).
- `nrf91` only: a second card **Modem firmware** (nRF Util, ADR-0016) that takes a Nordic modem zip
  (`mfw_nrf91x1_*.zip`, `mfw_nrf9160_*.zip`); bundles and designated firmware stay CHESTER-only (D15).
- Progress as ADR-0049: Connecting → Identifying → Erasing → Programming → Verifying → Resetting.

### Wrong family / unknown part

- `target.wrong_family` (existing): "Expected the nRF52 MCU (nRF52840) but found an nRF91 MCU." with the 0039
  **Use nRF91** action that switches the tab's family (never silently).
- `target.unknown_part` (new, D3): "The chip reports part 0x52850, which this version of HARDWARIO Monitor does not
  know." Why: "The chip is newer than this version of HARDWARIO Monitor." What to do: "Update HARDWARIO Monitor, or
  report the part number to HARDWARIO." Detail: raw FICR part and variant.
- `target.family_not_supported` (new, nRF54H only, D5a–D5c): "HARDWARIO Monitor cannot program nRF54H chips yet." What to
  do: "Use nRF Util (`nrfutil device`) for nRF54H chips."

### Protected chip

As CHESTER (ADR-0039): flash on a protected chip fails with `target.protected` and the Recover action; **Recover…**
in Maintenance with the ADR-0038 confirmation ("Recover erases the whole chip, including the UICR."). After recover
and after "Erase everything", Monitor writes the family's UICR "debug open" value (D9) and says in the result that
firmware must also keep the debug port open on chips with hardened APPROTECT (docs link).

### nRF91 product information (Expert mode, D14)

Maintenance › **Write product information…** opens a form (vendor name, product name, hardware variant, hardware
revision, serial number, claim token — empty = generated, BLE passkey) with py-hardwario's defaults and validation
messages. The confirmation says: "Writing the product information first recovers the chip: the application
firmware and all settings are erased. Continue?" After the write the page shows the PIB as read back. Device info
shows the PIB (read) for nRF91 tabs in every mode.

## CLI

ADR-0396. `FAMILY` ∈ `nrf51 | nrf52 | nrf53 | nrf54h | nrf54l | nrf91` (all six registered from step 1; a family not
yet shipped answers `target.family_not_supported`, exit 6).

```
hwio device FAMILY [-n SN] [--jlink-speed KHZ] flash [HEX_FILE_OR_ID] [--halt] [--allow-uicr] [--no-cache]
hwio device FAMILY [-n SN] erase [--all] [--yes]          # --all asks (ADR-0038); py-hardwario does not ask
hwio device FAMILY [-n SN] reset [--halt]
hwio device FAMILY [-n SN] recover [--yes]                # new (Monitor), families with recover support
hwio device FAMILY [-n SN] console [--reset] [--latency MS] [--history-file F] [--console-file F]
                                    [--device NAME] [--auto-reconnect] [--linger S]
hwio device FAMILY [-n SN] command CMD [--reset] [-t S]  # new, as `chester app command`
hwio device FAMILY [-n SN] status|halt|go|regs|zones|mem read|mem write|flash-write   # as chester (ADR-0099)
hwio device nrf91 [-n SN] modem-flash ZIP_FILE          # nRF Util
hwio device nrf91 [-n SN] pib read [--json]
hwio device nrf91 [-n SN] pib write [--vendor-name V] [--product-name P] [--hw-variant H] [--hw-revision R]
                                    [--serial-number N] [--claim-token T] [--ble-passkey K] [--halt] [--yes]
hwio device nrf91 [-n SN] uicr read --format hex|bin FILE  # Monitor extra (not in py-hardwario `device`), as chester app uicr read
```

- Group-level `-n / --jlink-sn` and `--jlink-speed` are honoured by every subcommand (as `chester`); the default
  speed is automatic (ADR-0090), not pynrfjprog's fixed default (deviation noted in 0006).
- `pib write` (D11): in a TTY, missing values are prompted with py-hardwario's defaults (`HARDWARIO`, `NRF91`, '',
  `R0.1`, no default for the serial number, '' = generate, `123456`); without a TTY or with `--json`, missing
  `--serial-number` is `usage.invalid_argument` and the others take the defaults. Because it recovers the chip it asks
  for confirmation unless `--yes` (ADR-0038; deviation from py-hardwario, which does not ask). Field errors use
  py-hardwario's texts ("Bad Hardware version format, expect: Rx.y .", …) as `usage.invalid_argument`.
- `modem-flash` accepts only a modem zip (py-hardwario: `.zip` only; Monitor checks the content as ADR-0040 does for
  a plain modem zip; a CHESTER bundle → `firmware.invalid_image` with "use `hwio chester lte flash`").
- Human output as py-hardwario (`Successfully completed`, `File: …`, PIB field lines); `--json` envelopes and exit
  codes as `plan/0006-cli.md`.

## Design

### Profile model (libs/device, ADR-0395)

Builds on plan 0039's model (`ChipVendor`, `ChipPart` with `id`, `hintSourceText`, per-part designated firmware).

- `ChipPart` gains optional per-part memory, used when it differs from the target (nRF52 parts differ in flash and
  RAM):
  ```cpp
  struct ChipPart {
      // ... fields of plan 0039 ...
      std::optional<firmware::AddressRange> flash = std::nullopt; // overrides TargetProfile::flash
      std::optional<firmware::AddressRange> ram = std::nullopt;   // overrides TargetProfile::ram
  };
  [[nodiscard]] firmware::AddressRange flashOf(const TargetProfile&, const ChipPart*) noexcept;
  [[nodiscard]] firmware::AddressRange ramOf(const TargetProfile&, const ChipPart*) noexcept;
  ```
  `TargetProfile::flash` / `ram` of a family target are the **largest** part's ranges and are used **only** for
  checks before the identify (CLI / MCP pre-checks before the confirmation). Every consumer that acts on the chip must
  switch to the identified part's ranges (cost of D2, all on `main` today keyed on the target):
  - `flash_workflows.cpp:393` — `eraseCode(target.flash, …)`: the `0xFF` fill must cover the part's flash only (a
    1 MiB fill on a 512 KiB nRF52832 would make the loader fail or wrap);
  - `profile.cpp:274-306` — `checkMemoryWrite` (`target.ram`) and `checkFlashWrite` (`target.flash`): a second check
    with the part's ranges after the identify (write_memory / write_flash / flash);
  - `planImage` (flash workflow): image bounds against the part's flash (`firmware.out_of_range` names the part: "The
    image needs 1 MiB but the nRF52832 has 512 KiB of flash.");
  - `application_backup.cpp:95-100` — the backup range (`target.flash`);
  - MCP / CLI pre-checks keep the family range, the operation re-checks.
  A unit test fails when a new `target.flash` / `target.ram` use appears in `libs/device/src` outside these helpers
  (grep-based CMake test, as `tools/check-includes.sh`).
- `jlink::ChipFamily` gains two data fields (no new code paths in step 1): `identification` kind
  (`FicrPart` | `Nrf51ConfigId`, the latter only after Phase 0 A5) and `recoverKind` (`CtrlApEraseAll` |
  `Nrf51NvmcEraseAll` | `None`). The CTRL-AP index stays a field (A1 fills nRF53 / nRF54L).
- `ChipPart` gains `std::optional<UicrUnlockWord> uicrDebugOpen` (address, value, and a revision rule) — written
  after erase-all / recover (D9) **only on hardened-APPROTECT revisions**. It is per part (and per revision), not per
  target, because the value differs inside a family:
  - nRF52: UICR.APPROTECT `0x10001208`; MDK values `Enabled 0x00`, `HwDisabled 0x5A` ("devices where access port
    protection is controlled by hardware and software"), `Disabled 0xFF` ("… controlled by hardware") — MDK
    `nrf52840_bitfields.h:17494-17496`, `nrf52833_bitfields.h:15508-15510`. Whether a revision is hardened is the MDK's
    `nrf52_configuration_249()` table over FICR `0x10000130` / `0x10000134` (`nrf52_erratas.h:13158ff`; e.g. nRF52840
    `0x08` with revision ≥ `0x05`, nRF52832 `0x06` with ≥ `0x07`). Monitor copies that table as data; on older
    revisions it writes **nothing** (erased `0xFF` = `Disabled`; A11: `0x5A` would probably count as "protected"
    there).
  - nRF91: nRF9120 die (nRF9151 / nRF9161 / nRF9131) `0x00FF8000 = 0x50FA50FA` (`HwUnprotected`); nRF9160
    `Unprotected = 0xFFFFFFFF` = erased, nothing to write (`nrf9160_bitfields.h:15981`).
  - Step 2: nRF5340 app `0x00FF8000 = 0x50FA50FA`; nRF54L `Unprotected = 0xFFFFFFFF` = erased, nothing to write.
  - **CHESTER targets unchanged** by this plan: `chester app|lte erase --all / recover` keep today's behaviour (the
    nRF91 disable image of ADR-0039 stays). Applying the word to CHESTER too is sub-question D9b.
- `TargetProfile` gains `bool modemFirmware` (true for CHESTER `lte` and generic `nrf91`) so the modem update is no
  longer keyed on the target id `lte` (GUI `FirmwareSourceViewModel`, MCP `flash_lte`, CLI).
- New profile `nrf` (`libs/device/src/profiles/nrf.cpp`, display name "Nordic chip", translatable as "STM32 chip")
  with **all six** family targets from step 1 and one mechanism for families that are not shipped yet:
  `TargetProfile::supported` (bool, default true). Step 1: `nrf52`, `nrf91` supported; `nrf51`, `nrf53`, `nrf54l`,
  `nrf54h` `supported = false` (no parts, no identification). Consumers: the CLI registers a group per target and
  answers `target.family_not_supported` for an unsupported one; the GUI pickers and MCP `list_devices` list **only**
  supported targets; `DeviceSession` refuses to open an unsupported target. A step-2 family ships by filling its data
  and setting `supported = true`. The families' FICR / CTRL-AP data are shared with CHESTER (`nordic_families.h`, one
  definition per family, as `stm32_parts.h`).
- Parts (step 1, from the J-Link 9.84 list, FICR values from the MDK, to confirm in Phase 0):

  | Target | Parts (FICR INFO.PART → J-Link name, flash) |
  |---|---|
  | `nrf52` | `0x52805` `nRF52805_xxAA` 192 KiB · `0x52810` `nRF52810_xxAA` 192 KiB · `0x52811` `nRF52811_xxAA` 192 KiB · `0x52820` `nRF52820_xxAA` 256 KiB · `0x52832` `nRF52832_xxAA` 512 KiB / `nRF52832_xxAB` 256 KiB (told apart by INFO.VARIANT `AA…` / `AB…` or INFO.FLASH — Phase 0) · `0x52833` `nRF52833_xxAA` 512 KiB · `0x52840` `nRF52840_xxAA` 1 MiB |
  | `nrf91` | `0x9120` `nRF9151_xxCA` · `0x9160` `nRF9160_xxAA` · `0x9161` `nRF9161_xxCA` and `0x9131` `nRF9131_xxCA` only if Phase 0 (A9) confirms the FICR value; all 1 MiB, PIB at UICR + `0x108` |

  RTT `Terminal` / `Logger`, `hashPrefixIsLog = false` (no HARDWARIO firmware assumed), speed automatic,
  `defaultErase = Code` for every family (py-hardwario parity, D15), `writeDenied` = the family's NVMC / RRAMC slots
  + FPB + SCS (ADR-0160 / ADR-0164), `peripherals` as CHESTER, `firmwareCatalogUrl` = the CHESTER catalog (D15),
  `connectionGuide` one neutral step "Connect the J-Link to the SWD pins of the chip: SWDIO, SWCLK, GND and VTref."
  (illustration slot `nrf-swd-cable`, placeholder in LFS).

### J-Link adapter (libs/hw/jlink)

- Step 1 needs no new vendor calls: identify, program, verify, eraseCode, eraseAll, recover, reset are the CHESTER
  paths. After `eraseAll()` / `recover()` the device layer writes the part's UICR debug-open word when its revision
  rule says so (a normal flash download of one word through the existing loader path; Phase 0 P0.4).
- `RttChannel::attach` gains the index fallback (D7): `RttNames{terminal, logger, std::optional<int>
  terminalIndexFallback = 0, std::optional<int> loggerIndexFallback = 1}`; used only when no buffer has the name
  **and** the buffer at the index has a non-zero size; logged as "RTT: buffer 'Terminal' not found, using up/down
  buffer 0". CHESTER targets keep names only (fallback nullopt).
- Step 2: nRF51 identification and NVMC unlock (A5), nRF53 / nRF54L CTRL-AP indexes (A1) — data plus at most one new
  `recoverKind` branch in `JLinkProgrammer::recover`; any new library function goes through ADR-0028 declarations and
  ADR-0151 optional-function checks.

### Device layer

- `identifyTarget` (`flash_workflows.cpp`): unchanged flow; `findPart` failing for a matching family → new
  `target.unknown_part` instead of `target.wrong_family` (D3). The exact part's J-Link name reconnect (the LTE path) is
  what makes one family target work for all its parts.
- New operation `OperationKind::WritePib` (ADR-0057: carries its target) for targets with `pibOffset` and
  `RecoverImage::Nrf91DisableApProtect`: confirm token checked → `runRecover` (existing: CTRL-AP ERASEALL, reset,
  reconnect, program + verify the disable image) → reset + halt → program the 128-byte PIB at UICR + `pibOffset`
  through the flash loader (a dedicated path; `checkFlashWrite` keeps refusing the PIB for every other write) →
  read back and `decodePib` → reset, go or halt. Errors: the existing recover / program / verify codes;
  `pib.invalid` if the read-back does not decode. Timeout: recover 60 s + 30 s for the rest.
- `libs/device/pib`: `encodePib(const PibFields&) -> Result<std::array<std::byte, 128>>` (version 2, nrf layout,
  big-endian, CRC as `pibCrc32`) and `validatePibFields` with py-hardwario's rules (`common/pib.py` setters: vendor
  / product ≤ 16, variant ≤ 10, revision `^R\d\d?\.\d\d?$` ≤ 6, serial number decimal ≤ 10, claim token 32 lower-case
  hex or empty, passkey `[a-zA-Z0-9]{0,16}`) and `generateClaimToken()` (16 bytes from
  `QRandomGenerator::system()`). Round-trip tests against bytes produced by py-hardwario (fixtures generated once,
  text hex in the test, no binaries).
- Erase defaults: `EraseScope` from the target (`Code` for every `nrf` family).

### CLI (app/cli)

- `app/cli/src/device_commands.cpp`: one function registers a family group from the `nrf` profile's target data
  (help texts from the family), reusing `registerAppFlashCommands`-style helpers, `registerTargetCommands`,
  console / command code of `chester app` and the LTE modem path of `chester lte flash`. No logic of its own
  (CLAUDE.md).
- `pib write` prompts through the existing `confirm.cpp` / terminal helpers (TTY only).

### GUI (app/gui)

- `AddDeviceViewModel` / `ProbePickerViewModel`: profile `nrf` with "Chip family" as the target label (0039's chip
  picker, label per profile); visible when `UiMode ≥ Advanced` (D13).
- `FirmwareSourceViewModel`: new `Kind::NordicFirmware` (one card per family tab) and the modem card when
  `target.modemFirmware`; the `app` / `lte` id checks become profile-data checks.
- `FlashViewModel`: maintenance actions from the target data (erase code / all, recover, reset); `writePib(...)`
  invokable + `PibFormModel` (fields, validation messages from the backend, Expert mode only).
- QML stays thin (ADR-0003): `flash/NordicFirmwareCard.qml` (or the 0039 STM32 card generalised), `flash/
  PibWriteView.qml` (a tab view, ADR-0386 / ADR-0387, not a dialog).

### MCP (libs/mcp_tools, ADR-0401)

- Existing tools accept the family targets: `flash`, `erase`, `recover`, `reset`, `halt`, `go`, `target_status`,
  `read_memory`, `write_memory`, `write_flash`, `read_registers`, `memory_zones`, `read_pib` (nrf91), `read_uicr`,
  console tools. Consent categories unchanged (Flash, Erase, MemoryWrite, Uicr).
- `flash_lte` accepts any target with `modemFirmware` (default stays `lte` on CHESTER; on an `nrf` device the
  `target` argument is required) — the name is kept for compatibility.
- New `write_pib` (nrf91 only): arguments = the PIB fields + `confirm: true` (validated in the schema step before any
  consent, as 0039's `stm32_unlock`); consent **Erase + Uicr** in one prompt naming "recover (erases the chip)";
  output = the read-back PIB with `claim_token` / `ble_passkey` as in `read_pib`.

### Errors (new codes)

| Code | Category | When | Message / what to do |
|---|---|---|---|
| `target.unknown_part` | target (6) | FICR part of the right family not in the profile | see User experience |
| `target.family_not_supported` | target (6) | `nrf54h` (and step-2 families before they ship) | "HARDWARIO Monitor cannot program %1 chips yet." / "Use nRF Util for these chips." |

Everything else reuses existing codes (`target.wrong_family`, `target.protected`, `target.recover_failed`,
`firmware.out_of_range`, `firmware.uicr_in_image`, `usage.invalid_argument`, `usage.confirmation_required`,
`pib.invalid`, nRF Util codes). All texts English source, translated (cs, de, pl, sk) per ADR-0208.

### Bounds

Parts per family ≤ 16 (compile-time arrays); PIB exactly 128 B; prompts read at most 256 characters per field;
write_pib total time ≤ 90 s; console as CHESTER (bounded logs, ADR-0034).

## Decisions requiring user confirmation

The "Decision (by user)" column is empty until the review; the recommendation is the first option in **bold**.

| # | Question | Options (recommendation first, in bold) | Decision (by user) | ADR |
|---|---|---|---|---|
| D1 | How does the generic device appear? | **One profile "Nordic chip" whose targets are the families** / one profile per family (six entries in Add device) / extra targets on the CHESTER profile | **as recommended** (2026-11-23) | ADR-0395 |
| D2 | What is one target: a family or a part? | **A family; the exact part comes from FICR, with per-part flash / RAM and J-Link name** (matches py-hardwario, user needs no part number) / one target per part as STM32 (ADR-0275) — 20+ entries, user must know the part | **as recommended** (2026-11-23) | ADR-0395 |
| D3 | A chip of the right family whose part Monitor does not know | **Refuse with `target.unknown_part` and the raw part number** / accept with the family's largest memory and a generic J-Link name (py-hardwario accepts anything nrfjprog knows) | **as recommended** (2026-11-23) | ADR-0395 |
| D4 | CLI naming | **`hwio device nrf52 …` exactly as py-hardwario** / `hwio nrf52 …` / `hwio nordic --family nrf52 …` (STM32 used `hwio stm32 --chip`; it had no py-hardwario reference) | **as recommended** (2026-11-23) | ADR-0396 |
| D5a | Which families ship in **2.0.0**? (the user asked for generic Nordic chips in 2.0.0; this recommendation defers four of six) | **nRF52 + nRF91 only** — their data and code paths are CHESTER's, testable on CHESTER; the others have unverified register facts (A1–A6) and need boards / all six (untested; a wrong recover sequence can lock a chip until the next recover) / nRF52 + nRF91 + nRF53 app core if an nRF5340 DK is available before the 2.0.0 freeze | **as recommended** (2026-11-23) | ADR-0397 |
| D5b | When do nRF53 (app core), nRF54L, nRF51 ship? | **Each in a 2.0.x / 2.1 release after its own Phase 0 and HIL on a board the user provides; until then `target.family_not_supported`** / all three together in 2.1 / not at all | **as recommended** (2026-11-23) | ADR-0397 |
| D5c | nRF54H | **CLI group registered, answers `target.family_not_supported` ("use nRF Util"); a new plan only if HARDWARIO needs nRF54H** / implement with J-Link only (needs Secure Domain research, A6) / leave the group out (py-hardwario scripts get "unknown command") | **as recommended** (2026-11-23) | ADR-0397 |
| D6 | nRF53 network core | **Application core only, as py-hardwario (step 2)** / add `--core app\|net` to the nrf53 commands / a separate family `nrf53net` | **as recommended** (2026-11-23) | ADR-0397 |
| D7 | Which RTT buffers does the console use? | **Names `Terminal` / `Logger`, falling back to buffers 0 / 1 when the names are absent** / names only (non-Zephyr firmware without names gets no console) / indexes 0 / 1 only (exact rttt parity, ignores Monitor's ADR-0034 by-name rule) | **as recommended** (2026-11-23) | ADR-0398 |
| D8 | Protected chip | **Detect it, offer `recover` (new command and GUI action) with the ADR-0038 confirmation, never automatic** / report only, as py-hardwario (no recover there) | **as recommended** (2026-11-23) | ADR-0399 |
| D9 | After erase-all / recover on the generic device | **Write the part's UICR "debug open" word, only on hardened-APPROTECT revisions (MDK revision table), confirmed in Phase 0** — as nrfjprog's `write_uicr_approtect` / write nothing (a hardened chip may lock at the next reset) / program a per-family unlock image (only nRF91 has one, ADR-0039) | **as recommended** (2026-11-23) | ADR-0399 |
| D9b | Apply the same word to CHESTER `chester app erase --all / recover`? | **No, not in this plan; CHESTER stays as today** (changing a released behaviour needs its own HIL) / yes, same data for CHESTER `app` | **as recommended** (2026-11-23) | ADR-0399 |
| D10 | `device nrf91 pib write` sequence | **As py-hardwario: always recover, disable-AP image, write PIB — with a confirmation (`--yes`) because the app is erased** / write without recover when the PIB area is blank, recover only with `--recover` (faster, not py-hardwario's behaviour) | **as recommended** (2026-11-23) | ADR-0400 |
| D11 | `pib write` input | **Prompts in a terminal with py-hardwario's defaults; flags (and `--serial-number` required) without a terminal or with `--json`** / flags only, never prompt | **as recommended** (2026-11-23) | ADR-0400 |
| D12 | MCP exposure | **Reuse the existing tools with the family as `target`; `flash_lte` accepts any modem target; new `write_pib` with `confirm: true` and Erase + Uicr consent** / same but no `write_pib` over MCP / separate `nordic_*` tools | **as recommended** (2026-11-23) | ADR-0401 |
| D13 | Where is the device in the GUI and for whom? | **"Nordic chip" in Add device's profile picker with a "Chip family" picker, in every mode — as plan 0039's "STM32 chip", which is not mode-gated, and ADR-0359 does not simplify pages other than Settings** / Advanced and Expert only (then "STM32 chip" should follow) / CLI only (no GUI) | **as recommended** (2026-11-23) | ADR-0402 |
| D14 | nRF91 PIB write in the GUI | **Expert mode: Maintenance › Write product information… (form view, confirmation)** / CLI and MCP only | **as recommended** (2026-11-23) | ADR-0402 |
| D15 | Minor defaults | **(a) `erase` without `--all` = code only on every family, also nRF91 (py-hardwario `device`); (b) `flash` accepts a CHESTER catalog ID (parity); (c) `modem-flash` = modem zip only; (d) `console --device NAME` accepted, must be a J-Link name of the family's parts; (e) no `--mcp*` console options (as `chester app console`); (f) automatic J-Link speed; (g) `hashPrefixIsLog = false`** / any item changed individually | **as recommended** (2026-11-23) | ADR-0403 |
| D16 | `chester app pib write` and `chester app uicr write` (same audit) | **A separate plan (next free number) right after step 1, reusing this plan's PIB encoder and write operation** — it needs its own decisions: the hw-variant check against `production.hardwario.com/api/v1/product/family/chester` (py-hardwario `chester/cli/validate.py:34-53`) and the full UICR erase on nRF52840 (`chester/nrfjprog.py:28`), which also wipes NFCPINS / REGOUT0 / APPROTECT and collides with ADR-0036 / include here as step 1c / later than 2.0.0 | **as recommended** (2026-11-23) | ADR-0404 |
| D17 | Hardware for verification | **User provides: CHESTER (nRF52840 + nRF9151) for step 1, plus one nRF52 DK with another part (nRF52832 or nRF52833) and, if available, an nRF9160 / nRF9161 board; for step 2 an nRF5340 DK, an nRF54L15 DK, an nRF51 DK — each family ships only after its Phase 0** / step 1 tested on CHESTER only (other nRF52 parts unverified in the release) | **as recommended** (2026-11-23) | ADR-0397 |
| D18 | Monitor additions to py-hardwario's `device` tree (beyond `recover`, D8) | **Add `command`, the target operations (`status`, `halt`, `go`, `regs`, `zones`, `mem read/write`, `flash-write`) and `nrf91 uicr read`, as `chester app` has them (same code, CLI rule "every backend feature gets its CLI command")** / exact py-hardwario tree only (plus `recover`) | **as recommended** (2026-11-23) | ADR-0396 |

## Implementation steps

### Phase 0 — HIL spike, step 1 (J-Link Commander scripts + throw-away tests; notes only, nothing committed but notes)

- [ ] P0.1 nRF52 DK with a non-840 part: FICR INFO.PART / VARIANT / INFO.FLASH; connect with `nRF52840_xxAA`, then
      reconnect with the exact name; flash + verify a sample `.hex`; `eraseCode` with the `0xFF` fill; nRF52832 xxAA vs
      xxAB distinction.
- [ ] P0.2 nRF91: the value at `0x00FF0140` (and `0x00FF020C`) on nRF9151, nRF9160 and, if available, nRF9161 (A9).
- [ ] P0.3 nRF91 PIB write on a disposable board: recover → disable image → 128 B through the loader at
      `0x00FF8108` → read back → reset → still debuggable (A10). Compare with a PIB written by py-hardwario (dump).
- [ ] P0.4 Hardened APPROTECT (A7, A8, A11): `erase --all` on an nRF52840 rev 3 (hardened), on an older nRF52 revision
      (not hardened: the word must not be written) and on an nRF9151, with and without the UICR debug-open word; is the chip reachable after a power cycle with no firmware? Compare with
      `hardwario device nrf52 erase --all` (does the nrfjprog DLL write UICR APPROTECT?).
- [ ] P0.5 RTT on a plain Zephyr sample (no HARDWARIO `Logger`): buffer names and indexes; index fallback.

### Phase A — backend (step 1)

**Order changed (user, 2026-11-23: "Start backend now"):** A1–A4 need no hardware and were implemented **before**
Phase 0. Everything that depends on a Phase 0 result stays open: the nRF52832 xxAA / xxAB distinction (P0.1), the
nRF9161 / nRF9131 FICR values (P0.2, A9), the UICR debug-open write (A5, P0.4), the PIB write (A6–A7, P0.3) and every
step-2 family (A1–A6).

- [x] A1 Profile model: `ChipPart::flash/ram`, `flashOf/ramOf` and the switch of every consumer listed in Design,
      `modemFirmware`, `supported`, `ChipPart::uicrDebugOpen` with the revision table, `ChipFamily`
      identification / recover kinds; profile invariants test (every `nrf` part unique, ranges inside the target's,
      no target id with `-`).
      Implementation notes: `WorkflowContext::part` holds the part `identifyTarget()` found. Switched to the part's
      range: `runErase` (`eraseCode(flashOf(...))`), `runFlash` (new `checkImageFitsPart()` after the identify, before
      the halt: "The image needs 600 KiB but the nRF52833 has 512 KiB of flash."), `runWriteMemory`
      (`checkMemoryWrite(..., part)` again after the identify), `runWriteFlash` (through `runFlash`),
      `ApplicationBackup::rangeOf(target, part)` (the LTE update keeps the part its app connector check reported),
      and inside `checkFlashWrite` / `checkMemoryWrite` / the STM32 flash check (optional `part` argument). Kept on
      the family range on purpose (pre-checks before the identify, ADR-0160): `DeviceSession::writeMemory` /
      `writeFlash`, CLI `target_commands.cpp` (`mem write`, `flash-write`), MCP `target_tools.cpp` (`write_memory`,
      `write_flash`), the STM32 `.flash.start` defaults (one part per target). **Not switchable without an identify:**
      the RTT search range of the console attach and of Diagnose (`session_worker.cpp`, `target.ram`); a console
      connects with the family's J-Link name and never identifies, so it searches the largest part's RAM — marked
      `target-range-ok` and to be checked in P0.1 / P0.5 on a smaller part. The CMake test `target_memory_check`
      (with `target_memory_check_detects` over a fixture) fails on any other `.flash` / `.ram` read in
      `libs/device/src`. `uicrDebugOpen`: `{address, value, mask, hardenedWhen}`; nRF52 `0x10001208` PALL `0x5A` under
      `0xFF` with the MDK `nrf52_configuration_249()` table (FICR `0x10000130` value per part, revisions listed as not
      hardened), nRF9151 `0x00FF8000 = 0x50FA50FA` always; `hasHardenedApProtect()` interprets it; nothing writes it
      yet (A5). `modemFirmware` is data only (consumers switch in A8). `ChipIdentification` / `RecoverKind` are data
      only (no code reads them in step 1). D3 applies to every Nordic target: a FICR part of the target's own family
      that it does not list is `target.unknown_part` (also CHESTER, where it was `target.wrong_family`; no test pinned
      the old code).
- [x] A2 `nordic_families.h` shared with CHESTER; profile `nrf` with all six targets (`nrf52`, `nrf91` supported);
      registration; tests.
      Implementation notes: `nordic_families.h` holds the nRF52 / nRF91 `ChipFamily`, the Nordic peripheral ranges
      and the NVMC / FPB / SCS write-denied lists (moved from `chester.cpp`, values unchanged), and name-only families
      for nRF51 / nRF53 / nRF54H / nRF54L. `profiles/nrf.cpp`: targets `nrf52`, `nrf91` (shipped, first: the
      console target is `nrf52`), then `nrf51`, `nrf53`, `nrf54h`, `nrf54l` with `supported = false` (no parts, no
      J-Link name, no memory, no console). nRF52 parts (largest first): 0x52840, 0x52833, 0x52820, 0x52811, 0x52810,
      0x52805 with flash / RAM from the MDK's `<part>_memory.h`; **0x52832 left out** (xxAA / xxAB, P0.1). nRF91
      parts: 0x9120 (nRF9151), 0x9160 (nRF9160); **nRF9161 / nRF9131 left out** (A9). UICR, PIB offset, recover image,
      RAM, peripherals and write-denied ranges as the CHESTER `app` / `lte` targets (the plan names no other values;
      for `nrf52` this means the PIB range UICR + `0x80` is protected from images as on CHESTER). `programmerConfigFor`
      skips unsupported families, `targetOfChip` never matches them, `DeviceSession` refuses them on `open()` and
      for an operation (`target.family_not_supported`). Illustration slot `nrf-swd-cable` (placeholder SVG in LFS,
      listed in `WizardViewModel::illustrationSlots()`, needed by the wizard illustration tests once the profile is
      registered).
- [x] A3 `target.unknown_part`, `target.family_not_supported` (EN texts, categories, exit codes).
      Implementation notes: both category Target (exit code 6); default texts in `error.cpp`; the device layer
      builds the specific texts (`unknownPart()` in `flash_workflows.cpp` with the part, `familyNotSupportedError()`
      in `profile.cpp` with the family); anchors in all five `docs/<lang>/troubleshooting.md` (required by
      `DocsAnchors.EveryErrorIdHasAnAnchorInEveryLanguage`); translations cs / de / pl / sk.
- [x] A4 RTT index fallback (D7) on the fake J-Link; CHESTER unchanged.
      Implementation notes: `RttNames` gained `terminalIndexFallback = 0` / `loggerIndexFallback = 1` as designed;
      the per-target values are the new `TargetProfile::rttTerminalIndexFallback` / `rttLoggerIndexFallback` (generic
      families 0 / 1, CHESTER nullopt; the session worker builds `RttNames` from them). The logger fallback never takes
      the terminal's buffer; a zero-sized fallback buffer restarts the search as a stale block. Diagnose still lists
      the configured names in its "RTT buffers" step.
- [ ] A5 UICR debug-open write after erase-all / recover (D9) per Phase 0 result.
- [ ] A6 `encodePib`, `validatePibFields`, `generateClaimToken`; round-trip tests with py-hardwario fixtures.
- [ ] A7 `OperationKind::WritePib` workflow; fake J-Link tests (recover → image → PIB → read back; failures in each
      step).
- [ ] A8 Modem update keyed on `modemFirmware`, not on the id `lte` (CLI, GUI, MCP call sites).

### Phase B — CLI (step 1)

- [ ] B1 `hwio device <family>` groups (all six registered; unsupported families → `target.family_not_supported`);
      flash / erase / reset / recover / console / command / target operations; end-to-end tests on the fake J-Link
      (fake scenario with an nRF52832 and an nRF9160 part).
- [ ] B2 `device nrf91 modem-flash`, `pib read`, `pib write` (prompts in a TTY, `--yes`, `--json`); e2e tests.
- [ ] B3 CLI compatibility snapshot (plan 0017) extended with the `device` tree.

### Phase C — MCP (step 1)

- [ ] C1 Existing tools on `nrf` targets; `flash_lte` with modem targets; `write_pib` (schema, consent Erase + Uicr,
      `confirm: true`); tests; `plan/0004-mcp.md` table.

### Phase D — GUI (step 1)

- [ ] D1 Add device: profile "Nordic chip", "Chip family" picker, mode gating (D13).
- [ ] D2 Flash page: Nordic firmware card, modem card on `modemFirmware` targets, wrong family / unknown part states
      with **Use <family>**.
- [ ] D3 Maintenance from target data; Write product information view (Expert, D14); Device info PIB for nrf91.
- [ ] D4 Qt Quick tests; screenshots with the fake J-Link kit.

### Phase E — docs and translations (step 1)

- [ ] E1 `update_translations`; cs, de, pl, sk entries (0 unfinished); glossary terms ("chip family", "product
      information").
- [ ] E2 Docs page "Flashing Nordic chips" (5 languages, plan 0029 structure) incl. the hardened-APPROTECT note and
      the py-hardwario migration notes; `plan/0006-cli.md` deviations.

### Phase F — HIL (step 1)

- [ ] F1 CHESTER app MCU as `device nrf52`: flash, erase, erase --all, reset, console, recover (GUI + CLI).
- [ ] F2 nRF52 DK part (P0.1 board): the same; wrong family (DK as `nrf91`) → **Use nRF52**.
- [ ] F3 CHESTER LTE MCU as `device nrf91`: flash, modem-flash, pib read, pib write (disposable board), console.
- [ ] F4 Windows and macOS: one flash + console each (manual).

### Step 2 — per family, each its own Phase 0 → backend data → CLI/GUI/MCP enablement → HIL

- [ ] S2.1 nRF53 application core (A1–A3; D6) — nRF5340 DK.
- [ ] S2.2 nRF54L (A1, A4; RRAMC `writeDenied`) — nRF54L15 DK.
- [ ] S2.3 nRF51 (A5; own identification and unlock) — nRF51 DK.
- [ ] S2.4 nRF54H — only by a new plan if HARDWARIO needs it (A6).

## Tests and verification

- Unit: profile invariants; `flashOf` / `ramOf`; `identifyTarget` with unknown part / wrong family / exact-part
  reconnect; RTT index fallback; PIB encode / validate / round trip; WritePib workflow on the fake `IJLinkApi`.
- CLI end-to-end on the fake J-Link library (new scenario parts), incl. `--json`, exit codes, prompts off-TTY.
- MCP tool tests (schema, consent, `confirm`); Qt Quick tests (picker, cards, PIB form, error states).
- ASan + UBSan, TSan, clang-tidy, clang-format, qmllint, `check_translations` (CI).
- HIL Phase F; manual checks on Windows and macOS.

## Risks and open points

- Plan 0039 is not merged; this plan's model changes assume its `ChipPart` / picker / `changeTarget`. If 0039 changes,
  this plan is updated before approval.
- Hardened APPROTECT (A7): without firmware that opens the port, a recovered nRF52840 rev 3 / nRF5340 / nRF91x1 may be
  unreachable after a power cycle until the next recover. D9 mitigates; the docs say it plainly.
- `pib write` erases the application (py-hardwario behaviour). The confirmation and the docs must say so; production
  scripts need `--yes`.
- The FICR part values for nRF9161 / nRF9131 at the address Monitor reads (A9) are not known; until measured these
  parts are not in the list (→ `target.unknown_part`).
- J-Link device names were checked against J-Link **9.84** only; ADR-0029's minimum is 8.00. Older 8.x versions may
  lack some names (e.g. the nRF54L variants); a missing name fails the connect with the library's error text. Phase 0
  also runs on the oldest 8.x available, or the docs name a higher minimum for these families.
- **Existing code (outside this plan's scope, found by this audit):** the CHESTER `lte` target reads FICR at
  `0x00FF0140` and expects `0x9120` for the nRF9151. In the nrfx MDK 8.76.1, `0x00FF0140` is SIPINFO.PARTNO on the
  nRF9160 (values `0x9151` etc.) and the nRF9120 die has no register there (INFO.PART at `0x00FF020C`, value
  `0x9120`). It works if CHESTER really answers `0x9120` at `0x00FF0140`, but plan 0003's Phase 0 items are unticked.
  P0.2 settles it; a wrong value would also affect CHESTER and goes to `open-questions.md` if confirmed.
- Step 2 families depend on boards the user has; without them they stay `target.family_not_supported`, which is a
  visible gap against py-hardwario's (mostly untested) generated commands.
- 2.0.0 already carries 0039 / 0040 / 0041 / 0044; step 1 adds a CLI group, a profile, one operation and GUI cards.

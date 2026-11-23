# 0041 — STICKER over NFC: backend, CLI and MCP (`libs/hw/pcsc`, `libs/crypto`, `libs/sticker`, `hwio sticker …`)

- **Status:** In progress (implementation started 2026-11-06; approved 2026-11-06 by Matej Strnad)
- **Milestone:** STICKER NFC (plan 1 of 3, ADR-0349; followed by [0042](0042-sticker-nfc-gui-core.md) and
  [0043](0043-sticker-nfc-gui-tools.md))
- **Author:** Matej Strnad (with Claude), 2026-11-06
- **Related ADRs:** ADR-0340–ADR-0351 (new); ADR-0004, ADR-0006, ADR-0007, ADR-0010, ADR-0022, ADR-0024, ADR-0026,
  ADR-0027, ADR-0028, ADR-0031, ADR-0032, ADR-0038, ADR-0053, ADR-0087, ADR-0098, ADR-0101, ADR-0127, ADR-0153
- **Depends on:** `main` @ 1f65fbc. Numbering continues after plans 0039/0040 and ADR-0274–0281 on branch
  `strnad/plan-stm32-flashing`.

## Context

The user asked to flash a HARDWARIO STICKER over NFC with an ACS ACR1552 reader. STICKER firmware has no bootloader and
no NFC update path (ADR-0340), so the feature is **NFC configuration**, with the functions of the HARDWARIO Manager
mobile app (`~/src/manager`, Flutter).

References (protocol truth, in this order):
1. Firmware `hardwario/sticker-firmware` v2.0.0 (`df27e86`): `app/src/app_nfc.c` (mailbox, crypto, timings
   1456–1469, poll loop 1543–1860), `app/src/app_cmd.c`, `app/src/app_config.proto`, `app/src/app_config.yml`,
   `doc/version 2.0.md` §13, §18, §19, §35, `tests/nfc_crypto/src/main.c` (golden vectors).
2. Manager app: `docs/mailbox.md` (protocol guide, §4.4 vectors), `docs/mailbox-app-status.md` (hardware findings),
   `lib/core/nfc/st25dv_mailbox.dart` (ISO 15693 driver), `lib/features/sticker/data/nfc/sticker_cipher.dart`,
   `sticker_mailbox_session.dart`, `mailbox_sticker_transceiver.dart`, `sticker_comms.dart`,
   `sticker_config_reader.dart`, `domain/inventory/sticker_inventory_csv.dart`, `domain/export/*`,
   tests `test/features/sticker/data/nfc/sticker_mailbox_test.dart` (fake ST25DV + 18 behaviour tests).
   The Manager's `.proto` is byte-identical to the firmware's v2.0.0 copy.
3. The old 1.3-era formats in `sticker-central` and early `sticker-configuration` are **not** references.

There is no STICKER, NFC or PC/SC code in Monitor today.

## Goals / Non-goals

**Goals**
1. `libs/hw/pcsc`: runtime-loaded PC/SC, reader enumeration and tag presence, ISO 15693 transparent exchange, RF-field
   cycle, per-reader worker thread, fake backend for tests (ADR-0341).
2. `libs/crypto`: AES-128-CCM over runtime-loaded OpenSSL 3 libcrypto (ADR-0342).
3. `libs/sticker`: ST25DV mailbox driver, channel framing, CCM envelope with counter bookkeeping, protobuf codec
   (ADR-0343), mailbox session state machine (bootstrap, exchange, retries, paging, reboot window), all 25 commands,
   key CSV store (ADR-0344), config/template/batch/history file formats (ADR-0350), FW 1.4 detection.
4. `libs/device`: STICKER profile with `NfcProfile`, `NfcKey`, `StickerSession` (ADR-0345).
5. CLI `hwio nfc …` and `hwio sticker …` (ADR-0346); MCP read-only tools (ADR-0347); Doctor / setup check for PC/SC
   and libcrypto.
6. Packaging: OpenSSL 3 libcrypto bundled on Windows and macOS (ADR-0342).
7. Every error an `hwio::Error` with texts in en, cs, de, pl, sk; every buffer and queue bounded.

**Non-goals**
- Flashing STICKER (over NFC or J-Link), FW 1.4 NDEF protocol, ATELOS claiming / vault, offline configuration of a
  powered-off unit, QR codes (ADR-0340, ADR-0350).
- GUI (plans 0042, 0043).
- Readers other than PC/SC (e.g. PN532 over UART, libnfc).

## User experience

CLI only in this plan; GUI in 0042/0043. Human output is short and plain; `--json` uses the ADR-0026 envelope.

Typical session:
```
$ hwio nfc readers
ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR673-000211) 00 00   tag present
$ hwio sticker info --keys ~/stickers.csv
Serial        2162165139  (Front door)
Firmware      2.0.0   config version 4
Status        claim-active, radio-link-down
...
$ hwio sticker config set lorawan.lrw_region=EU868 application.interval_report=900 --save --keys ~/stickers.csv
Changed 2 settings. Saved; the device restarts.
```

Key error texts (English source, translated in the backend; CLI English):

| Code | Message | Cause | Suggestion |
|---|---|---|---|
| `dependency.pcsc_not_found` | The smart-card service (PC/SC) is not available. | On Linux pcscd or libpcsclite is not installed or not running. | Install pcscd and libccid, then reconnect the reader. Run `hwio doctor`. |
| `nfc.no_reader` | No NFC reader is connected. | No PC/SC reader was found, or the reader has no access rights. | Connect the reader. On Linux re-plug it after installing libccid. |
| `nfc.reader_unsupported` | This NFC reader cannot talk to STICKER. | The reader does not support raw ISO 15693 commands. | Use an ACS ACR1552 or another reader with PC/SC transparent ISO 15693 support. |
| `nfc.no_tag` | No STICKER on the reader. | No tag was detected within the wait time. | Place the STICKER flat on the reader, NFC antenna side down. |
| `nfc.tag_lost` | The STICKER was moved away from the reader. | The tag left the field during a command. | Keep it on the reader and try again. |
| `sticker.no_power` | The STICKER does not respond. | The battery is missing or empty, or the device is still starting. | Check the battery and keep the STICKER on the reader for a few seconds. |
| `sticker.legacy_firmware` | This STICKER runs firmware 1.4 or has a faulty NFC mailbox. | The NFC mailbox cannot be enabled. | Update the firmware over J-Link, or configure it with the HARDWARIO Manager app on Android. |
| `sticker.unsupported_config_version` | This STICKER firmware is not supported. | Configuration version N; Monitor supports 4. | Update HARDWARIO Monitor. |
| `sticker.unknown_device` | No key for STICKER SERIAL. | The serial is not in the key file. | Choose the key file that contains this device. |
| `sticker.rejected` | The STICKER rejected the command. | Wrong secret key or vendor token, or an old message counter. | Check that the key file is current. |
| `sticker.no_reply` | The STICKER did not answer. | The reply was lost, or the device ignored a message it could not authenticate. | Try again. If it repeats, check the key. |
| `sticker.device_error` | The STICKER reported an error: DETAIL. | The firmware returned `Error{code, detail}`. | Depends on code (NOT_READY, OUT_OF_RANGE, BAD_REQUEST …). |
| `sticker.keys_file_invalid` | The key file could not be used. | Line N: reason. | Fix the file; the format is serial,name,secret_key,vendor_key,tags. |
| `sticker.keys_write_failed` | The new key could not be saved to the key file. | I/O error. The command was **not** sent. | Make the file writable and try again. |
| `sticker.outcome_unknown` | It is not known whether the command was carried out. | The device restarted or the reply was lost after a restarting command. | Read the device info to check. |
| `dependency.crypto_not_found` | The encryption library is missing. | libcrypto 3 could not be loaded. | Reinstall HARDWARIO Monitor (Windows/macOS) or install OpenSSL 3 (Linux). |

## CLI

New groups (ADR-0346), registered in `app/cli/src/cli_app.cpp` via `registerNfcCommands` and
`registerStickerCommands` (`app/cli/src/nfc_commands.{h,cpp}`, `sticker_commands.{h,cpp}`).

| Command | Does | Destructive |
|---|---|---|
| `hwio nfc readers` | List readers, tag presence, quirk profile | |
| `hwio nfc console` | Raw frames (hex) to the tag; lock commands refused (ADR-0351) | (writes possible) |
| `hwio sticker basic-info` | Plain channel `get_basic_info` (no key needed) | |
| `hwio sticker claim-info` | Plain channel `get_claim_info` | |
| `hwio sticker info` | Paged `get_info` | |
| `hwio sticker radio-state` | Paged `get_radio_state` | |
| `hwio sticker config get [--section S] [--out FILE]` | Paged `get_config`; FILE in Manager format | |
| `hwio sticker config set KEY=VALUE… [--from FILE] [--save]` | Changed fields only, split across `set_param` frames, `save` on the last | yes with `--save` |
| `hwio sticker param get` | Paged `get_param` | |
| `hwio sticker history [--out FILE.csv] [--max-pages N]` | `req_history_page` cursor | |
| `hwio sticker w1 scan` / `w1 assign SLOT ROM` / `w1 clear SLOT` | `w1_scan`, slot `set_param` | assign/clear |
| `hwio sticker lrw-keys [--out FILE]` | LoRaWAN key fields from `get_config` (JSON/CSV/text) | |
| `hwio sticker command NAME` | `sample`, `clock-sync`, `join`, `buzzer`, `save`, `reboot`, `reset-counters`, `calibration`, `device-reset`, `lrw-reset`, `factory-reset` | the last seven |
| `hwio sticker set-key` | New random key → CSV → `set_secret_key` (owner channel) | yes |
| `hwio sticker vendor-reset` | New random key → CSV → `vendor_reset` (vendor channel) | yes |
| `hwio sticker claim-active [--token HEX]` | Re-arm claim window / write claim code (ADR-0351) | yes |
| `hwio sticker template list|show|save|apply|import|export|delete` | Templates as files (ADR-0350) | apply |
| `hwio sticker batch scan [--out FILE] [--format json|csv]` | Read config of many tags in turn until Ctrl+C | |

Common options: `--reader NAME`, `--keys FILE` (or `$HWIO_STICKER_KEYS`), `--serial N`, `--wait SECONDS` (default 25),
`--yes`, `--json`. Exit codes from the error category (ADR-0024). `hwio doctor` gains the `nfc` checks.

## Design

### Module layout (all static libraries, ADR-0022)

```
libs/hw/pcsc      QtCore. IPcscApi (typed C view), PcscLibrary (dlopen, own declarations in src/pcsc_abi.h),
                  ReaderMonitor (SCardGetStatusChange), ReaderWorker (one jthread per reader),
                  Iso15693Link (transparent session), ReaderQuirks, fake/ (HWIO_TEST_OVERRIDES only)
libs/crypto       QtCore. CryptoLibrary (dlopen libcrypto 3, own EVP declarations), AesCcm, SecretKey
libs/sticker      QtCore. St25dvMailbox, ChannelFrame, WireCodec (CCM envelope + counters), proto/ (hand codec),
                  MailboxSession, StickerClient (typed commands), KeyStore (CSV), formats/ (config, template,
                  batch, history, lrw-keys), ConfigModel (settings schema from app_config.yml v2.0.0)
libs/device       NfcProfile in profile.h, profiles/sticker.cpp, NfcKey in session_key.h, StickerSession
libs/diag         checks: pcsc_service, nfc_reader_access (Linux udev), crypto_library
libs/mcp_tools    src/tools/sticker_tools.cpp
app/cli           nfc_commands, sticker_commands
```

Dependency direction: `sticker` → `hw/pcsc`, `crypto`, `core`; `device` → `sticker`; CLI/MCP → `device`.
`libs/sticker` never includes PC/SC types; it talks to an `ITagLink` (below), so it is testable with a pure fake.

### PC/SC adapter (`libs/hw/pcsc`, ADR-0341)

```cpp
namespace hwio::hw::pcsc {
struct ReaderInfo { std::string name; bool tagPresent; std::vector<std::byte> atr; QuirkId quirks; };

class IPcscApi { // thin typed view, one implementation calls the runtime-loaded library
public:
    virtual ~IPcscApi() = default;
    [[nodiscard]] virtual std::expected<Context, Error> establish() = 0;
    [[nodiscard]] virtual std::expected<std::vector<std::string>, Error> listReaders(Context&) = 0;
    [[nodiscard]] virtual std::expected<StatusChange, Error> waitStatusChange(Context&, std::span<ReaderState>, std::chrono::milliseconds) = 0;
    [[nodiscard]] virtual std::expected<Card, Error> connect(Context&, std::string_view reader) = 0; // SCARD_SHARE_EXCLUSIVE, T=1|RAW
    [[nodiscard]] virtual std::expected<std::size_t, Error> transmit(Card&, std::span<const std::byte> apdu, std::span<std::byte> out) = 0;
    [[nodiscard]] virtual std::expected<std::size_t, Error> control(Card&, std::uint32_t code, std::span<const std::byte> in, std::span<std::byte> out) = 0;
    virtual void disconnect(Card&, Disposition) noexcept = 0; // RAII types call this
    virtual void cancel(Context&) noexcept = 0;               // the only cross-thread call
};

class ITagLink { // what libs/sticker needs; implemented by Iso15693Link and by test fakes
public:
    virtual ~ITagLink() = default;
    // One raw ISO 15693 request frame (flags, command, [mfg], params) → response frame (flags, data), no CRC.
    [[nodiscard]] virtual std::expected<std::vector<std::byte>, Error> transceive(std::span<const std::byte> frame, std::chrono::milliseconds timeout) = 0;
    [[nodiscard]] virtual std::expected<void, Error> cycleField(std::chrono::milliseconds off) = 0; // ≈300 ms
    [[nodiscard]] virtual std::expected<TagId, Error> tagId() = 0;  // UID (log only)
};
}
```

- Library lookup: Windows `winscard.dll`, macOS `/System/Library/Frameworks/PCSC.framework/PCSC`, Linux
  `libpcsclite.so.1`. Override `$HWIO_PCSC_LIBRARY` in test builds only. `SCARD_E_NO_SERVICE` /
  `SCARD_E_NO_READERS_AVAILABLE` map to `dependency.pcsc_not_found` / `nfc.no_reader`.
- `Iso15693Link`: PC/SC 2.02 Part 3 transparent exchange (`FF C2 00 00` manage session: start, switch protocol to
  ISO 15693 with high data rate, transmit/receive data object, end; RF on/off data objects for `cycleField`). The
  `ReaderQuirks` table (by reader-name prefix) can substitute a reader's own pseudo-APDU or escape (`SCardControl`)
  path. The ACR1552 needs no quirk entry (feasibility record below).

#### Feasibility record (step 1, 2026-11-06, Linux, pcsc-lite 2.4.1, libccid 1.7.1, ACR1552 1S `RR673-000211`)

Throwaway Python/ctypes probe against `libpcsclite.so.1` (not committed). STICKER serial 2162165630, FW 2.0.0
(flashed for the test).

| Step | APDU | Response |
|---|---|---|
| connect | `SCardConnect` exclusive, T0\|T1 → T=1; ATR `3B 8F 80 01 80 4F 0C A0 00 00 03 06 0B 00 13 00 00 00 00 70` (PC/SC Part 3, standard 0x0B ISO 15693) | — |
| UID (log only) | `FF CA 00 00 00` | `D5 DE 5F 92 67 25 02 E0 90 00` (LSB first, `E0 02` = ST) |
| start transparent session | `FF C2 00 00 02 81 00` | `C0 03 00 90 00 90 00` |
| switch protocol ISO 15693 | `FF C2 00 02 04 8F 02 02 00` | `C0 03 00 90 00 8F 02 90 00 90 00` |
| transceive (example `AD` ptr 0x02) | `FF C2 00 01 06 95 04 02 AD 02 02` | `C0 03 00 90 00 92 01 00 96 02 00 00 97 02 00 0C 90 00` |
| RF off / RF on | `FF C2 00 00 02 83 00` / `… 84 00` | `C0 03 00 90 00 90 00` |
| end session | `FF C2 00 00 02 82 00` | `C0 03 00 90 00 90 00` |

- Transceive: data object `95 len <ISO 15693 frame without CRC>`; the reader adds and checks the CRC. Response
  objects: `C0 03 <status 3 B>` (success `00 90 00`), `92` and `96` (reader status), `97 len <tag response without
  CRC>`; the APDU ends `90 00`. `Iso15693Link` must parse the BER-TLV objects, not fixed offsets.
- Mailbox round trip: `AE 0D 01` → MB_EN; `AA 05 03 08 01 F2 01 00` (plain `get_basic_info`); `MB_CTRL_Dyn` read
  `0x85` (MB_EN, RF_PUT, bit 7 RF current msg) then `0x43` (MB_EN, HOST_PUT, bit 6 host current msg) after
  **30–106 ms**; `AB` → `0x11` (18 B); `AC 00 11` → `03 01 08 01 52 0C 08 FE 8E 80 87 08 10 06 18 04 20 02` =
  `BasicInfo{serial 2162165630, nonce_counter 6, config_version 4, fw 2.0.0}`; `AE 0D 00` at the end.
- **Transient tag error `01 0F`** on `AB`, `AC` and `AE` in about 1 of 5 commands while the firmware is touching the
  chip over I²C; one retry always succeeded. The 6 × 4 ms retry of every RF command is mandatory.
- **Error `01 10` on every `AE 0D 01`** (with occasional `0F`) on the same unit before it was flashed with 2.0.0: MB_EN
  is refused when the static `MB_MODE` is 0. This is the `sticker.legacy_firmware` signal (read `A0 0D` for the
  diagnostics detail).
- Field cycle: after RF off 300 ms / RF on inside the session the tag answers `AD 02` after 10 ms
  (`EH_CTRL_Dyn = 0x0C`, VCC_ON and FIELD_ON) and PC/SC keeps reporting the card present; `SCardReconnect(…,
  SCARD_UNPOWER_CARD)` followed by a new session also works. `cycleField` uses the RF off/on data objects; reconnect
  with unpower is the fallback.
- Not reproduced but seen twice: after RF off/on + end session at the end of a failed run, PC/SC reported "card
  removed" while the STICKER stayed on the reader, until it was re-detected later. HIL case (step 17): repeated field
  cycles must not lose the tag; if they do, `ReaderWorker` waits for re-detection (≤ 3 s) before reporting
  `nfc.tag_lost`.
- `ReaderMonitor` runs on its own owned `jthread`, waits on `SCardGetStatusChange` (incl. `\\?PnP?\Notification`),
  publishes reader list and tag presence through a bounded `EventChannel` (max 64 pending events, oldest dropped,
  counted).
- `ReaderWorker`: one per reader with an open session, owns the `SCARDHANDLE`; commands posted through a
  `BoundedQueue` (capacity 16; full → `internal.queue_full`). Stop: request stop, `SCardCancel`, join with the
  ADR-0130 warning timeout.
- Frame limits: request ≤ 260 B, response ≤ 260 B; anything larger is `internal.unexpected`.

### Crypto (`libs/crypto`, ADR-0342)

```cpp
namespace hwio::crypto {
class SecretKey { // 16 B, zeroised in the destructor, not copyable implicitly (explicit clone()), no formatter
public:
    [[nodiscard]] static std::expected<SecretKey, Error> fromHex(std::string_view);
    [[nodiscard]] static SecretKey random(); // QRandomGenerator::system()
    [[nodiscard]] std::string toHexForStorage() const; // used only by KeyStore when writing the CSV
    [[nodiscard]] bool isZero() const noexcept;
};
[[nodiscard]] std::expected<std::vector<std::byte>, Error> aesCcmSeal(const SecretKey&, std::span<const std::byte, 9> nonce,
        std::span<const std::byte> aad, std::span<const std::byte> plaintext);   // returns ct ‖ tag16
[[nodiscard]] std::expected<std::vector<std::byte>, Error> aesCcmOpen(const SecretKey&, std::span<const std::byte, 9> nonce,
        std::span<const std::byte> aad, std::span<const std::byte> ctAndTag);    // crypto.auth_failed on bad tag
}
```

Implementation: `EVP_aes_128_ccm`, `EVP_CTRL_AEAD_SET_IVLEN` 9, `SET_TAG` 16, length set before AAD. libcrypto loaded
once per process (stateless, thread-safe in OpenSSL 3) by `CryptoLibrary`, version ≥ 3.0 checked via
`OpenSSL_version_num`.

### ST25DV mailbox driver (`St25dvMailbox`)

Frames: non-addressed, flags `0x02`, `[0x02, cmd, 0x02(mfg), params…]`. Registers: `EH_CTRL_Dyn` ptr `0x02`
(FIELD_ON `0x04`, VCC_ON `0x08`); `MB_CTRL_Dyn` ptr `0x0D` (MB_EN `0x01`, HOST_PUT `0x02`, RF_PUT `0x04`,
HOST_MISS `0x10`, RF_MISS `0x20`). Response: empty or `resp[0] & 0x01` → tag error `resp[1]`.

| Operation | Frame | Behaviour (from `st25dv_mailbox.dart`) |
|---|---|---|
| every RF command | — | up to 6 attempts, 4 ms apart; last error returned |
| `waitPower` | `AD 02` | poll every 50 ms up to 1.5 s until VCC_ON; read errors ignored |
| `enable` | `AE 0D 01` + `AD 0D` | every 50 ms up to 1.5 s until MB_EN = 1 |
| `disable` | `AE 0D 00` | at session end (LED result shows at once) |
| `write` | `AA <len-1> data` | 1..256 B |
| `readLength` | `AB` | → len-1 |
| `read` | `AC <off> <n-1>` | chunks ≤ 200 B; reading the last byte clears HOST_PUT |
| `exchange(msg, timeout)` | — | read MB_CTRL; MB_EN=0 → enable or `MailboxUnavailable`; HOST_PUT → read and drop stale reply (counted); RF_PUT → poll 10 ms ≤ 1 s; write; poll `AD 0D` every 10 ms until HOST_PUT → read; MB_EN=0 ∧ RF_PUT=0 → `NoReply` at once (firmware closed the session); deadline → `NoReply` |

### Framing, envelope and counters (`ChannelFrame`, `WireCodec`)

- Message = `[channel][payload]`; `0x01` owner (secret key), `0x02` vendor (vendor token), `0x03` plain.
- Plain: request = `Command` protobuf; reply = `03 01 ‖ Response`.
- Encrypted payload = `serial BE32 ‖ counter BE32 ‖ CCM(plaintext) ‖ tag16`; nonce = `serial ‖ counter ‖ dir`
  (0 request, 1 reply, not transmitted); AAD = the 8 B header; reply reuses the request counter. Request plaintext =
  `Command`; reply plaintext = `0x01 ‖ Response`. Max plaintext 231 B.
- Reply acceptance: channel byte matches; header serial and counter match; CCM opens with dir 1; version byte 1;
  `Response.seq` matches; body type answers the command (`responseAnswersCommand` table).
- Counter bookkeeping per device (in memory, per `StickerSession`): `next = max(next, basic.nonce_counter + 1)`,
  forward only; `commit()` sets `next = used + 1` after an accepted reply; owner channel resends **byte-identical**
  bytes once (firmware one-entry cache); vendor channel never resends. After no reply (non-restarting command):
  `get_basic_info`; `nonce ≥ used` → executed (commit), otherwise rejected. Restarting command without a reply →
  `sticker.outcome_unknown`.
- Separate plain-channel `seq` 1..65535 wrapping; encrypted `seq` per session, wrapping.

### Protobuf codec (ADR-0343)

Hand codec for `Command` (fields 1 seq, 2..32 oneof body), `Response` (1 seq; 2 ack, 3 info, 4 config_dump,
5 history_frame, 6 error, 7 w1_scan, 8 sample, 9 claim_info, 10 basic_info, 14 radio_state; 12 page_index,
13 page_count) and all nested messages of the v2.0.0 `.proto` that these reference. Vendored reference:
`libs/sticker/schema/app_config.proto` + `app_config.yml` with commit `df27e86`. Settings metadata (name, group,
type, range, enum values, NFC-writable flag) is generated **by hand** into `config_schema.cpp` from `app_config.yml`
(75 entries) and checked by a test against the vendored YAML (test-only minimal YAML reader, or a checked-in JSON
conversion produced once and reviewed).

### Mailbox session (`MailboxSession`, `StickerClient`)

States: `Idle → Bootstrapping → Ready ⇄ Exchanging → (RebootWait) → Ready | Ended`.

- Bootstrap: `waitPower` (fail → `sticker.no_power`), `enable` (fail → `sticker.legacy_firmware`), plain
  `get_basic_info` (≤ 2 attempts; no reply → `sticker.legacy_firmware`); check `config_version == 4`; look up keys.
- Reply timeouts (profile `NfcProfile`): 2 s default, 3 s `sample` / `w1_scan`, 4 s `req_history_page`.
- Read-only owner commands: lost reply → retry with fresh seq and counter, ≤ 2; "stream busy" (`NOT_READY` with empty
  detail) → ≤ 4 retries 1.5 s apart; `NOT_READY` with a reason is final; rejected never retried.
- Restarting commands end the session (`settings_save`, `reboot`, `device_reset`, `factory_reset`, `lrw_reset`,
  `enter_calibration`, `set_secret_key`, `claim_active`, `vendor_reset`, `set_param` with `save`). After the Ack:
  `disable`, then **RebootWait**: up to 130 s, cycle the field (300 ms off) and bootstrap again every attempt, 300 ms
  apart; success → Ready with fresh basic info.
- Idle: firmware ends the session after 3 s without an accepted frame; the next exchange simply re-enables MB_EN.
  After 110 s of field-on without a served encrypted reply the session cycles the field proactively (firmware releases
  the tag at 120 s).
- `MailboxUnavailable` mid-session → cycle field, one re-bootstrap within the reboot window; any other link error on a
  reused link → one reacquire.
- Paging: `get_config`, `get_param`, `get_info`, `get_radio_state`, `w1_scan` request page 0, then 1..count−1
  (`page_count` field 13, else `ConfigDump`, else 1), max 32 pages; wrong `page_index` is an error. History: cursor
  `start_ord`/`next_ord`/`has_more`, max 4000 records, CLI `--max-pages` default 400.
- `set_param` splitting: encode changed fields grouped by sub-message; pack greedily into frames ≤ 231 B plaintext;
  `save=true` only on the last frame; `alarms_replace` semantics as in Manager `config_sections.dart`.
- `StickerClient` exposes one typed `[[nodiscard]] std::expected<T, Error>` method per command (25 commands of
  `app_config.yml` 229–356; ids 19, 20, 22 reserved) and runs on the reader worker thread.

### Key CSV (`KeyStore`, ADR-0344)

```cpp
class KeyStore {
public:
    [[nodiscard]] static std::expected<KeyStore, Error> load(const std::filesystem::path&); // ≤16 MiB, ≤100 000 rows
    [[nodiscard]] std::optional<DeviceKeys> find(std::uint32_t serial) const;            // secret, vendor, name, tags
    [[nodiscard]] std::span<const Warning> warnings() const;
    // Writes FILE.bak, FILE.tmp, fsync, rename. Keeps unknown columns and row order; adds previous_secret_key.
    [[nodiscard]] std::expected<void, Error> stageNewSecret(std::uint32_t serial, const crypto::SecretKey& next);
    [[nodiscard]] std::expected<void, Error> commitNewSecret(std::uint32_t serial); // drops previous_secret_key
};
```

`stageNewSecret` before the command, `commitNewSecret` once the device answers with the new key (bootstrap +
encrypted `get_basic_info`-equivalent `get_info` page 0 under the new key). When opening a device whose row has
`previous_secret_key`, the session tries the current key, then the previous one, and tells the user which worked.

### Profile, session, registry (ADR-0345)

`NfcProfile{ tagFamily ST25DV04K, configVersions {4}, timeouts, sessionMax 120 s, idle 3 s, rebootWait 130 s,
fieldCycleOff 300 ms, docsUrl }`; `profiles/sticker.cpp` with no targets. `NfcKey{reader, serial}`. `StickerSession`
(QObject facade in `libs/device`) owns a `ReaderWorker` + `MailboxSession`; `open()` non-blocking; signals
`stateChanged`, `basicInfoChanged`, `operationFinished`. One session per reader at a time (exclusive PC/SC share).

### MCP (ADR-0347)

`libs/mcp_tools/src/tools/sticker_tools.cpp`: `nfc_list_readers`, `sticker_basic_info`, `sticker_info`,
`sticker_config`, `sticker_radio_state`, `sticker_history` (≤ 50 pages per call). Device id `nfc:<reader>/<serial>`.
LoRaWAN key fields (`lrw_nwkkey`, `radio_appkey`, `lrw_nwkskey`, `lrw_appskey`) are replaced by `"<redacted>"`.

### Doctor / setup (`libs/diag`)

- `pcsc_service`: library loads; context establishes (Linux: `pcscd` reachable).
- `nfc_reader_access` (Linux): for CCID readers in `lsusb` terms (sysfs) that PC/SC does not list, report the udev
  re-plug hint (the `LIBUSB_ERROR_ACCESS` case seen on 2026-11-06).
- `crypto_library`: libcrypto 3 loads.

### Packaging (ADR-0342)

`packaging/windows` and `packaging/macos` fetch a pinned OpenSSL 3.x build (version + SHA-256 in the script), copy only
libcrypto next to the executable / into `Contents/Frameworks`, sign it with the app; licence text into the
third-party notices. Linux packages (deb/AppImage) depend on / bundle per the existing Qt policy: deb `Depends:
libssl3 | libssl3t64, pcscd, libccid`; AppImage uses the system libcrypto.

### Threads and bounds summary

| Thread | Owner | Bounded queues |
|---|---|---|
| ReaderMonitor | `NfcService` (CLI/GUI) | events 64 |
| ReaderWorker (per open reader) | `StickerSession` | commands 16 |
| caller (CLI main / GUI) | — | — |

Other limits: frame 256 B, plaintext 231 B, pages 32, history 4000 records, CSV 16 MiB / 100 000 rows, console
history 1000 lines, template ≤ 64 KiB, ≤ 1000 templates.

## Decisions requiring user confirmation

| Question | Options | Decision (by user) | ADR |
|---|---|---|---|
| Flash over NFC? | J-Link profile / NFC configuration / firmware MCUboot first | NFC configuration, Manager-app functions | ADR-0340 |
| Reader support | Generic PC/SC + quirks / ACR1552 only | Generic PC/SC, runtime-loaded | ADR-0341 |
| Crypto | mbedTLS / OpenSSL / nanopb… | OpenSSL 3, shipped on Windows/macOS | ADR-0342 |
| Protobuf | hand codec / nanopb | Hand codec | ADR-0343 |
| Keys | typed / CSV read-only / CSV write-back / keychain | CSV, written back on new key | ADR-0344 |
| MCP | read-only / all with consent / none | Read-only | ADR-0347 |
| GUI entry | third transport / separate page | Third transport "NFC" | ADR-0348 |
| CLI name | `hwio sticker` / `hwio nfc sticker` | `hwio sticker` (+ `hwio nfc`) | ADR-0346 |
| Plans and platforms | 3 plans / 1 / 2; all OS / Linux first | 3 plans; all three OS | ADR-0349 |
| Features | templates+batch, history/W1/LRW keys, vendor changes, debug tools | All four | ADR-0340 |
| Profile and identity | `NfcProfile` block + `NfcKey{reader, serial}` / tag UID | As proposed | ADR-0345 |
| Files | Manager-compatible files, templates in a folder, no QR / templates in settings / add QR | As proposed | ADR-0350 |
| Debug tools | behind "Advanced tools" / always visible / CLI only | As proposed (GUI toggle, CLI `--yes`) | ADR-0351 |
| Old key during a key change | `previous_secret_key` column until confirmed / overwrite only | Keep previous key | ADR-0344 |
| deb dependency on the smart-card stack | Recommends / Depends | `Depends: pcscd, libccid` | — |

## Implementation steps

- [x] 1. **Feasibility on hardware (gate).** Done 2026-11-06 during planning: passed, no ACR1552 quirk needed (see
      the feasibility record in Design → PC/SC adapter). The committed `tools/nfc-probe` below is still to be written
      during implementation as a diagnostic tool. Original step text: Small test-only tool `tools/nfc-probe` (C++, not shipped) using the
      `IPcscApi`: connect to the ACR1552 with a STICKER FW 2.0 on it, run the transparent session, `AD 02`, `AE 0D 01`,
      plain `get_basic_info`. Record the exact APDU bytes, response codes and the RF-off/on method in this plan
      (Design → PC/SC adapter). If transparent exchange is not supported, document the ACR1552 escape path and amend
      ADR-0341. Stop and ask the user if neither works.
- [x] 2. `libs/hw/pcsc`: `pcsc_abi.h`, `PcscLibrary`, `IPcscApi`, RAII `Context`/`Card`, `ReaderMonitor`,
      `ReaderWorker`, `Iso15693Link`, `ReaderQuirks`; GMock `tests/mock_pcsc_api.h`; unit tests.
- [x] 3. `libs/crypto`: `CryptoLibrary`, `SecretKey`, `aesCcmSeal/Open`; tests with firmware `tests/nfc_crypto` and
      Manager §4.4 vectors, tamper and wrong-key cases.
- [x] 4. `libs/sticker` proto codec + vendored schema + field-number check test + `config_schema.cpp`.
- [x] 5. `St25dvMailbox`, `ChannelFrame`, `WireCodec`; fake ST25DV (`libs/sticker/src/fake/fake_st25dv.*`, port of
      the Manager `FakeSt25dv`) and the 18 Manager behaviour tests ported.
- [x] 6. `MailboxSession` + `StickerClient` (all commands, paging, set_param splitting, retries, reboot window, field
      cycling); tests on the fake incl. lost reply, stream busy, wrong key, stale HOST_PUT, reboot, field loss.
- [x] 7. `KeyStore` (CSV parse/write, staging, previous key); port of the 22 Manager CSV tests + atomic-write tests.
- [x] 8. `formats/`: config export/import, templates, batch JSON/CSV, history CSV, LoRaWAN keys, v2 migration notes;
      round-trip tests with Manager-generated sample files (checked in under `tests/data/sticker/`).
- [x] 9. `libs/device`: `NfcProfile`, STICKER profile, `NfcKey` in all `SessionKey` visitors, `StickerSession`.
- [x] 10. Fake PC/SC backend (`HWIO_TEST_OVERRIDES`, `$HWIO_FAKE_NFC_SCENARIO`, scenarios in
      `tests/nfc_scenarios/*.json`: no service, no reader, no tag, sticker ok, legacy, wrong key, reboot, tag lost).
- [x] 11. CLI `nfc_commands`, `sticker_commands`; CLI end-to-end tests on the fake scenarios (human + `--json`).
- [x] 12. MCP `sticker_tools` + tests (redaction, no write tools registered).
- [x] 13. `libs/diag` checks + `hwio doctor` output; Linux udev hint.
- [x] 14. Error codes + texts; `update_translations`; translate cs/de/pl/sk (glossary: add NFC, reader, tag, mailbox,
      secret key, vendor token).
- [ ] 15. Packaging: OpenSSL 3 libcrypto for Windows/macOS; deb dependencies; third-party notices.
- [x] 16. Docs: user docs page "STICKER over NFC" (reader setup per OS, key file format, security note), CLI reference;
      `CLAUDE.md` Commands section (`hwio nfc readers`, `hwio sticker info`, fake scenario).
- [ ] 17. HIL tests (`HWIO_HIL=1`, label `hil`, Linux + ACR1552 + STICKER FW 2.0 + key CSV): basic info, info, config
      read, set non-persistent value + read back, save + reboot window, history page, w1 scan, set-key round trip
      (CSV staged → committed), wrong key → rejected.

## Tests and verification

- Unit (GoogleTest/GMock): PC/SC adapter on `MockPcscApi`; crypto vectors; codec vectors and schema check; mailbox and
  session on the fake ST25DV (all behaviours above); KeyStore incl. crash-between-stage-and-commit; formats round trip.
- CLI end-to-end on fake scenarios; MCP tool tests.
- ASan+UBSan and TSan presets green (reader threads, cancel during wait); clang-tidy zero findings; clang-format;
  `tools/check-includes.sh`; `check_translations` 0 unfinished.
- HIL on Linux with the ACR1552 (step 17).
- Manual: Windows 11 and macOS with the ACR1552 (`hwio nfc readers`, `hwio sticker info`, config set + save);
  installer contains libcrypto and it loads; `hwio doctor` on a Linux box without pcscd shows the guidance.
- Security review: no key bytes in logs, diagnostics zip, crash reports, MCP output or `--json` (only the CSV write
  path ever formats a key).

## Risks and open points

1. ~~ACR1552 transparent ISO 15693 support~~ verified 2026-11-06 (feasibility record). Other readers may still need
   quirk entries (ACS escape commands via `SCardControl`).
2. **Field held continuously**: firmware wakes on field edges and releases after 120 s. RF off/on was proven on the
   ACR1552; the reboot window and idle > 110 s are still to be proven in HIL (step 17), as is the twice-seen
   "card removed" after a cycle.
3. **Counter drift**: counters live in memory per session; another host (phone) in between is handled by re-reading
   `nonce_counter` at each bootstrap (forward-only).
4. **Vendor channel** has no retransmit cache: a lost reply may mean the command ran; the UI reports
   `sticker.outcome_unknown` and the CSV keeps both keys.
5. **Legacy detection ambiguity**: FW 1.4 and a FW 2.0 unit with a broken mailbox look the same; the error text names
   both.
6. **Schema drift**: a firmware `config_version` bump requires a Monitor update (explicit error).
7. **Plaintext key CSV** on disk is the user's responsibility; documented.
8. **OpenSSL shipping** adds a security-update obligation on Windows/macOS.
9. Readers other than the ACR1552 are untested; the quirk table is the extension point.

## Implementation notes (implementation agent, 2026-11-06)

- **2026-11-10:** the STICKER ADRs were renumbered from ADR-0282..0293 to ADR-0340..0351 (same order, +58)
  because ADR-0282 (STM32, `strnad/impl-0039-stm32-ccb9fd`) and ADR-0283 (nRF Util, `strnad/impl-0038-a1`)
  were already taken on other branches; texts unchanged otherwise.

- **Step 2** (`libs/hw/pcsc`): `IPcscApi` gained `releaseContext()` (ADR-0341 lists SCardReleaseContext; the
  RAII `Context` needs it) and returns `StatusChange` from `waitStatusChange`. `Iso15693Link` owns its `Card`
  (it needs the context and reader name for the "unpower + reconnect" fallback of `cycleField`) and uses a
  short APDU up to 255 B of data objects, an extended-length APDU above (a full 256 B mailbox write is a
  264 B data field). Whether the ACR1552 accepts extended APDUs is checked in HIL (step 17). Connect uses
  T=0|T=1 as in the feasibility record (the plan sketch said T=1|RAW). `ITagLinkProvider` (acquire/release
  of the link, in `tag_link.h`) is how `libs/sticker` re-acquires a lost tag without knowing PC/SC.
  `ReaderMonitor` publishes full snapshots (`MonitorEvent`) through a `BoundedQueue` (64, drop oldest); it
  uses the PnP reader with a 1 s timeout and drops PnP when it is not supported. Error codes added beyond the
  plan's table (stable ids): `nfc.reader_in_use` (sharing violation), `nfc.reader_failed` (other PC/SC
  failures), `crypto.auth_failed`; categories: `nfc.*` reader errors Probe, tag errors Target, `sticker.*`
  Target except `sticker.unknown_device` (Usage) and the key-file errors (Io), `dependency.*` Dependency.
  The fake PC/SC backend is a separate test-only target `hwio_hw_pcsc_fake` (built with tests or
  `HWIO_TEST_OVERRIDES`).
- **Step 3** (`libs/crypto`): firmware and Manager §4.4 vectors pass against the system libcrypto 3.5.5.
  `$HWIO_CRYPTO_LIBRARY` overrides the lookup in test builds (like `$HWIO_PCSC_LIBRARY`).
- **Step 4**: configuration groups are held as `ConfigValues` keyed by field number; the type of each field
  comes from the settings table (`config_schema.cpp`, 75 entries written once from the YAML), so the codec
  follows the schema exactly without 70 hand-typed struct members. Telemetry and RadioState scalars are kept
  by number with a name table. `claim_active` is answered with `claim_info` (firmware `app_cmd.c`), which the
  reply check accepts. `schema_check_test.cpp` checks every codec field number and every setting against
  `schema/app_config.proto` and `schema/app_config.parameters.json` (the reviewed JSON conversion).
- **Steps 5-6**: `Clock` is the time seam (virtual time in tests). A side-effecting, non-restarting
  command whose reply was lost after it ran (device nonce moved) is reported as `sticker.outcome_unknown`
  (the result of the command is not known); a restarting one without an Ack as well. Restarting commands
  put the session into RebootWait; `StickerClient` waits for the device by default
  (`setWaitForRestart(false)` to skip) and returns `RestartResult`. The fake firmware (`hwio_sticker_fake`)
  also implements config staging and paging, history cursor, 1-Wire, restarts and key changes; it doubles
  as the scenario backend of step 10 (`loadFakeNfcScenario`).
- **Step 9**: `NfcProfile` has no docs URL; the page is in the central docs table (`DocsTopic::StickerNfc`,
  `StickerNfcKeyFile`, ADR-0138) like every other help link. `ProfileRegistry::nfcProfile()` finds the STICKER
  profile; the GUI's J-Link probe picker lists only profiles with targets (the STICKER profile has none).
  `SessionRegistry` keeps STICKER sessions in their own list (they are not `ConsoleSession`s) and counts them toward
  `maxSessions`; one per reader (`nfc.reader_in_use`).
- **Step 10**: `device::createPcscApi()` (libs/device, because the fake needs both libs/hw/pcsc and the fake
  STICKER of libs/sticker) loads the OS library or, in test builds, `$HWIO_FAKE_NFC_SCENARIO`. Scenarios:
  `tests/nfc_scenarios/` (sticker, no_service, no_reader, no_tag, legacy, no_power, wrong_key, reboot, tag_lost,
  unsupported_reader) with `keys.csv`.
- **Step 12**: the tools open a short-lived `StickerSession` per call and poll its futures with a timer (the owner
  thread never blocks, ADR-0097). `ToolsOptions` gained `pcscApi`, `stickerKeys`, `registry`; `hwio mcp` has
  `--sticker-keys FILE` (default `$HWIO_STICKER_KEYS`).
- **Step 13**: doctor checks `pcsc-service`, `nfc-reader-access` (Linux sysfs: USB interfaces of class 0x0B that
  PC/SC does not list), `crypto-library`; all Warning at worst (NFC is optional, like Bluetooth).
- **Step 15**: deb `Depends: bluez, libssl3 | libssl3t64, libpcsclite1, pcscd, libccid` (`libpcsclite1` added: the
  client library we load is not a dependency of `pcscd`). Windows/macOS: `HWIO_LIBCRYPTO` / `_SHA256` /
  `HWIO_OPENSSL_VERSION` install the pinned libcrypto next to the executables / into `Contents/Frameworks`; licence
  row "OpenSSL libcrypto" (Apache-2.0). **Open question for the user:** where the pinned build comes from (an
  OpenSSL release tarball built in CI, or which binary distribution) and its version + SHA-256 — not decided by the
  implementation (packaging/README.md, "OpenSSL libcrypto").
- **Step 17**: `tests/integration/hil_sticker_test.cpp` (label `hil`); `tools/nfc-probe` (built with the tests) prints
  the raw frames of a bootstrap.
- **Step 7** (`KeyStore`): added `rollbackNewSecret()` (a key change the device refused can be undone; for that
  reason `stageNewSecret()` refuses a row that already has a `previous_secret_key`), `parse(text)` and
  `KeyStoreWarning::kind`. Writes re-read the file, copy `FILE.bak`, then `QSaveFile` (temporary `FILE.XXXXXX`,
  fsync, rename) instead of a literal `FILE.tmp`; row order, unknown columns, header spelling, BOM and line ending
  are kept, valid key cells become lowercase hex. A missing `serial` column, an empty file or an unclosed quote is
  `sticker.keys_file_invalid`; serials are decimal only. 38 tests.
- **Step 8** (`formats/`): config export JSON/CSV, configure-from-file (envelope, CSV, raw config), v2 migration
  notes, templates (`TemplateStore`, one JSON file per template, hex share), history decode + CSV (sensor-type table
  hand-written from the Manager's `app_sensor_types.yaml`), LoRaWAN keys JSON/CSV/text, a reader for the Manager's
  saved-STICKERs JSON (no writer: keys are only written to the key CSV, ADR-0344). Sample files in
  `tests/data/sticker/` (the Manager has no fixture files; written by hand in its formats). 56 tests.
- **Step 11**: all commands of the CLI table, plus `config get --out`, `config set --from`, `history --out`,
  `lrw-keys --out`, `template list|show|save|apply|import|export|delete` (`--dir`, default `<AppData>/templates`;
  `template apply` sets `alarms_replace` when the template has the alarms section), `batch scan [--count N]`.
  The `history --out` CSV stops at 4000 records. 13 end-to-end tests on the fake scenarios.
- **Step 16**: `docs/<lang>/sticker-nfc.md` in all five languages, troubleshooting entries for every new error id
  (de/pl/sk keep the English message lines like their existing entries), `cli.md`, `mcp.md`, `CLAUDE.md`.
- **Step 14**: 19 error codes with texts; 143 new strings translated in cs/de/pl/sk (`check_translations`: 0
  unfinished; `tools/translation_lint.py` clean); glossary rows for NFC, reader, tag, mailbox, secret key, vendor
  token, key file, claim window, claim token.
- **Verification so far (2026-11-10):** `linux-debug` build and `ctest` 1924/1924 passed; `linux-tidy` build with
  zero findings (one `NOLINT(performance-enum-size)` on `DeviceErrorCode`: the value comes from the 32-bit wire
  varint and unknown codes must survive); clang-format clean. Step 15 stays open on the OpenSSL build source, step 17
  on the ACR1552 being connected and a key CSV for the HIL STICKER (serial 2162165630).
- **2026-11-23 (TSan, `tst_gui.tst_shell`):** the `pcsc-service` check made a diagnostic report collection longer
  than `test_toastAboveTheReportDialog`; closing the report only cancels it, so the running check still logged
  (`PC/SC library loaded`) through QtQuickTest's message handler while the test file's `QuickTestResult` was being
  destroyed — a test-harness lifetime race (the application joins the worker in `~DiagWorker`). Fix:
  `DiagWorker::stop()` (stop + join, also used by the destructor), called with `ProbeScanner::stop()` when the QML
  engine quits (`tst_gui.cpp`). Reproduced deterministically with a temporary 150–300 ms delay in `checkPcsc`
  before the fix, clean with it. The GUI tests (`tst_gui`, `hwio_gui_tests`) also used the machine's real pcscd and
  reader; they now set `$HWIO_FAKE_NFC_SCENARIO` (`tests/nfc_scenarios/sticker.json`) like `hwio_diag_tests`.

// Fake JLinkARM library for tests (plan/features/0002-m1-jlink-rtt.md, phase E1).
//
// A shared library that exports the J-Link C functions declared in libs/hw/jlink/src/jlink_abi.h
// and simulates probes, targets and RTT from a scenario file, so that the real locator, loader
// (one copy per session, ADR-0030), probe, RTT and session code run in CI without hardware.
// Test-only: never installed or shipped.
//
// The scenario is read from the JSON file named by the environment variable
// HWIO_FAKE_JLINK_SCENARIO when the library copy is first used (QJsonDocument, ADR-0019). Without
// the variable (or with an unreadable file) the library has no probes. Each loaded copy has its
// own state; all copies read the same scenario, and each copy works with the probe it selects.
//
// Scenario format (all keys optional; times in ms):
//   {
//     "libraryVersion": 81000,                      JLINKARM_GetDLLVersion (8.10)
//     "readLog": "/tmp/reads.txt",                  plan 0058: every ReadMemEx / ReadMemU32 call
//                                                   appends "<function> 0x<address> <count>\n"
//     "compileDateTime": "Oct  1 2026 12:00:00",
//     "probes": [ {
//       "serialNumber": 801000001,
//       "product": "Test Probe",
//       "connection": "usb" | "ip",
//       "listFirmware": "",                         firmware string in EMU_GetList
//       "firmware": "J-Link V1 compiled Oct  1 2024 10:00:00",
//       "libraryFirmware": "...",                   GetEmbeddedFWString (default: firmware)
//       "openError": "",                            non-empty: JLINKARM_Open fails with it
//       "updateResult": "updated",                  JLINKARM_UpdateFirmwareIfNewer (plan 0036):
//                                                   "updated" (firmware = libraryFirmware),
//                                                   "unchanged" (returns 0, nothing changes),
//                                                   "unplugged" (the probe cannot be opened again)
//       "updateDelayMs": 0,                         JLINKARM_UpdateFirmwareIfNewer blocks this long
//       "connectFailures": 0,                       the first N JLINKARM_Connect calls fail
//       "connectDelayMs": 0,                        every JLINKARM_Connect blocks this long
//       "connectMinMillivolts": 1000,               JLINKARM_Connect fails below this VTref
//       "vtref": [[0, 3300], [5000, 0]],            VTref steps [msSinceOpen, mV]
//       "rtt": {
//         "foundAfterMs": 0,                        control block found this long after boot
//         "staleUntilMs": 0,                        terminal (up 0) size reported 0 until then
//         "up":   [ {"name": "Terminal", "size": 1024, "registeredAfterMs": 0}, ... ],
//         "down": [ {"name": "Terminal", "size": 16} ],
//         "output": [ {"atMs": 0, "buffer": 0, "text": "line\n"} | {..., "hex": "c3a9"} ],
//         "stream": [ {"buffer": 1, "linesPerSecond": 5000, "text": "<inf> perf: line"} ],
//                                                   generated lines "<text> <n>\n" since boot
//                                                   (console performance test, plan 0005)
//         "responses": { "version": "Firmware version: v3.1.0\n" },  reply on up buffer 0
//         "responseDelayMs": 0,                     the reply comes this long after the write
//         "echo": false,                            echo written lines on up buffer 0
//         "shellReadyAfterMs": 0,                   plan 0060 B2: lines written before this long
//                                                   after boot are accepted but lost (no echo,
//                                                   no reply), like a CHESTER shell that is not
//                                                   up yet after a reset (hardware, 2026-12-07)
//         "writeStall": [[fromMs, toMs]],           RTT writes accept 0 bytes in these ranges
//         "acceptWritesAfterMs": 0,                 RTT writes accept 0 bytes until this long
//                                                   after the first write attempt of the copy
//         "acceptEachWriteAfterMs": 0,              every write (each chunk) accepts 0 bytes
//                                                   until this long after its own first attempt
//         "readErrors": [[fromMs, toMs]],           RTT reads fail in these ranges
//         "blockAddress": 536870912,                M6: the control block address; with
//         "autoSearch": true                        autoSearch false the block is found only
//                                                   when RTT START carried exactly this
//                                                   address (proves the session passes it)
//       },
//       "chip": {                                   flash memory model (plan/features/0003, E1)
//         "family": "nrf52" | "nrf91",              FICR / UICR / CTRL-AP layout (default nrf52)
//         "part": 337984, "variant": 1094796336,    FICR INFO.PART / VARIANT (default by family:
//                                                   0x52840 / 0x9120, variant "AAD0")
//         "protected": false,                       APPROTECT: memory access and connect fail
//         "memory": [{"address": 268439680, "hex": "babecafe..."}],  initial flash/UICR bytes
//         "verifyMismatchAt": 4096,                 reads of this address return the byte ^ 0xFF
//         "writeFault": false,                      JLINKARM_EndDownload fails
//         "eraseChipFails": false,                  JLINK_EraseChip fails
//         "eraseAllPolls": 2,                       CTRL-AP ERASEALLSTATUS reads "busy" N times
//         "downloadReport": false,                  plan 0050: EndDownload logs the J-Link V9.84
//                                                   per-bank lines "Flash download: Bank <n> @
//                                                   0x<addr>: Skipped. Contents already match" /
//                                                   "...: 1 range affected (<bytes> bytes)" (4 KiB
//                                                   sectors whose bytes change; bank 0 flash,
//                                                   bank 1 UICR) and a "Total:" line
//         "downloadMessages": ["..."],              plan 0050: EndDownload logs these lines instead
//         "downloadDelayMs": 0, "readDelayMs": 0    JLINKARM_EndDownload / every ReadMemEx blocks
//                                                   (CTRL-AP IDR in bank 0xF: nRF52 0x02880000,
//                                                   nRF91 0x12880000; other APs do not answer)
//         "absentApsReadZero": false,               other AP indexes read 0 instead of failing
//                                                   (like a real DAP with an absent AP)
//                                                   JLINKARM_Connect on a protected chip asks the
//                                                   JLINK_SetHookUnsecureDialog hook "unsecure?":
//                                                   YES (or no hook: the batch-mode default, like
//                                                   the real library may do) mass-erases the chip
//                                                   incl. UICR and connects; NO fails the connect
//         "ram": [{"address": 536870912, "size": 262144}],  M6: zero-filled RAM / peripheral
//                                                   regions, the only memory that direct writes
//                                                   (WriteMem outside a download, WriteU16/U32)
//                                                   reach; at most 16 MiB in total
//         "registers": [{"name": "R0", "value": 5}],  M6: GetRegisterList / Name / ReadRegs
//         "readRegsLimit": 0,                       plan 0048 / ADR-0371: > 0 makes ReadRegs
//                                                   behave like J-Link V9.84: only the first N
//                                                   entries of a call get their value and status
//                                                   0, the rest get 0x00AD9390 and their status
//                                                   byte is not touched (0 = unlimited)
//         "zones": [{"name": "AHB-AP", "description": "AHB-AP (AP0)", "virtualAddress": 0}],
//                                                   M6: JLINK_GetMemZones
//         "coreId": 732959863,                      M6: JLINKARM_GetId (default 0x2BA01477)
//         "halted": false                           M6 (review Q10): the CPU is halted after
//                                                   JLINKARM_Open and every other boot (a
//                                                   JLINKARM_Reset always halts it)
//       },
//       STM32L0 (plan 0039): "family": "stm32l0" with
//         "devId": 1047, "revId": 4152,             DBGMCU_IDCODE (default 0x417 / 0x1038)
//         "flashKib": 64, "eepromBytes": 2048,      flash at 0x08000000 and data EEPROM at
//                                                   0x08080000 (erased: 0x00)
//         "rdp": 0 | 1 | 2,                         read-out protection (FLASH_OPTR / the RDP word)
//         "flashSizeReadable": true,                F_SIZE (0x1FF8007C) reads 0 when false
//         "regressionQuirk": true                   after RDP 1 -> 0 the stored word reads
//                                                   0x015500AA (Phase 0), else canonical
//       After OBL_LAUNCH every ReadMemU32 returns 0 until JLINKARM_Open (HIL: a stale connection).
//       Like J-Link 9.84 on the CHESTER-S1 (Phase 0): Connect on an RDP 1 chip asks the unsecure
//       hook; YES mass-erases and unlocks, NO connects anyway. IDCODE, F_SIZE and the FLASH
//       registers stay readable, flash and EEPROM do not; EndDownload and EraseChip fail. The
//       FLASH interface (0x40022000) takes the PEKEY / OPTKEY sequences, the RDP word write
//       (0x1FF80000, only when unlocked) and OBL_LAUNCH (PECR bit 18: the option load, a
//       regression to level 0 erases flash and EEPROM; the write itself fails like the reset).
//       EraseChip erases flash and EEPROM.
//       STM32WL (plan 0058, a STICKER): "family": "stm32wl" with
//         "devId": 1175, "revId": 4097,             DBGMCU_IDCODE at 0xE0042000 (default 0x497)
//         "flashKib": 256,                          flash at 0x08000000, erased 0xFF; F_SIZE at
//                                                   0x1FFF75E0
//         "rdp": 0 | 1 | 2,                         FLASH_OPTR byte 0 (0x58004020)
//         "asleepUntilMs": 0,                       Stop2: JLINKARM_Connect fails until this long
//                                                   after the first JLINKARM_Open ("the battery was
//                                                   reinserted") ...
//         "resetWired": false                       ... unless RESET is wired and the reset
//                                                   strategy is the reset pin (ExecCommand
//                                                   "SetResetType = 2": connect under reset)
//       The FLASH interface (0x58004000) takes KEYR / OPTKEYR, SR (write 1 to clear), FLASH_OPTR
//       (only while CR.OPTLOCK is clear) and CR.OBL_LAUNCH (the option load: a regression to
//       RDP 0 erases the flash to 0xFF; the write fails like the reset). EraseChip fills 0xFF.
//       "connectors": {                             plan 0033: a board with two connectors
//         "file": "/tmp/connector",                 its text (trimmed) names the connector the
//                                                   cable is on now; missing / unknown = "initial"
//         "initial": "app",
//         "chips": {"app": {<chip>}, "lte": {<chip>}}   the chip behind each connector (each
//                                                   keeps its own memory); "chip" is ignored
//       }                                           a chip in "chips" may have
//         "needsHalted": "app"                      plan 0040: it answers (JLINKARM_Connect)
//                                                   only while the chip of that connector is
//                                                   held: halted by JLINKARM_Reset / Halt and
//                                                   not started by JLINKARM_Go since (a new
//                                                   library session does not start it; the
//                                                   CHESTER LoRaWAN module, held by the app MCU)
//       } ] }
// A connector change (seen by the next library call) drops the target connection and RTT, like
// moving the cable: the next JLINKARM_Connect reaches the other chip.
// Memory: flash 0x0-0x100000 and the UICR page (nRF52: 0x10001000, nRF91: 0x00FF8000; 4 KiB) start
// erased (0xFF). The FICR page (nRF52: 0x10000000, nRF91: 0x00FF0000; 4 KiB, read-only) reads
// 0xFF except INFO.PART / INFO.VARIANT. Reads of any other address (outside "ram") fail, like an
// unmapped address on a real target (M6, ADR-0160). A download (BeginDownload, WriteMem,
// EndDownload) behaves like the J-Link flash loader: only the written bytes change, the rest of
// every touched 4 KiB sector is kept; bytes outside flash and UICR make EndDownload fail.
// EndDownload reports "Erase" and "Program" progress to the JLINK_SetFlashProgProgressCallback
// callback. Like J-Link 9.84 on hardware (Phase 0 item 0.10, ADR-0109), JLINKARM_Close during a
// download programs the buffered bytes; and (HIL H3) JLINKARM_EMU_SelectByUSBSN fails while a flash
// progress callback is registered. JLINK_EraseChip and CTRL-AP ERASEALL erase flash and UICR;
// ERASEALL also clears "protected". The CTRL-AP is AP 1 (nRF52) / AP 4 (nRF91) with RESET (0x0),
// ERASEALL (0x4), ERASEALLSTATUS (0x8) and APPROTECTSTATUS (0xC). "Boot" is JLINKARM_Open and every
// JLINKARM_Reset (a reset restarts the RTT timeline: the control block must be found again and the
// output is replayed). VTref times count from the first JLINKARM_Open of the library copy (the
// target's power does not restart when the probe is reopened).

#include "jlink_abi.h"

#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>
#include <QtEnvironmentVariables>
#include <QtTypes>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define HWIO_FAKE_JLINK_EXPORT __declspec(dllexport)
#else
#define HWIO_FAKE_JLINK_EXPORT __attribute__((visibility("default")))
#endif

namespace {

namespace abi = hwio::jlink::abi;
using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::milliseconds;

// Bound of the simulated target-side data per up buffer (older bytes are dropped).
constexpr std::size_t maxPendingBytes = 1024ULL * 1024;

struct Range {
    std::int64_t from = 0;
    std::int64_t to = 0;
};

struct BufferSpec {
    std::string name;
    std::uint32_t size = 0;
    std::int64_t registeredAfterMs = 0;
};

struct OutputItem {
    std::int64_t atMs = 0;
    int buffer = 0;
    std::string bytes;
};

// A generated stream of lines (performance tests).
struct StreamSpec {
    int buffer = 0;
    std::int64_t linesPerSecond = 0;
    std::string text;
};

struct RttScenario {
    std::int64_t foundAfterMs = 0;
    std::int64_t staleUntilMs = 0;
    std::vector<BufferSpec> up;
    std::vector<BufferSpec> down;
    std::vector<OutputItem> output;
    std::vector<StreamSpec> streams;
    std::map<std::string, std::string> responses;
    std::int64_t responseDelayMs = 0;
    bool echo = false;
    std::int64_t shellReadyAfterMs = 0;
    std::vector<Range> writeStall;
    std::int64_t acceptWritesAfterMs = 0;
    std::int64_t acceptEachWriteAfterMs = 0;
    std::vector<Range> readErrors;
    std::optional<std::uint32_t> blockAddress;
    bool autoSearch = true;
};

// A RAM or peripheral region (M6), zero-initialised.
struct RamRegion {
    std::uint32_t address = 0;
    std::vector<std::uint8_t> bytes;
};

struct RegisterSpec {
    std::string name;
    std::uint32_t value = 0;
};

struct ZoneSpec {
    std::string name;
    std::string description;
    std::uint64_t virtualAddress = 0;
};

// Bound of the simulated RAM of one chip (scenario sizes beyond it are cut).
constexpr std::size_t maxRamBytes = 16ULL * 1024 * 1024;

// STM32L0 RDP option byte of a readout-protection level: 0xAA = level 0, 0xCC = level 2,
// anything else = level 1.
std::uint8_t rdpByteForLevel(int level) {
    switch (level) {
    case 0:
        return 0xAA;
    case 2:
        return 0xCC;
    default:
        return 0xBB;
    }
}

struct ChipScenario {
    bool nrf91 = false;
    std::uint32_t part = 0x52840;
    std::uint32_t variant = 0x41414430; // "AAD0"
    bool protectedChip = false;
    std::optional<std::uint32_t> verifyMismatchAt;
    bool writeFault = false;
    bool eraseChipFails = false;
    int eraseAllPolls = 2;
    std::int64_t downloadDelayMs = 0;
    bool downloadReport = false;               // plan 0050
    std::vector<std::string> downloadMessages; // plan 0050
    bool absentApsReadZero = false;
    std::int64_t readDelayMs = 0;
    std::vector<std::uint8_t> flash = std::vector<std::uint8_t>(0x100000, 0xFF);
    std::vector<std::uint8_t> uicr = std::vector<std::uint8_t>(0x1000, 0xFF);
    std::vector<RamRegion> ram;
    std::vector<RegisterSpec> registers;
    std::size_t readRegsLimit = 0; // plan 0048: entries per ReadRegs call (0 = unlimited)
    std::vector<ZoneSpec> zones;
    std::uint32_t coreId = 0x2BA01477U;
    bool startHalted = false; // "halted": the CPU state after a boot (review Q10)
    // Plan 0040 ("needsHalted"): the connector whose chip must be held for this one to answer;
    // `held`: this CPU was halted by JLINKARM_Reset / Halt and not started by JLINKARM_Go since
    // (kept across JLINKARM_Open, unlike `halted` of the library state).
    std::string needsHalted;
    bool held = false;
    // The FICR page (read-only), filled from part / variant by fillFicr().
    std::vector<std::uint8_t> ficr = std::vector<std::uint8_t>(0x1000, 0xFF);
    // ---- STM32L0 (plan 0039) ----
    bool stm32 = false;
    std::uint32_t idcode = 0x10386417;
    std::uint16_t flashKib = 64;
    bool flashSizeReadable = true;
    bool regressionQuirk = true;
    std::uint8_t rdpByte = 0xAA;
    std::uint32_t optionWord = 0xFF5500AA;
    std::uint32_t pecr = 0x7;
    std::uint32_t sr = 0xC;
    int peKeys = 0;  // PEKEY words written in order
    int optKeys = 0; // OPTKEY words written in order
    // HIL 2026-11-06: after the chip reset itself (OBL_LAUNCH) the library's connection is stale:
    // every read returns 0 until the probe is opened again.
    bool staleConnection = false;
    std::vector<std::uint8_t> eeprom;
    // ---- STM32WL (plan 0058): FLASH 0x58004000, the L4-style option bytes ----
    bool wl = false;
    std::uint8_t erased = 0x00;      // STM32L0 0x00, STM32WL 0xFF
    std::uint32_t wlCr = 0xC0000000; // LOCK | OPTLOCK
    std::uint32_t wlSr = 0;
    std::uint32_t wlOptr = 0x3FFFF0AA; // FLASH_OPTR as written (loaded by OBL_LAUNCH)
    int wlKeys = 0;
    int wlOptKeys = 0;
    std::uint32_t wlOptrWrites = 0; // writes of FLASH_OPTR (tests: never with RDP 0xCC)
    // Stop2 (plan 0058, ADR-0410): JLINKARM_Connect fails until this long after the first
    // JLINKARM_Open of the library copy ("the battery was reinserted"), unless `resetWired` and the
    // reset strategy is the reset pin (a connect under reset).
    std::int64_t asleepUntilMs = 0;
    bool resetWired = false;
    static constexpr std::uint32_t stm32Flash = 0x08000000;
    static constexpr std::uint32_t stm32Eeprom = 0x08080000;
    [[nodiscard]] bool stm32Protected() const { return stm32 && rdpByte != 0xAA; }

    [[nodiscard]] std::uint32_t uicrBase() const { return nrf91 ? 0x00FF8000U : 0x10001000U; }
    [[nodiscard]] std::uint32_t ficrPart() const { return nrf91 ? 0x00FF0140U : 0x10000100U; }
    [[nodiscard]] std::uint32_t ficrBase() const { return nrf91 ? 0x00FF0000U : 0x10000000U; }

    // INFO.PART and INFO.VARIANT (little-endian) in the FICR page.
    void fillFicr() {
        const auto store = [this](std::uint32_t address, std::uint32_t value) {
            for (std::uint32_t b = 0; b < 4; ++b) {
                ficr.at(address - ficrBase() + b) =
                    static_cast<std::uint8_t>((value >> (8U * b)) & 0xFFU);
            }
        };
        store(ficrPart(), part);
        store(ficrPart() + 4, variant);
    }

    // The FICR byte at `address`, or nullptr outside the FICR page.
    [[nodiscard]] std::uint8_t* ficrAt(std::uint64_t address) {
        if (stm32) {
            return nullptr;
        }
        if (address >= ficrBase() && address < ficrBase() + ficr.size()) {
            return &ficr.at(static_cast<std::size_t>(address - ficrBase()));
        }
        return nullptr;
    }

    // The RAM / peripheral byte at `address`, or nullptr outside the "ram" regions.
    [[nodiscard]] std::uint8_t* ramAt(std::uint64_t address) {
        for (RamRegion& region : ram) {
            if (address >= region.address && address < region.address + region.bytes.size()) {
                return &region.bytes.at(static_cast<std::size_t>(address - region.address));
            }
        }
        return nullptr;
    }

    // Any readable byte: flash, UICR, FICR or RAM; nullptr = unmapped.
    [[nodiscard]] std::uint8_t* readableAt(std::uint64_t address) {
        if (stm32Protected() && at(address) != nullptr) {
            return nullptr; // RDP 1 / 2: no debugger access to flash and EEPROM
        }
        if (std::uint8_t* byte = at(address); byte != nullptr) {
            return byte;
        }
        if (std::uint8_t* byte = ficrAt(address); byte != nullptr) {
            return byte;
        }
        return ramAt(address);
    }
    [[nodiscard]] std::uint32_t ctrlAp() const { return nrf91 ? 4U : 1U; }

    // The byte at `address`, or nullopt outside flash and UICR (STM32: flash and data EEPROM).
    [[nodiscard]] std::uint8_t* at(std::uint64_t address) {
        if (stm32) {
            if (address >= stm32Flash && address < stm32Flash + flash.size()) {
                return &flash.at(static_cast<std::size_t>(address - stm32Flash));
            }
            if (address >= stm32Eeprom && address < stm32Eeprom + eeprom.size()) {
                return &eeprom.at(static_cast<std::size_t>(address - stm32Eeprom));
            }
            return nullptr;
        }
        if (address < flash.size()) {
            return &flash.at(static_cast<std::size_t>(address));
        }
        if (address >= uicrBase() && address < uicrBase() + uicr.size()) {
            return &uicr.at(static_cast<std::size_t>(address - uicrBase()));
        }
        return nullptr;
    }

    void eraseAll() {
        if (stm32) {
            std::ranges::fill(flash, erased);
            std::ranges::fill(eeprom, std::uint8_t{0});
            return;
        }
        std::ranges::fill(flash, std::uint8_t{0xFF});
        std::ranges::fill(uicr, std::uint8_t{0xFF});
    }

    // STM32 register reads (IDCODE, F_SIZE, FLASH interface, the RDP word); nullopt = none.
    [[nodiscard]] std::optional<std::uint32_t> stm32Register(std::uint32_t address) const {
        if (wl) {
            return wlRegister(address);
        }
        switch (address) {
        case 0x40015800:
            return idcode;
        case 0x1FF8007C:
            return flashSizeReadable ? (0x03920000U | flashKib) : 0U;
        case 0x40022004:
            return pecr;
        case 0x40022018:
            return sr;
        case 0x4002201C:
            return 0x80700000U | rdpByte;
        case 0x1FF80000:
            return optionWord;
        default:
            return std::nullopt;
        }
    }

    // A little-endian word of readable memory (flash, UICR, RAM); nullopt = unmapped.
    [[nodiscard]] std::optional<std::uint32_t> memoryWordAt(std::uint32_t address) {
        std::uint32_t word = 0;
        for (std::uint32_t b = 0; b < 4; ++b) {
            const std::uint8_t* byte = readableAt(std::uint64_t{address} + b);
            if (byte == nullptr) {
                return std::nullopt;
            }
            word |= std::uint32_t{*byte} << (8U * b);
        }
        return word;
    }

    // A 32-bit read as JLINKARM_ReadMemU32 sees it; nullopt = unmapped (e.g. the FICR address
    // of the other family).
    [[nodiscard]] std::optional<std::uint32_t> wordAt(std::uint32_t address) {
        if (stm32) {
            if (staleConnection) {
                return 0U;
            }
            if (const auto value = stm32Register(address)) {
                return value;
            }
            return memoryWordAt(address);
        }
        if (address == ficrPart()) {
            return part;
        }
        if (address == ficrPart() + 4) {
            return variant;
        }
        // M6: memory units of flash, UICR and RAM; anything else is unmapped.
        return memoryWordAt(address);
    }

    // STM32WL register reads (IDCODE, F_SIZE, the FLASH interface); nullopt = none.
    [[nodiscard]] std::optional<std::uint32_t> wlRegister(std::uint32_t address) const {
        switch (address) {
        case 0xE0042000:
            return idcode;
        case 0x1FFF75E0:
            return flashSizeReadable ? (0xFFFF0000U | flashKib) : 0U;
        case 0x58004010:
            return wlSr;
        case 0x58004014:
            return wlCr;
        case 0x58004020:
            return wlOptr;
        default:
            return std::nullopt;
        }
    }

    // A 32-bit write to the STM32WL FLASH interface (plan 0058 U2: KEYR, OPTKEYR, SR, FLASH_OPTR
    // only while OPTLOCK is clear, CR.OPTSTRT, CR.OBL_LAUNCH: the option load - a regression to
    // RDP 0 erases the flash - and the chip resets: the write fails).
    [[nodiscard]] std::optional<int> wlWrite(std::uint32_t address, std::uint32_t value) {
        constexpr std::uint32_t lock = 1U << 31U;
        constexpr std::uint32_t optLock = 1U << 30U;
        constexpr std::uint32_t oblLaunch = 1U << 27U;
        switch (address) {
        case 0x58004008: { // KEYR
            constexpr std::array keys{0x45670123U, 0xCDEF89ABU};
            wlKeys =
                value == keys.at(static_cast<std::size_t>(std::min(wlKeys, 1))) ? wlKeys + 1 : 0;
            if (wlKeys == 2) {
                wlCr &= ~lock;
            }
            return 0;
        }
        case 0x5800400C: { // OPTKEYR (after KEYR)
            constexpr std::array keys{0x08192A3BU, 0x4C5D6E7FU};
            wlOptKeys = value == keys.at(static_cast<std::size_t>(std::min(wlOptKeys, 1))) &&
                                (wlCr & lock) == 0
                            ? wlOptKeys + 1
                            : 0;
            if (wlOptKeys == 2) {
                wlCr &= ~optLock;
            }
            return 0;
        }
        case 0x58004010: // SR: write 1 to clear
            wlSr &= ~(value & 0x0000C3FAU);
            return 0;
        case 0x58004020: // FLASH_OPTR
            if ((wlCr & optLock) != 0) {
                return 0; // ignored while locked
            }
            ++wlOptrWrites;
            wlOptr = value;
            return 0;
        case 0x58004014: // CR
            if ((value & oblLaunch) != 0 && (wlCr & optLock) == 0) {
                const auto loaded = static_cast<std::uint8_t>(wlOptr & 0xFFU);
                if (rdpByte != 0xAA && loaded == 0xAA) {
                    eraseAll(); // RDP 1 -> 0 mass-erases
                }
                rdpByte = loaded;
                staleConnection = true;
                wlCr = lock | optLock;
                wlKeys = 0;
                wlOptKeys = 0;
                return -1;
            }
            // OPTSTRT: the option write is done at once (BSY is never set). Writing a lock bit
            // locks again.
            wlCr |= value & (lock | optLock);
            return 0;
        default:
            return std::nullopt;
        }
    }

    // A 32-bit write to the FLASH interface or the RDP word; nullopt = not an STM32 register.
    [[nodiscard]] std::optional<int> stm32Write(std::uint32_t address, std::uint32_t value) {
        if (wl) {
            return wlWrite(address, value);
        }
        switch (address) {
        case 0x4002200C: { // PEKEYR
            constexpr std::array keys{0x89ABCDEFU, 0x02030405U};
            peKeys =
                value == keys.at(static_cast<std::size_t>(std::min(peKeys, 1))) ? peKeys + 1 : 0;
            if (peKeys == 2) {
                pecr &= ~1U;
            }
            return 0;
        }
        case 0x40022014: { // OPTKEYR (after PEKEY)
            constexpr std::array keys{0xFBEAD9C8U, 0x24252627U};
            optKeys =
                value == keys.at(static_cast<std::size_t>(std::min(optKeys, 1))) && (pecr & 1U) == 0
                    ? optKeys + 1
                    : 0;
            if (optKeys == 2) {
                pecr &= ~4U;
            }
            return 0;
        }
        case 0x40022018: // SR: write 1 to clear
            sr &= ~(value & 0x00032F00U);
            return 0;
        case 0x1FF80000:
            if ((pecr & 4U) != 0) {
                sr |= 0x100U; // WRPERR
                return 0;
            }
            optionWord = value;
            return 0;
        case 0x40022004: // PECR
            if ((value & (1U << 18U)) != 0) {
                // OBL_LAUNCH: load the option bytes (the chip resets: the write fails)
                const auto loaded = static_cast<std::uint8_t>(optionWord & 0xFFU);
                const bool regression = rdpByte != 0xAA && loaded == 0xAA;
                if (regression) {
                    eraseAll();
                    if (regressionQuirk) {
                        optionWord = 0x015500AAU;
                    }
                }
                rdpByte = loaded;
                staleConnection = true;
                pecr = 0x7;
                peKeys = 0;
                optKeys = 0;
                return -1;
            }
            pecr |= value & 0x7U; // writing a lock bit locks again
            return 0;
        default:
            return std::nullopt;
        }
    }
};

struct ProbeScenario {
    std::uint32_t serialNumber = 0;
    std::string product;
    std::uint8_t connection = abi::connectionUsb;
    std::string listFirmware;
    std::string firmware;
    std::string libraryFirmware;
    std::string openError;
    std::string updateResult = "updated";
    std::int64_t updateDelayMs = 0;
    int connectFailures = 0;
    std::int64_t connectDelayMs = 0;
    int connectMinMillivolts = 1000;
    std::vector<std::pair<std::int64_t, int>> vtref{{0, 3300}};
    RttScenario rtt;
    ChipScenario chip; // the chip the probe is connected to now
    // Plan 0033 ("connectors"): the other chips by connector name, the file that names the
    // connector in use, and the connector of `chip`.
    std::map<std::string, ChipScenario> otherChips;
    std::string connectorFile;
    std::string connector;
    std::string initialConnector;
};

struct Scenario {
    std::uint32_t libraryVersion = 81000;
    std::string compileDateTime = "Oct  1 2026 12:00:00";
    std::string readLog; // plan 0058: the file the memory reads are appended to ("" = none)
    std::vector<ProbeScenario> probes;
};

std::vector<Range> readRanges(const QJsonValue& value) {
    std::vector<Range> ranges;
    for (const QJsonValue item : value.toArray()) {
        const QJsonArray pair = item.toArray();
        ranges.push_back(Range{.from = pair.at(0).toInteger(), .to = pair.at(1).toInteger()});
    }
    return ranges;
}

std::vector<BufferSpec> readBuffers(const QJsonValue& value) {
    std::vector<BufferSpec> buffers;
    for (const QJsonValue item : value.toArray()) {
        const QJsonObject object = item.toObject();
        buffers.push_back(BufferSpec{
            .name = object.value(QStringLiteral("name")).toString().toStdString(),
            .size = static_cast<std::uint32_t>(object.value(QStringLiteral("size")).toInteger()),
            .registeredAfterMs = object.value(QStringLiteral("registeredAfterMs")).toInteger()});
    }
    return buffers;
}

RttScenario readRtt(const QJsonObject& object) {
    RttScenario rtt;
    rtt.foundAfterMs = object.value(QStringLiteral("foundAfterMs")).toInteger();
    rtt.staleUntilMs = object.value(QStringLiteral("staleUntilMs")).toInteger();
    rtt.up = object.contains(QStringLiteral("up"))
                 ? readBuffers(object.value(QStringLiteral("up")))
                 : std::vector<BufferSpec>{{.name = "Terminal", .size = 1024},
                                           {.name = "Logger", .size = 1024}};
    rtt.down = object.contains(QStringLiteral("down"))
                   ? readBuffers(object.value(QStringLiteral("down")))
                   : std::vector<BufferSpec>{{.name = "Terminal", .size = 16}};
    for (const QJsonValue item : object.value(QStringLiteral("output")).toArray()) {
        const QJsonObject output = item.toObject();
        const QByteArray bytes =
            output.contains(QStringLiteral("hex"))
                ? QByteArray::fromHex(output.value(QStringLiteral("hex")).toString().toLatin1())
                : output.value(QStringLiteral("text")).toString().toUtf8();
        rtt.output.push_back(OutputItem{.atMs = output.value(QStringLiteral("atMs")).toInteger(),
                                        .buffer = output.value(QStringLiteral("buffer")).toInt(),
                                        .bytes = bytes.toStdString()});
    }
    std::ranges::stable_sort(rtt.output, {}, &OutputItem::atMs);
    for (const QJsonValue item : object.value(QStringLiteral("stream")).toArray()) {
        const QJsonObject stream = item.toObject();
        rtt.streams.push_back(
            StreamSpec{.buffer = stream.value(QStringLiteral("buffer")).toInt(),
                       .linesPerSecond = stream.value(QStringLiteral("linesPerSecond")).toInteger(),
                       .text = stream.value(QStringLiteral("text")).toString().toStdString()});
    }
    const QJsonObject responses = object.value(QStringLiteral("responses")).toObject();
    for (auto it = responses.begin(); it != responses.end(); ++it) {
        rtt.responses.emplace(it.key().toStdString(), it.value().toString().toStdString());
    }
    rtt.echo = object.value(QStringLiteral("echo")).toBool();
    rtt.shellReadyAfterMs = object.value(QStringLiteral("shellReadyAfterMs")).toInteger();
    rtt.responseDelayMs = object.value(QStringLiteral("responseDelayMs")).toInteger();
    rtt.writeStall = readRanges(object.value(QStringLiteral("writeStall")));
    rtt.acceptWritesAfterMs = object.value(QStringLiteral("acceptWritesAfterMs")).toInteger();
    rtt.acceptEachWriteAfterMs = object.value(QStringLiteral("acceptEachWriteAfterMs")).toInteger();
    rtt.readErrors = readRanges(object.value(QStringLiteral("readErrors")));
    if (object.contains(QStringLiteral("blockAddress"))) {
        rtt.blockAddress =
            static_cast<std::uint32_t>(object.value(QStringLiteral("blockAddress")).toInteger());
    }
    rtt.autoSearch = object.value(QStringLiteral("autoSearch")).toBool(true);
    return rtt;
}

ChipScenario readChip(const QJsonObject& object) {
    ChipScenario chip;
    chip.nrf91 = object.value(QStringLiteral("family")).toString() == QStringLiteral("nrf91");
    if (chip.nrf91) {
        chip.part = 0x9120;
    }
    chip.part =
        static_cast<std::uint32_t>(object.value(QStringLiteral("part")).toInteger(chip.part));
    chip.variant =
        static_cast<std::uint32_t>(object.value(QStringLiteral("variant")).toInteger(chip.variant));
    chip.protectedChip = object.value(QStringLiteral("protected")).toBool();
    if (object.contains(QStringLiteral("verifyMismatchAt"))) {
        chip.verifyMismatchAt = static_cast<std::uint32_t>(
            object.value(QStringLiteral("verifyMismatchAt")).toInteger());
    }
    chip.writeFault = object.value(QStringLiteral("writeFault")).toBool();
    chip.eraseChipFails = object.value(QStringLiteral("eraseChipFails")).toBool();
    chip.eraseAllPolls = object.value(QStringLiteral("eraseAllPolls")).toInt(2);
    chip.downloadDelayMs = object.value(QStringLiteral("downloadDelayMs")).toInteger();
    chip.downloadReport = object.value(QStringLiteral("downloadReport")).toBool();
    for (const QJsonValue line : object.value(QStringLiteral("downloadMessages")).toArray()) {
        chip.downloadMessages.push_back(line.toString().toStdString());
    }
    chip.absentApsReadZero = object.value(QStringLiteral("absentApsReadZero")).toBool();
    chip.readDelayMs = object.value(QStringLiteral("readDelayMs")).toInteger();
    std::size_t ramBytes = 0;
    for (const QJsonValue item : object.value(QStringLiteral("ram")).toArray()) {
        const QJsonObject region = item.toObject();
        const auto size = std::min<std::size_t>(
            static_cast<std::size_t>(region.value(QStringLiteral("size")).toInteger()),
            maxRamBytes - ramBytes);
        ramBytes += size;
        chip.ram.push_back(RamRegion{.address = static_cast<std::uint32_t>(
                                         region.value(QStringLiteral("address")).toInteger()),
                                     .bytes = std::vector<std::uint8_t>(size, 0)});
    }
    for (const QJsonValue item : object.value(QStringLiteral("registers")).toArray()) {
        const QJsonObject reg = item.toObject();
        chip.registers.push_back(RegisterSpec{
            .name = reg.value(QStringLiteral("name")).toString().toStdString(),
            .value = static_cast<std::uint32_t>(reg.value(QStringLiteral("value")).toInteger())});
    }
    chip.readRegsLimit = static_cast<std::size_t>(
        std::max<qint64>(0, object.value(QStringLiteral("readRegsLimit")).toInteger()));
    for (const QJsonValue item : object.value(QStringLiteral("zones")).toArray()) {
        const QJsonObject zone = item.toObject();
        chip.zones.push_back(ZoneSpec{
            .name = zone.value(QStringLiteral("name")).toString().toStdString(),
            .description = zone.value(QStringLiteral("description")).toString().toStdString(),
            .virtualAddress = static_cast<std::uint64_t>(
                zone.value(QStringLiteral("virtualAddress")).toInteger())});
    }
    chip.coreId =
        static_cast<std::uint32_t>(object.value(QStringLiteral("coreId")).toInteger(chip.coreId));
    chip.startHalted = object.value(QStringLiteral("halted")).toBool();
    chip.held = chip.startHalted;
    chip.needsHalted = object.value(QStringLiteral("needsHalted")).toString().toStdString();
    chip.fillFicr();
    if (object.value(QStringLiteral("family")).toString() == QStringLiteral("stm32l0")) {
        chip.stm32 = true;
        chip.idcode =
            (static_cast<std::uint32_t>(object.value(QStringLiteral("revId")).toInteger(0x1038))
             << 16U) |
            static_cast<std::uint32_t>(object.value(QStringLiteral("devId")).toInteger(0x417));
        chip.flashKib =
            static_cast<std::uint16_t>(object.value(QStringLiteral("flashKib")).toInteger(64));
        chip.flash = std::vector<std::uint8_t>(std::size_t{chip.flashKib} * 1024, 0);
        chip.eeprom = std::vector<std::uint8_t>(
            static_cast<std::size_t>(object.value(QStringLiteral("eepromBytes")).toInteger(2048)),
            0);
        chip.uicr.clear();
        chip.flashSizeReadable = object.value(QStringLiteral("flashSizeReadable")).toBool(true);
        chip.regressionQuirk = object.value(QStringLiteral("regressionQuirk")).toBool(true);
        const int rdp = object.value(QStringLiteral("rdp")).toInt(0);
        chip.rdpByte = rdpByteForLevel(rdp);
        const std::uint32_t low = chip.rdpByte;
        chip.optionWord = ((~low & 0xFFFFU) << 16U) | low;
    }
    if (object.value(QStringLiteral("family")).toString() == QStringLiteral("stm32wl")) {
        // Plan 0058: an STM32WLE5 (STICKER), flash 0x08000000 erased to 0xFF, no data EEPROM.
        chip.stm32 = true;
        chip.wl = true;
        chip.erased = 0xFF;
        chip.idcode =
            (static_cast<std::uint32_t>(object.value(QStringLiteral("revId")).toInteger(0x1001))
             << 16U) |
            static_cast<std::uint32_t>(object.value(QStringLiteral("devId")).toInteger(0x497));
        chip.flashKib =
            static_cast<std::uint16_t>(object.value(QStringLiteral("flashKib")).toInteger(256));
        chip.flash = std::vector<std::uint8_t>(std::size_t{chip.flashKib} * 1024, 0xFF);
        chip.eeprom.clear();
        chip.uicr.clear();
        chip.flashSizeReadable = object.value(QStringLiteral("flashSizeReadable")).toBool(true);
        chip.rdpByte = rdpByteForLevel(object.value(QStringLiteral("rdp")).toInt(0));
        chip.wlOptr = 0x3FFFF000U | chip.rdpByte;
        chip.optionWord = 0;
        chip.asleepUntilMs = object.value(QStringLiteral("asleepUntilMs")).toInteger();
        chip.resetWired = object.value(QStringLiteral("resetWired")).toBool();
    }
    for (const QJsonValue item : object.value(QStringLiteral("memory")).toArray()) {
        const QJsonObject block = item.toObject();
        const auto address =
            static_cast<std::uint64_t>(block.value(QStringLiteral("address")).toInteger());
        const QByteArray bytes =
            QByteArray::fromHex(block.value(QStringLiteral("hex")).toString().toLatin1());
        for (qsizetype i = 0; i < bytes.size(); ++i) {
            if (std::uint8_t* byte = chip.at(address + static_cast<std::uint64_t>(i))) {
                *byte = static_cast<std::uint8_t>(bytes.at(i));
            }
        }
    }
    return chip;
}

Scenario loadScenario() {
    Scenario scenario;
    const QString path = qEnvironmentVariable("HWIO_FAKE_JLINK_SCENARIO");
    if (path.isEmpty()) {
        return scenario;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return scenario;
    }
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    scenario.readLog = root.value(QStringLiteral("readLog")).toString().toStdString();
    if (root.contains(QStringLiteral("libraryVersion"))) {
        scenario.libraryVersion =
            static_cast<std::uint32_t>(root.value(QStringLiteral("libraryVersion")).toInteger());
    }
    if (root.contains(QStringLiteral("compileDateTime"))) {
        scenario.compileDateTime =
            root.value(QStringLiteral("compileDateTime")).toString().toStdString();
    }
    for (const QJsonValue item : root.value(QStringLiteral("probes")).toArray()) {
        const QJsonObject object = item.toObject();
        ProbeScenario probe;
        probe.serialNumber =
            static_cast<std::uint32_t>(object.value(QStringLiteral("serialNumber")).toInteger());
        probe.product = object.value(QStringLiteral("product")).toString().toStdString();
        probe.connection =
            object.value(QStringLiteral("connection")).toString() == QStringLiteral("ip")
                ? abi::connectionIp
                : abi::connectionUsb;
        probe.listFirmware = object.value(QStringLiteral("listFirmware")).toString().toStdString();
        probe.firmware = object.value(QStringLiteral("firmware"))
                             .toString(QStringLiteral("J-Link V1 compiled Oct  1 2024 10:00:00"))
                             .toStdString();
        probe.libraryFirmware =
            object.contains(QStringLiteral("libraryFirmware"))
                ? object.value(QStringLiteral("libraryFirmware")).toString().toStdString()
                : probe.firmware;
        probe.openError = object.value(QStringLiteral("openError")).toString().toStdString();
        probe.updateResult = object.value(QStringLiteral("updateResult"))
                                 .toString(QStringLiteral("updated"))
                                 .toStdString();
        probe.updateDelayMs = object.value(QStringLiteral("updateDelayMs")).toInteger(0);
        probe.connectFailures = object.value(QStringLiteral("connectFailures")).toInt();
        probe.connectDelayMs = object.value(QStringLiteral("connectDelayMs")).toInteger();
        probe.connectMinMillivolts =
            object.value(QStringLiteral("connectMinMillivolts")).toInt(1000);
        if (object.contains(QStringLiteral("vtref"))) {
            probe.vtref.clear();
            for (const QJsonValue step : object.value(QStringLiteral("vtref")).toArray()) {
                const QJsonArray pair = step.toArray();
                probe.vtref.emplace_back(pair.at(0).toInteger(), pair.at(1).toInt());
            }
        }
        probe.rtt = readRtt(object.value(QStringLiteral("rtt")).toObject());
        probe.chip = readChip(object.value(QStringLiteral("chip")).toObject());
        if (object.contains(QStringLiteral("connectors"))) {
            const QJsonObject connectors = object.value(QStringLiteral("connectors")).toObject();
            probe.connectorFile = connectors.value(QStringLiteral("file")).toString().toStdString();
            probe.initialConnector = connectors.value(QStringLiteral("initial"))
                                         .toString(QStringLiteral("app"))
                                         .toStdString();
            const QJsonObject chips = connectors.value(QStringLiteral("chips")).toObject();
            for (auto it = chips.begin(); it != chips.end(); ++it) {
                probe.otherChips.emplace(it.key().toStdString(), readChip(it.value().toObject()));
            }
            if (auto initial = probe.otherChips.find(probe.initialConnector);
                initial != probe.otherChips.end()) {
                probe.chip = std::move(initial->second);
                probe.otherChips.erase(initial);
                probe.connector = probe.initialConnector;
            }
        }
        scenario.probes.push_back(std::move(probe));
    }
    return scenario;
}

bool inRanges(const std::vector<Range>& ranges, std::int64_t at) {
    return std::ranges::any_of(ranges, [at](const Range& r) { return at >= r.from && at < r.to; });
}

void copyText(std::string_view text, std::span<char> out) {
    if (out.empty()) {
        return;
    }
    const std::size_t length = std::min(text.size(), out.size() - 1);
    std::ranges::copy(text.substr(0, length), out.begin());
    out[length] = '\0';
}

// The state of this library copy. Every exported function takes `mutex`.
struct State {
    std::mutex mutex;
    std::optional<Scenario> scenario; // loaded on first use
    std::optional<std::size_t> selected;
    bool open = false;
    bool connected = false;
    bool rttStarted = false;
    std::optional<std::uint32_t> rttStartAddress; // ConfigBlockAddress of the last RTT START
    bool halted = false;                          // M6: the CPU state
    bool everOpened = false;
    int connectCalls = 0;
    Clock::time_point openedAt;
    Clock::time_point bootedAt;
    std::optional<Clock::time_point> firstWriteAt; // acceptWritesAfterMs counts from here
    // acceptEachWriteAfterMs counts from here; reset when a write is accepted.
    std::optional<Clock::time_point> pendingWriteSince;
    std::size_t nextOutput = 0;              // next item of rtt.output since boot
    std::vector<std::int64_t> streamLines;   // lines generated per rtt.streams item since boot
    std::map<int, std::deque<char>> pending; // target-side data per up buffer
    std::string writtenLine;                 // down buffer 0 until '\n'
    // Replies due later (responseDelayMs); bounded by the lines written (tests only).
    std::deque<std::pair<Clock::time_point, std::string>> delayedReplies;
    abi::LogHandler logHandler = nullptr;
    abi::LogHandler warnHandler = nullptr;
    abi::LogHandler errorHandler = nullptr;
    abi::FlashProgressCallback flashProgress = nullptr;
    abi::UnsecureDialogHook unsecureHook = nullptr;
    // Flash download (BeginDownload .. EndDownload): the buffered writes, bounded by the tests.
    bool downloading = false;
    std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> downloadData;
    // CoreSight: DP SELECT and the CTRL-AP erase-all state.
    bool coresightConfigured = false;
    std::uint32_t apSelect = 0;
    int eraseAllPollsLeft = 0;
    bool eraseAllRunning = false;
    std::uint32_t ctrlApReset = 0;
    std::string lastOpenError; // keeps the text returned by JLINKARM_Open alive
    int resetType = 0;         // plan 0058: ExecCommand "SetResetType = <n>"

    Scenario& data() {
        if (!scenario) {
            scenario = loadScenario();
        }
        return *scenario;
    }

    // Plan 0058: a memory read for the scenario's "readLog" (tests prove that nothing was read).
    void logRead(std::string_view function, std::uint32_t address, std::uint32_t count) {
        if (data().readLog.empty()) {
            return;
        }
        QFile file(QString::fromStdString(data().readLog));
        if (file.open(QIODevice::Append)) {
            file.write(QByteArray::fromStdString(
                std::format("{} 0x{:08X} {}\n", function, address, count)));
        }
    }

    ProbeScenario* probe() {
        const std::size_t index = selected.value_or(data().probes.size());
        ProbeScenario* p = index < data().probes.size() ? &data().probes.at(index) : nullptr;
        if (p != nullptr && !p->connectorFile.empty()) {
            followConnector(*p);
        }
        return p;
    }

    // Plan 0033: the cable moved when the connector file names another connector (read on every
    // call, so a test's move is seen by the next library call).
    void followConnector(ProbeScenario& p) {
        std::string wanted = p.initialConnector;
        QFile file(QString::fromStdString(p.connectorFile));
        if (file.open(QIODevice::ReadOnly)) {
            const std::string text = file.readAll().trimmed().toStdString();
            if (p.otherChips.contains(text) || text == p.connector) {
                wanted = text;
            }
        }
        if (wanted == p.connector || !p.otherChips.contains(wanted)) {
            return;
        }
        auto next = p.otherChips.find(wanted);
        ChipScenario previous = std::move(p.chip);
        p.chip = std::move(next->second);
        p.otherChips.erase(next);
        p.otherChips.emplace(p.connector, std::move(previous));
        p.connector = wanted;
        connected = false; // the cable left the old target
        rttStarted = false;
        downloading = false;
        downloadData.clear();
        halted = p.chip.startHalted;
    }

    // Plan 0040: the chip behind the cable answers ("needsHalted": the other chip is held).
    [[nodiscard]] static bool reachable(const ProbeScenario& p) {
        if (p.chip.needsHalted.empty()) {
            return true;
        }
        const auto holder = p.otherChips.find(p.chip.needsHalted);
        return holder != p.otherChips.end() && holder->second.held;
    }

    [[nodiscard]] std::int64_t sinceOpen() const {
        return std::chrono::duration_cast<Milliseconds>(Clock::now() - openedAt).count();
    }

    [[nodiscard]] std::int64_t sinceBoot() const {
        return std::chrono::duration_cast<Milliseconds>(Clock::now() - bootedAt).count();
    }

    int vtref() {
        const ProbeScenario* p = probe();
        if (p == nullptr) {
            return 0;
        }
        int value = 0;
        const std::int64_t now = sinceOpen();
        for (const auto& [at, millivolts] : p->vtref) {
            if (at <= now) {
                value = millivolts;
            }
        }
        return value;
    }

    void boot() {
        bootedAt = Clock::now();
        nextOutput = 0;
        streamLines.clear();
        pending.clear();
        delayedReplies.clear();
        writtenLine.clear();
        rttStarted = false;
        const ProbeScenario* p = probe();
        halted = p != nullptr && p->chip.startHalted; // review Q10: "halted"
    }

    static void report(abi::LogHandler handler, const std::string& text) {
        if (handler != nullptr) {
            handler(text.c_str());
        }
    }

    // Programs the buffered download bytes that lie in flash or UICR and clears the buffer. The
    // loader keeps the unwritten bytes of every touched sector (read-modify-write). Returns the
    // number of bytes programmed.
    // Plan 0050: the J-Link V9.84 per-bank lines of EndDownload for the buffered data (before it
    // is programmed): bank 0 = flash, bank 1 = UICR; a bank counts the 4 KiB sectors (the UICR
    // page) in which a byte changes.
    void reportDownload(ChipScenario& chip) const {
        constexpr std::uint64_t sector = 4096;
        std::array<std::set<std::uint64_t>, 2> touched;
        std::array<std::set<std::uint64_t>, 2> changed;
        for (const auto& [address, bytes] : downloadData) {
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                const std::uint64_t at = std::uint64_t{address} + i;
                const std::uint8_t* byte = chip.at(at);
                if (byte == nullptr) {
                    continue;
                }
                const std::size_t bank = at < chip.flash.size() ? 0 : 1;
                touched.at(bank).insert(at / sector);
                if (*byte != bytes[i]) {
                    changed.at(bank).insert(at / sector);
                }
            }
        }
        const std::array<std::uint64_t, 2> bases{0, chip.uicrBase()};
        for (std::size_t bank = 0; bank < bases.size(); ++bank) {
            if (touched.at(bank).empty()) {
                continue;
            }
            const std::string result =
                changed.at(bank).empty()
                    ? std::string("Skipped. Contents already match")
                    : std::format("1 range affected ({} bytes)", changed.at(bank).size() * sector);
            report(logHandler, std::format("J-Link: Flash download: Bank {} @ 0x{:08X}: {}", bank,
                                           bases.at(bank), result));
        }
        report(logHandler, "J-Link: Flash download: Total: 0.100s (Prepare: 0.010s, Compare: "
                           "0.010s, Erase: 0.050s, Program: 0.020s, Verify: 0.010s, Restore: "
                           "0.000s)");
    }

    std::size_t programBuffered(ChipScenario& chip) {
        std::size_t total = 0;
        for (const auto& [address, bytes] : downloadData) {
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                if (std::uint8_t* byte = chip.at(std::uint64_t{address} + i); byte != nullptr) {
                    *byte = bytes[i];
                    ++total;
                }
            }
        }
        downloadData.clear();
        return total;
    }

    void appendPending(int buffer, std::string_view bytes) {
        std::deque<char>& queue = pending[buffer];
        queue.insert(queue.end(), bytes.begin(), bytes.end());
        while (queue.size() > maxPendingBytes) {
            queue.pop_front();
        }
    }

    // Moves the output items that are due into the pending buffers.
    void advanceOutput() {
        ProbeScenario* p = probe();
        if (p == nullptr) {
            return;
        }
        while (!delayedReplies.empty() && delayedReplies.front().first <= Clock::now()) {
            appendPending(0, delayedReplies.front().second);
            delayedReplies.pop_front();
        }
        const std::int64_t now = sinceBoot();
        while (nextOutput < p->rtt.output.size() && p->rtt.output.at(nextOutput).atMs <= now) {
            const OutputItem& item = p->rtt.output.at(nextOutput);
            appendPending(item.buffer, item.bytes);
            ++nextOutput;
        }
        streamLines.resize(p->rtt.streams.size(), 0);
        for (std::size_t i = 0; i < p->rtt.streams.size(); ++i) {
            const StreamSpec& stream = p->rtt.streams[i];
            const std::int64_t due = now * stream.linesPerSecond / 1000;
            std::string bytes;
            // At most the pending bound per call (older target-side data is dropped anyway).
            while (streamLines[i] < due && bytes.size() < maxPendingBytes) {
                bytes += stream.text + " " + std::to_string(streamLines[i]++) + "\n";
            }
            streamLines[i] = std::max(streamLines[i], due);
            if (!bytes.empty()) {
                appendPending(stream.buffer, bytes);
            }
        }
    }

    [[nodiscard]] bool controlBlockFound() {
        const ProbeScenario* p = probe();
        if (p == nullptr || !rttStarted || sinceBoot() < p->rtt.foundAfterMs) {
            return false;
        }
        // M6: an RTT START with an address finds the block only at that address; without auto
        // search the address is required.
        if (rttStartAddress && p->rtt.blockAddress) {
            return *rttStartAddress == *p->rtt.blockAddress;
        }
        return p->rtt.autoSearch || rttStartAddress.has_value();
    }

    // Registered buffers in one direction (registered in order, like firmware does at boot).
    [[nodiscard]] int registeredCount(const std::vector<BufferSpec>& buffers) const {
        int count = 0;
        const std::int64_t now = sinceBoot();
        for (const BufferSpec& buffer : buffers) {
            if (buffer.registeredAfterMs > now) {
                break;
            }
            ++count;
        }
        return count;
    }
};

State& state() {
    static State instance;
    return instance;
}

// A slow vendor call: sleeps outside the lock.
void chipDelay(std::int64_t ChipScenario::* field) {
    std::int64_t delay = 0;
    {
        State& s = state();
        const std::scoped_lock lock(s.mutex);
        if (const ProbeScenario* probe = s.probe()) {
            delay = probe->chip.*field;
        }
    }
    if (delay > 0) {
        std::this_thread::sleep_for(Milliseconds(delay));
    }
}

} // namespace

extern "C" {

HWIO_FAKE_JLINK_EXPORT std::uint32_t JLINKARM_GetDLLVersion() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    return s.data().libraryVersion;
}

HWIO_FAKE_JLINK_EXPORT const char* JLINKARM_GetCompileDateTime() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    return s.data().compileDateTime.c_str();
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_EMU_GetList(int hosts, abi::EmuConnectInfo* infos,
                                                int maxInfos) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const auto& probes = s.data().probes;
    std::vector<const ProbeScenario*> matching;
    for (const ProbeScenario& probe : probes) {
        const int host = probe.connection == abi::connectionIp ? abi::hostIp : abi::hostUsb;
        if ((hosts & host) != 0) {
            matching.push_back(&probe);
        }
    }
    if (infos == nullptr || maxInfos <= 0) {
        return static_cast<int>(matching.size());
    }
    const std::span<abi::EmuConnectInfo> out(infos, static_cast<std::size_t>(maxInfos));
    const std::size_t count = std::min(out.size(), matching.size());
    for (std::size_t i = 0; i < count; ++i) {
        abi::EmuConnectInfo info{};
        info.serialNumber = matching[i]->serialNumber;
        info.connection = matching[i]->connection;
        copyText(matching[i]->product, info.product);
        copyText(matching[i]->listFirmware, info.firmwareString);
        out[i] = info;
    }
    return static_cast<int>(count);
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_EMU_SelectByUSBSN(std::uint32_t serialNumber) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const auto& probes = s.data().probes;
    const auto it = std::ranges::find(probes, serialNumber, &ProbeScenario::serialNumber);
    // HIL H3: with the progress callback registered before the select, the real library's select
    // failed (-1).
    if (it == probes.end() || s.flashProgress != nullptr) {
        return -1;
    }
    s.selected = static_cast<std::size_t>(it - probes.begin());
    return 0;
}

HWIO_FAKE_JLINK_EXPORT const char* JLINKARM_Open() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (!s.selected && !s.data().probes.empty()) {
        s.selected = 0;
    }
    const ProbeScenario* probe = s.probe();
    if (probe == nullptr) {
        s.lastOpenError = "Cannot connect to J-Link.";
        State::report(s.errorHandler, s.lastOpenError);
        return s.lastOpenError.c_str();
    }
    if (!probe->openError.empty()) {
        s.lastOpenError = probe->openError;
        State::report(s.errorHandler, s.lastOpenError);
        return s.lastOpenError.c_str();
    }
    s.open = true;
    s.connected = false;
    if (ProbeScenario* chipProbe = s.probe(); chipProbe != nullptr) {
        chipProbe->chip.staleConnection = false; // a fresh connection
    }
    if (!s.everOpened) {
        s.everOpened = true;
        s.openedAt = Clock::now();
    }
    s.boot();
    State::report(s.logHandler, "Fake J-Link " + std::to_string(probe->serialNumber) + " opened");
    return nullptr;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_Close() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (s.downloading) { // Phase 0 item 0.10 (ADR-0109): the close programs the buffer
        s.downloading = false;
        if (ProbeScenario* probe = s.probe(); probe != nullptr) {
            s.programBuffered(probe->chip);
        }
    }
    s.open = false;
    s.connected = false;
    s.rttStarted = false;
}

HWIO_FAKE_JLINK_EXPORT char JLINKARM_IsOpen() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    return s.open ? 1 : 0;
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_ExecCommand(const char* command, char* output, int size) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (output != nullptr && size > 0) {
        copyText({}, std::span<char>(output, static_cast<std::size_t>(size)));
    }
    if (command != nullptr && std::string_view(command) == "InvalidateFW") {
        State::report(s.logHandler, "Firmware invalidated");
    }
    // Plan 0058: the reset strategy (2 = reset pin: a connect under reset reaches a sleeping
    // chip whose RESET is wired, "resetWired").
    constexpr std::string_view resetTypePrefix = "SetResetType = ";
    if (command != nullptr && std::string_view(command).starts_with(resetTypePrefix)) {
        s.resetType =
            QString::fromLatin1(std::string_view(command).substr(resetTypePrefix.size())).toInt();
    }
    return 0;
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_TIF_Select(int /*targetInterface*/) { return 0; }

HWIO_FAKE_JLINK_EXPORT void JLINKARM_SetSpeed(std::uint32_t /*speed*/) {}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_Connect() {
    std::int64_t delay = 0;
    {
        State& s = state();
        const std::scoped_lock lock(s.mutex);
        if (const ProbeScenario* probe = s.probe()) {
            delay = probe->connectDelayMs;
        }
    }
    if (delay > 0) {
        std::this_thread::sleep_for(Milliseconds(delay)); // a slow vendor call, outside the lock
    }
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.open || probe == nullptr) {
        return -1;
    }
    ++s.connectCalls;
    // Plan 0058: a STICKER in Stop2 answers only after the battery was reinserted, or under reset.
    const bool asleep =
        probe->chip.asleepUntilMs > s.sinceOpen() && (!probe->chip.resetWired || s.resetType != 2);
    const bool reachable = State::reachable(*probe) && !asleep;
    if (reachable && probe->chip.stm32Protected() && probe->chip.rdpByte != 0xCC &&
        s.connectCalls > probe->connectFailures && s.vtref() >= probe->connectMinMillivolts) {
        // Phase 0 (J-Link 9.84): asked on connect; NO connects anyway.
        const int answer = s.unsecureHook != nullptr
                               ? s.unsecureHook("J-Link V9 (fake)",
                                                "Active read and/or write protected STM32 device "
                                                "detected. Unsecure?",
                                                0x10000003U)
                               : abi::dlgButtonYes;
        if (answer == abi::dlgButtonYes) {
            State::report(s.warnHandler, "Device unsecured (mass erase)");
            probe->chip.eraseAll();
            probe->chip.rdpByte = 0xAA;
            probe->chip.optionWord = 0xFF5500AA;
        }
    }
    if (reachable && probe->chip.protectedChip && s.connectCalls > probe->connectFailures &&
        s.vtref() >= probe->connectMinMillivolts) {
        const int answer = s.unsecureHook != nullptr
                               ? s.unsecureHook("J-Link V9 (fake)", "Unsecure the device?", 0x3U)
                               : abi::dlgButtonYes;
        if (answer == abi::dlgButtonYes) {
            State::report(s.warnHandler, "Device unsecured (mass erase)");
            probe->chip.eraseAll();
            probe->chip.protectedChip = false;
        }
    }
    if (!reachable || s.connectCalls <= probe->connectFailures ||
        s.vtref() < probe->connectMinMillivolts || probe->chip.protectedChip) {
        s.connected = false;
        State::report(s.errorHandler, "Could not connect to target.");
        return -1;
    }
    s.connected = true;
    return 0;
}

HWIO_FAKE_JLINK_EXPORT char JLINKARM_IsConnected() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    return s.connected ? 1 : 0;
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_GetHWStatus(abi::HwStatus* status) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (!s.open || status == nullptr) {
        return 1;
    }
    *status = abi::HwStatus{};
    status->vTarget = static_cast<std::uint16_t>(s.vtref());
    return 0;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_GetFirmwareString(char* buffer, int size) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (buffer == nullptr || size <= 0) {
        return;
    }
    const ProbeScenario* probe = s.probe();
    copyText(probe != nullptr && s.open ? probe->firmware : std::string(),
             std::span<char>(buffer, static_cast<std::size_t>(size)));
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_GetEmbeddedFWString(const char* /*id*/, char* buffer,
                                                        std::uint32_t size) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    if (probe == nullptr || buffer == nullptr || size == 0) {
        return -1;
    }
    copyText(probe->libraryFirmware, std::span<char>(buffer, size));
    return 0;
}

HWIO_FAKE_JLINK_EXPORT std::uint32_t JLINKARM_UpdateFirmwareIfNewer() {
    std::int64_t delay = 0;
    {
        State& s = state();
        const std::scoped_lock lock(s.mutex);
        if (const ProbeScenario* probe = s.probe()) {
            delay = probe->updateDelayMs;
        }
    }
    if (delay > 0) {
        std::this_thread::sleep_for(Milliseconds(delay)); // a slow vendor call, outside the lock
    }
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (probe == nullptr || probe->firmware == probe->libraryFirmware ||
        probe->updateResult == "unchanged") {
        return 0;
    }
    if (probe->updateResult == "unplugged") {
        probe->openError = "J-Link not found (unplugged during the update)";
        return 0;
    }
    probe->firmware = probe->libraryFirmware;
    return 0x1234ABCDU;
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_GetSN() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    return probe != nullptr ? static_cast<int>(probe->serialNumber) : -1;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_SetResetDelay(int /*milliseconds*/) {}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_Reset() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (!s.connected) {
        return -1;
    }
    s.boot();
    s.halted = true; // the IJLinkApi contract: halted after a reset
    if (ProbeScenario* probe = s.probe()) {
        probe->chip.held = true;
    }
    return 0;
}

HWIO_FAKE_JLINK_EXPORT char JLINKARM_Halt() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (!s.connected) {
        return 1;
    }
    s.halted = true;
    if (ProbeScenario* probe = s.probe()) {
        probe->chip.held = true;
    }
    return 0;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_Go() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.halted = false;
    if (ProbeScenario* probe = s.probe(); probe != nullptr && s.connected) {
        probe->chip.held = false;
    }
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_EnableLog(abi::LogHandler handler) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.logHandler = handler;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_SetWarnOutHandler(abi::LogHandler handler) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.warnHandler = handler;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_SetErrorOutHandler(abi::LogHandler handler) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.errorHandler = handler;
}

HWIO_FAKE_JLINK_EXPORT int HWIO_JLINK_STDCALL JLINK_RTTERMINAL_Control(std::uint32_t command,
                                                                       void* config) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr) {
        return -1;
    }
    switch (command) {
    case abi::rttCmdStart:
        s.rttStarted = true;
        s.rttStartAddress.reset();
        if (config != nullptr) {
            s.rttStartAddress = static_cast<const abi::RttStart*>(config)->configBlockAddress;
        }
        return 0;
    case abi::rttCmdStop:
        s.rttStarted = false;
        return 0;
    case abi::rttCmdGetNumBuf: {
        if (!s.controlBlockFound() || config == nullptr) {
            return -2;
        }
        const std::uint32_t direction = *static_cast<const std::uint32_t*>(config);
        return s.registeredCount(direction == abi::rttDirectionUp ? probe->rtt.up
                                                                  : probe->rtt.down);
    }
    case abi::rttCmdGetDesc: {
        if (!s.controlBlockFound() || config == nullptr) {
            return -2;
        }
        auto* desc = static_cast<abi::RttBufDesc*>(config);
        const bool up = desc->direction == abi::rttDirectionUp;
        const auto& buffers = up ? probe->rtt.up : probe->rtt.down;
        const int count = s.registeredCount(buffers);
        if (desc->bufferIndex < 0 || desc->bufferIndex >= count) {
            return -1;
        }
        const BufferSpec& buffer = buffers.at(static_cast<std::size_t>(desc->bufferIndex));
        copyText(buffer.name, desc->name);
        desc->sizeOfBuffer = buffer.size;
        if (up && desc->bufferIndex == 0 && s.sinceBoot() < probe->rtt.staleUntilMs) {
            desc->sizeOfBuffer = 0; // stale control block left in RAM
        }
        desc->flags = 0;
        return 0;
    }
    default:
        return -1;
    }
}

HWIO_FAKE_JLINK_EXPORT int HWIO_JLINK_STDCALL JLINK_RTTERMINAL_Read(std::uint32_t index,
                                                                    char* buffer,
                                                                    std::uint32_t size) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    if (!s.rttStarted || probe == nullptr || buffer == nullptr) {
        return -1;
    }
    if (inRanges(probe->rtt.readErrors, s.sinceBoot())) {
        State::report(s.errorHandler, "RTT read failed (simulated)");
        return -1;
    }
    if (!s.controlBlockFound()) {
        return 0;
    }
    s.advanceOutput();
    std::deque<char>& queue = s.pending[static_cast<int>(index)];
    const std::size_t count = std::min<std::size_t>(size, queue.size());
    const std::span<char> out(buffer, count);
    std::copy_n(queue.begin(), count, out.begin());
    queue.erase(queue.begin(), queue.begin() + static_cast<std::ptrdiff_t>(count));
    return static_cast<int>(count);
}

HWIO_FAKE_JLINK_EXPORT int HWIO_JLINK_STDCALL JLINK_RTTERMINAL_Write(std::uint32_t index,
                                                                     const char* data,
                                                                     std::uint32_t size) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.rttStarted || probe == nullptr || data == nullptr || !s.controlBlockFound()) {
        return -1;
    }
    if (inRanges(probe->rtt.writeStall, s.sinceBoot())) {
        return 0;
    }
    if (!s.firstWriteAt) {
        s.firstWriteAt = Clock::now();
    }
    if (Clock::now() - *s.firstWriteAt < Milliseconds(probe->rtt.acceptWritesAfterMs)) {
        return 0;
    }
    if (probe->rtt.acceptEachWriteAfterMs > 0) {
        if (!s.pendingWriteSince) {
            s.pendingWriteSince = Clock::now();
        }
        if (Clock::now() - *s.pendingWriteSince < Milliseconds(probe->rtt.acceptEachWriteAfterMs)) {
            return 0;
        }
        s.pendingWriteSince.reset();
    }
    const std::size_t downSize =
        index < probe->rtt.down.size() ? probe->rtt.down.at(index).size : 0;
    const std::size_t accepted = std::min<std::size_t>(size, downSize);
    const std::string_view bytes(data, accepted);
    for (const char c : bytes) {
        if (c != '\n') {
            s.writtenLine += c;
            continue;
        }
        if (s.sinceBoot() < probe->rtt.shellReadyAfterMs) {
            s.writtenLine.clear(); // the shell is not up yet: the line is lost
            continue;
        }
        if (probe->rtt.echo) {
            s.appendPending(0, s.writtenLine + "\n");
        }
        const auto response = probe->rtt.responses.find(s.writtenLine);
        if (response != probe->rtt.responses.end() && probe->rtt.responseDelayMs > 0) {
            s.delayedReplies.emplace_back(Clock::now() + Milliseconds(probe->rtt.responseDelayMs),
                                          response->second);
        } else if (response != probe->rtt.responses.end()) {
            s.appendPending(0, response->second);
        }
        s.writtenLine.clear();
    }
    return static_cast<int>(accepted);
}

// ---- M2: memory, flash download, erase, CoreSight (plan/features/0003, E1) ----------------------

HWIO_FAKE_JLINK_EXPORT void
JLINK_SetFlashProgProgressCallback(abi::FlashProgressCallback callback) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.flashProgress = callback;
}

HWIO_FAKE_JLINK_EXPORT int HWIO_JLINK_STDCALL
JLINK_SetHookUnsecureDialog(abi::UnsecureDialogHook hook) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.unsecureHook = hook;
    return 0;
}

HWIO_FAKE_JLINK_EXPORT void JLINKARM_BeginDownload(std::uint32_t /*flags*/) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.downloading = true;
    s.downloadData.clear();
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_WriteMem(std::uint32_t address, std::uint32_t count,
                                             const void* data) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.connected || data == nullptr || probe == nullptr) {
        return -1;
    }
    const auto bytes = std::span(static_cast<const std::uint8_t*>(data), count);
    if (!s.downloading) { // M6: a direct write, RAM / peripherals only
        for (std::uint32_t i = 0; i < count; ++i) {
            std::uint8_t* byte = probe->chip.ramAt(std::uint64_t{address} + i);
            if (byte == nullptr) {
                State::report(s.errorHandler, "WriteMem: address not writable");
                return -1;
            }
            *byte = bytes[i];
        }
        return static_cast<int>(count);
    }
    s.downloadData.emplace_back(address, std::vector<std::uint8_t>(bytes.begin(), bytes.end()));
    return static_cast<int>(count);
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_EndDownload() {
    chipDelay(&ChipScenario::downloadDelayMs);
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    const bool wasDownloading = s.downloading;
    s.downloading = false;
    if (!s.connected || probe == nullptr || !wasDownloading) {
        return -1;
    }
    ChipScenario& chip = probe->chip;
    if (chip.stm32Protected()) {
        State::report(s.errorHandler, "Flash download failed (read-out protected STM32)");
        s.downloadData.clear();
        return -5;
    }
    // Every byte must lie in flash or UICR (the loader has no other flash bank).
    for (const auto& [address, bytes] : s.downloadData) {
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            if (chip.at(std::uint64_t{address} + i) == nullptr) {
                State::report(s.errorHandler, "No flash bank at the download address");
                return -1;
            }
        }
    }
    if (chip.writeFault) {
        State::report(s.errorHandler, "Programming failed (simulated write fault)");
        return -1;
    }
    if (s.flashProgress != nullptr) {
        s.flashProgress("Erase", "", 0);
        s.flashProgress("Erase", "", 100);
        s.flashProgress("Program", "", 50);
        s.flashProgress("Program", "", 100);
    }
    if (!chip.downloadMessages.empty()) {
        for (const std::string& line : chip.downloadMessages) {
            State::report(s.logHandler, line);
        }
    } else if (chip.downloadReport) {
        s.reportDownload(chip);
    }
    const std::size_t total = s.programBuffered(chip);
    return static_cast<int>(std::min<std::size_t>(total, 0x7FFFFFFF));
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_ReadMemEx(std::uint32_t address, std::uint32_t count,
                                              void* data, std::uint32_t access) {
    chipDelay(&ChipScenario::readDelayMs);
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.logRead("ReadMemEx", address, count);
    ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr || data == nullptr || probe->chip.protectedChip) {
        return -1;
    }
    // M6: access width 0 (any) or 1 / 2 / 4 bytes per unit; units must be aligned.
    if ((access != 0 && access != 1 && access != 2 && access != 4) ||
        (access > 1 && (address % access != 0 || count % access != 0))) {
        return -1;
    }
    const auto out = std::span(static_cast<std::uint8_t*>(data), count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint8_t* byte = probe->chip.readableAt(std::uint64_t{address} + i);
        if (byte == nullptr) {
            return -1;
        }
        const bool mismatch =
            probe->chip.verifyMismatchAt && *probe->chip.verifyMismatchAt == address + i;
        out[i] = mismatch ? static_cast<std::uint8_t>(*byte ^ 0xFFU) : *byte;
    }
    return static_cast<int>(count);
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_ReadMemU32(std::uint32_t address, std::uint32_t count,
                                               std::uint32_t* data, std::uint8_t* status) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    s.logRead("ReadMemU32", address, count);
    ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr || data == nullptr || count == 0 ||
        probe->chip.protectedChip || address % 4 != 0) {
        return -1;
    }
    ChipScenario& chip = probe->chip;
    const auto out = std::span(data, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::optional<std::uint32_t> value = chip.wordAt(address + (i * 4));
        if (!value) {
            return -1; // unmapped (e.g. the FICR address of the other family)
        }
        out[i] = *value;
        if (status != nullptr) {
            std::span(status, count)[i] = 0;
        }
    }
    return static_cast<int>(count);
}

HWIO_FAKE_JLINK_EXPORT int HWIO_JLINK_STDCALL JLINK_EraseChip() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr || probe->chip.eraseChipFails ||
        probe->chip.protectedChip || probe->chip.stm32Protected()) {
        State::report(s.errorHandler, "Erase failed (simulated)");
        return probe != nullptr && probe->chip.stm32Protected() ? -5 : -1;
    }
    probe->chip.eraseAll();
    return 0;
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_CORESIGHT_Configure(const char* /*config*/) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (!s.open) {
        return -1;
    }
    s.coresightConfigured = true;
    return 0;
}

namespace {

// The selected AP is the chip's Nordic CTRL-AP. An STM32 has none (plan 0040: the APP-connector
// check of the guided LoRaWAN flow must not pass while the cable is still on the module).
bool selectsCtrlAp(const ChipScenario& chip, std::uint32_t apSelect) {
    return !chip.stm32 && (apSelect >> 24U) == chip.ctrlAp();
}

// A read of an AP that is not modelled: 0 or an error (absentApsReadZero).
int readAbsentAp(const ChipScenario& chip, std::uint32_t* data) {
    if (chip.absentApsReadZero) {
        *data = 0;
        return 0;
    }
    return -1; // only the CTRL-AP is modelled
}

} // namespace

HWIO_FAKE_JLINK_EXPORT int JLINKARM_CORESIGHT_ReadAPDPReg(std::uint8_t index, std::uint8_t ap,
                                                          std::uint32_t* data) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.open || !s.coresightConfigured || probe == nullptr || data == nullptr) {
        return -1;
    }
    if (ap == 0) {
        *data = index == 2 ? s.apSelect : 0;
        return 0;
    }
    ChipScenario& chip = probe->chip;
    if (!selectsCtrlAp(chip, s.apSelect)) {
        return readAbsentAp(chip, data);
    }
    switch (index) {
    case 0:
        *data = s.ctrlApReset;
        return 0;
    case 2: // ERASEALLSTATUS
        if (s.eraseAllRunning && s.eraseAllPollsLeft > 0) {
            --s.eraseAllPollsLeft;
            *data = 1;
            return 0;
        }
        if (s.eraseAllRunning) {
            s.eraseAllRunning = false;
            chip.eraseAll();
            chip.protectedChip = false;
        }
        *data = 0;
        return 0;
    case 3: // bank 0xF: IDR; bank 0: APPROTECTSTATUS (bit 0, and bit 1 on nRF91, = 0: protected)
        if (((s.apSelect >> 4U) & 0xFU) == 0xFU) {
            *data = chip.nrf91 ? 0x12880000U : 0x02880000U;
            return 0;
        }
        if (chip.protectedChip) {
            *data = 0U;
        } else {
            *data = chip.nrf91 ? 3U : 1U;
        }
        return 0;
    default:
        *data = 0;
        return 0;
    }
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_CORESIGHT_WriteAPDPReg(std::uint8_t index, std::uint8_t ap,
                                                           std::uint32_t value) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.open || !s.coresightConfigured || probe == nullptr) {
        return -1;
    }
    if (ap == 0) {
        if (index == 2) {
            s.apSelect = value;
        }
        return 0;
    }
    if (probe->chip.stm32 || (s.apSelect >> 24U) != probe->chip.ctrlAp()) {
        return -1;
    }
    if (index == 1 && value == 1 && !s.eraseAllRunning) {
        s.eraseAllRunning = true;
        s.eraseAllPollsLeft = probe->chip.eraseAllPolls;
    }
    if (index == 0) {
        if (s.ctrlApReset == 1 && value == 0) {
            s.boot(); // the system reset ends: the firmware starts again
        }
        s.ctrlApReset = value;
    }
    return 0;
}

// ---- M6: optional target functions (ADR-0151; left out of hwio_fake_jlink_basic)
// ------------------

#ifndef HWIO_FAKE_JLINK_BASIC

HWIO_FAKE_JLINK_EXPORT signed char JLINKARM_IsHalted() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    if (!s.connected) {
        return -1;
    }
    return s.halted ? 1 : 0;
}

HWIO_FAKE_JLINK_EXPORT std::uint32_t JLINKARM_GetId() {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    return s.connected && probe != nullptr ? probe->chip.coreId : 0;
}

namespace {

// JLINKARM_WriteU16 / WriteU32: RAM / peripherals only, little-endian.
int writeUnit(std::uint32_t address, std::uint32_t value, std::uint32_t size) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr || address % size != 0) {
        return -1;
    }
    if (probe->chip.stm32 && size == 4) {
        if (const auto written = probe->chip.stm32Write(address, value)) {
            return *written;
        }
    }
    for (std::uint32_t b = 0; b < size; ++b) {
        if (probe->chip.ramAt(std::uint64_t{address} + b) == nullptr) {
            State::report(s.errorHandler, "WriteU: address not writable");
            return -1;
        }
    }
    for (std::uint32_t b = 0; b < size; ++b) {
        *probe->chip.ramAt(std::uint64_t{address} + b) =
            static_cast<std::uint8_t>((value >> (8U * b)) & 0xFFU);
    }
    return 0;
}

} // namespace

HWIO_FAKE_JLINK_EXPORT int JLINKARM_WriteU16(std::uint32_t address, std::uint16_t value) {
    return writeUnit(address, value, 2);
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_WriteU32(std::uint32_t address, std::uint32_t value) {
    return writeUnit(address, value, 4);
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_GetRegisterList(std::uint32_t* list, int maxItems) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr || list == nullptr || maxItems < 0) {
        return -1;
    }
    const std::size_t count =
        std::min(probe->chip.registers.size(), static_cast<std::size_t>(maxItems));
    const auto out = std::span(list, count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = static_cast<std::uint32_t>(i);
    }
    return static_cast<int>(count);
}

HWIO_FAKE_JLINK_EXPORT const char* JLINKARM_GetRegisterName(std::uint32_t index) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    if (probe == nullptr || index >= probe->chip.registers.size()) {
        return nullptr;
    }
    return probe->chip.registers.at(index).name.c_str(); // lives as long as the scenario
}

HWIO_FAKE_JLINK_EXPORT int JLINKARM_ReadRegs(const std::uint32_t* indexes, std::uint32_t* values,
                                             std::uint8_t* statuses, std::uint32_t count) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr || indexes == nullptr || values == nullptr) {
        return -1;
    }
    const auto in = std::span(indexes, count);
    const auto out = std::span(values, count);
    const std::size_t limit = probe->chip.readRegsLimit;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (in[i] >= probe->chip.registers.size()) {
            return -1;
        }
        if (limit != 0 && i >= limit) {
            // J-Link V9.84 (plan 0048): junk value, status byte untouched, call still returns 0.
            out[i] = 0x00AD9390U;
            continue;
        }
        out[i] = probe->chip.registers.at(in[i]).value;
        if (statuses != nullptr) {
            std::span(statuses, count)[i] = 0;
        }
    }
    return 0;
}

HWIO_FAKE_JLINK_EXPORT int HWIO_JLINK_STDCALL JLINK_GetMemZones(abi::MemZoneInfo* zones,
                                                                int maxZones) {
    State& s = state();
    const std::scoped_lock lock(s.mutex);
    const ProbeScenario* probe = s.probe();
    if (!s.connected || probe == nullptr) {
        return -1;
    }
    const auto& specs = probe->chip.zones;
    if (zones == nullptr || maxZones <= 0) {
        return static_cast<int>(specs.size());
    }
    const std::size_t count = std::min(specs.size(), static_cast<std::size_t>(maxZones));
    const auto out = std::span(zones, count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = abi::MemZoneInfo{.name = specs[i].name.c_str(),
                                  .description = specs[i].description.c_str(),
                                  .virtualAddress = specs[i].virtualAddress,
                                  .reserved = {}};
    }
    return static_cast<int>(count);
}

#endif // HWIO_FAKE_JLINK_BASIC

} // extern "C"

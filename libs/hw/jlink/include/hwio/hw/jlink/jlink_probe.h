#pragma once

// JLinkProbe - one J-Link probe and its target connection over an IJLinkApi
// (plan/features/0002-m1-jlink-rtt.md). Owned by the session thread (ADR-0031).
//
// Error mapping (cable diagnosis, 0001-architecture): no probe -> probe.not_found; the library
// cannot open it -> probe.open_failed; the target does not connect and VTref is below the
// profile's minimum -> target.no_power (a reading of exactly 0 mV only after a healthy reading;
// review R21); otherwise target.connect_failed. The library's error
// texts are appended to `detail`.
//
// Thread safety: none (one owner thread, like the IJLinkApi it uses).

#include "hwio/core/result.h"
#include "hwio/hw/jlink/clock.h"
#include "hwio/hw/jlink/jlink_api.h"
#include "hwio/hw/jlink/types.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::jlink {

// How JLinkProbe::open() configures the library.
enum class OpenMode : std::uint8_t {
    Normal,         // automatic firmware updates disabled (review fix R1)
    FirmwareUpdate, // used inside updateFirmware(): DisableAutoUpdateFW is not sent (review R11)
};

// JLinkProbe::updateFirmware(): the status before the update (Current: nothing was done) and
// whether the result was verified. Plan 0060 B4 (ADR-0428): `verified` is false when the status
// before was Unknown, so neither it nor the result could be compared (ADR-0261); `before` is then
// Current when the library had nothing to write, Unknown when it wrote.
struct FirmwareUpdateResult {
    FirmwareStatus before = FirmwareStatus::Current;
    bool verified = true;
};

struct ProbeTiming {
    int connectAttempts = 3;
    std::chrono::milliseconds connectRetryDelay{500};
    int resetDelayMs = 10; // JLINKARM_SetResetDelay before a reset (rttt: reset(ms=10))
};

class JLinkProbe {
public:
    JLinkProbe(IJLinkApi& api, Clock& clock, ProbeTiming timing = {});

    // The USB probes the library sees (network J-Links are not used for sessions; review R12).
    // Errors: probe.open_failed.
    [[nodiscard]] Result<std::vector<ProbeInfo>> list();

    // Opens the probe with `serialNumber`, or the first listed probe when nullopt, suppresses every
    // SEGGER dialog and disables the automatic firmware update (before and after Open; never
    // updates the firmware). Errors: probe.not_found, probe.open_failed.
    // A serial number that is not listed while other USB J-Links are is probe.not_found naming the
    // connected serial numbers (plan 0060 B3, diag::serialNotConnectedError()).
    // A serial number of a network J-Link is probe.not_found ("not supported for sessions yet");
    // that check lists the network J-Links only on the first failed open of a serial number
    // (review R22).
    [[nodiscard]] Result<ProbeInfo> open(std::optional<std::uint32_t> serialNumber,
                                         OpenMode mode = OpenMode::Normal);
    // Plan 0047 Amendment 1 (R2): true when the last open() failed because its serial number is a
    // network J-Link (the probe.not_found "not supported for sessions yet"); false after any other
    // open(). libs/device never refines that error (no USB scan, no usb.access_denied).
    [[nodiscard]] bool openRejectedNetworkProbe() const noexcept { return m_networkRejected; }
    // Closes the probe (no-op when not open).
    void close();
    // Closes the open probe and opens it again (same serial number and OpenMode, SWD again when it
    // was selected; the speed of setSpeed() is kept): a fresh library session whose next connect()
    // initializes the target again. Plan 0033 H5: after the target was reset during an operation
    // the old session still reports "connected" but no longer reaches it. No-op when not open.
    // `why` completes the log line. Errors: those of open() and selectSwd().
    [[nodiscard]] Status reopen(std::string_view why);
    [[nodiscard]] bool isOpen() const noexcept { return m_open; }
    // The open probe (serial number, product, firmware string).
    [[nodiscard]] const ProbeInfo& info() const noexcept { return m_info; }

    // The SWD speed: a fixed kHz, or nullopt = automatic (JLINKARM_SetSpeed(0), the default;
    // ADR-0090). Applied now and again by connect() right after `Device =`, as pylink's
    // JLink.connect() does.
    void setSpeed(std::optional<int> kiloHertz);
    // Errors: probe.open_failed.
    [[nodiscard]] Status selectSwd();

    // Connects the target MCU `deviceName` (e.g. "NRF52840_xxAA"): `Device = <name>`, the speed
    // of setSpeed() (automatic by default), then up to connectAttempts attempts, connectRetryDelay
    // apart. Errors: target.no_power (0 < VTref < minTargetMillivolts,
    // or VTref = 0 when `healthyVoltageSeen`: a reading >= minTargetMillivolts was seen on this
    // probe in this session; a probe that cannot measure VTref reports 0), target.connect_failed,
    // cancelled (stop requested).
    // `attempts` overrides connectAttempts (M4 Diagnose: one attempt, to report quickly).
    // plan 0033 H5: when this open probe already selected another device (e.g. the LTE MCU was
    // connected as NRF9151_XXCA and FICR reports an nRF9160), the probe is first closed and
    // opened again (same serial number and OpenMode, SWD again when it was selected, the speed of
    // setSpeed()): `Device =` on a connected library session does not re-initialize the target,
    // and a later flash download failed ("No CPU core or target device has been selected").
    // An attached RTT channel ends with that close. Additional errors: those of open() and
    // selectSwd().
    [[nodiscard]] Status connect(std::string_view deviceName, int minTargetMillivolts,
                                 bool healthyVoltageSeen, const std::stop_token& stop,
                                 std::optional<int> attempts = std::nullopt);

    // Target voltage. Errors: probe.io_failed (the open probe does not answer: a USB glitch or
    // an unplugged probe; review R52).
    [[nodiscard]] Result<HardwareStatus> hardwareStatus();
    // Unknown when the library cannot tell (logged).
    [[nodiscard]] FirmwareStatus firmwareStatus();
    // The probe must be open in OpenMode::Normal: its status there is the status "before" (review
    // R24). When that is not Current, the probe is reopened in OpenMode::FirmwareUpdate, updated
    // (Outdated, Unknown) or synchronized (Newer) with the library's firmware, closed, opened
    // again normally and the status re-read (review R11). Returns the status before the update
    // (Current: nothing was done). Errors: probe.firmware_update_failed (still not Current, or the
    // probe did not come back after the update), those of open(). ADR-0261: with Unknown before,
    // the status after is not compared; the vendor call's return value decides (0: nothing was
    // done, returned as Current) and the result is not verified (plan 0060 B4, ADR-0428).
    [[nodiscard]] Result<FirmwareUpdateResult> updateFirmware();

    // Plan 0058 (ADR-0410): selects the J-Link reset strategy "reset pin" for a connect under reset
    // (`enabled`; the next connect() and reset() go through the target's RESET pin) or the normal
    // strategy again. UNVERIFIED until Phase 0 P0.3: the command string and whether it holds the
    // chip in reset while connecting are to be confirmed on a STICKER (connectUnderResetCommand).
    void selectConnectUnderReset(bool enabled);
    // `JLINKARM_ExecCommand` strings of selectConnectUnderReset() (J-Link reset types of Cortex-M:
    // 0 normal, 2 reset pin).
    static constexpr std::string_view connectUnderResetCommand = "SetResetType = 2";
    static constexpr std::string_view normalResetCommand = "SetResetType = 0";

    // Resets the target; `halt` = false lets the CPU run again. Errors: target.connect_failed.
    [[nodiscard]] Status reset(bool halt);
    [[nodiscard]] Status halt();
    void go();

private:
    [[nodiscard]] std::string libraryDetail(std::string detail);
    void execCommands(std::span<const std::string_view> commands);
    void applySpeed();
    [[nodiscard]] bool isNetworkProbe(std::uint32_t serialNumber);
    // H5: closes and opens the probe again before `Device = <deviceName>` when the open library
    // session already selected another device.
    [[nodiscard]] Status reopenForDevice(std::string_view deviceName);

    IJLinkApi& m_api;
    Clock& m_clock;
    ProbeTiming m_timing;
    ProbeInfo m_info;
    bool m_open = false;
    OpenMode m_openMode = OpenMode::Normal; // of the last successful open()
    bool m_swdSelected = false;             // selectSwd() succeeded since open()
    // The device the open library session selected (`Device =`); nullopt after open() / close().
    std::optional<std::string> m_selectedDevice;
    std::optional<int> m_speed; // kHz; nullopt = automatic (ADR-0090)
    // The result of the network-J-Link check of a serial number (isNetworkProbe, review R22).
    std::optional<std::pair<std::uint32_t, bool>> m_networkCheck;
    bool m_networkRejected = false; // openRejectedNetworkProbe()
};

} // namespace hwio::jlink

#include "hwio/core/error.h"

#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"

#include <QCoreApplication>
#include <QtTranslation>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace hwio {

namespace {

consteval bool errorTableIndexMatchesEnum() {
    for (std::size_t i = 0; i < errorTable.size(); ++i) {
        if (static_cast<std::size_t>(errorTable.at(i).code) != i) {
            return false;
        }
    }
    return true;
}

consteval bool isIdChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_';
}

consteval bool errorTableIdsValid() {
    for (std::size_t i = 0; i < errorTable.size(); ++i) {
        const std::string_view id = errorTable.at(i).id;
        if (id.empty() || !std::ranges::all_of(id, isIdChar)) {
            return false;
        }
        for (std::size_t j = i + 1; j < errorTable.size(); ++j) {
            if (errorTable.at(j).id == id) {
                return false;
            }
        }
    }
    return true;
}

static_assert(errorTableIndexMatchesEnum(),
              "errorTable: the index of each row must equal its ErrorCode value");
static_assert(errorTableIdsValid(),
              "errorTable: ids must be unique, non-empty, lowercase dotted strings");
// Every enumerator has a row. The switch has no default, so -Wswitch (an error with -Werror) fails
// the build until a new ErrorCode is listed here; the static_assert then requires its row.
consteval bool isEnumerator(ErrorCode code) {
    switch (code) {
    case ErrorCode::InternalUnexpected:
    case ErrorCode::InternalQueueFull:
    case ErrorCode::UsageInvalidArgument:
    case ErrorCode::IoFileNotFound:
    case ErrorCode::IoReadFailed:
    case ErrorCode::IoWriteFailed:
    case ErrorCode::SettingsNewerSchema:
    case ErrorCode::Timeout:
    case ErrorCode::Cancelled:
    case ErrorCode::DependencyJLinkNotFound:
    case ErrorCode::DependencyJLinkLoadFailed:
    case ErrorCode::DependencyJLinkTooOld:
    case ErrorCode::ProbeNotFound:
    case ErrorCode::ProbeInUseByOtherProcess:
    case ErrorCode::ProbeOpenFailed:
    case ErrorCode::ProbeFirmwareOutdated:
    case ErrorCode::TargetNoPower:
    case ErrorCode::TargetConnectFailed:
    case ErrorCode::TargetRttNotFound:
    case ErrorCode::TargetRttBufferNotFound:
    case ErrorCode::TargetRttWriteTimeout:
    case ErrorCode::TargetRttReadFailed:
    case ErrorCode::InternalSessionLimit:
    case ErrorCode::UsageConfirmationRequired:
    case ErrorCode::TargetRttWriteFailed:
    case ErrorCode::ProbeFirmwareUpdateFailed:
    case ErrorCode::TargetNotConnected:
    case ErrorCode::FirmwareHexParseError:
    case ErrorCode::FirmwareInvalidImage:
    case ErrorCode::FirmwareOutOfRange:
    case ErrorCode::FirmwareUicrInImage:
    case ErrorCode::FirmwareVerifyFailed:
    case ErrorCode::FirmwareNotFoundInCatalog:
    case ErrorCode::FirmwareModemUpdateFailed:
    case ErrorCode::NetworkDownloadFailed:
    case ErrorCode::TargetWrongFamily:
    case ErrorCode::TargetProtected:
    case ErrorCode::TargetProgramFailed:
    case ErrorCode::TargetEraseFailed:
    case ErrorCode::TargetRecoverFailed:
    case ErrorCode::PibInvalid:
    case ErrorCode::DependencyNrfUtilNotFound:
    case ErrorCode::DependencyNrfUtilDeviceMissing:
    case ErrorCode::DependencyNrfUtilTooOld:
    case ErrorCode::InternalBusy:
    case ErrorCode::ProbeIoFailed:
    case ErrorCode::UsbAccessDenied:
    case ErrorCode::ProbeHeldByProgram:
    case ErrorCode::DiagReportWriteFailed:
    case ErrorCode::DiagCheckTimeout:
    case ErrorCode::BleAdapterNotFound:
    case ErrorCode::BleAdapterOff:
    case ErrorCode::BlePermissionDenied:
    case ErrorCode::BleStackUnavailable:
    case ErrorCode::BleDeviceNotFound:
    case ErrorCode::BleConnectFailed:
    case ErrorCode::BleServiceNotFound:
    case ErrorCode::BleNotPaired:
    case ErrorCode::BlePairingFailed:
    case ErrorCode::BlePairingNotSupported:
    case ErrorCode::BleWriteFailed:
    case ErrorCode::BleWriteTimeout:
    case ErrorCode::BleDisconnected:
    case ErrorCode::BleInUseByOtherProcess:
    case ErrorCode::BleNoPairingAgent:
    case ErrorCode::McpPortInUse:
    case ErrorCode::McpListenFailed:
    case ErrorCode::McpTokenFile:
    case ErrorCode::McpToolNotAllowed:
    case ErrorCode::McpConsentDenied:
    case ErrorCode::McpConsentTimeout:
    case ErrorCode::McpDeviceAmbiguous:
    case ErrorCode::McpDeviceNotOpen:
    case ErrorCode::McpCapabilityMissing:
    case ErrorCode::McpTooManyRequests:
    case ErrorCode::TargetNotHalted:
    case ErrorCode::TargetAddressOutOfRange:
    case ErrorCode::TargetMemoryAccessFailed:
    case ErrorCode::IoFileExists:
    case ErrorCode::DependencyJLinkFunctionMissing:
    case ErrorCode::FirmwareChecksumMismatch:
    case ErrorCode::UpdateNetwork:
    case ErrorCode::UpdateRateLimited:
    case ErrorCode::UpdateBadResponse:
    case ErrorCode::UpdateTooLarge:
    case ErrorCode::McpToFileNotAllowed:
    case ErrorCode::CliFileIsSymlink:
    case ErrorCode::UsbWorldAccessible:
    case ErrorCode::TargetOtherConnector:
    case ErrorCode::TargetResetDuringUpdate:
    case ErrorCode::TargetWrongChip:
    case ErrorCode::TargetPermanentlyProtected:
    case ErrorCode::TargetUnlockFailed:
    case ErrorCode::FirmwareBinAddressRequired:
    case ErrorCode::RemoteRelayUnreachable:
    case ErrorCode::RemoteCodeInvalid:
    case ErrorCode::RemoteCodeCollision:
    case ErrorCode::RemoteJoinNotAllowed:
    case ErrorCode::RemoteHostEnded:
    case ErrorCode::RemoteOperationDenied:
    case ErrorCode::RemoteOperationUnsupportedPeer:
    case ErrorCode::RemoteFirmwareNotInCatalog:
    case ErrorCode::RemoteProtocolError:
    case ErrorCode::RemoteApplicationNotRestored:
    case ErrorCode::DependencyPcscNotFound:
    case ErrorCode::DependencyCryptoNotFound:
    case ErrorCode::NfcNoReader:
    case ErrorCode::NfcReaderUnsupported:
    case ErrorCode::NfcReaderInUse:
    case ErrorCode::NfcReaderFailed:
    case ErrorCode::NfcNoTag:
    case ErrorCode::NfcTagLost:
    case ErrorCode::StickerNoPower:
    case ErrorCode::StickerLegacyFirmware:
    case ErrorCode::StickerUnsupportedConfigVersion:
    case ErrorCode::StickerUnknownDevice:
    case ErrorCode::StickerRejected:
    case ErrorCode::StickerNoReply:
    case ErrorCode::StickerDeviceError:
    case ErrorCode::StickerKeysFileInvalid:
    case ErrorCode::StickerKeysWriteFailed:
    case ErrorCode::StickerOutcomeUnknown:
    case ErrorCode::CryptoAuthFailed:
    case ErrorCode::TargetLowVoltage:
    case ErrorCode::RemoteTargetUnsupported:
    case ErrorCode::RemoteCommandRefused:
    case ErrorCode::RemoteCommandNotDelivered:
    case ErrorCode::RemoteWaitingForCustomer:
    case ErrorCode::ProbeDriverMissing:
    case ErrorCode::StickerFirmwareNotAnswering:
    case ErrorCode::TargetUnlockNotAvailable:
    case ErrorCode::StickerDbUnavailable:
    case ErrorCode::StickerDbBusy:
    case ErrorCode::StickerDbImportInvalid:
    case ErrorCode::StickerDbKeyUnavailable:
    case ErrorCode::TargetUnknownPart:
    case ErrorCode::TargetFamilyNotSupported:
        return true;
    }
    return false;
}

consteval bool everyEnumeratorHasRow() {
    using Underlying = std::underlying_type_t<ErrorCode>;
    for (std::size_t value = 0; value <= std::numeric_limits<Underlying>::max(); ++value) {
        if (isEnumerator(static_cast<ErrorCode>(value)) && value >= errorTable.size()) {
            return false;
        }
    }
    return true;
}

static_assert(everyEnumeratorHasRow(), "errorTable: every ErrorCode enumerator must have a row");

// ---- default texts (ADR-0027: translated at creation, context "hwio::core") ---------------------

struct SourceText {
    const char* source;
    const char* comment;
};

struct DefaultTexts {
    ErrorCode code = ErrorCode::InternalUnexpected;
    SourceText message{};
    SourceText cause{};
    SourceText suggestion{};
    std::optional<WizardId> wizard = std::nullopt; // the wizard that helps to fix it (M4)
};

// One row per ErrorCode, in enum order (checked below). No placeholders: values go into `detail`,
// or the call site builds its own text with %1 placeholders (e.g. hwio::jlink, hwio::device).
constexpr std::array defaultTexts{
    DefaultTexts{
        .code = ErrorCode::InternalUnexpected,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "An unexpected internal error occurred.",
                                      "internal.unexpected message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "This is a bug in HARDWARIO Monitor.",
                                    "internal.unexpected cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Please report it with the log file (see Details).",
                               "internal.unexpected suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::InternalQueueFull,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "An internal buffer is full.",
                                      "internal.queue_full message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "This is a bug in HARDWARIO Monitor or the computer is overloaded.",
            "internal.queue_full cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Please report it with the log file (see Details).",
                               "internal.queue_full suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::UsageInvalidArgument,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "An argument or option is invalid.",
                                      "usage.invalid_argument message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The request contains a value that is not supported.",
                               "usage.invalid_argument cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Check the arguments and try again.",
                                         "usage.invalid_argument suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::IoFileNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The file was not found.",
                                      "io.file_not_found message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The path is wrong or the file was moved or deleted.",
                               "io.file_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Check the file path (see Details).",
                                         "io.file_not_found suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::IoReadFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The file could not be read.",
                                      "io.read_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "You do not have permission to read it or the disk reported an error.",
            "io.read_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Check the file path and its permissions (see Details).",
                                         "io.read_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::IoWriteFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The file could not be written.",
                                      "io.write_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The disk is full or read-only, or you do not have permission to write.",
            "io.write_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the path, the free disk space and the permissions (see Details).",
            "io.write_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::SettingsNewerSchema,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core", "Settings were written by a newer version and are opened read-only.",
            "settings.newer_schema message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "An older version of HARDWARIO Monitor is running now.",
                                    "settings.newer_schema cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Changes will not be saved; update HARDWARIO Monitor.",
                               "settings.newer_schema suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::Timeout,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The operation timed out.", "timeout message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The other side did not respond in time.",
                                    "timeout cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Try it again.", "timeout suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::Cancelled,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Cancelled by user.", "cancelled message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The operation was stopped before it finished.",
                                    "cancelled cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Run the operation again if needed.",
                                         "cancelled suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::DependencyJLinkNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "SEGGER J-Link Software was not found.",
                                      "dependency.jlink_not_found message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "It is not installed, or it is installed in a non-standard location.",
            "dependency.jlink_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Install J-Link Software 8.00 or newer, or set its path with --jlink-library.",
            "dependency.jlink_not_found suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::DependencyJLinkLoadFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link library could not be loaded.",
                                      "dependency.jlink_load_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The installation is damaged, is for another processor "
                                    "architecture, or lacks a required function.",
                                    "dependency.jlink_load_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Reinstall J-Link Software.",
                                         "dependency.jlink_load_failed suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::DependencyJLinkTooOld,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link Software is too old.",
                                      "dependency.jlink_too_old message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "HARDWARIO Monitor needs J-Link Software 8.00 or newer.",
                                    "dependency.jlink_too_old cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Install the current J-Link Software.",
                                         "dependency.jlink_too_old suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::ProbeNotFound,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "No J-Link probe found.", "probe.not_found message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The USB cable is disconnected or the J-Link is not powered.",
                                    "probe.not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Check the USB cable between the J-Link and the computer.",
                                         "probe.not_found suggestion"),
        .wizard = WizardId::ConnectDevice,
    },
    DefaultTexts{
        .code = ErrorCode::ProbeInUseByOtherProcess,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link is used by another program.",
                                      "probe.in_use_by_other_process message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Another HARDWARIO Monitor window or hwio command is using it.",
                                    "probe.in_use_by_other_process cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Close the other program, or choose another J-Link.",
                               "probe.in_use_by_other_process suggestion"),
        .wizard = WizardId::Troubleshooting, // M4 (plan/features/0007)
    },
    DefaultTexts{
        .code = ErrorCode::ProbeOpenFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link probe could not be opened.",
                                      "probe.open_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "It is used by another program or session, or the USB "
                                    "permissions are missing (Linux udev rules).",
                                    "probe.open_failed cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Close other programs using the J-Link and try again.",
                               "probe.open_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::ProbeFirmwareOutdated,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link firmware is outdated.",
                                      "probe.firmware_outdated message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The J-Link firmware differs from the firmware bundled with the J-Link Software.",
            "probe.firmware_outdated cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Run `hwio jlink update-firmware`.",
                                         "probe.firmware_outdated suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetNoPower,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The device has no power.", "target.no_power message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The device is not powered or the flat cable is disconnected.",
                                    "target.no_power cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Power the device and check the flat cable.",
                                         "target.no_power suggestion"),
        .wizard = WizardId::ConnectDevice,
    },
    DefaultTexts{
        .code = ErrorCode::TargetConnectFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Could not connect to the device.",
                                      "target.connect_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The flat cable is disconnected or in the wrong connector, or "
                                    "the MCU is in a low-power or protected state.",
                                    "target.connect_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Check the flat cable between the J-Link and the device.",
                                         "target.connect_failed suggestion"),
        .wizard = WizardId::ConnectDevice,
    },
    DefaultTexts{
        .code = ErrorCode::TargetRttNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device's console (RTT) was not found.",
                                      "target.rtt_not_found message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The firmware has no RTT console, is still booting, or the CPU is halted.",
            "target.rtt_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Reset the device or flash firmware with RTT console support.",
            "target.rtt_not_found suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetRttBufferNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "An RTT buffer was not found.",
                                      "target.rtt_buffer_not_found message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The firmware is older or different.",
                                    "target.rtt_buffer_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Use firmware with the CHESTER shell.",
                                         "target.rtt_buffer_not_found suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetRttWriteTimeout,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device is not reading commands.",
                                      "target.rtt_write_timeout message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The firmware is hung or its shell is disabled.",
                                    "target.rtt_write_timeout cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Reset the device.",
                                         "target.rtt_write_timeout suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetRttReadFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Reading from the device failed.",
                                      "target.rtt_read_failed message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "A cable was disconnected or the device was reset.",
                               "target.rtt_read_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the cables; the console reconnects automatically if enabled.",
            "target.rtt_read_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::InternalSessionLimit,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Too many devices are open (max 8).",
                                      "internal.session_limit message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "HARDWARIO Monitor works with at most 8 devices at the same time.",
            "internal.session_limit cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Close a device first.",
                                         "internal.session_limit suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::UsageConfirmationRequired,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "This operation needs confirmation.",
                                      "usage.confirmation_required message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The command runs non-interactively, so it cannot ask.",
                                    "usage.confirmation_required cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Re-run with --yes.",
                                         "usage.confirmation_required suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::TargetRttWriteFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Writing to the device failed.",
                                      "target.rtt_write_failed message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "A cable was disconnected or the device was reset.",
                               "target.rtt_write_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the cables; the console reconnects automatically if enabled.",
            "target.rtt_write_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::ProbeFirmwareUpdateFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link firmware could not be updated.",
                                      "probe.firmware_update_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The update failed or the probe still reports a firmware different from the library's.",
            "probe.firmware_update_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Disconnect and reconnect the J-Link, then run `hwio jlink update-firmware` again.",
            "probe.firmware_update_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetNotConnected,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device is not connected.",
                                      "target.not_connected message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The console is disconnected or still reconnecting.",
                               "target.not_connected cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Reconnect the console (F4).",
                                         "target.not_connected suggestion"),
        .wizard = WizardId::ConnectDevice,
    },
    // ---- M2 (plan/features/0003-m2-flashing.md) ----
    DefaultTexts{
        .code = ErrorCode::FirmwareHexParseError,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The firmware file is not a valid HEX file.",
                                      "firmware.hex_parse_error message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The file is damaged or it is not a HEX file.",
                                    "firmware.hex_parse_error cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Use the .hex file produced by the build or download it again.",
            "firmware.hex_parse_error suggestion"),
        .wizard = WizardId::FlashFirmware,
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareInvalidImage,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The file is not a supported firmware file.",
                                      "firmware.invalid_image message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "It is not a CHESTER LTE bundle, a modem firmware zip or a HEX "
                                    "file, or the zip exceeds the safety limits.",
                                    "firmware.invalid_image cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Use a CHESTER .hex file or LTE bundle (.zip).",
                               "firmware.invalid_image suggestion"),
        .wizard = WizardId::FlashFirmware,
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareOutOfRange,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The firmware does not fit the MCU.",
                                      "firmware.out_of_range message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The image was built for another MCU.",
                                    "firmware.out_of_range cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Check that the firmware is for this MCU.",
                                         "firmware.out_of_range suggestion"),
        .wizard = WizardId::FlashFirmware,
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareUicrInImage,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The firmware also writes the UICR configuration area.",
                                      "firmware.uicr_in_image message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The build includes UICR settings.",
                                    "firmware.uicr_in_image cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Re-run with --allow-uicr if this is intended; the "
                                         "Product Information Block is kept.",
                                         "firmware.uicr_in_image suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareVerifyFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Verification of the written firmware failed.",
                                      "firmware.verify_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The connection is unstable, or the flash is protected or faulty.",
            "firmware.verify_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Flash again; if it repeats, lower the J-Link speed or check the cables.",
            "firmware.verify_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareNotFoundInCatalog,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The firmware was not found in the catalog.",
                                      "firmware.not_found_in_catalog message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The firmware ID is wrong or it was deleted.",
                                    "firmware.not_found_in_catalog cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Check the firmware ID.",
                                         "firmware.not_found_in_catalog suggestion"),
        .wizard = WizardId::FlashFirmware,
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareModemUpdateFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The modem firmware update failed.",
                                      "firmware.modem_update_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The modem firmware zip is wrong, the connection was lost, or "
                                    "nRF Util reported an error (see Details).",
                                    "firmware.modem_update_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the cable and power, then flash the modem firmware again.",
            "firmware.modem_update_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::NetworkDownloadFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Downloading the firmware failed.",
                                      "network.download_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "There is no internet connection, a proxy blocks it, or the server failed.",
            "network.download_failed cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Check the internet connection and try again.",
                               "network.download_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::TargetWrongFamily,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The J-Link is connected to another MCU.",
                                      "target.wrong_family message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The J-Link is connected to the other connector of the device.",
                                    "target.wrong_family cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Connect the J-Link to the connector of the MCU you want to program.",
            "target.wrong_family suggestion"),
        .wizard = WizardId::ConnectDevice,
    },
    DefaultTexts{
        .code = ErrorCode::TargetProtected,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The MCU is read-back protected.",
                                      "target.protected message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "Access port protection (APPROTECT) is enabled.",
                                    "target.protected cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Recover the MCU (this erases it), then flash it again.",
                                         "target.protected suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetProgramFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Programming the MCU failed.",
                                      "target.program_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The connection was lost, the power is low or the MCU is protected.",
            "target.program_failed cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Check the cables and power, then try again.",
                               "target.program_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetEraseFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Erasing the MCU failed.",
                                      "target.erase_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The connection was lost, the power is low or the MCU is protected.",
            "target.erase_failed cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Check the cables and power, then try again.",
                               "target.erase_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::TargetRecoverFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Recovering the MCU failed.",
                                      "target.recover_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The device has no power or its control access port does "
                                    "not answer.",
                                    "target.recover_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Power-cycle the device and try again.",
                                         "target.recover_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::PibInvalid,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The Product Information Block is missing or damaged.",
                               "pib.invalid message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "It was never written, or it was erased by a full erase or a "
                                    "recover.",
                                    "pib.invalid cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Contact HARDWARIO support to restore it.",
                                         "pib.invalid suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::DependencyNrfUtilNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "nRF Util was not found.",
                                      "dependency.nrfutil_not_found message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "It is not installed; it is needed only for the modem firmware.",
            "dependency.nrfutil_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Install nRF Util and its device command, or set its path with --nrfutil.",
            "dependency.nrfutil_not_found suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::DependencyNrfUtilDeviceMissing,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The nRF Util device command is not installed.",
                                      "dependency.nrfutil_device_missing message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "nRF Util is installed without its device command.",
                               "dependency.nrfutil_device_missing cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Run `nrfutil install device`.",
                                         "dependency.nrfutil_device_missing suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::DependencyNrfUtilTooOld,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "nRF Util is too old.",
                                      "dependency.nrfutil_too_old message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "HARDWARIO Monitor needs a newer nRF Util or device command.",
                                    "dependency.nrfutil_too_old cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Run `nrfutil self-upgrade` and `nrfutil upgrade device`.",
                                         "dependency.nrfutil_too_old suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::InternalBusy,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Another operation is running on this device.",
                                      "internal.busy message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "Only one operation can run at a time.",
                                    "internal.busy cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Wait for it to finish or cancel it.",
                                         "internal.busy suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::ProbeIoFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Communication with the J-Link failed.",
                                      "probe.io_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The J-Link did not answer: a USB glitch, or the USB cable was disconnected.",
            "probe.io_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Check the USB cable between the J-Link and the computer; the console reconnects "
            "automatically if enabled.",
            "probe.io_failed suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    // M4 (plan/features/0007-m4-wizard-framework-diagnostics.md, ADR-0072, ADR-0073, ADR-0075)
    DefaultTexts{
        .code = ErrorCode::UsbAccessDenied,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core", "This computer does not allow access to the J-Link (USB permissions).",
            "usb.access_denied message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The udev rule for SEGGER devices is missing.",
                                    "usb.access_denied cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Install the udev rule shown in the setup wizard, then reconnect the J-Link. The rule "
            "gives access only to the user logged in at this computer; users connected only over "
            "SSH need their own udev rule.",
            "usb.access_denied suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    DefaultTexts{
        .code = ErrorCode::ProbeHeldByProgram,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "Another program is running and may be using the J-Link.",
                                      "probe.held_by_program message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Another debugging or programming tool keeps the probe open.",
                                    "probe.held_by_program cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Close the other program and try again.",
                                         "probe.held_by_program suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    DefaultTexts{
        .code = ErrorCode::DiagReportWriteFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The diagnostic report could not be saved.",
                                      "diag.report_write_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The folder is not writable or the disk is full.",
                                    "diag.report_write_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Choose another folder.",
                                         "diag.report_write_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::DiagCheckTimeout,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "A check did not finish in time.",
                                      "diag.check_timeout message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The system is slow or a tool does not answer.",
                                    "diag.check_timeout cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Run the checks again.",
                                         "diag.check_timeout suggestion"),
    },
    // ---- M5 (plan/features/0011-m5-ble-backend-cli.md) ----
    DefaultTexts{
        .code = ErrorCode::BleAdapterNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "No Bluetooth adapter was found.",
                                      "ble.adapter_not_found message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The computer has no Bluetooth or it is disabled in the system.",
            "ble.adapter_not_found cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Enable Bluetooth or connect a USB Bluetooth adapter.",
                               "ble.adapter_not_found suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleAdapterOff,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "Bluetooth is turned off.", "ble.adapter_off message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Bluetooth is turned off in the system settings or with a hardware switch.",
            "ble.adapter_off cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Turn Bluetooth on in the system settings.",
                                         "ble.adapter_off suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BlePermissionDenied,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "HARDWARIO Monitor is not allowed to use Bluetooth.",
                               "ble.permission_denied message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "Bluetooth access was denied in the privacy settings.",
                               "ble.permission_denied cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Allow Bluetooth for HARDWARIO Monitor (or your terminal) "
                                         "in System Settings → Privacy & Security → Bluetooth.",
                                         "ble.permission_denied suggestion"),
        // ADR-0250: no wizard until the setup wizard's Bluetooth step (plan 0032) exists; 0032
        // restores WizardId::FirstRunSetup.
        .wizard = std::nullopt,
    },
    DefaultTexts{
        .code = ErrorCode::BleStackUnavailable,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The Bluetooth service of the system is not available.",
                                      "ble.stack_unavailable message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The Bluetooth service of the system (BlueZ on Linux) is not running.",
            "ble.stack_unavailable cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Start the Bluetooth service: `sudo systemctl start bluetooth`.",
            "ble.stack_unavailable suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleDeviceNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The Bluetooth device was not found.",
                                      "ble.device_not_found message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The device is out of range, turned off or its Bluetooth is disabled.",
            "ble.device_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Bring the device closer and make sure its Bluetooth is on.",
            "ble.device_not_found suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleConnectFailed,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "Could not connect to the device over Bluetooth.",
                               "ble.connect_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The signal is weak or the device is busy with another connection.",
            "ble.connect_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Move closer, disconnect other phones or computers from the device and try again.",
            "ble.connect_failed suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleServiceNotFound,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The device does not offer the console service (NUS).",
                               "ble.service_not_found message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The firmware has no Bluetooth shell.",
                                    "ble.service_not_found cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Use firmware with the Bluetooth console enabled.",
                               "ble.service_not_found suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleNotPaired,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device is not paired with this computer.",
                                      "ble.not_paired message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Pairing was cancelled, failed or was removed on one side.",
                                    "ble.not_paired cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Pair the device: enter its passkey when the system asks.",
                                         "ble.not_paired suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BlePairingFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Pairing with the device failed.",
                                      "ble.pairing_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "A wrong passkey, a timeout or a stale bond on one side.",
                                    "ble.pairing_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Remove the device in the system Bluetooth settings and pair again.",
            "ble.pairing_failed suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BlePairingNotSupported,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "This system pairs Bluetooth devices only when connecting.",
                                      "ble.pairing_not_supported message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "macOS pairs a device automatically when it connects.",
                               "ble.pairing_not_supported cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Connect to the device; macOS asks for the passkey.",
                               "ble.pairing_not_supported suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::BleWriteFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Sending to the device over Bluetooth failed.",
                                      "ble.write_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The link was lost during the write.",
                                    "ble.write_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Reconnect.", "ble.write_failed suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleWriteTimeout,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device is not reading commands.",
                                      "ble.write_timeout message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The firmware is busy or the link is stalled.",
                                    "ble.write_timeout cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Reconnect; if it repeats, restart the device.",
                               "ble.write_timeout suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleDisconnected,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The Bluetooth connection to the device was lost.",
                               "ble.disconnected message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The device is out of range, was restarted or turned off.",
                                    "ble.disconnected cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Bring the device closer; the console reconnects automatically if enabled.",
            "ble.disconnected suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::BleInUseByOtherProcess,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device is used by another program.",
                                      "ble.in_use_by_other_process message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "Another HARDWARIO Monitor window or `hwio` command is connected to it.",
            "ble.in_use_by_other_process cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Close the other program.",
                                         "ble.in_use_by_other_process suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::BleNoPairingAgent,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "No program is ready to ask for the Bluetooth passkey.",
                                      "ble.no_pairing_agent message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "No pairing agent is running (on GNOME the agent may only be active in Settings → "
            "Bluetooth).",
            "ble.no_pairing_agent cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Pair the device from the system Bluetooth settings, or with bluetoothctl: "
            "`agent KeyboardOnly`, `default-agent`, `pair <id>`.",
            "ble.no_pairing_agent suggestion"),
        .wizard = WizardId::BlePairing,
    },
    DefaultTexts{
        .code = ErrorCode::McpPortInUse,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The MCP port is already in use.",
                                      "mcp.port_in_use message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Another HARDWARIO Monitor, `hwio mcp --http` or another MCP "
                                    "server (for example rttt) is listening on it.",
                                    "mcp.port_in_use cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Stop the other server or choose another port with --port.",
            "mcp.port_in_use suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpListenFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The MCP server could not start.",
                                      "mcp.listen_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The operating system refused to open the listening socket on 127.0.0.1.",
            "mcp.listen_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Choose another port with --port.",
                                         "mcp.listen_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpTokenFile,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The MCP token file cannot be read or created.",
                                      "mcp.token_file message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The file or its folder has the wrong permissions, or the file "
                                    "does not contain a valid token.",
                                    "mcp.token_file cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the file permissions, or delete the file to create a new token.",
            "mcp.token_file suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpToolNotAllowed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "This MCP tool is not allowed by the server.",
                                      "mcp.tool_not_allowed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Destructive tools must be allowed when the server starts.",
                                    "mcp.tool_not_allowed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Start the server with --allow and the tool's category, or with --allow all.",
            "mcp.tool_not_allowed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpConsentDenied,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The user did not allow this action.",
                                      "mcp.consent_denied message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The user declined the permission request in HARDWARIO Monitor.",
            "mcp.consent_denied cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Ask the user to allow it in HARDWARIO Monitor.",
                               "mcp.consent_denied suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpConsentTimeout,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Nobody answered the permission request.",
                                      "mcp.consent_timeout message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The permission request in HARDWARIO Monitor was not answered within 2 minutes.",
            "mcp.consent_timeout cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Ask the user to watch HARDWARIO Monitor and try again.",
                                         "mcp.consent_timeout suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpDeviceAmbiguous,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Several devices are connected and the tool does not know which one to use.",
            "mcp.device_ambiguous message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The device argument was left out while more than one device is open.",
            "mcp.device_ambiguous cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Pass the device argument; list_devices shows the ids.",
                                         "mcp.device_ambiguous suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpDeviceNotOpen,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The device is not connected.",
                                      "mcp.device_not_open message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "It was never connected, it was disconnected, or its tab was closed.",
            "mcp.device_not_open cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Call connect first.",
                                         "mcp.device_not_open suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpCapabilityMissing,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "This tool needs a J-Link connection.",
                                      "mcp.capability_missing message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The device is connected over Bluetooth, which provides only the console.",
            "mcp.capability_missing cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Connect the device with a J-Link probe.",
                                         "mcp.capability_missing suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::McpTooManyRequests,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Too many MCP requests are running.",
                                      "mcp.too_many_requests message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The server runs at most 32 tool calls at the same time.",
                                    "mcp.too_many_requests cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Wait for running calls to finish and try again.",
                               "mcp.too_many_requests suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::TargetNotHalted,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The CPU is running.", "target.not_halted message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "Registers can be read only while the core is halted.",
                               "target.not_halted cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Halt the core first.",
                                         "target.not_halted suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::TargetAddressOutOfRange,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The address range is not allowed for this operation.",
                               "target.address_out_of_range message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Memory writes are allowed only in the RAM and peripheral ranges of the target.",
            "target.address_out_of_range cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Use an address inside the RAM or peripheral ranges of the target.",
            "target.address_out_of_range suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::TargetMemoryAccessFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Reading or writing target memory failed.",
                                      "target.memory_access_failed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The address is not mapped, or the core is in a fault state.",
                                    "target.memory_access_failed cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Check the address and try again after a reset.",
                               "target.memory_access_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::IoFileExists,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The output file already exists.",
                                      "io.file_exists message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Existing files are never overwritten by this command.",
                                    "io.file_exists cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Choose a new file name or delete the file first.",
                               "io.file_exists suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::DependencyJLinkFunctionMissing,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The installed J-Link software does not provide a function this operation needs.",
            "dependency.jlink_function_missing message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The J-Link library is older than, or different from, the "
                                    "versions HARDWARIO Monitor was tested with.",
                                    "dependency.jlink_function_missing cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Install the latest J-Link Software and Documentation Pack.",
            "dependency.jlink_function_missing suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::FirmwareChecksumMismatch,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The downloaded firmware is damaged (checksum mismatch).",
                                      "firmware.checksum_mismatch message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The file was changed or damaged during the download.",
                               "firmware.checksum_mismatch cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Try again; if it repeats, report it to HARDWARIO.",
                               "firmware.checksum_mismatch suggestion"),
        .wizard = std::nullopt,
    },
    // M7 update check (plan/features/0016, ADR-0116).
    DefaultTexts{
        .code = ErrorCode::UpdateNetwork,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Could not reach GitHub to check for updates.",
                                      "update.network message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "There is no internet connection, or a firewall or proxy blocks GitHub.",
            "update.network cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Check your connection or try again later.",
                                         "update.network suggestion"),
        .wizard = std::nullopt,
    },
    DefaultTexts{
        .code = ErrorCode::UpdateRateLimited,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "GitHub temporarily refused the update check.",
                                      "update.rate_limited message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "GitHub limits how often a network address may ask; other computers on the same "
            "network may have used up the limit.",
            "update.rate_limited cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Try again in an hour.",
                                         "update.rate_limited suggestion"),
        .wizard = std::nullopt,
    },
    DefaultTexts{
        .code = ErrorCode::UpdateBadResponse,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The update information from GitHub could not be read.",
                                      "update.bad_response message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "GitHub sent an unexpected answer, or a proxy changed it.",
                                    "update.bad_response cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core",
                               "Try again later; if it persists, check the releases page: "
                               "https://github.com/hardwario/monitor/releases",
                               "update.bad_response suggestion"),
        .wizard = std::nullopt,
    },
    // Plan 0016: an internal bound was hit; reported with the bad_response texts (the bound in
    // `detail`).
    DefaultTexts{
        .code = ErrorCode::UpdateTooLarge,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The update information from GitHub could not be read.",
                                      "update.bad_response message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "GitHub sent an unexpected answer, or a proxy changed it.",
                                    "update.bad_response cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core",
                               "Try again later; if it persists, check the releases page: "
                               "https://github.com/hardwario/monitor/releases",
                               "update.bad_response suggestion"),
        .wizard = std::nullopt,
    },
    // Security fixes round 1 (plan/features/0025-security-fixes-round-1.md). The MCP tool replaces
    // the message with one that names the dump folder (ADR-0182).
    DefaultTexts{
        .code = ErrorCode::McpToFileNotAllowed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The file name must be a plain name.",
                                      "mcp.to_file_not_allowed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Memory dumps are written only into the server's dump folder.",
                                    "mcp.to_file_not_allowed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Use a plain file name such as flash.bin, or start the server with --dump-dir DIR.",
            "mcp.to_file_not_allowed suggestion"),
        .wizard = std::nullopt,
    },
    DefaultTexts{
        .code = ErrorCode::CliFileIsSymlink,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The output file is a symbolic link.",
                                      "cli.file_is_symlink message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "Symbolic links are never followed or replaced, even with --force.",
            "cli.file_is_symlink cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Choose another file name or remove the link first.",
                               "cli.file_is_symlink suggestion"),
        .wizard = std::nullopt,
    },
    // Review round 1, R1 (ADR-0185 amendment, decided 2026-11-02): a doctor warning.
    DefaultTexts{
        .code = ErrorCode::UsbWorldAccessible,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Every user account on this computer can use the J-Link (USB permissions).",
            "usb.world_accessible message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "A udev rule, usually /etc/udev/rules.d/99-jlink.rules from the SEGGER J-Link "
            "Software, makes the probe accessible to all accounts.",
            "usb.world_accessible cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Remove that rule (or its MODE=\"0666\"), install the rule shown in the setup wizard, "
            "then reconnect the J-Link. A J-Link Software update may install the rule again.",
            "usb.world_accessible suggestion"),
        .wizard = WizardId::FirstRunSetup,
    },
    // Plan 0033 (ADR-0233): a J-Link tab whose cable is on another MCU's connector. The device
    // layer names the MCUs ("The J-Link is connected to the LTE MCU.").
    DefaultTexts{
        .code = ErrorCode::TargetOtherConnector,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The J-Link is connected to another MCU of the device.",
                                      "target.other_connector message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The console runs on another MCU; the J-Link cable is on the other connector.",
            "target.other_connector cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Move the J-Link cable to the connector of the console's MCU, or update the LTE "
            "firmware.",
            "target.other_connector suggestion"),
        .wizard = WizardId::LteUpdate,
    },
    // Plan 0033 H5 (ADR-0273): the reset-pin bit of the MCU's reset reason register was set after
    // a failed LTE update step: something outside the J-Link reset the MCU (on CHESTER the
    // application firmware resets an LTE MCU that does not answer).
    DefaultTexts{
        .code = ErrorCode::TargetResetDuringUpdate,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The LTE MCU was reset during the update.",
                                      "target.reset_during_update message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The application firmware on the application MCU reset the LTE MCU through its reset "
            "pin while the LTE MCU was being updated.",
            "target.reset_during_update cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Use the guided update, which stops the application first: Flash › Update LTE "
            "firmware… in the desktop app, or `hwio chester lte flash --guided`.",
            "target.reset_during_update suggestion"),
        .wizard = WizardId::LteUpdate,
    },
    // Plan 0039 (ADR-0275): the chip's DBGMCU_IDCODE / flash size is not the chosen STM32 part. The
    // device layer names both chips.
    DefaultTexts{
        .code = ErrorCode::TargetWrongChip,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The connected chip is not the selected one.",
                                      "target.wrong_chip message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The probe is connected to another chip, or a different chip was chosen.",
            "target.wrong_chip cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Check that the cable is on the right connector, or choose the found chip.",
            "target.wrong_chip suggestion"),
        .wizard = std::nullopt,
    },
    // Plan 0039 (ADR-0276): STM32 RDP level 2.
    DefaultTexts{
        .code = ErrorCode::TargetPermanentlyProtected,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "This chip is permanently locked (RDP level 2) and cannot be reprogrammed.",
            "target.permanently_protected message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Its read-out protection was set to level 2, which cannot be "
                                    "undone.",
                                    "target.permanently_protected cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Replace the chip or the module.",
                                         "target.permanently_protected suggestion"),
        .wizard = std::nullopt,
    },
    // Plan 0039 (ADR-0276, ADR-0353): the RDP level 1 -> 0 regression did not reach level 0.
    DefaultTexts{
        .code = ErrorCode::TargetUnlockFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Unlocking the chip failed.",
                                      "target.unlock_failed message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The read-out protection was not removed in time, or the connection was lost.",
            "target.unlock_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Power-cycle the board, check the connection and unlock again.",
            "target.unlock_failed suggestion"),
        // No wizard: the troubleshooting topics are about nRF Recover, not STM32 unlock (plan 0039
        // names none for this code).
        .wizard = std::nullopt,
    },
    // Plan 0039 (ADR-0280 D5): a .bin file has no addresses.
    DefaultTexts{
        .code = ErrorCode::FirmwareBinAddressRequired,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "A start address is needed for this .bin file.",
                                      "firmware.bin_address_required message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "A .bin file contains only bytes, not where they belong.",
                                    "firmware.bin_address_required cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Give the start address (for example 0x08000000).",
                               "firmware.bin_address_required suggestion"),
        .wizard = std::nullopt,
    },
    DefaultTexts{
        .code = ErrorCode::RemoteRelayUnreachable,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Cannot reach the support server.",
                                      "remote.relay_unreachable message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The network, a proxy or a firewall blocks the connection to "
                                    "the support server (wss://terminal.hardwario.com).",
                                    "remote.relay_unreachable cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Check the internet connection or try another network.",
                                         "remote.relay_unreachable suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteCodeInvalid,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The session code is not valid.",
                                      "remote.code_invalid message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The session code must be a number: 6 digits from HARDWARIO "
                                    "Monitor, up to 6 digits from the web Terminal.",
                                    "remote.code_invalid cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Check the code and type it again.",
                                         "remote.code_invalid suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteCodeCollision,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Another device is using this session code.",
                                      "remote.code_collision message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Someone else shares a console under the same session code. "
                                    "The session was ended for safety.",
                                    "remote.code_collision cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Start sharing again to get a new code.",
                                         "remote.code_collision suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteJoinNotAllowed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The customer did not allow you to join.",
                                      "remote.join_not_allowed message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The customer ended the session instead of allowing you, or "
                                    "did not answer within 2 minutes.",
                                    "remote.join_not_allowed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Ask the customer to share the console again and to allow you when you join.",
            "remote.join_not_allowed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteHostEnded,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The remote session ended.",
                                      "remote.host_ended message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The customer ended sharing, or their device or HARDWARIO Monitor disconnected.",
            "remote.host_ended cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Ask the customer to share the console again if you need more time.",
            "remote.host_ended suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteOperationDenied,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The customer denied the request.",
                                      "remote.operation_denied message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The customer denied the operation, or did not answer within 60 seconds.",
            "remote.operation_denied cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Ask the customer to allow the operation and try again.",
                                         "remote.operation_denied suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteOperationUnsupportedPeer,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The customer's application supports only the console.",
                                      "remote.operation_unsupported_peer message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The customer uses the web Terminal, which cannot flash, "
                                    "erase, recover or reset the device remotely.",
                                    "remote.operation_unsupported_peer cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Ask the customer to share the console from HARDWARIO Monitor.",
            "remote.operation_unsupported_peer suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteFirmwareNotInCatalog,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "This firmware is not in the HARDWARIO catalog.",
                               "remote.firmware_not_in_catalog message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Remote flashing accepts only firmware from the HARDWARIO "
                                    "firmware catalog, identified by its ID.",
                                    "remote.firmware_not_in_catalog cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the firmware ID, or ask the customer to flash a file locally.",
            "remote.firmware_not_in_catalog suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteProtocolError,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Unexpected data in the remote session.",
                                      "remote.protocol_error message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The support server or the other participant sent data that HARDWARIO Monitor does not "
            "understand. It was ignored, or the session was ended for safety.",
            "remote.protocol_error cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Report the issue with a diagnostic report.",
                                         "remote.protocol_error suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::RemoteApplicationNotRestored,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core", "The LTE firmware was updated, but the application was not written back.",
            "remote.application_not_restored message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The guided LTE update ended before the application was written back, or no copy of "
            "the application could be saved. The application MCU is empty.",
            "remote.application_not_restored cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Flash an application: ask the customer to flash it, or ask to flash catalog firmware.",
            "remote.application_not_restored suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::DependencyPcscNotFound,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The smart-card service (PC/SC) is not available.",
                               "dependency.pcsc_not_found message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "On Linux the pcscd service or the libpcsclite library is not "
                                    "installed or not running.",
                                    "dependency.pcsc_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Install pcscd and libccid, then reconnect the reader. Run `hwio doctor`.",
            "dependency.pcsc_not_found suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::DependencyCryptoNotFound,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The encryption library is missing.",
                                      "dependency.crypto_not_found message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The OpenSSL 3 library libcrypto could not be loaded.",
                               "dependency.crypto_not_found cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Reinstall HARDWARIO Monitor (Windows, macOS) or install OpenSSL 3 (Linux).",
            "dependency.crypto_not_found suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::NfcNoReader,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "No NFC reader is connected.",
                                      "nfc.no_reader message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "No PC/SC reader was found, or the reader has no access rights.",
            "nfc.no_reader cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Connect the reader. On Linux re-plug it after installing libccid.",
            "nfc.no_reader suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::NfcReaderUnsupported,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "This NFC reader cannot talk to STICKER.",
                                      "nfc.reader_unsupported message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The reader does not support raw ISO 15693 commands.",
                               "nfc.reader_unsupported cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Use an ACS ACR1552 or another reader with PC/SC transparent ISO 15693 support.",
            "nfc.reader_unsupported suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::NfcReaderInUse,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The NFC reader is used by another program.",
                                      "nfc.reader_in_use message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "Another application or another session holds the reader exclusively.",
            "nfc.reader_in_use cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Close the other program or session and try again.",
                               "nfc.reader_in_use suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::NfcReaderFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The NFC reader reported an error.",
                                      "nfc.reader_failed message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The smart-card service returned an unexpected error.",
                               "nfc.reader_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Reconnect the reader and try again. Run `hwio doctor` if it repeats.",
            "nfc.reader_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::NfcNoTag,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "No STICKER on the reader.", "nfc.no_tag message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "No tag was detected within the wait time.",
                                    "nfc.no_tag cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Place the STICKER flat on the reader, NFC antenna side down.",
            "nfc.no_tag suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::NfcTagLost,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The STICKER was moved away from the reader.",
                                      "nfc.tag_lost message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The tag left the field during a command.",
                                    "nfc.tag_lost cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Keep it on the reader and try again.",
                                         "nfc.tag_lost suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerNoPower,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The STICKER does not respond.",
                                      "sticker.no_power message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The battery is missing or empty, or the device is still starting.",
            "sticker.no_power cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the battery and keep the STICKER on the reader for a few seconds.",
            "sticker.no_power suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerLegacyFirmware,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "This STICKER runs firmware 1.4 or has a faulty NFC mailbox.",
                                      "sticker.legacy_firmware message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The NFC mailbox cannot be enabled.",
                                    "sticker.legacy_firmware cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Update the firmware over J-Link, or configure it with "
                                         "the HARDWARIO Manager app on Android.",
                                         "sticker.legacy_firmware suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerUnsupportedConfigVersion,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "This STICKER firmware is not supported.",
                                      "sticker.unsupported_config_version message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The device uses a configuration version that this version of "
                                    "HARDWARIO Monitor does not support.",
                                    "sticker.unsupported_config_version cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Update HARDWARIO Monitor.",
                                         "sticker.unsupported_config_version suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerUnknownDevice,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "There is no key for this STICKER.",
                                      "sticker.unknown_device message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "It is not among the saved STICKERs, or it was saved without its secret key.",
            "sticker.unknown_device cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Add the key of this STICKER in Saved STICKERs, or import it.",
            "sticker.unknown_device suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerRejected,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The STICKER rejected the command.",
                                      "sticker.rejected message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Wrong secret key or vendor token, or an old message counter.",
                                    "sticker.rejected cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check that the saved key of this STICKER is current (Saved STICKERs).",
            "sticker.rejected suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerNoReply,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The STICKER did not answer.",
                                      "sticker.no_reply message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The reply was lost, or the device ignored a message it could not authenticate.",
            "sticker.no_reply cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Try again. If it repeats, check the key.",
                                         "sticker.no_reply suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerDeviceError,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The STICKER reported an error.",
                                      "sticker.device_error message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The firmware could not carry out the command.",
                                    "sticker.device_error cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check the values you sent and the state of the device, then try again.",
            "sticker.device_error suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerKeysFileInvalid,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The key file could not be used.",
                                      "sticker.keys_file_invalid message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The file is not a STICKER key file or a line in it is invalid.",
            "sticker.keys_file_invalid cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Fix the file; the format is serial,name,secret_key,vendor_key,tags.",
            "sticker.keys_file_invalid suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerKeysWriteFailed,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core", "The new key could not be saved, so nothing was sent to the STICKER.",
            "sticker.keys_write_failed message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The database of saved STICKERs could not be written.",
                               "sticker.keys_write_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Run checks (Doctor) and try again.",
                                         "sticker.keys_write_failed suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::StickerOutcomeUnknown,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "It is not known whether the command was carried out.",
                               "sticker.outcome_unknown message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The device restarted or the reply was lost after a restarting command.",
            "sticker.outcome_unknown cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Read the device info to check.",
                                         "sticker.outcome_unknown suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::CryptoAuthFailed,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The message could not be authenticated.",
                                      "crypto.auth_failed message"),
        .cause =
            QT_TRANSLATE_NOOP3("hwio::core", "The data was damaged or encrypted with another key.",
                               "crypto.auth_failed cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Check that the saved key of this STICKER is current and try again.",
            "crypto.auth_failed suggestion"),
    },
    // Plan 0051 (ADR-0383): nRF Util reports LOW_VOLTAGE ("Failed to configure Coresight:
    // LOW_VOLTAGE").
    DefaultTexts{
        .code = ErrorCode::TargetLowVoltage,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The LTE MCU reports too low supply voltage.",
                                      "target.low_voltage message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The CHESTER is not powered enough (battery, power supply) or "
                                    "the J-Link cable does not connect the supply reference.",
                                    "target.low_voltage cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Check the power supply or batteries of the CHESTER and "
                                         "the J-Link cable on the connector, then try again.",
                                         "target.low_voltage suggestion"),
        .wizard = WizardId::Troubleshooting,
    },
    // Plan 0059 (ADR-0414): a request for a target or operation the customer's device does not
    // offer in a support session.
    DefaultTexts{
        .code = ErrorCode::RemoteTargetUnsupported,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The customer's device has no such target, or this "
                                      "operation is not available on it remotely.",
                                      "remote.target_unsupported message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core", "The device or its firmware does not support it in a support session.",
            "remote.target_unsupported cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Choose another operation or ask the customer to do it locally.",
            "remote.target_unsupported suggestion"),
    },
    // Plan 0059 (ADR-0416): the host refused a remote command line (keys or identity).
    DefaultTexts{
        .code = ErrorCode::RemoteCommandRefused,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The customer's Monitor refused this command.",
                                      "remote.command_refused message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "It would read or change the device's keys or identity, which "
                                    "is not possible in a support session.",
                                    "remote.command_refused cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Ask the customer to run it locally if it is really needed.",
            "remote.command_refused suggestion"),
    },
    // Plan 0062 (ADR-0438): the customer's Monitor did not pass an AI client's command to the
    // device (no echo within 5 s). Support's side only.
    DefaultTexts{
        .code = ErrorCode::RemoteCommandNotDelivered,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The customer's app did not pass the command to the device.",
                                      "remote.command_not_delivered message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "You are not allowed in the session yet, too many commands were sent per second, or "
            "the session is busy.",
            "remote.command_not_delivered cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Wait a moment and try again.",
                                         "remote.command_not_delivered suggestion"),
    },
    // Plan 0062 (ADR-0438): a command before the customer allowed support in the session.
    DefaultTexts{
        .code = ErrorCode::RemoteWaitingForCustomer,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The customer has not allowed you in the session yet.",
                               "remote.waiting_for_customer message"),
        .cause = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "The customer's HARDWARIO Monitor asks the customer before support can send commands.",
            "remote.waiting_for_customer cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Ask the customer to allow you, then try again.",
                               "remote.waiting_for_customer suggestion"),
    },
    DefaultTexts{
        .code = ErrorCode::ProbeDriverMissing,
        .message = QT_TRANSLATE_NOOP3(
            "hwio::core", "Windows sees a J-Link, but the SEGGER USB driver is not working.",
            "probe.driver_missing message"),
        // The reason (%1 in the plan's text) is added by hwio::diag::driverMissingError().
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The J-Link USB driver was not installed with the J-Link "
                                    "Software, or Windows reports a problem with it.",
                                    "probe.driver_missing cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Run the J-Link Software installer again with “Install USB Driver for J-Link” "
            "checked, then unplug the J-Link and plug it in again.",
            "probe.driver_missing suggestion"),
        .wizard = WizardId::ConnectDevice, // as probe.not_found: its `probes` check explains it
    },
    // Plan 0041 addition 2026-11-24 (ADR-0413): a hung STICKER firmware 2.0 (MB_EN sticks, the
    // request is never read; static GPO / MB_MODE show firmware 2.0).
    DefaultTexts{
        .code = ErrorCode::StickerFirmwareNotAnswering,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The STICKER firmware does not answer.",
                                      "sticker.firmware_not_answering message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The firmware 2.0 is running but did not read the request.",
                                    "sticker.firmware_not_answering cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core",
                                         "Remove the battery, insert it again and place the "
                                         "STICKER back on the reader.",
                                         "sticker.firmware_not_answering suggestion"),
    },
    // Plan 0058 (ADR-0454): the STM32WL unlock is switched off until Phase 0 P0.4.
    DefaultTexts{
        .code = ErrorCode::TargetUnlockNotAvailable,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "Unlocking this chip is not available yet.",
                                      "target.unlock_not_available message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The unlock procedure for STM32WL chips has not been verified "
                                    "on hardware.",
                                    "target.unlock_not_available cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Contact HARDWARIO support.",
                                         "target.unlock_not_available suggestion"),
        .wizard = std::nullopt,
    },
    // Plan 0068 (ADR-0463): the database of saved STICKERs cannot be opened, read or written (the
    // reason in `detail`; a newer schema says "Update HARDWARIO Monitor" there).
    DefaultTexts{
        .code = ErrorCode::StickerDbUnavailable,
        .message =
            QT_TRANSLATE_NOOP3("hwio::core", "The database of saved STICKERs cannot be opened.",
                               "stickerdb.unavailable message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "The file is damaged, locked or not writable.",
                                    "stickerdb.unavailable cause"),
        .suggestion =
            QT_TRANSLATE_NOOP3("hwio::core", "Run checks (Doctor). Restore from your last export.",
                               "stickerdb.unavailable suggestion"),
    },
    // Plan 0068 (ADR-0463): another process held the database past the busy timeout (5 s).
    DefaultTexts{
        .code = ErrorCode::StickerDbBusy,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The database of saved STICKERs is busy.",
                                      "stickerdb.busy message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "Another HARDWARIO Monitor process holds it longer than 5 s.",
                                    "stickerdb.busy cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Try again.", "stickerdb.busy suggestion"),
    },
    // Plan 0068 (ADR-0467): a CSV import that cannot be used at all (the line and reason are set as
    // the cause by libs/stickerdb).
    DefaultTexts{
        .code = ErrorCode::StickerDbImportInvalid,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The file could not be imported.",
                                      "stickerdb.import_invalid message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core", "A line of the file is invalid.",
                                    "stickerdb.import_invalid cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Fix the file; the format is serial,name,secret_key,vendor_key,tags.",
            "stickerdb.import_invalid suggestion"),
    },
    // Plan 0068 (ADR-0464): the master key of the database cannot be read (keychain entry not
    // reachable or gone, key file missing, wrong check value). Keyless functions still work.
    DefaultTexts{
        .code = ErrorCode::StickerDbKeyUnavailable,
        .message = QT_TRANSLATE_NOOP3("hwio::core", "The saved STICKER keys cannot be unlocked.",
                                      "stickerdb.key_unavailable message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The database was protected with the system keychain, which "
                                    "is not reachable here (or its entry is gone).",
                                    "stickerdb.key_unavailable cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Start Monitor in your desktop session; or import your exported keys again.",
            "stickerdb.key_unavailable suggestion"),
    },
    // Plan 0057 (ADR-0395, D3): a chip of the target's family whose FICR part this version does
    // not list. The device layer names the part ("The chip reports part 0x52850, ...").
    DefaultTexts{
        .code = ErrorCode::TargetUnknownPart,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "The chip reports a part number that this version of "
                                      "HARDWARIO Monitor does not know.",
                                      "target.unknown_part message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "The chip is newer than this version of HARDWARIO Monitor.",
                                    "target.unknown_part cause"),
        .suggestion = QT_TRANSLATE_NOOP3(
            "hwio::core", "Update HARDWARIO Monitor, or report the part number to HARDWARIO.",
            "target.unknown_part suggestion"),
        .wizard = std::nullopt,
    },
    // Plan 0057 (ADR-0397, D5a-D5c): a Nordic chip family without support yet (nRF54H; nRF51,
    // nRF53 and nRF54L until their hardware check). The device layer names the family.
    DefaultTexts{
        .code = ErrorCode::TargetFamilyNotSupported,
        .message = QT_TRANSLATE_NOOP3("hwio::core",
                                      "HARDWARIO Monitor cannot program this chip family yet.",
                                      "target.family_not_supported message"),
        .cause = QT_TRANSLATE_NOOP3("hwio::core",
                                    "This version of HARDWARIO Monitor does not support it.",
                                    "target.family_not_supported cause"),
        .suggestion = QT_TRANSLATE_NOOP3("hwio::core", "Use nRF Util for these chips.",
                                         "target.family_not_supported suggestion"),
        .wizard = std::nullopt,
    },
};

consteval bool defaultTextsComplete() {
    if (defaultTexts.size() != errorTable.size()) {
        return false;
    }
    for (std::size_t i = 0; i < defaultTexts.size(); ++i) {
        const DefaultTexts& row = defaultTexts.at(i);
        if (static_cast<std::size_t>(row.code) != i) {
            return false;
        }
        for (const SourceText& text : {row.message, row.cause, row.suggestion}) {
            if (text.source == nullptr || std::string_view(text.source).empty()) {
                return false;
            }
        }
    }
    return true;
}

static_assert(defaultTextsComplete(),
              "defaultTexts: every ErrorCode needs a row (in enum order) with non-empty texts");

std::string translate(const SourceText& text) {
    return QCoreApplication::translate("hwio::core", text.source, text.comment).toStdString();
}

} // namespace

Error makeError(ErrorCode code, std::string detail) {
    const DefaultTexts& texts = defaultTexts.at(static_cast<std::size_t>(code));
    return Error{.code = code,
                 .message = translate(texts.message),
                 .cause = translate(texts.cause),
                 .suggestion = translate(texts.suggestion),
                 .messageEn = texts.message.source,
                 .causeEn = texts.cause.source,
                 .suggestionEn = texts.suggestion.source,
                 .detail = std::move(detail),
                 .wizard = texts.wizard};
}

Error withGuidedLteSuggestion(Error error) {
    if (error.code == ErrorCode::FirmwareModemUpdateFailed ||
        error.code == ErrorCode::TargetLowVoltage) {
        // Both languages (plan 0050, ADR-0374).
        constexpr SourceText guided = QT_TRANSLATE_NOOP3(
            "hwio::core",
            "Check the power supply of the CHESTER and the J-Link cable on the "
            "LTE connector, then click Try again.",
            "suggestion of an LTE update failure in the guided update (ADR-0383)");
        setText(error, ErrorText::Suggestion, "hwio::core", guided.source, {}, guided.comment);
    }
    return error;
}

Error outputClosedError(std::string detail) {
    Error error = makeError(ErrorCode::Cancelled, std::move(detail));
    constexpr SourceText outputClosed = QT_TRANSLATE_NOOP3(
        "hwio::core", "The output was closed.", "cancelled message when the stdout was closed");
    setText(error, ErrorText::Message, "hwio::core", outputClosed.source, {}, outputClosed.comment);
    return error;
}

std::unexpected<Error> fail(ErrorCode code, std::string detail) {
    return std::unexpected<Error>(makeError(code, std::move(detail)));
}

std::optional<ErrorCode> errorCodeFromId(std::string_view id) noexcept {
    // std::array's iterator is a pointer in libstdc++ and libc++ but a class in the MSVC STL
    // (`auto*` does not compile there).
    // NOLINTNEXTLINE(readability-qualified-auto)
    const auto it =
        std::ranges::find_if(errorTable, [id](const ErrorInfo& info) { return info.id == id; });
    if (it == errorTable.end()) {
        return std::nullopt;
    }
    return it->code;
}

std::string_view categoryId(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::Usage:
        return "usage";
    case ErrorCategory::Io:
        return "io";
    case ErrorCategory::Dependency:
        return "dependency";
    case ErrorCategory::Probe:
        return "probe";
    case ErrorCategory::Target:
        return "target";
    case ErrorCategory::Firmware:
        return "firmware";
    case ErrorCategory::Network:
        return "network";
    case ErrorCategory::Timeout:
        return "timeout";
    case ErrorCategory::Cancelled:
        return "cancelled";
    case ErrorCategory::Internal:
        return "internal";
    }
    return "internal";
}

std::unexpected<Error> fail(ErrorCode code, std::string message, std::string cause,
                            std::string suggestion, std::string detail) {
    // The texts are used for both languages (ADR-0374): callers pass English-only texts (tests,
    // tools without translations); translated texts go through hwio::setText().
    return std::unexpected<Error>(Error{.code = code,
                                        .message = message,
                                        .cause = cause,
                                        .suggestion = suggestion,
                                        .messageEn = std::move(message),
                                        .causeEn = std::move(cause),
                                        .suggestionEn = std::move(suggestion),
                                        .detail = std::move(detail),
                                        .wizard = std::nullopt});
}

} // namespace hwio

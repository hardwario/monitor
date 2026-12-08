#pragma once

// hwio::Error - the single error type of the backend (ADR-0007, ADR-0024).
//
// Every error has a stable ErrorCode. The code has a stable dotted string id (part of the public
// CLI/JSON contract, never changes meaning once released) and an ErrorCategory, which is also
// the CLI exit code. errorTable below is the single source of truth for both.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace hwio {

enum class ErrorCategory : std::uint8_t {
    Usage,
    Io,
    Dependency,
    Probe,
    Target,
    Firmware,
    Network,
    Timeout,
    Cancelled,
    Internal,
};

// Order must match errorTable (checked by static_asserts below).
enum class ErrorCode : std::uint8_t {
    InternalUnexpected,
    InternalQueueFull,
    UsageInvalidArgument,
    IoFileNotFound,
    IoReadFailed,
    IoWriteFailed,
    SettingsNewerSchema,
    Timeout,
    Cancelled,
    // M1 (plan/features/0002-m1-jlink-rtt.md)
    DependencyJLinkNotFound,
    DependencyJLinkLoadFailed,
    DependencyJLinkTooOld,
    ProbeNotFound,
    ProbeInUseByOtherProcess,
    ProbeOpenFailed,
    ProbeFirmwareOutdated,
    TargetNoPower,
    TargetConnectFailed,
    TargetRttNotFound,
    TargetRttBufferNotFound,
    TargetRttWriteTimeout,
    TargetRttReadFailed,
    InternalSessionLimit,
    UsageConfirmationRequired,
    TargetRttWriteFailed,      // review fix 2026-10-09
    ProbeFirmwareUpdateFailed, // review R11, 2026-10-10
    TargetNotConnected,        // review R18, 2026-10-10
    // M2 (plan/features/0003-m2-flashing.md)
    FirmwareHexParseError,
    FirmwareInvalidImage,
    FirmwareOutOfRange,
    FirmwareUicrInImage,
    FirmwareVerifyFailed,
    FirmwareNotFoundInCatalog,
    FirmwareModemUpdateFailed,
    NetworkDownloadFailed,
    TargetWrongFamily,
    TargetProtected,
    TargetProgramFailed,
    TargetEraseFailed,
    TargetRecoverFailed,
    PibInvalid,
    DependencyNrfUtilNotFound,
    DependencyNrfUtilDeviceMissing,
    DependencyNrfUtilTooOld,
    InternalBusy,
    ProbeIoFailed, // review R52, 2026-10-11
    // M4 (plan/features/0007-m4-wizard-framework-diagnostics.md)
    UsbAccessDenied,
    ProbeHeldByProgram,
    DiagReportWriteFailed,
    DiagCheckTimeout,
    // M5 (plan/features/0011-m5-ble-backend-cli.md)
    BleAdapterNotFound,
    BleAdapterOff,
    BlePermissionDenied,
    BleStackUnavailable,
    BleDeviceNotFound,
    BleConnectFailed,
    BleServiceNotFound,
    BleNotPaired,
    BlePairingFailed,
    BlePairingNotSupported,
    BleWriteFailed,
    BleWriteTimeout,
    BleDisconnected,
    BleInUseByOtherProcess,
    BleNoPairingAgent, // HIL finding H1, 2026-10-20
    // M6 (plan/features/0013-m6-mcp-core-cli.md)
    McpPortInUse,
    McpListenFailed,
    McpTokenFile,
    McpToolNotAllowed,
    McpConsentDenied,
    McpConsentTimeout,
    McpDeviceAmbiguous,
    McpDeviceNotOpen,
    McpCapabilityMissing,
    McpTooManyRequests,
    TargetNotHalted,
    TargetAddressOutOfRange,
    TargetMemoryAccessFailed,
    IoFileExists,
    DependencyJLinkFunctionMissing,
    // GUI feedback round 1 (plan/features/0021-gui-feedback-round-1.md)
    FirmwareChecksumMismatch,
    // M7 update check (plan/features/0016-m7-update-check.md, ADR-0116)
    UpdateNetwork,
    UpdateRateLimited,
    UpdateBadResponse,
    UpdateTooLarge,
    // Security fixes round 1 (plan/features/0025-security-fixes-round-1.md)
    McpToFileNotAllowed, // ADR-0182
    CliFileIsSymlink,    // review L-17
    UsbWorldAccessible,  // review round 1, R1 (ADR-0185 amendment)
    // rc.2 feedback (plan/features/0033-rc2-feedback.md, ADR-0233)
    TargetOtherConnector,
    // rc.3 HIL H5 (plan/features/0033-rc2-feedback.md, ADR-0273)
    TargetResetDuringUpdate,
    // rc.4 STM32 flashing (plan/features/0039-stm32-flashing.md, ADR-0275, ADR-0276, ADR-0280)
    TargetWrongChip,
    TargetPermanentlyProtected,
    TargetUnlockFailed,
    FirmwareBinAddressRequired,
    // Remote support session (plan/features/0044-remote-support-session.md, ADR-0334..0336)
    RemoteRelayUnreachable,
    RemoteCodeInvalid,
    RemoteCodeCollision,
    RemoteJoinNotAllowed,
    RemoteHostEnded,
    RemoteOperationDenied,
    RemoteOperationUnsupportedPeer,
    RemoteFirmwareNotInCatalog,
    RemoteProtocolError,
    // ADR-0363: a remote LTE update that updated the LTE MCU but did not write the application back
    RemoteApplicationNotRestored,
    // STICKER over NFC (plan/features/0041-sticker-nfc-backend-cli.md, ADR-0341..0346)
    DependencyPcscNotFound,
    DependencyCryptoNotFound,
    NfcNoReader,
    NfcReaderUnsupported,
    NfcReaderInUse,
    NfcReaderFailed,
    NfcNoTag,
    NfcTagLost,
    StickerNoPower,
    StickerLegacyFirmware,
    StickerUnsupportedConfigVersion,
    StickerUnknownDevice,
    StickerRejected,
    StickerNoReply,
    StickerDeviceError,
    StickerKeysFileInvalid,
    StickerKeysWriteFailed,
    StickerOutcomeUnknown,
    CryptoAuthFailed,
    // rc.4 issue #9 (plan/features/0051-rc4-issues-5-11.md, ADR-0383): nRF Util LOW_VOLTAGE
    TargetLowVoltage,
    // Plan 0059 (ADR-0414, ADR-0416): remote sessions for every device profile
    RemoteTargetUnsupported,
    RemoteCommandRefused,
    // Plan 0062 (ADR-0438): an AI client's command on a joined remote tab (support's side only;
    // never sent over the wire)
    RemoteCommandNotDelivered,
    RemoteWaitingForCustomer,
    // J-Link USB presence (plan/features/0047, ADR-0441)
    ProbeDriverMissing,
    // Plan 0041 addition 2026-11-24 (ADR-0413): firmware 2.0 present but not answering
    StickerFirmwareNotAnswering,
    // Plan 0058 (ADR-0454): the RDP level 1 -> 0 sequence of the chip's family is not verified
    TargetUnlockNotAvailable,
    // Plan 0068 (ADR-0463, ADR-0464, ADR-0467): the database of saved STICKERs
    StickerDbUnavailable,
    StickerDbBusy,
    StickerDbImportInvalid,
    StickerDbKeyUnavailable,
    // Generic Nordic chips (plan/features/0057-generic-nordic-device.md, ADR-0395, ADR-0397)
    TargetUnknownPart,
    TargetFamilyNotSupported,
};

// Wizards the UI can offer to fix an error (M4). Serialized as kebab-case ids.
enum class WizardId : std::uint8_t {
    FirstRunSetup,
    ConnectDevice,
    FlashFirmware,
    Troubleshooting,
    BlePairing,
    LteUpdate,    // plan 0033 (ADR-0234): the guided LTE firmware update
    LrwUpdate,    // plan 0040 (ADR-0352): the guided LoRaWAN module operations (GUI)
    StickerAlarm, // plan 0042 (ADR-0411, ADR-0456): add / edit a STICKER alarm rule (GUI)
    // Plan 0043 (ADR-0457): a template's alarm rule on the global STICKER templates page (GUI).
    StickerTemplateAlarm,
    StickerApplyTemplate, // plan 0043 (ADR-0457): apply a template to the tab's STICKER (GUI)
    StickerChangeKey,     // plan 0043 (ADR-0457 point 3): change the secret key (GUI)
    StickerVendorReset,   // plan 0043 (ADR-0457 point 3): vendor reset (GUI)
    StickerBatchAlarm,    // plan 0068 (ADR-0465): an alarm rule of the Batch tool's form (GUI)
};

struct ErrorInfo {
    ErrorCode code;
    std::string_view id;
    ErrorCategory category;
};

// Single source of truth: code -> stable id -> category. Index == enum value.
inline constexpr std::array errorTable{
    ErrorInfo{.code = ErrorCode::InternalUnexpected,
              .id = "internal.unexpected",
              .category = ErrorCategory::Internal},
    ErrorInfo{.code = ErrorCode::InternalQueueFull,
              .id = "internal.queue_full",
              .category = ErrorCategory::Internal},
    ErrorInfo{.code = ErrorCode::UsageInvalidArgument,
              .id = "usage.invalid_argument",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::IoFileNotFound,
              .id = "io.file_not_found",
              .category = ErrorCategory::Io},
    ErrorInfo{
        .code = ErrorCode::IoReadFailed, .id = "io.read_failed", .category = ErrorCategory::Io},
    ErrorInfo{
        .code = ErrorCode::IoWriteFailed, .id = "io.write_failed", .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::SettingsNewerSchema,
              .id = "settings.newer_schema",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::Timeout, .id = "timeout", .category = ErrorCategory::Timeout},
    ErrorInfo{
        .code = ErrorCode::Cancelled, .id = "cancelled", .category = ErrorCategory::Cancelled},
    ErrorInfo{.code = ErrorCode::DependencyJLinkNotFound,
              .id = "dependency.jlink_not_found",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::DependencyJLinkLoadFailed,
              .id = "dependency.jlink_load_failed",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::DependencyJLinkTooOld,
              .id = "dependency.jlink_too_old",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::ProbeNotFound,
              .id = "probe.not_found",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::ProbeInUseByOtherProcess,
              .id = "probe.in_use_by_other_process",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::ProbeOpenFailed,
              .id = "probe.open_failed",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::ProbeFirmwareOutdated,
              .id = "probe.firmware_outdated",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::TargetNoPower,
              .id = "target.no_power",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetConnectFailed,
              .id = "target.connect_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetRttNotFound,
              .id = "target.rtt_not_found",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetRttBufferNotFound,
              .id = "target.rtt_buffer_not_found",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetRttWriteTimeout,
              .id = "target.rtt_write_timeout",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetRttReadFailed,
              .id = "target.rtt_read_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::InternalSessionLimit,
              .id = "internal.session_limit",
              .category = ErrorCategory::Internal},
    ErrorInfo{.code = ErrorCode::UsageConfirmationRequired,
              .id = "usage.confirmation_required",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::TargetRttWriteFailed,
              .id = "target.rtt_write_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::ProbeFirmwareUpdateFailed,
              .id = "probe.firmware_update_failed",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::TargetNotConnected,
              .id = "target.not_connected",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::FirmwareHexParseError,
              .id = "firmware.hex_parse_error",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::FirmwareInvalidImage,
              .id = "firmware.invalid_image",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::FirmwareOutOfRange,
              .id = "firmware.out_of_range",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::FirmwareUicrInImage,
              .id = "firmware.uicr_in_image",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::FirmwareVerifyFailed,
              .id = "firmware.verify_failed",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::FirmwareNotFoundInCatalog,
              .id = "firmware.not_found_in_catalog",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::FirmwareModemUpdateFailed,
              .id = "firmware.modem_update_failed",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::NetworkDownloadFailed,
              .id = "network.download_failed",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::TargetWrongFamily,
              .id = "target.wrong_family",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetProtected,
              .id = "target.protected",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetProgramFailed,
              .id = "target.program_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetEraseFailed,
              .id = "target.erase_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetRecoverFailed,
              .id = "target.recover_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{
        .code = ErrorCode::PibInvalid, .id = "pib.invalid", .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::DependencyNrfUtilNotFound,
              .id = "dependency.nrfutil_not_found",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::DependencyNrfUtilDeviceMissing,
              .id = "dependency.nrfutil_device_missing",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::DependencyNrfUtilTooOld,
              .id = "dependency.nrfutil_too_old",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::InternalBusy,
              .id = "internal.busy",
              .category = ErrorCategory::Internal},
    ErrorInfo{.code = ErrorCode::ProbeIoFailed,
              .id = "probe.io_failed",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::UsbAccessDenied,
              .id = "usb.access_denied",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::ProbeHeldByProgram,
              .id = "probe.held_by_program",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::DiagReportWriteFailed,
              .id = "diag.report_write_failed",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::DiagCheckTimeout,
              .id = "diag.check_timeout",
              .category = ErrorCategory::Timeout},
    ErrorInfo{.code = ErrorCode::BleAdapterNotFound,
              .id = "ble.adapter_not_found",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::BleAdapterOff,
              .id = "ble.adapter_off",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::BlePermissionDenied,
              .id = "ble.permission_denied",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::BleStackUnavailable,
              .id = "ble.stack_unavailable",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::BleDeviceNotFound,
              .id = "ble.device_not_found",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BleConnectFailed,
              .id = "ble.connect_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BleServiceNotFound,
              .id = "ble.service_not_found",
              .category = ErrorCategory::Target},
    ErrorInfo{
        .code = ErrorCode::BleNotPaired, .id = "ble.not_paired", .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BlePairingFailed,
              .id = "ble.pairing_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BlePairingNotSupported,
              .id = "ble.pairing_not_supported",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::BleWriteFailed,
              .id = "ble.write_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BleWriteTimeout,
              .id = "ble.write_timeout",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BleDisconnected,
              .id = "ble.disconnected",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::BleInUseByOtherProcess,
              .id = "ble.in_use_by_other_process",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::BleNoPairingAgent,
              .id = "ble.no_pairing_agent",
              .category = ErrorCategory::Dependency},
    ErrorInfo{
        .code = ErrorCode::McpPortInUse, .id = "mcp.port_in_use", .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::McpListenFailed,
              .id = "mcp.listen_failed",
              .category = ErrorCategory::Io},
    ErrorInfo{
        .code = ErrorCode::McpTokenFile, .id = "mcp.token_file", .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::McpToolNotAllowed,
              .id = "mcp.tool_not_allowed",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::McpConsentDenied,
              .id = "mcp.consent_denied",
              .category = ErrorCategory::Cancelled},
    ErrorInfo{.code = ErrorCode::McpConsentTimeout,
              .id = "mcp.consent_timeout",
              .category = ErrorCategory::Timeout},
    ErrorInfo{.code = ErrorCode::McpDeviceAmbiguous,
              .id = "mcp.device_ambiguous",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::McpDeviceNotOpen,
              .id = "mcp.device_not_open",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::McpCapabilityMissing,
              .id = "mcp.capability_missing",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::McpTooManyRequests,
              .id = "mcp.too_many_requests",
              .category = ErrorCategory::Internal},
    ErrorInfo{.code = ErrorCode::TargetNotHalted,
              .id = "target.not_halted",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetAddressOutOfRange,
              .id = "target.address_out_of_range",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetMemoryAccessFailed,
              .id = "target.memory_access_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{
        .code = ErrorCode::IoFileExists, .id = "io.file_exists", .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::DependencyJLinkFunctionMissing,
              .id = "dependency.jlink_function_missing",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::FirmwareChecksumMismatch,
              .id = "firmware.checksum_mismatch",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::UpdateNetwork,
              .id = "update.network",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::UpdateRateLimited,
              .id = "update.rate_limited",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::UpdateBadResponse,
              .id = "update.bad_response",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::UpdateTooLarge,
              .id = "update.too_large",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::McpToFileNotAllowed,
              .id = "mcp.to_file_not_allowed",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::CliFileIsSymlink,
              .id = "cli.file_is_symlink",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::UsbWorldAccessible,
              .id = "usb.world_accessible",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::TargetOtherConnector,
              .id = "target.other_connector",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetResetDuringUpdate,
              .id = "target.reset_during_update",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetWrongChip,
              .id = "target.wrong_chip",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetPermanentlyProtected,
              .id = "target.permanently_protected",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetUnlockFailed,
              .id = "target.unlock_failed",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::FirmwareBinAddressRequired,
              .id = "firmware.bin_address_required",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::RemoteRelayUnreachable,
              .id = "remote.relay_unreachable",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::RemoteCodeInvalid,
              .id = "remote.code_invalid",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::RemoteCodeCollision,
              .id = "remote.code_collision",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::RemoteJoinNotAllowed,
              .id = "remote.join_not_allowed",
              .category = ErrorCategory::Cancelled},
    ErrorInfo{.code = ErrorCode::RemoteHostEnded,
              .id = "remote.host_ended",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::RemoteOperationDenied,
              .id = "remote.operation_denied",
              .category = ErrorCategory::Cancelled},
    ErrorInfo{.code = ErrorCode::RemoteOperationUnsupportedPeer,
              .id = "remote.operation_unsupported_peer",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::RemoteFirmwareNotInCatalog,
              .id = "remote.firmware_not_in_catalog",
              .category = ErrorCategory::Firmware},
    ErrorInfo{.code = ErrorCode::RemoteProtocolError,
              .id = "remote.protocol_error",
              .category = ErrorCategory::Network},
    ErrorInfo{.code = ErrorCode::RemoteApplicationNotRestored,
              .id = "remote.application_not_restored",
              .category = ErrorCategory::Cancelled},
    ErrorInfo{.code = ErrorCode::DependencyPcscNotFound,
              .id = "dependency.pcsc_not_found",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::DependencyCryptoNotFound,
              .id = "dependency.crypto_not_found",
              .category = ErrorCategory::Dependency},
    ErrorInfo{
        .code = ErrorCode::NfcNoReader, .id = "nfc.no_reader", .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::NfcReaderUnsupported,
              .id = "nfc.reader_unsupported",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::NfcReaderInUse,
              .id = "nfc.reader_in_use",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::NfcReaderFailed,
              .id = "nfc.reader_failed",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::NfcNoTag, .id = "nfc.no_tag", .category = ErrorCategory::Target},
    ErrorInfo{
        .code = ErrorCode::NfcTagLost, .id = "nfc.tag_lost", .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerNoPower,
              .id = "sticker.no_power",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerLegacyFirmware,
              .id = "sticker.legacy_firmware",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerUnsupportedConfigVersion,
              .id = "sticker.unsupported_config_version",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerUnknownDevice,
              .id = "sticker.unknown_device",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::StickerRejected,
              .id = "sticker.rejected",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerNoReply,
              .id = "sticker.no_reply",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerDeviceError,
              .id = "sticker.device_error",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerKeysFileInvalid,
              .id = "sticker.keys_file_invalid",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::StickerKeysWriteFailed,
              .id = "sticker.keys_write_failed",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::StickerOutcomeUnknown,
              .id = "sticker.outcome_unknown",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::CryptoAuthFailed,
              .id = "crypto.auth_failed",
              .category = ErrorCategory::Internal},
    ErrorInfo{.code = ErrorCode::TargetLowVoltage,
              .id = "target.low_voltage",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::RemoteTargetUnsupported,
              .id = "remote.target_unsupported",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::RemoteCommandRefused,
              .id = "remote.command_refused",
              .category = ErrorCategory::Usage},
    ErrorInfo{.code = ErrorCode::RemoteCommandNotDelivered,
              .id = "remote.command_not_delivered",
              .category = ErrorCategory::Timeout},
    ErrorInfo{.code = ErrorCode::RemoteWaitingForCustomer,
              .id = "remote.waiting_for_customer",
              .category = ErrorCategory::Cancelled},
    ErrorInfo{.code = ErrorCode::ProbeDriverMissing,
              .id = "probe.driver_missing",
              .category = ErrorCategory::Probe},
    ErrorInfo{.code = ErrorCode::StickerFirmwareNotAnswering,
              .id = "sticker.firmware_not_answering",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetUnlockNotAvailable,
              .id = "target.unlock_not_available",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::StickerDbUnavailable,
              .id = "stickerdb.unavailable",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::StickerDbBusy,
              .id = "stickerdb.busy",
              .category = ErrorCategory::Timeout},
    ErrorInfo{.code = ErrorCode::StickerDbImportInvalid,
              .id = "stickerdb.import_invalid",
              .category = ErrorCategory::Io},
    ErrorInfo{.code = ErrorCode::StickerDbKeyUnavailable,
              .id = "stickerdb.key_unavailable",
              .category = ErrorCategory::Dependency},
    ErrorInfo{.code = ErrorCode::TargetUnknownPart,
              .id = "target.unknown_part",
              .category = ErrorCategory::Target},
    ErrorInfo{.code = ErrorCode::TargetFamilyNotSupported,
              .id = "target.family_not_supported",
              .category = ErrorCategory::Target},
};

// Compile-time checks of errorTable (ids unique and well-formed, index == enum value, every
// enumerator present) are in error.cpp.

[[nodiscard]] constexpr std::string_view idOf(ErrorCode code) noexcept {
    return errorTable.at(static_cast<std::size_t>(code)).id;
}

[[nodiscard]] constexpr ErrorCategory categoryOf(ErrorCode code) noexcept {
    return errorTable.at(static_cast<std::size_t>(code)).category;
}

// Looks up a code by its stable id ("io.file_not_found"); nullopt for unknown ids.
[[nodiscard]] std::optional<ErrorCode> errorCodeFromId(std::string_view id) noexcept;

// Stable lowercase id of a category ("probe", "io", ...), used in JSON output.
[[nodiscard]] std::string_view categoryId(ErrorCategory category) noexcept;

struct Error {
    ErrorCode code = ErrorCode::InternalUnexpected;
    std::string message;    // what happened (translated, UTF-8)
    std::string cause;      // why it probably happened (translated, UTF-8)
    std::string suggestion; // what the user should do (translated, UTF-8)
    // Plan 0050 (ADR-0374): the same three texts in English (the source text with the same
    // arguments), sent over MCP (ADR-0103). Set together with the translated text by makeError()
    // and hwio::setText() (localized_text.h); never set only one of a pair.
    std::string messageEn;
    std::string causeEn;
    std::string suggestionEn;
    std::string detail; // technical detail: codes, paths, versions (not translated)
    std::optional<WizardId> wizard;

    // ADR-0177: hwio::Error is the error type of every meta-registered Result<T> (signal
    // arguments); libstdc++ < 15 instantiates std::expected's operator== for them.
    [[nodiscard]] bool operator==(const Error& other) const = default;
};

// Error with the default texts of `code`, translated into the current process language
// (context "hwio::core", ADR-0027), and their English source (messageEn, ..., ADR-0374). The texts
// have no placeholders; values such as paths go into `detail`. Call sites that know more replace
// a text with hwio::setText() (localized_text.h), which sets both languages.
[[nodiscard]] Error makeError(ErrorCode code, std::string detail = {});

// ADR-0383: the suggestion of an LTE update failure inside the guided update (GUI wizard,
// `--guided`, remote): firmware.modem_update_failed and target.low_voltage get "Check the power
// supply of the CHESTER and the J-Link cable on the LTE connector, then click Try again." (never
// "use the guided update"); every other error is returned unchanged.
[[nodiscard]] Error withGuidedLteSuggestion(Error error);

// `cancelled` because the reader of the result stream went away (e.g. `hwio ... --json | head`, a
// closed stdout; review R32, R44): the default cause and suggestion of `cancelled` with the message
// "The output was closed." instead of "Cancelled by user.".
[[nodiscard]] Error outputClosedError(std::string detail);

} // namespace hwio

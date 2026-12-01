#pragma once

// Shared parts of the MCP device tools (plan/features/0013 C1-C3): JSON helpers, the resolution of
// the `device` / `target` arguments (ADR-0098), console markers (ADR-0105), and the ToolCall bases
// DeviceCall (QPointer checks) and OperationCall (one DeviceSession operation at a time: consent,
// busy check, markers, beginBusy/endBusy, progress, stall timeout, cancellation).
//
// Thread safety: owner thread only.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_log.h"
#include "hwio/device/console_session.h"
#include "hwio/device/device_session.h"
#include "hwio/device/operation.h"
#include "hwio/device/profile.h"
#include "hwio/device/session_events.h"
#include "hwio/mcp/consent.h"
#include "hwio/mcp/limits.h"
#include "hwio/mcp/registry.h"
#include "hwio/mcp/request_context.h"
#include "hwio/mcp/schema.h"
#include "hwio/mcp/tool_call.h"
#include "hwio/mcp/tools/device_provider.h"
#include "hwio/mcp/tools/tools_context.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::mcp::tools::detail {

// ---- text and JSON ------------------------------------------------------------------------------

[[nodiscard]] QString qs(std::string_view utf8);
// ISO 8601 UTC with milliseconds ("2026-10-20T10:00:00.123Z").
[[nodiscard]] QString isoTime(std::chrono::system_clock::time_point time);
[[nodiscard]] double seconds(std::chrono::milliseconds duration);
[[nodiscard]] QJsonValue seqJson(std::uint64_t seq);
// {state, error (hwio::toJson or null), target_mv (or null)}
[[nodiscard]] QJsonObject connectionJson(const hwio::device::ConnectionEvent& event);
// {id, kind, display_name, profile, state, owner {app, pid} | null, connection | null,
//  opened_by_mcp}
[[nodiscard]] QJsonObject deviceEntryJson(const DeviceEntry& entry);
// Plan 0062 (ADR-0434, ADR-0436): the entry of a remote device. Before support allowed the client
// (`allowed` false) only {id, kind, display_name "Remote support session", profile null, state,
// owner null, connection null, opened_by_mcp, remote {owner, secrets, note}}; afterwards the full
// entry (display name and connection error in the hidden view) with remote {owner, host, join,
// commands, operations, secrets, note}.
[[nodiscard]] QJsonObject remoteEntryJson(const DeviceEntry& entry, const DeviceRef& ref,
                                          bool allowed);
// Plan 0062: the client may see the device: not a remote device, or a remote device whose
// IRemoteDevice::aiAllowed(clientKey) holds.
[[nodiscard]] bool visibleTo(const DeviceRef& ref, std::string_view clientKey);

// ---- the hidden view of a remote device (plan 0062, ADR-0437) -----------------------------------

// `line` as an AI client may see it: unchanged for a local device; for a remote device `text` =
// IRemoteDevice::hiddenText(line) and textEn cleared (empty text when the remote device is gone).
// Plan 0058 (ADR-0453): a local device whose console target refuses remote secrets
// (sensitiveLocalTarget(), the STICKER debug console) gets the console file's redaction
// (ConsoleRedaction: secret commands and `config <secret-key> <hex>` lines).
[[nodiscard]] hwio::device::ConsoleLine visibleLine(const DeviceRef& ref,
                                                    const hwio::device::ConsoleLine& line);
// Plan 0058 (ADR-0453): the console target of a local device with
// TargetProfile::refuseRemoteSensitive (the STICKER `app`), nullptr for every other device and for
// remote devices (they have their own hidden view).
[[nodiscard]] const hwio::device::TargetProfile* sensitiveLocalTarget(const DeviceRef& ref);
// Plan 0058 (ADR-0453): mcp.tool_not_allowed when an AI client's `command` on such a local
// console is one the profile refuses from remote (refusedFromRemote: it sets a secret, sets the
// serial number or the nonce counter, or destroys the identity); the line is not sent, no
// consent is asked, and the console gets an audit marker of `tool`. {} otherwise.
[[nodiscard]] hwio::Status checkLocalCommand(IDeviceProvider& provider, const std::string& id,
                                             const DeviceRef& ref, std::string_view tool,
                                             std::string_view command);
// Plan 0058 (ADR-0452): the mcp.tool_not_allowed error of a whole-chip erase, an unlock or a
// flash that erases the whole chip first on a target with refuseFullEraseOverMcp (`tool` in the
// detail). The text names the STICKER's identity (a target with preserved ranges) or, for a
// generic STM32WL chip, what it would do to a STICKER.
[[nodiscard]] hwio::Error fullEraseRefused(const hwio::device::TargetProfile& target,
                                           std::string_view tool);
// Plan 0058 (ADR-0458): mcp.tool_not_allowed when a memory read of `tool` overlaps one of
// `target.mcpUnreadable` (a STICKER's keys); {} otherwise. Checked before any consent or read.
[[nodiscard]] hwio::Status checkMemoryReadable(const hwio::device::TargetProfile& target,
                                               std::uint32_t address, std::size_t size,
                                               std::string_view tool);
// A text of this server (marker, argument, error text, name) with the session code replaced;
// unchanged for a local device.
[[nodiscard]] QString visibleText(const DeviceRef& ref, const QString& text);
// A command as a sent line in the hidden view (secret arguments redacted, the code replaced).
[[nodiscard]] QString visibleCommand(const DeviceRef& ref, const std::string& command);
// connectionJson() of a device: for a remote device the error without its detail and with its
// texts in the hidden view (the relay URL and the code never reach a client).
[[nodiscard]] QJsonObject deviceConnectionJson(const DeviceRef& ref,
                                               const hwio::device::ConnectionEvent& event);
// status: {id, connection, terminal_total, terminal_buffered, log_total, log_buffered,
// buffer_size, busy_operation (operationKindId or null), paused_by_operation}; a remote device
// also remote: true and note (plan 0062).
[[nodiscard]] QJsonObject deviceStatusJson(const std::string& id, const DeviceRef& ref);
[[nodiscard]] QJsonObject deviceStatusSchema();
// Whether devicesJson() lists every BLE device or only those like `hwio ble scan` (ADR-0373).
enum class BleListing : std::uint8_t { Profiled, All };
// {devices: [deviceEntryJson], ble_hidden}. BleListing::Profiled (list_devices' default, the
// hwio://devices resource) leaves out BLE devices without a known profile that are not open, like
// `hwio ble scan` without --all; ble_hidden counts them (0 with BleListing::All).
// Plan 0062: remote devices as remoteEntryJson() for the client `clientKey`.
[[nodiscard]] QJsonObject devicesJson(IDeviceProvider& provider, std::string_view clientKey,
                                      BleListing listing = BleListing::Profiled);
[[nodiscard]] QJsonObject deviceEntrySchema();
// Plan 0050 (ADR-0376): `unchanged` (bool) and `affected_bytes` (integer) of a flash download,
// each only when the J-Link library reported it; withDownload() adds them to an output schema.
void insertDownload(QJsonObject& json, const std::optional<hwio::device::DownloadReport>& download);
[[nodiscard]] QJsonObject withDownload(QJsonObject schema);
// read_terminal: {seq, dir, text, time}; read_log: {seq, level, text, time}.
[[nodiscard]] QJsonObject terminalLineJson(const hwio::device::ConsoleLine& line);
[[nodiscard]] QJsonObject logLineJson(const hwio::device::ConsoleLine& line);
// Classic hexdump lines "0x%08X: xx xx ... |ascii|" (16 bytes per line, rttt _hexdump).
[[nodiscard]] QJsonArray hexdump(std::uint32_t address, std::span<const std::byte> bytes);
[[nodiscard]] QString hexString(std::span<const std::byte> bytes);
// Hex digits (whitespace ignored) to bytes; nullopt for odd counts or other characters.
[[nodiscard]] std::optional<std::vector<std::byte>> decodeHex(const QString& text);

// ---- JSON Schema helpers (output schemas) -------------------------------------------------------

[[nodiscard]] QJsonObject typed(const char* type, const char* description = nullptr);
// {"type": [type, "null"]}
[[nodiscard]] QJsonObject nullable(const char* type);
[[nodiscard]] QJsonObject arrayOf(const QJsonObject& items);
[[nodiscard]] QJsonObject objectOf(std::initializer_list<std::pair<const char*, QJsonObject>> props,
                                   const QStringList& required = {});
[[nodiscard]] QJsonObject connectionSchema();
// Adds `"enum": values` to property `name` of an object schema built with Schema (numbers).
[[nodiscard]] QJsonObject withNumberEnum(QJsonObject schema, const QString& name,
                                         const QJsonArray& values);

// ---- argument helpers ---------------------------------------------------------------------------

// The common optional `device` argument (ADR-0098).
[[nodiscard]] hwio::mcp::Schema deviceArgument();
// The common optional `target` argument.
[[nodiscard]] hwio::mcp::Schema targetArgument();
[[nodiscard]] std::optional<hwio::mcp::ValidationError> invalid(const QString& name,
                                                                const QString& message);

struct ResolvedDevice {
    std::string id;
    DeviceRef ref;
};

// The `device` argument, or the only open device (mcp.device_ambiguous with the open ids in
// detail when several are open; mcp.device_not_open when none is or the id is not open).
[[nodiscard]] hwio::Result<ResolvedDevice> resolveDevice(IDeviceProvider& provider,
                                                         const QJsonObject& arguments);
// resolveDevice() + a J-Link session (mcp.capability_missing for BLE).
[[nodiscard]] hwio::Result<ResolvedDevice> resolveJLinkDevice(IDeviceProvider& provider,
                                                              const QJsonObject& arguments);
// The `target` argument (default: the session's consoleTargetId()); usage.invalid_argument for a
// target the profile does not have.
[[nodiscard]] hwio::Result<const hwio::device::TargetProfile*>
resolveTarget(const hwio::device::ConsoleSession& session, const QJsonObject& arguments);

[[nodiscard]] hwio::Error deviceNotOpen(const std::string& id);
[[nodiscard]] hwio::Error capabilityMissing(const std::string& id);
[[nodiscard]] hwio::Error invalidArgument(const QString& message, std::string detail);
// internal.busy with the running operation's kind (operationKindId) in detail.
[[nodiscard]] hwio::Error busyError(hwio::device::OperationKind kind);
// The running operation pauses RTT (it is not a light operation, ADR-0157).
[[nodiscard]] bool pausedByOperation(const DeviceRef& ref);

// An absolute path to a regular file of at most `maxBytes` (ADR-0100). Errors:
// usage.invalid_argument (relative, not a regular file, too large), io.file_not_found.
[[nodiscard]] hwio::Result<std::filesystem::path> inputFile(const QString& path,
                                                            std::uint64_t maxBytes);
[[nodiscard]] hwio::Result<std::vector<std::byte>> readInputFile(const std::filesystem::path& path,
                                                                 std::uint64_t maxBytes);

// ---- markers (ADR-0105) -------------------------------------------------------------------------

// "— AI (<client>): <action> —"
[[nodiscard]] QString markerStart(const hwio::mcp::RequestContext& context, const QString& action);
// "— AI: <tool> done in <s> s —"
[[nodiscard]] QString markerDone(std::string_view tool, std::chrono::milliseconds duration);
// "— AI: <tool> failed: <message> —"
[[nodiscard]] QString markerFailed(std::string_view tool, const hwio::Error& error);
// "— AI: <tool> cancelled —"
[[nodiscard]] QString markerCancelled(std::string_view tool);
// The busy text of beginBusy ("AI: Flashing…").
[[nodiscard]] QString busyText(std::string_view tool);

// ---- registration -------------------------------------------------------------------------------

[[nodiscard]] hwio::Status addTool(hwio::mcp::Registry& registry, hwio::mcp::ToolSpec spec);

// A finished call with `result` (synchronous tools).
[[nodiscard]] std::unique_ptr<hwio::mcp::ToolCall> done(hwio::Result<QJsonObject> result);
[[nodiscard]] std::unique_ptr<hwio::mcp::ToolCall> failed(hwio::Error error);

// ---- calls --------------------------------------------------------------------------------------

// A call on one device: finishes with mcp.device_not_open as soon as the console session is
// destroyed (QPointer + destroyed()).
class DeviceCall : public hwio::mcp::ToolCall {
    Q_OBJECT

public:
    DeviceCall(ToolsContext& tools, hwio::mcp::RequestContext context,
               const hwio::mcp::ToolEnv& env, ResolvedDevice device);

protected:
    [[nodiscard]] ToolsContext& tools() const noexcept { return *m_tools; }
    [[nodiscard]] IDeviceProvider& provider() const noexcept { return m_tools->provider(); }
    [[nodiscard]] const hwio::mcp::RequestContext& context() const noexcept { return m_context; }
    [[nodiscard]] hwio::mcp::IConsentBroker& consentBroker() const noexcept { return *m_consent; }
    [[nodiscard]] const hwio::mcp::ToolLimits& limits() const noexcept { return m_limits; }
    [[nodiscard]] const std::string& id() const noexcept { return m_id; }
    [[nodiscard]] const DeviceRef& ref() const noexcept { return m_ref; }
    [[nodiscard]] bool alive() const { return m_ref.alive(); }
    // finish() unless already finished.
    void complete(hwio::Result<QJsonObject> result);
    void completeError(hwio::Error error);
    // Called before the call finishes because the device went away (stop timers etc.).
    virtual void deviceGone() {}

private:
    ToolsContext* m_tools;                // non-owning, outlives the call
    hwio::mcp::IConsentBroker* m_consent; // non-owning, the server's broker
    hwio::mcp::RequestContext m_context;
    hwio::mcp::ToolLimits m_limits;
    std::string m_id;
    DeviceRef m_ref;
};

struct OperationSettings {
    std::string_view tool;
    bool marker = true;    // the start marker (ADR-0105)
    bool busy = true;      // beginBusy / endBusy and the end marker ("done in", "failed")
    bool cursors = false;  // log_cursor_end / terminal_cursor_end in the result (after flashing)
    bool progress = false; // forward operationProgress as MCP progress
};

using OperationStart =
    std::function<hwio::Result<hwio::device::OperationId>(hwio::device::DeviceSession&)>;

// Runs DeviceSession operations one after the other on a J-Link device.
class OperationCall : public DeviceCall {
    Q_OBJECT

public:
    OperationCall(ToolsContext& tools, const hwio::mcp::RequestContext& context,
                  const hwio::mcp::ToolEnv& env, ResolvedDevice device, OperationSettings settings);
    ~OperationCall() override;
    OperationCall(const OperationCall&) = delete;
    OperationCall& operator=(const OperationCall&) = delete;
    OperationCall(OperationCall&&) = delete;
    OperationCall& operator=(OperationCall&&) = delete;

protected:
    // Asks consent for `categories` (nothing when empty), then calls `next`; a denial finishes.
    void withConsent(hwio::mcp::ConsentCategories categories, QJsonObject details,
                     std::function<void()> next);
    // The busy check (internal.busy with the kind) before the first operation, the start marker
    // (`action`) and beginBusy. False when the call finished.
    [[nodiscard]] bool begin(const QString& action);
    // Starts one operation; `then` gets its successful result, errors finish the call (with the
    // end marker). Restarts the stall timer.
    void run(const OperationStart& start,
             std::function<void(const hwio::device::OperationResult&)> then);
    // Success: end marker ("done in", busy operations only), cursors when configured, endBusy,
    // finish.
    void succeed(QJsonObject structured, std::chrono::milliseconds duration);
    // Failure: end marker ("failed" / "cancelled"; busy operations only) when begun, endBusy,
    // finish.
    void failWith(hwio::Error error);
    // Extra cancellation work before an operation runs (e.g. a catalog download); default none.
    virtual void cancelPending() {}
    [[nodiscard]] hwio::device::DeviceSession* session() const { return ref().jlink.data(); }
    [[nodiscard]] std::chrono::milliseconds sinceBegin() const;

    void onCancel() override;
    void deviceGone() override;

private:
    void onProgress(hwio::device::OperationId id, const hwio::device::OperationProgress& progress);
    void onFinished(hwio::device::OperationId id, const hwio::device::OperationResult& result);
    void stalled();
    void endBusy();

    OperationSettings m_settings;
    std::optional<hwio::device::OperationId> m_operation;
    std::function<void(const hwio::device::OperationResult&)> m_then;
    QTimer m_stall;
    std::chrono::steady_clock::time_point m_begun;
    bool m_begunMarker = false;
    bool m_busy = false;
    bool m_cancelling = false;
};

// ---- one-operation tools ------------------------------------------------------------------------

// One DeviceSession operation with consent, markers, busy state and a JSON result.
struct SimpleOperation {
    OperationSettings settings;
    hwio::mcp::ConsentCategories consent; // asked before the operation (nothing when empty)
    QJsonObject details;                  // ConsentRequest::details
    QString action;                       // the start marker's action ("reset app")
    OperationStart start;
    std::function<hwio::Result<QJsonObject>(const hwio::device::OperationResult&)> result;
};

class SimpleOperationCall final : public OperationCall {
    Q_OBJECT

public:
    SimpleOperationCall(ToolsContext& tools, const hwio::mcp::RequestContext& context,
                        const hwio::mcp::ToolEnv& env, ResolvedDevice device, SimpleOperation op);

private:
    SimpleOperation m_op;
};

// Builds the operation from the validated arguments, the J-Link device and its target.
using OperationBuilder = std::function<hwio::Result<SimpleOperation>(
    const QJsonObject& args, const ResolvedDevice& device,
    const hwio::device::TargetProfile& target, const hwio::mcp::ToolLimits& limits)>;

// ToolSpec::start for a SimpleOperation tool: resolves the J-Link device and the target
// (`fixedTarget` instead of the `target` argument when not empty), then builds and runs it.
[[nodiscard]] hwio::mcp::ToolStart operationStart(ToolsContext& context, OperationBuilder builder,
                                                  std::string_view fixedTarget = {});

// Settings of a plain read (no marker, no busy state, ADR-0105).
[[nodiscard]] constexpr OperationSettings readSettings(std::string_view tool) {
    return OperationSettings{
        .tool = tool, .marker = false, .busy = false, .cursors = false, .progress = false};
}

} // namespace hwio::mcp::tools::detail

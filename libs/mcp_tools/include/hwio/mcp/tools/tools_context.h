#pragma once

// ToolsContext - what the MCP device tools share (plan/features/0013 C1-C3, ADR-0150): the
// device provider, the firmware catalog for `flash catalog_id`, options, the resource
// notifications of the server and the scheduler that spreads the regex scans of wait_for_state
// over owner-thread turns (ADR-0097: no owner-thread task may stall the GUI).
//
// Typical use (CLI `hwio mcp`, GUI plan 0014):
//   ToolsContext tools(provider, &catalog);
//   hwio::mcp::Registry registry;
//   if (auto ok = hwio::mcp::tools::registerTools(registry, tools); !ok) { ... }
//   hwio::mcp::McpServer server(std::move(registry), broker, sink, options);
//   tools.attachServer(server);   // resources/updated, resources/list_changed (ADR-0107)
// The context must outlive the server (the tool handlers keep references to it).
//
// Thread safety: owner thread only.

#include "hwio/core/result.h"
#include "hwio/device/console_line.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/mcp/tools/device_provider.h"

#include <QList>
#include <QObject>
#include <QPointer>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace hwio::firmware {
class FirmwareCatalog;
} // namespace hwio::firmware

namespace hwio::device {
class SessionRegistry;
} // namespace hwio::device

namespace hwio::mcp {
class McpServer;
} // namespace hwio::mcp

namespace hwio::mcp::tools {

namespace detail {
class ScanScheduler;
class RemoteCommands;
struct ResourceWatch;
} // namespace detail

struct ToolsOptions {
    // read_memory `to_file` (a plain file name) writes only into this directory (ADR-0182; the
    // CLI's `hwio mcp --dump-dir`, which must exist and is never created); empty =
    // QStandardPaths::CacheLocation + "/mcp" (created on first use).
    std::filesystem::path memoryDumpDirectory;

    // Plan 0041 (ADR-0347): the read-only STICKER tools. `pcscApi` creates the PC/SC backend
    // (empty = hwio::device::createPcscApi()); `stickerKeys` returns the key file the CLI / GUI
    // configured (nullopt = none: only sticker_basic_info works); `registry` counts the short-lived
    // NFC sessions of the tools (nullptr = a registry of the context).
    std::function<hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>>()> pcscApi;
    std::function<std::optional<std::filesystem::path>()> stickerKeys;
    hwio::device::SessionRegistry* registry = nullptr;
};

class ToolsContext final : public QObject {
    Q_OBJECT

public:
    // `provider` and `catalog` must outlive the context. `catalog` may be nullptr: `flash` with a
    // catalog_id then fails with usage.invalid_argument.
    ToolsContext(IDeviceProvider& provider, hwio::firmware::FirmwareCatalog* catalog,
                 ToolsOptions options = {}, QObject* parent = nullptr);
    ~ToolsContext() override;
    ToolsContext(const ToolsContext&) = delete;
    ToolsContext& operator=(const ToolsContext&) = delete;
    ToolsContext(ToolsContext&&) = delete;
    ToolsContext& operator=(ToolsContext&&) = delete;

    [[nodiscard]] IDeviceProvider& provider() const noexcept { return *m_provider; }
    [[nodiscard]] hwio::firmware::FirmwareCatalog* catalog() const noexcept { return m_catalog; }
    [[nodiscard]] const ToolsOptions& options() const noexcept { return m_options; }
    // ToolsOptions::memoryDumpDirectory or its default.
    [[nodiscard]] std::filesystem::path memoryDumpDirectory() const;
    // ToolsOptions::registry or the context's own registry.
    [[nodiscard]] hwio::device::SessionRegistry& stickerRegistry();

    // Forwards device changes to `server` (ADR-0107): resources/list_changed when a device opens
    // or closes, resources/updated for hwio://devices and hwio://device/{id}/status on connection
    // changes, for hwio://device/{id}/log and /terminal on new lines (the server throttles to one
    // per second per URI). One server at a time; a second call replaces the first. Plan 0062
    // (ADR-0436): the notifications of a remote device go only to the clients support allowed.
    void attachServer(hwio::mcp::McpServer& server);
    void detachServer();

    // Internal (tool handlers).
    [[nodiscard]] detail::ScanScheduler& scanScheduler() const noexcept { return *m_scheduler; }
    // Plan 0062: one AI command at a time and the command rate per remote device.
    [[nodiscard]] detail::RemoteCommands& remoteCommands() const noexcept {
        return *m_remoteCommands;
    }

private:
    void devicesChanged();
    void rewatch();
    void watch(const std::string& id, const DeviceRef& ref);
    void linesArrived(const std::string& id, const DeviceRef& ref,
                      const QList<hwio::device::ConsoleLine>& lines);
    // Plan 0062: resources/updated for `uri`, for a remote device only to the allowed clients.
    void notifyDevice(const DeviceRef& ref, const QString& uri);

    IDeviceProvider* m_provider;                // non-owning, never null
    hwio::firmware::FirmwareCatalog* m_catalog; // non-owning, may be null
    ToolsOptions m_options;
    std::unique_ptr<detail::ScanScheduler> m_scheduler;
    std::unique_ptr<detail::RemoteCommands> m_remoteCommands;
    QPointer<hwio::mcp::McpServer> m_server;
    std::unique_ptr<detail::ResourceWatch> m_watch;
    std::unique_ptr<hwio::device::SessionRegistry>
        m_stickerRegistry; // when options.registry is null
};

} // namespace hwio::mcp::tools

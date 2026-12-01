// Firmware tools (plan/features/0013 C2, ADR-0099, ADR-0100, ADR-0101): flash, flash_lte, erase,
// recover. After a successful run they write a marker and return new cursors; the ConsoleLog is
// not cleared (the AI reads only new output with after_cursor).

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/device/device_session.h"
#include "hwio/device/operation.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/designated_firmware.h"
#include "hwio/firmware/firmware_cache.h"
#include "hwio/firmware/firmware_catalog.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/firmware/intel_hex.h"
#include "hwio/firmware/lte_input.h"
#include "hwio/mcp/consent.h"
#include "hwio/mcp/limits.h"
#include "hwio/mcp/offload.h"
#include "hwio/mcp/registry.h"
#include "hwio/mcp/request_context.h"
#include "hwio/mcp/schema.h"
#include "hwio/mcp/tool_call.h"
#include "hwio/mcp/tools/tools_context.h"
#include "tool_support.h"
#include "tools/tools.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QLoggingCategory>
#include <QString>
#include <QStringLiteral>
#include <QtTypes>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace hwio::mcp::tools::detail {

namespace {

namespace fs = std::filesystem;
using hwio::device::DeviceSession;
using hwio::device::OperationResult;
using hwio::mcp::Schema;

constexpr const char* flashDescription =
    "Flash an application firmware image (Intel HEX) into the device: either `path`, an absolute "
    "path to a .hex file on this machine (at most 64 MiB), or `catalog_id`, the 32-digit id of a "
    "HARDWARIO catalog firmware (downloaded and cached) - exactly one of them. The device is "
    "programmed and verified, reset, and the console re-attaches by itself; the UICR and the "
    "Product Information Block are kept unless allow_uicr=true (UICR records of the image are "
    "then programmed; the PIB is always kept). Typically 10-60 s (progress is reported). Needs "
    "the user's permission (flash; uicr with allow_uicr). The console history is NOT cleared: "
    "read only the new firmware's output with read_log / read_terminal "
    "after_cursor=log_cursor_end of the result, and use wait_for_connection to wait for the "
    "console. Common images: build/merged.hex, build/zephyr/merged.hex. J-Link only. On a "
    "customer's device (remote:<n>) only `catalog_id` or `prepared_id` (a prepared "
    "firmware the device's remote.operations list) works; the customer is asked first and the "
    "call waits for the customer's Monitor. On a target with a prepared firmware (a STICKER "
    "over J-Link, target app: STICKER 2.0.0 release) none of path / catalog_id / prepared_id "
    "flashes that firmware (downloaded once, SHA-256 verified, cached).";

constexpr const char* flashLteDescription =
    "Update the LTE modem MCU (CHESTER target \"lte\"): `path` is an absolute path to a Nordic "
    "modem firmware zip (mfw_nrf91x...zip), an LTE bundle zip (modem.zip + application.hex) or "
    "an application .hex for the LTE MCU. Modem firmware updates take several minutes (typically "
    "3-10 min) and need nRF Util; progress is reported. Needs the user's permission (flash). "
    "Afterwards read new output with after_cursor=log_cursor_end of the result. J-Link only. On "
    "a customer's device (remote:<n>) leave `path` out: the customer's HARDWARIO Monitor uses its "
    "recommended LTE firmware after the customer agreed.";

constexpr const char* eraseDescription =
    "Erase the flash of a target MCU. scope \"code\" keeps the UICR and the Product Information "
    "Block; \"all\" erases flash and UICR, and the Product Information Block is lost. Default: "
    "the target's usual scope (CHESTER app: code, lte: all). The firmware is gone afterwards. "
    "Takes a few seconds. Needs the user's permission: erase for scope \"code\"; erase and uicr "
    "for scope \"all\" (it also removes the Product Information Block). J-Link only. STICKER "
    "(target app): \"code\" (its default) erases the firmware and keeps the serial number, keys "
    "and configuration; \"all\" is refused (mcp.tool_not_allowed), as is every erase of an "
    "STM32WL chip of the STM32 chip device (it erases the whole chip).";

constexpr const char* recoverDescription =
    "Recover a locked (read-back protected) MCU: erase all flash, UICR and the Product "
    "Information Block through the CTRL-AP and remove the protection (nRF91: then program the "
    "disable-AP-protect image). Takes up to 60 s. Needs the user's permission (erase and uicr: "
    "the Product Information Block is lost). J-Link only.";

QJsonObject operationOutputSchema() {
    return withDownload(objectOf({{"status", typed("string")},
                                  {"file", typed("string")},
                                  {"catalog_id", typed("string")},
                                  {"prepared", typed("string")},
                                  {"hint", typed("string")},
                                  {"target", typed("string")},
                                  {"operation", typed("string")},
                                  {"duration", typed("number")},
                                  {"chip", nullable("string")},
                                  {"verified", typed("boolean")},
                                  {"log_cursor_end", typed("integer")},
                                  {"terminal_cursor_end", typed("integer")}},
                                 {QStringLiteral("status"), QStringLiteral("target")}));
}

QJsonObject operationJson(std::string_view target, const OperationResult& result) {
    QJsonObject json;
    json.insert(QStringLiteral("status"), QStringLiteral("ok"));
    json.insert(QStringLiteral("target"), qs(target));
    json.insert(QStringLiteral("operation"), qs(hwio::device::operationKindId(result.kind)));
    json.insert(QStringLiteral("duration"), seconds(result.duration));
    json.insert(QStringLiteral("chip"), result.chip && !result.chip->name.empty()
                                            ? QJsonValue(qs(result.chip->name))
                                            : QJsonValue(QJsonValue::Null));
    return json;
}

constexpr OperationSettings programSettings(std::string_view tool) {
    return OperationSettings{
        .tool = tool, .marker = true, .busy = true, .cursors = true, .progress = true};
}

// flash: loads the image (file, or catalog download), asks consent (flash + uicr when the image
// has UICR records and allow_uicr), then runs DeviceSession::flash. The Intel HEX parse (up to
// 64 MiB) runs on an offloaded worker thread (ADR-0162); it gets only the path.
class FlashCall final : public OperationCall {
public:
    FlashCall(ToolsContext& tools, const hwio::mcp::RequestContext& context,
              const hwio::mcp::ToolEnv& env, ResolvedDevice device,
              const hwio::device::TargetProfile& target, const QJsonObject& args)
        : OperationCall(tools, context, env, std::move(device), programSettings("flash")),
          m_target(&target), m_allowUicr(args.value(QStringLiteral("allow_uicr")).toBool()) {
        if (args.contains(QStringLiteral("path"))) {
            m_source = args.value(QStringLiteral("path")).toString();
            m_fromFile = true;
            auto file = inputFile(m_source, limits().imageFileMaxBytes);
            if (!file) {
                completeError(std::move(file).error());
                return;
            }
            using Parsed = hwio::Result<hwio::firmware::FirmwareImage>;
            auto job = env.offloader().submit<Parsed>(
                *this,
                [path = *file](const std::stop_token& stop) -> Parsed {
                    // Review F2: a cancelled call (or a stopping server) ends the parse early.
                    return hwio::firmware::readIntelHexFile(path, stop);
                },
                [this](Parsed image) {
                    if (!image) {
                        completeError(std::move(image).error());
                        return;
                    }
                    proceed(
                        std::make_shared<const hwio::firmware::FirmwareImage>(std::move(*image)));
                });
            if (!job) {
                completeError(std::move(job).error()); // mcp.too_many_requests
                return;
            }
            m_parse = std::move(*job);
            return;
        }
        if (!args.contains(QStringLiteral("catalog_id"))) {
            startPrepared(tools);
            return;
        }
        m_source = args.value(QStringLiteral("catalog_id")).toString();
        auto id = hwio::firmware::FirmwareId::parse(m_source.toStdString());
        if (!id) {
            completeError(std::move(id).error());
            return;
        }
        m_source = qs(id->value());
        if (tools.catalog() == nullptr) {
            completeError(invalidArgument(
                QStringLiteral("The firmware catalog is not available in this server."),
                id->value()));
            return;
        }
        // Plan 0054 D-5 (ADR-0389), like the CLI (ADR-0166): the catalog page first (name and
        // version for the consent prompt, its SHA-256 verifies the download), then the download.
        m_catalog = tools.catalog();
        m_id = std::move(*id);
        m_lookup = m_catalog->lookup(*m_id);
        connect(m_lookup.get(), &hwio::firmware::LookupOperation::finished, this,
                [this] { lookedUp(); });
        if (m_lookup->isFinished()) {
            lookedUp();
        }
    }

protected:
    void cancelPending() override {
        m_parse.cancel();
        if (m_lookup && !m_lookup->isFinished()) {
            m_lookup->cancel();
        }
        if (m_download && !m_download->isFinished()) {
            m_download->cancel();
        }
        if (m_designatedDownload && !m_designatedDownload->isFinished()) {
            m_designatedDownload->cancel();
        }
    }

private:
    // Plan 0058 (ADR-0408, ADR-0409): no source argument - the target's prepared firmware
    // (designatedFirmwareOf(), an Intel HEX) through the designated download and cache that
    // `hwio sticker app flash` without FILE uses.
    void startPrepared(ToolsContext& tools) {
        const auto designated = hwio::device::designatedFirmwareOf(*m_target);
        if (!designated || designated->kind != hwio::firmware::FirmwareKind::AppHex) {
            completeError(invalidArgument(
                QStringLiteral("exactly one of path, catalog_id and prepared_id is required: "
                               "the target %1 has no prepared firmware.")
                    .arg(qs(m_target->id)),
                std::string(m_target->id)));
            return;
        }
        if (tools.catalog() == nullptr) {
            completeError(invalidArgument(
                QStringLiteral("The firmware catalog is not available in this server."),
                std::string(designated->name)));
            return;
        }
        m_prepared = true;
        m_firmwareName = qs(designated->name);
        m_firmwareVersion = qs(designated->version);
        m_source = QStringLiteral("%1 %2").arg(m_firmwareName, m_firmwareVersion);
        m_designatedDownload = tools.catalog()->downloadDesignated(*designated);
        connect(m_designatedDownload.get(), &hwio::firmware::DesignatedOperation::finished, this,
                [this] { designatedDownloaded(); });
        if (m_designatedDownload->isFinished()) {
            designatedDownloaded();
        }
    }

    void designatedDownloaded() {
        if (isFinished() || !m_designatedDownload || !m_designatedDownload->result()) {
            return;
        }
        auto result = *m_designatedDownload->result();
        if (!result) {
            completeError(std::move(result).error());
            return;
        }
        if (!result->image) {
            completeError(makeError(ErrorCode::FirmwareInvalidImage,
                                    "the prepared firmware is not a HEX file"));
            return;
        }
        proceed(result->image);
    }

    // The catalog page was read (or not): an unreadable page does not stop the flash (the HEX
    // download is authoritative, as in the CLI); the prompt then shows the catalog ID only.
    void lookedUp() {
        if (isFinished() || m_download || !m_lookup || !m_lookup->result() || !m_id) {
            return;
        }
        const hwio::Result<hwio::firmware::CatalogInfo>& info = *m_lookup->result();
        std::optional<hwio::firmware::Sha256> expected;
        if (info) {
            m_firmwareName = boundedField(info->name);
            m_firmwareVersion = boundedField(info->version);
            expected = info->sha256;
        } else if (info.error().code == hwio::ErrorCode::Cancelled) {
            completeError(info.error());
            return;
        } else {
            qCInfo(hwio::log::lcMcp).noquote()
                << "Catalog page not read:" << qs(m_id->value()) << qs(info.error().detail);
        }
        m_download = m_catalog->download(
            *m_id, hwio::firmware::DownloadOptions{.noCache = false, .expectedSha256 = expected});
        connect(m_download.get(), &hwio::firmware::CatalogOperation::finished, this,
                [this] { downloaded(); });
        if (m_download->isFinished()) {
            downloaded();
        }
    }

    // At most maxCatalogFieldBytes of UTF-8, cut at a character boundary (parseCatalogPage()
    // already rejects longer fields; this keeps the consent details bounded on their own).
    static QString boundedField(std::string_view text) {
        if (text.size() > hwio::firmware::maxCatalogFieldBytes) {
            std::size_t end = hwio::firmware::maxCatalogFieldBytes;
            while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
                --end;
            }
            text = text.substr(0, end);
        }
        return qs(text);
    }

    void downloaded() {
        if (isFinished() || !m_download || !m_download->result()) {
            return;
        }
        auto result = *m_download->result();
        if (!result) {
            completeError(std::move(result).error());
            return;
        }
        proceed(result->image);
    }

    void proceed(std::shared_ptr<const hwio::firmware::FirmwareImage> image) {
        if (isFinished()) {
            return;
        }
        m_image = std::move(image);
        // Plan 0058 (ADR-0407): an image that writes a preserved range is refused before the
        // consent (the worker checks again).
        if (!m_target->preserved.empty()) {
            for (const hwio::firmware::Segment& segment : m_image->segments()) {
                if (hwio::Status allowed = hwio::device::checkFlashWrite(*m_target, segment.address,
                                                                         segment.data.size(), true);
                    !allowed) {
                    completeError(std::move(allowed).error());
                    return;
                }
            }
        }
        hwio::mcp::ConsentCategories consent = hwio::mcp::ConsentCategory::Flash;
        const bool uicr = m_image->intersects(m_target->uicr);
        if (uicr && m_allowUicr) {
            consent |= hwio::mcp::ConsentCategory::Uicr; // ADR-0101
        }
        QJsonObject details;
        details.insert(sourceKey(), m_source);
        // Plan 0054 (ADR-0389): what the catalog page says, only when it was read.
        if (!m_firmwareName.isEmpty()) {
            details.insert(QStringLiteral("firmware_name"), m_firmwareName);
            details.insert(QStringLiteral("firmware_version"), m_firmwareVersion);
        }
        details.insert(QStringLiteral("target"), qs(m_target->id));
        details.insert(QStringLiteral("size"), static_cast<qint64>(m_image->totalBytes()));
        details.insert(QStringLiteral("sha256"), qs(m_image->sha256()));
        details.insert(QStringLiteral("uicr"), uicr && m_allowUicr);
        withConsent(consent, details, [this] { program(); });
    }

    void program() {
        const QString name = m_fromFile
                                 ? QString::fromStdU16String(
                                       fs::path(m_source.toStdU16String()).filename().u16string())
                                 : m_source;
        if (!begin(QStringLiteral("flash %1 (%2)").arg(name, qs(m_target->id)))) {
            return;
        }
        const std::string target(m_target->id);
        const hwio::device::FlashOptions options{
            .halt = false, .allowUicr = m_allowUicr, .guided = false};
        run([this, target,
             options](DeviceSession& session) { return session.flash(target, m_image, options); },
            [this](const OperationResult& result) {
                QJsonObject json = operationJson(m_target->id, result);
                json.insert(sourceKey(), m_source);
                json.insert(QStringLiteral("verified"), true);
                insertDownload(json, result.download); // ADR-0376
                // Plan 0058 (ADR-0410): e.g. "disconnect the J-Link and reinsert the battery".
                if (result.hint) {
                    json.insert(QStringLiteral("hint"),
                                qs(hwio::device::operationHintId(*result.hint)));
                }
                succeed(std::move(json), result.duration);
            });
    }

    [[nodiscard]] QString sourceKey() const {
        if (m_prepared) {
            return QStringLiteral("prepared");
        }
        return m_fromFile ? QStringLiteral("file") : QStringLiteral("catalog_id");
    }

    const hwio::device::TargetProfile* m_target; // non-owning, static profile data
    bool m_allowUicr;
    bool m_fromFile = false;
    bool m_prepared = false; // plan 0058: the target's prepared firmware
    std::unique_ptr<hwio::firmware::DesignatedOperation> m_designatedDownload;
    QString m_source;
    hwio::mcp::Offloader::Handle m_parse; // the offloaded HEX parse (cancelled with the call)
    // Catalog ID only: the catalog (non-owning, ToolsContext's, outlives the calls), the ID, the
    // page lookup (before the download) and its name / version ("" when the page was not read).
    hwio::firmware::FirmwareCatalog* m_catalog = nullptr;
    std::optional<hwio::firmware::FirmwareId> m_id;
    std::unique_ptr<hwio::firmware::LookupOperation> m_lookup;
    QString m_firmwareName;
    QString m_firmwareVersion;
    std::unique_ptr<hwio::firmware::CatalogOperation> m_download;
    std::shared_ptr<const hwio::firmware::FirmwareImage> m_image;
};

// flash_lte: classifies the input on an offloaded worker thread (ADR-0162: a zip is opened and a
// bundle extracted, a .hex parsed), asks consent (flash), then runs the matching operation.
class FlashLteCall final : public OperationCall {
public:
    FlashLteCall(ToolsContext& tools, const hwio::mcp::RequestContext& context,
                 const hwio::mcp::ToolEnv& env, ResolvedDevice device,
                 const hwio::device::TargetProfile& target, QString path)
        : OperationCall(tools, context, env, std::move(device), programSettings("flash_lte")),
          m_target(target.id), m_path(std::move(path)) {
        auto file = inputFile(m_path, limits().imageFileMaxBytes);
        if (!file) {
            completeError(std::move(file).error());
            return;
        }
        m_name = QString::fromStdU16String(file->filename().u16string());
        using Classified = hwio::Result<hwio::firmware::LteInput>;
        auto job = env.offloader().submit<Classified>(
            *this,
            [path = *file](const std::stop_token& stop) -> Classified {
                // Review F2: the HEX parse and the zip extraction observe the stop token.
                return hwio::firmware::classifyLteInput(path, stop);
            },
            [this](Classified input) {
                if (!input) {
                    completeError(std::move(input).error());
                    return;
                }
                classified(std::move(*input));
            });
        if (!job) {
            completeError(std::move(job).error()); // mcp.too_many_requests
            return;
        }
        m_classify = std::move(*job);
    }

protected:
    void cancelPending() override { m_classify.cancel(); }

private:
    void classified(hwio::firmware::LteInput input) {
        if (isFinished()) {
            return;
        }
        const std::string id = m_target;
        const hwio::device::FlashOptions options{
            .halt = false, .allowUicr = false, .guided = false};
        QString kind;
        if (auto* bundle = std::get_if<hwio::firmware::LteBundle>(&input)) {
            kind = QStringLiteral("bundle");
            auto shared = std::make_shared<const hwio::firmware::LteBundle>(std::move(*bundle));
            m_start = [id, shared, options](DeviceSession& s) {
                return s.flashLteBundle(id, shared, options);
            };
        } else if (const auto* modem = std::get_if<hwio::firmware::ModemOnly>(&input)) {
            kind = QStringLiteral("modem");
            m_start = [id, zip = modem->path](DeviceSession& s) { return s.updateModem(id, zip); };
        } else {
            kind = QStringLiteral("hex");
            m_hex = true;
            auto shared = std::make_shared<const hwio::firmware::FirmwareImage>(
                std::move(std::get<hwio::firmware::AppHex>(input).image));
            m_start = [id, shared, options](DeviceSession& s) {
                return s.flash(id, shared, options);
            };
        }
        QJsonObject details;
        details.insert(QStringLiteral("file"), m_path);
        details.insert(QStringLiteral("target"), qs(id));
        details.insert(QStringLiteral("kind"), kind);
        withConsent(hwio::mcp::ConsentCategory::Flash, details, [this] { program(); });
    }

    void program() {
        if (!begin(QStringLiteral("flash_lte %1").arg(m_name))) {
            return;
        }
        run(m_start, [this](const OperationResult& result) {
            QJsonObject json = operationJson(m_target, result);
            json.insert(QStringLiteral("file"), m_path);
            if (m_hex) {
                insertDownload(json, result.download); // ADR-0376: an application hex only
            }
            succeed(std::move(json), result.duration);
        });
    }

    std::string m_target;
    QString m_path;
    QString m_name;
    bool m_hex = false; // an application hex (not a bundle or modem firmware)
    OperationStart m_start;
    hwio::mcp::Offloader::Handle m_classify; // the offloaded classification
};

hwio::Status addFlash(hwio::mcp::Registry& registry, ToolsContext& context) {
    return addTool(
        registry,
        hwio::mcp::ToolSpec{
            .name = "flash",
            .title = "Flash firmware",
            .description = flashDescription,
            .inputSchema =
                Schema::object()
                    .property(QStringLiteral("device"), deviceArgument())
                    .property(QStringLiteral("path"),
                              Schema::string(QStringLiteral("Absolute path to an Intel HEX file."))
                                  .minLength(1)
                                  .maxLength(1024))
                    .property(QStringLiteral("catalog_id"),
                              Schema::string(QStringLiteral("32-digit HARDWARIO firmware id."))
                                  .pattern(QStringLiteral("^[0-9a-fA-F]{32}$")))
                    .property(QStringLiteral("prepared_id"),
                              Schema::string(QStringLiteral("A customer's device only: the id of "
                                                            "a prepared firmware it lists."))
                                  .pattern(QStringLiteral("^[a-z0-9-]{1,32}$")))
                    .property(QStringLiteral("target"), targetArgument())
                    .property(
                        QStringLiteral("allow_uicr"),
                        Schema::boolean(QStringLiteral("Also program the image's UICR records "
                                                       "(the PIB is kept)."))
                            .defaultValue(false))
                    .json(),
            .outputSchema = operationOutputSchema(),
            .annotations = destructive,
            .consent = hwio::mcp::ConsentCategory::Flash,
            .marker = true,
            .start = [&context](const hwio::mcp::RequestContext& rc, const QJsonObject& args,
                                hwio::mcp::ToolEnv& env) -> std::unique_ptr<hwio::mcp::ToolCall> {
                if (args.contains(QStringLiteral("prepared_id"))) { // plan 0062
                    return failed(invalidArgument(
                        QStringLiteral("prepared_id works only on a customer's device "
                                       "(remote:<n>); use path or catalog_id."),
                        "prepared_id"));
                }
                auto device = resolveJLinkDevice(context.provider(), args);
                if (!device) {
                    return failed(std::move(device).error());
                }
                auto target = resolveTarget(*device->ref.console, args);
                if (!target) {
                    return failed(std::move(target).error());
                }
                return std::make_unique<FlashCall>(context, rc, env, std::move(*device), **target,
                                                   args);
            },
            .validate = [](const QJsonObject& args,
                           const hwio::mcp::Limits&) -> std::optional<hwio::mcp::ValidationError> {
                const bool path = args.contains(QStringLiteral("path"));
                const bool id = args.contains(QStringLiteral("catalog_id"));
                const bool prepared = args.contains(QStringLiteral("prepared_id"));
                // Plan 0058: none = the target's prepared firmware (checked by the call).
                if (static_cast<int>(path) + static_cast<int>(id) + static_cast<int>(prepared) >
                    1) {
                    return invalid(path ? QStringLiteral("catalog_id") : QStringLiteral("path"),
                                   QStringLiteral("exactly one of path, catalog_id and "
                                                  "prepared_id is required"));
                }
                return std::nullopt;
            }});
}

hwio::Status addFlashLte(hwio::mcp::Registry& registry, ToolsContext& context) {
    return addTool(
        registry,
        hwio::mcp::ToolSpec{
            .name = "flash_lte",
            .title = "Update the LTE modem",
            .description = flashLteDescription,
            .inputSchema =
                Schema::object()
                    .property(QStringLiteral("device"), deviceArgument())
                    .property(
                        QStringLiteral("path"),
                        Schema::string(
                            QStringLiteral("Absolute path to a modem firmware zip, an "
                                           "LTE bundle zip or a .hex file (required, except on a "
                                           "customer's device)."))
                            .minLength(1)
                            .maxLength(1024))
                    .json(),
            .outputSchema = operationOutputSchema(),
            .annotations = destructive,
            .consent = hwio::mcp::ConsentCategory::Flash,
            .marker = true,
            .start = [&context](const hwio::mcp::RequestContext& rc, const QJsonObject& args,
                                hwio::mcp::ToolEnv& env) -> std::unique_ptr<hwio::mcp::ToolCall> {
                auto device = resolveJLinkDevice(context.provider(), args);
                if (!device) {
                    return failed(std::move(device).error());
                }
                // Plan 0062: `path` is optional in the schema (a customer's device takes none).
                if (!args.contains(QStringLiteral("path"))) {
                    return failed(invalidArgument(QStringLiteral("path is required."), "path"));
                }
                QJsonObject targetArgs = args;
                targetArgs.insert(QStringLiteral("target"), QStringLiteral("lte"));
                auto target = resolveTarget(*device->ref.console, targetArgs);
                if (!target) {
                    return failed(std::move(target).error());
                }
                return std::make_unique<FlashLteCall>(
                    context, rc, env, std::move(*device), **target,
                    args.value(QStringLiteral("path")).toString());
            },
            .validate = {}});
}

hwio::Status addErase(hwio::mcp::Registry& registry, ToolsContext& context) {
    return addTool(
        registry,
        hwio::mcp::ToolSpec{
            .name = "erase",
            .title = "Erase flash",
            .description = eraseDescription,
            .inputSchema =
                Schema::object()
                    .property(QStringLiteral("device"), deviceArgument())
                    .property(QStringLiteral("target"), targetArgument())
                    .property(QStringLiteral("scope"),
                              Schema::string(QStringLiteral("\"code\" or \"all\" (default: "
                                                            "the target's usual scope)."))
                                  .enumValues({QStringLiteral("code"), QStringLiteral("all")}))
                    .json(),
            .outputSchema =
                withDownload(objectOf({{"scope", typed("string")},
                                       {"target", typed("string")},
                                       {"duration", typed("number")},
                                       {"log_cursor_end", typed("integer")},
                                       {"terminal_cursor_end", typed("integer")}},
                                      {QStringLiteral("scope"), QStringLiteral("duration")})),
            .annotations = destructive,
            .consent = hwio::mcp::ConsentCategory::Erase,
            .marker = true,
            .start = operationStart(
                context,
                [](const QJsonObject& args, const ResolvedDevice&,
                   const hwio::device::TargetProfile& target,
                   const hwio::mcp::ToolLimits&) -> hwio::Result<SimpleOperation> {
                    const std::string id(target.id);
                    const QString requested = args.value(QStringLiteral("scope")).toString();
                    hwio::device::EraseScope scope = target.defaultErase;
                    if (!requested.isEmpty()) {
                        scope = requested == QStringLiteral("all") ? hwio::device::EraseScope::All
                                                                   : hwio::device::EraseScope::Code;
                    }
                    // Plan 0058 (ADR-0452): by what the erase does - on STM32 a "code" erase of a
                    // target without preserved ranges is a whole-chip erase too.
                    if (target.refuseFullEraseOverMcp &&
                        hwio::device::erasesWholeChip(target, scope)) {
                        return std::unexpected(fullEraseRefused(target, "erase"));
                    }
                    const QString scopeText = scope == hwio::device::EraseScope::All
                                                  ? QStringLiteral("all")
                                                  : QStringLiteral("code");
                    QJsonObject details;
                    details.insert(QStringLiteral("target"), qs(id));
                    details.insert(QStringLiteral("scope"), scopeText);
                    // ADR-0161: erasing everything also removes the PIB, which `uicr` protects.
                    hwio::mcp::ConsentCategories consent = hwio::mcp::ConsentCategory::Erase;
                    if (scope == hwio::device::EraseScope::All) {
                        consent |= hwio::mcp::ConsentCategory::Uicr;
                    }
                    return SimpleOperation{
                        .settings = programSettings("erase"),
                        .consent = consent,
                        .details = details,
                        .action = QStringLiteral("erase %1 (%2)").arg(qs(id), scopeText),
                        .start = [id, scope](DeviceSession& s) { return s.erase(id, scope); },
                        .result =
                            [id, scopeText](const OperationResult& r) -> hwio::Result<QJsonObject> {
                            QJsonObject json;
                            json.insert(QStringLiteral("scope"), scopeText);
                            json.insert(QStringLiteral("target"), qs(id));
                            json.insert(QStringLiteral("duration"), seconds(r.duration));
                            insertDownload(json, r.download); // ADR-0376: scope code only
                            return json;
                        }};
                }),
            .validate = {}});
}

hwio::Status addRecover(hwio::mcp::Registry& registry, ToolsContext& context) {
    return addTool(
        registry,
        hwio::mcp::ToolSpec{
            .name = "recover",
            .title = "Recover a locked MCU",
            .description = recoverDescription,
            .inputSchema = Schema::object()
                               .property(QStringLiteral("device"), deviceArgument())
                               .property(QStringLiteral("target"), targetArgument())
                               .json(),
            .outputSchema = objectOf({{"target", typed("string")},
                                      {"duration", typed("number")},
                                      {"log_cursor_end", typed("integer")},
                                      {"terminal_cursor_end", typed("integer")}},
                                     {QStringLiteral("duration")}),
            .annotations = destructive,
            // ADR-0161: recover wipes the PIB too (erase + uicr).
            .consent = hwio::mcp::ConsentCategories(hwio::mcp::ConsentCategory::Erase) |
                       hwio::mcp::ConsentCategory::Uicr,
            .marker = true,
            .start = operationStart(
                context,
                [](const QJsonObject&, const ResolvedDevice&,
                   const hwio::device::TargetProfile& target,
                   const hwio::mcp::ToolLimits&) -> hwio::Result<SimpleOperation> {
                    const std::string id(target.id);
                    QJsonObject details;
                    details.insert(QStringLiteral("target"), qs(id));
                    return SimpleOperation{
                        .settings = programSettings("recover"),
                        .consent = hwio::mcp::ConsentCategories(hwio::mcp::ConsentCategory::Erase) |
                                   hwio::mcp::ConsentCategory::Uicr,
                        .details = details,
                        .action = QStringLiteral("recover %1").arg(qs(id)),
                        .start = [id](DeviceSession& s) { return s.recover(id); },
                        .result = [id](const OperationResult& r) -> hwio::Result<QJsonObject> {
                            QJsonObject json;
                            json.insert(QStringLiteral("target"), qs(id));
                            json.insert(QStringLiteral("duration"), seconds(r.duration));
                            return json;
                        }};
                }),
            .validate = {}});
}

} // namespace

hwio::Status registerFirmwareTools(hwio::mcp::Registry& registry, ToolsContext& context) {
    for (const auto& add : {&addFlash, &addFlashLte, &addErase, &addRecover}) {
        if (auto added = add(registry, context); !added) {
            return added;
        }
    }
    return {};
}

} // namespace hwio::mcp::tools::detail

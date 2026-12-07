// Plan 0041 step 12 (ADR-0347): the read-only STICKER tools at the read consent level (no
// consent): nfc_list_readers, sticker_basic_info, sticker_info, sticker_config,
// sticker_radio_state, sticker_history. No write, reset, key or raw-console tools. Secret keys and
// vendor tokens are never accepted or returned; LoRaWAN key fields are "<redacted>". Device id
// "nfc:<reader>/<serial>" (ADR-0098 extended).
//
// Every call opens a short-lived device::StickerSession on its own worker thread and polls the
// futures with a timer, so the owner thread never waits (ADR-0097).

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/mcp/registry.h"
#include "hwio/mcp/request_context.h"
#include "hwio/mcp/schema.h"
#include "hwio/mcp/tool_call.h"
#include "hwio/mcp/tools/tools_context.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "tool_support.h"
#include "tools.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <qtypes.h>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace hwio::mcp::tools::detail {

namespace {

namespace proto = hwio::sticker::proto;
using hwio::mcp::Schema;

constexpr std::uint32_t maxHistoryPagesPerCall = 50;
constexpr std::chrono::milliseconds pollInterval{20};

QString q(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::string hexText(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte b : bytes) {
        text += std::format("{:02x}", std::to_integer<unsigned>(b));
    }
    return text;
}

hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>> pcscApi(ToolsContext& context) {
    if (context.options().pcscApi) {
        return context.options().pcscApi();
    }
    return hwio::device::createPcscApi();
}

bool isSamSlot(const std::string& name) { return name.find(" SAM]") != std::string::npos; }

hwio::Result<std::string> chooseReader(hwio::hw::pcsc::IPcscApi& api, const std::string& wanted) {
    auto readers = hwio::hw::pcsc::enumerateReaders(api);
    if (!readers) {
        return std::unexpected(std::move(readers).error());
    }
    std::vector<std::string> candidates;
    for (const hwio::hw::pcsc::ReaderInfo& reader : *readers) {
        if (!wanted.empty() ? reader.name.find(wanted) != std::string::npos
                            : (reader.tagPresent && !isSamSlot(reader.name))) {
            candidates.push_back(reader.name);
        }
    }
    if (candidates.size() > 1) {
        std::erase_if(candidates, isSamSlot);
    }
    if (candidates.size() == 1) {
        return candidates.front();
    }
    if (candidates.empty()) {
        return std::unexpected(hwio::makeError(
            wanted.empty() ? hwio::ErrorCode::NfcNoTag : hwio::ErrorCode::NfcNoReader,
            wanted.empty() ? "no reader with a tag" : "no reader matches " + wanted));
    }
    return std::unexpected(hwio::makeError(hwio::ErrorCode::McpDeviceAmbiguous,
                                           "more than one reader: give `reader`"));
}

// "nfc:<reader>/<serial>" -> reader, serial.
std::pair<std::string, std::optional<std::uint32_t>> parseDevice(const QJsonObject& args) {
    std::string reader = args.value(QStringLiteral("reader")).toString().toStdString();
    std::optional<std::uint32_t> serial;
    const std::string device = args.value(QStringLiteral("device")).toString().toStdString();
    if (device.starts_with("nfc:")) {
        const std::size_t slash = device.rfind('/');
        if (slash != std::string::npos && slash > 4) {
            reader = device.substr(4, slash - 4);
            try {
                serial = static_cast<std::uint32_t>(std::stoul(device.substr(slash + 1)));
            } catch (...) { // NOLINT(bugprone-empty-catch): a bad serial means "any STICKER"
            }
        } else {
            reader = device.substr(4);
        }
    }
    return {reader, serial};
}

using Operation = std::function<hwio::Result<QJsonObject>(hwio::sticker::StickerClient&,
                                                          const proto::BasicInfo&)>;

// One STICKER operation: choose the reader, open a session, set the configured keys, run, close.
class StickerCall final : public hwio::mcp::ToolCall {
public:
    StickerCall(ToolsContext& tools, const QJsonObject& args, bool needsKey, Operation operation)
        : m_tools(tools), m_needsKey(needsKey), m_operation(std::move(operation)) {
        std::tie(m_reader, m_serial) = parseDevice(args);
        m_timer.setInterval(pollInterval);
        connect(&m_timer, &QTimer::timeout, this, &StickerCall::poll);
        QTimer::singleShot(0, this, &StickerCall::begin);
    }
    ~StickerCall() override {
        if (m_session) {
            m_session->close();
        }
    }
    StickerCall(const StickerCall&) = delete;
    StickerCall& operator=(const StickerCall&) = delete;
    StickerCall(StickerCall&&) = delete;
    StickerCall& operator=(StickerCall&&) = delete;

protected:
    void onCancel() override {
        if (m_session) {
            m_session->close();
        }
    }

private:
    void fail(const hwio::Error& error) {
        m_timer.stop();
        if (m_session) {
            m_session->close();
        }
        finish(hwio::mcp::toolErrorResult(error));
    }

    void begin() {
        if (isCancelled()) {
            return;
        }
        auto api = pcscApi(m_tools);
        if (!api) {
            fail(std::move(api).error());
            return;
        }
        auto reader = chooseReader(**api, m_reader);
        if (!reader) {
            fail(std::move(reader).error());
            return;
        }
        m_reader = *reader;
        auto session = hwio::device::StickerSession::create(
            m_tools.stickerRegistry(),
            hwio::device::StickerSession::Options{.api = *api,
                                                  .reader = m_reader,
                                                  .profile = nullptr,
                                                  .tagWait = std::chrono::seconds(5),
                                                  .expectedSerial = m_serial,
                                                  .onStateChanged = {}});
        if (!session) {
            fail(std::move(session).error());
            return;
        }
        m_session = std::move(*session);
        m_opening = m_session->open();
        m_timer.start();
    }

    // The session is open: checks the key and starts the operation.
    void onOpened() {
        auto basic = m_opening.get();
        if (!basic) {
            fail(std::move(basic).error());
            return;
        }
        m_basic = *basic;
        setDeviceId(std::format("nfc:{}/{}", m_reader, m_basic.serialNumber));
        const std::shared_ptr<StickerKeyAccess>& stickers = m_tools.options().stickers;
        if (stickers && stickers->recordRead) {
            stickers->recordRead(m_basic); // ADR-0466: a local side effect, never in the reply
        }
        if (!m_needsKey) {
            start(std::nullopt);
            return;
        }
        if (!stickers || !stickers->findKeys) {
            fail(noKeyError("no database of saved STICKERs"));
            return;
        }
        m_lookup = stickers->findKeys(m_basic.serialNumber); // poll() continues
    }

    // The key lookup finished: checks the key and starts the operation.
    void onKeys() {
        hwio::Result<std::optional<hwio::sticker::DeviceKeys>> found =
            std::unexpected(hwio::makeError(hwio::ErrorCode::Cancelled, "lookup dropped"));
        try {
            found = m_lookup.get();
        } catch (const std::future_error&) { // the database closed
        }
        if (!found) {
            fail(found.error()); // stickerdb.*: the database's error, not "unknown device"
            return;
        }
        if (!*found || !(*found)->secretKey) {
            fail(noKeyError(std::format("serial {}", m_basic.serialNumber)));
            return;
        }
        start(std::move(*found));
    }

    [[nodiscard]] Error noKeyError(std::string detail) const {
        Error error = hwio::makeError(hwio::ErrorCode::StickerUnknownDevice, std::move(detail));
        error.message = std::format("No key of STICKER {} is saved in HARDWARIO Monitor.",
                                    m_basic.serialNumber);
        return error;
    }

    // Runs the operation with the keys (if any) handed to the client on the worker.
    void start(std::optional<hwio::sticker::DeviceKeys> device) {
        auto shared = std::make_shared<std::optional<hwio::sticker::DeviceKeys>>(std::move(device));
        const proto::BasicInfo basicInfo = m_basic;
        Operation op = m_operation;
        m_running = m_session->run<QJsonObject>(
            "mcp",
            [shared, basicInfo,
             op](hwio::sticker::StickerClient& client) -> hwio::Result<QJsonObject> {
                if (*shared && (*shared)->secretKey) {
                    client.setOwnerKey((*shared)->secretKey->clone());
                    if ((*shared)->previousSecretKey) {
                        client.setPreviousOwnerKey((*shared)->previousSecretKey->clone());
                    }
                    if (auto chosen = client.selectOwnerKey(); !chosen) {
                        return std::unexpected(std::move(chosen).error());
                    }
                }
                return op(client, basicInfo);
            });
    }

    void poll() {
        if (m_opening.valid()) {
            if (m_opening.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
                onOpened();
            }
            return;
        }
        if (m_lookup.valid()) {
            if (m_lookup.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
                onKeys();
            }
            return;
        }
        if (!m_running.valid() ||
            m_running.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) {
            return;
        }
        auto result = m_running.get();
        m_timer.stop();
        m_session->close();
        if (!result) {
            finish(hwio::mcp::toolErrorResult(result.error()));
            return;
        }
        QJsonObject structured = *result;
        structured[QStringLiteral("device")] = q(deviceId());
        finish(hwio::mcp::toolResult(structured));
    }

    ToolsContext& m_tools;
    bool m_needsKey;
    Operation m_operation;
    std::string m_reader;
    std::optional<std::uint32_t> m_serial;
    std::unique_ptr<hwio::device::StickerSession> m_session;
    std::future<hwio::Result<proto::BasicInfo>> m_opening;
    std::future<hwio::Result<std::optional<hwio::sticker::DeviceKeys>>> m_lookup;
    std::future<hwio::Result<QJsonObject>> m_running;
    proto::BasicInfo m_basic;
    QTimer m_timer;
};

QJsonObject basicJson(const proto::BasicInfo& basic) {
    QJsonObject object;
    object[QStringLiteral("serial")] = static_cast<qint64>(basic.serialNumber);
    object[QStringLiteral("configVersion")] = static_cast<qint64>(basic.configVersion);
    object[QStringLiteral("firmware")] =
        q(std::format("{}.{}.{}", basic.fwMajor, basic.fwMinor, basic.fwPatch));
    return object;
}

// The config with the LoRaWAN key fields redacted (ADR-0347).
QJsonObject redactedConfig(const proto::ConfigValues& config) {
    QJsonObject root;
    for (const auto& [group, fields] : config.groups) {
        QJsonObject object;
        for (const auto& [number, value] : fields) {
            const hwio::sticker::Setting* setting = hwio::sticker::findSetting(group, number);
            if (setting == nullptr) {
                continue;
            }
            object[q(setting->name)] = setting->secret
                                           ? QStringLiteral("<redacted>")
                                           : q(hwio::sticker::formatSettingValue(*setting, value));
        }
        root[q(proto::configGroupName(group))] = object;
    }
    return root;
}

Schema deviceArgs() {
    return Schema::object()
        .property(
            QStringLiteral("device"),
            Schema::string(QStringLiteral("nfc:<reader>/<serial> (optional; default: the only "
                                          "reader with a STICKER)")))
        .property(QStringLiteral("reader"),
                  Schema::string(QStringLiteral("Part of the NFC reader name (optional)")));
}

hwio::Status addStickerTool(hwio::mcp::Registry& registry, ToolsContext& context,
                            std::string_view name, std::string_view title,
                            std::string_view description, const Schema& input, bool needsKey,
                            const std::function<Operation(const QJsonObject&)>& makeOperation) {
    return addTool(registry,
                   hwio::mcp::ToolSpec{
                       .name = name,
                       .title = title,
                       .description = description,
                       .inputSchema = input.json(),
                       .outputSchema = typed("object"),
                       .annotations = readOnly,
                       .consent = {},
                       .marker = false,
                       .start = [&context, needsKey, makeOperation](
                                    const hwio::mcp::RequestContext&, const QJsonObject& args,
                                    hwio::mcp::ToolEnv&) -> std::unique_ptr<hwio::mcp::ToolCall> {
                           return std::make_unique<StickerCall>(context, args, needsKey,
                                                                makeOperation(args));
                       },
                       .validate = {}});
}

std::unique_ptr<hwio::mcp::ToolCall> listReaders(ToolsContext& context) {
    auto api = pcscApi(context);
    if (!api) {
        return failed(std::move(api).error());
    }
    auto readers = hwio::hw::pcsc::enumerateReaders(**api);
    if (!readers) {
        return failed(std::move(readers).error());
    }
    QJsonArray list;
    for (const hwio::hw::pcsc::ReaderInfo& reader : *readers) {
        QJsonObject row;
        row[QStringLiteral("name")] = q(reader.name);
        row[QStringLiteral("tagPresent")] = reader.tagPresent;
        row[QStringLiteral("inUse")] = reader.exclusive;
        row[QStringLiteral("quirks")] =
            q(hwio::hw::pcsc::quirkIdText(hwio::hw::pcsc::quirksFor(reader.name).id));
        list.append(row);
    }
    QJsonObject result;
    result[QStringLiteral("readers")] = list;
    return done(result);
}

hwio::Status addListReadersTool(hwio::mcp::Registry& registry, ToolsContext& context) {
    return addTool(
        registry,
        hwio::mcp::ToolSpec{
            .name = "nfc_list_readers",
            .title = "List NFC readers",
            .description =
                "Lists the PC/SC NFC readers and whether a tag is on each (STICKER over NFC).",
            .inputSchema = Schema::object().json(),
            .outputSchema =
                objectOf({{"readers", arrayOf(typed("object"))}}, {QStringLiteral("readers")}),
            .annotations = readOnly,
            .consent = {},
            .marker = false,
            .start = [&context](const hwio::mcp::RequestContext&, const QJsonObject&,
                                hwio::mcp::ToolEnv&) -> std::unique_ptr<hwio::mcp::ToolCall> {
                return listReaders(context);
            },
            .validate = {}});
}

hwio::Result<QJsonObject> infoResult(hwio::sticker::StickerClient& client,
                                     const proto::BasicInfo& basic) {
    auto info = client.info();
    if (!info) {
        return std::unexpected(std::move(info).error());
    }
    QJsonObject object = basicJson(basic);
    object[QStringLiteral("deviceStatus")] = static_cast<qint64>(info->deviceStatus.value_or(0));
    if (info->battery) {
        object[QStringLiteral("batteryMv")] = static_cast<qint64>(*info->battery);
    }
    if (info->uptimeS) {
        object[QStringLiteral("uptimeS")] = static_cast<qint64>(*info->uptimeS);
    }
    if (info->unixTime) {
        object[QStringLiteral("unixTime")] = static_cast<qint64>(*info->unixTime);
    }
    if (info->devEui) {
        object[QStringLiteral("devEui")] = q(hexText(*info->devEui));
    }
    QJsonArray alarms;
    for (const proto::AlarmStatus& alarm : info->activeAlarms) {
        QJsonObject a;
        a[QStringLiteral("slot")] = static_cast<qint64>(alarm.slot);
        a[QStringLiteral("type")] = static_cast<qint64>(alarm.type);
        a[QStringLiteral("channel")] = static_cast<qint64>(alarm.channel);
        alarms.append(a);
    }
    object[QStringLiteral("activeAlarms")] = alarms;
    return object;
}

hwio::Result<QJsonObject> configResult(hwio::sticker::StickerClient& client,
                                       const proto::BasicInfo& basic) {
    auto config = client.config();
    if (!config) {
        return std::unexpected(std::move(config).error());
    }
    QJsonObject object = basicJson(basic);
    object[QStringLiteral("config")] = redactedConfig(*config);
    return object;
}

hwio::Result<QJsonObject> radioStateResult(hwio::sticker::StickerClient& client,
                                           const proto::BasicInfo& basic) {
    auto state = client.radioState();
    if (!state) {
        return std::unexpected(std::move(state).error());
    }
    QJsonObject fields;
    for (const proto::ScalarField& field : proto::radioStateFields()) {
        if (const auto it = state->fields.find(field.number); it != state->fields.end()) {
            fields[q(field.name)] = static_cast<qint64>(it->second);
        }
    }
    QJsonObject object = basicJson(basic);
    object[QStringLiteral("radio")] = fields;
    return object;
}

hwio::Result<QJsonObject> historyResult(hwio::sticker::StickerClient& client,
                                        const proto::BasicInfo& basic,
                                        const proto::ReqHistoryPage& request, std::uint32_t pages) {
    auto frames = client.history(request, pages);
    if (!frames) {
        return std::unexpected(std::move(frames).error());
    }
    QJsonArray list;
    for (const proto::HistoryFrame& frame : *frames) {
        QJsonObject page;
        page[QStringLiteral("t0_unix")] = static_cast<qint64>(frame.t0Unix);
        page[QStringLiteral("interval_s")] = static_cast<qint64>(frame.intervalS);
        page[QStringLiteral("time_synced")] = frame.timeSynced.value_or(true);
        page[QStringLiteral("channels")] = q(hexText(frame.channels));
        page[QStringLiteral("w1_types")] = q(hexText(frame.w1Types));
        page[QStringLiteral("samples")] = q(hexText(frame.samples));
        list.append(page);
    }
    QJsonObject object = basicJson(basic);
    object[QStringLiteral("pages")] = list;
    const bool more = !frames->empty() && frames->back().hasMore.value_or(false);
    object[QStringLiteral("has_more")] = more;
    if (more) {
        if (const auto& nextOrd = frames->back().nextOrd) {
            object[QStringLiteral("next_ord")] = static_cast<qint64>(*nextOrd);
        }
    }
    return object;
}

Operation historyOperation(const QJsonObject& args) {
    proto::ReqHistoryPage request;
    if (args.contains(QStringLiteral("start_ord"))) {
        request.startOrd =
            static_cast<std::uint32_t>(args.value(QStringLiteral("start_ord")).toInteger());
    }
    const auto pages = static_cast<std::uint32_t>(std::clamp<qint64>(
        args.value(QStringLiteral("max_pages")).toInteger(10), 1, maxHistoryPagesPerCall));
    return [request, pages](hwio::sticker::StickerClient& client, const proto::BasicInfo& basic) {
        return historyResult(client, basic, request, pages);
    };
}

// An operation without arguments.
std::function<Operation(const QJsonObject&)> fixed(Operation operation) {
    return [operation = std::move(operation)](const QJsonObject&) { return operation; };
}

} // namespace

hwio::Status registerStickerTools(hwio::mcp::Registry& registry, ToolsContext& context) {
    hwio::Status added = addListReadersTool(registry, context);
    if (!added) {
        return added;
    }
    added = addStickerTool(
        registry, context, "sticker_basic_info", "STICKER basic info",
        "Reads the serial number, firmware and configuration version of the STICKER on the reader "
        "(plain NFC channel; no key needed).",
        deviceArgs(), false,
        fixed([](hwio::sticker::StickerClient&, const proto::BasicInfo& basic) {
            return hwio::Result<QJsonObject>(basicJson(basic));
        }));
    if (!added) {
        return added;
    }
    added = addStickerTool(
        registry, context, "sticker_info", "STICKER info",
        "Reads the device info and status of the STICKER (battery, uptime, status bits, alarms) "
        "with the configured key file.",
        deviceArgs(), true, fixed(infoResult));
    if (!added) {
        return added;
    }
    added =
        addStickerTool(registry, context, "sticker_config", "STICKER configuration",
                       "Reads the configuration of the STICKER (LoRaWAN key fields are redacted).",
                       deviceArgs(), true, fixed(configResult));
    if (!added) {
        return added;
    }
    added = addStickerTool(registry, context, "sticker_radio_state", "STICKER radio state",
                           "Reads the radio link state and counters of the STICKER.", deviceArgs(),
                           true, fixed(radioStateResult));
    if (!added) {
        return added;
    }
    return addStickerTool(
        registry, context, "sticker_history", "STICKER history",
        "Reads history pages of the STICKER (at most 50 pages per call); continue with start_ord = "
        "next_ord of the result.",
        deviceArgs()
            .property(QStringLiteral("start_ord"),
                      Schema::integer(QStringLiteral("Record cursor (default 0)")).minimum(0))
            .property(QStringLiteral("max_pages"),
                      Schema::integer(QStringLiteral("Pages to read (1-50, default 10)"))
                          .minimum(1)
                          .maximum(maxHistoryPagesPerCall)),
        true, historyOperation);
}

} // namespace hwio::mcp::tools::detail

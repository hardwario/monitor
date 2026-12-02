#include "hwio/sticker/sticker_client.h"

#include "hwio/core/error.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/wire_codec.h"

#include <QCoreApplication>
#include <QString>
#include <QtTranslation>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker {

namespace {

std::unexpected<Error> unexpectedReply(std::string_view command) {
    return std::unexpected(
        makeError(ErrorCode::InternalUnexpected, std::format("unexpected reply to {}", command)));
}

std::size_t encodedSize(const proto::SetParam& param) {
    // The largest seq (0xFFFF) takes 3 bytes.
    return proto::encode(proto::Command{.seq = 0xFFFF, .body = param}).size();
}

void wipe(proto::Bytes& bytes) {
    std::ranges::fill(bytes, std::byte{0});
    bytes.clear();
}

} // namespace

Error deviceError(const proto::DeviceError& error) {
    std::string text = proto::deviceErrorCodeName(error.code);
    if (!error.detail.empty()) {
        text += ": " + error.detail;
    }
    if (error.faultField != 0) {
        const std::uint32_t group = error.faultField / 100;
        const std::uint32_t tag = error.faultField % 100;
        const Setting* setting = group >= 1 && group <= proto::configGroupCount
                                     ? findSetting(static_cast<proto::ConfigGroup>(group - 1), tag)
                                     : nullptr;
        text += setting != nullptr ? std::format(" ({})", settingKey(*setting))
                                   : std::format(" (field {})", error.faultField);
    }
    Error result = makeError(ErrorCode::StickerDeviceError, text);
    result.message =
        QCoreApplication::translate("hwio::sticker", "The STICKER reported an error: %1")
            .arg(QString::fromStdString(text))
            .toStdString();
    switch (error.code) {
    case proto::DeviceErrorCode::NotReady:
        result.suggestion =
            QCoreApplication::translate("hwio::sticker",
                                        "The device cannot do this now. Read the device info, "
                                        "then try again.")
                .toStdString();
        break;
    case proto::DeviceErrorCode::OutOfRange:
    case proto::DeviceErrorCode::BadRequest:
        result.suggestion =
            QCoreApplication::translate("hwio::sticker",
                                        "Check the value of the named setting and try again.")
                .toStdString();
        break;
    case proto::DeviceErrorCode::NotWritable:
        result.suggestion =
            QCoreApplication::translate("hwio::sticker", "This setting cannot be changed over NFC.")
                .toStdString();
        break;
    case proto::DeviceErrorCode::NotSupported:
        result.suggestion =
            QCoreApplication::translate("hwio::sticker",
                                        "The firmware of this STICKER does not support it.")
                .toStdString();
        break;
    default:
        break;
    }
    return result;
}

std::vector<proto::SetParam> splitSetParam(const proto::ConfigValues& changes, bool save,
                                           bool alarmsReplace) {
    std::vector<proto::SetParam> frames;
    proto::SetParam current;
    if (alarmsReplace) {
        current.alarmsReplace = true;
    }
    for (const auto& [group, fields] : changes.groups) {
        for (const auto& [number, value] : fields) {
            proto::SetParam candidate = current;
            candidate.config.set(group, number, value);
            if (save) {
                candidate.save = true; // measure with the save flag the last frame may carry
            }
            if (encodedSize(candidate) > maxRequestPlaintext && !current.config.empty()) {
                frames.push_back(std::move(current));
                current = proto::SetParam{};
                current.config.set(group, number, value);
            } else {
                current.config.set(group, number, value);
            }
        }
    }
    if (!current.config.empty() || frames.empty()) {
        frames.push_back(std::move(current));
    }
    if (save) {
        frames.back().save = true;
    }
    return frames;
}

Result<const crypto::SecretKey*> StickerClient::keyFor(Channel channel) const {
    if (channel == Channel::Vendor) {
        if (!m_vendor) {
            Error error = makeError(ErrorCode::StickerUnknownDevice, "no vendor token");
            setText(
                error, ErrorText::Message, "hwio::sticker",
                QT_TRANSLATE_NOOP("hwio::sticker", "There is no vendor token for this STICKER."));
            return std::unexpected(std::move(error));
        }
        return &*m_vendor;
    }
    if (!m_owner) {
        return std::unexpected(makeError(ErrorCode::StickerUnknownDevice, "no secret key"));
    }
    return &*m_owner;
}

Result<proto::Response> StickerClient::run(Channel channel, const proto::CommandBody& body) {
    if (channel == Channel::Plain) {
        return m_session->plain(body);
    }
    auto key = keyFor(channel);
    if (!key) {
        return std::unexpected(std::move(key).error());
    }
    return m_session->encrypted(channel, **key, body);
}

Result<std::vector<proto::Response>>
StickerClient::paged(Channel channel,
                     const std::function<proto::CommandBody(std::uint32_t)>& make) {
    for (int restart = 0; restart < 2; ++restart) {
        std::vector<proto::Response> pages;
        auto first = run(channel, make(0));
        if (!first) {
            return std::unexpected(std::move(first).error());
        }
        if (const auto* error = std::get_if<proto::DeviceError>(&first->body)) {
            return std::unexpected(deviceError(*error));
        }
        const std::uint32_t count = proto::responsePageCount(*first);
        if (count > maxPages) {
            return std::unexpected(
                makeError(ErrorCode::InternalUnexpected,
                          std::format("{} pages (at most {})", count, maxPages)));
        }
        pages.push_back(std::move(*first));
        bool moved = false;
        for (std::uint32_t page = 1; page < count; ++page) {
            auto next = run(channel, make(page));
            if (!next) {
                return std::unexpected(std::move(next).error());
            }
            if (const auto* error = std::get_if<proto::DeviceError>(&next->body)) {
                return std::unexpected(deviceError(*error));
            }
            if (proto::responsePageCount(*next) != count) {
                moved = true; // the layout changed between the pages: read again from page 0
                break;
            }
            if (proto::responsePageIndex(*next) != page) {
                return std::unexpected(makeError(ErrorCode::InternalUnexpected,
                                                 std::format("asked for page {}, got page {}", page,
                                                             proto::responsePageIndex(*next))));
            }
            pages.push_back(std::move(*next));
        }
        if (!moved) {
            return pages;
        }
    }
    return std::unexpected(makeError(ErrorCode::InternalUnexpected, "page layout kept changing"));
}

Result<OwnerKeyChoice> StickerClient::selectOwnerKey() {
    if (!m_previousOwner) {
        return OwnerKeyChoice::Current;
    }
    auto probe = run(Channel::Owner, proto::GetInfo{.page = 0});
    if (probe) {
        return OwnerKeyChoice::Current;
    }
    if (probe.error().code != ErrorCode::StickerRejected) {
        return std::unexpected(std::move(probe).error());
    }
    std::swap(m_owner, m_previousOwner);
    auto second = run(Channel::Owner, proto::GetInfo{.page = 0});
    if (!second) {
        std::swap(m_owner, m_previousOwner);
        return std::unexpected(std::move(second).error());
    }
    return OwnerKeyChoice::Previous;
}

Result<proto::BasicInfo> StickerClient::basicInfo() {
    auto response = run(Channel::Plain, proto::GetBasicInfo{});
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* basic = std::get_if<proto::BasicInfo>(&response->body)) {
        return *basic;
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    return unexpectedReply("get_basic_info");
}

Result<proto::ClaimInfo> StickerClient::claimInfo() {
    auto response = run(Channel::Plain, proto::GetClaimInfo{});
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* claim = std::get_if<proto::ClaimInfo>(&response->body)) {
        return *claim;
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    return unexpectedReply("get_claim_info");
}

Result<proto::Info> StickerClient::info(Channel channel) {
    auto pages = paged(channel, [](std::uint32_t page) {
        return proto::CommandBody(
            proto::GetInfo{.page = page == 0 ? std::nullopt : std::optional(page)});
    });
    if (!pages) {
        return std::unexpected(std::move(pages).error());
    }
    proto::Info info;
    for (const proto::Response& page : *pages) {
        const auto* part = std::get_if<proto::Info>(&page.body);
        if (part == nullptr) {
            return unexpectedReply("get_info");
        }
        info.merge(*part);
    }
    return info;
}

Result<proto::RadioState> StickerClient::radioState() {
    auto pages = paged(Channel::Owner, [](std::uint32_t page) {
        return proto::CommandBody(
            proto::GetRadioState{.page = page == 0 ? std::nullopt : std::optional(page)});
    });
    if (!pages) {
        return std::unexpected(std::move(pages).error());
    }
    proto::RadioState state;
    for (const proto::Response& page : *pages) {
        const auto* part = std::get_if<proto::RadioState>(&page.body);
        if (part == nullptr) {
            return unexpectedReply("get_radio_state");
        }
        state.merge(*part);
    }
    return state;
}

Result<proto::ConfigValues> StickerClient::config(Channel channel) {
    auto pages = paged(channel, [](std::uint32_t page) {
        return proto::CommandBody(
            proto::GetConfig{.page = page == 0 ? std::nullopt : std::optional(page)});
    });
    if (!pages) {
        return std::unexpected(std::move(pages).error());
    }
    proto::ConfigValues values;
    for (const proto::Response& page : *pages) {
        const auto* dump = std::get_if<proto::ConfigDump>(&page.body);
        if (dump == nullptr) {
            return unexpectedReply("get_config");
        }
        values.merge(dump->config);
    }
    return values;
}

Result<proto::ConfigValues> StickerClient::param(const proto::GetParam& selection) {
    auto pages = paged(Channel::Owner, [&selection](std::uint32_t page) {
        proto::GetParam request = selection;
        request.page = page == 0 ? std::nullopt : std::optional(page);
        return proto::CommandBody(std::move(request));
    });
    if (!pages) {
        return std::unexpected(std::move(pages).error());
    }
    proto::ConfigValues values;
    for (const proto::Response& page : *pages) {
        const auto* dump = std::get_if<proto::ConfigDump>(&page.body);
        if (dump == nullptr) {
            return unexpectedReply("get_param");
        }
        values.merge(dump->config);
    }
    return values;
}

Result<proto::ConfigDump> StickerClient::settings() {
    auto response = run(Channel::Owner, proto::GetSettings{});
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* dump = std::get_if<proto::ConfigDump>(&response->body)) {
        return *dump;
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    return unexpectedReply("get_settings");
}

Result<proto::HistoryFrame> StickerClient::historyPage(const proto::ReqHistoryPage& request) {
    auto response = run(Channel::Owner, request);
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* frame = std::get_if<proto::HistoryFrame>(&response->body)) {
        return *frame;
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    return unexpectedReply("req_history_page");
}

Result<std::vector<proto::HistoryFrame>>
StickerClient::history(proto::ReqHistoryPage request, std::uint32_t maxHistoryPages,
                       const std::function<void(const proto::HistoryFrame&)>& onPage) {
    std::vector<proto::HistoryFrame> frames;
    for (std::uint32_t page = 0; page < maxHistoryPages; ++page) {
        auto frame = historyPage(request);
        if (!frame) {
            return std::unexpected(std::move(frame).error());
        }
        if (onPage) {
            onPage(*frame);
        }
        const bool more = frame->hasMore.value_or(false) && frame->nextOrd.has_value() &&
                          frame->nextOrd != request.startOrd;
        request.startOrd = frame->nextOrd;
        frames.push_back(std::move(*frame));
        if (!more) {
            break;
        }
    }
    return frames;
}

Result<std::vector<proto::Bytes>> StickerClient::w1Scan() {
    auto pages = paged(Channel::Owner, [](std::uint32_t page) {
        return proto::CommandBody(
            proto::W1ScanCommand{.page = page == 0 ? std::nullopt : std::optional(page)});
    });
    if (!pages) {
        return std::unexpected(std::move(pages).error());
    }
    std::vector<proto::Bytes> roms;
    for (const proto::Response& page : *pages) {
        const auto* scan = std::get_if<proto::W1ScanResult>(&page.body);
        if (scan == nullptr) {
            return unexpectedReply("w1_scan");
        }
        roms.insert(roms.end(), scan->roms.begin(), scan->roms.end());
    }
    return roms;
}

Result<proto::Telemetry> StickerClient::sample() {
    auto response = run(Channel::Owner, proto::Sample{});
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* telemetry = std::get_if<proto::Telemetry>(&response->body)) {
        return *telemetry;
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    return unexpectedReply("sample");
}

Result<proto::Info> StickerClient::clockSync(std::uint32_t unixTime) {
    auto response = run(Channel::Owner, proto::ClockSync{.unixTime = unixTime});
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* info = std::get_if<proto::Info>(&response->body)) {
        return *info;
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    if (std::holds_alternative<proto::Ack>(response->body)) {
        return proto::Info{};
    }
    return unexpectedReply("clock_sync");
}

namespace {

Status ackOf(Result<proto::Response> response, std::string_view command) {
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    if (!std::holds_alternative<proto::Ack>(response->body)) {
        return unexpectedReply(command);
    }
    return {};
}

} // namespace

Status StickerClient::resetCounters(const proto::ResetCounters& which) {
    return ackOf(run(Channel::Owner, which), "reset_counters");
}

Status StickerClient::lrwJoin() { return ackOf(run(Channel::Owner, proto::LrwJoin{}), "lrw_join"); }

Status StickerClient::claimDone() {
    return ackOf(run(Channel::Owner, proto::ClaimDone{}), "claim_done");
}

Status StickerClient::buzzer(std::uint32_t kind, std::optional<std::uint32_t> repeatS) {
    return ackOf(run(Channel::Owner, proto::BuzzerPlay{.kind = kind, .repeatS = repeatS}),
                 "buzzer_play");
}

Result<SetParamResult> StickerClient::setParam(const proto::ConfigValues& changes, bool save,
                                               bool alarmsReplace) {
    for (const auto& [group, fields] : changes.groups) {
        for (const auto& [number, value] : fields) {
            const Setting* setting = findSetting(group, number);
            if (setting == nullptr) {
                return std::unexpected(makeError(
                    ErrorCode::UsageInvalidArgument,
                    std::format("unknown field {} of {}", number, proto::configGroupName(group))));
            }
            if (!setting->nfcWritable) {
                Error error = makeError(ErrorCode::UsageInvalidArgument, settingKey(*setting));
                setText(error, ErrorText::Message, "hwio::sticker",
                        QT_TRANSLATE_NOOP("hwio::sticker",
                                          "The setting %1 cannot be changed over NFC."),
                        {QString::fromStdString(settingKey(*setting))});
                return std::unexpected(std::move(error));
            }
            if (auto valid = validateSettingValue(*setting, value); !valid) {
                return std::unexpected(std::move(valid).error());
            }
        }
    }
    const std::vector<proto::SetParam> frames = splitSetParam(changes, save, alarmsReplace);
    SetParamResult result;
    result.fields = changes.fieldCount();
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const bool last = i + 1 == frames.size();
        if (last && save) {
            auto restart = restarting(Channel::Owner, frames[i]);
            if (!restart) {
                return std::unexpected(std::move(restart).error());
            }
            result.restart = std::move(*restart);
        } else if (auto acked = ackOf(run(Channel::Owner, frames[i]), "set_param"); !acked) {
            return std::unexpected(std::move(acked).error());
        }
        ++result.frames;
    }
    return result;
}

RestartResult StickerClient::awaitRestart() {
    RestartResult result;
    if (!m_waitForRestart) {
        return result;
    }
    auto back = m_session->awaitRestart();
    if (back) {
        result.backOnline = true;
        result.basic = *back;
    } else {
        result.waitError = std::move(back).error();
    }
    return result;
}

Result<RestartResult> StickerClient::restarting(Channel channel, const proto::CommandBody& body) {
    const std::string name(proto::commandName(body));
    auto acked = ackOf(run(channel, body), name);
    if (!acked) {
        return std::unexpected(std::move(acked).error());
    }
    return awaitRestart();
}

Result<RestartResult> StickerClient::settingsSave() {
    return restarting(Channel::Owner, proto::SettingsSave{});
}
Result<RestartResult> StickerClient::reboot() {
    return restarting(Channel::Owner, proto::Reboot{});
}
Result<RestartResult> StickerClient::deviceReset() {
    return restarting(Channel::Owner, proto::DeviceReset{});
}
Result<RestartResult> StickerClient::factoryReset() {
    return restarting(Channel::Owner, proto::FactoryReset{});
}
Result<RestartResult> StickerClient::lrwReset() {
    return restarting(Channel::Owner, proto::LrwReset{});
}
Result<RestartResult> StickerClient::enterCalibration() {
    return restarting(Channel::Owner, proto::EnterCalibration{});
}

Result<RestartResult> StickerClient::setSecretKey(const crypto::SecretKey& next) {
    proto::SetSecretKey body;
    body.key.assign(next.bytes().begin(), next.bytes().end());
    auto result = restarting(Channel::Owner, body);
    wipe(body.key);
    if (result) {
        m_previousOwner = std::move(m_owner);
        m_owner = next.clone();
    }
    return result;
}

Result<RestartResult> StickerClient::vendorReset(const crypto::SecretKey& next) {
    proto::VendorReset body;
    body.key.assign(next.bytes().begin(), next.bytes().end());
    auto result = restarting(Channel::Vendor, body);
    wipe(body.key);
    if (result) {
        m_previousOwner = std::move(m_owner);
        m_owner = next.clone();
    }
    return result;
}

Result<ClaimActiveResult> StickerClient::claimActive(std::optional<proto::Bytes> newClaimToken) {
    auto response =
        run(Channel::Owner, proto::ClaimActive{.newClaimToken = std::move(newClaimToken)});
    if (!response) {
        return std::unexpected(std::move(response).error());
    }
    if (const auto* error = std::get_if<proto::DeviceError>(&response->body)) {
        return std::unexpected(deviceError(*error));
    }
    ClaimActiveResult result;
    if (const auto* claim = std::get_if<proto::ClaimInfo>(&response->body)) {
        result.claim = *claim;
    } else if (!std::holds_alternative<proto::Ack>(response->body)) {
        return unexpectedReply("claim_active");
    }
    result.restart = awaitRestart();
    return result;
}

} // namespace hwio::sticker

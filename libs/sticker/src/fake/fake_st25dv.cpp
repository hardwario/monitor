#include "fake/fake_st25dv.h"

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/aes_ccm.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/clock.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/st25dv_mailbox.h"
#include "hwio/sticker/wire_codec.h"

#include <QFile>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <qtypes.h>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace hwio::sticker::fake {

namespace {

using Bytes = std::vector<std::byte>;

Bytes hexBytes(std::string_view text) {
    Bytes out;
    int high = -1;
    for (const char c : text) {
        int digit = -1;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        }
        if (digit < 0) {
            continue;
        }
        if (high < 0) {
            high = digit;
        } else {
            out.push_back(static_cast<std::byte>((high << 4) | digit));
            high = -1;
        }
    }
    return out;
}

std::uint32_t readBe32(std::span<const std::byte> data) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8U) | std::to_integer<std::uint32_t>(data[i]);
    }
    return value;
}

proto::ConfigValues defaultConfig() {
    proto::ConfigValues c;
    using G = proto::ConfigGroup;
    c.set(G::Lorawan, 1, std::uint32_t{0});                                // lrw_region EU868
    c.set(G::Lorawan, 4, true);                                            // lrw_adr
    c.set(G::Lorawan, 6, hexBytes("0011223344556677"));                    // deveui
    c.set(G::Lorawan, 7, hexBytes("70b3d57ed0000000"));                    // joineui
    c.set(G::Lorawan, 8, hexBytes("2b7e151628aed2a6abf7158809cf4f3c"));    // nwkkey
    c.set(G::Lorawan, 9, hexBytes("2b7e151628aed2a6abf7158809cf4f3c"));    // appkey
    c.set(G::Lorawan, 15, std::uint32_t{1});                               // radio_mode LORAWAN
    c.set(G::Application, 2, std::uint32_t{60});                           // interval_sample
    c.set(G::Application, 3, std::uint32_t{900});                          // interval_report
    c.set(G::Application, 4, false);                                       // history_enable
    c.set(G::Application, 6, std::uint32_t{2400});                         // battery_level
    c.set(G::Application, 8, std::uint32_t{24});                           // interval_announce
    c.set(G::Sensors, 22, true);                                           // cap_sht
    c.set(G::Sensors, 9, true);                                            // cap_accelerometer
    c.set(G::Sensors, 27, std::uint32_t{0});                               // cap_gpio_mode NONE
    c.set(G::Alarms, 1, std::uint32_t{10});                                // alarm_limit
    c.set(G::Alarms, 3, hexBytes("010000000000000000000000000000000000")); // alarm_0
    c.set(G::Alarms, 20, std::uint32_t{0});                                // alarm_buzzer_mode
    return c;
}

Bytes ok(Bytes data = {}) {
    data.insert(data.begin(), std::byte{0x00});
    return data;
}

Bytes tagError(std::uint8_t code) { return Bytes{std::byte{0x01}, std::byte{code}}; }

} // namespace

struct FakeSt25dv::State {
    FakeStickerOptions options;
    crypto::SecretKey key;
    crypto::SecretKey vendorKey;
    std::uint32_t nonce = 0;
    bool mbEn = false;
    bool hostPut = false;
    bool rfPut = false;
    bool hostMiss = false;
    int userMemoryReads = 0;
    Bytes request;
    Bytes reply;
    int pollsSinceWrite = 0;
    std::chrono::steady_clock::time_point writtenAt; // real time, for the hung watchdog
    int commandCount = 0;
    int ehReads = 0;
    std::size_t maxChunkSeen = 0;
    std::optional<Bytes> lastFrame;
    std::optional<Bytes> lastReply;
    std::vector<std::string> executed;
    int dropReplies = 0;
    // dropRepliesOf(): the next `dropNamedCount` encrypted replies to `dropNamedCommand`.
    std::string dropNamedCommand;
    int dropNamedCount = 0;
    int busyReplies = 0;
    int rejected = 0;
    int restarts = 0;
    int rebootReadsLeft = 0;
    // What happens once the reply that is being read is consumed.
    bool restartAfterReply = false;
    bool closeAfterReply = false;
    std::optional<crypto::SecretKey> pendingKey;
    bool persistOnRestart = false;
    bool resetOnRestart = false;
    bool claimActiveOnRestart = false;
    proto::ConfigValues persisted;
    proto::ConfigValues staged; // persisted + set_param changes not yet saved
    bool claimActive = true;
    Bytes claimToken;

    [[nodiscard]] bool rebooting() const { return rebootReadsLeft > 0; }

    void restart() {
        ++restarts;
        mbEn = false;
        hostPut = false;
        rfPut = false;
        lastFrame.reset();
        lastReply.reset();
        rebootReadsLeft = options.rebootReads;
        if (persistOnRestart) {
            persisted = staged;
        }
        if (resetOnRestart) {
            proto::ConfigValues fresh = defaultConfig();
            if (const auto lorawan = persisted.groups.find(proto::ConfigGroup::Lorawan);
                lorawan != persisted.groups.end()) {
                fresh.groups[proto::ConfigGroup::Lorawan] = lorawan->second;
            }
            persisted = fresh;
        }
        staged = persisted;
        if (pendingKey) {
            key = std::move(*pendingKey);
            pendingKey.reset();
        }
        if (claimActiveOnRestart) {
            claimActive = true;
        }
        persistOnRestart = resetOnRestart = claimActiveOnRestart = false;
    }

    void consumed() {
        hostPut = false;
        if (restartAfterReply) {
            restartAfterReply = false;
            restart();
        } else if (closeAfterReply) {
            closeAfterReply = false;
            mbEn = false; // non-reboot action: the firmware re-arms the field-present hold
        }
    }

    [[nodiscard]] std::uint8_t ctrl() const {
        return static_cast<std::uint8_t>(
            (mbEn ? st25dv::mbEn : 0U) | (hostPut ? st25dv::hostPutMsg : 0U) |
            (rfPut ? st25dv::rfPutMsg : 0U) | (hostMiss ? st25dv::hostMissMsg : 0U));
    }

    [[nodiscard]] static proto::Response error(std::uint32_t seq, proto::DeviceErrorCode code,
                                               std::string detail, std::uint32_t fault = 0) {
        return proto::Response{
            .seq = seq,
            .body =
                proto::DeviceError{.code = code, .faultField = fault, .detail = std::move(detail)},
            .pageIndex = 0,
            .pageCount = 0};
    }

    [[nodiscard]] proto::Info info() const {
        proto::Info i;
        i.fwMajor = options.fwMajor;
        i.fwMinor = options.fwMinor;
        i.fwPatch = options.fwPatch;
        i.serialNumber = options.serial;
        i.uptimeS = 1234;
        i.battery = 3012;
        i.deviceStatus = claimActive ? (1U << 17U) : 0U;
        i.claimToken = claimToken;
        if (const proto::FieldValue* deveui = staged.find(proto::ConfigGroup::Lorawan, 6)) {
            i.devEui = std::get<Bytes>(*deveui);
        }
        return i;
    }

    [[nodiscard]] proto::BasicInfo basicInfo() const {
        return proto::BasicInfo{.serialNumber = options.serial,
                                .nonceCounter = nonce,
                                .configVersion = options.configVersion,
                                .fwMajor = options.fwMajor,
                                .fwMinor = options.fwMinor,
                                .fwPatch = options.fwPatch};
    }

    // get_claim_info: the claim token while the claim is active, NOT_READY "claimed" after.
    void respondClaimInfo(proto::Response& r) const {
        if (claimActive) {
            r.body = proto::ClaimInfo{.serialNumber = options.serial, .claimToken = claimToken};
        } else {
            r = error(r.seq, proto::DeviceErrorCode::NotReady, "claimed");
        }
    }

    // Plain channel 0x03: get_basic_info and get_claim_info only.
    void handlePlain(const Bytes& frame, std::span<const std::byte> payload) {
        auto command = proto::decodeCommand(payload);
        if (!command) {
            return;
        }
        proto::Response r{.seq = command->seq, .body = {}, .pageIndex = 0, .pageCount = 0};
        if (std::holds_alternative<proto::GetBasicInfo>(command->body)) {
            r.body = basicInfo();
        } else if (std::holds_alternative<proto::GetClaimInfo>(command->body)) {
            respondClaimInfo(r);
        } else {
            r = error(command->seq, proto::DeviceErrorCode::NotReady, "transport not allowed");
        }
        reply = Bytes{frame.front(), std::byte{protoVersion}};
        const Bytes body = proto::encode(r);
        reply.insert(reply.end(), body.begin(), body.end());
        hostPut = true;
    }

    // Owner / vendor channel: authenticates, executes and seals the reply; nullopt = no reply.
    std::optional<Bytes> executeSealed(Channel channel, const Bytes& frame,
                                       std::span<const std::byte> payload) {
        if (payload.size() < envelopeHeaderSize + envelopeTagSize + 1) {
            ++rejected;
            return std::nullopt;
        }
        const std::uint32_t serial = readBe32(payload);
        const std::uint32_t counter = readBe32(payload.subspan(4));
        if (serial != options.serial || counter <= nonce || counter > nonce + 1024) {
            ++rejected;
            return std::nullopt;
        }
        const crypto::SecretKey& k = channel == Channel::Owner ? key : vendorKey;
        auto plain = crypto::aesCcmOpen(k, envelopeNonce(serial, counter, 0),
                                        payload.first(envelopeHeaderSize),
                                        payload.subspan(envelopeHeaderSize));
        if (!plain) {
            ++rejected;
            return std::nullopt;
        }
        nonce = counter; // persisted before execution
        auto command = proto::decodeCommand(*plain);
        if (!command) {
            return std::nullopt;
        }
        executed.emplace_back(proto::commandName(command->body));
        proto::Response r = execute(channel, *command);
        Bytes inner{std::byte{protoVersion}};
        const Bytes body = proto::encode(r);
        inner.insert(inner.end(), body.begin(), body.end());
        auto sealed = crypto::aesCcmSeal(k, envelopeNonce(serial, counter, 1),
                                         payload.first(envelopeHeaderSize), inner);
        if (!sealed) {
            return std::nullopt;
        }
        Bytes out{frame.front()};
        const std::span<const std::byte> header = payload.first(envelopeHeaderSize);
        out.insert(out.end(), header.begin(), header.end());
        out.insert(out.end(), sealed->begin(), sealed->end());
        return out;
    }

    // Puts the sealed reply in the mailbox (or drops it, dropReplies).
    void deliver(Channel channel, const Bytes& frame, Bytes out) {
        if (channel == Channel::Owner) {
            lastFrame = frame;
            lastReply = out;
        }
        const bool dropNamed = channel != Channel::Plain && dropNamedCount > 0 &&
                               !executed.empty() && executed.back() == dropNamedCommand;
        if (dropNamed) {
            --dropNamedCount;
        }
        if (dropNamed || dropReplies > 0) {
            if (!dropNamed) {
                --dropReplies;
            }
            if (!options.retransmitCache) {
                lastFrame.reset();
            }
            if (restartAfterReply) {
                restartAfterReply = false;
                restart();
            }
            return;
        }
        reply = std::move(out);
        hostPut = true;
    }

    void handle(const Bytes& frame) {
        const auto channel = static_cast<Channel>(std::to_integer<std::uint8_t>(frame.front()));
        const std::span<const std::byte> payload = std::span(frame).subspan(1);
        if (channel == Channel::Plain) {
            handlePlain(frame, payload);
            return;
        }
        if (channel != Channel::Owner && channel != Channel::Vendor) {
            return; // unknown channel: no reply (red LED)
        }
        if (channel == Channel::Owner && options.retransmitCache && lastFrame && lastReply &&
            *lastFrame == frame) {
            reply = *lastReply;
            hostPut = true;
            return;
        }
        if (std::optional<Bytes> out = executeSealed(channel, frame, payload)) {
            deliver(channel, frame, std::move(*out));
        }
    }

    // ---- execute(): one handler per command; `r` starts as an Ack ----------------------------

    void restartWith(bool persist, bool reset) {
        restartAfterReply = true;
        persistOnRestart = persist;
        resetOnRestart = reset;
    }

    void respond(Channel /*channel*/, const proto::GetInfo& /*body*/, proto::Response& r) const {
        r.body = info();
    }

    void respond(Channel /*channel*/, const proto::ClockSync& body, proto::Response& r) const {
        proto::Info i = info();
        i.unixTime = body.unixTime;
        r.body = i;
    }

    void respond(Channel /*channel*/, const proto::GetConfig& body, proto::Response& r) const {
        std::vector<std::pair<proto::ConfigGroup, std::pair<std::uint32_t, proto::FieldValue>>> all;
        for (const auto& [group, fields] : staged.groups) {
            for (const auto& [number, value] : fields) {
                all.emplace_back(group, std::pair(number, value));
            }
        }
        const std::uint32_t perPage = std::max<std::uint32_t>(1, options.configPageFields);
        const auto count = static_cast<std::uint32_t>((all.size() + perPage - 1) / perPage);
        const std::uint32_t page = body.page.value_or(0);
        if (page >= std::max<std::uint32_t>(count, 1)) {
            r = error(r.seq, proto::DeviceErrorCode::OutOfRange, "page");
            return;
        }
        proto::ConfigDump dump;
        const std::size_t first = static_cast<std::size_t>(page) * perPage;
        const std::size_t last = first + perPage;
        for (std::size_t i = first; i < all.size() && i < last; ++i) {
            dump.config.set(all[i].first, all[i].second.first, all[i].second.second);
        }
        if (count > 1) {
            r.pageIndex = page;
            r.pageCount = count;
        }
        r.body = std::move(dump);
    }

    void respond(Channel /*channel*/, const proto::GetParam& body, proto::Response& r) const {
        proto::ConfigDump dump;
        for (const auto& [group, numbers] : body.fields) {
            for (const std::uint32_t number : numbers) {
                if (const proto::FieldValue* value = staged.find(group, number)) {
                    dump.config.set(group, number, *value);
                }
            }
        }
        r.body = std::move(dump);
    }

    void respond(Channel /*channel*/, const proto::GetSettings& /*body*/,
                 proto::Response& r) const {
        proto::ConfigDump dump;
        if (const auto app = staged.groups.find(proto::ConfigGroup::Application);
            app != staged.groups.end()) {
            dump.config.groups[proto::ConfigGroup::Application] = app->second;
        }
        dump.w1SlotType = {0, 0, 0, 0};
        r.body = std::move(dump);
    }

    static void respond(Channel /*channel*/, const proto::GetRadioState& /*body*/,
                        proto::Response& r) {
        proto::RadioState state;
        state.fields = {{1, 2}, {2, 7}, {3, 5}, {4, 14}, {5, -97}, {6, -7}, {7, 3600}, {19, 1234}};
        r.body = std::move(state);
    }

    void respond(Channel /*channel*/, const proto::ReqHistoryPage& body, proto::Response& r) const {
        const std::uint32_t start = body.startOrd.value_or(0);
        proto::HistoryFrame frame;
        frame.t0Unix = 1767225600 + (start * 900);
        frame.samples = Bytes{std::byte{0xD2}, std::byte{0x08}, std::byte{0x5A}};
        frame.present = 3;
        frame.intervalS = 900;
        frame.timeSynced = true;
        frame.nextOrd = start + 1;
        frame.hasMore = start + 1 < options.historyRecords;
        frame.channels = Bytes{std::byte{0x00}, std::byte{0x01}};
        r.body = std::move(frame);
    }

    void respond(Channel /*channel*/, const proto::W1ScanCommand& /*body*/,
                 proto::Response& r) const {
        r.body = proto::W1ScanResult{.roms = options.w1Roms};
    }

    static void respond(Channel /*channel*/, const proto::Sample& /*body*/, proto::Response& r) {
        proto::Telemetry t;
        t.scalars = {{1, 150}, {3, 2215}, {4, 90}};
        r.body = std::move(t);
    }

    // reset_counters, buzzer_play: Ack.
    static void respond(Channel /*channel*/, const proto::ResetCounters& /*body*/,
                        proto::Response& /*r*/) {}
    static void respond(Channel /*channel*/, const proto::BuzzerPlay& /*body*/,
                        proto::Response& /*r*/) {}

    void respond(Channel /*channel*/, const proto::LrwJoin& /*body*/, proto::Response& /*r*/) {
        closeAfterReply = true;
    }

    void respond(Channel /*channel*/, const proto::ClaimDone& /*body*/, proto::Response& /*r*/) {
        claimActive = false;
    }

    // set_param: every field must be writable on `channel` and valid; NOT_WRITABLE / OUT_OF_RANGE
    // with the field (group * 100 + number) otherwise.
    [[nodiscard]] static bool checkSetParam(Channel channel, const proto::ConfigValues& config,
                                            proto::Response& r) {
        for (const auto& [group, fields] : config.groups) {
            for (const auto& [number, value] : fields) {
                const Setting* setting = findSetting(group, number);
                const bool writable =
                    setting != nullptr &&
                    (channel == Channel::Owner ? setting->nfcWritable : setting->vendorWritable);
                if (!writable) {
                    r = error(r.seq, proto::DeviceErrorCode::NotWritable, "",
                              (proto::configGroupNumber(group) * 100) + number);
                    return false;
                }
                if (!validateSettingValue(*setting, value)) {
                    r = error(r.seq, proto::DeviceErrorCode::OutOfRange, "",
                              (proto::configGroupNumber(group) * 100) + number);
                    return false;
                }
            }
        }
        return true;
    }

    // Plan 0043 test seam (FakeStickerOptions::rejectUntypedW1Targets).
    [[nodiscard]] bool checkAlarmTargets(const proto::ConfigValues& config,
                                         proto::Response& r) const {
        const auto alarms = config.groups.find(proto::ConfigGroup::Alarms);
        if (!options.rejectUntypedW1Targets || alarms == config.groups.end()) {
            return true;
        }
        for (const auto& [number, value] : alarms->second) {
            const auto* bytes = std::get_if<proto::Bytes>(&value);
            const auto rule = bytes != nullptr ? formats::decodeAlarmRule(*bytes) : std::nullopt;
            if (!rule || rule->slot < 1 || rule->slot > formats::alarmSlotMax) {
                continue;
            }
            const proto::FieldValue* type =
                staged.find(proto::ConfigGroup::Sensors, 22 + rule->slot); // sensorN_type
            const auto* id = type != nullptr ? std::get_if<std::uint32_t>(type) : nullptr;
            if (id == nullptr || *id != rule->sensorType) {
                r = error(r.seq, proto::DeviceErrorCode::OutOfRange, "",
                          (proto::configGroupNumber(proto::ConfigGroup::Alarms) * 100) + number);
                return false;
            }
        }
        return true;
    }

    void respond(Channel channel, const proto::SetParam& body, proto::Response& r) {
        if (!checkSetParam(channel, body.config, r) || !checkAlarmTargets(body.config, r)) {
            return;
        }
        if (body.alarmsReplace.value_or(false)) {
            auto& alarms = staged.groups[proto::ConfigGroup::Alarms];
            for (std::uint32_t number = 3; number <= 18; ++number) {
                alarms.erase(number);
            }
        }
        staged.merge(body.config);
        if (body.save.value_or(false)) {
            restartWith(true, false);
        }
    }

    void respond(Channel /*channel*/, const proto::SettingsSave& /*body*/, proto::Response& /*r*/) {
        restartWith(true, false);
    }
    void respond(Channel /*channel*/, const proto::Reboot& /*body*/, proto::Response& /*r*/) {
        restartWith(false, false);
    }
    void respond(Channel /*channel*/, const proto::LrwReset& /*body*/, proto::Response& /*r*/) {
        restartWith(false, false);
    }
    void respond(Channel /*channel*/, const proto::EnterCalibration& /*body*/,
                 proto::Response& /*r*/) {
        restartWith(false, false);
    }
    void respond(Channel /*channel*/, const proto::DeviceReset& /*body*/, proto::Response& /*r*/) {
        restartWith(false, true);
    }
    void respond(Channel /*channel*/, const proto::FactoryReset& /*body*/, proto::Response& /*r*/) {
        restartWith(false, true);
    }

    // set_secret_key / vendor_reset: `next` takes effect after the restart (`reset`: defaults).
    void installKey(const proto::Bytes& next, bool reset, proto::Response& r) {
        if (next.size() != crypto::SecretKey::size) {
            r = error(r.seq, proto::DeviceErrorCode::BadRequest, "missing key");
            return;
        }
        std::array<std::byte, crypto::SecretKey::size> bytes{};
        std::ranges::copy(next, bytes.begin());
        crypto::SecretKey nextKey = crypto::SecretKey::fromBytes(bytes);
        if (nextKey.isZero()) {
            r = error(r.seq, proto::DeviceErrorCode::BadRequest, "zero key");
            return;
        }
        pendingKey = std::move(nextKey);
        restartWith(false, reset);
    }

    void respond(Channel /*channel*/, const proto::SetSecretKey& body, proto::Response& r) {
        installKey(body.key, false, r);
    }

    void respond(Channel channel, const proto::VendorReset& body, proto::Response& r) {
        if (channel != Channel::Vendor) {
            r = error(r.seq, proto::DeviceErrorCode::NotReady, "transport not allowed");
            return;
        }
        if (!options.vendorResetAllowed) {
            r = error(r.seq, proto::DeviceErrorCode::NotReady, "vendor_reset disabled");
            return;
        }
        installKey(body.key, true, r);
    }

    void respond(Channel /*channel*/, const proto::ClaimActive& body, proto::Response& r) {
        if (body.newClaimToken && !body.newClaimToken->empty()) {
            claimToken = *body.newClaimToken;
        }
        r.body = proto::ClaimInfo{.serialNumber = options.serial, .claimToken = claimToken};
        claimActiveOnRestart = true;
        restartAfterReply = true;
    }

    void respond(Channel /*channel*/, const proto::GetBasicInfo& /*body*/,
                 proto::Response& r) const {
        r.body = basicInfo();
    }

    void respond(Channel /*channel*/, const proto::GetClaimInfo& /*body*/,
                 proto::Response& r) const {
        respondClaimInfo(r);
    }

    proto::Response execute(Channel channel, const proto::Command& command) {
        const std::uint32_t seq = command.seq;
        proto::Response r{.seq = seq, .body = proto::Ack{}, .pageIndex = 0, .pageCount = 0};
        if (busyReplies > 0) {
            --busyReplies;
            return error(seq, proto::DeviceErrorCode::NotReady, "");
        }
        std::visit([&](const auto& body) { respond(channel, body, r); }, command.body);
        if (std::holds_alternative<proto::DeviceError>(r.body)) {
            restartAfterReply = false;
            closeAfterReply = false;
            pendingKey.reset();
        }
        return r;
    }

    // The firmware side: consumes the request a couple of polls after it lands.
    // A hung firmware leaves the request unread until the mailbox watchdog releases it. The
    // ST25DV watchdog runs in time; the fake counts host polls (a manual test clock advances
    // only with them) or, whichever comes first, real time: on a slow machine the host's
    // time-based waits make far fewer than hungWatchdogPolls polls (seen on the macOS CI runner).
    static constexpr int hungWatchdogPolls = 130;
    static constexpr std::chrono::milliseconds hungWatchdogTime{1300};

    void tick() {
        if (!rfPut) {
            return;
        }
        if (!options.readsRequests) {
            if (++pollsSinceWrite >= hungWatchdogPolls ||
                std::chrono::steady_clock::now() - writtenAt >= hungWatchdogTime) {
                rfPut = false;
                hostMiss = true;
            }
            return;
        }
        if (++pollsSinceWrite < options.consumeAfterPolls) {
            return;
        }
        rfPut = false;
        if (!options.speaksMailbox) {
            return;
        }
        handle(request);
    }

    // ---- command(): the ST25DV custom commands ------------------------------------------------

    Bytes cmdReadDyn(std::span<const std::byte> p) {
        if (p.empty()) {
            return tagError(0x02);
        }
        if (std::to_integer<std::uint8_t>(p[0]) == st25dv::ehCtrlDyn) {
            if (rebooting()) {
                --rebootReadsLeft;
                return ok(Bytes{std::byte{st25dv::fieldOn}});
            }
            ++ehReads;
            const bool vcc = ehReads > options.vccAfterReads;
            return ok(Bytes{static_cast<std::byte>(st25dv::fieldOn | (vcc ? st25dv::vccOn : 0U))});
        }
        if (!rebooting()) {
            tick();
        }
        return ok(Bytes{std::byte{ctrl()}});
    }

    Bytes cmdWriteDyn(std::span<const std::byte> p) {
        if (p.size() < 2) {
            return tagError(0x02);
        }
        if (options.mbEnSticks && !rebooting() && ehReads > options.vccAfterReads) {
            mbEn = (std::to_integer<std::uint8_t>(p[1]) & 1U) != 0;
            if (!mbEn) {
                hostPut = rfPut = hostMiss = false;
            }
        } else if (!options.mbEnSticks) {
            return tagError(0x10);
        }
        return ok();
    }

    Bytes cmdWriteMessage(std::span<const std::byte> p) {
        if (!mbEn || hostPut || rfPut || p.empty()) {
            return tagError(0x0F);
        }
        request.assign(p.begin() + 1, p.end());
        rfPut = true;
        pollsSinceWrite = 0;
        writtenAt = std::chrono::steady_clock::now();
        return ok();
    }

    Bytes cmdReadMessage(std::span<const std::byte> p) {
        if (p.size() < 2) {
            return tagError(0x02);
        }
        const auto offset = std::to_integer<std::size_t>(p[0]);
        const std::size_t n = std::to_integer<std::size_t>(p[1]) + 1;
        maxChunkSeen = std::max(maxChunkSeen, n);
        if (offset + n > reply.size()) {
            return tagError(0x0F);
        }
        Bytes data(reply.begin() + static_cast<std::ptrdiff_t>(offset),
                   reply.begin() + static_cast<std::ptrdiff_t>(offset + n));
        if (offset + n >= reply.size()) {
            consumed();
        }
        return ok(std::move(data));
    }

    // Static registers: GPO (0x00) and MB_MODE (0x0D); others read 0.
    [[nodiscard]] Bytes cmdReadConfig(std::span<const std::byte> p) const {
        if (p.empty()) {
            return tagError(0x02);
        }
        switch (std::to_integer<std::uint8_t>(p[0])) {
        case st25dv::gpo:
            return ok(Bytes{std::byte{options.gpo.value_or(
                options.mbEnSticks ? std::uint8_t{0xD8} : std::uint8_t{0xC8})}});
        case st25dv::mbMode:
            return ok(Bytes{std::byte{options.mbEnSticks ? std::uint8_t{1} : std::uint8_t{0}}});
        default:
            return ok(Bytes{std::byte{0}});
        }
    }

    // ISO 15693 Read Single Block (0x20, block) / Read Multiple Blocks (0x23, block, count - 1).
    Bytes readBlocks(std::span<const std::byte> frame) {
        ++userMemoryReads;
        if (frame.size() < 3) {
            return tagError(0x02);
        }
        const auto first = std::to_integer<std::size_t>(frame[2]);
        const std::size_t count = frame[1] == std::byte{0x23} && frame.size() > 3
                                      ? std::to_integer<std::size_t>(frame[3]) + 1
                                      : 1;
        Bytes data;
        for (std::size_t i = first * 4; i < (first + count) * 4; ++i) {
            data.push_back(i < options.ndef.size() ? options.ndef[i] : std::byte{0});
        }
        return ok(std::move(data));
    }

    std::optional<Bytes> command(std::uint8_t code, std::span<const std::byte> p) {
        ++commandCount;
        if (options.errorEvery > 0 && commandCount % options.errorEvery == 0) {
            return tagError(0x0F);
        }
        switch (code) {
        case st25dv::readDynConfig:
            return cmdReadDyn(p);
        case st25dv::writeDynConfig:
            return cmdWriteDyn(p);
        case st25dv::readConfig:
            return cmdReadConfig(p);
        case st25dv::writeMessage:
            return cmdWriteMessage(p);
        case st25dv::readMessageLength:
            if (reply.empty()) {
                return tagError(0x0F);
            }
            return ok(Bytes{static_cast<std::byte>(reply.size() - 1)});
        case st25dv::readMessage:
            return cmdReadMessage(p);
        default:
            return tagError(0x01);
        }
    }
};

FakeSt25dv::FakeSt25dv(FakeStickerOptions options) : m_state(std::make_unique<State>()) {
    State& s = *m_state;
    if (options.claimToken.empty()) {
        options.claimToken = hexBytes("a1b2c3d4e5f60718293a4b5c6d7e8f90");
    }
    if (options.uid.empty()) {
        options.uid = hexBytes("D5DE5F92672502E0");
    }
    s.key = *crypto::SecretKey::fromHex(options.secretKeyHex);
    s.vendorKey = *crypto::SecretKey::fromHex(options.vendorKeyHex);
    s.nonce = options.nonce;
    s.claimActive = options.claimActive;
    s.claimToken = options.claimToken;
    s.persisted = defaultConfig();
    s.staged = s.persisted;
    s.options = std::move(options);
}

FakeSt25dv::~FakeSt25dv() = default;

std::optional<std::vector<std::byte>> FakeSt25dv::transceive(std::span<const std::byte> frame) {
    const std::scoped_lock lock(m_mutex);
    if (frame.size() >= 2 && (frame[1] == std::byte{0x20} || frame[1] == std::byte{0x23})) {
        return m_state->readBlocks(frame);
    }
    if (frame.size() < 3 || frame[2] != std::byte{0x02}) {
        return tagError(0x01);
    }
    return m_state->command(std::to_integer<std::uint8_t>(frame[1]), frame.subspan(3));
}

void FakeSt25dv::field(bool on) {
    const std::scoped_lock lock(m_mutex);
    if (!on) {
        // Field off: the chip loses RF power, FTM ends, the firmware session ends.
        m_state->mbEn = false;
        m_state->hostPut = false;
        m_state->rfPut = false;
        m_state->ehReads = 0;
    }
}

int FakeSt25dv::userMemoryReads() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->userMemoryReads;
}

hw::pcsc::TagId FakeSt25dv::uid() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->options.uid;
}

void FakeSt25dv::dropReplies(int count) {
    const std::scoped_lock lock(m_mutex);
    m_state->dropReplies = count;
}

void FakeSt25dv::dropRepliesOf(const std::string& command, int count) {
    const std::scoped_lock lock(m_mutex);
    m_state->dropNamedCommand = command;
    m_state->dropNamedCount = count;
}

void FakeSt25dv::busyReplies(int count) {
    const std::scoped_lock lock(m_mutex);
    m_state->busyReplies = count;
}

void FakeSt25dv::setMbEn(bool enabled) {
    const std::scoped_lock lock(m_mutex);
    m_state->mbEn = enabled;
}

void FakeSt25dv::setRetransmitCache(bool on) {
    const std::scoped_lock lock(m_mutex);
    m_state->options.retransmitCache = on;
}

void FakeSt25dv::setErrorEvery(int n) {
    const std::scoped_lock lock(m_mutex);
    m_state->options.errorEvery = n;
}

void FakeSt25dv::setConfigValue(proto::ConfigGroup group, std::uint32_t field,
                                proto::FieldValue value) {
    const std::scoped_lock lock(m_mutex);
    m_state->persisted.set(group, field, value);
    m_state->staged.set(group, field, std::move(value));
}

std::uint32_t FakeSt25dv::nonce() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->nonce;
}

bool FakeSt25dv::mbEn() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->mbEn;
}

std::vector<std::string> FakeSt25dv::executed() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->executed;
}

int FakeSt25dv::rejectedFrames() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->rejected;
}

int FakeSt25dv::restarts() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->restarts;
}

std::size_t FakeSt25dv::maxChunkSeen() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->maxChunkSeen;
}

proto::ConfigValues FakeSt25dv::persistedConfig() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->persisted;
}

proto::ConfigValues FakeSt25dv::stagedConfig() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->staged;
}

std::string FakeSt25dv::secretKeyHex() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->key.toHexForStorage();
}

bool FakeSt25dv::claimActive() const {
    const std::scoped_lock lock(m_mutex);
    return m_state->claimActive;
}

// ---- FakeTagLink ------------------------------------------------------------------------------

Result<std::vector<std::byte>> FakeTagLink::transceive(std::span<const std::byte> frame,
                                                       std::chrono::milliseconds /*timeout*/) {
    if (m_absent) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: tag removed"));
    }
    if (m_lostFrames > 0) {
        --m_lostFrames;
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: frame lost"));
    }
    std::optional<std::vector<std::byte>> response = m_tag.transceive(frame);
    if (!response) {
        return std::unexpected(makeError(ErrorCode::NfcTagLost, "fake: no response"));
    }
    return std::move(*response);
}

Status FakeTagLink::cycleField(std::chrono::milliseconds off, std::chrono::milliseconds userWait) {
    if (m_recovery == hw::pcsc::FieldRecovery::AskUser) {
        if (!m_userReplaces) {
            (void)m_clock.sleepFor(userWait);
            return std::unexpected(
                makeError(ErrorCode::Timeout, "fake: the STICKER was not lifted and placed back"));
        }
        ++m_userLifts;
    } else {
        ++m_fieldCycles;
    }
    m_tag.field(false);
    (void)m_clock.sleepFor(off);
    m_tag.field(true);
    return {};
}

Result<hw::pcsc::TagId> FakeTagLink::tagId() { return m_tag.uid(); }

Result<hw::pcsc::ITagLink*> FakeTagLink::acquire(std::chrono::milliseconds wait) {
    if (m_absent) {
        (void)m_clock.sleepFor(wait);
        return std::unexpected(makeError(ErrorCode::NfcNoTag, "fake: no tag"));
    }
    ++m_acquisitions;
    return this;
}

void FakeTagLink::release(hw::pcsc::Disposition /*disposition*/) noexcept {}

// ---- scenario ---------------------------------------------------------------------------------

namespace {

std::unexpected<Error> scenarioError(const std::filesystem::path& path, const std::string& why) {
    return std::unexpected(makeError(ErrorCode::UsageInvalidArgument,
                                     std::format("NFC scenario {}: {}", path.string(), why)));
}

FakeStickerOptions optionsOf(const QJsonObject& tag) {
    FakeStickerOptions o;
    const auto u32 = [&tag](const char* key, std::uint32_t fallback) {
        const QJsonValue v = tag.value(QString::fromLatin1(key));
        return v.isDouble() ? static_cast<std::uint32_t>(v.toDouble()) : fallback;
    };
    const auto i32 = [&tag](const char* key, int fallback) {
        const QJsonValue v = tag.value(QString::fromLatin1(key));
        return v.isDouble() ? v.toInt() : fallback;
    };
    const auto text = [&tag](const char* key, const std::string& fallback) {
        const QJsonValue v = tag.value(QString::fromLatin1(key));
        return v.isString() ? v.toString().toStdString() : fallback;
    };
    o.serial = u32("serial", o.serial);
    o.nonce = u32("nonce", o.nonce);
    o.configVersion = u32("configVersion", o.configVersion);
    o.fwMajor = u32("fwMajor", o.fwMajor);
    o.fwMinor = u32("fwMinor", o.fwMinor);
    o.fwPatch = u32("fwPatch", o.fwPatch);
    o.secretKeyHex = text("secretKey", o.secretKeyHex);
    o.vendorKeyHex = text("vendorKey", o.vendorKeyHex);
    o.vccAfterReads = i32("vccAfterReads", o.vccAfterReads);
    if (tag.value(QStringLiteral("noPower")).toBool()) {
        o.vccAfterReads = 1 << 30;
    }
    o.mbEnSticks = !tag.value(QStringLiteral("legacy")).toBool();
    o.speaksMailbox = tag.value(QStringLiteral("speaksMailbox")).toBool(true);
    o.readsRequests = !tag.value(QStringLiteral("hung")).toBool(false);
    if (tag.value(QStringLiteral("gpo")).isDouble()) {
        o.gpo = static_cast<std::uint8_t>(tag.value(QStringLiteral("gpo")).toInt());
    }
    o.ndef = hexBytes(text("ndef", ""));
    o.errorEvery = i32("errorEvery", o.errorEvery);
    o.claimActive = tag.value(QStringLiteral("claimActive")).toBool(true);
    o.vendorResetAllowed = tag.value(QStringLiteral("vendorResetAllowed")).toBool(true);
    o.rebootReads = i32("rebootReads", o.rebootReads);
    o.historyRecords = u32("historyRecords", o.historyRecords);
    o.configPageFields = u32("configPageFields", o.configPageFields);
    for (const QJsonValue rom : tag.value(QStringLiteral("w1Roms")).toArray()) {
        o.w1Roms.push_back(hexBytes(rom.toString().toStdString()));
    }
    return o;
}

} // namespace

Result<std::shared_ptr<hw::pcsc::FakePcscApi>>
loadFakeNfcScenario(const std::filesystem::path& path) {
    QFile file(QString::fromStdU16String(path.u16string()));
    if (!file.open(QIODevice::ReadOnly)) {
        return scenarioError(path, "cannot open");
    }
    constexpr qint64 maxScenarioSize = qint64{1024} * 1024;
    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(file.read(maxScenarioSize), &parseError);
    if (document.isNull() || !document.isObject()) {
        return scenarioError(path, parseError.errorString().toStdString());
    }
    const QJsonObject root = document.object();
    auto api = std::make_shared<hw::pcsc::FakePcscApi>();
    if (const QString service = root.value(QStringLiteral("serviceError")).toString();
        !service.isEmpty()) {
        api->setServiceError(
            errorCodeFromId(service.toStdString()).value_or(ErrorCode::DependencyPcscNotFound));
    }
    for (const QJsonValue value : root.value(QStringLiteral("readers")).toArray()) {
        const QJsonObject reader = value.toObject();
        const std::string name = reader.value(QStringLiteral("name")).toString().toStdString();
        if (name.empty()) {
            return scenarioError(path, "a reader without a name");
        }
        api->addReader(name);
        api->setTransparentSupported(name,
                                     reader.value(QStringLiteral("transparent")).toBool(true));
        api->setInUse(name, reader.value(QStringLiteral("inUse")).toBool(false));
        if (reader.value(QStringLiteral("tag")).isObject()) {
            api->setTag(name, std::make_shared<FakeSt25dv>(
                                  optionsOf(reader.value(QStringLiteral("tag")).toObject())));
        }
        api->setRfKillsReader(name, reader.value(QStringLiteral("rfKillsReader")).toBool(false));
        api->setUserReplaces(name, std::chrono::milliseconds(
                                       reader.value(QStringLiteral("userReplacesMs")).toInt(0)));
        if (reader.contains(QStringLiteral("loseTagAfter"))) {
            api->loseTagAfter(
                name, reader.value(QStringLiteral("loseTagAfter")).toInt(),
                std::chrono::milliseconds(reader.value(QStringLiteral("tagAbsentMs")).toInt(0)));
        }
    }
    return api;
}

} // namespace hwio::sticker::fake

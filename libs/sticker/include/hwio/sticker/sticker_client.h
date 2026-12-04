#pragma once

// StickerClient - one typed method per STICKER NFC command (plan 0041; the 25 commands of
// app_config.yml v2.0.0) on top of a MailboxSession. It pages (get_config, get_param, get_info,
// get_radio_state, w1_scan: page 0, then 1..count-1, at most maxPages; a changed count restarts
// once from page 0), splits set_param into frames of at most maxRequestPlaintext with `save` on the
// last one, and turns a device Error into sticker.device_error. Restarting commands wait for the
// device to come back (MailboxSession::awaitRestart) unless told otherwise.
//
// Keys are held as SecretKey copies; the owner key may have a previous key (key change not yet
// confirmed, ADR-0344): selectOwnerKey() tries the current key first, then the previous one.
// Runs on the reader's worker thread; not thread-safe.

#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/wire_codec.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace hwio::sticker {

inline constexpr std::uint32_t maxPages = 32;
inline constexpr std::uint32_t maxHistoryRecords = 4000;

struct RestartResult {
    bool backOnline = false;               // the device answered again after the restart
    std::optional<proto::BasicInfo> basic; // its fresh basic info
    std::optional<Error> waitError;        // why it is not back (backOnline false)
};

struct ClaimActiveResult {
    proto::ClaimInfo claim; // the token that holds after the restart
    RestartResult restart;
};

struct SetParamResult {
    int frames = 0;                       // set_param messages sent
    std::size_t fields = 0;               // fields written
    std::optional<RestartResult> restart; // with save
};

enum class OwnerKeyChoice : std::uint8_t {
    Current,
    Previous, // the device still uses previous_secret_key (key change not confirmed)
};

class StickerClient {
public:
    explicit StickerClient(MailboxSession& session) noexcept : m_session(&session) {}

    [[nodiscard]] MailboxSession& session() noexcept { return *m_session; }

    void setOwnerKey(crypto::SecretKey key) { m_owner = std::move(key); }
    void setPreviousOwnerKey(crypto::SecretKey key) { m_previousOwner = std::move(key); }
    void setVendorKey(crypto::SecretKey key) { m_vendor = std::move(key); }
    [[nodiscard]] bool hasOwnerKey() const noexcept { return m_owner.has_value(); }
    [[nodiscard]] bool hasVendorKey() const noexcept { return m_vendor.has_value(); }
    // Restarting commands wait for the device to come back (default true).
    void setWaitForRestart(bool wait) noexcept { m_waitForRestart = wait; }
    [[nodiscard]] bool waitsForRestart() const noexcept { return m_waitForRestart; }

    // With a previous owner key: reads Info page 0 with the current key, on sticker.rejected with
    // the previous one (which then becomes the key used). Without one: Current, no exchange.
    [[nodiscard]] Result<OwnerKeyChoice> selectOwnerKey();

    // ---- plain channel ------------------------------------------------------------------------
    [[nodiscard]] Result<proto::BasicInfo> basicInfo();
    // Error: sticker.device_error (NOT_READY "claimed" / "no claim token").
    [[nodiscard]] Result<proto::ClaimInfo> claimInfo();

    // ---- read (owner channel; vendor channel where the firmware allows it) --------------------
    [[nodiscard]] Result<proto::Info> info(Channel channel = Channel::Owner);
    [[nodiscard]] Result<proto::RadioState> radioState();
    [[nodiscard]] Result<proto::ConfigValues> config(Channel channel = Channel::Owner);
    [[nodiscard]] Result<proto::ConfigValues> param(const proto::GetParam& selection);
    [[nodiscard]] Result<proto::ConfigDump> settings();
    [[nodiscard]] Result<proto::HistoryFrame> historyPage(const proto::ReqHistoryPage& request);
    // Pages from `request` until has_more is false or `maxHistoryPages` pages; `onPage` after each.
    [[nodiscard]] Result<std::vector<proto::HistoryFrame>>
    history(proto::ReqHistoryPage request, std::uint32_t maxHistoryPages,
            const std::function<void(const proto::HistoryFrame&)>& onPage = {});
    [[nodiscard]] Result<std::vector<proto::Bytes>> w1Scan();

    // ---- actions ------------------------------------------------------------------------------
    [[nodiscard]] Result<proto::Telemetry> sample();
    [[nodiscard]] Result<proto::Info> clockSync(std::uint32_t unixTime);
    [[nodiscard]] Status resetCounters(const proto::ResetCounters& which);
    [[nodiscard]] Status lrwJoin();
    [[nodiscard]] Status claimDone();
    [[nodiscard]] Status buzzer(std::uint32_t kind, std::optional<std::uint32_t> repeatS);

    // Writes `changes` (validated against the schema; every field must be writable over NFC) in as
    // few set_param frames as fit, `save` on the last; `alarmsReplace` on the first.
    [[nodiscard]] Result<SetParamResult> setParam(const proto::ConfigValues& changes, bool save,
                                                  bool alarmsReplace = false);

    // Restarting commands.
    [[nodiscard]] Result<RestartResult> settingsSave();
    [[nodiscard]] Result<RestartResult> reboot();
    [[nodiscard]] Result<RestartResult> deviceReset();
    [[nodiscard]] Result<RestartResult> factoryReset();
    [[nodiscard]] Result<RestartResult> lrwReset();
    [[nodiscard]] Result<RestartResult> enterCalibration();
    // Owner channel, authenticated with the current key; the device uses `next` after the restart.
    [[nodiscard]] Result<RestartResult> setSecretKey(const crypto::SecretKey& next);
    // Vendor channel (vendor token); installs `next` as the secret key.
    [[nodiscard]] Result<RestartResult> vendorReset(const crypto::SecretKey& next);
    [[nodiscard]] Result<ClaimActiveResult> claimActive(std::optional<proto::Bytes> newClaimToken);

private:
    [[nodiscard]] Result<proto::Response> run(Channel channel, const proto::CommandBody& body);
    [[nodiscard]] Result<std::vector<proto::Response>>
    paged(Channel channel, const std::function<proto::CommandBody(std::uint32_t page)>& make);
    [[nodiscard]] Result<RestartResult> restarting(Channel channel, const proto::CommandBody& body);
    [[nodiscard]] RestartResult awaitRestart();
    [[nodiscard]] Result<const crypto::SecretKey*> keyFor(Channel channel) const;

    MailboxSession* m_session; // non-owning; outlives the client
    std::optional<crypto::SecretKey> m_owner;
    std::optional<crypto::SecretKey> m_previousOwner;
    std::optional<crypto::SecretKey> m_vendor;
    bool m_waitForRestart = true;
};

// sticker.device_error for a device Error response: "NOT_READY: claimed", with the setting of
// fault_field when the schema knows it.
[[nodiscard]] Error deviceError(const proto::DeviceError& error);

// The set_param frames of `changes` (exposed for tests): each SetParam encodes, with the largest
// seq, to at most maxRequestPlaintext; `save` only on the last, `alarmsReplace` only on the first.
[[nodiscard]] std::vector<proto::SetParam> splitSetParam(const proto::ConfigValues& changes,
                                                         bool save, bool alarmsReplace);

} // namespace hwio::sticker

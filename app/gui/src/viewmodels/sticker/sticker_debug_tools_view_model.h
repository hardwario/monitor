#pragma once

// StickerDebugToolsViewModel - the debug tools of a STICKER tab's Tools page, Expert mode only
// (plan/features/0043-sticker-nfc-gui-tools.md goal 8 and step 9; ADR-0455, ADR-0351, ADR-0457
// points 1 and 4; the Manager's sticker_nfc_console_screen.dart and
// sticker_write_claim_code_screen.dart; `hwio nfc console` and `hwio sticker claim-active` are the
// behavioural reference).
//
// Raw NFC console: "Open console" takes the reader from the tab (its STICKER session is stopped
// without blocking) and runs a raw ISO 15693 reader worker (hw::pcsc::ReaderWorker) as the CLI.
// A line is a frame in hex (flags command [mfg] params, no CRC, 1..260 bytes) or "cycle", which
// uses the reader's field-recovery method (RF off/on where verified, else "Lift the STICKER and
// place it back.", ADR-0412). Lock commands (0x22, 0x28, 0x2A) are refused before anything is sent:
// "Lock commands are blocked: they make the tag read-only for ever." "Close console" ends the
// worker and reads the STICKER again. The history keeps maxLines lines.
//
// Claim: "Re-arm claim" and "Write claim code" (a 32-hex-digit token in an inline field) send
// claim_active on the tab's session (the STICKER restarts; the page confirms first). The claim
// token shown is the device's answer (not a secret key).
//
// Ownership: child of StickerToolsViewModel (Qt parent); owns the console worker. GUI thread only
// (the worker's results come back queued). Bounded: maxLines console lines, one console request
// in flight.

#include "hwio/core/bounded_queue.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/error_info.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QtQmlIntegration>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerTabViewModel;

class StickerDebugToolsViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by StickerToolsViewModel")

    Q_PROPERTY(bool consoleOpen READ consoleOpen NOTIFY changed)
    Q_PROPERTY(bool consoleOpening READ consoleOpening NOTIFY changed)
    Q_PROPERTY(bool canOpenConsole READ canOpenConsole NOTIFY changed)
    Q_PROPERTY(bool sending READ sending NOTIFY changed)
    Q_PROPERTY(QStringList lines READ lines NOTIFY linesChanged)
    Q_PROPERTY(QString fieldRecoveryText READ fieldRecoveryText NOTIFY changed)
    Q_PROPERTY(bool canClaim READ canClaim NOTIFY changed)
    Q_PROPERTY(bool claiming READ claiming NOTIFY changed)
    Q_PROPERTY(QString claimText READ claimText NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    static constexpr std::size_t maxLines = 1000;

    StickerDebugToolsViewModel(DeviceTabViewModel* tab, QString busyPage, QObject* parent);
    ~StickerDebugToolsViewModel() override;
    StickerDebugToolsViewModel(const StickerDebugToolsViewModel&) = delete;
    StickerDebugToolsViewModel& operator=(const StickerDebugToolsViewModel&) = delete;
    StickerDebugToolsViewModel(StickerDebugToolsViewModel&&) = delete;
    StickerDebugToolsViewModel& operator=(StickerDebugToolsViewModel&&) = delete;

    // The lock commands of ISO 15693 / ST25DV (0x22 lock block, 0x28 lock AFI, 0x2A lock DSFID):
    // the command code of a refused frame.
    [[nodiscard]] static std::optional<std::uint8_t>
    refusedCommand(std::span<const std::byte> frame);
    [[nodiscard]] static QString lockRefusalText();

    [[nodiscard]] bool consoleOpen() const noexcept { return static_cast<bool>(m_worker); }
    [[nodiscard]] bool consoleOpening() const noexcept { return m_opening; }
    [[nodiscard]] bool canOpenConsole() const;
    [[nodiscard]] bool sending() const noexcept { return m_sending; }
    [[nodiscard]] QStringList lines() const { return m_lines; }
    [[nodiscard]] QString fieldRecoveryText() const;
    [[nodiscard]] bool canClaim() const;
    [[nodiscard]] bool claiming() const noexcept { return m_claiming; }
    [[nodiscard]] QString claimText() const { return m_claimText; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }

    Q_INVOKABLE void openConsole();
    Q_INVOKABLE void closeConsole();
    // A console line: hex bytes or "cycle". False when it is not sent (the reason is a line).
    Q_INVOKABLE bool send(const QString& line);
    Q_INVOKABLE void clearLines();
    // "" when valid; the inline field's check (32 hexadecimal digits).
    Q_INVOKABLE [[nodiscard]] QString tokenError(const QString& token) const;
    // claim_active without a new token (re-arm) or with `token`.
    Q_INVOKABLE void rearmClaim();
    Q_INVOKABLE bool writeClaimCode(const QString& token);
    Q_INVOKABLE void dismissError();
    // Tab close: the console worker ends.
    void shutdown();

signals:
    void changed();
    void linesChanged();

private:
    // GUI thread: invoked (queued, by name) after the worker queued a reply line.
    Q_INVOKABLE void deliverReplies();
    void startWorker();
    void addLine(const QString& line);
    void claim(const std::optional<sticker::proto::Bytes>& token);
    // The frame of a console line (hex bytes); nullopt, with the reason as a line, when it is not
    // sent.
    [[nodiscard]] std::optional<std::vector<std::byte>> consoleFrame(const QString& trimmed);
    // Worker thread: one console exchange (`frame`, or a field cycle); the reply line.
    [[nodiscard]] static QString exchange(hw::pcsc::ReaderWorker::Session& session, bool cycle,
                                          std::span<const std::byte> frame,
                                          hw::pcsc::FieldRecovery recovery);
    void setTabBusy(bool busy, const QString& text);

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    QString m_busyPage;
    // Console replies from the worker (one per sent frame; at most one in flight). They cross
    // threads through this queue (std::mutex), not inside a queued functor, so ThreadSanitizer sees
    // the hand-over (plan 0043, verification 2026-12-02). Declared before m_worker, which pushes.
    static constexpr std::size_t replyQueueCapacity = 4;
    BoundedQueue<QString> m_replies{replyQueueCapacity, OverflowPolicy::DropOldest};
    std::unique_ptr<hw::pcsc::ReaderWorker> m_worker;
    QString m_reader;
    hw::pcsc::FieldRecovery m_recovery = hw::pcsc::FieldRecovery::AskUser;
    bool m_opening = false;
    bool m_sending = false;
    bool m_claiming = false;
    bool m_tabBusy = false;
    QStringList m_lines; // ≤ maxLines
    QString m_claimText;
    ErrorInfo m_error;
};

} // namespace hwio::gui

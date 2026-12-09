#include "viewmodels/sticker/sticker_debug_tools_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "workers/nfc_service.h"

#include <QLatin1String>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtTypes>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

using namespace std::chrono_literals;

constexpr auto tagWait = 5s;
constexpr auto frameTimeout = 500ms;
constexpr auto fieldOff = 300ms;

QString hexText(std::span<const std::byte> bytes) {
    QStringList parts;
    for (const std::byte b : bytes) {
        parts.append(
            QStringLiteral("%1").arg(std::to_integer<int>(b), 2, 16, QLatin1Char('0')).toUpper());
    }
    return parts.join(QLatin1Char(' '));
}

// Hex bytes, separated by spaces or not; nullopt when it is not hex.
std::optional<std::vector<std::byte>> parseHex(const QString& line) {
    QString digits;
    for (const QChar c : line) {
        if (c.isSpace() || c == QLatin1Char(':') || c == QLatin1Char('-')) {
            continue;
        }
        digits.append(c);
    }
    if (digits.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        digits = digits.mid(2);
    }
    if (digits.isEmpty() || digits.size() % 2 != 0) {
        return std::nullopt;
    }
    std::vector<std::byte> bytes;
    for (qsizetype i = 0; i < digits.size(); i += 2) {
        bool ok = false;
        const uint value = digits.mid(i, 2).toUInt(&ok, 16);
        if (!ok) {
            return std::nullopt;
        }
        bytes.push_back(static_cast<std::byte>(value));
    }
    return bytes;
}

} // namespace

StickerDebugToolsViewModel::StickerDebugToolsViewModel(DeviceTabViewModel* tab, QString busyPage,
                                                       QObject* parent)
    : QObject(parent), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr),
      m_busyPage(std::move(busyPage)) {
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
            // The tab's session has ended: the console takes the reader now.
            if (m_opening && !m_sticker->stopping() && !m_sticker->hasSession()) {
                startWorker();
            }
            emit changed();
        });
    }
    if (!m_tab.isNull()) {
        connect(m_tab, &DeviceTabViewModel::busyChanged, this,
                &StickerDebugToolsViewModel::changed);
    }
}

StickerDebugToolsViewModel::~StickerDebugToolsViewModel() { shutdown(); }

void StickerDebugToolsViewModel::shutdown() {
    if (m_worker) {
        m_worker->stop(); // joins; no job runs after this
        m_worker.reset();
    }
}

std::optional<std::uint8_t>
StickerDebugToolsViewModel::refusedCommand(std::span<const std::byte> frame) {
    if (frame.size() < 2) {
        return std::nullopt;
    }
    // As `hwio nfc console` (refusedConsoleCommand): the command byte after the flags.
    const auto command = std::to_integer<std::uint8_t>(frame[1]);
    constexpr std::array<std::uint8_t, 3> locks{0x22, 0x28, 0x2A};
    for (const std::uint8_t lock : locks) {
        if (command == lock) {
            return command;
        }
    }
    return std::nullopt;
}

QString StickerDebugToolsViewModel::lockRefusalText() {
    return tr("Lock commands are blocked: they make the tag read-only for ever.");
}

bool StickerDebugToolsViewModel::canOpenConsole() const {
    return !m_worker && !m_opening && !m_sticker.isNull() && !m_sticker->reader().isEmpty() &&
           !m_sticker->operationRunning() && !m_tab.isNull() && !m_tab->isBusy();
}

QString StickerDebugToolsViewModel::fieldRecoveryText() const {
    if (!m_worker) {
        return {};
    }
    return m_recovery == hw::pcsc::FieldRecovery::RfDataObjects
               ? tr("\"cycle\" switches the RF field off and on.")
               : tr("\"cycle\" asks you to lift the STICKER and place it back (this reader has no "
                    "RF off/on).");
}

bool StickerDebugToolsViewModel::canClaim() const {
    return !m_worker && !m_opening && !m_claiming && !m_sticker.isNull() && m_sticker->canRun() &&
           !m_tab.isNull() && !m_tab->isBusy();
}

void StickerDebugToolsViewModel::setTabBusy(bool busy, const QString& text) {
    if (busy && !m_tab.isNull() && !m_tabBusy) {
        m_tabBusy = true;
        m_tab->setBusy(m_busyPage, text, tr("The raw NFC console is open. Close it and the tab?"),
                       [this] { closeConsole(); });
    } else if (!busy && m_tabBusy && !m_tab.isNull()) {
        m_tabBusy = false;
        m_tab->clearBusy(m_busyPage);
    }
}

void StickerDebugToolsViewModel::openConsole() {
    if (!canOpenConsole()) {
        return;
    }
    m_reader = m_sticker->reader();
    m_opening = true;
    m_error = ErrorInfo();
    setTabBusy(true, tr("Raw NFC console open"));
    // Plan 0043 (merge 2026-12-02): no STICKER tab reads on this reader automatically while the
    // console has it (ADR-0459); held before the tab's session is stopped.
    m_tab->holdNfcReader(this, m_reader);
    if (m_sticker->hasSession()) {
        m_sticker->cancelOperations(); // non-blocking; changed() follows when it has ended
    }
    if (!m_sticker->stopping() && !m_sticker->hasSession()) {
        startWorker();
    }
    emit changed();
}

void StickerDebugToolsViewModel::startWorker() {
    m_opening = false;
    NfcService* nfc = !m_sticker.isNull() ? m_sticker->hooks().nfc : nullptr;
    std::shared_ptr<hw::pcsc::IPcscApi> api = nfc != nullptr ? nfc->api() : nullptr;
    if (!api) {
        m_error = ErrorInfo(makeError(ErrorCode::DependencyPcscNotFound, "no PC/SC backend"));
        setTabBusy(false, {});
        if (!m_tab.isNull()) {
            m_tab->holdNfcReader(this, {});
        }
        emit changed();
        return;
    }
    m_recovery = hw::pcsc::quirksFor(m_reader.toStdString()).fieldRecovery;
    m_worker = std::make_unique<hw::pcsc::ReaderWorker>(std::move(api), m_reader.toStdString());
    qCInfo(lcGui) << "NFC console: open on" << m_reader;
    addLine(tr("Console open on %1.").arg(m_reader));
    emit changed();
}

void StickerDebugToolsViewModel::closeConsole() {
    if (m_opening) {
        m_opening = false;
    }
    const bool wasOpen = static_cast<bool>(m_worker);
    shutdown();
    m_sending = false;
    setTabBusy(false, {});
    if (!m_tab.isNull()) {
        m_tab->holdNfcReader(this, {}); // before the tab reads its STICKER again
    }
    if (wasOpen) {
        qCInfo(lcGui) << "NFC console: closed";
        addLine(tr("Console closed."));
        if (!m_sticker.isNull()) {
            m_sticker->readAgain(); // the STICKER session again
        }
    }
    emit changed();
}

void StickerDebugToolsViewModel::addLine(const QString& line) {
    m_lines.append(line);
    while (std::cmp_greater(m_lines.size(), maxLines)) {
        m_lines.removeFirst();
    }
    emit linesChanged();
}

void StickerDebugToolsViewModel::clearLines() {
    m_lines.clear();
    emit linesChanged();
}

void StickerDebugToolsViewModel::deliverReplies() {
    bool any = false;
    for (std::size_t i = 0; i < replyQueueCapacity; ++i) {
        std::optional<QString> text = m_replies.pop({}, std::chrono::milliseconds(0));
        if (!text) {
            break;
        }
        addLine(*text);
        any = true;
    }
    if (any) {
        m_sending = false;
        emit changed();
    }
}

std::optional<std::vector<std::byte>>
StickerDebugToolsViewModel::consoleFrame(const QString& trimmed) {
    auto parsed = parseHex(trimmed);
    if (!parsed || parsed->empty() || parsed->size() > hw::pcsc::maxFrameSize) {
        addLine(tr("Not a frame: hexadecimal bytes expected (1 to 260)."));
        return std::nullopt;
    }
    if (const std::optional<std::uint8_t> refused = refusedCommand(*parsed)) {
        // Never sent (plan 0043 "Notable texts").
        addLine(QStringLiteral("> %1").arg(hexText(*parsed)));
        addLine(
            tr("Refused (0x%1): %2").arg(*refused, 2, 16, QLatin1Char('0')).arg(lockRefusalText()));
        return std::nullopt;
    }
    return parsed;
}

QString StickerDebugToolsViewModel::exchange(hw::pcsc::ReaderWorker::Session& session, bool cycle,
                                             std::span<const std::byte> frame,
                                             hw::pcsc::FieldRecovery recovery) {
    auto link = session.acquire(tagWait);
    if (!link) {
        return QStringLiteral("! ") + toQString(link.error().message);
    }
    if (cycle) {
        const Status cycled = (*link)->cycleField(fieldOff, tagWait);
        if (!cycled) {
            return QStringLiteral("! ") + toQString(cycled.error().message);
        }
        if (recovery == hw::pcsc::FieldRecovery::RfDataObjects) {
            return tr("< field cycled (RF off/on)");
        }
        return tr("< STICKER placed back");
    }
    auto response = (*link)->transceive(frame, frameTimeout);
    if (!response && response.error().code == ErrorCode::NfcTagLost) {
        session.release(hw::pcsc::Disposition::Leave);
    }
    return response ? QStringLiteral("< ") + hexText(*response)
                    : QStringLiteral("! ") + toQString(response.error().message);
}

bool StickerDebugToolsViewModel::send(const QString& line) {
    if (!m_worker || m_sending) {
        return false;
    }
    const QString trimmed = line.trimmed();
    const bool cycle = trimmed.compare(QLatin1String("cycle"), Qt::CaseInsensitive) == 0;
    std::vector<std::byte> frame;
    if (!cycle) {
        auto parsed = consoleFrame(trimmed);
        if (!parsed) {
            return false;
        }
        frame = std::move(*parsed);
    }
    addLine(cycle ? QStringLiteral("> cycle") : QStringLiteral("> %1").arg(hexText(frame)));
    if (cycle && m_recovery == hw::pcsc::FieldRecovery::AskUser) {
        addLine(StickerTabViewModel::liftAndReplaceText()); // ADR-0412
    }
    m_sending = true;
    emit changed();
    const hw::pcsc::FieldRecovery recovery = m_recovery;
    const Status posted =
        m_worker->post([this, cycle, frame, recovery](hw::pcsc::ReaderWorker::Session& session) {
            QString text = exchange(session, cycle, frame, recovery);
            // Back on the GUI thread (the worker is stopped before this object goes away).
            // DropOldest fails only on a closed queue (never closed: it ends with this object).
            if (m_replies.push(std::move(text))) {
                QMetaObject::invokeMethod(this, "deliverReplies", Qt::QueuedConnection);
            }
        });
    if (!posted) {
        m_sending = false;
        addLine(QStringLiteral("! ") + toQString(posted.error().message));
        emit changed();
        return false;
    }
    return true;
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): Q_INVOKABLE, called from QML
QString StickerDebugToolsViewModel::tokenError(const QString& token) const {
    if (token.trimmed().isEmpty()) {
        return tr("Enter the claim code: 32 hexadecimal digits.");
    }
    // The same format as a key (32 hex digits); the backend message could quote the input.
    return crypto::SecretKey::fromHex(token.trimmed().toStdString())
               ? QString()
               : tr("The claim code is 32 hexadecimal digits.");
}

void StickerDebugToolsViewModel::rearmClaim() { claim(std::nullopt); }

bool StickerDebugToolsViewModel::writeClaimCode(const QString& token) {
    if (!tokenError(token).isEmpty()) {
        return false;
    }
    auto key = crypto::SecretKey::fromHex(token.trimmed().toStdString());
    claim(sticker::proto::Bytes(key->bytes().begin(), key->bytes().end()));
    return true;
}

void StickerDebugToolsViewModel::claim(const std::optional<sticker::proto::Bytes>& token) {
    if (!canClaim()) {
        return;
    }
    const QPointer<StickerDebugToolsViewModel> self(this);
    const bool submitted = m_sticker->submit<sticker::ClaimActiveResult>(
        QStringLiteral("claim-active"),
        [token](sticker::StickerClient& client) { return client.claimActive(token); },
        [this, self](Result<sticker::ClaimActiveResult> result) {
            if (!self) {
                return;
            }
            m_claiming = false;
            if (!m_tab.isNull()) {
                m_tab->clearBusy(m_busyPage);
            }
            if (!result) {
                m_error = ErrorInfo(result.error());
                m_claimText.clear();
                emit changed();
                return;
            }
            m_error = ErrorInfo();
            m_claimText = tr("The claim window is open; claim token %1.")
                              .arg(hexText(result->claim.claimToken).remove(QLatin1Char(' ')));
            if (result->restart.backOnline && !m_sticker.isNull()) {
                m_sticker->restarted(); // signal
            }
            emit changed();
        });
    if (submitted) {
        m_claiming = true;
        m_claimText.clear();
        if (!m_tab.isNull()) {
            m_tab->setBusy(m_busyPage, tr("Opening the claim window"),
                           tr("The claim window of the STICKER is being opened. Cancel it and "
                              "close the tab?"),
                           [this] {
                               if (!m_sticker.isNull()) {
                                   m_sticker->cancelOperations();
                               }
                           });
        }
        emit changed();
    }
}

void StickerDebugToolsViewModel::dismissError() {
    m_error = ErrorInfo();
    emit changed();
}

} // namespace hwio::gui

#include "viewmodels/sticker_tab_view_model.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/device/session_registry.h"
#include "hwio/device/sticker_session.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/mailbox_session.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_database_service.h"
#include "viewmodels/sticker_texts.h"
#include "workers/nfc_service.h"

#include <QLoggingCategory>
#include <QMetaObject>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantMap>
#include <QtCore/qnamespace.h>

#include <cstdint>
#include <expected>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hwio::gui {

StickerTabViewModel::StickerTabViewModel(Hooks hooks, QObject* parent)
    : QObject(parent), m_hooks(std::move(hooks)) {
    if (m_hooks.nfc != nullptr) {
        connect(m_hooks.nfc, &NfcService::changed, this, &StickerTabViewModel::onReaders);
    }
    if (m_hooks.keys != nullptr) {
        connect(m_hooks.keys, &StickerDatabaseService::keysChanged, this, [this] {
            // Keys were added (an import): an unknown STICKER may be known now; looked up again
            // once no operation runs (lookUpKeysAgain()).
            if (m_basic) {
                m_keysChanged = m_unknown;
                lookUpKeysAgain();
            }
        });
    }
}

StickerTabViewModel::~StickerTabViewModel() { shutdown(); }

QString StickerTabViewModel::liftAndReplaceText() {
    return tr("Lift the STICKER and place it back.");
}

QString StickerTabViewModel::legacyActionText(const ErrorInfo& error) {
    // Plan 0058 (C4, D17): firmware 1.4 is updated over J-Link.
    return error.valid() && error.code() == QStringLiteral("sticker.legacy_firmware")
               ? tr("Update over J-Link…")
               : QString();
}

QString StickerTabViewModel::rebootWaitText() {
    return tr("Waiting for the STICKER to restart (up to 2 min)…");
}

Error StickerTabViewModel::cancelledError() {
    return makeError(ErrorCode::Cancelled, "the STICKER session was closed");
}

std::optional<std::uint32_t> StickerTabViewModel::serial() const {
    return m_basic ? std::optional(m_basic->serialNumber) : std::nullopt;
}

QString StickerTabViewModel::serialText() const {
    return m_basic ? QString::number(m_basic->serialNumber) : QString();
}

QString StickerTabViewModel::firmware() const {
    return m_basic ? sticker_texts::firmwareText(*m_basic) : QString();
}

int StickerTabViewModel::configVersion() const {
    return m_basic ? static_cast<int>(m_basic->configVersion) : 0;
}

bool StickerTabViewModel::canRun() const {
    return m_session && m_state == Ready && m_keyed && !m_unknown && m_pending.empty();
}

bool StickerTabViewModel::canReadAgain() const {
    if (m_retiring) {
        return false;
    }
    if (!m_session) {
        return !m_reader.isEmpty() && m_state != Reading;
    }
    return m_pending.empty() && !m_rechecking &&
           (m_state == Absent || (m_state == Ready && m_basic));
}

bool StickerTabViewModel::watching() const {
    return m_hooks.watch && !m_session && m_basic && !m_reader.isEmpty() &&
           (m_state == Absent || m_state == Stopped) &&
           !(m_hooks.readerHeld && m_hooks.readerHeld(m_reader));
}

void StickerTabViewModel::refreshWatch() { updateWatch(); }

QString StickerTabViewModel::statusText() const {
    switch (m_state) {
    case Idle:
        return {};
    case Reading:
        return tr("Reading STICKER…");
    case Ready:
        if (awaitingReplace()) {
            return liftAndReplaceText();
        }
        if (rebootWait()) {
            return rebootWaitText();
        }
        if (m_error.valid()) {
            return m_error.message();
        }
        if (m_unknown) {
            return tr("No key of this STICKER is saved");
        }
        return m_keyed ? tr("On the reader") : tr("Reading STICKER…");
    case Absent:
        return tr("Not on the reader — place it back to continue");
    case Stopped:
        return m_error.valid() ? m_error.message() : tr("Stopped — read the STICKER again");
    }
    return {};
}

QString StickerTabViewModel::stateKind() const {
    switch (m_state) {
    case Idle:
        return QStringLiteral("idle");
    case Reading:
        return QStringLiteral("connecting");
    case Ready:
        if (awaitingReplace() || rebootWait()) {
            return QStringLiteral("busy");
        }
        return m_error.valid() ? QStringLiteral("error") : QStringLiteral("connected");
    case Absent:
        return QStringLiteral("idle");
    case Stopped:
        return m_error.valid() ? QStringLiteral("error") : QStringLiteral("idle");
    }
    return QStringLiteral("idle");
}

void StickerTabViewModel::setState(State state) {
    if (state != m_state) {
        m_state = state;
    }
    updateWatch();
    changed(); // signal
}

void StickerTabViewModel::releaseNfc() {
    if (m_hooks.nfc == nullptr) {
        m_nfcHeld = false;
        m_watchHeld = false;
        return;
    }
    if (std::exchange(m_nfcHeld, false)) {
        m_hooks.nfc->release();
    }
    if (std::exchange(m_watchHeld, false)) {
        m_hooks.nfc->release();
    }
}

void StickerTabViewModel::updateWatch() {
    if (m_hooks.nfc == nullptr) {
        return;
    }
    if (!watching()) {
        m_armed = false;
        if (std::exchange(m_watchHeld, false)) {
            m_hooks.nfc->release();
        }
        return;
    }
    if (!m_watchHeld) {
        m_watchHeld = true;
        m_armed = false;
        m_hooks.nfc->acquire(); // the reader snapshots while the tab watches
    }
    // Armed only after the reader was seen without a tag: the STICKER still lying there after a
    // Cancel (or the other STICKER after a hand-off) is not read again.
    const hw::pcsc::ReaderInfo* info = m_hooks.nfc->reader(toStdString(m_reader));
    if (info != nullptr && !info->tagPresent) {
        m_armed = true;
    }
}

void StickerTabViewModel::tryAutomaticRead() {
    if (!watching() || m_retiring || !m_armed || m_hooks.nfc == nullptr) {
        return;
    }
    const hw::pcsc::ReaderInfo* info = m_hooks.nfc->reader(toStdString(m_reader));
    if (info == nullptr || !info->tagPresent) {
        return;
    }
    if (m_hooks.readerBusy && m_hooks.readerBusy(m_reader)) {
        return; // another tab reads it (its operation is never interrupted)
    }
    m_armed = false;
    qCInfo(lcGui) << "STICKER: a tag on" << m_reader << "- reading it again";
    (void)openOn(m_reader, true);
}

void StickerTabViewModel::setError(std::optional<Error> error) {
    m_error = error ? ErrorInfo(*error) : ErrorInfo();
    changed(); // signal
}

bool StickerTabViewModel::openOn(const QString& reader, bool automatic) {
    if (m_session) {
        dropSession(true);
    }
    // A cancelled session still holds the reader: join its (stopped) worker now.
    m_retiring.reset();
    m_reader = reader;
    std::shared_ptr<hw::pcsc::IPcscApi> api = m_hooks.nfc != nullptr ? m_hooks.nfc->api() : nullptr;
    Result<std::unique_ptr<device::StickerSession>> created =
        std::unexpected(makeError(ErrorCode::DependencyPcscNotFound, "no PC/SC backend"));
    if (api && m_hooks.registry != nullptr) {
        created = device::StickerSession::create(
            *m_hooks.registry, device::StickerSession::Options{.api = std::move(api),
                                                               .reader = toStdString(reader),
                                                               .profile = nullptr,
                                                               .tagWait = m_hooks.tagWait,
                                                               .expectedSerial = std::nullopt,
                                                               .onStateChanged = {}});
    } else if (m_hooks.nfc != nullptr && m_hooks.nfc->error()) {
        created = std::unexpected(*m_hooks.nfc->error());
    }
    if (!created) {
        qCInfo(lcGui) << "STICKER: no session on" << reader
                      << toQString(idOf(created.error().code));
        if (automatic) {
            return false; // ADR-0459: the next placement tries again
        }
        setError(created.error());
        setState(m_basic ? Stopped : Idle);
        if (m_hooks.openFailed) {
            m_hooks.openFailed(created.error());
        }
        return false;
    }
    m_session = std::move(*created);
    ++m_generation;
    connectSession();
    setError(std::nullopt);
    setState(Reading);
    qCInfo(lcGui) << "STICKER: reading on" << reader;
    track<sticker::proto::BasicInfo>(
        m_session->open(), [this, automatic](const Result<sticker::proto::BasicInfo>& basic) {
            onOpened(basic, automatic);
        });
    return true;
}

void StickerTabViewModel::onOpened(const Result<sticker::proto::BasicInfo>& basic, bool automatic) {
    if (!basic) {
        qCInfo(lcGui) << "STICKER: reading failed:" << toQString(idOf(basic.error().code));
        dropSession(true);
        if (automatic && m_basic &&
            (basic.error().code == ErrorCode::NfcTagLost ||
             basic.error().code == ErrorCode::NfcNoTag)) {
            setState(Absent); // ADR-0459: lifted again; the next placement is read
            return;
        }
        setError(basic.error());
        setState(m_basic ? Stopped : Idle);
        if (m_hooks.openFailed) {
            m_hooks.openFailed(basic.error());
        }
        return;
    }
    if (m_hooks.keys != nullptr) {
        // ADR-0466: every successful bootstrap is recorded (also of a STICKER without a key).
        m_hooks.keys->recordRead(basic->serialNumber, *basic, std::nullopt);
    }
    if (m_hooks.identified) {
        m_hooks.identified(*basic);
    } else {
        accept(*basic);
    }
}

void StickerTabViewModel::connectSession() {
    if (!m_session) {
        return;
    }
    connect(m_session.get(), &device::StickerSession::stateChanged, this,
            &StickerTabViewModel::onSessionState);
    connect(m_session.get(), &device::StickerSession::operationFinished, this,
            [this] { deliverReady(); });
    m_sessionState = m_session->state();
    if (m_hooks.nfc != nullptr && !m_nfcHeld) {
        m_nfcHeld = true;
        if (std::exchange(m_watchHeld, false)) {
            m_armed = false; // the watch's reference becomes the session's
        } else {
            m_hooks.nfc->acquire(); // the tag's presence (Absent)
        }
    }
}

void StickerTabViewModel::accept(const sticker::proto::BasicInfo& basic) {
    m_basic = basic;
    m_keyed = false;
    m_unknown = false; // not known before the lookup answered ("Reading STICKER…")
    m_claim.clear();
    m_error = ErrorInfo();
    setState(Ready);
    const std::uint64_t lookup = ++m_lookup;
    if (m_hooks.keys == nullptr) {
        onKeys(basic.serialNumber, std::optional<sticker::DeviceKeys>());
        return;
    }
    // Plan 0068: the database answers on its own thread; the GUI thread never waits for it.
    m_lookingUp = true;
    m_hooks.keys->findKeys(
        basic.serialNumber, this,
        [this, lookup,
         serial = basic.serialNumber](Result<std::optional<sticker::DeviceKeys>> keys) {
            if (lookup != m_lookup) {
                return; // a newer lookup (or another STICKER) replaced this one
            }
            m_lookingUp = false;
            if (!m_session || !m_basic || m_basic->serialNumber != serial || m_state != Ready) {
                changed(); // signal
                return;
            }
            onKeys(serial, std::move(keys));
        });
}

void StickerTabViewModel::onKeys(std::uint32_t serial,
                                 Result<std::optional<sticker::DeviceKeys>> found) {
    std::optional<sticker::DeviceKeys> keys;
    if (found) {
        keys = std::move(*found);
    }
    m_name = keys ? QString::fromStdString(keys->name) : QString();
    m_unknown = !keys || !keys->secretKey;
    m_error = found ? ErrorInfo() : ErrorInfo(found.error());
    qCInfo(lcGui) << "STICKER:" << serial
                  << (!found      ? "(the saved keys could not be read)"
                      : m_unknown ? "(no key)"
                                  : "(key known)");
    if (m_unknown) {
        changed(); // signal
        if (m_hooks.noKeys) {
            m_hooks.noKeys(found ? std::nullopt : std::optional<Error>(found.error()));
        }
        readClaimInfo(); // works without a key, also when the database failed
        return;
    }
    // The keys go to the worker in a shared_ptr (std::function needs a copyable callable); they
    // never become text.
    auto shared = std::make_shared<const sticker::DeviceKeys>(std::move(*keys));
    (void)submit<sticker::OwnerKeyChoice>(
        QStringLiteral("keys"),
        [shared](sticker::StickerClient& client) -> Result<sticker::OwnerKeyChoice> {
            client.setOwnerKey(shared->secretKey->clone());
            if (shared->previousSecretKey) {
                client.setPreviousOwnerKey(shared->previousSecretKey->clone());
            }
            if (shared->vendorKey) {
                client.setVendorKey(shared->vendorKey->clone());
            }
            return client.selectOwnerKey();
        },
        [this](Result<sticker::OwnerKeyChoice> choice) {
            if (!choice) {
                qCInfo(lcGui) << "STICKER: keys not accepted:"
                              << toQString(idOf(choice.error().code));
                setError(choice.error());
                if (m_hooks.keysRefused) {
                    m_hooks.keysRefused(choice.error());
                }
                return;
            }
            if (*choice == sticker::OwnerKeyChoice::Previous) {
                qCInfo(lcGui) << "STICKER: the device still uses the previous secret key";
            }
            m_keyed = true;
            changed(); // signal
            ready();   // signal
        });
}

void StickerTabViewModel::lookUpKeysAgain() {
    if (m_keysChanged && m_basic && m_session && m_state == Ready && m_unknown &&
        m_pending.empty() && !m_delivering && !m_lookingUp) {
        m_keysChanged = false;
        accept(*m_basic);
    }
}

void StickerTabViewModel::readClaimInfo() {
    (void)submit<sticker::proto::ClaimInfo>(
        QStringLiteral("claim-info"),
        [](sticker::StickerClient& client) { return client.claimInfo(); },
        [this](Result<sticker::proto::ClaimInfo> claim) {
            if (claim) {
                m_claim = {{QStringLiteral("available"), true},
                           {QStringLiteral("claimed"), false},
                           {QStringLiteral("token"), sticker_texts::hexText(claim->claimToken)}};
            } else if (claim.error().code == ErrorCode::StickerDeviceError) {
                // NOT_READY "claimed" / "no claim token".
                m_claim = {{QStringLiteral("available"), true},
                           {QStringLiteral("claimed"), true},
                           {QStringLiteral("token"), QString()}};
            } else {
                m_claim = {{QStringLiteral("available"), false}};
            }
            changed(); // signal
        });
}

std::unique_ptr<device::StickerSession> StickerTabViewModel::takeSession() {
    if (!m_session) {
        return nullptr;
    }
    if (!m_pending.empty()) {
        qCWarning(lcGui) << "STICKER: session handed on with" << m_pending.size()
                         << "operations pending";
    }
    m_session->disconnect(this);
    std::unique_ptr<device::StickerSession> session = std::move(m_session);
    keepNfcForWatch();
    m_sessionState = sticker::SessionState::Idle;
    m_error = ErrorInfo();
    setState(m_basic ? Absent : Idle);
    return session;
}

void StickerTabViewModel::adopt(std::unique_ptr<device::StickerSession> session,
                                const sticker::proto::BasicInfo& basic) {
    if (!session) {
        return;
    }
    if (m_session) {
        dropSession(true);
    }
    m_session = std::move(session);
    ++m_generation;
    m_reader = toQString(m_session->key().reader);
    connectSession();
    accept(basic);
}

void StickerTabViewModel::dropSession(bool deliver) {
    if (!m_session) {
        return;
    }
    m_session->disconnect(this);
    // Waits for the running operation up to 5 s, then cancels it and joins the worker.
    m_session->close();
    // Deleted on the next event-loop turn: this may run inside one of its signals.
    std::shared_ptr<device::StickerSession> retired(std::move(m_session));
    QMetaObject::invokeMethod(this, [retired] {}, Qt::QueuedConnection);
    releaseSessionState();
    if (deliver) {
        deliverReady();
    } else {
        m_pending.clear();
    }
}

void StickerTabViewModel::keepNfcForWatch() {
    // ADR-0459: a tab that keeps its STICKER watches the reader next: the session's reference
    // goes to the watch (the reader snapshot is kept); updateWatch() releases it otherwise.
    if (!m_nfcHeld || m_hooks.nfc == nullptr) {
        m_nfcHeld = false;
        return;
    }
    m_nfcHeld = false;
    if (m_basic && !m_reader.isEmpty() && !m_watchHeld) {
        m_watchHeld = true;
        m_armed = false;
    } else {
        m_hooks.nfc->release();
    }
}

void StickerTabViewModel::releaseSessionState() {
    keepNfcForWatch();
    m_sessionState = sticker::SessionState::Idle;
    m_rechecking = false;
    m_keyed = false;
    m_closedGeneration = m_generation; // its operations end now (cancelled when not done)
}

void StickerTabViewModel::retireSession() {
    if (!m_session) {
        return;
    }
    m_session->disconnect(this);
    m_retiring.reset(); // an earlier cancelled session: its worker has ended or ends now
    m_retiring = std::move(m_session);
    // Plan 0041 note 2026-12-01: returns at once; the worker reports Ended when it has finished.
    connect(m_retiring.get(), &device::StickerSession::stateChanged, this, [this](int state) {
        if (static_cast<sticker::SessionState>(state) != sticker::SessionState::Ended) {
            return;
        }
        // Not inside the session's own signal: destroyed (joined) on the next turn.
        QMetaObject::invokeMethod(
            this,
            [this] {
                if (m_retiring) {
                    qCInfo(lcGui) << "STICKER: the cancelled session has ended";
                    m_retiring.reset();
                    updateWatch();
                    tryAutomaticRead(); // ADR-0459: placed again meanwhile
                    changed();          // signal: stopping
                }
            },
            Qt::QueuedConnection);
    });
    m_retiring->cancel();
    releaseSessionState();
    deliverReady(); // pending operations end with `cancelled` now
}

void StickerTabViewModel::scheduleDelivery() {
    if (m_deliveryScheduled) {
        return;
    }
    m_deliveryScheduled = true;
    QMetaObject::invokeMethod(
        this,
        [this] {
            m_deliveryScheduled = false;
            deliverReady();
        },
        Qt::QueuedConnection);
}

void StickerTabViewModel::deliverReady() {
    if (m_delivering) {
        m_deliverAgain = true; // the running delivery loops again
        return;
    }
    m_delivering = true;
    do {
        m_deliverAgain = false;
        std::vector<Pending> batch = std::exchange(m_pending, {});
        std::vector<Pending> rest;
        for (Pending& pending : batch) {
            // An operation of a closed session ends now (its job ran or was dropped).
            if (!pending.deliver(pending.generation <= m_closedGeneration)) {
                rest.push_back(std::move(pending));
            }
        }
        // Operations submitted by the callbacks come after the older ones.
        rest.insert(rest.end(), std::make_move_iterator(m_pending.begin()),
                    std::make_move_iterator(m_pending.end()));
        m_pending = std::move(rest);
    } while (m_deliverAgain);
    m_delivering = false;
    lookUpKeysAgain(); // a key file chosen while an operation ran
    changed();         // signal: operationRunning, canRun
}

void StickerTabViewModel::onSessionState(int state) {
    m_sessionState = static_cast<sticker::SessionState>(state);
    changed(); // signal
}

void StickerTabViewModel::onReaders() {
    if (watching()) {
        updateWatch();      // arms when the reader is seen without a tag
        tryAutomaticRead(); // ADR-0459
        return;
    }
    if (!m_session || m_reader.isEmpty() || m_hooks.nfc == nullptr) {
        return;
    }
    const hw::pcsc::ReaderInfo* info = m_hooks.nfc->reader(toStdString(m_reader));
    const bool present = info != nullptr && info->tagPresent;
    if (!present) {
        // An operation that waits for the user (AwaitingReplace) or the restart keeps the state.
        if (m_state == Ready && m_pending.empty()) {
            qCInfo(lcGui) << "STICKER: left the reader";
            setState(Absent);
        }
        return;
    }
    if (m_state == Absent && !m_rechecking && m_pending.empty()) {
        recheck();
    }
}

void StickerTabViewModel::recheck() {
    m_rechecking = true;
    (void)submit<sticker::proto::BasicInfo>(
        QStringLiteral("basic-info"),
        [](sticker::StickerClient& client) { return client.basicInfo(); },
        [this](Result<sticker::proto::BasicInfo> basic) {
            m_rechecking = false;
            if (basic && m_basic && basic->serialNumber == m_basic->serialNumber) {
                qCInfo(lcGui) << "STICKER: back on the reader";
                m_basic = *basic;
                if (m_hooks.keys != nullptr) {
                    m_hooks.keys->recordRead(basic->serialNumber, *basic, std::nullopt);
                }
                setError(std::nullopt);
                setState(Ready);
                resumed(); // signal
                return;
            }
            if (!basic && basic.error().code != ErrorCode::NfcTagLost &&
                basic.error().code != ErrorCode::NfcNoTag) {
                setError(basic.error()); // stays Absent; the next placement tries again
                return;
            }
            // Another STICKER (the session refuses it), or the tag was lost again: a new session
            // reads whatever is on the reader; the tab of its serial gets it (identified).
            qCInfo(lcGui) << "STICKER: another tag on the reader; reading it";
            const QString reader = m_reader;
            dropSession(true);
            setState(Absent);
            (void)openOn(reader);
        });
}

void StickerTabViewModel::readAgain() {
    if (m_retiring) {
        return; // a cancelled session is still ending (stopping(); [Read again] waits for it)
    }
    if (!m_session) {
        if (!m_reader.isEmpty()) {
            (void)openOn(m_reader);
        }
        return;
    }
    if (m_state == Absent && !m_rechecking && m_pending.empty()) {
        recheck();
        return;
    }
    if (m_state == Ready && m_basic && m_pending.empty()) {
        if (m_unknown || m_error.valid()) {
            accept(*m_basic); // the keys again
        } else {
            resumed(); // signal: the pages read again
        }
    }
}

void StickerTabViewModel::dismissError() { setError(std::nullopt); }

void StickerTabViewModel::cancelOperations() {
    if (!m_session) {
        return;
    }
    qCInfo(lcGui) << "STICKER: cancelled; stopping the session";
    retireSession();
    setError(std::nullopt);
    setState(m_basic ? Stopped : Idle);
}

void StickerTabViewModel::reset() {
    dropSession(true);
    releaseNfc();
    m_basic.reset();
    m_name.clear();
    m_unknown = false;
    m_keyed = false;
    m_claim.clear();
    m_reader.clear();
    m_error = ErrorInfo();
    setState(Idle);
}

void StickerTabViewModel::shutdown() {
    m_pending.clear(); // the pages go away: no callbacks
    dropSession(false);
    releaseNfc();
    if (m_retiring) {
        m_retiring->disconnect(this);
        m_retiring.reset(); // joins its stopped worker
    }
}

void StickerTabViewModel::retranslate() { changed(); } // signal: statusText

} // namespace hwio::gui

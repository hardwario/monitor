#include "wizard/sticker_key_change_wizard.h"

#include "gui_log.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/key_store.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_info_view_model.h"
#include "viewmodels/sticker_key_file.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "wizard/wizard.h"
#include "wizard/wizard_registry.h"

#include <QFileInfo>
#include <QLoggingCategory>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qtmetamacros.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace hwio::gui {

namespace {

const QString control = QStringLiteral("sticker-key-change");
const QString readInfoAction = QStringLiteral("read-device-info");

} // namespace

StickerKeyChangeWizard::StickerKeyChangeWizard(QObject* parent, bool vendor, StickerKeyFile* keys)
    : Wizard(parent), m_vendor(vendor), m_keys(keys) {}

QString StickerKeyChangeWizard::id() const {
    return m_vendor ? QStringLiteral("sticker-vendor-reset") : QStringLiteral("sticker-change-key");
}

QString StickerKeyChangeWizard::title() const {
    return m_vendor ? tr("Vendor reset") : tr("Change secret key");
}

bool StickerKeyChangeWizard::prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) {
    if (!arguments.isEmpty() || tab == nullptr || !tab->isNfc() || tab->choosing() ||
        !tab->sticker()->serial() || tab->sticker()->unknownDevice() || !m_keys) {
        return false; // a STICKER tab whose STICKER is in the key file
    }
    m_tab = tab;
    return true;
}

void StickerKeyChangeWizard::start(const ErrorInfo& context, DeviceTabViewModel* tab) {
    (void)context;
    (void)tab; // set by prepare()
    if (m_vendor && m_tab && m_keys) {
        if (const std::optional<std::uint32_t> serial = m_tab->sticker()->serial()) {
            const std::optional<sticker::DeviceKeys> keys = keyProvider()->find(*serial);
            m_missingVendorKey = !keys || !keys->vendorKey;
        }
    }
    if (m_tab) {
        connect(m_tab->sticker(), &StickerTabViewModel::changed, this, &Wizard::changed);
    }
    emit changed();
}

std::vector<WizardStep> StickerKeyChangeWizard::plannedSteps() const {
    return {stepOf(Step::Explain), stepOf(Step::Confirm), stepOf(Step::Progress),
            stepOf(Step::Result)};
}

WizardStep StickerKeyChangeWizard::stepOf(Step step) {
    WizardStep s;
    s.kind = StepKind::Embedded;
    s.embedded = control;
    switch (step) {
    case Step::Explain:
        s.id = QStringLiteral("explain");
        s.title = tr("About");
        s.kind = StepKind::Info;
        s.embedded.clear();
        break;
    case Step::Confirm:
        s.id = QStringLiteral("confirm");
        s.title = tr("Confirm");
        break;
    case Step::Progress:
        s.id = QStringLiteral("progress");
        s.title = tr("Progress");
        break;
    case Step::Result:
        s.id = QStringLiteral("result");
        s.title = tr("Result");
        break;
    }
    return s;
}

WizardStep StickerKeyChangeWizard::current() const {
    WizardStep step = stepOf(m_step);
    switch (m_step) {
    case Step::Explain:
        if (m_vendor) {
            step.heading = tr("Reset the STICKER with the vendor token");
            step.body = m_missingVendorKey
                            ? tr("The key file has no vendor token for this STICKER, so a vendor "
                                 "reset is not possible.")
                            : tr("A vendor reset wipes everything but the serial number and the "
                                 "vendor token, installs a new secret key and restarts the "
                                 "STICKER. Use it when the secret key is lost or the STICKER goes "
                                 "to a new owner.");
        } else {
            step.heading = tr("Change the secret key");
            step.body =
                tr("The STICKER gets a new secret key and restarts. Use it when the current "
                   "key may be known to others.");
        }
        step.primaryText = tr("Next");
        break;
    case Step::Confirm:
        step.heading = m_vendor ? tr("Reset the STICKER?") : tr("Change the secret key?");
        step.primaryText = m_vendor ? tr("Reset the STICKER") : tr("Change the key");
        break;
    case Step::Progress:
        step.heading = m_vendor ? tr("Resetting the STICKER") : tr("Changing the secret key");
        step.primaryText = tr("Close");
        break;
    case Step::Result:
        if (succeeded()) {
            step.heading = tr("The new key is in use");
        } else if (outcomeUnknown()) {
            step.heading = tr("The outcome is not known yet");
        } else {
            step.heading = tr("The key was not changed");
        }
        step.primaryText = tr("Close");
        if (outcomeUnknown()) {
            step.actions =
                QVariantList{QVariantMap{{QStringLiteral("id"), readInfoAction},
                                         {QStringLiteral("text"), tr("Read device info")}}};
        }
        break;
    }
    return step;
}

sticker::IKeyProvider* StickerKeyChangeWizard::keyProvider() const { return m_keys.data(); }

QString StickerKeyChangeWizard::keyFile() const { return m_keys ? m_keys->path() : QString(); }

QString StickerKeyChangeWizard::confirmText() const {
    // Plan 0043 "Notable texts" (vendor reset); the owner-channel change says the same of the key.
    const QString file = QFileInfo(keyFile()).fileName();
    if (m_vendor) {
        return tr("A new secret key is created and saved to %1 before it is sent. The old key "
                  "stops working. Keep the key file safe — without it the STICKER cannot be "
                  "configured over NFC. Everything but the serial number and the vendor token is "
                  "wiped.")
            .arg(file);
    }
    return tr("A new secret key is created and saved to %1 before it is sent. The old key stops "
              "working. Keep the key file safe — without it the STICKER cannot be configured over "
              "NFC.")
        .arg(file);
}

QString StickerKeyChangeWizard::progressText() const {
    if (!m_running) {
        return {};
    }
    if (m_tab && m_tab->sticker()->awaitingReplace()) {
        return StickerTabViewModel::liftAndReplaceText(); // ADR-0412
    }
    if (m_tab && m_tab->sticker()->rebootWait()) {
        return StickerTabViewModel::rebootWaitText();
    }
    return tr("Sending the new key…");
}

QString StickerKeyChangeWizard::validKey() const {
    switch (m_valid) {
    case ValidKey::New:
        return QStringLiteral("new");
    case ValidKey::Old:
        return QStringLiteral("old");
    case ValidKey::Unknown:
        return QStringLiteral("unknown");
    case ValidKey::None:
        break;
    }
    return {};
}

bool StickerKeyChangeWizard::canBack() const { return m_step == Step::Confirm; }

bool StickerKeyChangeWizard::canPrimary() const {
    switch (m_step) {
    case Step::Explain:
        return !m_missingVendorKey;
    case Step::Confirm:
        return !m_missingVendorKey && m_tab && m_tab->sticker()->canRun();
    case Step::Progress:
        return false;
    case Step::Result:
        return true;
    }
    return false;
}

void StickerKeyChangeWizard::primary() {
    if (!canPrimary()) {
        return;
    }
    switch (m_step) {
    case Step::Explain:
        m_step = Step::Confirm;
        break;
    case Step::Confirm:
        m_step = Step::Progress;
        run();
        break;
    case Step::Progress:
        break;
    case Step::Result:
        emit finished(succeeded());
        return;
    }
    emit changed();
}

void StickerKeyChangeWizard::back() {
    if (canBack()) {
        m_step = Step::Explain;
        emit changed();
    }
}

void StickerKeyChangeWizard::setTabBusy(bool busy) {
    if (busy && m_tab && !m_tabBusy) {
        m_tabBusy = true;
        m_tab->setBusy(id(), m_vendor ? tr("Resetting the STICKER") : tr("Changing the secret key"),
                       tr("The secret key of the STICKER is being changed; stopping now could "
                          "leave it unknown which key is valid. Close the tab anyway?"),
                       [] {}); // never interrupted: the tab closes when the command has ended
    } else if (!busy && m_tabBusy && m_tab) {
        m_tabBusy = false;
        m_tab->clearBusy(id());
    }
}

void StickerKeyChangeWizard::run() {
    const std::optional<std::uint32_t> stickerSerial =
        m_tab && m_keys ? m_tab->sticker()->serial() : std::nullopt;
    if (!stickerSerial) {
        finish(ValidKey::Old, tr("Nothing was sent to the STICKER."), std::nullopt);
        return;
    }
    const std::uint32_t serial = *stickerSerial;
    // ADR-0344: the new key goes to the key file before anything is sent. It lives in C++ only.
    auto next = std::make_shared<const crypto::SecretKey>(crypto::SecretKey::random());
    if (const Status staged = keyProvider()->stageNewSecret(serial, *next); !staged) {
        qCInfo(lcGui) << "Key change: the key file was not written:"
                      << toQString(idOf(staged.error().code));
        finish(ValidKey::Old,
               tr("The new key could not be saved to the key file, so nothing was sent to the "
                  "STICKER."),
               staged.error());
        return;
    }
    const bool vendor = m_vendor;
    const QPointer<StickerKeyChangeWizard> self(this);
    const bool submitted = m_tab->sticker()->submit<Outcome>(
        id(),
        [next, vendor](sticker::StickerClient& client) -> Result<Outcome> {
            auto restart = vendor ? client.vendorReset(*next) : client.setSecretKey(*next);
            if (!restart) {
                return std::unexpected(std::move(restart).error());
            }
            Outcome outcome{.backOnline = restart->backOnline, .confirmed = false};
            if (restart->backOnline) {
                outcome.confirmed = client.info().has_value(); // encrypted with the new key
            }
            return outcome;
        },
        [this, self, serial](Result<Outcome> outcome) {
            if (self) {
                onDone(serial, std::move(outcome));
            }
        });
    if (!submitted) {
        // Nothing sent: the staged key goes back.
        [[maybe_unused]] const Status rolledBack = keyProvider()->rollbackNewSecret(serial);
        finish(ValidKey::Old, tr("Nothing was sent to the STICKER."),
               makeError(ErrorCode::NfcTagLost, "no STICKER session"));
        return;
    }
    m_running = true;
    setTabBusy(true);
    qCInfo(lcGui) << "Key change:" << (vendor ? "vendor reset" : "set secret key") << "sent";
}

void StickerKeyChangeWizard::onDone(std::uint32_t serial, Result<Outcome> outcome) {
    m_running = false;
    setTabBusy(false);
    if (!outcome) {
        const ErrorCode code = outcome.error().code;
        qCInfo(lcGui) << "Key change failed:" << toQString(idOf(code));
        if (code == ErrorCode::StickerRejected || code == ErrorCode::StickerDeviceError) {
            // Certainly not applied (as the CLI): the key file goes back to the old key.
            const Status rolledBack =
                m_keys ? keyProvider()->rollbackNewSecret(serial)
                       : Status(std::unexpected(makeError(ErrorCode::StickerKeysWriteFailed, "")));
            finish(ValidKey::Old,
                   rolledBack ? tr("The STICKER refused the change. The old key is still valid; "
                                   "the key file is back to it.")
                              : tr("The STICKER refused the change. The old key is still valid; "
                                   "the key file keeps it as the previous key."),
                   outcome.error());
            return;
        }
        // sticker.outcome_unknown, no reply, the tag lost: both keys stay in the key file.
        finish(ValidKey::Unknown,
               tr("It is not known whether the STICKER took the new key. The key file keeps both "
                  "keys, so the STICKER can be read either way: place it on the reader and read "
                  "its device info."),
               outcome.error());
        return;
    }
    if (!outcome->backOnline || !outcome->confirmed) {
        finish(ValidKey::Unknown,
               tr("The STICKER accepted the new key but has not confirmed it yet. The key file "
                  "keeps both keys: read its device info to confirm."),
               std::nullopt);
        return;
    }
    if (const Status committed =
            m_keys ? keyProvider()->commitNewSecret(serial)
                   : Status(std::unexpected(makeError(ErrorCode::StickerKeysWriteFailed, "")));
        !committed) {
        finish(ValidKey::New,
               tr("The STICKER uses the new key. The key file still lists the previous key too; "
                  "it is used only as a fallback."),
               committed.error());
        return;
    }
    finish(ValidKey::New, tr("The STICKER uses the new secret key; the key file is updated."),
           std::nullopt);
    if (m_tab) {
        m_tab->sticker()->restarted(); // signal: the pages read again
    }
}

void StickerKeyChangeWizard::finish(ValidKey valid, const QString& text,
                                    std::optional<Error> error) {
    m_valid = valid;
    m_result = text;
    m_error = error ? ErrorInfo(*error) : ErrorInfo();
    m_step = Step::Result;
    emit changed();
}

void StickerKeyChangeWizard::action(const QString& actionId) {
    if (actionId == readInfoAction && m_tab) {
        m_tab->sticker()->readAgain();
        m_tab->setCurrentPage(QString::fromLatin1(StickerInfoViewModel::pageId));
        emit finished(false);
        return;
    }
    Wizard::action(actionId);
}

void StickerKeyChangeWizard::aboutToClose() { setTabBusy(false); }

void registerStickerKeyChangeWizards(AppViewModel& app) {
    StickerKeyFile* keys = app.stickerKeys();
    for (const bool vendor : {false, true}) {
        (void)app.wizardRegistry().add(WizardDescriptor{
            .id = vendor ? WizardId::StickerVendorReset : WizardId::StickerChangeKey,
            .perTab = true,
            .localDeviceOnly = true,
            // Qt parent ownership: the WizardViewModel.
            .create = [keys, vendor](QObject* parent) -> Wizard* {
                // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
                return new StickerKeyChangeWizard(parent, vendor, keys);
            }});
    }
    (void)app.wizardRegistry().addEmbedded(
        control,
        QUrl(QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/sticker/tools/KeyChangeStep.qml")));
}

} // namespace hwio::gui

#pragma once

// StickerKeyChangeWizard - the vendor changes of a STICKER tab (plan/features/0043-sticker-nfc-gui-
// tools.md goal 7 and step 8, amendment 2026-12-01 point 3; ADR-0457 point 3, ADR-0344): two
// wizard views, "sticker-change-key" (Change secret key, owner channel) and "sticker-vendor-reset"
// (Vendor reset, vendor token). `hwio sticker set-key` / `vendor-reset` are the behavioural
// reference.
//
// Steps: 1 Explain (Info), 2 Confirm (what happens; replaces the ConfirmDialog), 3 Progress (up
// to the restart window; "Lift the STICKER and place it back." on AwaitingReplace), 4 Result
// (which key is valid now). The order of ADR-0344 (kept by ADR-0463), exactly as the CLI: a new
// random key is staged in the database of saved STICKERs first (the current key kept as the
// previous key; the database answers asynchronously and the command is sent only after it saved
// the key); a key that cannot be saved ends the wizard with "The new key could not be saved, so
// nothing was sent to the STICKER." Then the command; the STICKER refusing it (sticker.rejected /
// sticker.device_error) rolls the saved key back; back online, the new key is confirmed with
// get_info and committed; anything else (no reply after the restart, sticker.outcome_unknown)
// keeps both keys and guides to "Read device info". The tab is busy from the stage to the end.
// The secret keys and the vendor token stay in C++ (SecretKey, the database, the session's
// client): never in QML, a model or the log. No Cancel while the command runs (a key change is
// never interrupted halfway).
//
// Ownership: created by the WizardRegistry factory with the WizardViewModel as Qt parent; keeps
// the tab as QPointer (wizard contract). GUI thread only.

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "viewmodels/error_info.h"
#include "wizard/wizard.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantMap>
#include <QtQmlIntegration>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace hwio::gui {

class AppViewModel;
class DeviceTabViewModel;
class StickerDatabaseService;

class StickerKeyChangeWizard : public Wizard {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Created by the wizard registry")

    Q_PROPERTY(bool vendor READ vendor CONSTANT)
    // The confirm step's text.
    Q_PROPERTY(QString confirmText READ confirmText NOTIFY changed)
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    // "new" | "old" | "unknown" | "" (not finished): the key valid now.
    Q_PROPERTY(QString validKey READ validKey NOTIFY changed)
    Q_PROPERTY(QString resultText READ resultText NOTIFY changed)
    Q_PROPERTY(bool succeeded READ succeeded NOTIFY changed)
    Q_PROPERTY(bool outcomeUnknown READ outcomeUnknown NOTIFY changed)
    Q_PROPERTY(hwio::gui::ErrorInfo error READ error NOTIFY changed)

public:
    enum class Step : std::uint8_t { Explain, Confirm, Progress, Result };
    enum class ValidKey : std::uint8_t { None, New, Old, Unknown };

    // The result of the command on the worker.
    struct Outcome {
        bool backOnline = false;
        bool confirmed = false; // get_info answered with the new key
    };

    StickerKeyChangeWizard(QObject* parent, bool vendor, StickerDatabaseService* keys);

    [[nodiscard]] QString id() const override;
    [[nodiscard]] QString title() const override;
    // A STICKER tab whose STICKER is known (no arguments).
    [[nodiscard]] bool prepare(const QVariantMap& arguments, DeviceTabViewModel* tab) override;
    void start(const ErrorInfo& context, DeviceTabViewModel* tab) override;
    [[nodiscard]] std::vector<WizardStep> plannedSteps() const override;
    [[nodiscard]] WizardStep current() const override;
    void primary() override;
    void back() override;
    [[nodiscard]] bool canBack() const override;
    [[nodiscard]] bool canPrimary() const override;
    [[nodiscard]] bool canCancel() const override { return !m_running; }
    void action(const QString& actionId) override;
    void aboutToClose() override;
    [[nodiscard]] QObject* embeddedViewModel() override { return this; }

    [[nodiscard]] Step step() const noexcept { return m_step; }
    [[nodiscard]] bool vendor() const noexcept { return m_vendor; }
    [[nodiscard]] QString confirmText() const;
    [[nodiscard]] bool running() const noexcept { return m_running; }
    [[nodiscard]] QString progressText() const;
    [[nodiscard]] QString validKey() const;
    [[nodiscard]] ValidKey validKeyKind() const noexcept { return m_valid; }
    [[nodiscard]] QString resultText() const { return m_result; }
    [[nodiscard]] bool succeeded() const noexcept { return m_valid == ValidKey::New; }
    [[nodiscard]] bool outcomeUnknown() const noexcept { return m_valid == ValidKey::Unknown; }
    [[nodiscard]] ErrorInfo error() const { return m_error; }
    // Test seam: the key could not be used (no vendor token for a vendor reset).
    [[nodiscard]] bool missingVendorKey() const noexcept { return m_missingVendorKey; }

private:
    void run();
    // The new key is saved: the command goes to the STICKER.
    void send(std::uint32_t serial, const std::shared_ptr<const crypto::SecretKey>& next);
    // Commits (true) or rolls back the saved key change; `done` on the GUI thread.
    void changeSavedKey(std::uint32_t serial, bool commit, std::function<void(Status)> done);
    void onDone(std::uint32_t serial, Result<Outcome> outcome);
    void finish(ValidKey valid, const QString& text, std::optional<Error> error);
    void setTabBusy(bool busy);
    [[nodiscard]] static WizardStep stepOf(Step step);

    bool m_vendor = false;
    QPointer<StickerDatabaseService> m_keys;
    QPointer<DeviceTabViewModel> m_tab;
    Step m_step = Step::Explain;
    bool m_running = false;
    bool m_tabBusy = false;
    bool m_missingVendorKey = false;
    bool m_checkingKeys = false; // the vendor token is being looked up
    ValidKey m_valid = ValidKey::None;
    QString m_result;
    ErrorInfo m_error;
};

// "sticker-change-key" and "sticker-vendor-reset" with their embedded control.
void registerStickerKeyChangeWizards(AppViewModel& app);

} // namespace hwio::gui

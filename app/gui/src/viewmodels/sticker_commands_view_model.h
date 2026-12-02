#pragma once

// StickerCommandsViewModel - the Commands page of a STICKER tab
// (plan/features/0042-sticker-nfc-gui-core.md, "Commands page"; amendment 2026-12-01 point 3).
//
// The commands grouped as decided (Tools: Sync time, Sample data, LoRaWAN join, Buzzer;
// Maintenance: Save settings, Reboot, Reset counters, Calibration mode; Reset: Device reset,
// LoRaWAN reset, Factory reset). The destructive ones (those `hwio sticker command` asks for:
// save, reboot, reset-counters, calibration, device-reset, lrw-reset, factory-reset) carry the
// consequence text that QML shows in a ConfirmDialog before run(). One command at a time; a
// restarting one makes the tab busy (closing the tab asks) and shows "Waiting for the STICKER to
// restart (up to 2 min)…" during the reboot window, with Cancel (closes the STICKER session, see
// StickerTabViewModel::cancelOperations). The session state AwaitingReplace shows "Lift the
// STICKER and place it back.". The result of the last run of each command is shown inline
// (results: id -> {ok, text, rows}).
//
// Ownership: a page view model, child of its DeviceTabViewModel (Qt parent). GUI thread only.

#include "viewmodels/error_info.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration>

namespace hwio::gui {

class DeviceTabViewModel;
class StickerTabViewModel;

class StickerCommandsViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by DeviceTabViewModel")

    // [{id, title, commands: [{id, title, description, destructive, confirmTitle, consequence,
    // acceptText}]}]
    Q_PROPERTY(QVariantList groups READ groups NOTIFY textsChanged)
    // The running command ("" = none) and its progress line.
    Q_PROPERTY(QString runningId READ runningId NOTIFY changed)
    Q_PROPERTY(QString progressText READ progressText NOTIFY changed)
    Q_PROPERTY(bool canCancel READ canCancel NOTIFY changed)
    // A command can be started now.
    Q_PROPERTY(bool canRun READ canRun NOTIFY changed)
    // id -> {ok, text, rows: [{label, value}]}.
    Q_PROPERTY(QVariantMap results READ results NOTIFY changed)

public:
    static constexpr const char* pageId = "sticker-commands";

    explicit StickerCommandsViewModel(DeviceTabViewModel* tab);
    ~StickerCommandsViewModel() override;
    StickerCommandsViewModel(const StickerCommandsViewModel&) = delete;
    StickerCommandsViewModel& operator=(const StickerCommandsViewModel&) = delete;
    StickerCommandsViewModel(StickerCommandsViewModel&&) = delete;
    StickerCommandsViewModel& operator=(StickerCommandsViewModel&&) = delete;

    [[nodiscard]] static QVariantList groups();
    [[nodiscard]] QString runningId() const { return m_running; }
    [[nodiscard]] QString progressText() const;
    [[nodiscard]] bool canCancel() const;
    [[nodiscard]] bool canRun() const;
    [[nodiscard]] QVariantMap results() const { return m_results; }

    // Runs a command (QML confirmed a destructive one). False when it cannot run now or the id
    // is unknown.
    Q_INVOKABLE bool run(const QString& id);
    // Cancels the running command (closes the STICKER session).
    Q_INVOKABLE void cancel();
    // The consequence text of a destructive command ("" for the others).
    Q_INVOKABLE [[nodiscard]] static QString consequence(const QString& id);
    [[nodiscard]] static bool isDestructive(const QString& id);
    [[nodiscard]] static bool restarts(const QString& id);

    void retranslate();

signals:
    void changed();
    void textsChanged();

private:
    // run() of each kind of command: submits it to the STICKER (false when it is not on the
    // reader); the result is shown by finish().
    [[nodiscard]] bool submitRestarting(const QString& id);
    [[nodiscard]] bool submitSyncTime(const QString& id);
    [[nodiscard]] bool submitSample(const QString& id);
    [[nodiscard]] bool submitAck(const QString& id);
    // The result text of a command answered with an Ack only.
    [[nodiscard]] static QString ackDoneText(const QString& id);
    void finish(const QString& id, bool ok, const QString& text, const QVariantList& rows = {});

    QPointer<DeviceTabViewModel> m_tab;
    QPointer<StickerTabViewModel> m_sticker;
    QString m_running;
    QVariantMap m_results;
};

} // namespace hwio::gui

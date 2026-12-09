#include "viewmodels/sticker_commands_view_model.h"

#include "gui_log.h"
#include "hwio/core/result.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "viewmodels/sticker_texts.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLatin1String>
#include <QLoggingCategory>
#include <QObject>
#include <QString>
#include <QStringLiteral>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qttranslation.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string_view>

namespace hwio::gui {

namespace {

constexpr const char* textContext = "hwio::gui::StickerCommandsViewModel";

struct Command {
    const char* id;
    const char* group;
    const char* title;
    const char* description;
    const char* consequence; // "" = not destructive (no confirmation)
    bool restarts;
};

// Plan 0042 "Commands page": grouped as decided (Tools, Maintenance, Reset). The destructive ones
// and their consequences are those of `hwio sticker command` (plan 0041).
constexpr std::array<Command, 11> commands{{
    {.id = "sync-time",
     .group = "tools",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Sync time"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Sets the clock of the STICKER to the time of this "
                                      "computer (UTC)."),
     .consequence = "",
     .restarts = false},
    {.id = "sample",
     .group = "tools",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Sample data"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Reads every sensor now, shows the values and transmits "
                                      "them over LoRaWAN."),
     .consequence = "",
     .restarts = false},
    {.id = "lrw-join",
     .group = "tools",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "LoRaWAN join"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Asks the STICKER to join the network now. Nothing is "
                                      "erased and it does not restart."),
     .consequence = "",
     .restarts = false},
    {.id = "buzzer",
     .group = "tools",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Buzzer"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Plays the buzzer once (a STICKER with a buzzer)."),
     .consequence = "",
     .restarts = false},
    {.id = "save",
     .group = "maintenance",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Save settings"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Saves the configuration to the flash memory and "
                                      "restarts."),
     .consequence = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "The STICKER saves its settings and restarts."),
     .restarts = true},
    {.id = "reboot",
     .group = "maintenance",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Reboot"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Restarts the STICKER. Settings, keys and stored data "
                                      "are kept."),
     .consequence =
         QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "The STICKER restarts."),
     .restarts = true},
    {.id = "reset-counters",
     .group = "maintenance",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Reset counters"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Resets the hall left and right and the input A and B "
                                      "counters."),
     .consequence = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "The STICKER resets its hall and input counters."),
     .restarts = false},
    {.id = "calibration",
     .group = "maintenance",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Calibration mode"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Restarts into the sensor calibration mode: live "
                                      "readings over LoRaWAN for up to about 2 hours."),
     .consequence = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "The STICKER restarts into calibration mode."),
     .restarts = true},
    {.id = "device-reset",
     .group = "reset",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Device reset"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Resets the settings to their defaults; the identity "
                                      "and LoRaWAN are kept."),
     .consequence = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "The STICKER resets sensors, alarms, intervals and "
                                      "history settings (it keeps its identity and LoRaWAN) and "
                                      "restarts."),
     .restarts = true},
    {.id = "lrw-reset",
     .group = "reset",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "LoRaWAN reset"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Clears the LoRaWAN session so that the STICKER joins "
                                      "again; keys and configuration are kept."),
     .consequence = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "The STICKER restarts and loses its LoRaWAN session."),
     .restarts = true},
    {.id = "factory-reset",
     .group = "reset",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Factory reset"),
     .description = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "Resets everything except the identity of the STICKER."),
     .consequence = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel",
                                      "The STICKER keeps only its identity, drops the LoRaWAN "
                                      "session and keys and restarts; it must join again. This "
                                      "cannot be undone."),
     .restarts = true},
}};

struct Group {
    const char* id;
    const char* title;
};

constexpr std::array<Group, 3> groupTable{{
    {.id = "tools", .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Tools")},
    {.id = "maintenance",
     .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Maintenance")},
    {.id = "reset", .title = QT_TRANSLATE_NOOP("hwio::gui::StickerCommandsViewModel", "Reset")},
}};

QString translated(const char* source) { return QCoreApplication::translate(textContext, source); }

const Command* findCommand(const QString& id) {
    // NOLINTNEXTLINE(readability-qualified-auto): an iterator, not a pointer, in the MSVC STL
    const auto it = std::ranges::find_if(
        commands, [&id](const Command& command) { return id == QLatin1String(command.id); });
    return it != commands.end() ? &*it : nullptr;
}

// The restarting commands.
std::function<Result<sticker::RestartResult>(sticker::StickerClient&)>
restartingOperation(const QString& id) {
    if (id == QLatin1String("save")) {
        return [](sticker::StickerClient& client) { return client.settingsSave(); };
    }
    if (id == QLatin1String("reboot")) {
        return [](sticker::StickerClient& client) { return client.reboot(); };
    }
    if (id == QLatin1String("calibration")) {
        return [](sticker::StickerClient& client) { return client.enterCalibration(); };
    }
    if (id == QLatin1String("device-reset")) {
        return [](sticker::StickerClient& client) { return client.deviceReset(); };
    }
    if (id == QLatin1String("lrw-reset")) {
        return [](sticker::StickerClient& client) { return client.lrwReset(); };
    }
    return [](sticker::StickerClient& client) { return client.factoryReset(); };
}

// Commands that answer with an Ack only.
std::function<Result<bool>(sticker::StickerClient&)> ackOperation(const QString& id) {
    const auto ack = [](const Status& status) -> Result<bool> {
        if (!status) {
            return std::unexpected(status.error());
        }
        return true;
    };
    if (id == QLatin1String("lrw-join")) {
        return [ack](sticker::StickerClient& client) { return ack(client.lrwJoin()); };
    }
    if (id == QLatin1String("buzzer")) {
        // As `hwio sticker command buzzer` without options: melody 1, once.
        return
            [ack](sticker::StickerClient& client) { return ack(client.buzzer(1, std::nullopt)); };
    }
    return [ack](sticker::StickerClient& client) {
        return ack(client.resetCounters(sticker::proto::ResetCounters{
            .hallLeft = true, .hallRight = true, .inputA = true, .inputB = true}));
    };
}

} // namespace

StickerCommandsViewModel::StickerCommandsViewModel(DeviceTabViewModel* tab)
    : QObject(tab), m_tab(tab), m_sticker(tab != nullptr ? tab->sticker() : nullptr) {
    if (!m_sticker.isNull()) {
        connect(m_sticker, &StickerTabViewModel::changed, this, [this] {
            if (m_sticker->state() == StickerTabViewModel::Idle && m_running.isEmpty() &&
                !m_results.isEmpty()) {
                m_results.clear(); // another STICKER
            }
            changed(); // signal: canRun, progressText
        });
    }
}

StickerCommandsViewModel::~StickerCommandsViewModel() = default;

QVariantList StickerCommandsViewModel::groups() {
    QVariantList list;
    for (const Group& group : groupTable) {
        QVariantList items;
        for (const Command& command : commands) {
            if (std::string_view(command.group) != group.id) {
                continue;
            }
            const QString title = translated(command.title);
            const bool destructive = *command.consequence != '\0';
            items.append(QVariantMap{
                {QStringLiteral("id"), QString::fromLatin1(command.id)},
                {QStringLiteral("title"), title},
                {QStringLiteral("description"), translated(command.description)},
                {QStringLiteral("destructive"), destructive},
                {QStringLiteral("confirmTitle"),
                 destructive ? QCoreApplication::translate("hwio::gui::StickerCommandsViewModel",
                                                           "%1: send the command?")
                                   .arg(title)
                             : QString()},
                {QStringLiteral("consequence"),
                 destructive ? translated(command.consequence) : QString()},
                {QStringLiteral("acceptText"), title}});
        }
        list.append(QVariantMap{{QStringLiteral("id"), QString::fromLatin1(group.id)},
                                {QStringLiteral("title"), translated(group.title)},
                                {QStringLiteral("commands"), items}});
    }
    return list;
}

QString StickerCommandsViewModel::consequence(const QString& id) {
    const Command* command = findCommand(id);
    return command != nullptr && *command->consequence != '\0' ? translated(command->consequence)
                                                               : QString();
}

bool StickerCommandsViewModel::isDestructive(const QString& id) {
    const Command* command = findCommand(id);
    return command != nullptr && *command->consequence != '\0';
}

bool StickerCommandsViewModel::restarts(const QString& id) {
    const Command* command = findCommand(id);
    return command != nullptr && command->restarts;
}

QString StickerCommandsViewModel::progressText() const {
    if (m_running.isEmpty() || m_sticker.isNull()) {
        return {};
    }
    if (m_sticker->awaitingReplace()) {
        return StickerTabViewModel::liftAndReplaceText(); // amendment 2026-12-01 point 3
    }
    if (m_sticker->rebootWait()) {
        return StickerTabViewModel::rebootWaitText();
    }
    const Command* command = findCommand(m_running);
    return tr("Sending “%1”…").arg(command != nullptr ? translated(command->title) : m_running);
}

bool StickerCommandsViewModel::canCancel() const { return !m_running.isEmpty(); }

bool StickerCommandsViewModel::canRun() const {
    return m_running.isEmpty() && !m_sticker.isNull() && m_sticker->canRun() && !m_tab.isNull() &&
           (!m_tab->isBusy() || m_tab->busyPage() == QLatin1String(pageId));
}

bool StickerCommandsViewModel::run(const QString& id) {
    const Command* command = findCommand(id);
    if (command == nullptr || !canRun()) {
        return false;
    }
    m_running = id;
    m_results.remove(id);
    const QString title = translated(command->title);
    qCInfo(lcGui) << "STICKER command:" << id;
    m_tab->setBusy(QString::fromLatin1(pageId), tr("Running “%1” on the STICKER").arg(title),
                   tr("A command is running on the STICKER. Cancel it and close the tab?"),
                   [this] { cancel(); });
    const std::string_view key(command->id);
    bool submitted = false;
    if (command->restarts) {
        submitted = submitRestarting(id);
    } else if (key == "sync-time") {
        submitted = submitSyncTime(id);
    } else if (key == "sample") {
        submitted = submitSample(id);
    } else {
        submitted = submitAck(id);
    }
    if (!submitted) {
        finish(id, false, tr("The STICKER is not on the reader."));
        return false;
    }
    changed(); // signal
    return true;
}

bool StickerCommandsViewModel::submitRestarting(const QString& id) {
    const QPointer<StickerCommandsViewModel> self(this);
    return m_sticker->submit<sticker::RestartResult>(
        id, restartingOperation(id), [this, self, id](Result<sticker::RestartResult> result) {
            if (!self) {
                return;
            }
            if (!result) {
                finish(id, false, ErrorInfo(result.error()).message());
                return;
            }
            if (result->backOnline) {
                finish(id, true, tr("The STICKER restarted and answers again."));
            } else {
                finish(id, false,
                       result->waitError
                           ? tr("The command was sent, but the STICKER did not answer after "
                                "the restart: %1")
                                 .arg(ErrorInfo(*result->waitError).message())
                           : tr("The command was sent, but the STICKER did not answer after "
                                "the restart."));
            }
            if (!m_sticker.isNull()) {
                m_sticker->restarted(); // signal: the pages read again
            }
        });
}

bool StickerCommandsViewModel::submitSyncTime(const QString& id) {
    const QPointer<StickerCommandsViewModel> self(this);
    const auto now = static_cast<std::uint32_t>(QDateTime::currentSecsSinceEpoch());
    return m_sticker->submit<sticker::proto::Info>(
        id, [now](sticker::StickerClient& client) { return client.clockSync(now); },
        [this, self, id, now](Result<sticker::proto::Info> info) {
            if (!self) {
                return;
            }
            if (!info) {
                finish(id, false, ErrorInfo(info.error()).message());
                return;
            }
            finish(
                id, true,
                tr("Clock set to %1.").arg(sticker_texts::utcText(info->unixTime.value_or(now))));
        });
}

bool StickerCommandsViewModel::submitSample(const QString& id) {
    const QPointer<StickerCommandsViewModel> self(this);
    return m_sticker->submit<sticker::proto::Telemetry>(
        id, [](sticker::StickerClient& client) { return client.sample(); },
        [this, self, id](Result<sticker::proto::Telemetry> telemetry) {
            if (!self) {
                return;
            }
            if (!telemetry) {
                finish(id, false, ErrorInfo(telemetry.error()).message());
                return;
            }
            finish(id, true, tr("Measured and transmitted."),
                   sticker_texts::telemetryRows(*telemetry));
        });
}

bool StickerCommandsViewModel::submitAck(const QString& id) {
    const QPointer<StickerCommandsViewModel> self(this);
    return m_sticker->submit<bool>(id, ackOperation(id), [this, self, id](Result<bool> done) {
        if (!self) {
            return;
        }
        if (!done) {
            finish(id, false, ErrorInfo(done.error()).message());
            return;
        }
        finish(id, true, ackDoneText(id));
    });
}

QString StickerCommandsViewModel::ackDoneText(const QString& id) {
    if (id == QLatin1String("lrw-join")) {
        return tr("The STICKER tries to join the network now.");
    }
    if (id == QLatin1String("reset-counters")) {
        return tr("The counters were reset.");
    }
    return tr("Done.");
}

void StickerCommandsViewModel::cancel() {
    if (m_running.isEmpty() || m_sticker.isNull()) {
        return;
    }
    // Closes the session: the running command ends with `cancelled` (finish() below).
    m_sticker->cancelOperations();
}

void StickerCommandsViewModel::finish(const QString& id, bool ok, const QString& text,
                                      const QVariantList& rows) {
    m_results.insert(id, QVariantMap{{QStringLiteral("ok"), ok},
                                     {QStringLiteral("text"), text},
                                     {QStringLiteral("rows"), rows}});
    if (m_running == id) {
        m_running.clear();
    }
    if (!m_tab.isNull()) {
        m_tab->clearBusy(QString::fromLatin1(pageId));
    }
    changed(); // signal
}

void StickerCommandsViewModel::retranslate() {
    textsChanged(); // signal
    changed();      // signal
}

} // namespace hwio::gui

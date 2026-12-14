// Plan 0042 steps 1-4: STICKER over NFC in the GUI against the simulated PC/SC service and STICKER
// (FakePcscApi + FakeSt25dv of plan 0041; never this machine's smart-card service). The NFC picker
// (reader list, SAM slot hidden, preselection, no reader, PC/SC missing), the STICKER tab (placing
// a STICKER opens it, title, page filtering, unknown device (plan 0068: no key saved), the tag
// leaving and coming back, a second STICKER opening another tab and the first coming back to its
// own tab), the Info page, the Commands page (groups, confirmations, reboot window, Cancel, the
// AwaitingReplace text of amendment 2026-12-01) and Settings → STICKER (saved STICKERs, no
// "Advanced tools" setting, ADR-0455).

#include "fake/fake_st25dv.h"
#include "gui_test_support.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/alarm_rules.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/sticker_client.h"
#include "pages/builtin_pages.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/nfc_picker_view_model.h"
#include "viewmodels/nfc_reader_list_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/probe_picker_view_model.h"
#include "viewmodels/sticker_commands_view_model.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_database_service.h"
#include "viewmodels/sticker_info_view_model.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "viewmodels/ui_mode.h"
#include "wizard/connect_wizard.h"
#include "wizard/sticker_alarm_wizard.h"
#include "wizard/wizard_launcher.h"
#include "wizard/wizard_view_model.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QIODevice>
#include <QMetaObject>
#include <QMetaProperty>
#include <QModelIndex>
#include <QObject>
#include <QSet>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::NfcPickerViewModel;
using hwio::gui::NfcReaderListModel;
using hwio::gui::PageRegistry;
using hwio::gui::StickerAlarmWizard;
using hwio::gui::StickerCommandsViewModel;
using hwio::gui::StickerConfigSection;
using hwio::gui::StickerConfigSectionModel;
using hwio::gui::StickerConfigViewModel;
using hwio::gui::StickerInfoViewModel;
using hwio::gui::StickerTabViewModel;
using hwio::gui::test::waitFor;
using hwio::hw::pcsc::FakePcscApi;
using hwio::sticker::fake::FakeSt25dv;
using hwio::sticker::fake::FakeStickerOptions;
using namespace std::chrono_literals;

constexpr auto readWait = 20s;
const std::string picc =
    "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR673-000211) 00 00";
const std::string sam = "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader SAM] (RR673-000211) 01 00";
const std::string acr1581 = "ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00";
constexpr std::uint32_t frontDoor = 2162190413;
constexpr std::uint32_t backDoor = 2162190414;

std::shared_ptr<FakeSt25dv> makeSticker(std::uint32_t serial, int rebootReads = 4) {
    FakeStickerOptions options;
    options.serial = serial;
    options.rebootReads = rebootReads;
    return std::make_shared<FakeSt25dv>(options);
}

class StickerGuiTest : public hwio::gui::test::GuiTest {
protected:
    void SetUp() override {
        GuiTest::SetUp();
        m_api = std::make_shared<FakePcscApi>();
        m_api->addReader(picc);
        m_api->addReader(sam);
    }
    void TearDown() override {
        m_app.reset();
        GuiTest::TearDown();
    }

    // The application with this fixture's simulated PC/SC service (`serviceError`: PC/SC missing).
    AppViewModel& app(std::optional<hwio::ErrorCode> serviceError = std::nullopt) {
        if (!m_app) {
            m_app = std::make_unique<AppViewModel>(hwio::gui::AppOptions{
                .settings = openSettings(),
                .registry = registryOptions(),
                .scanInterval = std::chrono::milliseconds(200),
                .registerExtensions = [](AppViewModel& a) { hwio::gui::registerBuiltInPages(a); },
                .crashDirectory = {},
                .bluetooth = false,
                .bleApiFactory = {},
                .nfc = true,
                .nfcApiFactory = [this, serviceError]()
                    -> hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>> {
                    if (serviceError) {
                        return std::unexpected(hwio::makeError(*serviceError, "test"));
                    }
                    return std::shared_ptr<hwio::hw::pcsc::IPcscApi>(m_api);
                },
                .stickerDatabase = stickerDatabase(),
                .jlinkSoftwarePresent = {},
                .jlinkDetection = {}});
        }
        return *m_app;
    }

    // Test builds (ADR-0468): the keys come from the key CSV `url` instead of the database.
    bool useKeys(const QUrl& url) {
        app().stickers()->setTestKeyFile(std::filesystem::path(url.toLocalFile().toStdU16String()));
        return true;
    }
    DeviceTabViewModel& tab(int index = -1) {
        return index < 0 ? *app().currentTabViewModel() : *app().tabs()->at(index);
    }

    // A key file with the STICKERs of the fake (keys of FakeStickerOptions).
    QUrl writeKeys(bool withBackDoor = false) {
        const QString path = QString::fromStdU16String((root() / "keys.csv").u16string());
        QFile file(path);
        EXPECT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QByteArray text = "serial,name,secret_key,vendor_key,tags\n"
                          "2162190413,Front door,000102030405060708090a0b0c0d0e0f,"
                          "101112131415161718191a1b1c1d1e1f,test\n";
        if (withBackDoor) {
            text += "2162190414,Back door,000102030405060708090a0b0c0d0e0f,,\n";
        }
        file.write(text);
        file.close();
        return QUrl::fromLocalFile(path);
    }

    static NfcPickerViewModel& activePicker(DeviceTabViewModel& t) {
        t.setTransport(DeviceTabViewModel::nfcTransport());
        NfcPickerViewModel& picker = *t.nfcPicker();
        picker.setActive(true);
        EXPECT_TRUE(waitFor([&] { return picker.readers()->count() >= 1; }, readWait));
        return picker;
    }

    // Places the STICKER on the reader of a choosing NFC tab and waits until its tab is ready.
    bool openSticker(std::uint32_t serial = frontDoor) {
        NfcPickerViewModel& picker = activePicker(tab());
        m_api->setTag(picc, makeSticker(serial));
        const bool ok = waitFor(
            [&] {
                return !tab().choosing() &&
                       tab().sticker()->state() == StickerTabViewModel::Ready &&
                       (tab().sticker()->canRun() || tab().sticker()->unknownDevice());
            },
            readWait);
        picker.setActive(false);
        return ok;
    }

    // Plan 0042 step 5: the STICKER on the reader, its tab on the Configuration page and the
    // configuration read (automatically once the keys were handed over).
    StickerConfigViewModel* openConfig() {
        EXPECT_TRUE(useKeys(writeKeys()));
        NfcPickerViewModel& picker = activePicker(tab());
        m_sticker = makeSticker(frontDoor);
        m_api->setTag(picc, m_sticker);
        EXPECT_TRUE(
            waitFor([&] { return !tab().choosing() && tab().sticker()->canRun(); }, readWait));
        picker.setActive(false);
        auto* config = qobject_cast<StickerConfigViewModel*>(
            tab().pageViewModel(QString::fromLatin1(StickerConfigViewModel::pageId)));
        EXPECT_NE(config, nullptr);
        if (config == nullptr) {
            return nullptr;
        }
        EXPECT_TRUE(waitFor([&] { return config->hasForm() && !config->reading(); }, readWait));
        tab().setCurrentPage(QString::fromLatin1(StickerConfigViewModel::pageId));
        EXPECT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
        return config;
    }

    static void setText(StickerConfigSectionModel* section, const char* key, const QString& text) {
        const int row = section->rowOf(QString::fromLatin1(key));
        ASSERT_GE(row, 0) << key;
        section->setValue(row, text);
    }
    static QVariant role(StickerConfigSectionModel* section, const char* key, int role) {
        return section->data(section->index(section->rowOf(QString::fromLatin1(key))), role);
    }

    bool startAlarm(const QVariantMap& arguments) {
        return app().launcher()->start(QStringLiteral("sticker-alarm"), -1, arguments);
    }
    StickerAlarmWizard* alarmWizard() {
        return qobject_cast<StickerAlarmWizard*>(tab().wizard()->wizard());
    }
    // Runs the open alarm wizard through its steps with a temperature band.
    void finishTemperatureAlarm(const QString& low, const QString& high) {
        StickerAlarmWizard* wizard = alarmWizard();
        ASSERT_NE(wizard, nullptr);
        tab().wizard()->primary(); // Sensor -> Value
        tab().wizard()->primary(); // Value -> Condition
        ASSERT_EQ(wizard->step(), StickerAlarmWizard::Step::Condition);
        wizard->setLowText(low);
        wizard->setHighText(high);
        wizard->setDwellText(QStringLiteral("60"));
        tab().wizard()->primary(); // Finish
    }

    FakePcscApi& api() { return *m_api; }
    // The STICKER placed by openConfig().
    FakeSt25dv& sticker() { return *m_sticker; }

private:
    std::shared_ptr<FakePcscApi> m_api;
    std::unique_ptr<AppViewModel> m_app;
    std::shared_ptr<FakeSt25dv> m_sticker;
};

TEST_F(StickerGuiTest, PickerListsTheReadersWithoutTheSamSlotAndPreselectsTheOnlyOne) {
    NfcPickerViewModel& picker = activePicker(tab());
    EXPECT_TRUE(waitFor([&] { return picker.scanned(); }));
    ASSERT_EQ(picker.readers()->count(), 1);
    const QModelIndex row = picker.readers()->index(0);
    EXPECT_EQ(picker.readers()->data(row, NfcReaderListModel::NameRole).toString().toStdString(),
              picc);
    EXPECT_FALSE(picker.readers()->data(row, NfcReaderListModel::TagPresentRole).toBool());
    EXPECT_EQ(picker.selectedRow(), 0);
    EXPECT_EQ(picker.statusText(), QStringLiteral("Place the STICKER on the reader."));
    EXPECT_FALSE(picker.serviceError().valid());
}

TEST_F(StickerGuiTest, NoReaderShowsTheEmptyStateAndMissingPcscItsError) {
    api().removeReader(picc);
    api().removeReader(sam);
    NfcPickerViewModel& picker = *tab().nfcPicker();
    tab().setTransport(DeviceTabViewModel::nfcTransport());
    picker.setActive(true);
    EXPECT_TRUE(waitFor([&] { return picker.scanned(); }, readWait));
    EXPECT_EQ(picker.readers()->count(), 0);
    EXPECT_EQ(picker.selectedRow(), -1);
    EXPECT_FALSE(picker.serviceError().valid());
}

TEST_F(StickerGuiTest, MissingPcscServiceIsShownAsTheError) {
    AppViewModel& application = app(hwio::ErrorCode::DependencyPcscNotFound);
    DeviceTabViewModel& t = *application.currentTabViewModel();
    t.setTransport(DeviceTabViewModel::nfcTransport());
    t.nfcPicker()->setActive(true);
    EXPECT_TRUE(waitFor([&] { return t.nfcPicker()->serviceError().valid(); }));
    EXPECT_EQ(t.nfcPicker()->serviceError().code(), QStringLiteral("dependency.pcsc_not_found"));
    EXPECT_TRUE(t.nfcPicker()->scanned());
}

TEST_F(StickerGuiTest, PlacingAStickerOpensItsTabWithTheStickerPages) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    DeviceTabViewModel& t = tab();
    EXPECT_TRUE(t.isNfc());
    EXPECT_EQ(t.state(), DeviceTabViewModel::Connected);
    EXPECT_EQ(t.title(), QStringLiteral("STICKER · Front door"));
    EXPECT_EQ(t.currentPage(), QString::fromLatin1(StickerInfoViewModel::pageId));
    EXPECT_TRUE(t.pageAvailable(QStringLiteral("sticker-commands")));
    EXPECT_FALSE(t.pageAvailable(QStringLiteral("console")));
    EXPECT_FALSE(t.pageAvailable(QStringLiteral("flash")));
    t.setCurrentPage(QStringLiteral("console"));
    EXPECT_EQ(t.currentPage(), QString::fromLatin1(StickerInfoViewModel::pageId)); // refused
    EXPECT_EQ(t.session(), nullptr);
    EXPECT_EQ(t.consoleSession(), nullptr);
    EXPECT_EQ(t.sticker()->statusText(), QStringLiteral("On the reader"));
    EXPECT_EQ(t.sticker()->firmware(), QStringLiteral("2.0.0"));

    // Info: get_info and the radio state are read once the keys were handed over.
    auto* info =
        qobject_cast<StickerInfoViewModel*>(t.pageViewModel(QStringLiteral("sticker-info")));
    ASSERT_NE(info, nullptr);
    EXPECT_TRUE(
        waitFor([&] { return info->hasInfo() && info->hasRadio() && !info->reading(); }, readWait));
    QStringList labels;
    for (const QVariant& row : info->headerRows()) {
        labels.append(row.toMap().value(QStringLiteral("label")).toString());
    }
    EXPECT_TRUE(labels.contains(QStringLiteral("Serial number")));
    EXPECT_TRUE(labels.contains(QStringLiteral("Claim")));
    EXPECT_TRUE(labels.contains(QStringLiteral("Last fault")));
    EXPECT_FALSE(info->radioRows().isEmpty());
    info->measureNow();
    EXPECT_TRUE(
        waitFor([&] { return !info->measuring() && !info->sensorRows().isEmpty(); }, readWait));
    EXPECT_FALSE(info->error().valid()) << info->error().message().toStdString();

    // The picker of another tab shows the reader as used by this tab.
    app().newTab();
    NfcPickerViewModel& other = activePicker(tab());
    EXPECT_TRUE(waitFor([&] {
        return other.readers()->count() == 1 &&
               other.readers()
                       ->data(other.readers()->index(0), NfcReaderListModel::InUseTabRole)
                       .toInt() == 1;
    }));
    EXPECT_EQ(other.selectedRow(), -1);
}

TEST_F(StickerGuiTest, AStickerWithoutAKeyShowsTheUnknownDeviceViewUntilItsKeyIsSaved) {
    ASSERT_TRUE(openSticker());
    StickerTabViewModel& sticker = *tab().sticker();
    EXPECT_TRUE(sticker.unknownDevice());
    EXPECT_FALSE(sticker.canRun());
    EXPECT_EQ(tab().title(), QStringLiteral("STICKER · 2162190413"));
    EXPECT_TRUE(
        waitFor([&] { return sticker.claimInfo().value(QStringLiteral("available")).toBool(); }));
    EXPECT_FALSE(sticker.claimInfo().value(QStringLiteral("token")).toString().isEmpty());

    // Keys added meanwhile (an import; here the test key file): looked up again.
    ASSERT_TRUE(useKeys(writeKeys()));
    EXPECT_TRUE(waitFor([&] { return sticker.canRun(); }, readWait));
    EXPECT_FALSE(sticker.unknownDevice());
    EXPECT_EQ(sticker.name(), QStringLiteral("Front door"));
}

TEST_F(StickerGuiTest, TheTagLeavingKeepsTheDataAndTheSameStickerContinues) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    auto* info =
        qobject_cast<StickerInfoViewModel*>(tab().pageViewModel(QStringLiteral("sticker-info")));
    ASSERT_TRUE(waitFor([&] { return info->hasInfo() && !info->reading(); }, readWait));
    StickerTabViewModel& sticker = *tab().sticker();

    api().setTag(picc, nullptr);
    EXPECT_TRUE(waitFor([&] { return sticker.state() == StickerTabViewModel::Absent; }, readWait));
    EXPECT_EQ(sticker.statusText(),
              QStringLiteral("Not on the reader — place it back to continue"));
    EXPECT_FALSE(sticker.canRun());
    EXPECT_TRUE(info->hasInfo()); // the last read data stays
    EXPECT_FALSE(info->canRead());
    EXPECT_EQ(tab().state(), DeviceTabViewModel::Disconnected);

    api().setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(
        waitFor([&] { return sticker.state() == StickerTabViewModel::Ready && sticker.canRun(); },
                readWait));
    EXPECT_EQ(app().tabs()->count(), 1);
}

TEST_F(StickerGuiTest, ASecondStickerOpensAnotherTabAndTheFirstComesBackToItsOwn) {
    ASSERT_TRUE(useKeys(writeKeys(true)));
    ASSERT_TRUE(openSticker());
    DeviceTabViewModel* first = &tab();
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return first->sticker()->state() == StickerTabViewModel::Absent; },
                        readWait));

    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return app().tabs()->count() == 2; }, readWait));
    DeviceTabViewModel* second = app().tabs()->at(1);
    EXPECT_TRUE(waitFor([&] { return second->sticker()->canRun(); }, readWait));
    EXPECT_EQ(second->sticker()->serial(), std::optional<std::uint32_t>(backDoor));
    EXPECT_EQ(app().currentTabViewModel(), second);
    EXPECT_EQ(first->sticker()->state(), StickerTabViewModel::Absent);
    EXPECT_FALSE(first->sticker()->hasSession());

    // The first STICKER again: its tab gets the session (no third tab).
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return second->sticker()->state() == StickerTabViewModel::Absent; },
                        readWait));
    api().setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(waitFor([&] { return first->sticker()->canRun(); }, readWait));
    EXPECT_EQ(app().tabs()->count(), 2);
    EXPECT_EQ(app().currentTabViewModel(), first);
    EXPECT_FALSE(second->sticker()->hasSession());
}

TEST_F(StickerGuiTest, CommandsAreGroupedAndTheDestructiveOnesCarryTheirConsequence) {
    const QVariantList groups = StickerCommandsViewModel::groups();
    ASSERT_EQ(groups.size(), 3);
    const auto ids = [&groups](int group) {
        QStringList list;
        for (const QVariant& command :
             groups.at(group).toMap().value(QStringLiteral("commands")).toList()) {
            list.append(command.toMap().value(QStringLiteral("id")).toString());
        }
        return list;
    };
    EXPECT_EQ(ids(0), (QStringList{QStringLiteral("sync-time"), QStringLiteral("sample"),
                                   QStringLiteral("lrw-join"), QStringLiteral("buzzer")}));
    EXPECT_EQ(ids(1),
              (QStringList{QStringLiteral("save"), QStringLiteral("reboot"),
                           QStringLiteral("reset-counters"), QStringLiteral("calibration")}));
    EXPECT_EQ(ids(2), (QStringList{QStringLiteral("device-reset"), QStringLiteral("lrw-reset"),
                                   QStringLiteral("factory-reset")}));
    for (const char* id : {"save", "reboot", "reset-counters", "calibration", "device-reset",
                           "lrw-reset", "factory-reset"}) {
        EXPECT_TRUE(StickerCommandsViewModel::isDestructive(QString::fromLatin1(id))) << id;
        EXPECT_FALSE(StickerCommandsViewModel::consequence(QString::fromLatin1(id)).isEmpty())
            << id;
    }
    for (const char* id : {"sync-time", "sample", "lrw-join", "buzzer"}) {
        EXPECT_FALSE(StickerCommandsViewModel::isDestructive(QString::fromLatin1(id))) << id;
    }
    EXPECT_EQ(StickerCommandsViewModel::consequence(QStringLiteral("lrw-reset")),
              QStringLiteral("The STICKER restarts and loses its LoRaWAN session."));
}

TEST_F(StickerGuiTest, ARebootShowsTheRebootWindowAndTheTabIsBusyUntilTheStickerIsBack) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    auto* commands = qobject_cast<StickerCommandsViewModel*>(
        tab().pageViewModel(QStringLiteral("sticker-commands")));
    ASSERT_NE(commands, nullptr);
    ASSERT_TRUE(waitFor([&] { return commands->canRun(); }, readWait));

    QSet<QString> progress;
    QObject::connect(commands, &StickerCommandsViewModel::changed, commands,
                     [&] { progress.insert(commands->progressText()); });
    ASSERT_TRUE(commands->run(QStringLiteral("reboot")));
    EXPECT_TRUE(tab().isBusy());
    EXPECT_FALSE(commands->canRun());
    EXPECT_TRUE(waitFor([&] { return commands->runningId().isEmpty(); }, 60s));
    const QVariantMap result = commands->results().value(QStringLiteral("reboot")).toMap();
    EXPECT_TRUE(result.value(QStringLiteral("ok")).toBool())
        << result.value(QStringLiteral("text")).toString().toStdString();
    EXPECT_TRUE(progress.contains(StickerTabViewModel::rebootWaitText()));
    EXPECT_FALSE(tab().isBusy());

    // A plain command answers inline.
    ASSERT_TRUE(waitFor([&] { return commands->canRun(); }, readWait));
    ASSERT_TRUE(commands->run(QStringLiteral("sync-time")));
    EXPECT_TRUE(waitFor([&] { return commands->runningId().isEmpty(); }, readWait));
    EXPECT_TRUE(commands->results()
                    .value(QStringLiteral("sync-time"))
                    .toMap()
                    .value(QStringLiteral("text"))
                    .toString()
                    .startsWith(QStringLiteral("Clock set to ")));
}

TEST_F(StickerGuiTest, CancelInTheRebootWindowClosesTheSession) {
    ASSERT_TRUE(useKeys(writeKeys()));
    NfcPickerViewModel& picker = activePicker(tab());
    api().setTag(picc, makeSticker(frontDoor, 100000)); // never back within the test
    ASSERT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
    picker.setActive(false);
    auto* commands = qobject_cast<StickerCommandsViewModel*>(
        tab().pageViewModel(QStringLiteral("sticker-commands")));
    ASSERT_TRUE(waitFor([&] { return commands->canRun(); }, readWait));
    ASSERT_TRUE(commands->run(QStringLiteral("reboot")));
    ASSERT_TRUE(waitFor([&] { return tab().sticker()->rebootWait(); }, readWait));
    EXPECT_EQ(commands->progressText(), StickerTabViewModel::rebootWaitText());

    QElapsedTimer timer;
    timer.start();
    commands->cancel();
    // Plan 0041 note 2026-12-01: the cancel does not block the GUI thread (it used to wait up to
    // 5 s in StickerSession::close()); the command ends with `cancelled` at once.
    EXPECT_LT(timer.elapsed(), 500);
    EXPECT_TRUE(commands->runningId().isEmpty());
    EXPECT_FALSE(commands->results()
                     .value(QStringLiteral("reboot"))
                     .toMap()
                     .value(QStringLiteral("ok"))
                     .toBool());
    EXPECT_EQ(tab().sticker()->state(), StickerTabViewModel::Stopped);
    EXPECT_FALSE(tab().isBusy());

    // [Read again] on the Info page opens a new session on the same reader.
    auto* info =
        qobject_cast<StickerInfoViewModel*>(tab().pageViewModel(QStringLiteral("sticker-info")));
    // [Read again] waits until the stopped session's worker has ended (it holds the reader).
    EXPECT_TRUE(waitFor([&] { return !tab().sticker()->stopping(); }));
    EXPECT_TRUE(info->canRead());
    EXPECT_FALSE(info->canMeasure());
    api().setTag(picc, makeSticker(frontDoor));
    info->readAgain();
    EXPECT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
}

TEST_F(StickerGuiTest, AReaderWithoutFieldRecoveryAsksToLiftAndReplaceTheSticker) {
    // ACR1581 (ADR-0412): the field is never switched; a simulated user lifts the STICKER and
    // places it back 300 ms after the card is released.
    api().removeReader(picc);
    api().removeReader(sam);
    api().addReader(acr1581);
    api().setRfKillsReader(acr1581, true);
    api().setUserReplaces(acr1581, 300ms);
    ASSERT_TRUE(useKeys(writeKeys()));
    NfcPickerViewModel& picker = activePicker(tab());
    api().setTag(acr1581, makeSticker(frontDoor, 20));
    ASSERT_TRUE(waitFor([&] { return !tab().choosing() && tab().sticker()->canRun(); }, readWait));
    picker.setActive(false);
    auto* commands = qobject_cast<StickerCommandsViewModel*>(
        tab().pageViewModel(QStringLiteral("sticker-commands")));
    ASSERT_TRUE(waitFor([&] { return commands->canRun(); }, readWait));

    QSet<QString> status;
    QSet<QString> progress;
    QObject::connect(tab().sticker(), &StickerTabViewModel::changed, commands,
                     [&] { status.insert(tab().sticker()->statusText()); });
    QObject::connect(commands, &StickerCommandsViewModel::changed, commands,
                     [&] { progress.insert(commands->progressText()); });
    ASSERT_TRUE(commands->run(QStringLiteral("reboot")));
    EXPECT_TRUE(waitFor([&] { return commands->runningId().isEmpty(); }, 60s));
    EXPECT_TRUE(status.contains(QStringLiteral("Lift the STICKER and place it back.")));
    EXPECT_TRUE(progress.contains(QStringLiteral("Lift the STICKER and place it back.")));
    EXPECT_EQ(api().rfObjectCount(), 0);
}

TEST_F(StickerGuiTest, SettingsShowTheSavedStickersAndHaveNoKeyFileSetting) {
    AppViewModel& application = app();
    const hwio::gui::SettingsSectionDescriptor* section =
        application.pageRegistry().findSettingsSection(QStringLiteral("sticker"));
    ASSERT_NE(section, nullptr);
    EXPECT_EQ(section->minimumMode, hwio::gui::UiMode::Basic);
    // Plan 0068: the key file is gone (ADR-0468).
    EXPECT_FALSE(application.settingsStore()->isRegistered(QStringLiteral("sticker/keysFile")));
    EXPECT_FALSE(
        application.settingsStore()->isRegistered(QStringLiteral("sticker/advancedTools")));

    hwio::gui::StickerDatabaseService& stickers = *application.stickers();
    stickers.refresh();
    ASSERT_TRUE(waitFor([&] { return !stickers.statusText().isEmpty(); }, readWait));
    EXPECT_EQ(stickers.statusText(), QStringLiteral("Saved STICKERs: 0 (with a key: 0)"));
    EXPECT_TRUE(stickers.lessProtected()); // the test's fake keychain reports none
    EXPECT_TRUE(stickers.protectionText().contains(QStringLiteral("less protected")));
    EXPECT_TRUE(stickers.notice().isEmpty());
}

// D23, ADR-0466: every STICKER read is recorded, also one without a key.
TEST_F(StickerGuiTest, AReadIsRecordedAlsoWithoutAKey) {
    ASSERT_TRUE(openSticker());
    StickerTabViewModel& sticker = *tab().sticker();
    EXPECT_TRUE(sticker.unknownDevice());
    EXPECT_EQ(sticker.statusText(), QStringLiteral("No key of this STICKER is saved"));
    hwio::gui::StickerDatabaseService& stickers = *app().stickers();
    ASSERT_TRUE(waitFor([&] { return stickers.pendingCount() == 0; }, readWait));
    stickers.refresh();
    EXPECT_TRUE(waitFor(
        [&] {
            return stickers.statusText() == QStringLiteral("Saved STICKERs: 1 (with a key: 0)");
        },
        readWait))
        << stickers.statusText().toStdString();
}

// Plan 0068 D22: a key file of plan 0042 still in the settings is imported once at the start.
TEST_F(StickerGuiTest, AConfiguredKeyFileIsImportedOnceWithANotice) {
    const QUrl keys = writeKeys(true);
    {
        auto settings = hwio::Settings::openFile(settingsFile());
        ASSERT_TRUE(settings);
        ASSERT_TRUE(settings->set(
            hwio::SettingKey<std::filesystem::path>{.path = "sticker/keysFile", .defaultValue = {}},
            std::filesystem::path(keys.toLocalFile().toStdU16String())));
        ASSERT_TRUE(settings->sync());
    }
    hwio::gui::StickerDatabaseService& stickers = *app().stickers();
    ASSERT_TRUE(waitFor([&] { return !stickers.notice().isEmpty(); }, readWait));
    EXPECT_TRUE(stickers.notice().contains(QStringLiteral("STICKERs imported: 2")))
        << stickers.notice().toStdString();
    EXPECT_TRUE(stickers.notice().contains(QStringLiteral("The file was not changed.")));
    EXPECT_TRUE(waitFor(
        [&] { return app().toasts().join(QLatin1Char('\n')).contains(QStringLiteral("imported")); },
        readWait));
    // The setting is removed (said once); the file is untouched.
    auto settings = hwio::Settings::openFile(settingsFile());
    ASSERT_TRUE(settings);
    EXPECT_TRUE(settings
                    ->get(hwio::SettingKey<std::filesystem::path>{.path = "sticker/keysFile",
                                                                  .defaultValue = {}})
                    .empty());
    // The STICKER is known from the database now.
    ASSERT_TRUE(openSticker());
    EXPECT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
    EXPECT_EQ(tab().sticker()->name(), QStringLiteral("Front door"));
    stickers.dismissNotice();
    EXPECT_TRUE(stickers.notice().isEmpty());
}

// No key, name or tag of the database is ever a property QML can read.
TEST_F(StickerGuiTest, NoKeyIsAPropertyOfTheDatabaseService) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    ASSERT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
    hwio::gui::StickerDatabaseService& stickers = *app().stickers();
    stickers.refresh();
    ASSERT_TRUE(waitFor([&] { return !stickers.statusText().isEmpty(); }, readWait));
    const QMetaObject* meta = stickers.metaObject();
    for (int i = meta->propertyOffset(); i < meta->propertyCount(); ++i) {
        const QString value = meta->property(i).read(&stickers).toString();
        EXPECT_FALSE(
            value.contains(QStringLiteral("000102030405060708090a0b0c0d0e0f"), Qt::CaseInsensitive))
            << meta->property(i).name();
    }
}

TEST_F(StickerGuiTest, PagesAreFilteredByTransportAndNewTabsOpenInTheLastTransport) {
    const PageRegistry& pages = app().pageRegistry();
    const hwio::gui::PageDescriptor* console = pages.find(QStringLiteral("console"));
    const hwio::gui::PageDescriptor* info = pages.find(QStringLiteral("sticker-info"));
    ASSERT_NE(console, nullptr);
    ASSERT_NE(info, nullptr);
    EXPECT_TRUE(PageRegistry::availableFor(*console, QStringLiteral("jlink")));
    EXPECT_TRUE(PageRegistry::availableFor(*console, QStringLiteral("ble")));
    EXPECT_FALSE(PageRegistry::availableFor(*console, QStringLiteral("nfc")));
    EXPECT_TRUE(PageRegistry::availableFor(*info, QStringLiteral("nfc")));
    EXPECT_FALSE(PageRegistry::availableFor(*info, QStringLiteral("jlink")));

    tab().setTransport(DeviceTabViewModel::nfcTransport());
    EXPECT_EQ(app().settingsStore()->value(QStringLiteral("ui/lastTransport")).toString(),
              QStringLiteral("nfc"));
    app().newTab();
    EXPECT_TRUE(tab().isNfc());
    EXPECT_TRUE(tab().choosing());
}

// ---- plan 0042 step 5: the Configuration page and the alarm wizard ---------------------------

// Every on-wire, NFC-readable setting is in exactly one section, has its own model (history
// channels, alarm rules) or is excluded on purpose (not writable over NFC).
TEST(StickerConfigSections, EverySettingHasOnePlace) {
    std::set<std::string_view> names;
    for (const hwio::sticker::Setting& setting : hwio::sticker::settings()) {
        if (!setting.group || !setting.onWire || !setting.nfcReadable) {
            continue;
        }
        const bool own = setting.name == "history_channels" ||
                         (setting.group == hwio::sticker::proto::ConfigGroup::Alarms &&
                          hwio::sticker::formats::alarmRuleIndex(setting.field).has_value());
        const bool section =
            StickerConfigViewModel::sectionOf(setting) != StickerConfigSection::None;
        const bool excluded = StickerConfigViewModel::excluded(setting);
        EXPECT_EQ(static_cast<int>(own) + static_cast<int>(section) + static_cast<int>(excluded), 1)
            << setting.name;
        EXPECT_TRUE(!excluded || !setting.nfcWritable) << setting.name;
        EXPECT_TRUE(!setting.secret ||
                    StickerConfigViewModel::sectionOf(setting) == StickerConfigSection::Keys)
            << setting.name;
        names.insert(setting.name);
    }
    EXPECT_EQ(names.size(), 70U); // 75 settings minus the 5 root identity fields
}

TEST_F(StickerGuiTest, ConfigFormTracksChangesValidationAndFrames) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    EXPECT_FALSE(config->hasChanges());
    EXPECT_EQ(config->changesText(), QStringLiteral("No changes"));
    EXPECT_EQ(config->framesNeeded(), 0);
    EXPECT_FALSE(config->canSave());
    EXPECT_EQ(config->measurement()->title(), QStringLiteral("Measurement & reporting"));
    StickerConfigSectionModel* m = config->measurement();
    EXPECT_EQ(role(m, "interval_report", StickerConfigSectionModel::ValueRole).toString(),
              QStringLiteral("900"));
    EXPECT_EQ(role(m, "interval_report", StickerConfigSectionModel::LabelRole).toString(),
              QStringLiteral("Report interval"));
    EXPECT_EQ(role(m, "interval_report", StickerConfigSectionModel::EditorRole).toString(),
              QStringLiteral("number"));

    // Out of the schema range: invalid, blocks save, nothing to write.
    setText(m, "interval_report", QStringLiteral("30"));
    EXPECT_FALSE(role(m, "interval_report", StickerConfigSectionModel::ValidRole).toBool());
    EXPECT_EQ(role(m, "interval_report", StickerConfigSectionModel::ErrorRole).toString(),
              QStringLiteral("Enter a whole number from 60 to 86400."));
    EXPECT_TRUE(role(m, "interval_report", StickerConfigSectionModel::ChangedRole).toBool());
    EXPECT_FALSE(config->valid());
    EXPECT_FALSE(config->canSave());
    EXPECT_EQ(config->changedCount(), 1);

    setText(m, "interval_report", QStringLiteral("1800"));
    EXPECT_TRUE(config->valid());
    EXPECT_TRUE(role(m, "interval_report", StickerConfigSectionModel::ChangedRole).toBool());
    EXPECT_EQ(role(m, "interval_report", StickerConfigSectionModel::ReadValueRole).toString(),
              QStringLiteral("900 s"));
    EXPECT_EQ(role(m, "interval_sample", StickerConfigSectionModel::ChangedRole).toBool(), false);
    // An enum and a bool.
    StickerConfigSectionModel* l = config->lorawan();
    l->setValue(l->rowOf(QStringLiteral("lrw_region")), 1); // US915
    l->setValue(l->rowOf(QStringLiteral("lrw_adr")), false);
    EXPECT_EQ(role(l, "lrw_region", StickerConfigSectionModel::ReadValueRole).toString(),
              QStringLiteral("EU868"));
    EXPECT_EQ(config->changedCount(), 3);
    EXPECT_EQ(config->changesText(), QStringLiteral("Changed settings: 3"));
    EXPECT_TRUE(config->canSave());
    EXPECT_EQ(config->framesNeeded(), 1);
    EXPECT_EQ(config->framesText(), QStringLiteral("NFC messages to write: 1"));
    // Only the changed fields are written.
    const hwio::sticker::proto::ConfigValues pending = config->pendingChanges();
    EXPECT_EQ(pending.fieldCount(), 3U);
    EXPECT_NE(pending.find(hwio::sticker::proto::ConfigGroup::Application, 3), nullptr);

    // Setting a field back to its read value is no change.
    setText(m, "interval_report", QStringLiteral("900"));
    EXPECT_EQ(config->changedCount(), 2);

    // Revert asks (the guard), Discard reverts.
    QSignalSpy asked(config, &StickerConfigViewModel::discardConfirmationNeeded);
    config->revert();
    ASSERT_EQ(asked.count(), 1);
    EXPECT_EQ(asked.at(0).at(0).toString(), QStringLiteral("revert"));
    EXPECT_TRUE(config->hasChanges()); // Stay: nothing happens
    config->confirmDiscard(QStringLiteral("revert"));
    EXPECT_FALSE(config->hasChanges());
    EXPECT_EQ(role(l, "lrw_region", StickerConfigSectionModel::ValueRole).toInt(), 0);
}

TEST_F(StickerGuiTest, ConfigKeysAreMaskedUntilShownAndErrorsDoNotEchoThem) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    StickerConfigSectionModel* keys = config->keys();
    const QString mask = role(keys, "lrw_nwkkey", StickerConfigSectionModel::ValueRole).toString();
    EXPECT_FALSE(mask.contains(QStringLiteral("2b7e")));
    EXPECT_FALSE(role(keys, "lrw_nwkkey", StickerConfigSectionModel::ReadValueRole)
                     .toString()
                     .contains(QStringLiteral("2b7e")));
    EXPECT_TRUE(role(keys, "lrw_nwkkey", StickerConfigSectionModel::SecretRole).toBool());
    EXPECT_FALSE(role(keys, "lrw_nwkkey", StickerConfigSectionModel::RevealedRole).toBool());
    // A masked key is not edited.
    setText(keys, "lrw_nwkkey", QStringLiteral("00"));
    EXPECT_FALSE(config->hasChanges());
    // JoinEUI is not a secret.
    EXPECT_EQ(role(keys, "lrw_joineui", StickerConfigSectionModel::ValueRole).toString(),
              QStringLiteral("70b3d57ed0000000"));

    keys->reveal(keys->rowOf(QStringLiteral("lrw_nwkkey")), true);
    EXPECT_EQ(role(keys, "lrw_nwkkey", StickerConfigSectionModel::ValueRole).toString(),
              QStringLiteral("2b7e151628aed2a6abf7158809cf4f3c"));
    setText(keys, "lrw_nwkkey", QStringLiteral("2b7e151628aed2a6abf71588ZZ"));
    const QString error = role(keys, "lrw_nwkkey", StickerConfigSectionModel::ErrorRole).toString();
    EXPECT_EQ(error, QStringLiteral("Enter exactly 32 hexadecimal digits."));
    EXPECT_FALSE(error.contains(QStringLiteral("2b7e")));
    keys->reveal(keys->rowOf(QStringLiteral("lrw_nwkkey")), false);
    EXPECT_FALSE(role(keys, "lrw_nwkkey", StickerConfigSectionModel::ValueRole)
                     .toString()
                     .contains(QStringLiteral("2b7e")));
}

TEST_F(StickerGuiTest, ConfigSaveWritesOnlyTheChangedFieldsWithSaveOnTheLastFrame) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    setText(config->measurement(), "interval_report", QStringLiteral("1800"));
    // Enough alarm rules for a second set_param frame.
    for (std::uint32_t i = 1; i <= 12; ++i) {
        ASSERT_TRUE(
            config->setAlarm(i, hwio::sticker::formats::AlarmRule{.slot = 0,
                                                                  .channel = 0,
                                                                  .sensorType = 1,
                                                                  .enabled = true,
                                                                  .fromState = 0,
                                                                  .toState = 1,
                                                                  .lo = static_cast<float>(i),
                                                                  .hi = 40,
                                                                  .dwell = 0}));
    }
    const hwio::sticker::proto::ConfigValues pending = config->pendingChanges();
    EXPECT_EQ(pending.fieldCount(), 13U);
    const int frames = config->framesNeeded();
    EXPECT_GE(frames, 2);
    const auto split = hwio::sticker::splitSetParam(pending, true, false);
    ASSERT_EQ(static_cast<int>(split.size()), frames);
    for (std::size_t i = 0; i < split.size(); ++i) {
        EXPECT_EQ(split.at(i).save.value_or(false), i + 1 == split.size());
    }
    const auto before = sticker().executed();
    ASSERT_TRUE(config->canSave());
    config->save();
    EXPECT_TRUE(config->saving());
    EXPECT_TRUE(tab().isBusy());
    EXPECT_TRUE(waitFor([&] { return !config->saving(); }, 60s));
    EXPECT_FALSE(config->error().valid()) << config->error().message().toStdString();
    EXPECT_FALSE(tab().isBusy());
    const auto after = sticker().executed();
    const auto setParams = std::count(after.begin() + static_cast<std::ptrdiff_t>(before.size()),
                                      after.end(), std::string("set_param"));
    EXPECT_EQ(setParams, frames);
    EXPECT_EQ(sticker().restarts(), 1);
    const hwio::sticker::proto::ConfigValues persisted = sticker().persistedConfig();
    const auto* report = persisted.find(hwio::sticker::proto::ConfigGroup::Application, 3);
    ASSERT_NE(report, nullptr);
    ASSERT_NE(std::get_if<std::uint32_t>(report), nullptr);
    EXPECT_EQ(*std::get_if<std::uint32_t>(report), 1800U);
    EXPECT_FALSE(config->hasChanges());
    EXPECT_EQ(config->statusText(),
              QStringLiteral("Saved. The STICKER restarted with the new configuration."));
    // The form is read again after the restart.
    EXPECT_TRUE(waitFor([&] { return !config->reading() && tab().sticker()->canRun(); }, readWait));
    EXPECT_FALSE(config->hasChanges());
    EXPECT_TRUE(config->alarm(12).has_value());
}

TEST_F(StickerGuiTest, ConfigGuardAsksOnReadPageSwitchAndTabClose) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    QSignalSpy asked(config, &StickerConfigViewModel::discardConfirmationNeeded);
    // Nothing unsaved: Read from device reads without asking.
    config->readFromDevice();
    EXPECT_EQ(asked.count(), 0);
    EXPECT_TRUE(waitFor([&] { return !config->reading() && config->canRead(); }, readWait));

    setText(config->measurement(), "interval_report", QStringLiteral("1800"));
    config->readFromDevice();
    ASSERT_EQ(asked.count(), 1);
    EXPECT_EQ(asked.at(0).at(0).toString(), QStringLiteral("read"));
    EXPECT_FALSE(config->reading()); // Stay

    // A page switch asks; Discard switches.
    tab().setCurrentPage(QStringLiteral("sticker-info"));
    EXPECT_EQ(tab().currentPage(), QString::fromLatin1(StickerConfigViewModel::pageId));
    ASSERT_EQ(asked.count(), 2);
    EXPECT_EQ(asked.at(1).at(0).toString(), QStringLiteral("page:sticker-info"));
    config->confirmDiscard(QStringLiteral("page:sticker-info"));
    EXPECT_EQ(tab().currentPage(), QStringLiteral("sticker-info"));
    EXPECT_FALSE(config->hasChanges());

    // Closing the tab asks; Discard closes it.
    tab().setCurrentPage(QString::fromLatin1(StickerConfigViewModel::pageId));
    setText(config->measurement(), "interval_report", QStringLiteral("1800"));
    QSignalSpy closing(&app(), &AppViewModel::discardConfirmationNeeded);
    DeviceTabViewModel* stickerTab = &tab();
    app().closeTab(app().currentTab());
    ASSERT_EQ(closing.count(), 1);
    EXPECT_EQ(app().tabs()->indexOf(stickerTab), app().currentTab()); // Stay: still there
    app().discardAndCloseTab(stickerTab);
    EXPECT_LT(app().tabs()->indexOf(stickerTab), 0);
}

// Plan 0042 amendment 2026-12-01 point 8: quitting asks (Discard / Stay) while a STICKER tab has
// unsaved configuration changes or an open alarm wizard; switching device tabs and opening
// Settings do not ask; Stay keeps the app and the form; Discard discards and quits.
TEST_F(StickerGuiTest, QuitAsksAboutUnsavedConfigurationChanges) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    QSignalSpy asked(&app(), &AppViewModel::quitDiscardConfirmationNeeded);
    QSignalSpy busyAsked(&app(), &AppViewModel::quitConfirmationNeeded);
    QSignalSpy quit(&app(), &AppViewModel::quitRequested);
    QSignalSpy tabAsked(&app(), &AppViewModel::discardConfirmationNeeded);
    QSignalSpy pageAsked(config, &StickerConfigViewModel::discardConfirmationNeeded);

    // Nothing unsaved: quitting does not ask.
    EXPECT_TRUE(app().canQuit());
    EXPECT_EQ(asked.count(), 0);

    setText(config->measurement(), "interval_report", QStringLiteral("1800"));
    ASSERT_TRUE(config->hasChanges());
    EXPECT_FALSE(app().canQuit());
    ASSERT_EQ(asked.count(), 1);
    EXPECT_EQ(asked.at(0).at(0).toString(), config->unsavedText());
    EXPECT_EQ(busyAsked.count(), 0);
    // Stay: nothing pending, the form keeps its change.
    hwio::gui::test::spin(50ms);
    EXPECT_EQ(quit.count(), 0);
    EXPECT_TRUE(config->hasChanges());

    // Switching device tabs and opening Settings do not ask; the form is kept.
    DeviceTabViewModel* stickerTab = &tab();
    ASSERT_NE(app().appendTab(), nullptr);
    app().nextTab();
    EXPECT_NE(&tab(), stickerTab);
    app().openSettings();
    app().closeSettings();
    app().setCurrentTab(app().tabs()->indexOf(stickerTab));
    EXPECT_EQ(&tab(), stickerTab);
    EXPECT_EQ(tabAsked.count(), 0);
    EXPECT_EQ(pageAsked.count(), 0);
    EXPECT_EQ(asked.count(), 1);
    EXPECT_TRUE(config->hasChanges());

    // Discard: the changes are discarded and the app quits.
    app().discardChangesAndQuit();
    EXPECT_EQ(quit.count(), 1);
    EXPECT_FALSE(config->hasChanges());
    EXPECT_TRUE(app().canQuit());

    // An open alarm wizard alone counts; Discard cancels it.
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    EXPECT_FALSE(app().canQuit());
    ASSERT_EQ(asked.count(), 2);
    EXPECT_EQ(asked.at(1).at(0).toString(),
              QStringLiteral("An alarm is being edited and is not in the configuration yet. "
                             "Discard it?"));
    EXPECT_TRUE(tab().wizard()->isOpen()); // Stay
    app().discardChangesAndQuit();
    EXPECT_FALSE(tab().wizard()->isOpen());
    EXPECT_EQ(quit.count(), 2);
}

// Point 8: [Cancel and quit] of a busy STICKER tab still asks about its unsaved changes once the
// operation has ended (the quit is not pending after Stay).
TEST_F(StickerGuiTest, CancelAndQuitStillAsksAboutUnsavedChanges) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    auto* commands = qobject_cast<StickerCommandsViewModel*>(
        tab().pageViewModel(QStringLiteral("sticker-commands")));
    ASSERT_NE(commands, nullptr);
    ASSERT_TRUE(waitFor([&] { return commands->canRun(); }, readWait));
    setText(config->measurement(), "interval_report", QStringLiteral("1800"));
    QSignalSpy asked(&app(), &AppViewModel::quitDiscardConfirmationNeeded);
    QSignalSpy busyAsked(&app(), &AppViewModel::quitConfirmationNeeded);
    QSignalSpy quit(&app(), &AppViewModel::quitRequested);

    ASSERT_TRUE(commands->run(QStringLiteral("reboot")));
    ASSERT_TRUE(tab().isBusy());
    EXPECT_FALSE(app().canQuit());
    EXPECT_EQ(busyAsked.count(), 1);
    EXPECT_EQ(asked.count(), 0);
    app().cancelOperationsAndQuit();
    ASSERT_TRUE(waitFor([&] { return !tab().isBusy(); }, readWait));
    ASSERT_TRUE(waitFor([&] { return asked.count() == 1; }));
    EXPECT_EQ(quit.count(), 0);
    EXPECT_TRUE(config->hasChanges());
    // Stay: a later finish of anything does not quit.
    hwio::gui::test::spin(100ms);
    EXPECT_EQ(quit.count(), 0);
    app().discardChangesAndQuit();
    EXPECT_EQ(quit.count(), 1);
}

TEST_F(StickerGuiTest, ConfigHistoryChannelsAndCoverage) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    EXPECT_TRUE(config->coverageText().isEmpty()); // history off
    StickerConfigSectionModel* h = config->history();
    h->setValue(h->rowOf(QStringLiteral("history_enable")), true);
    config->setHistoryChannel(0x00, true); // temperature
    config->setHistoryChannel(0x01, true); // humidity
    EXPECT_TRUE(config->historyChannelsChanged());
    int checked = 0;
    for (const QVariant& row : config->historyChannels()) {
        checked += row.toMap().value(QStringLiteral("checked")).toBool() ? 1 : 0;
    }
    EXPECT_EQ(checked, 2);
    // 3 B per record at 900 s: 9360 records, about 3 months.
    EXPECT_EQ(config->coverageText(), QStringLiteral("The STICKER keeps about 3 mo of history."));
    EXPECT_EQ(config->coverageDetail(),
              QStringLiteral("3 B per record · 9360 records · 900 s report interval"));
    config->setHistoryChannel(0x01, false);
    EXPECT_EQ(config->coverageDetail(),
              QStringLiteral("2 B per record · 14048 records · 900 s report interval"));
}

TEST_F(StickerGuiTest, AlarmWizardAddsAnAlarmToTheFormOnly) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    ASSERT_EQ(config->firstFreeAlarm(), 1U); // the fake has alarm_0
    const auto before = sticker().executed();
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    EXPECT_TRUE(tab().wizard()->isOpen());
    EXPECT_EQ(tab().wizard()->wizardId(), QStringLiteral("sticker-alarm"));
    EXPECT_EQ(tab().currentPage(), DeviceTabViewModel::wizardPageId());
    EXPECT_TRUE(config->alarmWizardOpen());
    StickerAlarmWizard* wizard = alarmWizard();
    ASSERT_NE(wizard, nullptr);
    EXPECT_EQ(wizard->title(), QStringLiteral("Add alarm"));
    EXPECT_EQ(wizard->plannedSteps().size(), 3U);
    EXPECT_EQ(wizard->step(), StickerAlarmWizard::Step::Sensor);
    EXPECT_FALSE(tab().wizard()->canBack());
    EXPECT_EQ(
        tab().wizard()->embeddedSource().toString(),
        QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/sticker/config/AlarmSensorStep.qml"));
    EXPECT_EQ(wizard->sensorOptions().size(), 1); // no 1-Wire slot typed
    tab().wizard()->primary();
    EXPECT_EQ(wizard->step(), StickerAlarmWizard::Step::Value);
    EXPECT_TRUE(tab().wizard()->canBack());
    EXPECT_EQ(wizard->channel(), 0); // temperature
    EXPECT_EQ(wizard->kind(), QStringLiteral("threshold"));
    tab().wizard()->back();
    EXPECT_EQ(wizard->step(), StickerAlarmWizard::Step::Sensor);
    tab().wizard()->primary();
    tab().wizard()->primary();
    EXPECT_EQ(wizard->step(), StickerAlarmWizard::Step::Condition);

    // Validation: limits needed, an inverted band blocks, the hold time is bounded.
    tab().wizard()->primary();
    EXPECT_EQ(wizard->errorText(), QStringLiteral("Enter the lower and upper limit (a number)."));
    wizard->setLowText(QStringLiteral("30"));
    wizard->setHighText(QStringLiteral("10"));
    EXPECT_FALSE(tab().wizard()->canPrimary());
    wizard->setLowText(QStringLiteral("-5,5"));
    wizard->setHighText(QStringLiteral("30"));
    wizard->setDwellText(QStringLiteral("4000"));
    tab().wizard()->primary();
    EXPECT_EQ(wizard->errorText(), QStringLiteral("Enter a hold time between 0 and 3600 s."));
    EXPECT_TRUE(tab().wizard()->isOpen());
    wizard->setDwellText(QStringLiteral("60"));
    tab().wizard()->primary(); // Finish
    EXPECT_FALSE(tab().wizard()->isOpen());
    const auto added = config->alarm(1);
    ASSERT_TRUE(added.has_value());
    const auto rule = added.value_or(hwio::sticker::formats::AlarmRule{});
    EXPECT_EQ(rule.lo, -5.5F);
    EXPECT_EQ(rule.hi, 30.0F);
    EXPECT_EQ(rule.dwell, 60.0F);
    EXPECT_EQ(rule.sensorType, 1U);
    EXPECT_TRUE(config->hasChanges());
    EXPECT_TRUE(config->alarmChanged(1));
    EXPECT_EQ(tab().currentPage(), QString::fromLatin1(StickerConfigViewModel::pageId));
    // Nothing was sent.
    EXPECT_EQ(sticker().executed(), before);

    // The same alarm again is refused.
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    finishTemperatureAlarm(QStringLiteral("-5.5"), QStringLiteral("30"));
    ASSERT_NE(alarmWizard(), nullptr);
    EXPECT_EQ(alarmWizard()->errorText(),
              QStringLiteral("An identical alarm exists already. Change it or cancel."));
    // Cancel changes nothing.
    const hwio::sticker::proto::ConfigValues form = config->pendingChanges();
    tab().wizard()->cancel();
    EXPECT_FALSE(tab().wizard()->isOpen());
    EXPECT_EQ(config->pendingChanges(), form);
    EXPECT_FALSE(config->alarm(2).has_value());
}

TEST_F(StickerGuiTest, AlarmWizardEditsAnAlarmAndTheLauncherArgumentIsChecked) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    finishTemperatureAlarm(QStringLiteral("10"), QStringLiteral("30"));
    ASSERT_TRUE(config->alarm(1).has_value());

    // Edit of a missing rule, an unknown mode and extra keys are refused; nothing opens.
    EXPECT_FALSE(startAlarm(
        {{QStringLiteral("mode"), QStringLiteral("edit")}, {QStringLiteral("index"), 7}}));
    EXPECT_FALSE(startAlarm({{QStringLiteral("mode"), QStringLiteral("edit")}}));
    EXPECT_FALSE(startAlarm({{QStringLiteral("mode"), QStringLiteral("copy")}}));
    EXPECT_FALSE(tab().wizard()->isOpen());
    // A wizard without arguments refuses arguments.
    EXPECT_FALSE(app().launcher()->start(QStringLiteral("connect-device"), -1,
                                         {{QStringLiteral("mode"), QStringLiteral("add")}}));
    EXPECT_FALSE(tab().wizard()->isOpen());

    ASSERT_TRUE(startAlarm(
        {{QStringLiteral("mode"), QStringLiteral("edit")}, {QStringLiteral("index"), 1}}));
    StickerAlarmWizard* wizard = alarmWizard();
    ASSERT_NE(wizard, nullptr);
    EXPECT_EQ(wizard->title(), QStringLiteral("Edit alarm 2"));
    EXPECT_EQ(wizard->lowText(), QStringLiteral("10"));
    EXPECT_EQ(wizard->highText(), QStringLiteral("30"));
    EXPECT_EQ(wizard->dwellText(), QStringLiteral("60"));
    // A second wizard in the tab is refused and the running one is shown.
    QSignalSpy raised(tab().wizard(), &hwio::gui::WizardViewModel::raiseRequested);
    EXPECT_FALSE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    EXPECT_EQ(raised.count(), 1);
    EXPECT_EQ(alarmWizard(), wizard);

    tab().wizard()->primary();
    tab().wizard()->primary();
    wizard->setHighText(QStringLiteral("35"));
    tab().wizard()->primary();
    EXPECT_FALSE(tab().wizard()->isOpen());
    EXPECT_EQ(config->alarm(1).value_or(hwio::sticker::formats::AlarmRule{}).hi, 35.0F);

    // Enable / disable and delete in the list (the page confirms the delete).
    config->setAlarmEnabled(1, false);
    EXPECT_FALSE(config->alarm(1).value_or(hwio::sticker::formats::AlarmRule{}).enabled);
    config->deleteAlarm(1);
    EXPECT_FALSE(config->alarm(1).has_value());
    EXPECT_FALSE(config->hasChanges()); // a rule added in the form only is gone again
    config->deleteAlarm(0);             // a read rule: cleared with zero bytes on save
    EXPECT_FALSE(config->alarm(0).has_value());
    EXPECT_TRUE(config->alarmChanged(0));
    EXPECT_EQ(config->pendingChanges().fieldCount(), 1U);
}

// ADR-0456: an open alarm wizard counts as unsaved changes.
TEST_F(StickerGuiTest, AnOpenAlarmWizardCountsAsUnsavedChanges) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    QSignalSpy asked(config, &StickerConfigViewModel::discardConfirmationNeeded);
    QSignalSpy changed(config, &StickerConfigViewModel::changed);
    EXPECT_FALSE(config->canRevert());
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    EXPECT_GE(changed.count(), 1); // canRevert, alarmWizardOpen
    EXPECT_TRUE(config->alarmWizardOpen());
    EXPECT_TRUE(config->canRevert());
    EXPECT_FALSE(config->hasChanges());
    EXPECT_TRUE(config->unsavedChanges());
    EXPECT_EQ(config->unsavedText(),
              QStringLiteral("An alarm is being edited and is not in the configuration yet. "
                             "Discard it?"));

    // A page switch does not ask (the rail stays usable, the step is kept).
    tab().wizard()->primary();
    tab().setCurrentPage(QString::fromLatin1(StickerConfigViewModel::pageId));
    tab().setCurrentPage(QStringLiteral("sticker-info"));
    EXPECT_EQ(tab().currentPage(), QStringLiteral("sticker-info"));
    tab().setCurrentPage(DeviceTabViewModel::wizardPageId());
    EXPECT_EQ(alarmWizard()->step(), StickerAlarmWizard::Step::Value);
    EXPECT_EQ(asked.count(), 0);

    // Read from device: asks; Stay keeps the wizard; Discard cancels it and reads.
    config->readFromDevice();
    ASSERT_EQ(asked.count(), 1);
    EXPECT_TRUE(tab().wizard()->isOpen());
    config->confirmDiscard(asked.at(0).at(0).toString());
    EXPECT_FALSE(tab().wizard()->isOpen());
    EXPECT_TRUE(waitFor([&] { return !config->reading() && tab().sticker()->canRun(); }, readWait));

    // Revert: asks, Discard cancels the wizard.
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    config->revert();
    ASSERT_EQ(asked.count(), 2);
    EXPECT_EQ(asked.at(1).at(0).toString(), QStringLiteral("revert"));
    config->confirmDiscard(QStringLiteral("revert"));
    EXPECT_FALSE(tab().wizard()->isOpen());

    // The STICKER leaves the reader: the wizard stays and Finish changes the form only.
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    api().setTag(picc, nullptr);
    EXPECT_TRUE(
        waitFor([&] { return tab().sticker()->state() == StickerTabViewModel::Absent; }, readWait));
    EXPECT_TRUE(tab().wizard()->isOpen());
    finishTemperatureAlarm(QStringLiteral("1"), QStringLiteral("2"));
    EXPECT_FALSE(tab().wizard()->isOpen());
    EXPECT_TRUE(config->alarm(1).has_value());

    // Closing the tab with an open wizard asks; Discard cancels it and closes the tab.
    ASSERT_TRUE(startAlarm({{QStringLiteral("mode"), QStringLiteral("add")}}));
    QSignalSpy closing(&app(), &AppViewModel::discardConfirmationNeeded);
    DeviceTabViewModel* stickerTab = &tab();
    app().closeTab(app().tabs()->indexOf(stickerTab));
    ASSERT_EQ(closing.count(), 1);
    EXPECT_TRUE(stickerTab->wizard()->isOpen()); // Stay
    app().discardAndCloseTab(stickerTab);
    EXPECT_LT(app().tabs()->indexOf(stickerTab), 0);
}

// ---- plan 0058 C4 (D17, ADR-0410): the NFC side links to the update over J-Link ----------------

// A new tab on Connect via J-Link with STICKER preselected and the Connect wizard showing the
// STICKER's connection guide; the NFC tab stays and ui/lastTransport is not changed.
void expectJLinkUpdateTab(AppViewModel& app, DeviceTabViewModel* nfcTab, int tabsBefore) {
    ASSERT_EQ(app.tabs()->count(), tabsBefore + 1);
    DeviceTabViewModel& jlink = *app.currentTabViewModel();
    EXPECT_NE(&jlink, nfcTab);
    EXPECT_TRUE(jlink.choosing());
    EXPECT_EQ(jlink.transport(), DeviceTabViewModel::jlinkTransport());
    EXPECT_EQ(jlink.picker()->profileId(), QStringLiteral("sticker"));
    EXPECT_EQ(jlink.wizard()->wizardId(), QStringLiteral("connect-device"));
    auto* wizard = qobject_cast<hwio::gui::ConnectWizard*>(jlink.wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    ASSERT_NE(wizard->picker(), nullptr);
    EXPECT_EQ(wizard->picker()->profileId(), QStringLiteral("sticker"));
    // A probe chosen: the STICKER's connection guide (JP1, illustration slot sticker-swd-cable).
    ASSERT_TRUE(waitFor([&] { return wizard->picker()->count() > 0; }, readWait));
    wizard->picker()->setSelectedRow(0);
    wizard->primary();
    ASSERT_EQ(wizard->step(), hwio::gui::ConnectWizard::Cable);
    EXPECT_EQ(wizard->current().illustration, QStringLiteral("sticker-swd-cable"));
    EXPECT_TRUE(wizard->current().body.contains(QStringLiteral("10-pin SWD connector")));
    EXPECT_EQ(jlink.profileId(), QStringLiteral("sticker"));
    EXPECT_EQ(app.settingsStore()->value(QStringLiteral("ui/lastTransport")).toString(),
              DeviceTabViewModel::nfcTransport());
    hwio::gui::test::closeAllWizards(app);
}

TEST_F(StickerGuiTest, LegacyFirmwareOffersTheUpdateOverJLink) {
    NfcPickerViewModel& picker = activePicker(tab());
    FakeStickerOptions options;
    options.serial = frontDoor;
    options.mbEnSticks = false; // firmware 1.4
    api().setTag(picc, std::make_shared<FakeSt25dv>(options));
    ASSERT_TRUE(waitFor([&] { return picker.readError().valid(); }, readWait));
    EXPECT_EQ(picker.readError().code(), QStringLiteral("sticker.legacy_firmware"));
    EXPECT_EQ(picker.readErrorActionText(), QStringLiteral("Update over J-Link…"));
    DeviceTabViewModel* nfcTab = &tab();
    nfcTab->updateStickerOverJLink();
    expectJLinkUpdateTab(app(), nfcTab, 1);
    EXPECT_EQ(nfcTab->transport(), DeviceTabViewModel::nfcTransport());
    // Another error offers nothing.
    EXPECT_TRUE(StickerTabViewModel::legacyActionText(
                    hwio::gui::ErrorInfo(hwio::makeError(hwio::ErrorCode::NfcNoTag)))
                    .isEmpty());
}

TEST_F(StickerGuiTest, InfoPageLinkOpensTheUpdateOverJLink) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    DeviceTabViewModel* nfcTab = &tab();
    EXPECT_TRUE(nfcTab->sticker()->errorActionText().isEmpty());
    nfcTab->updateStickerOverJLink();
    expectJLinkUpdateTab(app(), nfcTab, 1);
    EXPECT_EQ(nfcTab->sticker()->state(), StickerTabViewModel::Ready); // the NFC tab stays
}

// ---- plan 0042 amendment 2026-12-01 points 5-7 (ADR-0459) ---------------------------------------

// Point 5: the device bar's [Read again] and [Choose another device] (through the unsaved-changes
// guard: Stay keeps the tab, Discard reverts the form and goes back to Choose device).
TEST_F(StickerGuiTest, DeviceBarReadAgainAndChooseAnotherDeviceThroughTheGuard) {
    StickerConfigViewModel* config = openConfig();
    ASSERT_NE(config, nullptr);
    StickerTabViewModel& sticker = *tab().sticker();
    EXPECT_TRUE(sticker.canReadAgain());
    auto* info =
        qobject_cast<StickerInfoViewModel*>(tab().pageViewModel(QStringLiteral("sticker-info")));
    ASSERT_TRUE(waitFor([&] { return info->hasInfo() && !info->reading(); }, readWait));
    QSignalSpy resumed(&sticker, &StickerTabViewModel::resumed);
    sticker.readAgain();
    EXPECT_EQ(resumed.count(), 1); // the pages read again
    ASSERT_TRUE(waitFor([&] { return sticker.canRun() && !info->reading(); }, readWait));

    QSignalSpy asked(&tab(), &DeviceTabViewModel::chooseAnotherConfirmationNeeded);
    setText(config->measurement(), "interval_report", QStringLiteral("1800"));
    tab().chooseAnotherDevice();
    ASSERT_EQ(asked.count(), 1);
    EXPECT_FALSE(tab().choosing()); // Stay
    EXPECT_TRUE(config->hasChanges());
    tab().discardAndChooseAnotherDevice();
    EXPECT_TRUE(tab().choosing());
    EXPECT_EQ(tab().transport(), DeviceTabViewModel::nfcTransport());
    EXPECT_FALSE(sticker.hasSession());
    EXPECT_EQ(sticker.state(), StickerTabViewModel::Idle);
}

TEST_F(StickerGuiTest, ChooseAnotherDeviceWithoutChangesGoesBackAtOnce) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    QSignalSpy asked(&tab(), &DeviceTabViewModel::chooseAnotherConfirmationNeeded);
    tab().chooseAnotherDevice();
    EXPECT_EQ(asked.count(), 0);
    EXPECT_TRUE(tab().choosing());
}

// Point 6: Ctrl+1-9 select the Nth page the current tab shows (rail order); a CHESTER tab keeps
// Console / Flash.
TEST_F(StickerGuiTest, PageShortcutsNumberThePagesTheTabShows) {
    ASSERT_TRUE(useKeys(writeKeys()));
    ASSERT_TRUE(openSticker());
    EXPECT_EQ(app().shortcuts()->portableText(QStringLiteral("page.1")), QStringLiteral("Ctrl+1"));
    EXPECT_TRUE(app().shortcuts()->portableText(QStringLiteral("page.console")).isEmpty());
    EXPECT_EQ(tab().pageAt(1), QStringLiteral("sticker-info"));
    EXPECT_EQ(tab().pageAt(2), QStringLiteral("sticker-commands"));
    EXPECT_EQ(tab().pageNumber(QStringLiteral("sticker-commands")), 2);
    EXPECT_EQ(tab().pageNumber(QStringLiteral("console")), 0);
    app().showPageNumber(2);
    EXPECT_EQ(tab().currentPage(), QStringLiteral("sticker-commands"));
    app().showPageNumber(1);
    EXPECT_EQ(tab().currentPage(), QStringLiteral("sticker-info"));
    app().showPageNumber(9); // no ninth page: nothing changes
    EXPECT_EQ(tab().currentPage(), QStringLiteral("sticker-info"));

    app().newTab();
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("app"), 801000001,
                                QStringLiteral("Test Probe")));
    EXPECT_EQ(tab().pageAt(1), QStringLiteral("console"));
    EXPECT_EQ(tab().pageAt(2), QStringLiteral("flash"));
    EXPECT_EQ(tab().pageNumber(QStringLiteral("sticker-info")), 0);
    app().showPageNumber(2);
    EXPECT_EQ(tab().currentPage(), QStringLiteral("flash"));
    app().showPageNumber(1);
    EXPECT_EQ(tab().currentPage(), QStringLiteral("console"));
}

// Point 7: after Cancel the tab reads its STICKER again when it is placed on the reader again
// (not while it still lies there).
TEST_F(StickerGuiTest, AutomaticReReadAfterCancel) {
    ASSERT_TRUE(useKeys(writeKeys()));
    NfcPickerViewModel& picker = activePicker(tab());
    api().setTag(picc, makeSticker(frontDoor, 100000)); // never back within the test
    ASSERT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
    picker.setActive(false);
    auto* commands = qobject_cast<StickerCommandsViewModel*>(
        tab().pageViewModel(QStringLiteral("sticker-commands")));
    ASSERT_TRUE(waitFor([&] { return commands->canRun(); }, readWait));
    ASSERT_TRUE(commands->run(QStringLiteral("reboot")));
    ASSERT_TRUE(waitFor([&] { return tab().sticker()->rebootWait(); }, readWait));
    commands->cancel();
    StickerTabViewModel& sticker = *tab().sticker();
    ASSERT_EQ(sticker.state(), StickerTabViewModel::Stopped);
    EXPECT_TRUE(sticker.watching());
    ASSERT_TRUE(waitFor([&] { return !sticker.stopping(); }));
    // Still on the reader: no read.
    hwio::gui::test::spin(1s);
    EXPECT_EQ(sticker.state(), StickerTabViewModel::Stopped);
    EXPECT_FALSE(sticker.hasSession());

    api().setTag(picc, nullptr);
    hwio::gui::test::spin(1s);
    EXPECT_FALSE(sticker.hasSession());
    api().setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(waitFor([&] { return sticker.canRun(); }, readWait));
    EXPECT_EQ(app().tabs()->count(), 1);
    EXPECT_FALSE(sticker.watching());
}

// Point 7: after its session was handed to another tab, and that tab was closed, the tab reads its
// STICKER again when it is placed on the reader (the other STICKER lying there is not read).
TEST_F(StickerGuiTest, AutomaticReReadAfterHandOff) {
    ASSERT_TRUE(useKeys(writeKeys(true)));
    ASSERT_TRUE(openSticker());
    DeviceTabViewModel* first = &tab();
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return first->sticker()->state() == StickerTabViewModel::Absent; },
                        readWait));
    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return app().tabs()->count() == 2; }, readWait));
    DeviceTabViewModel* second = app().tabs()->at(1);
    ASSERT_TRUE(waitFor([&] { return second->sticker()->canRun(); }, readWait));
    EXPECT_FALSE(first->sticker()->hasSession());
    EXPECT_TRUE(first->sticker()->watching());

    // The holder tab goes away while the other STICKER lies on the reader: it is not read.
    app().closeTab(1);
    ASSERT_EQ(app().tabs()->count(), 1);
    hwio::gui::test::spin(1s);
    EXPECT_FALSE(first->sticker()->hasSession());
    EXPECT_EQ(app().tabs()->count(), 1);

    api().setTag(picc, nullptr);
    hwio::gui::test::spin(1s);
    api().setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(waitFor([&] { return first->sticker()->canRun(); }, readWait));
    EXPECT_EQ(first->sticker()->serial(), std::optional<std::uint32_t>(frontDoor));
    EXPECT_EQ(app().tabs()->count(), 1);
}

} // namespace

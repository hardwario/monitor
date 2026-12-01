// Plan 0042 steps 1-4: STICKER over NFC in the GUI against the simulated PC/SC service and STICKER
// (FakePcscApi + FakeSt25dv of plan 0041; never this machine's smart-card service). The NFC picker
// (reader list, SAM slot hidden, preselection, no reader, PC/SC missing), the STICKER tab (placing
// a STICKER opens it, title, page filtering, unknown device and [Choose key file], the tag leaving
// and coming back, a second STICKER opening another tab and the first coming back to its own tab),
// the Info page, the Commands page (groups, confirmations, reboot window, Cancel, the
// AwaitingReplace text of amendment 2026-12-01) and Settings → STICKER (key file status, no
// "Advanced tools" setting, ADR-0455).

#include "fake/fake_st25dv.h"
#include "gui_test_support.h"
#include "hwio/core/error.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "settings_store.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/nfc_picker_view_model.h"
#include "viewmodels/nfc_reader_list_model.h"
#include "viewmodels/page_registry.h"
#include "viewmodels/sticker_commands_view_model.h"
#include "viewmodels/sticker_info_view_model.h"
#include "viewmodels/sticker_key_file.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "viewmodels/ui_mode.h"

#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringLiteral>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::NfcPickerViewModel;
using hwio::gui::NfcReaderListModel;
using hwio::gui::PageRegistry;
using hwio::gui::StickerCommandsViewModel;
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
                }});
        }
        return *m_app;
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

    NfcPickerViewModel& activePicker(DeviceTabViewModel& t) {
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

    std::shared_ptr<FakePcscApi> m_api;
    std::unique_ptr<AppViewModel> m_app;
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
    m_api->removeReader(picc);
    m_api->removeReader(sam);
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
    ASSERT_TRUE(app().stickerKeys()->setFile(writeKeys()));
    EXPECT_EQ(app().stickerKeys()->deviceCount(), 1);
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

TEST_F(StickerGuiTest, AStickerWithoutAKeyShowsTheUnknownDeviceViewUntilAKeyFileIsChosen) {
    ASSERT_TRUE(openSticker());
    StickerTabViewModel& sticker = *tab().sticker();
    EXPECT_TRUE(sticker.unknownDevice());
    EXPECT_FALSE(sticker.canRun());
    EXPECT_EQ(tab().title(), QStringLiteral("STICKER · 2162190413"));
    EXPECT_TRUE(
        waitFor([&] { return sticker.claimInfo().value(QStringLiteral("available")).toBool(); }));
    EXPECT_FALSE(sticker.claimInfo().value(QStringLiteral("token")).toString().isEmpty());

    sticker.chooseKeyFile(writeKeys());
    EXPECT_TRUE(waitFor([&] { return sticker.canRun(); }, readWait));
    EXPECT_FALSE(sticker.unknownDevice());
    EXPECT_EQ(sticker.name(), QStringLiteral("Front door"));
}

TEST_F(StickerGuiTest, TheTagLeavingKeepsTheDataAndTheSameStickerContinues) {
    ASSERT_TRUE(app().stickerKeys()->setFile(writeKeys()));
    ASSERT_TRUE(openSticker());
    auto* info =
        qobject_cast<StickerInfoViewModel*>(tab().pageViewModel(QStringLiteral("sticker-info")));
    ASSERT_TRUE(waitFor([&] { return info->hasInfo() && !info->reading(); }, readWait));
    StickerTabViewModel& sticker = *tab().sticker();

    m_api->setTag(picc, nullptr);
    EXPECT_TRUE(waitFor([&] { return sticker.state() == StickerTabViewModel::Absent; }, readWait));
    EXPECT_EQ(sticker.statusText(),
              QStringLiteral("Not on the reader — place it back to continue"));
    EXPECT_FALSE(sticker.canRun());
    EXPECT_TRUE(info->hasInfo()); // the last read data stays
    EXPECT_FALSE(info->canRead());
    EXPECT_EQ(tab().state(), DeviceTabViewModel::Disconnected);

    m_api->setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(
        waitFor([&] { return sticker.state() == StickerTabViewModel::Ready && sticker.canRun(); },
                readWait));
    EXPECT_EQ(app().tabs()->count(), 1);
}

TEST_F(StickerGuiTest, ASecondStickerOpensAnotherTabAndTheFirstComesBackToItsOwn) {
    ASSERT_TRUE(app().stickerKeys()->setFile(writeKeys(true)));
    ASSERT_TRUE(openSticker());
    DeviceTabViewModel* first = &tab();
    m_api->setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return first->sticker()->state() == StickerTabViewModel::Absent; },
                        readWait));

    m_api->setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return app().tabs()->count() == 2; }, readWait));
    DeviceTabViewModel* second = app().tabs()->at(1);
    EXPECT_TRUE(waitFor([&] { return second->sticker()->canRun(); }, readWait));
    EXPECT_EQ(second->sticker()->serial(), std::optional<std::uint32_t>(backDoor));
    EXPECT_EQ(app().currentTabViewModel(), second);
    EXPECT_EQ(first->sticker()->state(), StickerTabViewModel::Absent);
    EXPECT_FALSE(first->sticker()->hasSession());

    // The first STICKER again: its tab gets the session (no third tab).
    m_api->setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return second->sticker()->state() == StickerTabViewModel::Absent; },
                        readWait));
    m_api->setTag(picc, makeSticker(frontDoor));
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
    ASSERT_TRUE(app().stickerKeys()->setFile(writeKeys()));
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
    ASSERT_TRUE(app().stickerKeys()->setFile(writeKeys()));
    NfcPickerViewModel& picker = activePicker(tab());
    m_api->setTag(picc, makeSticker(frontDoor, 100000)); // never back within the test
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
    m_api->setTag(picc, makeSticker(frontDoor));
    info->readAgain();
    EXPECT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
}

TEST_F(StickerGuiTest, AReaderWithoutFieldRecoveryAsksToLiftAndReplaceTheSticker) {
    // ACR1581 (ADR-0412): the field is never switched; a simulated user lifts the STICKER and
    // places it back 300 ms after the card is released.
    m_api->removeReader(picc);
    m_api->removeReader(sam);
    m_api->addReader(acr1581);
    m_api->setRfKillsReader(acr1581, true);
    m_api->setUserReplaces(acr1581, 300ms);
    ASSERT_TRUE(app().stickerKeys()->setFile(writeKeys()));
    NfcPickerViewModel& picker = activePicker(tab());
    m_api->setTag(acr1581, makeSticker(frontDoor, 20));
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
    EXPECT_EQ(m_api->rfObjectCount(), 0);
}

TEST_F(StickerGuiTest, SettingsHaveTheKeyFileSectionAndNoAdvancedToolsSetting) {
    AppViewModel& application = app();
    const hwio::gui::SettingsSectionDescriptor* section =
        application.pageRegistry().findSettingsSection(QStringLiteral("sticker"));
    ASSERT_NE(section, nullptr);
    EXPECT_EQ(section->minimumMode, hwio::gui::UiMode::Basic);
    EXPECT_TRUE(application.settingsStore()->isRegistered(QStringLiteral("sticker/keysFile")));
    EXPECT_FALSE(
        application.settingsStore()->isRegistered(QStringLiteral("sticker/advancedTools")));

    hwio::gui::StickerKeyFile& keys = *application.stickerKeys();
    EXPECT_EQ(keys.statusText(), QStringLiteral("No key file chosen."));
    ASSERT_TRUE(keys.setFile(writeKeys(true)));
    EXPECT_EQ(keys.deviceCount(), 2);
    EXPECT_EQ(keys.statusText(), QStringLiteral("Devices in the key file: 2"));
    EXPECT_EQ(application.settingsStore()->value(QStringLiteral("sticker/keysFile")).toString(),
              keys.path());
    EXPECT_FALSE(keys.find(frontDoor) == std::nullopt);
    EXPECT_EQ(keys.nameOf(backDoor), QStringLiteral("Back door"));
    keys.clear();
    EXPECT_FALSE(keys.loaded());
    EXPECT_TRUE(keys.path().isEmpty());
    EXPECT_FALSE(keys.setFile(QUrl(QStringLiteral("https://example.com/keys.csv"))));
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

} // namespace

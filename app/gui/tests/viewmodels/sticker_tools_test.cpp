// Plan 0043 steps 1-5: the STICKER tools in the GUI against the simulated PC/SC service and
// STICKER (FakePcscApi + FakeSt25dv of plan 0041; never this machine's smart-card service): the
// Tools page (tool list, sub-pages with Back, debug tools only in Expert mode), the global page
// "STICKER templates" (new from a STICKER / its form / empty / hex, inline name and hex
// validation, rename, delete, export and import, migration notes, the editor with the alarm
// wizard on the global wizard instance), the "Apply template" wizard (differences, write, Cancel),
// the batch scan (dedupe per serial, re-scan refreshes, export; plan 0068: the Change mode - the
// blank form, write only differences, placed again, failed rows, the report), the history
// download (paging, Cancel, CSV) and the config file export / import of the Configuration page.
// A tab switch keeps a running scan or download and the tool shown.

#include "fake/fake_st25dv.h"
#include "gui_test_support.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/sticker_batch_change.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/formats/template.h"
#include "hwio/sticker/proto/messages.h"
#include "pages/builtin_pages.h"
#include "settings_store.h"
#include "sound/result_sound.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/nfc_picker_view_model.h"
#include "viewmodels/nfc_reader_list_model.h"
#include "viewmodels/sticker/sticker_batch_view_model.h"
#include "viewmodels/sticker/sticker_debug_tools_view_model.h"
#include "viewmodels/sticker/sticker_history_view_model.h"
#include "viewmodels/sticker/sticker_lrw_keys_view_model.h"
#include "viewmodels/sticker/sticker_templates_view_model.h"
#include "viewmodels/sticker/sticker_tools_view_model.h"
#include "viewmodels/sticker/sticker_w1_slots_view_model.h"
#include "viewmodels/sticker_config_view_model.h"
#include "viewmodels/sticker_database_service.h"
#include "viewmodels/sticker_tab_view_model.h"
#include "viewmodels/ui_mode.h"
#include "viewmodels/ui_mode_controller.h"
#include "wizard/sticker_alarm_wizard.h"
#include "wizard/sticker_apply_template_wizard.h"
#include "wizard/sticker_key_change_wizard.h"
#include "wizard/wizard_launcher.h"
#include "wizard/wizard_view_model.h"

#include <QFile>
#include <QIODevice>
#include <QLatin1String>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QRegularExpression>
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
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::NfcPickerViewModel;
using hwio::gui::StickerAlarmWizard;
using hwio::gui::StickerApplyTemplateWizard;
using hwio::gui::StickerBatchViewModel;
using hwio::gui::StickerConfigSectionModel;
using hwio::gui::StickerConfigViewModel;
using hwio::gui::StickerDebugToolsViewModel;
using hwio::gui::StickerHistoryViewModel;
using hwio::gui::StickerKeyChangeWizard;
using hwio::gui::StickerLrwKeysViewModel;
using hwio::gui::StickerTabViewModel;
using hwio::gui::StickerTemplatesViewModel;
using hwio::gui::StickerToolsViewModel;
using hwio::gui::StickerW1SlotsViewModel;
using hwio::gui::UiMode;
using hwio::gui::test::waitFor;
using hwio::hw::pcsc::FakePcscApi;
using hwio::sticker::fake::FakeSt25dv;
using hwio::sticker::fake::FakeStickerOptions;
using namespace std::chrono_literals;

constexpr auto readWait = 20s;
const std::string picc =
    "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR673-000211) 00 00";
constexpr std::uint32_t frontDoor = 2162190413;
constexpr std::uint32_t backDoor = 2162190414;

std::shared_ptr<FakeSt25dv>
makeSticker(std::uint32_t serial, std::uint32_t historyRecords = 3,
            const std::function<void(FakeStickerOptions&)>& tweak = {}) {
    FakeStickerOptions options;
    options.serial = serial;
    options.rebootReads = 4;
    options.historyRecords = historyRecords;
    if (tweak) {
        tweak(options);
    }
    return std::make_shared<FakeSt25dv>(options);
}

QString readFile(const std::filesystem::path& path) {
    QFile file(QString::fromStdU16String(path.u16string()));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

QUrl fileUrl(const std::filesystem::path& path) {
    return QUrl::fromLocalFile(QString::fromStdU16String(path.u16string()));
}

// The configuration group of a setting (interval_report has one; a root identity field has none).
hwio::sticker::proto::ConfigGroup groupOf(const hwio::sticker::Setting& setting) {
    return setting.group.value_or(hwio::sticker::proto::ConfigGroup{});
}

class StickerToolsTest : public hwio::gui::test::GuiTest {
protected:
    void SetUp() override {
        GuiTest::SetUp();
        m_api = std::make_shared<FakePcscApi>();
        m_api->addReader(picc);
    }
    void TearDown() override {
        if (m_app) {
            hwio::gui::test::closeAllWizards(*m_app);
        }
        m_app.reset();
        GuiTest::TearDown();
    }

    AppViewModel& app() {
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
                .nfcApiFactory =
                    [this]() -> hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>> {
                    return std::shared_ptr<hwio::hw::pcsc::IPcscApi>(m_api);
                },
                .stickerDatabase = stickerDatabase(),
                .jlinkSoftwarePresent = {},
                .jlinkDetection = {}});
            // Never the user's <AppData>/templates.
            EXPECT_TRUE(m_app->settingsStore()->setValue(QStringLiteral("sticker/templatesDir"),
                                                         templatesDir()));
        }
        return *m_app;
    }
    DeviceTabViewModel& tab(int index = -1) {
        return index < 0 ? *app().currentTabViewModel() : *app().tabs()->at(index);
    }
    [[nodiscard]] QString templatesDir() const {
        return QString::fromStdU16String((root() / "templates").u16string());
    }

    // Test builds (ADR-0468): the keys come from the key CSV `url` instead of the database.
    bool useKeys(const QUrl& url) {
        app().stickers()->setTestKeyFile(std::filesystem::path(url.toLocalFile().toStdU16String()));
        return true;
    }

    QUrl writeKeys() {
        const std::filesystem::path path = root() / "keys.csv";
        QFile file(QString::fromStdU16String(path.u16string()));
        EXPECT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("serial,name,secret_key,vendor_key,tags\n"
                   "2162190413,Front door,000102030405060708090a0b0c0d0e0f,"
                   "101112131415161718191a1b1c1d1e1f,test\n"
                   "2162190414,Back door,000102030405060708090a0b0c0d0e0f,,\n");
        file.close();
        return fileUrl(path);
    }

    // The STICKER on the reader, its tab ready (keys handed over) and its configuration read.
    bool openSticker(std::uint32_t serial = frontDoor, std::uint32_t historyRecords = 3) {
        EXPECT_TRUE(useKeys(writeKeys()));
        DeviceTabViewModel& t = tab();
        t.setTransport(DeviceTabViewModel::nfcTransport());
        NfcPickerViewModel& picker = *t.nfcPicker();
        picker.setActive(true);
        EXPECT_TRUE(waitFor([&] { return picker.readers()->count() >= 1; }, readWait));
        m_sticker = makeSticker(serial, historyRecords, m_tweak);
        m_api->setTag(picc, m_sticker);
        const bool ok =
            waitFor([&] { return !tab().choosing() && tab().sticker()->canRun(); }, readWait);
        picker.setActive(false);
        StickerConfigViewModel* form = config();
        return ok && form != nullptr &&
               waitFor([&] { return form->hasForm() && !form->reading(); }, readWait) &&
               waitFor([&] { return tab().sticker()->canRun(); }, readWait);
    }

    StickerToolsViewModel* tools(int index = -1) {
        return qobject_cast<StickerToolsViewModel*>(
            tab(index).pageViewModel(QString::fromLatin1(StickerToolsViewModel::pageId)));
    }
    StickerConfigViewModel* config(int index = -1) {
        return qobject_cast<StickerConfigViewModel*>(
            tab(index).pageViewModel(QString::fromLatin1(StickerConfigViewModel::pageId)));
    }
    StickerTemplatesViewModel* templates() {
        return qobject_cast<StickerTemplatesViewModel*>(
            app().globalPageViewModel(QString::fromLatin1(StickerTemplatesViewModel::pageId)));
    }

    // A template of interval_report = `seconds` saved in the folder.
    void saveIntervalTemplate(const char* name, std::uint32_t seconds) {
        hwio::sticker::formats::ConfigTemplate t;
        t.name = name;
        t.createdAtIso = "2026-12-01T00:00:00Z";
        const hwio::sticker::Setting* report = hwio::sticker::findSetting("interval_report");
        ASSERT_NE(report, nullptr);
        t.config.set(groupOf(*report), report->field, seconds);
        hwio::sticker::formats::TemplateStore store(root() / "templates");
        ASSERT_TRUE(store.save(t));
        templates()->refresh();
    }

    static QVariant role(StickerConfigSectionModel* section, const char* key, int role) {
        return section->data(section->index(section->rowOf(QString::fromLatin1(key))), role);
    }

    FakePcscApi& api() { return *m_api; }
    // The STICKER placed by the last openSticker().
    FakeSt25dv& sticker() { return *m_sticker; }
    [[nodiscard]] std::shared_ptr<FakeSt25dv> stickerPtr() const { return m_sticker; }
    // The fake options of the next openSticker().
    void tweakNextSticker(std::function<void(FakeStickerOptions&)> tweak) {
        m_tweak = std::move(tweak);
    }

private:
    std::shared_ptr<FakePcscApi> m_api;
    std::unique_ptr<AppViewModel> m_app;
    std::shared_ptr<FakeSt25dv> m_sticker;
    std::function<void(FakeStickerOptions&)> m_tweak; // the next openSticker()'s fake options
};

QStringList toolIds(const StickerToolsViewModel& tools) {
    QStringList ids;
    for (const QVariant& entry : tools.tools()) {
        ids.append(entry.toMap().value(QStringLiteral("id")).toString());
    }
    return ids;
}

// ---- step 1: the Tools page ---------------------------------------------------------------------

TEST_F(StickerToolsTest, ToolsPageListsTheToolsAndTheDebugToolsOnlyInExpertMode) {
    ASSERT_TRUE(openSticker());
    EXPECT_TRUE(tab().pageAvailable(QString::fromLatin1(StickerToolsViewModel::pageId)));
    StickerToolsViewModel* t = tools();
    ASSERT_NE(t, nullptr);
    ASSERT_TRUE(app().uiMode()->choose(UiMode::Basic));
    EXPECT_EQ(toolIds(*t), (QStringList{QStringLiteral("batch"), QStringLiteral("apply-template"),
                                        QStringLiteral("history"), QStringLiteral("w1"),
                                        QStringLiteral("lrw-keys"), QStringLiteral("change-key"),
                                        QStringLiteral("vendor-reset")}));
    ASSERT_TRUE(app().uiMode()->choose(UiMode::Advanced));
    EXPECT_FALSE(toolIds(*t).contains(QStringLiteral("debug")));
    t->openTool(QStringLiteral("debug"));
    EXPECT_EQ(t->currentTool(), QString()); // refused: not shown in this mode
    ASSERT_TRUE(app().uiMode()->choose(UiMode::Expert));
    EXPECT_TRUE(toolIds(*t).contains(QStringLiteral("debug")));
    t->openTool(QStringLiteral("debug"));
    EXPECT_EQ(t->currentTool(), QStringLiteral("debug"));
    // Leaving Expert mode closes the debug tools.
    ASSERT_TRUE(app().uiMode()->choose(UiMode::Basic));
    EXPECT_EQ(t->currentTool(), QString());
    // A sub-page with Back.
    t->openTool(QStringLiteral("history"));
    EXPECT_EQ(t->currentTool(), QStringLiteral("history"));
    EXPECT_EQ(t->currentTitle(), QStringLiteral("History"));
    t->back();
    EXPECT_EQ(t->currentTool(), QString());
    // No Settings toggle for the debug tools (ADR-0455).
    EXPECT_FALSE(app().settingsStore()->isRegistered(QStringLiteral("sticker/advancedTools")));
    EXPECT_TRUE(app().settingsStore()->isRegistered(QStringLiteral("sticker/templatesDir")));
}

// ---- step 5: history --------------------------------------------------------------------------

TEST_F(StickerToolsTest, HistoryPagesThroughEveryPageAndExportsCsv) {
    ASSERT_TRUE(openSticker(frontDoor, 5));
    StickerHistoryViewModel& history = *tools()->history();
    ASSERT_TRUE(history.canStart());
    history.start();
    EXPECT_TRUE(history.running());
    EXPECT_TRUE(tab().isBusy());
    ASSERT_TRUE(waitFor([&] { return !history.running(); }, readWait));
    EXPECT_FALSE(history.error().valid()) << history.error().message().toStdString();
    EXPECT_TRUE(history.complete());
    EXPECT_EQ(history.pages(), 5);
    EXPECT_EQ(history.records(), 5);
    EXPECT_FALSE(tab().isBusy());
    EXPECT_EQ(history.table()->count(), 5);
    // Newest first.
    const QString first =
        history.table()
            ->data(history.table()->index(0), hwio::gui::StickerHistoryTableModel::TimeRole)
            .toString();
    const QString last =
        history.table()
            ->data(history.table()->index(4), hwio::gui::StickerHistoryTableModel::TimeRole)
            .toString();
    EXPECT_GT(first, last);
    EXPECT_GE(history.series()->count(), 1);
    EXPECT_FALSE(history.summaryRows().isEmpty());
    const QVariant points = history.series()->data(
        history.series()->index(0), hwio::gui::StickerHistorySeriesModel::PointsRole);
    EXPECT_EQ(points.value<QList<QPointF>>().size(), 5);

    const std::filesystem::path csv = root() / "history.csv";
    ASSERT_TRUE(history.exportCsv(fileUrl(csv)));
    const QString text = readFile(csv);
    EXPECT_TRUE(text.startsWith(QStringLiteral("time"))) << text.toStdString();
    EXPECT_EQ(text.count(QStringLiteral("\r\n")), 6); // header + 5 records
}

TEST_F(StickerToolsTest, HistoryCancelStopsBetweenPagesAndKeepsWhatWasRead) {
    ASSERT_TRUE(openSticker(frontDoor, 400));
    StickerHistoryViewModel& history = *tools()->history();
    history.start();
    ASSERT_TRUE(waitFor([&] { return history.pages() >= 2; }, readWait));
    history.cancel();
    EXPECT_FALSE(history.running());
    EXPECT_FALSE(history.complete());
    EXPECT_FALSE(tab().isBusy());
    const int pages = history.pages();
    hwio::gui::test::spin(1500ms); // the page in flight is dropped
    EXPECT_EQ(history.pages(), pages);
    EXPECT_LT(pages, 400);
    EXPECT_TRUE(tab().sticker()->canRun()); // the session goes on
    EXPECT_TRUE(history.canStart());
}

TEST_F(StickerToolsTest, TabSwitchKeepsTheHistoryDownloadAndTheToolShown) {
    ASSERT_TRUE(openSticker(frontDoor, 30));
    StickerToolsViewModel* t = tools();
    tab().setCurrentPage(QString::fromLatin1(StickerToolsViewModel::pageId));
    t->openTool(QStringLiteral("history"));
    t->history()->start();
    ASSERT_TRUE(waitFor([&] { return t->history()->pages() >= 1; }, readWait));
    app().newTab(); // another tab is shown now
    EXPECT_EQ(app().currentTab(), 1);
    ASSERT_TRUE(waitFor([&] { return !t->history()->running(); }, readWait));
    EXPECT_TRUE(t->history()->complete());
    EXPECT_EQ(t->history()->pages(), 30);
    app().setCurrentTab(0);
    EXPECT_EQ(tab().currentPage(), QString::fromLatin1(StickerToolsViewModel::pageId));
    EXPECT_EQ(t->currentTool(), QStringLiteral("history"));
}

// ---- step 3: batch ----------------------------------------------------------------------------

TEST_F(StickerToolsTest, BatchListsEachStickerOnceAndReScanRefreshes) {
    ASSERT_TRUE(openSticker());
    StickerBatchViewModel& batch = *tools()->batch();
    ASSERT_TRUE(batch.canStart());
    batch.start();
    EXPECT_TRUE(batch.scanning());
    EXPECT_TRUE(tab().isBusy());
    // The tab's STICKER is read first.
    ASSERT_TRUE(waitFor([&] { return batch.readCount() == 1; }, readWait));
    EXPECT_EQ(batch.rows().front().serial, frontDoor);
    EXPECT_EQ(batch.rows().front().name, QStringLiteral("Front door"));
    // The next STICKER: lifted, another placed; no other tab opens.
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(800ms);
    EXPECT_EQ(batch.count(), 1);
    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return batch.readCount() == 2; }, readWait));
    EXPECT_EQ(app().tabs()->count(), 1);
    // The first one again: still two rows, the first read twice.
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(800ms);
    api().setTag(picc, makeSticker(frontDoor));
    ASSERT_TRUE(waitFor([&] { return batch.rows().front().reads == 2; }, readWait));
    EXPECT_EQ(batch.count(), 2);
    EXPECT_EQ(batch.rows().at(1).state, QStringLiteral("read"));

    // The scan continues over a tab switch.
    app().newTab();
    EXPECT_TRUE(batch.scanning());
    app().setCurrentTab(0);

    // Export all: JSON and CSV, never the LoRaWAN keys.
    const std::filesystem::path json = root() / "batch.json";
    ASSERT_TRUE(batch.exportAll(fileUrl(json)));
    const QString exported = readFile(json);
    EXPECT_TRUE(exported.contains(QStringLiteral("2162190413")));
    EXPECT_TRUE(exported.contains(QStringLiteral("2162190414")));
    EXPECT_TRUE(exported.contains(QStringLiteral("com.hardwario.sticker.config-export")));
    EXPECT_FALSE(exported.contains(QStringLiteral("nwkKey"), Qt::CaseInsensitive));
    const std::filesystem::path csv = root() / "batch.csv";
    ASSERT_TRUE(batch.exportAll(fileUrl(csv)));
    EXPECT_EQ(readFile(csv).count(QStringLiteral("\r\n")), 3);

    // Stop: the tab's own STICKER is on the reader, its session goes back to the tab.
    batch.stop();
    EXPECT_FALSE(batch.scanning());
    EXPECT_FALSE(tab(0).isBusy());
    EXPECT_TRUE(waitFor([&] { return tab(0).sticker()->canRun(); }, readWait));
    EXPECT_EQ(tab(0).sticker()->serial(), frontDoor);
    batch.clear();
    EXPECT_EQ(batch.count(), 0);
}

// ---- plan 0068 A3: the Change mode
// ----------------------------------------------------------------

// The row of `key` in the batch form's sections ("interval_report"); {nullptr, -1} when absent.
std::pair<StickerConfigSectionModel*, int> batchRow(StickerConfigViewModel& form, const char* key) {
    for (StickerConfigSectionModel* section : {form.lorawan(), form.measurement(), form.sensors(),
                                               form.history(), form.alarms(), form.keys()}) {
        if (const int row = section->rowOf(QString::fromLatin1(key)); row >= 0) {
            return {section, row};
        }
    }
    return {nullptr, -1};
}

// The error code of a batch row (internal.unexpected when it has none).
hwio::ErrorCode errorOf(const StickerBatchViewModel::Row* row) {
    if (row == nullptr) {
        return hwio::ErrorCode::InternalUnexpected;
    }
    return row->result.and_then([](const hwio::device::StickerBatchResult& r) { return r.error; })
        .transform([](const hwio::Error& e) { return e.code; })
        .value_or(hwio::ErrorCode::InternalUnexpected);
}

int setParams(const FakeSt25dv& tag) {
    const std::vector<std::string> executed = tag.executed();
    return static_cast<int>(std::ranges::count(executed, std::string("set_param")));
}

TEST_F(StickerToolsTest, BatchFormIsBlankAndSelectsOnlyWhatIsFilledIn) {
    ASSERT_TRUE(openSticker());
    saveIntervalTemplate("Quarter hour", 900);
    StickerBatchViewModel& batch = *tools()->batch();
    batch.setMode(QStringLiteral("change"));
    StickerConfigViewModel& form = *batch.form();
    EXPECT_TRUE(form.batchMode());
    EXPECT_EQ(form.selectedCount(), 0);
    EXPECT_FALSE(batch.canStart()); // nothing selected
    // No Keys section, no 1-Wire addresses or slot types.
    EXPECT_EQ(form.keys()->count(), 0);
    EXPECT_EQ(batchRow(form, "sensor1_rom").second, -1);
    EXPECT_EQ(batchRow(form, "sensor2_type").second, -1);
    ASSERT_GE(batchRow(form, "cap_w1_sensors").second, 0);
    // ADR-0469: nor the settings of one STICKER (DevEUI, JoinEUI, DevAddr, the LoRaWAN keys).
    for (const char* name : {"radio_deveui", "lrw_joineui", "lrw_devaddr", "lrw_nwkkey",
                             "radio_appkey", "lrw_nwkskey", "lrw_appskey"}) {
        EXPECT_EQ(batchRow(form, name).second, -1) << name;
    }
    ASSERT_GE(batchRow(form, "lrw_region").second, 0);
    {
        // Fill from a configuration that has them: left out and named.
        hwio::sticker::proto::ConfigValues config;
        const hwio::sticker::Setting* deveui = hwio::sticker::findSetting("lorawan.radio_deveui");
        const hwio::sticker::Setting* appkey = hwio::sticker::findSetting("lorawan.radio_appkey");
        ASSERT_NE(deveui, nullptr);
        ASSERT_NE(appkey, nullptr);
        config.set(hwio::sticker::proto::ConfigGroup::Lorawan, deveui->field,
                   hwio::sticker::proto::Bytes(deveui->size, std::byte{0x01}));
        config.set(hwio::sticker::proto::ConfigGroup::Lorawan, appkey->field,
                   hwio::sticker::proto::Bytes(appkey->size, std::byte{0x02}));
        EXPECT_EQ(form.fillFrom(config), 0);
        ASSERT_EQ(form.fillNotes().size(), 1);
        EXPECT_TRUE(form.fillNotes().front().startsWith(
            QStringLiteral("Not taken over, they belong to one STICKER: ")))
            << form.fillNotes().front().toStdString();
        EXPECT_FALSE(form.fillNotes().front().contains(QStringLiteral("0202")));
        EXPECT_EQ(form.selectedCount(), 0);
        form.dismissFillNotes();
    }

    // A filled-in number is selected; an emptied one is not.
    auto [measurement, report] = batchRow(form, "interval_report");
    ASSERT_NE(measurement, nullptr);
    EXPECT_FALSE(
        measurement->data(measurement->index(report), StickerConfigSectionModel::SelectedRole)
            .toBool());
    measurement->setValue(report, QStringLiteral("600"));
    EXPECT_TRUE(
        measurement->data(measurement->index(report), StickerConfigSectionModel::SelectedRole)
            .toBool());
    EXPECT_EQ(form.selectedCount(), 1);
    EXPECT_EQ(form.selectionText(), QStringLiteral("Settings to change on every STICKER: 1"));
    EXPECT_TRUE(batch.canStart());
    // An invalid value blocks Start.
    measurement->setValue(report, QStringLiteral("abc"));
    EXPECT_FALSE(form.valid());
    EXPECT_FALSE(batch.canStart());
    measurement->setValue(report, QStringLiteral(""));
    EXPECT_EQ(form.selectedCount(), 0);
    // A switch is ticked with its shown value and can be unticked.
    auto [sensors, sht] = batchRow(form, "cap_sht");
    ASSERT_NE(sensors, nullptr);
    sensors->setSelected(sht, true);
    EXPECT_EQ(form.selectedCount(), 1);
    EXPECT_EQ(form.batchSelection().settings.fieldCount(), 1U);
    sensors->setSelected(sht, false);
    EXPECT_EQ(form.selectedCount(), 0);

    // Fill from template selects what the template has.
    batch.refreshTemplates();
    ASSERT_TRUE(batch.fillFromTemplate(QStringLiteral("Quarter hour")));
    EXPECT_EQ(form.selectedCount(), 1);
    EXPECT_EQ(measurement->data(measurement->index(report), StickerConfigSectionModel::ValueRole)
                  .toString(),
              QStringLiteral("900"));
    // The alarm table is one selection: "Replace all alarms with the ones below (0)".
    form.setReplaceAlarms(true);
    EXPECT_EQ(form.selectedCount(), 2);
    EXPECT_TRUE(form.batchSelection().replaceAlarms);
    EXPECT_TRUE(form.replaceAlarmsText().contains(QStringLiteral("(0)")));
    // The alarm wizard of the batch form (a wizard view of the tab).
    ASSERT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-batch-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    auto* wizard = qobject_cast<StickerAlarmWizard*>(tab().wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    EXPECT_EQ(wizard->id(), QStringLiteral("sticker-batch-alarm"));
    EXPECT_TRUE(form.alarmWizardOpen());
    EXPECT_FALSE(batch.canStart()); // not while an alarm is being edited
    tab().wizard()->primary();      // Sensor -> Value
    tab().wizard()->primary();      // Value -> Condition
    ASSERT_EQ(wizard->step(), StickerAlarmWizard::Step::Condition);
    wizard->setLowText(QStringLiteral("10"));
    wizard->setHighText(QStringLiteral("30"));
    tab().wizard()->primary(); // Finish
    ASSERT_TRUE(waitFor([&] { return !tab().wizard()->isOpen(); }));
    EXPECT_EQ(form.alarmCount(), 1);
    EXPECT_EQ(form.batchSelection().alarmRules.fieldCount(), 1U);
    EXPECT_TRUE(batch.canStart());
}

// ADR-0469: the batch result sound - the player is asked for "done" (written / already set) or
// "failed" (failed / not confirmed), only while the setting sticker/batchSound is on. A fake
// player: the test checks "asked to play kind X" only.
class FakeResultSound final : public hwio::gui::IResultSound {
public:
    explicit FakeResultSound(std::shared_ptr<std::vector<hwio::gui::ResultSoundKind>> played)
        : m_played(std::move(played)) {}
    void play(hwio::gui::ResultSoundKind kind) override { m_played->push_back(kind); }

private:
    std::shared_ptr<std::vector<hwio::gui::ResultSoundKind>> m_played;
};

TEST_F(StickerToolsTest, BatchResultSoundAsksThePlayerOnlyWhileTheSettingIsOn) {
    using hwio::gui::ResultSoundKind;
    auto played = std::make_shared<std::vector<ResultSoundKind>>();
    ASSERT_TRUE(openSticker());
    app().setResultSound(std::make_unique<FakeResultSound>(played));
    EXPECT_EQ(hwio::gui::resultSoundKindOf(QStringLiteral("written")), ResultSoundKind::Done);
    EXPECT_EQ(hwio::gui::resultSoundKindOf(QStringLiteral("unchanged")), ResultSoundKind::Done);
    EXPECT_EQ(hwio::gui::resultSoundKindOf(QStringLiteral("failed")), ResultSoundKind::Failed);
    EXPECT_EQ(hwio::gui::resultSoundKindOf(QStringLiteral("not_confirmed")),
              ResultSoundKind::Failed);

    StickerBatchViewModel& batch = *tools()->batch();
    batch.setMode(QStringLiteral("change"));
    auto [measurement, report] = batchRow(*batch.form(), "interval_report");
    ASSERT_NE(measurement, nullptr);
    measurement->setValue(report, QStringLiteral("600"));
    // Off (the default): a result plays nothing.
    batch.start();
    ASSERT_TRUE(waitFor([&] { return batch.changedCount() == 1; }, readWait));
    EXPECT_TRUE(played->empty());

    // On: a written STICKER is "done", one without a key "failed".
    ASSERT_TRUE(app().settingsStore()->setValue(QStringLiteral("sticker/batchSound"), true));
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return !batch.waitingForRemoval(); }, readWait));
    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return batch.changedCount() == 2; }, readWait));
    ASSERT_EQ(played->size(), 1U);
    EXPECT_EQ(played->front(), ResultSoundKind::Done);
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return !batch.waitingForRemoval(); }, readWait));
    api().setTag(picc, makeSticker(2162190499)); // no key saved
    ASSERT_TRUE(waitFor([&] { return played->size() == 2; }, readWait));
    EXPECT_EQ(played->back(), ResultSoundKind::Failed);
    batch.stop();
}

TEST_F(StickerToolsTest, BatchChangeWritesOnlyTheDifferencesAndAStickerPlacedAgainIsAlreadySet) {
    ASSERT_TRUE(openSticker());
    std::shared_ptr<FakeSt25dv> front = stickerPtr();
    StickerBatchViewModel& batch = *tools()->batch();
    batch.setMode(QStringLiteral("change"));
    StickerConfigViewModel& form = *batch.form();
    auto [measurement, report] = batchRow(form, "interval_report");
    ASSERT_NE(measurement, nullptr);
    measurement->setValue(report, QStringLiteral("600"));
    ASSERT_TRUE(batch.canStart());
    batch.start();
    EXPECT_TRUE(batch.scanning());
    EXPECT_FALSE(form.editable()); // locked while the run uses it
    // The tab's STICKER first: written, no wait for the restart.
    ASSERT_TRUE(waitFor([&] { return batch.changedCount() == 1; }, readWait));
    const StickerBatchViewModel::Row& first = batch.rows().front();
    EXPECT_EQ(first.serial, frontDoor);
    EXPECT_EQ(first.state, QStringLiteral("written"));
    EXPECT_EQ(first.status, QStringLiteral("Settings changed: 1. The STICKER restarts."));
    EXPECT_EQ(setParams(*front), 1);
    EXPECT_EQ(batch.lastResult(), QStringLiteral("written"));
    EXPECT_TRUE(batch.waitingForRemoval());
    EXPECT_TRUE(waitFor([&] { return !front->mbEn(); }, readWait)); // the session ended

    // Lifted, the next STICKER (another value): written too.
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return !batch.waitingForRemoval(); }, readWait));
    auto back = makeSticker(backDoor);
    api().setTag(picc, back);
    ASSERT_TRUE(waitFor([&] { return batch.changedCount() == 2; }, readWait));
    EXPECT_EQ(app().tabs()->count(), 1);

    // The first one placed again: read, already set, nothing written.
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return !batch.waitingForRemoval(); }, readWait));
    api().setTag(picc, front);
    ASSERT_TRUE(waitFor([&] { return batch.unchangedCount() == 1; }, readWait));
    EXPECT_EQ(batch.count(), 2);
    EXPECT_EQ(batch.rows().front().state, QStringLiteral("unchanged"));
    EXPECT_EQ(batch.rows().front().status, QStringLiteral("Already has these settings."));
    EXPECT_EQ(setParams(*front), 1);
    EXPECT_EQ(batch.countersText(), QStringLiteral("Changed 1 · Already set 1 · Failed 0"));

    // The run continues over a tab switch.
    app().newTab();
    EXPECT_TRUE(batch.scanning());
    app().setCurrentTab(0);

    // The report: one row per STICKER, never a key or a value.
    ASSERT_TRUE(batch.canExportReport());
    const std::filesystem::path csv = root() / "report.csv";
    ASSERT_TRUE(batch.exportReport(fileUrl(csv)));
    const QString text = readFile(csv);
    EXPECT_TRUE(text.startsWith(QStringLiteral("serial,name,result,changed_settings,error,time")));
    EXPECT_TRUE(text.contains(QStringLiteral("2162190413,Front door,unchanged,,,")));
    EXPECT_TRUE(text.contains(
        QStringLiteral("2162190414,Back door,written,application.interval_report,,")));
    EXPECT_FALSE(text.contains(QStringLiteral("000102030405060708090a0b0c0d0e0f")));
    EXPECT_FALSE(text.contains(QStringLiteral("600")));

    batch.stop();
    EXPECT_FALSE(batch.scanning());
    EXPECT_FALSE(tab(0).isBusy());
    EXPECT_TRUE(form.editable());
}

TEST_F(StickerToolsTest, BatchFailuresAreRowsAndTheRunGoesOnInBothModes) {
    ASSERT_TRUE(openSticker());
    StickerBatchViewModel& batch = *tools()->batch();
    const auto failedRow = [&batch](std::optional<std::uint32_t> serial) {
        const auto& rows = batch.rows();
        const auto it = std::ranges::find_if(rows, [serial](const StickerBatchViewModel::Row& r) {
            return r.serial == serial && r.state == QLatin1String("failed") && r.result &&
                   r.result->error;
        });
        return it != rows.end() ? &*it : nullptr;
    };
    for (const char* mode : {"change", "read"}) {
        SCOPED_TRACE(mode);
        batch.clear();
        batch.setMode(QString::fromLatin1(mode));
        auto [measurement, report] = batchRow(*batch.form(), "interval_report");
        ASSERT_NE(measurement, nullptr);
        measurement->setValue(report, QStringLiteral("600"));
        api().setTag(picc, nullptr);
        // The tab saw its STICKER leave (its session only frees the reader then).
        ASSERT_TRUE(waitFor(
            [&] {
                return tab(0).sticker()->state() != StickerTabViewModel::Ready && batch.canStart();
            },
            readWait));
        batch.start();
        // Firmware 1.4: a failed row without a serial; the run goes on.
        api().setTag(picc,
                     makeSticker(backDoor, 3, [](FakeStickerOptions& o) { o.mbEnSticks = false; }));
        ASSERT_TRUE(waitFor([&] { return failedRow(std::nullopt) != nullptr; }, readWait));
        const StickerBatchViewModel::Row* legacy = failedRow(std::nullopt);
        EXPECT_FALSE(legacy->hint.isEmpty());
        EXPECT_EQ(errorOf(legacy), hwio::ErrorCode::StickerLegacyFirmware);
        EXPECT_TRUE(batch.scanning());
        EXPECT_FALSE(batch.error().valid());
        // A wrong key: a failed row of that serial.
        api().setTag(picc, nullptr);
        ASSERT_TRUE(waitFor([&] { return !batch.waitingForRemoval(); }, readWait));
        api().setTag(picc, makeSticker(backDoor, 3, [](FakeStickerOptions& o) {
                         o.secretKeyHex = "ffeeddccbbaa99887766554433221100";
                     }));
        ASSERT_TRUE(waitFor([&] { return failedRow(backDoor) != nullptr; }, readWait));
        EXPECT_EQ(errorOf(failedRow(backDoor)), hwio::ErrorCode::StickerRejected);
        EXPECT_EQ(batch.failedCount(), 2);
        if (QLatin1String(mode) == QLatin1String("change")) {
            // No key saved: a failed row (Read mode lists it as unknown).
            constexpr std::uint32_t stranger = 1234;
            api().setTag(picc, nullptr);
            ASSERT_TRUE(waitFor([&] { return !batch.waitingForRemoval(); }, readWait));
            api().setTag(picc, makeSticker(stranger));
            ASSERT_TRUE(waitFor([&] { return failedRow(stranger) != nullptr; }, readWait));
            EXPECT_EQ(errorOf(failedRow(stranger)), hwio::ErrorCode::StickerUnknownDevice);
        }
        EXPECT_TRUE(batch.scanning());
        batch.stop();
    }
}

// ---- step 2: templates --------------------------------------------------------------------------

TEST_F(StickerToolsTest, TemplatesFromTheStickerFromTheFormEmptyAndFromHex) {
    ASSERT_TRUE(openSticker());
    StickerTemplatesViewModel& t = *templates();
    EXPECT_EQ(t.directory(), templatesDir());
    // The page opens as a global row (like Settings) also without a device.
    app().openGlobalPage(QString::fromLatin1(StickerTemplatesViewModel::pageId));
    EXPECT_EQ(app().globalPage(), QString::fromLatin1(StickerTemplatesViewModel::pageId));
    EXPECT_EQ(app().tabs()->rowTotal(), 2);
    ASSERT_EQ(t.sources().size(), 1);
    EXPECT_EQ(t.source(), 0);

    // Inline validation.
    EXPECT_FALSE(t.nameError(QString()).isEmpty());
    EXPECT_FALSE(t.nameError(QString(101, QLatin1Char('x'))).isEmpty());
    EXPECT_TRUE(t.nameError(QStringLiteral("Office")).isEmpty());

    ASSERT_TRUE(t.newFromDevice(QStringLiteral("Office")));
    ASSERT_TRUE(waitFor([&] { return !t.reading(); }, readWait));
    ASSERT_EQ(t.templates()->count(), 1) << t.error().message().toStdString();
    EXPECT_FALSE(t.nameError(QStringLiteral("Office")).isEmpty()); // exists
    EXPECT_EQ(t.templates()
                  ->data(t.templates()->index(0), hwio::gui::StickerTemplateListModel::SourceRole)
                  .toString(),
              QStringLiteral("2162190413"));

    // From the form: also values not saved yet (the templates row is current: tab 0 by index).
    StickerConfigViewModel* form = config(0);
    const int row = form->measurement()->rowOf(QStringLiteral("interval_report"));
    ASSERT_GE(row, 0);
    form->measurement()->setValue(row, QStringLiteral("1800"));
    ASSERT_TRUE(t.newFromForm(QStringLiteral("Half hour")));
    std::optional<hwio::sticker::formats::ConfigTemplate> halfHour;
    for (const auto& entry : t.list()) {
        if (entry.name == "Half hour") {
            halfHour = entry;
        }
    }
    ASSERT_TRUE(halfHour);
    const hwio::sticker::Setting* report = hwio::sticker::findSetting("interval_report");
    const auto halfHourConfig = halfHour.value_or(hwio::sticker::formats::ConfigTemplate{}).config;
    EXPECT_EQ(std::get<std::uint32_t>(*halfHourConfig.find(groupOf(*report), report->field)),
              1800U);

    // From hex: validated as typed.
    EXPECT_FALSE(t.hexError(QStringLiteral("xyz")).isEmpty());
    EXPECT_FALSE(t.hexError(QString()).isEmpty());
    const QString hex = t.hexOf(QStringLiteral("Half hour"));
    EXPECT_TRUE(t.hexError(hex).isEmpty());
    EXPECT_FALSE(t.newFromHex(QStringLiteral("Half hour"), hex)); // the name exists
    ASSERT_TRUE(t.newFromHex(QStringLiteral("Shared"), hex));
    EXPECT_EQ(t.templates()->count(), 3);

    // Empty: the editor opens; an empty template cannot be saved.
    ASSERT_TRUE(t.newEmpty(QStringLiteral("Manual")));
    EXPECT_TRUE(t.editing());
    EXPECT_TRUE(t.editingNew());
    EXPECT_FALSE(t.canSaveEdit());
    EXPECT_FALSE(t.editErrorText().isEmpty());
    StickerConfigViewModel& editor = *t.editor();
    EXPECT_TRUE(editor.templateMode());
    EXPECT_EQ(editor.keys()->count(), 0); // a template never carries keys
    EXPECT_EQ(editor.measurement()->rowOf(QStringLiteral("interval_sample")) >= 0, true);
    editor.measurement()->setValue(editor.measurement()->rowOf(QStringLiteral("interval_report")),
                                   QStringLiteral("600"));
    EXPECT_TRUE(t.canSaveEdit());
    ASSERT_TRUE(t.saveEdit());
    EXPECT_FALSE(t.editingNew());
    t.closeEditor();
    EXPECT_FALSE(t.editing());
    EXPECT_EQ(t.templates()->count(), 4);
}

TEST_F(StickerToolsTest, TemplateRenameDeleteExportImportAndMigrationNotes) {
    app();
    StickerTemplatesViewModel& t = *templates();
    saveIntervalTemplate("Office", 900);
    saveIntervalTemplate("Lab", 300);
    // Rename inline: validated (empty, an existing name), then done.
    EXPECT_FALSE(t.nameError(QStringLiteral("Lab"), QStringLiteral("Office")).isEmpty());
    EXPECT_TRUE(t.nameError(QStringLiteral("Office"), QStringLiteral("Office")).isEmpty());
    EXPECT_FALSE(t.rename(QStringLiteral("Office"), QStringLiteral("Lab")));
    EXPECT_FALSE(t.rename(QStringLiteral("Office"), QStringLiteral("  ")));
    ASSERT_TRUE(t.rename(QStringLiteral("Office"), QStringLiteral("Head office")));
    EXPECT_FALSE(t.hexOf(QStringLiteral("Head office")).isEmpty());
    EXPECT_TRUE(t.hexOf(QStringLiteral("Office")).isEmpty());
    EXPECT_EQ(t.templates()->count(), 2);

    // Export as a file, delete, import it again.
    const std::filesystem::path file = root() / "head-office.json";
    ASSERT_TRUE(t.exportFile(QStringLiteral("Head office"), fileUrl(file)));
    EXPECT_TRUE(readFile(file).contains(QStringLiteral("payload_b64")));
    ASSERT_TRUE(t.remove(QStringLiteral("Head office")));
    EXPECT_EQ(t.templates()->count(), 1);
    ASSERT_TRUE(t.importFile(fileUrl(file)));
    EXPECT_EQ(t.templates()->count(), 2);

    // A template of older firmware: what the migration changed is shown until seen.
    const std::filesystem::path old = root() / "templates" / "old-kit.json";
    {
        QFile out(QString::fromStdU16String(old.u16string()));
        ASSERT_TRUE(out.open(QIODevice::WriteOnly));
        out.write(R"({"name": "Old kit", "payload_b64": "MgIoAzoLCAEYASAAOAGYAQA=",)"
                  R"( "created_at": "2025-01-01T00:00:00Z", "schema": 1})");
    }
    t.refresh();
    int oldRow = -1;
    for (int i = 0; i < t.templates()->count(); ++i) {
        if (t.templates()
                ->data(t.templates()->index(i), hwio::gui::StickerTemplateListModel::NameRole)
                .toString() == QStringLiteral("Old kit")) {
            oldRow = i;
        }
    }
    ASSERT_GE(oldRow, 0);
    EXPECT_FALSE(
        t.templates()
            ->data(t.templates()->index(oldRow), hwio::gui::StickerTemplateListModel::MigrationRole)
            .toStringList()
            .isEmpty());
    ASSERT_TRUE(t.edit(QStringLiteral("Old kit")));
    EXPECT_FALSE(t.editorNotes().isEmpty());
    t.closeEditor();
    t.dismissNotes(QStringLiteral("Old kit"));
    for (const auto& entry : t.list()) {
        EXPECT_TRUE(entry.migrationNotes.empty()) << entry.name;
    }
}

TEST_F(StickerToolsTest, TemplateAlarmsAreEditedWithTheGlobalAlarmWizard) {
    app();
    StickerTemplatesViewModel& t = *templates();
    saveIntervalTemplate("Office", 900);
    // Not without an open template.
    EXPECT_FALSE(
        app().launcher()->start(QStringLiteral("sticker-template-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    ASSERT_TRUE(t.edit(QStringLiteral("Office")));
    ASSERT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-template-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    ASSERT_TRUE(app().globalWizard()->isOpen()); // the global instance (ADR-0457 point 5)
    EXPECT_TRUE(t.editor()->alarmWizardOpen());
    EXPECT_TRUE(t.editor()->unsavedChanges()); // ADR-0456
    EXPECT_FALSE(t.canSaveEdit());
    auto* wizard = qobject_cast<StickerAlarmWizard*>(app().globalWizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    EXPECT_EQ(wizard->id(), QStringLiteral("sticker-template-alarm"));
    app().globalWizard()->primary(); // Sensor -> Value
    app().globalWizard()->primary(); // Value -> Condition
    ASSERT_EQ(wizard->step(), StickerAlarmWizard::Step::Condition);
    wizard->setLowText(QStringLiteral("10"));
    wizard->setHighText(QStringLiteral("30"));
    wizard->setDwellText(QStringLiteral("60"));
    app().globalWizard()->primary(); // Finish
    ASSERT_TRUE(waitFor([&] { return !app().globalWizard()->isOpen(); }));
    EXPECT_EQ(t.editor()->alarmList()->count(), 1);
    ASSERT_TRUE(t.canSaveEdit());
    ASSERT_TRUE(t.saveEdit());
    const auto saved = t.list().front();
    EXPECT_TRUE(hwio::sticker::formats::templateSections(saved.config)
                    .contains(hwio::sticker::formats::TemplateSection::Alarms));

    // Closing the editor with an open alarm wizard asks; Discard cancels the wizard.
    ASSERT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-template-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("edit")},
                                            {QStringLiteral("index"), 0}}));
    QString asked;
    QObject::connect(&t, &StickerTemplatesViewModel::discardConfirmationNeeded,
                     [&asked](const QString& text) { asked = text; });
    t.closeEditor(false);
    EXPECT_FALSE(asked.isEmpty());
    EXPECT_TRUE(t.editing());
    t.closeEditor(true);
    EXPECT_FALSE(t.editing());
    EXPECT_TRUE(waitFor([&] { return !app().globalWizard()->isOpen(); }));
}

// ADR-0457 point 5: the templates page is a row like Settings; both can be open.
TEST_F(StickerToolsTest, TemplatesAndSettingsAreGlobalRowsAfterTheDeviceTabs) {
    AppViewModel& a = app();
    const QString templatesPage = QString::fromLatin1(StickerTemplatesViewModel::pageId);
    a.openSettings();
    a.openGlobalPage(templatesPage);
    EXPECT_EQ(a.globalPage(), templatesPage);
    EXPECT_EQ(a.tabs()->rowTotal(), 3);
    EXPECT_EQ(a.tabs()->globalRow(templatesPage), 2);
    a.newTab(); // a device row goes before the global rows
    EXPECT_EQ(a.tabs()->globalRow(templatesPage), 3);
    a.openGlobalPage(templatesPage);
    EXPECT_EQ(a.currentTab(), 3);
    a.closeSettings(); // the current templates row moves up
    EXPECT_EQ(a.globalPage(), templatesPage);
    EXPECT_EQ(a.currentTab(), 2);
    a.closeTab(2); // closing the row like a tab
    EXPECT_TRUE(a.globalPage().isEmpty());
    EXPECT_EQ(a.tabs()->rowTotal(), 2);
}

// ---- step 2: the "Apply template" wizard --------------------------------------------------------

TEST_F(StickerToolsTest, ApplyTemplateReviewsTheDifferencesAndWrites) {
    ASSERT_TRUE(openSticker());
    saveIntervalTemplate("Half hour", 1800);
    ASSERT_TRUE(app().launcher()->start(QStringLiteral("sticker-apply-template"), -1));
    auto* wizard = qobject_cast<StickerApplyTemplateWizard*>(tab().wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    EXPECT_EQ(wizard->step(), StickerApplyTemplateWizard::Step::Choose);
    EXPECT_EQ(wizard->current().choices.size(), 1);
    tab().wizard()->primary(); // choose -> read
    ASSERT_TRUE(waitFor([&] { return wizard->step() == StickerApplyTemplateWizard::Step::Review; },
                        readWait));
    EXPECT_EQ(wizard->changedCount(), 1);
    ASSERT_EQ(wizard->differences().size(), 1);
    const QVariantMap row = wizard->differences().front().toMap();
    EXPECT_EQ(row.value(QStringLiteral("value")).toString(), QStringLiteral("1800 s"));
    EXPECT_TRUE(row.value(QStringLiteral("changed")).toBool());
    tab().wizard()->primary(); // write
    EXPECT_EQ(wizard->step(), StickerApplyTemplateWizard::Step::Write);
    EXPECT_TRUE(tab().isBusy());
    EXPECT_FALSE(wizard->busyCancelText().isEmpty());
    ASSERT_TRUE(waitFor([&] { return wizard->step() == StickerApplyTemplateWizard::Step::Result; },
                        readWait));
    EXPECT_TRUE(wizard->succeeded()) << wizard->error().message().toStdString();
    EXPECT_FALSE(tab().isBusy());
    tab().wizard()->primary(); // Close
    ASSERT_TRUE(waitFor([&] { return !tab().wizard()->isOpen(); }));
    // The Configuration page reads the device again after the restart.
    StickerConfigViewModel* form = config();
    EXPECT_TRUE(waitFor(
        [&] {
            return !form->reading() && role(form->measurement(), "interval_report",
                                            StickerConfigSectionModel::ValueRole)
                                               .toString() == QStringLiteral("1800");
        },
        readWait));
}

TEST_F(StickerToolsTest, ApplyTemplateCancelWhileReadingWritesNothing) {
    ASSERT_TRUE(openSticker());
    saveIntervalTemplate("Half hour", 1800);
    ASSERT_TRUE(app().launcher()->start(
        QStringLiteral("sticker-apply-template"), -1,
        QVariantMap{{QStringLiteral("template"), QStringLiteral("Half hour")}}));
    auto* wizard = qobject_cast<StickerApplyTemplateWizard*>(tab().wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    tab().wizard()->primary(); // read
    EXPECT_TRUE(wizard->busy());
    EXPECT_TRUE(wizard->busyCancelText().isEmpty()); // reading is cancelled without asking
    tab().wizard()->cancel();
    ASSERT_TRUE(waitFor([&] { return !tab().wizard()->isOpen(); }));
    EXPECT_FALSE(tab().isBusy());
    hwio::gui::test::spin(500ms);
    EXPECT_TRUE(tab().sticker()->canRun());
    // Refused without a STICKER tab and with unknown arguments.
    EXPECT_FALSE(app().launcher()->start(QStringLiteral("sticker-apply-template"), -1,
                                         QVariantMap{{QStringLiteral("mode"), 1}}));
}

// ---- step 4: config files -----------------------------------------------------------------------

TEST_F(StickerToolsTest, ConfigFileExportAndImportFillTheFormOnly) {
    ASSERT_TRUE(openSticker());
    StickerConfigViewModel& form = *config();
    ASSERT_TRUE(form.canExport());
    EXPECT_TRUE(form.exportFileName().startsWith(QStringLiteral("sticker-2162190413-")));
    const std::filesystem::path json = root() / "front.json";
    ASSERT_TRUE(form.exportToFile(fileUrl(json)));
    const QString exported = readFile(json);
    EXPECT_TRUE(exported.contains(QStringLiteral("com.hardwario.sticker.config-export")));
    EXPECT_TRUE(exported.contains(QStringLiteral("2162190413")));
    EXPECT_FALSE(exported.contains(QStringLiteral("appSKey"), Qt::CaseInsensitive));
    EXPECT_FALSE(exported.contains(QStringLiteral("nwkKey"), Qt::CaseInsensitive));
    const std::filesystem::path csv = root() / "front.csv";
    ASSERT_TRUE(form.exportToFile(fileUrl(csv)));
    EXPECT_TRUE(readFile(csv).startsWith(QStringLiteral("serial,")));

    // Import: the form changes, nothing is sent.
    const int row = form.measurement()->rowOf(QStringLiteral("interval_report"));
    form.measurement()->setValue(row, QStringLiteral("1200"));
    ASSERT_TRUE(form.hasChanges());
    ASSERT_TRUE(form.importFromFile(fileUrl(json)));
    EXPECT_FALSE(form.hasChanges()); // back to the values of the file (= the device)
    EXPECT_TRUE(form.importNotes().isEmpty());
    form.measurement()->setValue(row, QStringLiteral("1200"));
    ASSERT_TRUE(form.exportToFile(fileUrl(json))); // the read values, not the form
    form.revert();
    form.confirmDiscard(QStringLiteral("revert"));
    EXPECT_FALSE(form.hasChanges());

    // Another STICKER's file is refused.
    const std::filesystem::path other = root() / "other.json";
    {
        QFile out(QString::fromStdU16String(other.u16string()));
        ASSERT_TRUE(out.open(QIODevice::WriteOnly));
        out.write(R"({"format": "com.hardwario.sticker.config-export", "schema": 1,)"
                  R"( "exported_at": "2026-12-01T00:00:00Z", "devices": [)"
                  R"({"serial": 1, "config": {"application": {"intervalReport": 600}}},)"
                  R"({"serial": 2, "config": {"application": {"intervalReport": 700}}}]})");
    }
    EXPECT_FALSE(form.importFromFile(fileUrl(other)));
    EXPECT_TRUE(form.error().valid());
    EXPECT_FALSE(form.hasChanges());
    form.dismissError();
}

// ---- step 6: 1-Wire slots -----------------------------------------------------------------------

TEST_F(StickerToolsTest, W1SlotsReadScanAssignSwapClearAndSaveInOneWrite) {
    const auto rom = [](std::uint8_t last) {
        return hwio::sticker::proto::Bytes{
            std::byte{0x28}, std::byte{0xFF}, std::byte{0x00}, std::byte{0x11},
            std::byte{0x22}, std::byte{0x33}, std::byte{0x44}, static_cast<std::byte>(last)};
    };
    tweakNextSticker([&rom](FakeStickerOptions& o) { o.w1Roms = {rom(0xA1), rom(0xB2)}; });
    ASSERT_TRUE(openSticker());
    StickerW1SlotsViewModel& w1 = *tools()->w1();
    ASSERT_TRUE(w1.canRead());
    w1.read();
    ASSERT_TRUE(waitFor([&] { return w1.hasSlots() && !w1.busy(); }, readWait));
    ASSERT_EQ(w1.slotRows().size(), 4);
    EXPECT_TRUE(w1.slotRows().front().toMap().value(QStringLiteral("empty")).toBool());
    w1.scan();
    ASSERT_TRUE(waitFor([&] { return w1.scannedOnce() && !w1.busy(); }, readWait));
    ASSERT_EQ(w1.scanned().size(), 2);
    const QString a = w1.scanned().at(0).toMap().value(QStringLiteral("rom")).toString();
    const QString b = w1.scanned().at(1).toMap().value(QStringLiteral("rom")).toString();
    EXPECT_EQ(a, QStringLiteral("28FF0011223344A1"));
    w1.assign(1, a);
    w1.assign(2, b);
    w1.assign(3, a); // moves: a ROM sits in one slot at most
    const auto romOf = [&w1](int slot) {
        return w1.slotRows().at(slot - 1).toMap().value(QStringLiteral("rom")).toString();
    };
    EXPECT_EQ(romOf(1), QString());
    EXPECT_EQ(romOf(3), a);
    w1.swap(2, 3);
    EXPECT_EQ(romOf(2), a);
    EXPECT_EQ(romOf(3), b);
    w1.clear(3);
    EXPECT_EQ(romOf(3), QString());
    EXPECT_TRUE(w1.hasChanges());

    // The guard: Back and closing the tab ask.
    QString asked;
    QObject::connect(&w1, &StickerW1SlotsViewModel::discardConfirmationNeeded,
                     [&asked](const QString& action, const QString&) { asked = action; });
    EXPECT_FALSE(w1.guardLeave(QStringLiteral("back")));
    EXPECT_EQ(asked, QStringLiteral("back"));
    EXPECT_FALSE(tab().unsavedChangesText().isEmpty());
    w1.read(); // asks too
    EXPECT_EQ(asked, QStringLiteral("read"));

    // One set_param with save.
    ASSERT_TRUE(w1.canSave());
    w1.save();
    EXPECT_TRUE(tab().isBusy());
    ASSERT_TRUE(waitFor([&] { return !w1.busy() && !tab().isBusy(); }, readWait));
    EXPECT_FALSE(w1.error().valid()) << w1.error().message().toStdString();
    EXPECT_FALSE(w1.hasChanges());
    EXPECT_TRUE(tab().unsavedChangesText().isEmpty());
    ASSERT_TRUE(waitFor([&] { return w1.canRead(); }, readWait));
    w1.read();
    ASSERT_TRUE(waitFor([&] { return !w1.busy(); }, readWait));
    EXPECT_EQ(romOf(2), a); // read back from the STICKER
    EXPECT_TRUE(w1.guardLeave(QStringLiteral("back")));
}

// ---- step 7: LoRaWAN keys -----------------------------------------------------------------------

TEST_F(StickerToolsTest, LrwKeysAreMaskedUntilShownAndExportedOnlyOnRequest) {
    ASSERT_TRUE(openSticker());
    StickerLrwKeysViewModel& keys = *tools()->lrwKeys();
    keys.read();
    ASSERT_TRUE(waitFor([&] { return !keys.reading() && keys.count() == 1; }, readWait));
    const QVariantList fields =
        keys.devices().front().toMap().value(QStringLiteral("fields")).toList();
    ASSERT_FALSE(fields.isEmpty());
    QString secretKey;
    for (const QVariant& field : fields) {
        const QVariantMap f = field.toMap();
        if (f.value(QStringLiteral("secret")).toBool()) {
            EXPECT_FALSE(f.value(QStringLiteral("revealed")).toBool());
            EXPECT_FALSE(f.value(QStringLiteral("value")).toString().contains(QLatin1Char('0')));
            secretKey = f.value(QStringLiteral("key")).toString();
        }
    }
    ASSERT_FALSE(secretKey.isEmpty());
    keys.reveal(QStringLiteral("2162190413"), secretKey, true);
    bool shown = false;
    for (const QVariant& field :
         keys.devices().front().toMap().value(QStringLiteral("fields")).toList()) {
        if (field.toMap().value(QStringLiteral("key")).toString() == secretKey) {
            shown = field.toMap().value(QStringLiteral("revealed")).toBool();
        }
    }
    EXPECT_TRUE(shown);
    // A second read of the same STICKER replaces its entry.
    keys.read();
    ASSERT_TRUE(waitFor([&] { return !keys.reading(); }, readWait));
    EXPECT_EQ(keys.count(), 1);

    for (const char* name : {"keys.json", "keys.csv", "keys.txt"}) {
        const std::filesystem::path file = root() / name;
        ASSERT_TRUE(keys.exportFile(fileUrl(file))) << name;
        EXPECT_TRUE(readFile(file).contains(QStringLiteral("2162190413"))) << name;
    }
    EXPECT_TRUE(readFile(root() / "keys.txt").contains(QStringLiteral("DevEUI")));
    keys.copyAll();
    keys.clearList();
    EXPECT_EQ(keys.count(), 0);
    EXPECT_TRUE(keys.devices().isEmpty());
}

// ---- step 8: vendor changes ---------------------------------------------------------------------

TEST_F(StickerToolsTest, ChangeKeySavesTheNewKeyFirstAndTheNewKeyIsValid) {
    ASSERT_TRUE(openSticker());
    const std::string before = sticker().secretKeyHex();
    ASSERT_TRUE(app().launcher()->start(QStringLiteral("sticker-change-key"), -1));
    auto* wizard = qobject_cast<StickerKeyChangeWizard*>(tab().wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    EXPECT_EQ(wizard->step(), StickerKeyChangeWizard::Step::Explain);
    tab().wizard()->primary(); // -> confirm
    EXPECT_EQ(wizard->step(), StickerKeyChangeWizard::Step::Confirm);
    EXPECT_TRUE(wizard->confirmText().contains(QStringLiteral("Monitor's database")));
    tab().wizard()->primary(); // the saved key (here the test key file), then the command
    EXPECT_EQ(wizard->step(), StickerKeyChangeWizard::Step::Progress);
    EXPECT_FALSE(wizard->canCancel());
    EXPECT_TRUE(tab().isBusy()); // from the stage on
    // keys.csv is not read while the key change runs: the database thread replaces it (QSaveFile:
    // rename over the file), and on Windows a rename over a file that another handle has open
    // without FILE_SHARE_DELETE (as QFile opens it) fails, so polling it here failed the stage.
    ASSERT_TRUE(
        waitFor([&] { return wizard->step() == StickerKeyChangeWizard::Step::Result; }, readWait));
    EXPECT_TRUE(wizard->succeeded()) << wizard->resultText().toStdString();
    // Staged before the commit: each change copies the file to keys.csv.bak first, so the backup
    // the commit made is the staged file, with the previous key and the new one.
    QString staged; // the Front door row of the staged key file
    for (const QString& line : readFile(root() / "keys.csv.bak").split(QLatin1Char('\n'))) {
        if (line.startsWith(QStringLiteral("serial,"))) {
            EXPECT_TRUE(line.contains(QStringLiteral("previous_secret_key"))) << line.toStdString();
        }
        if (line.startsWith(QStringLiteral("2162190413,"))) {
            staged = line;
        }
    }
    EXPECT_TRUE(staged.contains(QString::fromStdString(before))) << staged.toStdString();
    EXPECT_TRUE(staged.contains(QString::fromStdString(sticker().secretKeyHex())))
        << staged.toStdString();
    EXPECT_EQ(wizard->validKey(), QStringLiteral("new"));
    EXPECT_NE(sticker().secretKeyHex(), before);
    QString row; // the Front door row of the key file
    for (const QString& line : readFile(root() / "keys.csv").split(QLatin1Char('\n'))) {
        if (line.startsWith(QStringLiteral("2162190413,"))) {
            row = line;
        }
    }
    EXPECT_TRUE(row.contains(QString::fromStdString(sticker().secretKeyHex())));
    EXPECT_FALSE(row.contains(QString::fromStdString(before))); // committed: no previous key
    tab().wizard()->primary();
    ASSERT_TRUE(waitFor([&] { return !tab().wizard()->isOpen(); }));
    EXPECT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
}

TEST_F(StickerToolsTest, VendorResetWithAReadOnlyKeyFileSendsNothing) {
    ASSERT_TRUE(openSticker());
    const std::string before = sticker().secretKeyHex();
    const QString keysPath = QString::fromStdU16String((root() / "keys.csv").u16string());
    QFile::setPermissions(keysPath, QFile::ReadOwner);
    QFile::setPermissions(QString::fromStdU16String(root().u16string()),
                          QFile::ReadOwner | QFile::ExeOwner);
    ASSERT_TRUE(app().launcher()->start(QStringLiteral("sticker-vendor-reset"), -1));
    auto* wizard = qobject_cast<StickerKeyChangeWizard*>(tab().wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    // The vendor token is looked up in the database first (asynchronously).
    ASSERT_TRUE(waitFor([&] { return wizard->canPrimary(); }, readWait));
    EXPECT_FALSE(wizard->missingVendorKey());
    const int sent = api().transceiveCount();
    tab().wizard()->primary();
    tab().wizard()->primary();
    // The key is saved asynchronously: the wizard ends once the save failed.
    const bool ended =
        waitFor([&] { return wizard->step() == StickerKeyChangeWizard::Step::Result; }, readWait);
    QFile::setPermissions(QString::fromStdU16String(root().u16string()),
                          QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QFile::setPermissions(keysPath, QFile::ReadOwner | QFile::WriteOwner);
    ASSERT_TRUE(ended);
    EXPECT_EQ(wizard->resultText(),
              QStringLiteral("The new key could not be saved, so nothing was sent to the "
                             "STICKER."));
    EXPECT_EQ(wizard->validKey(), QStringLiteral("old"));
    EXPECT_EQ(api().transceiveCount(), sent); // nothing went to the tag
    EXPECT_EQ(sticker().secretKeyHex(), before);
    EXPECT_FALSE(tab().isBusy());
}

TEST_F(StickerToolsTest, KeyChangeWithAnUnknownOutcomeKeepsBothKeysAndGuidesToDeviceInfo) {
    tweakNextSticker([](FakeStickerOptions& o) { o.retransmitCache = false; });
    ASSERT_TRUE(openSticker());
    const std::string before = sticker().secretKeyHex();
    ASSERT_TRUE(app().launcher()->start(QStringLiteral("sticker-change-key"), -1));
    auto* wizard = qobject_cast<StickerKeyChangeWizard*>(tab().wizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    tab().wizard()->primary();
    // The reply is lost (and not in a retransmit cache): the outcome is unknown.
    sticker().dropReplies(1);
    tab().wizard()->primary();
    ASSERT_TRUE(
        waitFor([&] { return wizard->step() == StickerKeyChangeWizard::Step::Result; }, readWait));
    EXPECT_EQ(wizard->validKey(), QStringLiteral("unknown")) << wizard->resultText().toStdString();
    EXPECT_TRUE(wizard->outcomeUnknown());
    // Both keys stay in the key file (the Front door row has the new and the previous key).
    QString row;
    for (const QString& line : readFile(root() / "keys.csv").split(QLatin1Char('\n'))) {
        if (line.startsWith(QStringLiteral("2162190413,"))) {
            row = line;
        }
    }
    EXPECT_TRUE(row.contains(QString::fromStdString(before)));
    EXPECT_EQ(row.count(QRegularExpression(QStringLiteral("[0-9a-f]{32}"))), 3); // + vendor
    ASSERT_FALSE(wizard->current().actions.isEmpty()); // "Read device info"
    EXPECT_EQ(wizard->current().actions.front().toMap().value(QStringLiteral("id")).toString(),
              QStringLiteral("read-device-info"));
}

// ---- step 9: debug tools ------------------------------------------------------------------------

TEST_F(StickerToolsTest, RawConsoleRefusesLockCommandsWithoutSendingThem) {
    ASSERT_TRUE(openSticker());
    StickerDebugToolsViewModel& debug = *tools()->debug();
    ASSERT_TRUE(debug.canOpenConsole());
    debug.openConsole();
    ASSERT_TRUE(waitFor([&] { return debug.consoleOpen(); }, readWait));
    EXPECT_TRUE(tab().isBusy());
    // A read (get system info) goes out and answers.
    ASSERT_TRUE(debug.send(QStringLiteral("02 2B")));
    ASSERT_TRUE(waitFor([&] { return !debug.sending(); }, readWait));
    EXPECT_TRUE(debug.lines().back().startsWith(QStringLiteral("< ")))
        << debug.lines().back().toStdString();
    // Lock commands never reach the tag (the fake's frame count).
    const int sent = api().transceiveCount();
    for (const char* frame : {"02 22 00", "02 28", "02 2A", "22 22 00"}) {
        EXPECT_FALSE(debug.send(QString::fromLatin1(frame))) << frame;
    }
    EXPECT_EQ(api().transceiveCount(), sent);
    EXPECT_TRUE(debug.lines().back().contains(StickerDebugToolsViewModel::lockRefusalText()));
    EXPECT_FALSE(debug.send(QStringLiteral("zz")));
    // Bounded history.
    for (int i = 0; i < 600; ++i) {
        (void)debug.send(QStringLiteral("02 22 00"));
    }
    EXPECT_EQ(static_cast<std::size_t>(debug.lines().size()), StickerDebugToolsViewModel::maxLines);
    debug.closeConsole();
    EXPECT_FALSE(debug.consoleOpen());
    EXPECT_FALSE(tab().isBusy());
    EXPECT_TRUE(waitFor([&] { return tab().sticker()->canRun(); }, readWait));
}

TEST_F(StickerToolsTest, ClaimToolsValidateTheTokenInlineAndOpenTheClaimWindow) {
    ASSERT_TRUE(openSticker());
    StickerDebugToolsViewModel& debug = *tools()->debug();
    EXPECT_FALSE(debug.tokenError(QString()).isEmpty());
    EXPECT_FALSE(debug.tokenError(QStringLiteral("abc")).isEmpty());
    EXPECT_TRUE(debug.tokenError(QStringLiteral("00112233445566778899aabbccddeeff")).isEmpty());
    EXPECT_FALSE(debug.writeClaimCode(QStringLiteral("xyz")));
    ASSERT_TRUE(debug.canClaim());
    ASSERT_TRUE(debug.writeClaimCode(QStringLiteral("00112233445566778899aabbccddeeff")));
    ASSERT_TRUE(waitFor([&] { return !debug.claiming(); }, readWait));
    EXPECT_FALSE(debug.error().valid()) << debug.error().message().toStdString();
    EXPECT_TRUE(debug.claimText().contains(QStringLiteral("00112233445566778899AABBCCDDEEFF")))
        << debug.claimText().toStdString();
    ASSERT_TRUE(waitFor([&] { return debug.canClaim(); }, readWait));
    debug.rearmClaim();
    ASSERT_TRUE(waitFor([&] { return !debug.claiming(); }, readWait));
    EXPECT_FALSE(debug.claimText().isEmpty());
}

// ---- amendment point 8: only the setup wizard blocks the tabs' wizards ------------------------

TEST_F(StickerToolsTest, ATemplateAlarmWizardDoesNotBlockTheTabsWizardsTheSetupWizardDoes) {
    ASSERT_TRUE(openSticker());
    saveIntervalTemplate("Office", 900);
    StickerTemplatesViewModel& t = *templates();
    ASSERT_TRUE(t.edit(QStringLiteral("Office")));
    ASSERT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-template-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    ASSERT_TRUE(app().globalWizard()->isOpen());
    EXPECT_TRUE(app().launcher()->start(QStringLiteral("sticker-apply-template"), 0));
    EXPECT_TRUE(tab(0).wizard()->isOpen());
    tab(0).wizard()->cancel(true);
    ASSERT_TRUE(waitFor([&] { return !tab(0).wizard()->isOpen(); }));
    EXPECT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-alarm"), 0,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    hwio::gui::test::closeAllWizards(app());
    // The first-run setup still blocks them (ADR-0391).
    ASSERT_TRUE(app().launcher()->start(QStringLiteral("first-run-setup"), -1));
    ASSERT_TRUE(app().globalWizard()->isOpen());
    EXPECT_FALSE(app().launcher()->start(QStringLiteral("sticker-apply-template"), 0));
    EXPECT_FALSE(tab(0).wizard()->isOpen());
}

// ---- amendment point 9: every channel in a template; the device's refusal shown ---------------

TEST_F(StickerToolsTest, TemplateOffersEveryChannelAndApplyShowsTheRefusedSetting) {
    tweakNextSticker([](FakeStickerOptions& o) { o.rejectUntypedW1Targets = true; });
    ASSERT_TRUE(openSticker());
    saveIntervalTemplate("Probes", 900);
    StickerTemplatesViewModel& t = *templates();
    ASSERT_TRUE(t.edit(QStringLiteral("Probes")));
    bool w1History = false;
    for (const QVariant& row : t.editor()->historyChannels()) {
        w1History = w1History || row.toMap()
                                     .value(QStringLiteral("text"))
                                     .toString()
                                     .startsWith(QStringLiteral("s1 · "));
    }
    EXPECT_TRUE(w1History);
    ASSERT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-template-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    auto* wizard = qobject_cast<StickerAlarmWizard*>(app().globalWizard()->wizard());
    ASSERT_NE(wizard, nullptr);
    int w1Option = -1;
    for (const QVariant& option : wizard->sensorOptions()) {
        const int value = option.toMap().value(QStringLiteral("value")).toInt();
        if ((value & 0xFF) == 1 && w1Option < 0) {
            w1Option = value;
        }
    }
    ASSERT_GT(w1Option, 0) << "a 1-Wire slot is offered";
    wizard->setSensorSlot(w1Option);
    EXPECT_EQ(wizard->sensorSlot(), w1Option);
    ASSERT_FALSE(wizard->channelOptions().isEmpty());
    app().globalWizard()->primary(); // Sensor -> Value
    app().globalWizard()->primary(); // Value -> Condition
    ASSERT_EQ(wizard->step(), StickerAlarmWizard::Step::Condition);
    wizard->setLowText(QStringLiteral("10"));
    wizard->setHighText(QStringLiteral("30"));
    wizard->setDwellText(QStringLiteral("60"));
    app().globalWizard()->primary();
    ASSERT_TRUE(waitFor([&] { return !app().globalWizard()->isOpen(); }));
    ASSERT_TRUE(t.saveEdit()) << t.editErrorText().toStdString();
    t.closeEditor(true);

    // The STICKER has no 1-Wire sensor typed: it refuses the alarm; the wizard names it.
    ASSERT_TRUE(app().launcher()->start(
        QStringLiteral("sticker-apply-template"), 0,
        QVariantMap{{QStringLiteral("template"), QStringLiteral("Probes")}}));
    auto* apply = qobject_cast<StickerApplyTemplateWizard*>(tab(0).wizard()->wizard());
    ASSERT_NE(apply, nullptr);
    tab(0).wizard()->primary();
    ASSERT_TRUE(waitFor([&] { return apply->step() == StickerApplyTemplateWizard::Step::Review; },
                        readWait));
    tab(0).wizard()->primary();
    ASSERT_TRUE(waitFor([&] { return apply->step() == StickerApplyTemplateWizard::Step::Result; },
                        readWait));
    EXPECT_FALSE(apply->succeeded());
    EXPECT_TRUE(apply->resultText().contains(QStringLiteral("Alarm 1")))
        << apply->resultText().toStdString();
    EXPECT_TRUE(apply->error().valid());
}

// ---- review fix: an import never replaces a template silently ---------------------------------

TEST_F(StickerToolsTest, ImportingATemplateOfAnExistingNameAsksFirst) {
    app();
    StickerTemplatesViewModel& t = *templates();
    saveIntervalTemplate("Office", 900);
    const std::filesystem::path file = root() / "office.json";
    ASSERT_TRUE(t.exportFile(QStringLiteral("Office"), fileUrl(file)));
    saveIntervalTemplate("Office", 600); // the folder's version differs now
    QString asked;
    QObject::connect(&t, &StickerTemplatesViewModel::replaceConfirmationNeeded,
                     [&asked](const QUrl&, const QString& name) { asked = name; });
    EXPECT_FALSE(t.importFile(fileUrl(file)));
    EXPECT_EQ(asked, QStringLiteral("Office"));
    const hwio::sticker::Setting* report = hwio::sticker::findSetting("interval_report");
    EXPECT_EQ(
        std::get<std::uint32_t>(*t.list().front().config.find(groupOf(*report), report->field)),
        600U);
    ASSERT_TRUE(t.importFile(fileUrl(file), true)); // [Replace]
    EXPECT_EQ(
        std::get<std::uint32_t>(*t.list().front().config.find(groupOf(*report), report->field)),
        900U);
}

// ---- merge 2026-12-02: plan 0043 with plan 0042's automatic re-read, shortcuts and guards ----

// Amendment point 10 with ADR-0459: while the scan holds the reader the tab never reads on its own;
// after Stop with another STICKER on the reader the tab waits for its own STICKER.
TEST_F(StickerToolsTest, BatchScanHoldsTheReaderAndTheTabWaitsForItsOwnStickerAfterStop) {
    ASSERT_TRUE(openSticker());
    StickerTabViewModel& sticker = *tab().sticker();
    StickerBatchViewModel& batch = *tools()->batch();
    bool tabRead = false; // the tab's own instance started a read during the scan
    const QMetaObject::Connection watch =
        QObject::connect(&sticker, &StickerTabViewModel::changed, [&] {
            if (sticker.state() == StickerTabViewModel::Reading) {
                tabRead = true;
            }
        });
    ASSERT_TRUE(batch.canStart());
    batch.start();
    EXPECT_TRUE(tab().holdsNfcReader(QString::fromStdString(picc)));
    ASSERT_TRUE(waitFor([&] { return batch.readCount() == 1; }, readWait));
    EXPECT_FALSE(sticker.hasSession());
    EXPECT_FALSE(sticker.watching()); // held by the scan
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(800ms);
    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return batch.readCount() == 2; }, readWait));
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(800ms);
    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return batch.rows().at(1).reads == 2; }, readWait));
    EXPECT_FALSE(tabRead);
    EXPECT_FALSE(sticker.hasSession());
    EXPECT_EQ(app().tabs()->count(), 1);

    // Stop with the other STICKER on the reader: the hold ends once the scan's session has ended;
    // the tab stays "Not on the reader" and does not read the STICKER lying there.
    batch.stop();
    ASSERT_TRUE(waitFor([&] { return !tab().holdsNfcReader(); }, readWait));
    EXPECT_EQ(sticker.state(), StickerTabViewModel::Absent);
    EXPECT_TRUE(sticker.watching());
    hwio::gui::test::spin(1s);
    EXPECT_FALSE(tabRead);
    EXPECT_FALSE(sticker.hasSession());
    EXPECT_EQ(app().tabs()->count(), 1);

    // Its own STICKER placed back: read in this tab.
    QObject::disconnect(watch);
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(1s);
    api().setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(waitFor([&] { return sticker.canRun(); }, readWait));
    EXPECT_EQ(sticker.serial(), std::optional<std::uint32_t>(frontDoor));
    EXPECT_EQ(app().tabs()->count(), 1);
}

// Another tab watching the same reader does not read either while the scan holds it.
TEST_F(StickerToolsTest, AnotherTabWatchingTheReaderWaitsWhileTheScanRuns) {
    ASSERT_TRUE(openSticker());
    DeviceTabViewModel* first = &tab(0);
    api().setTag(picc, nullptr);
    ASSERT_TRUE(waitFor([&] { return first->sticker()->state() == StickerTabViewModel::Absent; },
                        readWait));
    api().setTag(picc, makeSticker(backDoor));
    ASSERT_TRUE(waitFor([&] { return app().tabs()->count() == 2; }, readWait));
    StickerBatchViewModel& batch = *tools(1)->batch();
    ASSERT_TRUE(waitFor([&] { return batch.canStart(); }, readWait));
    ASSERT_TRUE(first->sticker()->watching());
    batch.start();
    EXPECT_FALSE(first->sticker()->watching());
    ASSERT_TRUE(waitFor([&] { return batch.readCount() == 1; }, readWait));
    // The first tab's STICKER goes to the scan, not to its tab.
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(800ms);
    api().setTag(picc, makeSticker(frontDoor));
    ASSERT_TRUE(waitFor([&] { return batch.readCount() == 2; }, readWait));
    EXPECT_FALSE(first->sticker()->hasSession());
    EXPECT_EQ(app().tabs()->count(), 2);

    batch.stop(); // its STICKER still lies there: read only after it was lifted and placed again
    ASSERT_TRUE(waitFor([&] { return !tab(1).holdsNfcReader(); }, readWait));
    EXPECT_TRUE(first->sticker()->watching());
    hwio::gui::test::spin(1s);
    EXPECT_FALSE(first->sticker()->hasSession());
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(1s);
    api().setTag(picc, makeSticker(frontDoor));
    EXPECT_TRUE(waitFor([&] { return first->sticker()->canRun(); }, readWait));
    EXPECT_EQ(app().tabs()->count(), 2);
}

// The raw NFC console has the reader: a STICKER placed meanwhile is not read by the tab.
TEST_F(StickerToolsTest, RawConsoleHoldsTheReaderAgainstTheAutomaticReRead) {
    ASSERT_TRUE(openSticker());
    StickerTabViewModel& sticker = *tab().sticker();
    StickerDebugToolsViewModel& debug = *tools()->debug();
    debug.openConsole();
    ASSERT_TRUE(waitFor([&] { return debug.consoleOpen(); }, readWait));
    EXPECT_TRUE(tab().holdsNfcReader(QString::fromStdString(picc)));
    EXPECT_FALSE(sticker.watching());
    api().setTag(picc, nullptr);
    hwio::gui::test::spin(1s);
    api().setTag(picc, makeSticker(frontDoor));
    hwio::gui::test::spin(1s);
    EXPECT_FALSE(sticker.hasSession());
    EXPECT_TRUE(debug.consoleOpen());
    debug.closeConsole();
    EXPECT_TRUE(!tab().holdsNfcReader());
    EXPECT_TRUE(waitFor([&] { return sticker.canRun(); }, readWait));
}

// Two tools hold the reader (a scan still ending while the raw console opens): the end of one hold
// keeps the other.
TEST_F(StickerToolsTest, AReaderHoldEndsPerToolNotForAllTools) {
    ASSERT_TRUE(openSticker());
    const QString reader = QString::fromStdString(picc);
    const QObject scan;
    const QObject console;
    tab().holdNfcReader(&scan, reader);
    tab().holdNfcReader(&console, reader);
    EXPECT_FALSE(tab().sticker()->watching());
    tab().holdNfcReader(&scan, {});
    EXPECT_TRUE(tab().holdsNfcReader(reader));
    tab().holdNfcReader(&console, {});
    EXPECT_FALSE(tab().holdsNfcReader());
}

// ADR-0459 with the Tools page and the global "STICKER templates" page: Tools is the fourth page of
// an NFC tab; a global page has no number; Ctrl+N from it shows the last device tab's page.
TEST_F(StickerToolsTest, PageShortcutsNumberTheToolsPageButNotTheTemplatesPage) {
    ASSERT_TRUE(openSticker());
    const QString toolsPage = QString::fromLatin1(StickerToolsViewModel::pageId);
    const QString templatesPage = QString::fromLatin1(StickerTemplatesViewModel::pageId);
    EXPECT_EQ(tab().pageAt(4), toolsPage);
    EXPECT_EQ(tab().pageNumber(toolsPage), 4);
    EXPECT_EQ(tab().pageNumber(templatesPage), 0);
    EXPECT_TRUE(app().shortcuts()->portableText(QStringLiteral("page.") + templatesPage).isEmpty());
    app().openGlobalPage(templatesPage);
    ASSERT_EQ(app().globalPage(), templatesPage);
    app().showPageNumber(4);
    EXPECT_TRUE(app().globalPage().isEmpty());
    EXPECT_EQ(app().currentTab(), 0);
    EXPECT_EQ(tab().currentPage(), toolsPage);
}

// Plan 0042 amendment points 5 and 8 cover the 1-Wire slots' unsaved changes (plan 0043 step 6).
TEST_F(StickerToolsTest, QuitAndChooseAnotherDeviceAskAboutUnsavedW1Slots) {
    tweakNextSticker([](FakeStickerOptions& o) {
        o.w1Roms = {hwio::sticker::proto::Bytes{std::byte{0x28}, std::byte{0xFF}, std::byte{0x00},
                                                std::byte{0x11}, std::byte{0x22}, std::byte{0x33},
                                                std::byte{0x44}, std::byte{0xA1}}};
    });
    ASSERT_TRUE(openSticker());
    StickerW1SlotsViewModel& w1 = *tools()->w1();
    w1.read();
    ASSERT_TRUE(waitFor([&] { return w1.hasSlots() && !w1.busy(); }, readWait));
    w1.scan();
    ASSERT_TRUE(waitFor([&] { return w1.scannedOnce() && !w1.busy(); }, readWait));
    ASSERT_EQ(w1.scanned().size(), 1);
    w1.assign(1, w1.scanned().front().toMap().value(QStringLiteral("rom")).toString());
    ASSERT_TRUE(w1.hasChanges());
    ASSERT_TRUE(config()->unsavedText().isEmpty()); // only the slots are unsaved

    QString quitText;
    QObject::connect(&app(), &AppViewModel::quitDiscardConfirmationNeeded,
                     [&quitText](const QString& text) { quitText = text; });
    EXPECT_FALSE(app().canQuit());
    EXPECT_EQ(quitText, tab().unsavedChangesText());
    EXPECT_FALSE(quitText.isEmpty());

    QString chooseText;
    QObject::connect(&tab(), &DeviceTabViewModel::chooseAnotherConfirmationNeeded,
                     [&chooseText](const QString& text) { chooseText = text; });
    tab().chooseAnotherDevice();
    EXPECT_FALSE(chooseText.isEmpty());
    EXPECT_FALSE(tab().choosing()); // [Stay]
    EXPECT_TRUE(w1.hasChanges());
    tab().discardAndChooseAnotherDevice();
    EXPECT_TRUE(tab().choosing());
    EXPECT_FALSE(w1.hasChanges());
    EXPECT_FALSE(w1.hasSlots()); // the previous STICKER's slots go (never saved to another)
    EXPECT_TRUE(w1.scanned().isEmpty());
    EXPECT_TRUE(app().canQuit());
}

// [Choose another device] (ADR-0459): the history read from the previous STICKER goes, as the
// configuration form does.
TEST_F(StickerToolsTest, ChooseAnotherDeviceDropsTheHistoryOfThePreviousSticker) {
    ASSERT_TRUE(openSticker(frontDoor, 3));
    StickerHistoryViewModel& history = *tools()->history();
    ASSERT_TRUE(history.canStart());
    history.start();
    ASSERT_TRUE(waitFor([&] { return !history.running(); }, readWait));
    ASSERT_EQ(history.records(), 3);
    tab().chooseAnotherDevice();
    ASSERT_TRUE(tab().choosing());
    EXPECT_EQ(history.records(), 0);
    EXPECT_EQ(history.pages(), 0);
    EXPECT_FALSE(history.hasData());
    EXPECT_EQ(history.table()->count(), 0);
}

// Amendment point 8 with plan 0058 (C4): the template's alarm wizard on the global instance does
// not block "Update over J-Link…" (the Connect wizard with the device preselected); setup does.
TEST_F(StickerToolsTest, ATemplateAlarmWizardDoesNotBlockTheUpdateOverJLink) {
    ASSERT_TRUE(openSticker());
    saveIntervalTemplate("Office", 900);
    ASSERT_TRUE(templates()->edit(QStringLiteral("Office")));
    ASSERT_TRUE(
        app().launcher()->start(QStringLiteral("sticker-template-alarm"), -1,
                                QVariantMap{{QStringLiteral("mode"), QStringLiteral("add")}}));
    ASSERT_TRUE(app().globalWizard()->isOpen());
    tab(0).updateStickerOverJLink();
    ASSERT_EQ(app().tabs()->count(), 2);
    EXPECT_TRUE(tab(1).wizard()->isOpen());
    EXPECT_EQ(tab(1).wizard()->wizardId(), QStringLiteral("connect-device"));
    hwio::gui::test::closeAllWizards(app());

    ASSERT_TRUE(app().launcher()->start(QStringLiteral("first-run-setup"), -1));
    tab(0).updateStickerOverJLink();
    ASSERT_EQ(app().tabs()->count(), 3);
    EXPECT_FALSE(tab(2).wizard()->isOpen());
}

} // namespace

// ConsoleViewModel against the fake J-Link library (plan 0005, C1/C4/C5): the tab's log across
// sessions with the shell's markers and no handlers left on an old session, sending and the
// shared history, input states, batch files (pacing, limits, queue-full, stop on disconnect),
// Reset through the session operation (ADR-0062), clear, save view, the session's console file,
// layout, and the review round 1 fixes (K8 history walk, K9 send result and busy batch, K12).

#include "gui_test_support.h"
#include "hwio/core/docs_urls.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/result.h"
#include "hwio/device/command_tree.h"
#include "hwio/device/command_tree_cache.h"
#include "hwio/device/console_line.h"
#include "hwio/device/console_log.h"
#include "hwio/device/device_session.h"
#include "support/test_page_view_model.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/console_line_model.h"
#include "viewmodels/console_settings.h"
#include "viewmodels/console_view_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/history_store.h"
#include "workers/batch_runner.h"

#include <QByteArray>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QLockFile>
#include <QModelIndex>
#include <QObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTime>
#include <QTimeZone>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using hwio::ErrorCode;
using hwio::device::Channel;
using hwio::device::Direction;
using hwio::gui::AppViewModel;
using hwio::gui::BatchRunner;
using hwio::gui::ConsoleLineModel;
using hwio::gui::ConsoleViewModel;
using hwio::gui::DeviceTabViewModel;
using hwio::gui::test::spin;
using hwio::gui::test::TestPageViewModel;
using hwio::gui::test::waitFor;

constexpr const char* consoleScenario = R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"},
                        {"atMs": 0, "buffer": 1, "text": "<inf> app: started\n"}],
             "responses": {"version": "Firmware version: v3.1.0\n"}}},
    {"serialNumber": 801000002, "product": "Test Probe 2",
     "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted B\n"}],
             "responses": {"version": "Firmware version: v9.9.9\n"}}}
  ]})";

// Plan 0021 phase 2: a Zephyr shell that answers `info show`, `help` (with the CONFIG_SHELL_HELP
// marker, ADR-0178) and `lte -h` (the firmware name is unique to these tests: the command tree
// cache is shared by the test processes).
constexpr const char* zephyrShellScenario = R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
             "responses": {
               "info show": "fw-name: hio-test-console-learning\nfw-version: v1.2.3\n",
               "help": "You can try to call commands with <-h> or <--help> parameter for more information.\n\nAvailable commands:\n  app   :Application commands\n  lte   :LTE commands\n",
               "lte -h": "lte - LTE commands\nSubcommands:\n  state  :Get LTE state\n  test   :Test mode\n"}}}
  ]})";

// Plan 0022 (ADR-0178): a Zephyr shell without CONFIG_SHELL_HELP (bare names, no marker). It
// would answer `lte -h`, so a learned `state` would prove that `-h` was sent.
constexpr const char* zephyrShellWithoutHelpScenario = R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
             "responses": {
               "info show": "fw-name: hio-test-console-no-dash-h\nfw-version: v1.2.3\n",
               "help": "Available commands:\n  app\n  lte\n",
               "lte -h": "lte - LTE commands\nSubcommands:\n  state  :Get LTE state\n  test   :Test mode\n"}}}
  ]})";

class ConsoleViewModelTest : public hwio::gui::test::GuiTest {
protected:
    void SetUp() override {
        GuiTest::SetUp();
        useScenario(consoleScenario);
        m_app = makeApp();
        m_tab = m_app->currentTabViewModel();
        ASSERT_TRUE(m_tab->configure(QStringLiteral("chester"), QStringLiteral("app"), 801000001,
                                     QStringLiteral("Test Probe")));
    }
    void TearDown() override {
        m_app.reset();
        GuiTest::TearDown();
    }

    [[nodiscard]] AppViewModel& app() { return *m_app; }
    [[nodiscard]] DeviceTabViewModel& tab() { return *m_tab; }
    [[nodiscard]] ConsoleViewModel& console() { return *consoleOf(*m_tab); }
    [[nodiscard]] static ConsoleViewModel* consoleOf(DeviceTabViewModel& tab) {
        return qobject_cast<ConsoleViewModel*>(tab.pageViewModel(QStringLiteral("console")));
    }

    static bool connectAndWait(DeviceTabViewModel& tab) {
        tab.connectDevice();
        return waitFor([&] { return tab.state() == DeviceTabViewModel::Connected; });
    }

    // Removes the cached command tree of a Zephyr shell scenario's firmware.
    static void forgetCachedTree(const std::string& fwName = "hio-test-console-learning") {
        const hwio::device::CommandTreeCache cache(
            hwio::device::CommandTreeCache::defaultDirectory());
        std::error_code ignored;
        std::filesystem::remove(cache.fileFor({.profileId = "chester",
                                               .targetId = "app",
                                               .fwName = fwName,
                                               .fwVersion = "v1.2.3"}),
                                ignored);
    }

    [[nodiscard]] static QStringList labels(const QVariantList& rows) {
        QStringList result;
        for (const QVariant& row : rows) {
            const QVariantMap map = row.toMap();
            if (map.value(QStringLiteral("kind")).toString() == QStringLiteral("command")) {
                result.append(map.value(QStringLiteral("label")).toString());
            }
        }
        return result;
    }

    [[nodiscard]] std::size_t sentLines(const QString& text) const {
        std::size_t count = 0;
        for (const auto& line :
             m_tab->consoleLog()->linesSince(0, hwio::device::ChannelMask::Shell)) {
            count += line.dir == Direction::In && hwio::toQString(line.text) == text ? 1 : 0;
        }
        return count;
    }

    [[nodiscard]] static QStringList rows(const ConsoleLineModel& model) {
        QStringList texts;
        for (int row = 0; row < model.rowCount(); ++row) {
            texts.append(model.data(model.index(row), ConsoleLineModel::TextRole).toString());
        }
        return texts;
    }

    [[nodiscard]] std::filesystem::path writeFile(const std::string& name,
                                                  const std::string& content) const {
        const std::filesystem::path path = root() / name;
        std::ofstream(path, std::ios::binary) << content;
        return path;
    }

    [[nodiscard]] static QUrl url(const std::filesystem::path& path) {
        return QUrl::fromLocalFile(hwio::toQString(hwio::toUtf8(path)));
    }

private:
    std::unique_ptr<AppViewModel> m_app;
    DeviceTabViewModel* m_tab = nullptr;
};

TEST_F(ConsoleViewModelTest, RegisteredAsTheConsolePage) {
    ASSERT_NE(consoleOf(tab()), nullptr);
    EXPECT_EQ(console().parent(), &tab());
    EXPECT_EQ(app().pageRegistry().find(QStringLiteral("console"))->qml,
              QUrl(QStringLiteral("qrc:/qt/qml/HardwarioMonitor/qml/pages/ConsolePage.qml")));
    // The Console section sits between General (10) and J-Link (30) of plan 0006.
    const auto& sections = app().pageRegistry().settingsSections();
    EXPECT_EQ(
        std::ranges::count_if(
            sections, [](const auto& section) { return section.id == QStringLiteral("console"); }),
        1);
    EXPECT_FALSE(app().shortcuts()->portableText(QStringLiteral("console.find")).isEmpty());
    // F4 is the shell's (review S5): not in the console scope.
    EXPECT_TRUE(app().shortcuts()->portableText(QStringLiteral("console.reconnect")).isEmpty());
    EXPECT_TRUE(app().settingsStore()->isRegistered(QStringLiteral("console/fontSize")));
}

TEST_F(ConsoleViewModelTest, ShowsTheTabsLogAcrossSessions) {
    EXPECT_TRUE(console().showConnectState());
    EXPECT_FALSE(console().inputEnabled());
    EXPECT_EQ(console().inputDisabledReason(), QStringLiteral("Not connected"));

    ASSERT_TRUE(connectAndWait(tab()));
    EXPECT_TRUE(console().inputEnabled());
    EXPECT_FALSE(console().showConnectState());
    ASSERT_TRUE(waitFor(
        [&] { return console().shell()->rowCount() >= 2 && console().log()->rowCount() >= 2; }));
    EXPECT_TRUE(rows(*console().shell()).contains(QStringLiteral("uart:~$ booted A")));
    EXPECT_TRUE(rows(*console().log()).contains(QStringLiteral("<inf> app: started")));
    EXPECT_TRUE(rows(*console().shell()).contains(QStringLiteral("— connected —"))); // the shell's

    // Disconnect: no handlers of the console view model are left on the old session.
    QPointer<hwio::device::DeviceSession> old(tab().session());
    bool checked = false;
    const QMetaObject::Connection check =
        QObject::connect(&tab(), &DeviceTabViewModel::sessionChanged, &tab(), [&] {
            if (old) {
                // The old session still exists here: its signals must not reach the console.
                old->linesDropped(7); // signal
                checked = true;
            }
        });
    tab().disconnectDevice();
    QObject::disconnect(check);
    EXPECT_TRUE(checked);
    EXPECT_EQ(console().droppedLines(), 0U);
    console().refreshNow();
    const int shellRows = console().shell()->rowCount();
    EXPECT_TRUE(rows(*console().shell()).contains(QStringLiteral("— disconnected —")));
    EXPECT_FALSE(console().showConnectState()); // lines are there

    // Connect again: the earlier lines stay (ADR-0063).
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return console().shell()->rowCount() > shellRows + 1; }));
    EXPECT_GE(rows(*console().shell()).count(QStringLiteral("uart:~$ booted A")), 2);
}

TEST_F(ConsoleViewModelTest, SendsAndSharesTheHistoryBetweenTabs) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().send(QStringLiteral("version"));
    ASSERT_TRUE(waitFor([&] {
        return rows(*console().shell()).contains(QStringLiteral("Firmware version: v3.1.0"));
    }));
    EXPECT_TRUE(rows(*console().shell()).contains(QStringLiteral("> version")));

    // A second tab with the same profile/target sees the command (ADR-0058, shared per pair).
    app().newTab();
    DeviceTabViewModel* second = app().currentTabViewModel();
    ASSERT_NE(second, &tab());
    ASSERT_TRUE(second->configure(QStringLiteral("chester"), QStringLiteral("app"), 801000002));
    ConsoleViewModel* other = consoleOf(*second);
    EXPECT_EQ(other->historyPrevious(QStringLiteral("draft")), QStringLiteral("version"));
    EXPECT_EQ(other->historyNext(QStringLiteral("version")), QStringLiteral("draft"));
    EXPECT_EQ(other->historySearch(QStringLiteral("VERS")), QStringList{QStringLiteral("version")});
}

TEST_F(ConsoleViewModelTest, HistoryUpAndDown) {
    ASSERT_TRUE(connectAndWait(tab()));
    for (const char* command : {"a", "b", "c", "b"}) {
        console().send(QString::fromLatin1(command));
    }
    EXPECT_EQ(console().historyPrevious(QStringLiteral("typed")), QStringLiteral("b"));
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("c"));
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("b"));
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("a"));
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("a")); // the oldest stays
    EXPECT_EQ(console().historyNext(QStringLiteral("a")), QStringLiteral("b"));
    EXPECT_EQ(console().historyNext(QStringLiteral("b")), QStringLiteral("c"));
    EXPECT_EQ(console().historyNext(QStringLiteral("c")), QStringLiteral("b"));
    EXPECT_EQ(console().historyNext(QStringLiteral("b")), QStringLiteral("typed")); // the draft
    // Search: newest first, unique.
    EXPECT_EQ(console().historySearch(QString()),
              (QStringList{QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("a")}));
    EXPECT_EQ(console().historySearch(QString(), 2).size(), 2);
}

// 0021 (ADR-0170): the suggestion list (device commands, then history), the ghost text source and
// Tab completion; the two console settings.
TEST_F(ConsoleViewModelTest, SuggestionsAndCompletion) {
    ASSERT_TRUE(connectAndWait(tab()));
    for (const char* command : {"lte test", "led on", "lte config show"}) {
        console().send(QString::fromLatin1(command));
    }
    // History only while no command tree is known.
    QVariantList rows = console().suggestions(QStringLiteral("l"));
    ASSERT_EQ(rows.size(), 3);
    EXPECT_EQ(rows.at(0).toMap().value(QStringLiteral("text")).toString(),
              QStringLiteral("lte config show"));
    EXPECT_EQ(rows.at(0).toMap().value(QStringLiteral("kind")).toString(),
              QStringLiteral("history"));
    EXPECT_EQ(console().suggestion(QStringLiteral("lte t")), QStringLiteral("lte test"));
    EXPECT_TRUE(console().suggestion(QStringLiteral("x")).isEmpty());
    EXPECT_EQ(console().complete(QStringLiteral("l")).value(QStringLiteral("replacement")),
              QStringLiteral("l"));
    EXPECT_FALSE(console().readingCommands());

    // With a command tree (learned in phase 2; set directly here).
    hwio::device::CommandTree tree;
    const std::vector<hwio::device::CommandEntry> top{{.name = "lte", .help = "LTE commands"},
                                                      {.name = "led", .help = "LED commands"}};
    ASSERT_TRUE(tree.setChildren({}, top));
    console().setCommandTree(std::move(tree));
    rows = console().suggestions(QStringLiteral("l"));
    ASSERT_EQ(rows.size(), 5);
    const QVariantMap first = rows.at(0).toMap();
    EXPECT_EQ(first.value(QStringLiteral("kind")).toString(), QStringLiteral("command"));
    EXPECT_EQ(first.value(QStringLiteral("label")).toString(), QStringLiteral("lte"));
    EXPECT_EQ(first.value(QStringLiteral("help")).toString(), QStringLiteral("LTE commands"));
    EXPECT_EQ(first.value(QStringLiteral("text")).toString(), QStringLiteral("lte "));
    const QVariantMap completion = console().complete(QStringLiteral("le"));
    EXPECT_EQ(completion.value(QStringLiteral("replacement")).toString(), QStringLiteral("led "));
    EXPECT_EQ(
        console().complete(QStringLiteral("l")).value(QStringLiteral("candidates")).toStringList(),
        (QStringList{QStringLiteral("lte"), QStringLiteral("led")}));

    // The settings, shared with the CLI console.
    hwio::gui::ConsoleSettings& settings = *console().settings();
    EXPECT_TRUE(settings.suggestions());
    EXPECT_TRUE(settings.readCommandsOnConnect());
    settings.setSuggestions(false);
    settings.setReadCommandsOnConnect(false);
    EXPECT_FALSE(app().settingsStore()->value(QStringLiteral("console/suggestions")).toBool());
    EXPECT_FALSE(
        app().settingsStore()->value(QStringLiteral("console/readCommandsOnConnect")).toBool());
    settings.setSuggestions(true);
    settings.setReadCommandsOnConnect(true);
}

// Plan 0021 phase 2 (A4, C4): `info show` after the attach, the command tree learned with `help`
// on connect and `lte -h` on demand, all silent (not in the console log); cached per firmware.
TEST_F(ConsoleViewModelTest, LearnsTheCommandTreeOnConnect) {
    forgetCachedTree();
    useScenario(zephyrShellScenario);
    QSignalSpy treeChanges(&console(), &ConsoleViewModel::commandTreeChanged);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(
        waitFor([&] { return tab().deviceInfo().value(QStringLiteral("valid")).toBool(); }));
    EXPECT_EQ(tab().deviceInfo().value(QStringLiteral("text")).toString(),
              QStringLiteral("hio-test-console-learning v1.2.3"));
    ASSERT_TRUE(waitFor([&] {
        return !console().readingCommands() &&
               labels(console().suggestions(QStringLiteral("l"))) == QStringList{"lte"};
    }));
    EXPECT_GE(treeChanges.count(), 1);
    EXPECT_EQ(labels(console().suggestions(QStringLiteral("a"))), QStringList{"app"});
    // Subcommands on demand.
    (void)console().suggestions(QStringLiteral("lte "));
    ASSERT_TRUE(waitFor([&] {
        return labels(console().suggestions(QStringLiteral("lte s"))) == QStringList{"state"};
    }));
    EXPECT_EQ(console().complete(QStringLiteral("lte t")).value(QStringLiteral("replacement")),
              QStringLiteral("lte test "));
    // Silent: neither the queries nor their answers are in the console log.
    EXPECT_EQ(sentLines(QStringLiteral("info show")), 0U);
    EXPECT_EQ(sentLines(QStringLiteral("help")), 0U);
    EXPECT_EQ(sentLines(QStringLiteral("lte -h")), 0U);
    EXPECT_FALSE(
        rows(*console().shell()).join('\n').contains(QStringLiteral("Available commands")));
    // A user command still works and is logged.
    EXPECT_TRUE(console().send(QStringLiteral("help")));
    ASSERT_TRUE(waitFor([&] { return sentLines(QStringLiteral("help")) == 1U; }));

    // Disconnect forgets the tree and the device info; the next attach loads the cache.
    tab().disconnectDevice();
    EXPECT_FALSE(tab().deviceInfo().value(QStringLiteral("valid")).toBool());
    EXPECT_TRUE(labels(console().suggestions(QStringLiteral("l"))).isEmpty());
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] {
        return labels(console().suggestions(QStringLiteral("lte s"))) == QStringList{"state"};
    }));
    EXPECT_FALSE(console().readingCommands());
    forgetCachedTree();
}

// Plan 0022 (ADR-0178): without the CONFIG_SHELL_HELP marker in `help` the top-level commands
// are learned (bare names) but `lte -h` is never sent, also not from the cached tree.
TEST_F(ConsoleViewModelTest, NoSubcommandQueryWithoutShellHelp) {
    const std::string fwName = "hio-test-console-no-dash-h";
    forgetCachedTree(fwName);
    useScenario(zephyrShellWithoutHelpScenario);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] {
        return !console().readingCommands() &&
               labels(console().suggestions(QStringLiteral("l"))) == QStringList{"lte"};
    }));
    for (int attach = 0; attach < 2; ++attach) { // learned, then from the cache
        EXPECT_TRUE(labels(console().suggestions(QStringLiteral("lte "))).isEmpty());
        EXPECT_FALSE(console().readingCommands());
        spin(std::chrono::milliseconds(500));
        EXPECT_FALSE(console().readingCommands());
        EXPECT_TRUE(labels(console().suggestions(QStringLiteral("lte s"))).isEmpty());
        EXPECT_EQ(console().complete(QStringLiteral("lt")).value(QStringLiteral("replacement")),
                  QStringLiteral("lte "));
        tab().disconnectDevice();
        ASSERT_TRUE(connectAndWait(tab()));
        ASSERT_TRUE(waitFor([&] {
            return labels(console().suggestions(QStringLiteral("l"))) == QStringList{"lte"};
        }));
    }
    forgetCachedTree(fwName);
}

// Review P7: a refused `info show` (the tab is busy) keeps the known device info and does not
// count as an answer (no deviceInfoQueried, learning is not restarted).
TEST_F(ConsoleViewModelTest, ARefusedInfoQueryKeepsWhatIsKnown) {
    forgetCachedTree();
    useScenario(zephyrShellScenario);
    QSignalSpy queried(&tab(), &DeviceTabViewModel::deviceInfoQueried);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return queried.count() == 1; }));
    ASSERT_TRUE(waitFor([&] { return !console().readingCommands(); }));
    tab().setBusy(QStringLiteral("test"), QStringLiteral("Working…"), QStringLiteral("Stop?"), {});
    tab().refreshDeviceInfo();
    spin(std::chrono::milliseconds(500));
    EXPECT_TRUE(tab().deviceInfo().value(QStringLiteral("valid")).toBool());
    EXPECT_EQ(queried.count(), 1);
    EXPECT_FALSE(console().readingCommands());
    tab().clearBusy(QStringLiteral("test"));
    forgetCachedTree();
}

// Review P3/P4: a disconnect while `info show` runs ends the query without an answer (no device
// info, no learning) and sends nothing more to the released session; the next attach asks again.
TEST_F(ConsoleViewModelTest, ADisconnectDuringTheInfoQueryIgnoresIt) {
    forgetCachedTree();
    useScenario(R"({"libraryVersion": 81000, "probes": [{"serialNumber": 801000001,
        "product": "Test Probe", "rtt": {"responses": {}}}]})");
    QSignalSpy queried(&tab(), &DeviceTabViewModel::deviceInfoQueried);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return tab().shellQueries().running(); }));
    tab().disconnectDevice();
    EXPECT_FALSE(tab().shellQueries().running());
    spin(std::chrono::milliseconds(300));
    EXPECT_EQ(queried.count(), 0);
    EXPECT_FALSE(tab().deviceInfo().value(QStringLiteral("valid")).toBool());
    EXPECT_FALSE(console().readingCommands());
    useScenario(zephyrShellScenario);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return queried.count() == 1; }));
    EXPECT_TRUE(tab().deviceInfo().value(QStringLiteral("valid")).toBool());
    forgetCachedTree();
}

TEST_F(ConsoleViewModelTest, LearnsLazilyWhenReadingOnConnectIsOff) {
    forgetCachedTree();
    useScenario(zephyrShellScenario);
    console().settings()->setReadCommandsOnConnect(false);
    QSignalSpy queried(&tab(), &DeviceTabViewModel::deviceInfoQueried);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return queried.count() == 1; }));
    spin(std::chrono::milliseconds(400));
    EXPECT_FALSE(console().readingCommands());
    EXPECT_TRUE(labels(console().suggestions(QStringLiteral("x"))).isEmpty()); // asks now
    EXPECT_TRUE(console().readingCommands());
    ASSERT_TRUE(waitFor(
        [&] { return labels(console().suggestions(QStringLiteral("l"))) == QStringList{"lte"}; }));
    console().settings()->setReadCommandsOnConnect(true);
    forgetCachedTree();
}

// Down while not walking the history keeps the typed text; while walking it goes forward and
// then back to the text typed before the walk (user decision 2026-10-16).
TEST_F(ConsoleViewModelTest, DownKeepsTheTypedTextWhenNotNavigating) {
    EXPECT_EQ(console().historyNext(QStringLiteral("typed")),
              QStringLiteral("typed")); // no history
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(console().send(QStringLiteral("one")));
    ASSERT_TRUE(console().send(QStringLiteral("two")));
    EXPECT_EQ(console().historyNext(QStringLiteral("abc")), QStringLiteral("abc"));
    EXPECT_EQ(console().historyNext(QStringLiteral("abc")), QStringLiteral("abc"));
    EXPECT_EQ(console().historyPrevious(QStringLiteral("abc")), QStringLiteral("two"));
    EXPECT_EQ(console().historyPrevious(QStringLiteral("two")), QStringLiteral("one"));
    EXPECT_EQ(console().historyNext(QStringLiteral("one")), QStringLiteral("two"));
    EXPECT_EQ(console().historyNext(QStringLiteral("two")), QStringLiteral("abc")); // the draft
    EXPECT_EQ(console().historyNext(QStringLiteral("abc!")),
              QStringLiteral("abc!")); // done walking
}

TEST_F(ConsoleViewModelTest, HistorySurvivesTheApplication) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().send(QStringLiteral("app config show"));
    const std::filesystem::path file =
        app().historyStore().fileFor(QStringLiteral("chester"), QStringLiteral("app"));
    // The CLI's file name in the console directory.
    EXPECT_EQ(file.filename(), "history-chester-app.txt");
    TearDown();
    SetUp();
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("app config show"));
}

// 0025 (ADR-0186): leading-space and sensitive commands are sent but never stored or offered;
// "Remember commands" off stores nothing; "Clear history" deletes the files of all devices.
TEST_F(ConsoleViewModelTest, SecretsStayOutOfTheHistory) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().send(QStringLiteral("version"));
    console().send(QStringLiteral("lte config password hunter2"));
    console().send(QStringLiteral(" kernel uptime"));
    EXPECT_EQ(console().historySearch(QString()), QStringList{QStringLiteral("version")});
    EXPECT_TRUE(console().suggestions(QStringLiteral("lte")).isEmpty());

    hwio::gui::ConsoleSettings& settings = *console().settings();
    EXPECT_TRUE(settings.rememberCommands());
    settings.setRememberCommands(false);
    console().send(QStringLiteral("status"));
    EXPECT_EQ(console().historySearch(QString()), QStringList{QStringLiteral("version")});
    settings.setRememberCommands(true);
    console().send(QStringLiteral("status"));
    EXPECT_EQ(console().historySearch(QString()),
              (QStringList{QStringLiteral("status"), QStringLiteral("version")}));

    const std::filesystem::path file =
        app().historyStore().fileFor(QStringLiteral("chester"), QStringLiteral("app"));
    app().historyStore().history(QStringLiteral("chester"), QStringLiteral("app"))->save();
    ASSERT_TRUE(std::filesystem::exists(file));
    EXPECT_TRUE(settings.clearHistory());
    EXPECT_FALSE(std::filesystem::exists(file));
    EXPECT_TRUE(console().historySearch(QString()).isEmpty());
    TearDown(); // nothing pending is written back
    EXPECT_FALSE(std::filesystem::exists(file));
    SetUp();
}

// Review R8: a failed "Clear history" (a file locked by another program) is shown as an error.
TEST_F(ConsoleViewModelTest, ClearHistoryFailureIsReported) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().send(QStringLiteral("version"));
    app().historyStore().history(QStringLiteral("chester"), QStringLiteral("app"))->save();
    const std::filesystem::path file =
        app().historyStore().fileFor(QStringLiteral("chester"), QStringLiteral("app"));
    QLockFile lock(QString::fromStdString(file.string() + ".lock"));
    ASSERT_TRUE(lock.tryLock(0));
    hwio::gui::ConsoleSettings& settings = *console().settings();
    QSignalSpy errorChanged(&settings, &hwio::gui::ConsoleSettings::historyErrorChanged);
    EXPECT_FALSE(settings.clearHistory());
    EXPECT_TRUE(settings.historyError().valid());
    EXPECT_EQ(settings.historyError().code(), QStringLiteral("io.write_failed"));
    EXPECT_EQ(errorChanged.count(), 1);
    EXPECT_TRUE(std::filesystem::exists(file));
    lock.unlock();
    EXPECT_TRUE(settings.clearHistory());
    EXPECT_FALSE(settings.historyError().valid());
    EXPECT_FALSE(std::filesystem::exists(file));
}

TEST_F(ConsoleViewModelTest, InputStatesAndBusy) {
    ASSERT_TRUE(connectAndWait(tab()));
    EXPECT_TRUE(console().inputEnabled());
    EXPECT_TRUE(console().canReset());
    auto* page = qobject_cast<TestPageViewModel*>(tab().pageViewModel(TestPageViewModel::pageId));
    ASSERT_NE(page, nullptr);
    page->startWork(); // "Working…"
    EXPECT_FALSE(console().inputEnabled());
    EXPECT_FALSE(console().canReset());
    EXPECT_FALSE(console().canReconnect());
    EXPECT_FALSE(console().canRunBatch());
    EXPECT_EQ(console().inputDisabledReason(),
              QStringLiteral("Working — the console resumes automatically"));
    page->finishWork();
    ASSERT_TRUE(waitFor([&] { return console().inputEnabled(); }));
    // The shell's markers, shown by the console (review S5).
    console().refreshNow();
    const QStringList shell = rows(*console().shell());
    EXPECT_TRUE(shell.contains(QStringLiteral("— paused: Working… —")));
    EXPECT_TRUE(shell.contains(QStringLiteral("— resumed —")));
}

TEST_F(ConsoleViewModelTest, BatchSendsThePacedCommands) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().batchRunner().setInterval(std::chrono::milliseconds(20));
    const auto file = writeFile("batch.txt", "# comment\nversion\n\n  \r\nversion\r\n# end\n");
    console().runBatch(url(file));
    EXPECT_TRUE(console().batchRunning());
    EXPECT_EQ(console().batchTotal(), 2);
    EXPECT_FALSE(console().canRunBatch());
    ASSERT_TRUE(waitFor([&] { return !console().batchRunning(); }));
    EXPECT_EQ(console().batchDone(), 2);
    EXPECT_FALSE(console().error().valid());
    ASSERT_TRUE(waitFor([&] {
        return rows(*console().shell()).count(QStringLiteral("Firmware version: v3.1.0")) == 2;
    }));
}

TEST_F(ConsoleViewModelTest, BatchFileLimits) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().runBatch(url(root() / "missing.txt"));
    EXPECT_EQ(console().error().code(), QStringLiteral("io.read_failed"));
    EXPECT_EQ(console().error().message(), QStringLiteral("The batch file could not be read."));

    std::string many;
    for (int i = 0; i <= BatchRunner::maxCommands; ++i) {
        many += "c\n";
    }
    console().runBatch(url(writeFile("many.txt", many)));
    EXPECT_EQ(console().error().code(), QStringLiteral("usage.invalid_argument"));
    EXPECT_EQ(console().error().message(),
              QStringLiteral("The batch file is too large (max. 10,000 commands)."));

    console().runBatch(url(writeFile("big.txt", std::string(BatchRunner::maxFileBytes + 1, 'x'))));
    EXPECT_EQ(console().error().code(), QStringLiteral("usage.invalid_argument"));
    console().runBatch(url(writeFile("empty.txt", "# only\n\n")));
    EXPECT_EQ(console().error().code(), QStringLiteral("usage.invalid_argument"));
    EXPECT_FALSE(console().batchRunning());
}

TEST(BatchRunner, QueueFullRetriesTheSameCommand) {
    BatchRunner runner;
    runner.setInterval(std::chrono::milliseconds(5));
    std::vector<std::string> sent;
    int calls = 0;
    std::optional<hwio::Error> result;
    bool finished = false;
    QObject::connect(&runner, &BatchRunner::finished, &runner,
                     [&](const std::optional<hwio::Error>& error) {
                         result = error;
                         finished = true;
                     });
    runner.start(QStringList{QStringLiteral("a"), QStringLiteral("b")},
                 [&](const std::string& command) -> hwio::Status {
                     ++calls;
                     if (calls == 2) { // "b" the first time
                         return std::unexpected(hwio::makeError(ErrorCode::InternalQueueFull));
                     }
                     sent.push_back(command);
                     return {};
                 });
    ASSERT_TRUE(waitFor([&] { return finished; }));
    EXPECT_FALSE(result.has_value());
    EXPECT_EQ(sent, (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(calls, 3);

    // Another error ends the batch with it.
    finished = false;
    runner.start(QStringList{QStringLiteral("x"), QStringLiteral("y")},
                 [](const std::string&) -> hwio::Status {
                     return std::unexpected(hwio::makeError(ErrorCode::Cancelled));
                 });
    ASSERT_TRUE(waitFor([&] { return finished; }));
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result.value_or(hwio::Error{}).code, ErrorCode::Cancelled);
    EXPECT_EQ(runner.done(), 0);
}

TEST_F(ConsoleViewModelTest, BatchStopsOnDisconnect) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().batchRunner().setInterval(std::chrono::milliseconds(10'000));
    console().runBatch(url(writeFile("slow.txt", "version\nversion\nversion\n")));
    ASSERT_TRUE(console().batchRunning());
    EXPECT_EQ(console().batchDone(), 1); // the first command is sent at once
    tab().disconnectDevice();
    EXPECT_FALSE(console().batchRunning());
    EXPECT_FALSE(console().error().valid()); // a session change stops it quietly
}

TEST_F(ConsoleViewModelTest, BatchStopsWhenTheDeviceDisconnects) {
    // RTT reads fail from 1.5 s on: the session reports Disconnected (auto-reconnect retries).
    useScenario(R"({"probes": [{"serialNumber": 801000001, "product": "Test Probe",
        "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
                "readErrors": [[1500, 600000]]}}]})");
    ASSERT_TRUE(connectAndWait(tab()));
    console().batchRunner().setInterval(std::chrono::milliseconds(10'000));
    console().runBatch(url(writeFile("slow2.txt", "version\nversion\n")));
    ASSERT_TRUE(console().batchRunning());
    ASSERT_TRUE(waitFor([&] { return !console().batchRunning(); }));
    EXPECT_EQ(console().error().code(), QStringLiteral("target.not_connected"));
    EXPECT_EQ(console().error().message(),
              QStringLiteral("The batch stopped after 1 of 2 commands."));
}

TEST_F(ConsoleViewModelTest, ResetUsesTheSessionOperation) {
    // Without a session: ensureSession() first, then the reset (ADR-0062).
    EXPECT_TRUE(console().canReset());
    console().reset(false);
    ASSERT_NE(tab().session(), nullptr);
    EXPECT_FALSE(console().canReset()); // one reset at a time
    ASSERT_TRUE(waitFor([&] { return console().canReset(); }));
    EXPECT_FALSE(console().error().valid()) << console().error().message().toStdString();
    EXPECT_TRUE(app().toasts().contains(QStringLiteral("The device was reset.")));
    ASSERT_TRUE(waitFor([&] { return tab().state() == DeviceTabViewModel::Connected; }));
    console().reset(true);
    ASSERT_TRUE(waitFor([&] { return console().canReset(); }));
    EXPECT_FALSE(console().error().valid()) << console().error().message().toStdString();
}

TEST_F(ConsoleViewModelTest, ClearSaveAndCopy) {
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor(
        [&] { return console().log()->rowCount() >= 1 && console().shell()->rowCount() >= 2; }));
    const auto saved = root() / "log.txt";
    console().saveView(1, url(saved));
    EXPECT_FALSE(console().error().valid());
    QFile file(hwio::toQString(hwio::toUtf8(saved)));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    EXPECT_TRUE(file.readAll().contains("<inf> app: started"));
    console().saveView(1, url(root() / "missing-dir" / "x" / "log.txt"));
    EXPECT_EQ(console().error().code(), QStringLiteral("io.write_failed"));
    console().dismissError();

    console().clear(1); // shell only
    EXPECT_EQ(console().shell()->rowCount(), 0);
    EXPECT_GE(console().log()->rowCount(), 1);
    EXPECT_EQ(tab().consoleLog()->size(Channel::Shell), 0U);
    console().clear(3);
    EXPECT_EQ(console().log()->rowCount(), 0);
}

// Plan 0028: a Zephyr shell that answers `info show` like real CHESTER firmware (D2). The firmware
// name is unique to these tests (the command tree cache is shared by the test processes).
constexpr const char* realInfoScenario = R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
             "responses": {
               "info show": "vendor name: HARDWARIO a.s.\nfirmware name: CHESTER Test Save\nfirmware version: v3.0.0\nserial number: 2159018247\nclaim token: 0123456789abcdef\n"}}}
  ]})";

// Plan 0028 (ADR-0201, D12-D14): the Save view name follows the firmware (kept after a
// disconnect, cleared with another probe), the folder is remembered, a non-local URL is refused.
TEST_F(ConsoleViewModelTest, SaveViewNameFolderAndRefusal) {
    const QRegularExpression plain(QStringLiteral(R"(^chester-app-\d{8}-\d{6}-log\.txt$)"));
    EXPECT_TRUE(plain.match(console().saveViewFileName(1)).hasMatch())
        << console().saveViewFileName(1).toStdString();
    EXPECT_TRUE(console().saveViewFileName(0).endsWith(QStringLiteral("-shell.txt")));
    EXPECT_EQ(console().saveViewFolder(), QUrl::fromLocalFile(QStandardPaths::writableLocation(
                                              QStandardPaths::DocumentsLocation)));

    useScenario(realInfoScenario);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(
        waitFor([&] { return tab().deviceInfo().value(QStringLiteral("valid")).toBool(); }));
    EXPECT_EQ(tab().deviceInfo().value(QStringLiteral("text")).toString(),
              QStringLiteral("CHESTER Test Save v3.0.0"));
    const QRegularExpression named(
        QStringLiteral(R"(^chester-app-test-save-v3\.0\.0-\d{8}-\d{6}-shell\.txt$)"));
    // The identity reaches the tab through a queued signal after the device info: wait for it.
    EXPECT_TRUE(waitFor([&] { return named.match(console().saveViewFileName(0)).hasMatch(); }))
        << console().saveViewFileName(0).toStdString();
    // ADR-0200: the session's console file got the firmware name too.
    ASSERT_TRUE(waitFor([&] {
        return tab().session() != nullptr &&
               tab().session()->consoleFile().filename().string().starts_with(
                   "chester-app-test-save-v3.0.0-");
    }));
    tab().disconnectDevice();
    ASSERT_TRUE(waitFor([&] {
        return tab().session() == nullptr && tab().state() != DeviceTabViewModel::Connected;
    }));
    EXPECT_TRUE(named.match(console().saveViewFileName(0)).hasMatch()); // D14

    const std::filesystem::path folder = root() / "views";
    std::filesystem::create_directories(folder);
    console().saveView(1, url(folder / "a.txt"));
    EXPECT_FALSE(console().error().valid());
    EXPECT_EQ(console().saveViewFolder(), url(folder));
    std::filesystem::remove_all(folder); // gone: back to Documents
    EXPECT_EQ(console().saveViewFolder(), QUrl::fromLocalFile(QStandardPaths::writableLocation(
                                              QStandardPaths::DocumentsLocation)));

    console().saveView(1, QUrl(QStringLiteral("smb://server/share/a.txt"))); // D13
    EXPECT_EQ(console().error().code(), QStringLiteral("io.write_failed"));
    EXPECT_EQ(console().error().message(), QStringLiteral("The file could not be saved."));
    EXPECT_EQ(console().error().cause(),
              QStringLiteral("Only folders on this computer can be used."));
    EXPECT_EQ(console().error().suggestion(), QStringLiteral("Choose a folder on this computer."));
    console().dismissError();

    tab().chooseAnotherProbe(); // another device: the identity is forgotten
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("app"), 801000001,
                                QStringLiteral("Test Probe")));
    EXPECT_TRUE(plain.match(console().saveViewFileName(1)).hasMatch())
        << console().saveViewFileName(1).toStdString();
}

// Plan 0060 A4 (ADR-0426): a shell that prints the secrets of CHESTER `info show` (claim token,
// BLE passkey) and echoes what it is sent (a command with a secret argument comes back).
constexpr const char* secretsScenario = R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"echo": true,
             "output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
             "responses": {
               "secrets": "claim token: 0123456789abcdef\nble passkey: 975310\n"}}}
  ]})";

// The bytes of a saved file.
QByteArray readSaved(const std::filesystem::path& path) {
    QFile file(hwio::toQString(hwio::toUtf8(path)));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

// Plan 0060 A4 (ADR-0426): the file is owner-only, also when it replaces an existing file with a
// wider mode (QSaveFile would otherwise keep the old file's mode).
TEST_F(ConsoleViewModelTest, SaveViewIsOwnerOnly) {
#ifdef _WIN32
    // Windows has no mode bits; the file gets the ACL of the folder the user chose (Documents by
    // default, which is per-user). See hwio/core/owner_only.h.
    GTEST_SKIP() << "POSIX file mode";
#else
    namespace fs = std::filesystem;
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return console().log()->rowCount() >= 1; }));
    const fs::path fresh = root() / "fresh.txt";
    console().saveView(1, url(fresh));
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    EXPECT_EQ(fs::status(fresh).permissions(), fs::perms::owner_read | fs::perms::owner_write);

    const fs::path existing = root() / "existing.txt";
    std::ofstream(existing) << "old\n";
    fs::permissions(existing, fs::perms::owner_read | fs::perms::owner_write |
                                  fs::perms::group_read | fs::perms::group_write |
                                  fs::perms::others_read);
    console().saveView(1, url(existing));
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    EXPECT_EQ(fs::status(existing).permissions(), fs::perms::owner_read | fs::perms::owner_write);
    EXPECT_TRUE(readSaved(existing).contains("<inf> app: started"));
#endif
}

// Plan 0060 A4 (ADR-0426): the secrets of `info show` are written as in the console file; the
// screen and Copy keep them.
TEST_F(ConsoleViewModelTest, SaveViewRedactsInfoShowSecrets) {
    useScenario(secretsScenario);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(console().send(QStringLiteral("secrets")));
    ConsoleLineModel& shell = *console().shell();
    const auto copied = [&shell] {
        shell.selectAll();
        return shell.selectedText(false).text;
    };
    ASSERT_TRUE(waitFor([&] { return copied().contains(QStringLiteral("ble passkey: 975310")); }))
        << copied().toStdString();
    EXPECT_TRUE(copied().contains(QStringLiteral("claim token: 0123456789abcdef"))); // Copy

    const auto saved = root() / "secrets.txt";
    console().saveView(0, url(saved));
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    const QByteArray bytes = readSaved(saved);
    EXPECT_TRUE(bytes.contains("claim token: <redacted>")) << bytes.toStdString();
    EXPECT_TRUE(bytes.contains("ble passkey: <redacted>")) << bytes.toStdString();
    EXPECT_FALSE(bytes.contains("0123456789abcdef")) << bytes.toStdString();
    EXPECT_FALSE(bytes.contains("975310")) << bytes.toStdString();
    EXPECT_TRUE(bytes.contains("booted A")); // the rest is written as shown
    // The screen is unchanged after saving.
    EXPECT_TRUE(copied().contains(QStringLiteral("claim token: 0123456789abcdef")));
}

// Plan 0060 A4 (ADR-0426, ADR-0186): a command with a secret argument is written as
// "<prefix> <redacted>", the sent line and the shell's echo of it.
TEST_F(ConsoleViewModelTest, SaveViewRedactsSensitiveCommandEcho) {
    useScenario(secretsScenario);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(console().send(QStringLiteral("lte config password hunter2-secret")));
    ConsoleLineModel& shell = *console().shell();
    const auto copied = [&shell] {
        shell.selectAll();
        return shell.selectedText(false).text;
    };
    // The sent line and the echo.
    ASSERT_TRUE(waitFor([&] {
        return copied().count(QStringLiteral("lte config password hunter2-secret")) >= 2;
    })) << copied().toStdString();

    const auto saved = root() / "echo.txt";
    console().saveView(0, url(saved));
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    const QByteArray bytes = readSaved(saved);
    EXPECT_FALSE(bytes.contains("hunter2-secret")) << bytes.toStdString();
    EXPECT_GE(bytes.count("lte config password <redacted>"), 2) << bytes.toStdString();
}

// Review round 1 (R6): Save view follows the identity the session adopted, also the boot banner
// fallback when `info show` names no firmware.
TEST_F(ConsoleViewModelTest, SaveViewFollowsTheBannerIdentity) {
    useScenario(R"({"libraryVersion": 81000, "probes": [{"serialNumber": 801000001,
        "product": "Test Probe", "rtt": {
        "output": [{"atMs": 0, "buffer": 0, "text": "*** Booting Banner Test v2.1.0 ***\n"}],
        "responses": {"info show": "vendor name: HARDWARIO a.s.\n"}}}]})");
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] {
        return console().saveViewFileName(1).startsWith(
            QStringLiteral("chester-app-banner-test-v2.1.0-"));
    })) << console().saveViewFileName(1).toStdString();
    ASSERT_TRUE(waitFor([&] {
        return tab().session() != nullptr &&
               tab().session()->consoleFile().filename().string().starts_with(
                   "chester-app-banner-test-v2.1.0-");
    }));
}

// Plan 0028 (ADR-0202, D19): one "Copied to clipboard." toast per copy, none for an empty
// selection; a copy cut by the copy limit says so instead.
TEST_F(ConsoleViewModelTest, CopyShowsOneToast) {
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return console().log()->rowCount() >= 1; }));
    const auto copiedToasts = [&] {
        return app().toasts().count(QStringLiteral("Copied to clipboard."));
    };
    console().copySelection(1); // nothing selected
    EXPECT_EQ(copiedToasts(), 0);
    console().log()->selectAll();
    console().copySelection(1);
    EXPECT_EQ(copiedToasts(), 1);
    console().clear(3);
    const std::string long4k(4000, 'y');
    for (int i = 0; i < 2500; ++i) {
        hwio::device::ConsoleLine line;
        line.channel = Channel::Log;
        line.text = long4k;
        tab().consoleLog()->append(std::move(line));
    }
    console().refreshNow();
    console().log()->selectAll();
    console().copySelection(1);
    bool limited = false;
    for (const QString& toast : app().toasts()) {
        limited =
            limited || (toast.startsWith(QStringLiteral("Copied the first ")) &&
                        toast.endsWith(QStringLiteral(" lines to the clipboard (copy limit).")));
    }
    EXPECT_TRUE(limited) << app().toasts().join(QLatin1Char('|')).toStdString();
}

// Plan 0028 (ADR-0203): the Batch tooltip text names the BatchRunner limits; the docs button opens
// the central URL.
TEST_F(ConsoleViewModelTest, BatchHelpTextAndDocs) {
    const QString text = console().batchHelpText();
    EXPECT_TRUE(text.contains(QStringLiteral("200 ms"))) << text.toStdString();
    EXPECT_TRUE(text.contains(QStringLiteral("10,000 commands"))) << text.toStdString();
    EXPECT_TRUE(text.contains(QStringLiteral("1 MiB"))) << text.toStdString();
    EXPECT_TRUE(text.contains(QStringLiteral("4,096 bytes"))) << text.toStdString();
    EXPECT_TRUE(text.contains(QStringLiteral("#"))) << text.toStdString();
    QUrl opened;
    console().settings()->setUrlOpener([&](const QUrl& target) {
        opened = target;
        return true;
    });
    console().openBatchDocs();
    EXPECT_EQ(opened, hwio::docsUrl(hwio::DocsTopic::ConsoleBatch, u"en"));
}

// Plan 0005 decision 2026-10-16 (review K10): Open log file opens the session's console file
// (DeviceSession::consoleFile()), and the last one after Disconnect.
TEST_F(ConsoleViewModelTest, OpensTheSessionsConsoleFile) {
    QUrl opened;
    console().settings()->setUrlOpener([&](const QUrl& target) {
        opened = target;
        return true;
    });
    console().openLogFile(); // no session yet
    EXPECT_TRUE(opened.isEmpty());
    EXPECT_TRUE(app().toasts().contains(
        QStringLiteral("There is no console log file for this device yet.")));

    // A file of the same probe that is newer than the session's is not taken (no heuristic).
    const std::filesystem::path folder = console().settings()->logFolderPath();
    EXPECT_EQ(folder, registryOptions().consoleDirectory);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return !console().consoleFile().empty(); }));
    const std::filesystem::path file = console().consoleFile();
    EXPECT_EQ(file, tab().session()->consoleFile());
    EXPECT_EQ(file.parent_path(), folder);
    std::ofstream(folder / "chester-app-29991231-235959-801000001.log") << "not this one";
    console().openLogFile();
    EXPECT_EQ(opened, url(file));

    tab().disconnectDevice();
    ASSERT_EQ(tab().session(), nullptr);
    EXPECT_EQ(console().consoleFile(), file); // the last one of this tab
    opened.clear();
    console().openLogFile();
    EXPECT_EQ(opened, url(file));
    console().openLogFolder();
    EXPECT_EQ(opened, url(folder));
}

// Review K8: another profile / target resets the history walk (index, revision, draft); the
// first Up after a restart starts from the newest entry.
TEST_F(ConsoleViewModelTest, HistoryWalkStartsAgainAfterAConfigurationChange) {
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(console().send(QStringLiteral("first")));
    ASSERT_TRUE(console().send(QStringLiteral("second")));
    EXPECT_EQ(console().historyPrevious(QStringLiteral("draft")), QStringLiteral("second"));
    tab().disconnectDevice();
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("lte"), 801000001));
    EXPECT_EQ(console().historyNext(QStringLiteral("x")), QStringLiteral("x")); // no old draft
    ASSERT_TRUE(tab().configure(QStringLiteral("chester"), QStringLiteral("app"), 801000001));
    EXPECT_EQ(console().historyPrevious(QStringLiteral("typed")), QStringLiteral("second"));
    EXPECT_EQ(console().historyNext(QStringLiteral("second")), QStringLiteral("typed"));

    TearDown(); // the history file is loaded by a new application
    SetUp();
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("second"));
    EXPECT_EQ(console().historyPrevious(QString()), QStringLiteral("first"));
}

// Review K9: a command that was not sent stays in the input; a batch stopped by another page's
// operation says so.
TEST_F(ConsoleViewModelTest, SendReportsWhetherTheCommandWasSent) {
    EXPECT_FALSE(console().send(QStringLiteral("version"))); // not connected
    ASSERT_TRUE(connectAndWait(tab()));
    EXPECT_TRUE(console().send(QStringLiteral("version")));
}

// Plan 0073 C3 (ADR-0486): "<alias>: command not found" gets one marker naming the device's
// command (J-Link: and the Reset button); another unknown command gets none.
TEST_F(ConsoleViewModelTest, AliasHintAfterCommandNotFound) {
    useScenario(R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"echo": true,
             "output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
             "responses": {
               "reboot": "reboot: command not found\n",
               "foo": "foo: command not found\n",
               "version": "Firmware version: v3.1.0\n"}}}
  ]})");
    ASSERT_TRUE(connectAndWait(tab()));
    const QString hint = QStringLiteral(
        "— “reboot” is not a command of this device. Use “kernel reboot cold” or the Reset "
        "button. —");
    const auto hints = [this] {
        return rows(*console().shell()).filter(QStringLiteral("is not a command of this device"));
    };
    ASSERT_TRUE(console().send(QStringLiteral("foo")));
    ASSERT_TRUE(waitFor([&] {
        return rows(*console().shell()).contains(QStringLiteral("foo: command not found"));
    }));
    ASSERT_TRUE(console().send(QStringLiteral("reboot")));
    ASSERT_TRUE(waitFor([&] { return hints().size() == 1; }))
        << rows(*console().shell()).join(QLatin1Char('|')).toStdString();
    EXPECT_EQ(hints().front(), hint);
    // One marker only, also after more output; the English text is kept for MCP (ADR-0374).
    ASSERT_TRUE(console().send(QStringLiteral("version")));
    ASSERT_TRUE(waitFor([&] {
        return rows(*console().shell()).contains(QStringLiteral("Firmware version: v3.1.0"));
    }));
    spin(std::chrono::milliseconds(400));
    EXPECT_EQ(hints().size(), 1);
    std::size_t markers = 0;
    for (const auto& line : tab().consoleLog()->linesSince(0, hwio::device::ChannelMask::Shell)) {
        if (line.dir == Direction::Marker && hwio::toQString(line.text) == hint) {
            ++markers;
            EXPECT_EQ(hwio::toQString(hwio::device::englishText(line)), hint);
        }
    }
    EXPECT_EQ(markers, 1U);
}

TEST_F(ConsoleViewModelTest, BatchStoppedByBusySaysSo) {
    ASSERT_TRUE(connectAndWait(tab()));
    console().batchRunner().setInterval(std::chrono::milliseconds(10'000));
    console().runBatch(url(writeFile("busy.txt", "version\nversion\nversion\n")));
    ASSERT_TRUE(console().batchRunning());
    auto* page = qobject_cast<TestPageViewModel*>(tab().pageViewModel(TestPageViewModel::pageId));
    ASSERT_NE(page, nullptr);
    page->startWork();
    EXPECT_FALSE(console().batchRunning());
    EXPECT_EQ(console().error().code(), QStringLiteral("internal.busy"));
    EXPECT_EQ(console().error().message(),
              QStringLiteral("The batch stopped after 1 of 3 commands."));
    EXPECT_EQ(console().error().cause(),
              QStringLiteral("another operation started on the device."));
    page->finishWork();
}

// Review K12: a language switch re-reads the translated properties (AppViewModel's signal).
TEST_F(ConsoleViewModelTest, LanguageSwitchUpdatesTheTexts) {
    const QSignalSpy changed(&console(), &ConsoleViewModel::stateChanged);
    app().languageChanged(); // signal, as the language manager's switch forwards it
    EXPECT_GE(changed.count(), 1);
}

TEST_F(ConsoleViewModelTest, StackedBelow1000PxOrByChoice) {
    console().setPageWidth(1200);
    EXPECT_FALSE(console().stackedLayout());
    console().setPageWidth(999);
    EXPECT_TRUE(console().stackedLayout());
    console().setPageWidth(1200);
    console().settings()->setStacked(true);
    EXPECT_TRUE(console().stackedLayout());
    EXPECT_TRUE(app().settingsStore()->value(QStringLiteral("console/stacked")).toBool());
    console().settings()->setSplitRatio(95); // clamped
    EXPECT_EQ(console().settings()->splitRatio(), 80);
    console().settings()->setFontSize(30);
    EXPECT_EQ(console().settings()->fontSize(), 24);
    console().settings()->resetFontSize();
    EXPECT_EQ(console().settings()->fontSize(), 10);
}

// Plan 0063 (ADR-0440): a CHESTER that answers `info show` (real keys, secrets) and `config show`
// (a LoRaWAN key). The firmware name is unique to these tests (the command tree cache is shared).
constexpr const char* infoFileScenario = R"({
  "libraryVersion": 81000,
  "probes": [
    {"serialNumber": 801000001, "product": "Test Probe",
     "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
             "responses": {
               "info show": "vendor name: HARDWARIO a.s.\nproduct name: CHESTER-M\nfirmware name: CHESTER Test Info File\nfirmware version: v3.0.0\nserial number: 2159018247\nclaim token: 0123456789abcdef\nble passkey: 975310\n",
               "config show": "app config interval-sample 60\nlrw config appkey 00112233445566778899aabbccddeeff\n"}}}
  ]})";

QDateTime infoFileTime() {
    return {QDate(2026, 11, 25), QTime(14, 15, 2), QTimeZone::fromSecondsAheadOfUtc(3600)};
}

// Plan 0063 (ADR-0440): Save device information - enabled only when connected, reading with
// progress, the prefilled name and folder, the file written with the secrets hidden, owner-only,
// the notice with Show in folder, the folder remembered; the read information is not kept.
TEST_F(ConsoleViewModelTest, SaveDeviceInformation) {
    EXPECT_FALSE(console().canSaveDeviceInfo()); // not connected
    console().saveDeviceInfo();
    EXPECT_FALSE(console().deviceInfoReading());
    useScenario(infoFileScenario);
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(
        waitFor([&] { return tab().deviceInfo().value(QStringLiteral("valid")).toBool(); }));
    ASSERT_TRUE(waitFor([&] { return console().canSaveDeviceInfo(); }));
    console().setDeviceInfoOptions(
        {.commandTimeout = std::chrono::milliseconds(3000), .clock = infoFileTime});
    QSignalSpy changed(&console(), &ConsoleViewModel::deviceInfoChanged);
    console().saveDeviceInfo();
    EXPECT_TRUE(console().deviceInfoReading());
    EXPECT_FALSE(console().canSaveDeviceInfo()); // one at a time
    EXPECT_EQ(console().deviceInfoProgress(),
              QStringLiteral("Reading device information… (1 of 2)"));
    ASSERT_TRUE(waitFor([&] { return console().deviceInfoReady(); }));
    EXPECT_FALSE(console().deviceInfoReading());
    EXPECT_GE(changed.count(), 3);
    EXPECT_EQ(sentLines(QStringLiteral("config show")), 0U); // silent: not in the console
    EXPECT_EQ(console().deviceInfoFileName(), QStringLiteral("2159018247_2026-11-25_141502.txt"));

    const std::filesystem::path folder = root() / "records";
    std::filesystem::create_directories(folder);
    console().settings()->setDeviceInfoFolder(hwio::toQString(hwio::toUtf8(folder)));
    EXPECT_EQ(console().deviceInfoFolder(), url(folder));
    const std::filesystem::path file = folder / "2159018247_2026-11-25_141502.txt";
    console().writeDeviceInfo(url(file), false);
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    const QByteArray bytes = readSaved(file);
    EXPECT_TRUE(bytes.startsWith("HARDWARIO Monitor - device information\nDevice: CHESTER-M\n"
                                 "Serial number: 2159018247\n"
                                 "Firmware: CHESTER Test Info File v3.0.0\n"
                                 "Date: 2026-11-25 14:15:02 +01:00\n"))
        << bytes.toStdString();
    EXPECT_TRUE(bytes.contains("claim token: <redacted>\nble passkey: <redacted>\n"));
    EXPECT_TRUE(bytes.contains("\n### config show\napp config interval-sample 60\n"
                               "lrw config appkey <redacted>\n"))
        << bytes.toStdString();
    EXPECT_FALSE(bytes.contains("975310"));
    EXPECT_FALSE(bytes.contains("00112233"));
#ifndef _WIN32
    EXPECT_EQ(std::filesystem::status(file).permissions(),
              std::filesystem::perms::owner_read | std::filesystem::perms::owner_write);
#endif
    EXPECT_FALSE(console().deviceInfoReady()); // the secrets read are not kept
    EXPECT_EQ(console().deviceInfoNotice(),
              QStringLiteral("Device information saved to %1.")
                  .arg(QDir::toNativeSeparators(hwio::toQString(hwio::toUtf8(file)))));
    QUrl opened;
    console().settings()->setUrlOpener([&](const QUrl& target) {
        opened = target;
        return true;
    });
    console().showDeviceInfoFolder();
    EXPECT_EQ(opened, url(folder));
    console().dismissDeviceInfoNotice();
    EXPECT_TRUE(console().deviceInfoNotice().isEmpty());

    // Include secrets: written as the device printed them.
    console().saveDeviceInfo();
    ASSERT_TRUE(waitFor([&] { return console().deviceInfoReady(); }));
    const std::filesystem::path full = root() / "full.txt";
    console().writeDeviceInfo(url(full), true);
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    EXPECT_TRUE(readSaved(full).contains("ble passkey: 975310\n"));
    EXPECT_EQ(console().settings()->deviceInfoFolder(), hwio::toQString(hwio::toUtf8(root())));

    // Discard and cancel keep nothing and write nothing; a non-local URL is refused.
    console().saveDeviceInfo();
    EXPECT_TRUE(console().deviceInfoReading());
    console().cancelDeviceInfo();
    EXPECT_FALSE(console().deviceInfoReading());
    EXPECT_FALSE(console().deviceInfoReady());
    ASSERT_TRUE(waitFor([&] { return console().canSaveDeviceInfo(); }));
    console().saveDeviceInfo();
    ASSERT_TRUE(waitFor([&] { return console().deviceInfoReady(); }));
    console().writeDeviceInfo(QUrl(QStringLiteral("smb://server/share/a.txt")), false);
    EXPECT_EQ(console().error().code(), QStringLiteral("io.write_failed"));
    EXPECT_TRUE(console().deviceInfoReady()); // kept for another try
    console().dismissError();
    console().writeDeviceInfo(url(root() / "missing" / "a.txt"), false);
    EXPECT_EQ(console().error().code(), QStringLiteral("io.write_failed"));
    EXPECT_EQ(console().error().message(), QStringLiteral("The file could not be saved."));
    console().dismissError();
    console().cancelDeviceInfo(); // Discard
    EXPECT_FALSE(console().deviceInfoReady());
}

// Plan 0063: a command without an answer and no serial number are said in the notice.
TEST_F(ConsoleViewModelTest, SaveDeviceInformationWithoutAnAnswerOrSerial) {
    useScenario(R"({"libraryVersion": 81000, "probes": [{"serialNumber": 801000001,
        "product": "Test Probe", "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
        "responses": {"info show": "vendor name: HARDWARIO a.s.\nfirmware name: CHESTER Test Info File\nfirmware version: v3.0.0\n"}}}]})");
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return console().canSaveDeviceInfo(); }));
    console().setDeviceInfoOptions(
        {.commandTimeout = std::chrono::milliseconds(500), .clock = infoFileTime});
    console().saveDeviceInfo();
    ASSERT_TRUE(waitFor([&] { return console().deviceInfoReady(); }));
    EXPECT_EQ(console().deviceInfoFileName(),
              QStringLiteral("unknown-801000001_2026-11-25_141502.txt"));
    const std::filesystem::path file = root() / "a.txt";
    console().writeDeviceInfo(url(file), false);
    ASSERT_FALSE(console().error().valid()) << console().error().message().toStdString();
    const QString notice = console().deviceInfoNotice();
    EXPECT_TRUE(notice.contains(QStringLiteral(" The device did not answer: config show.")))
        << notice.toStdString();
    EXPECT_TRUE(notice.contains(QStringLiteral(
        "The device reported no serial number; the file name uses the J-Link serial number.")))
        << notice.toStdString();
    EXPECT_TRUE(readSaved(file).endsWith("\n### config show\n(no answer)\n"));
}

// Plan 0063: a disconnect while reading writes nothing and says why.
TEST_F(ConsoleViewModelTest, SaveDeviceInformationStopsOnDisconnect) {
    useScenario(R"({"libraryVersion": 81000, "probes": [{"serialNumber": 801000001,
        "product": "Test Probe", "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted A\n"}],
        "responses": {"info show": "serial number: 2159018247\n"}}}]})");
    ASSERT_TRUE(connectAndWait(tab()));
    ASSERT_TRUE(waitFor([&] { return console().canSaveDeviceInfo(); }));
    console().setDeviceInfoOptions(
        {.commandTimeout = std::chrono::milliseconds(5000), .clock = infoFileTime});
    console().saveDeviceInfo();
    // `config show` gets no answer: disconnect while it waits.
    ASSERT_TRUE(waitFor([&] {
        return console().deviceInfoProgress() ==
               QStringLiteral("Reading device information… (2 of 2)");
    }));
    tab().disconnectDevice();
    ASSERT_TRUE(waitFor([&] { return !console().deviceInfoReading(); }));
    EXPECT_FALSE(console().deviceInfoReady());
    EXPECT_TRUE(console().deviceInfoNotice().isEmpty());
    ASSERT_TRUE(console().error().valid());
    EXPECT_EQ(console().error().code(), QStringLiteral("target.not_connected"));
    EXPECT_EQ(console().error().message(),
              QStringLiteral("The device disconnected while its information was read."));
}

} // namespace

// Qt Quick Test runner for app/gui (tst_*.qml in this directory).
//
// The setup mirrors main(): Material style, bundled fonts, an AppViewModel as a direct child of the
// application (settings, probe locks, library copies and console files in a temporary directory,
// so the user's files are never touched), the built-in pages plus the contract test page
// (qml/TestPage.qml), the fake J-Link library with two probes, and a LanguageManager.

#include "fake/fake_keychain.h"
#include "fake/fake_st25dv.h"
#include "fake_relay.h"
#include "fake_usb_hotplug_monitor.h"
#include "fake_usb_probe_scanner.h"
#include "fonts.h"
#include "hex_builder.h"
#include "http_fixture.h"
#include "hwio/core/app_identity.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/core/settings.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "hwio/device/command_tree.h"
#include "hwio/device/console_line.h"
#include "hwio/device/session_registry.h"
#include "hwio/diag/environment.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/hw/pcsc/fake_pcsc_api.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/mcp/activity.h"
#include "hwio/mcp/consent.h"
#include "hwio/mcp/request_context.h"
#include "hwio/mcp/tools/device_provider.h"
#include "hwio/remote/session_code.h"
#include "hwio/remote/tunnel.h"
#include "hwio/stickerdb/sticker_database.h"
#include "hwio/stickerdb/sticker_database_host.h"
#include "language_manager.h"
#include "mcp/activity_model.h"
#include "mcp/gui_device_provider.h"
#include "mcp/gui_remote_device.h"
#include "mcp/mcp_controller.h"
#include "pages/builtin_pages.h"
#include "remote_test_support.h"
#include "startup_check.h"
#include "support/fake_jlink_scenario.h"
#include "support/test_page_view_model.h"
#include "support/test_wizard.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/connection_view_model.h"
#include "viewmodels/console_view_model.h"
#include "viewmodels/device_tab_list_model.h"
#include "viewmodels/device_tab_view_model.h"
#include "viewmodels/error_info.h"
#include "viewmodels/history_store.h"
#include "viewmodels/remote_join_view_model.h"
#include "viewmodels/ui_mode_controller.h"
#include "wizard/wizard_view_model.h"
#include "workers/probe_scanner.h"
#include "zip_builder.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QIODevice>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonObject>
#include <QLatin1Char>
#include <QObject>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QUuid>
#include <QVariant>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtCore/qtmetamacros.h>
#include <QtEnvironmentVariables>
#include <QtLogging>
#include <QtQml/qqmlextensionplugin.h>
#include <QtQuickTest/quicktest.h>
#include <QtTypes>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

Q_IMPORT_QML_PLUGIN(HardwarioMonitorPlugin)

namespace {

// Review 0009 (TSan): Qt Test's message handler reads the current data row (its tag) for every
// message, and Qt Test destroys that row's data on the GUI thread when the row ends. A message
// from a worker thread (the probe scanner loading its library copy, a session worker) can arrive
// exactly then: a data race inside the handler. Only GUI-thread messages go through Qt Test's
// handler; the others are written to stderr directly (same format), so no worker thread ever
// touches Qt Test's per-row state. Qt Test installs its handler when a TestCase starts
// (QuickTestResult::startLogging, after the engine and the window exist), so a test file installs
// ours on top of it in initTestCase() (testSupport.routeWorkerThreadMessages()); Qt Test restores
// its predecessor when the TestCase ends.
struct MessageRouting {
    QtMessageHandler qtTestHandler = nullptr; // set and read on the GUI thread
    std::mutex stderrMutex;                   // serialises the worker threads' lines
};

MessageRouting& routing() {
    static MessageRouting instance;
    return instance;
}

void threadAwareMessageHandler(QtMsgType type, const QMessageLogContext& context,
                               const QString& message) {
    const QCoreApplication* app = QCoreApplication::instance();
    const bool guiThread = app == nullptr || QThread::currentThread() == app->thread();
    if ((guiThread || type == QtFatalMsg) && routing().qtTestHandler != nullptr) {
        routing().qtTestHandler(type, context, message);
        return;
    }
    const QByteArray line = qFormatLogMessage(type, context, message).toLocal8Bit();
    const std::scoped_lock lock(routing().stderrMutex);
    std::cerr.write(line.constData(), line.size());
    std::cerr << '\n';
    std::cerr.flush();
}

void installThreadAwareMessageHandler() {
    const QtMessageHandler previous = qInstallMessageHandler(&threadAwareMessageHandler);
    if (previous != &threadAwareMessageHandler) {
        routing().qtTestHandler = previous;
    }
}

} // namespace

// Test hooks for the QML tests (context property `testSupport`): things QML must not do in the
// product (configure a tab without the picker, fabricate errors, reset the tabs).
class QmlTestSupport : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString screenshotDir READ screenshotDir CONSTANT)
    // Plan 0028 Phase C: the text rendering grabs go here (HWIO_TEXT_GRABS; "" = not saved).
    Q_PROPERTY(QString textGrabsDir READ textGrabsDir CONSTANT)
    // ADR-0205: QSG_DISTANCEFIELD_ANTIALIASING of this process ("" = not set).
    Q_PROPERTY(QString textAntialiasing READ textAntialiasing CONSTANT)
    // The console performance test (plan 0005) runs only with HWIO_CONSOLE_PERF_SECONDS > 0.
    Q_PROPERTY(int perfSeconds READ perfSeconds CONSTANT)

public:
    QmlTestSupport(hwio::gui::AppViewModel* app, QString directory,
                   std::shared_ptr<hwio::hw::pcsc::FakePcscApi> nfc = {},
                   std::shared_ptr<bool> jlinkSoftware = std::make_shared<bool>(true))
        : m_app(app), m_dir(std::move(directory)), m_nfc(std::move(nfc)),
          m_jlinkSoftware(std::move(jlinkSoftware)) {
        QObject::connect(&m_app->probeScanner(), &hwio::gui::ProbeScanner::scanned, this,
                         [this] { ++m_probeScans; });
    }
    // Review 0009 (TSan): from initTestCase(), after Qt Test has installed its message handler.
    Q_INVOKABLE static void routeWorkerThreadMessages() { installThreadAwareMessageHandler(); }
    [[nodiscard]] static int perfSeconds() {
        return qEnvironmentVariableIntValue("HWIO_CONSOLE_PERF_SECONDS");
    }

    // Another fake J-Link scenario for the sessions opened from now on ("" = the default one).
    // The probe scanner follows at once: a fake library copy reads the scenario only when it is
    // loaded, and the scanner keeps its copy while any picker is visible (ADR-0093) - since plan
    // 0053 the Choose device tab nearly always is, so a copy loaded under the previous scenario
    // could serve scans for the rest of the file. Its last result, which every new picker shows
    // (and preselects from) at once, could also be the previous scenario's. So the scanner drops
    // its copy here and this returns only after a scan with a new copy has been delivered.
    Q_INVOKABLE [[nodiscard]] bool useScenario(const QString& json) const {
        const QByteArray utf8 =
            json.isEmpty() ? QByteArray(hwio::gui::test::twoProbesScenario) : json.toUtf8();
        if (!hwio::gui::test::useFakeJLink(m_dir, utf8.constData())) {
            return false;
        }
        return syncProbeScanner();
    }

    // VmRSS of this process in MiB (Linux; 0 elsewhere).
    Q_INVOKABLE [[nodiscard]] static double rssMegabytes() {
        QFile status(QStringLiteral("/proc/self/status"));
        if (!status.open(QIODevice::ReadOnly)) {
            return 0;
        }
        for (const QByteArray& line : status.readAll().split('\n')) {
            if (line.startsWith("VmRSS:")) {
                return line.mid(6).trimmed().split(' ').value(0).toDouble() / 1024.0;
            }
        }
        return 0;
    }

    // Blocks the GUI thread (forces the session's event queue to overflow).
    Q_INVOKABLE static void blockGuiThread(int milliseconds) {
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
    }

    // The newest sequence number of a tab's console log (lines received so far).
    Q_INVOKABLE [[nodiscard]] double consoleLastSeq(int index) const {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr ? static_cast<double>(tab->consoleLog()->lastSeq()) : 0;
    }

    // ADR-0369: whether a line of a tab's console log (shell channel) contains `part`.
    Q_INVOKABLE [[nodiscard]] bool consoleHasLine(int index, const QString& part) const {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        if (tab == nullptr) {
            return false;
        }
        const std::string needle = part.toStdString();
        return std::ranges::any_of(tab->consoleLog()->linesSince(0), [&](const auto& line) {
            return line.text.find(needle) != std::string::npos;
        });
    }

    [[nodiscard]] static QString screenshotDir() {
        return qEnvironmentVariable("HWIO_SCREENSHOT_DIR");
    }
    [[nodiscard]] static QString textGrabsDir() { return qEnvironmentVariable("HWIO_TEXT_GRABS"); }
    [[nodiscard]] static QString textAntialiasing() {
        return qEnvironmentVariable("QSG_DISTANCEFIELD_ANTIALIASING");
    }

    Q_INVOKABLE bool configureTab(int index, const QString& target, int serial,
                                  const QString& product) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr && tab->configure(QStringLiteral("chester"), target,
                                                static_cast<std::uint32_t>(serial), product);
    }

    // Plan 0039: a tab of the STM32 chip device on `chip`.
    Q_INVOKABLE bool configureStm32Tab(int index, const QString& chip, int serial,
                                       const QString& product) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr && tab->configure(QStringLiteral("stm32"), chip,
                                                static_cast<std::uint32_t>(serial), product);
    }

    // Plan 0039: a raw binary of `size` bytes (0x5A).
    Q_INVOKABLE [[nodiscard]] QUrl writeBin(const QString& name, int size) const {
        return write(name, QByteArray(size, '\x5A'));
    }

    // Plan 0040: a CHESTER with the APP and the LoRaWAN connector (moveCable() moves the J-Link);
    // the module (STM32L072CZ, RDP `rdp`) answers only while the application MCU is held.
    Q_INVOKABLE [[nodiscard]] bool useLrwBoard(int rdp) const {
        if (!moveCable(QStringLiteral("app"))) {
            return false;
        }
        const QString json = QStringLiteral(
                                 R"({"probes": [{"serialNumber": 801000001, "product": "Test Probe",
                "rtt": {"output": [{"atMs": 0, "buffer": 0, "text": "uart:~$ booted\n"}]},
                "connectors": {"file": "%1", "initial": "app", "chips": {"app": {},
                "lrw": {"family": "stm32l0", "devId": 1095, "revId": 8200, "flashKib": 192,
                        "eepromBytes": 6144, "needsHalted": "app", "rdp": %2}}}}]})")
                                 .arg(m_dir + QStringLiteral("/connector"))
                                 .arg(rdp);
        return useScenario(json);
    }
    Q_INVOKABLE [[nodiscard]] bool moveCable(const QString& connector) const {
        return write(QStringLiteral("connector"), connector.toUtf8()).isValid();
    }
    // Plan 0040: an Intel HEX for the LoRaWAN module (STM32 flash at 0x08000000).
    Q_INVOKABLE [[nodiscard]] QUrl writeModuleHex(const QString& name, int size) const {
        std::vector<hwio::firmware::Segment> segments;
        segments.push_back(hwio::firmware::Segment{
            .address = 0x08000000,
            .data = std::vector<std::byte>(static_cast<std::size_t>(size), std::byte{0x3C})});
        const auto image = hwio::firmware::FirmwareImage::fromSegments(std::move(segments));
        return write(name, image ? QByteArray::fromStdString(hwio::firmware::test::toHex(*image))
                                 : QByteArray());
    }

    // ---- plan 0058 Phase C: STICKER over J-Link -------------------------------------------------
    // A J-Link STICKER tab on probe `serial` (the scenario's chip should be "family": "stm32wl").
    Q_INVOKABLE bool configureStickerTab(int index, int serial, const QString& product) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr && tab->configure(QStringLiteral("sticker"), QStringLiteral("app"),
                                                static_cast<std::uint32_t>(serial), product);
    }
    // The prepared STICKER firmware of this test process comes from a local HTTP fixture (64 bytes
    // 0x3C at 0x08000000, then 16 unique bytes; test-only HWIO_DESIGNATED_URL / _SHA256 - never
    // github.com). Returns the fixture's request count of it so far (-1 when the fixture does not
    // listen).
    Q_INVOKABLE int useStickerFirmware() {
        if (!m_stickerFirmware) {
            m_stickerFirmware.emplace();
            std::vector<hwio::firmware::Segment> segments;
            segments.push_back(hwio::firmware::Segment{
                .address = 0x08000000, .data = std::vector<std::byte>(64, std::byte{0x3C})});
            // Unique bytes after them: never in the firmware cache of an earlier run.
            const QByteArray unique = QUuid::createUuid().toRfc4122();
            std::vector<std::byte> tail;
            for (const char c : unique) {
                tail.push_back(static_cast<std::byte>(c));
            }
            segments.push_back(hwio::firmware::Segment{.address = 0x08000040, .data = tail});
            const auto image = hwio::firmware::FirmwareImage::fromSegments(std::move(segments));
            const QByteArray hex =
                image ? QByteArray::fromStdString(hwio::firmware::test::toHex(*image))
                      : QByteArray();
            m_stickerFirmware->set(QStringLiteral("/chester/sticker.hex"),
                                   hwio::firmware::test::HttpFixture::Response::ok(hex));
            qputenv("HWIO_DESIGNATED_URL",
                    (m_stickerFirmware->baseUrl() + QStringLiteral("/sticker.hex")).toUtf8());
            qputenv("HWIO_DESIGNATED_SHA256",
                    QCryptographicHash::hash(hex, QCryptographicHash::Sha256).toHex());
        }
        return m_stickerFirmware->listening()
                   ? m_stickerFirmware->requests(QStringLiteral("/chester/sticker.hex"))
                   : -1;
    }

    // Plan 0012: a Bluetooth tab (as restored: Disconnected).
    // ---- plan 0042: STICKER over NFC (the simulated PC/SC service of this file) ---------------
    // Places a simulated STICKER (FW 2.0.0, the keys of tests/nfc_scenarios/keys.csv) on the
    // reader, or takes it away (serial 0).
    Q_INVOKABLE void nfcPlaceSticker(double serial) const {
        if (!m_nfc) {
            return;
        }
        if (serial <= 0) {
            m_nfc->setTag(nfcReader, nullptr);
            return;
        }
        hwio::sticker::fake::FakeStickerOptions options;
        options.serial = static_cast<std::uint32_t>(serial);
        options.rebootReads = 4;
        m_nfc->setTag(nfcReader, std::make_shared<hwio::sticker::fake::FakeSt25dv>(options));
    }
    // Plan 0068 (ADR-0468, test builds): the keys of the STICKERs come from stickerKeysFile()
    // (`use` true) or from the application's (temporary) database again.
    Q_INVOKABLE void useStickerKeys(bool use) const {
        m_app->stickers()->setTestKeyFile(
            use ? std::filesystem::path(stickerKeysFile().toLocalFile().toStdU16String())
                : std::filesystem::path());
    }
    // A key file with STICKER 2162190413 ("Front door").
    Q_INVOKABLE [[nodiscard]] QUrl stickerKeysFile() const {
        const QString path = m_dir + QStringLiteral("/sticker-keys.csv");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return {};
        }
        file.write("serial,name,secret_key,vendor_key,tags\n"
                   "2162190413,Front door,000102030405060708090a0b0c0d0e0f,"
                   "101112131415161718191a1b1c1d1e1f,test\n");
        return QUrl::fromLocalFile(path);
    }
    static constexpr std::string_view nfcReader =
        "ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] (RR673-000211) 00 00";

    Q_INVOKABLE bool configureBleTab(int index, const QString& id, const QString& name) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr && tab->configureBle(QStringLiteral("chester"), id, name);
    }

    // ---- plan 0044: remote support sessions -------------------------------------------------
    // A fake relay (libs/remote/tests FakeRelay); the setting remote/relayUrl points to it.
    Q_INVOKABLE bool startFakeRelay() {
        m_participant.reset();
        m_relay = std::make_unique<hwio::remote::testing::FakeRelay>();
        // A build that rejects the fake relay's plain-http loopback URL would fall back to the
        // real relay: fail instead of ever contacting it.
        if (!hwio::remote::parseRelayUrl(m_relay->url().toString().toStdString())) {
            qWarning() << "startFakeRelay: this build does not accept the fake relay URL";
            m_relay.reset();
            return false;
        }
        return m_app->settingsStore()
            ->setValue(QStringLiteral("remote/relayUrl"), m_relay->url().toString())
            .has_value();
    }
    Q_INVOKABLE void stopFakeRelay() {
        m_participant.reset();
        m_relay.reset();
        if (!m_app->settingsStore()->setValue(QStringLiteral("remote/relayUrl"), QString())) {
            qWarning() << "stopFakeRelay: the relay URL setting was not cleared";
        }
    }
    // A raw Socket.IO participant (the web Terminal) on session `code` ("482 913" or "482913").
    Q_INVOKABLE bool remoteJoin(const QString& code) {
        if (!m_relay) {
            return false;
        }
        QString digits = code;
        digits.remove(QLatin1Char(' '));
        m_participant = std::make_unique<hwio::remote::testing::RawParticipant>(
            m_relay->url(), QStringLiteral("/") + QString::number(digits.toUInt()));
        return true;
    }
    // The participant sends `write` (a shell line) / an operation request (tunnel object).
    Q_INVOKABLE void remoteWrite(const QString& line) const {
        if (m_participant) {
            m_participant->emitEvent(QStringLiteral("write"), line);
        }
    }
    Q_INVOKABLE void remoteRequest(const QString& kind, const QString& target) const {
        const auto opKind = hwio::remote::tunnel::kindFromId(kind.toStdString());
        const auto opTarget = hwio::remote::tunnel::targetFromId(target.toStdString());
        if (m_participant && opKind && opTarget) {
            m_participant->emitEvent(QStringLiteral("write"), hwio::remote::tunnel::encodeJoiner(
                                                                  hwio::remote::tunnel::OpRequest{
                                                                      .id = "qml-op",
                                                                      .kind = *opKind,
                                                                      .target = *opTarget,
                                                                      .firmwareId = std::nullopt}));
        }
    }
    // ADR-0363: the code of the last op-result the participant received ("ok" for success, ""
    // for none).
    Q_INVOKABLE [[nodiscard]] QString remoteLastResult() const {
        QString result;
        if (!m_participant) {
            return result;
        }
        for (const auto& event : m_participant->named(QStringLiteral("at"))) {
            if (auto message = hwio::remote::tunnel::decodeHost(event.payload)) {
                if (const auto* r = std::get_if<hwio::remote::tunnel::OpResult>(&*message)) {
                    result =
                        r->ok ? QStringLiteral("ok") : QString::fromStdString(r->code.value_or(""));
                }
            }
        }
        return result;
    }
    // ADR-0439: the participant (a Monitor joiner) leaves the session (tunnel `leave`).
    Q_INVOKABLE void remoteLeave() const {
        if (m_participant) {
            m_participant->emitEvent(QStringLiteral("write"), hwio::remote::tunnel::encodeJoiner(
                                                                  hwio::remote::tunnel::Leave{}));
        }
    }
    // ADR-0439: the number of tunnel `leave` messages the participant (a host) received.
    Q_INVOKABLE [[nodiscard]] int remoteReceivedLeave() const {
        int count = 0;
        if (m_participant) {
            for (const auto& event : m_participant->named(QStringLiteral("write"))) {
                if (auto message = hwio::remote::tunnel::decodeJoiner(event.payload);
                    message && std::holds_alternative<hwio::remote::tunnel::Leave>(*message)) {
                    ++count;
                }
            }
        }
        return count;
    }
    // The participant acts as a Monitor host: a sync and its hello (operations; `lteUpdate`: the
    // guided LTE update in opKinds, with support's questions, ADR-0368; the `leave` cap of
    // ADR-0439).
    Q_INVOKABLE void remoteMonitorHost(bool lteUpdate) const {
        if (!m_participant) {
            return;
        }
        QJsonObject sync;
        sync.insert(QStringLiteral("state"), QStringLiteral("connected"));
        sync.insert(QStringLiteral("commands"), QJsonArray());
        m_participant->emitEvent(QStringLiteral("sync"), sync);
        namespace tunnel = hwio::remote::tunnel;
        std::vector<tunnel::OpKind> kinds{tunnel::OpKind::Reset};
        if (lteUpdate) {
            kinds.push_back(tunnel::OpKind::LteUpdate);
        }
        m_participant->emitEvent(QStringLiteral("at"), tunnel::encodeHost(tunnel::HostHello{
                                                           .app = "hwio-monitor",
                                                           .version = "2.1.0",
                                                           .device = {.name = "CHESTER-M",
                                                                      .serial = "1",
                                                                      .transport = "jlink",
                                                                      .firmware = {}},
                                                           .ops = true,
                                                           .opKinds = kinds,
                                                           .opQuestions = lteUpdate,
                                                           .caps = {"leave"}}));
    }
    // The ID of the last operation request the participant received ("" for none).
    [[nodiscard]] std::string remoteRequestId() const {
        std::string id;
        if (m_participant) {
            for (const auto& event : m_participant->named(QStringLiteral("write"))) {
                if (auto message = hwio::remote::tunnel::decodeJoiner(event.payload)) {
                    if (const auto* r = std::get_if<hwio::remote::tunnel::OpRequest>(&*message)) {
                        id = r->id;
                    }
                }
            }
        }
        return id;
    }
    // The participant (a Monitor host) answers the last request: op-accepted, an op-question
    // (ADR-0368: "continue" | "continueWithoutCopy", qid "q-qml"), the op-result (`code` "" = ok).
    Q_INVOKABLE void remoteHostAccept() const {
        if (m_participant) {
            m_participant->emitEvent(QStringLiteral("at"), hwio::remote::tunnel::encodeHost(
                                                               hwio::remote::tunnel::OpAccepted{
                                                                   .id = remoteRequestId()}));
        }
    }
    Q_INVOKABLE void remoteHostQuestion(const QString& question) const {
        const auto kind = hwio::remote::tunnel::questionFromId(question.toStdString());
        if (m_participant && kind) {
            m_participant->emitEvent(
                QStringLiteral("at"),
                hwio::remote::tunnel::encodeHost(hwio::remote::tunnel::OpQuestion{
                    .id = remoteRequestId(), .qid = "q-qml", .question = *kind}));
        }
    }
    Q_INVOKABLE void remoteHostResult(const QString& code) const {
        if (m_participant) {
            m_participant->emitEvent(
                QStringLiteral("at"),
                hwio::remote::tunnel::encodeHost(hwio::remote::tunnel::OpResult{
                    .id = remoteRequestId(),
                    .ok = code.isEmpty(),
                    .code = code.isEmpty() ? std::nullopt : std::optional(code.toStdString())}));
        }
    }
    // ADR-0368: the last op-answer the participant received: "yes", "no" or "" (none).
    Q_INVOKABLE [[nodiscard]] QString remoteLastAnswer() const {
        QString answer;
        if (m_participant) {
            for (const auto& event : m_participant->named(QStringLiteral("write"))) {
                if (auto message = hwio::remote::tunnel::decodeJoiner(event.payload)) {
                    if (const auto* a = std::get_if<hwio::remote::tunnel::OpAnswer>(&*message)) {
                        answer = a->yes ? QStringLiteral("yes") : QStringLiteral("no");
                    }
                }
            }
        }
        return answer;
    }
    // ADR-0364: the participant (a Monitor host) sends its command tree: `names` at the top level.
    Q_INVOKABLE void remoteHostCommands(const QStringList& names) const {
        if (!m_participant) {
            return;
        }
        hwio::device::CommandTree tree;
        tree.setDashHSupported(true);
        std::vector<hwio::device::CommandEntry> entries;
        for (const QString& name : names) {
            entries.push_back(
                hwio::device::CommandEntry{.name = name.toStdString(), .help = "help"});
        }
        (void)tree.setChildren({}, entries);
        m_participant->emitEvent(QStringLiteral("at"),
                                 hwio::remote::tunnel::encodeCommands(tree, true));
    }
    // ADR-0364: the top-level commands of the last tree the participant received ("" for none).
    Q_INVOKABLE [[nodiscard]] QString remoteReceivedCommands() const {
        QString names;
        if (m_participant) {
            for (const auto& event : m_participant->named(QStringLiteral("at"))) {
                if (auto message = hwio::remote::tunnel::decodeHost(event.payload)) {
                    if (const auto* c =
                            std::get_if<hwio::remote::tunnel::HostCommands>(&*message)) {
                        QStringList list;
                        for (const auto& node : c->tree->root().children) {
                            list.append(QString::fromStdString(node.name));
                        }
                        names = list.join(QLatin1Char(' '));
                    }
                }
            }
        }
        return names;
    }
    // The path of the last tunnel `learn` the participant received (words joined by spaces).
    Q_INVOKABLE [[nodiscard]] QString remoteLearnRequest() const {
        QString path;
        if (m_participant) {
            for (const auto& event : m_participant->named(QStringLiteral("write"))) {
                if (auto message = hwio::remote::tunnel::decodeJoiner(event.payload)) {
                    if (const auto* learn = std::get_if<hwio::remote::tunnel::Learn>(&*message)) {
                        QStringList words;
                        for (const std::string& word : learn->path) {
                            words.append(QString::fromStdString(word));
                        }
                        path = words.join(QLatin1Char(' '));
                    }
                }
            }
        }
        return path;
    }
    // The kind of the last operation request the participant received ("" for none).
    Q_INVOKABLE [[nodiscard]] QString remoteRequestedKind() const {
        QString kind;
        if (m_participant) {
            for (const auto& event : m_participant->named(QStringLiteral("write"))) {
                if (auto message = hwio::remote::tunnel::decodeJoiner(event.payload)) {
                    if (const auto* r = std::get_if<hwio::remote::tunnel::OpRequest>(&*message)) {
                        kind = QString::fromLatin1(hwio::remote::tunnel::kindId(r->kind));
                    }
                }
            }
        }
        return kind;
    }
    // Events of `name` the participant received ("sync", "at", ...).
    Q_INVOKABLE [[nodiscard]] int remoteReceived(const QString& name) const {
        return m_participant ? static_cast<int>(m_participant->named(name).size()) : 0;
    }
    // The participant acts as a web Terminal host: a sync with `line` as device output (the web
    // host sends one on every newClient), then at/read lines with remoteHostRead().
    Q_INVOKABLE void remoteHostSync(const QString& line) const {
        if (!m_participant) {
            return;
        }
        QJsonObject response;
        response.insert(QStringLiteral("outputs"), QJsonArray{line});
        response.insert(QStringLiteral("result"), 0);
        QJsonObject entry;
        entry.insert(QStringLiteral("id"), QStringLiteral("system-2026-11-10T10:00:00.000Z"));
        entry.insert(QStringLiteral("timestamp"), QStringLiteral("2026-11-10T10:00:00.000Z"));
        entry.insert(QStringLiteral("command"), QStringLiteral("(device output)"));
        entry.insert(QStringLiteral("index"), 0);
        entry.insert(QStringLiteral("response"), response);
        QJsonObject sync;
        sync.insert(QStringLiteral("state"), QStringLiteral("connected"));
        sync.insert(QStringLiteral("commands"), QJsonArray{entry});
        m_participant->emitEvent(QStringLiteral("sync"), sync);
    }

    // The participant (a host) sends one line of device output (`at` {event: "read"}).
    Q_INVOKABLE void remoteHostRead(const QString& line) const {
        if (!m_participant) {
            return;
        }
        QJsonObject at;
        at.insert(QStringLiteral("event"), QStringLiteral("read"));
        at.insert(QStringLiteral("data"), line);
        m_participant->emitEvent(QStringLiteral("at"), at);
    }

    // Keeps one Choose device tab (busy pages are finished first).
    Q_INVOKABLE void resetTabs() {
        // Plan 0052: the open wizards (per tab and global) close first.
        for (int i = 0; i < m_app->tabs()->count(); ++i) {
            m_app->tabs()->at(i)->wizard()->cancel(true);
            // Plan 0042: unsaved STICKER configuration changes would make closeTab ask.
            m_app->tabs()->at(i)->discardUnsavedChanges();
        }
        m_app->globalWizard()->cancel(true);
        while (m_app->tabs()->count() > 1) {
            finishWork(m_app->tabs()->count() - 1);
            m_app->closeTab(m_app->tabs()->count() - 1);
        }
        finishWork(0);
        m_app->closeTab(0); // replaced by a new Choose device tab
        m_app->closeGlobalPage();
        m_app->setShortcutOverlayVisible(false);
    }

    // Plan 0015 B3: the crash handler's marker as after a crash, then the start-up check again.
    Q_INVOKABLE void simulateCrash() const {
        const QString dir = m_dir + QStringLiteral("/crashes");
        QDir().mkpath(dir);
        QFile marker(dir + QStringLiteral("/last-crash"));
        if (marker.open(QIODevice::WriteOnly)) {
            marker.write("crash-hwio-monitor-20261026-100000.txt\n");
        }
        marker.close();
        m_app->refreshCrashNotice();
    }
    Q_INVOKABLE [[nodiscard]] bool crashMarkerExists() const {
        return QFile::exists(m_dir + QStringLiteral("/crashes/last-crash"));
    }

    // Plan 0016 C2: the automatic update check at once (development builds never schedule it),
    // against the local fixture (HWIO_UPDATE_URL); the update state of the previous test removed.
    Q_INVOKABLE void checkForUpdatesAutomatically() const {
        m_app->updateService().checkAutomatically();
    }
    Q_INVOKABLE void resetUpdate() const {
        const auto set = [this](const QString& key, const QVariant& value) {
            if (!m_app->settingsStore()->setValue(key, value)) {
                qWarning() << "resetUpdate:" << key << "not written";
            }
        };
        for (const char* key : {"update/skippedVersion", "update/lastCheck", "update/lastResult"}) {
            set(QString::fromLatin1(key), QString());
        }
        set(QStringLiteral("update/autoCheck"), true);
        set(QStringLiteral("update/includePrerelease"), false);
        m_app->update()->dismiss();
    }
    // Plan 0033: a setting written through the store (e.g. advanced/expertActions).
    Q_INVOKABLE [[nodiscard]] bool setSetting(const QString& key, const QVariant& value) const {
        return static_cast<bool>(m_app->settingsStore()->setValue(key, value));
    }
    // Plan 0045: as on the first start (ui/mode not stored; the setup wizard's Welcome asks it).
    Q_INVOKABLE [[nodiscard]] bool resetUiMode() const {
        if (!m_app->settingsStore()->removeGroup(QStringLiteral("ui/mode"))) {
            return false;
        }
        m_app->uiMode()->reload();
        return true;
    }
    // Plan 0078: as on the first start (ui/useJLink not stored, J-Link on), and the answer of
    // the quick lookup of J-Link Software (JLinkUseController::softwarePresent).
    Q_INVOKABLE [[nodiscard]] bool resetJLinkUse() const {
        if (!m_app->settingsStore()->removeGroup(QStringLiteral("ui/useJLink")) ||
            !m_app->settingsStore()->removeGroup(QStringLiteral("ui/offerJLink"))) {
            return false;
        }
        m_app->jlinkUse()->reload();
        return true;
    }
    Q_INVOKABLE void setJLinkSoftwarePresent(bool present) const { *m_jlinkSoftware = present; }
    // The watcher found J-Link Software (`usb` false) or a SEGGER USB device, as a new start.
    Q_INVOKABLE void reportJLinkDetected(bool usb) const {
        m_app->jlinkUse()->resetRun();
        m_app->jlinkUse()->reportDetected(
            usb ? hwio::gui::JLinkUseController::DetectionSource::UsbDevice
                : hwio::gui::JLinkUseController::DetectionSource::Software);
    }
    // The start-up check as at a start (StartupCheck::run); the decision (0 None, 1 Welcome,
    // 2 JLinkNeeded) once made, -1 while it runs.
    Q_INVOKABLE void runStartupCheck() {
        m_startupCheck = std::make_unique<hwio::gui::StartupCheck>(*m_app, nullptr);
        m_startupCheck->run();
    }
    Q_INVOKABLE [[nodiscard]] int startupDecision() const {
        return m_startupCheck && m_startupCheck->decision()
                   ? static_cast<int>(*m_startupCheck->decision())
                   : -1;
    }
    // Probe scans delivered by the scanner (plan 0078: none while J-Link is off).
    Q_INVOKABLE [[nodiscard]] int probeScanCount() const { return m_probeScans; }
    // A Choose device tab of an application without Bluetooth and NFC (D16), J-Link use from the
    // application; owned here (one at a time).
    Q_INVOKABLE [[nodiscard]] QObject* radiolessTab() {
        hwio::gui::TabContext context;
        context.settings = m_app->settingsStore();
        context.jlinkEnabled = [app = m_app] { return app->jlinkUse()->enabled(); };
        m_radiolessTab =
            std::make_unique<hwio::gui::DeviceTabViewModel>(std::move(context), nullptr);
        QObject::connect(m_app->jlinkUse(), &hwio::gui::JLinkUseController::enabledChanged,
                         m_radiolessTab.get(), &hwio::gui::DeviceTabViewModel::onJLinkUseChanged);
        QJSEngine::setObjectOwnership(m_radiolessTab.get(), QJSEngine::CppOwnership);
        return m_radiolessTab.get();
    }
    Q_INVOKABLE [[nodiscard]] QString setting(const QString& key) const {
        return m_app->settingsStore()->value(key).toString();
    }

    Q_INVOKABLE [[nodiscard]] QObject* testPage(int index) const {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr ? tab->pageViewModel(QStringLiteral("test")) : nullptr;
    }

    Q_INVOKABLE void finishWork(int index) {
        if (hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index); tab != nullptr) {
            tab->clearBusy(QStringLiteral("test"));
        }
    }

    Q_INVOKABLE [[nodiscard]] static QVariant error(const QString& code, bool withWizard) {
        hwio::Error error = hwio::makeError(
            hwio::errorCodeFromId(code.toStdString()).value_or(hwio::ErrorCode::InternalUnexpected),
            "VTref = 0 mV · J-Link 801000001");
        error.message = "The device is not powered.";
        error.cause = "the target voltage is 0.0 V.";
        error.suggestion = "connect power, then reconnect.";
        if (withWizard) {
            error.wizard = hwio::WizardId::ConnectDevice;
        } else {
            error.wizard.reset();
        }
        return QVariant::fromValue(hwio::gui::ErrorInfo(error));
    }

    // An error with its default texts and wizard (e.g. probe.open_failed -> troubleshooting).
    Q_INVOKABLE [[nodiscard]] static QVariant defaultError(const QString& code) {
        return QVariant::fromValue(hwio::gui::ErrorInfo(
            hwio::makeError(hwio::errorCodeFromId(code.toStdString())
                                .value_or(hwio::ErrorCode::InternalUnexpected))));
    }

    // The open test wizard (its test hooks: goTo, startOperation, finishOperation), or null.
    // Plan 0052: the current tab's wizard, else the global one, else another tab's.
    Q_INVOKABLE [[nodiscard]] QObject* openWizard() const {
        if (const auto* tab = m_app->currentTabViewModel();
            tab != nullptr && tab->wizard()->isOpen()) {
            return tab->wizard()->wizard();
        }
        if (m_app->globalWizard()->isOpen()) {
            return m_app->globalWizard()->wizard();
        }
        for (int i = 0; i < m_app->tabs()->count(); ++i) {
            if (m_app->tabs()->at(i)->wizard()->isOpen()) {
                return m_app->tabs()->at(i)->wizard()->wizard();
            }
        }
        return nullptr;
    }
    // Plan 0052: the open test wizard of tab `index`, or null.
    Q_INVOKABLE [[nodiscard]] QObject* tabWizard(int index) const {
        const auto* tab = m_app->tabs()->at(index);
        return tab != nullptr ? tab->wizard()->wizard() : nullptr;
    }
    // Plan 0056: the open wizard of the global instance (the setup wizard), or null.
    Q_INVOKABLE [[nodiscard]] QObject* globalWizard() const {
        return m_app->globalWizard()->wizard();
    }

    // ---- plan 0006 (Flash page) ----
    // The Flash page view model of a tab.
    Q_INVOKABLE [[nodiscard]] QObject* flashPage(int index) const {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr ? tab->pageViewModel(QStringLiteral("flash")) : nullptr;
    }

    // Writes test firmware files into the test directory and returns their URLs: an Intel HEX
    // (`uicr`: with a UICR record of the application MCU), an LTE bundle, a modem firmware zip.
    Q_INVOKABLE [[nodiscard]] QUrl writeHex(const QString& name, int size, bool uicr) const {
        std::vector<hwio::firmware::Segment> segments;
        segments.push_back(hwio::firmware::Segment{
            .address = 0x1000,
            .data = std::vector<std::byte>(static_cast<std::size_t>(size), std::byte{0x5A})});
        if (uicr) {
            segments.push_back(hwio::firmware::Segment{
                .address = 0x10001200, .data = std::vector<std::byte>(4, std::byte{1})});
        }
        const auto image = hwio::firmware::FirmwareImage::fromSegments(std::move(segments));
        return write(name, image ? QByteArray::fromStdString(hwio::firmware::test::toHex(*image))
                                 : QByteArray());
    }

    Q_INVOKABLE [[nodiscard]] QUrl writeBundle() const {
        const QByteArray modem = hwio::firmware::test::zipBytes(
            {{.name = "firmware.update.image.segments.0.hex", .data = ":00000001FF\n"}});
        const QUrl hex = writeHex(QStringLiteral("application.hex"), 4096, false);
        QFile file(hex.toLocalFile());
        (void)file.open(QIODevice::ReadOnly);
        return write(QStringLiteral("chester-lte-v3.0.0.zip"),
                     hwio::firmware::test::zipBytes(
                         {{.name = "modem.zip", .data = modem.toStdString()},
                          {.name = "application.hex", .data = file.readAll().toStdString()}}));
    }

    // Plan 0051: a text file in the test folder (e.g. the fake J-Link's connector file); its
    // local path.
    Q_INVOKABLE [[nodiscard]] QString writeText(const QString& name, const QString& text) const {
        return write(name, text.toUtf8()).toLocalFile();
    }

    Q_INVOKABLE [[nodiscard]] QUrl writeModemZip() const {
        return write(
            QStringLiteral("mfw_nrf91x1_2.0.2.zip"),
            hwio::firmware::test::zipBytes(
                {{.name = "firmware.update.image.segments.0.hex", .data = ":00000001FF\n"}}));
    }

    // Shows a connection error in the tab's ErrorPanel (as a failed open() would).
    Q_INVOKABLE void setConnectionError(int index, const QString& code) {
        if (hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index); tab != nullptr) {
            tab->connection()->setOpenError(
                hwio::makeError(hwio::errorCodeFromId(code.toStdString())
                                    .value_or(hwio::ErrorCode::InternalUnexpected)));
        }
    }

    // A session warning in the tab's shell banner (as DeviceSession::warning would give it).
    Q_INVOKABLE void setConnectionWarning(int index, const QString& code) {
        if (hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index); tab != nullptr) {
            hwio::Error warning = hwio::makeError(
                hwio::errorCodeFromId(code.toStdString())
                    .value_or(hwio::ErrorCode::InternalUnexpected),
                code == QStringLiteral("io.write_failed")
                    ? "console/chester-app-20261016-101500-801000001.log: No space left on device"
                    : "J-Link 801000001 firmware: compiled Mar 3 2021");
            tab->connection()->setWarning(warning);
        }
    }

    // ---- console (plan 0005): lines without a device ----
    Q_INVOKABLE [[nodiscard]] QObject* consoleViewModel(int index) const {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        return tab != nullptr ? tab->pageViewModel(QStringLiteral("console")) : nullptr;
    }

    // channel 0 = shell, 1 = log; level 0 none, 1 D, 2 I, 3 W, 4 E; direction 0 out, 1 in, 2
    // marker.
    // "%1" in `text` is replaced by the line number.
    Q_INVOKABLE void appendConsoleLines(int index, int channel, int count, const QString& text,
                                        int level, int direction) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        if (tab == nullptr) {
            return;
        }
        for (int i = 0; i < count; ++i) {
            hwio::device::ConsoleLine line;
            line.channel = channel == 0 ? hwio::device::Channel::Shell : hwio::device::Channel::Log;
            line.dir = static_cast<hwio::device::Direction>(direction);
            line.level = static_cast<hwio::device::LogLevel>(level);
            line.time = std::chrono::system_clock::now();
            line.text = (text.contains(QStringLiteral("%1")) ? text.arg(i) : text).toStdString();
            tab->consoleLog()->append(std::move(line));
        }
        if (auto* console = qobject_cast<hwio::gui::ConsoleViewModel*>(consoleViewModel(index));
            console != nullptr) {
            console->refreshNow();
        }
    }

    // Plan 0021: a command in the tab's shared history (as if it had been sent).
    Q_INVOKABLE void addConsoleHistory(int index, const QString& command) const {
        if (const hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index); tab != nullptr) {
            m_app->historyStore().history(tab->profileId(), tab->consoleTargetId())->add(command);
        }
    }

    // Plan 0021: a learned top-level command tree for the tab's console (phase 2 learns it).
    Q_INVOKABLE void setConsoleCommands(int index, const QStringList& names) const {
        auto* console = qobject_cast<hwio::gui::ConsoleViewModel*>(consoleViewModel(index));
        if (console == nullptr) {
            return;
        }
        std::vector<hwio::device::CommandEntry> entries;
        for (const QString& name : names) {
            entries.push_back(hwio::device::CommandEntry{
                .name = name.toStdString(),
                .help = (name + QStringLiteral(" commands")).toStdString()});
        }
        hwio::device::CommandTree tree;
        (void)tree.setChildren({}, entries);
        console->setCommandTree(std::move(tree));
    }

    Q_INVOKABLE void addDroppedLines(int index, int count) const {
        if (auto* console = qobject_cast<hwio::gui::ConsoleViewModel*>(consoleViewModel(index));
            console != nullptr) {
            console->addDroppedLines(static_cast<quint64>(count));
        }
    }

    // Plan 0028: URLs opened through the console settings (docs, log file) are recorded instead.
    Q_INVOKABLE void interceptConsoleUrls(int index) {
        auto* console = qobject_cast<hwio::gui::ConsoleViewModel*>(consoleViewModel(index));
        if (console == nullptr || console->settings() == nullptr) {
            return;
        }
        m_openedUrls.clear();
        console->settings()->setUrlOpener([this](const QUrl& url) {
            m_openedUrls.append(url.toString());
            return true;
        });
    }
    Q_INVOKABLE [[nodiscard]] QStringList openedUrls() const { return m_openedUrls; }

    // ---- plan 0014 (MCP) ----
    // A port that was free a moment ago.
    Q_INVOKABLE [[nodiscard]] static int freePort() {
        QTcpServer probe;
        if (!probe.listen(QHostAddress(QHostAddress::LocalHost), 0)) {
            return 0;
        }
        return probe.serverPort();
    }
    // Another program on a port (mcp.port_in_use); 0 = released again.
    Q_INVOKABLE int blockPort(bool block) {
        if (!block) {
            m_blocker.close();
            return 0;
        }
        if (!m_blocker.isListening()) {
            (void)m_blocker.listen(QHostAddress(QHostAddress::LocalHost), 0);
        }
        return m_blocker.serverPort();
    }
    // A consent request of `client` as a tool would ask it (categories: "flash", "uicr", ...).
    Q_INVOKABLE void requestConsent(const QString& client, const QString& tool,
                                    const QStringList& categories, const QString& deviceId,
                                    const QVariantMap& details) {
        auto* mcp =
            m_app->findChild<hwio::gui::McpController*>(QString(), Qt::FindDirectChildrenOnly);
        if (mcp == nullptr) {
            return;
        }
        hwio::mcp::ConsentRequest request;
        request.client = {.name = client.toStdString(), .version = "1"};
        request.clientKey = client.toStdString();
        request.tool = tool.toStdString();
        request.deviceId = deviceId.toStdString();
        for (const QString& id : categories) {
            if (const auto category = hwio::mcp::consentCategoryFromId(id.toStdString())) {
                request.categories |= *category;
            }
        }
        request.details = QJsonObject::fromVariantMap(details);
        m_consentOutcomes.append(QStringLiteral("pending"));
        const qsizetype index = m_consentOutcomes.size() - 1;
        (void)mcp->broker().request(
            std::move(request), [this, index](const hwio::mcp::ConsentDecision& decision) {
                m_consentOutcomes[index] =
                    decision ? QStringLiteral("allowed")
                             : QString::fromLatin1(hwio::idOf(decision.error().code));
            });
    }
    // Plan 0062: the same for a customer's device (ConsentRequest::remoteDevice).
    Q_INVOKABLE void requestRemoteConsent(const QString& client, const QString& tool,
                                          const QStringList& categories, const QString& deviceId,
                                          const QVariantMap& details) {
        auto* mcp =
            m_app->findChild<hwio::gui::McpController*>(QString(), Qt::FindDirectChildrenOnly);
        if (mcp == nullptr) {
            return;
        }
        hwio::mcp::ConsentRequest request;
        request.client = {.name = client.toStdString(), .version = "1"};
        request.clientKey = client.toStdString();
        request.tool = tool.toStdString();
        request.deviceId = deviceId.toStdString();
        for (const QString& id : categories) {
            if (const auto category = hwio::mcp::consentCategoryFromId(id.toStdString())) {
                request.categories |= *category;
            }
        }
        request.details = QJsonObject::fromVariantMap(details);
        request.remoteDevice = true;
        m_consentOutcomes.append(QStringLiteral("pending"));
        const qsizetype index = m_consentOutcomes.size() - 1;
        (void)mcp->broker().request(
            std::move(request), [this, index](const hwio::mcp::ConsentDecision& decision) {
                m_consentOutcomes[index] =
                    decision ? QStringLiteral("allowed")
                             : QString::fromLatin1(hwio::idOf(decision.error().code));
            });
    }
    // Plan 0062: support allowed `client` for the remote tab `index` (as the tools do after the
    // prompt).
    Q_INVOKABLE [[nodiscard]] bool remoteAllowAi(int index, const QString& client) const {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        hwio::gui::GuiRemoteDevice* device =
            tab != nullptr ? tab->remoteJoin()->remoteDevice() : nullptr;
        if (device == nullptr) {
            return false;
        }
        hwio::mcp::RequestContext who;
        who.client = {.name = client.toStdString(), .version = "1"};
        who.clientKey = client.toStdString();
        device->allowAi(who);
        return true;
    }
    // Plan 0062: an AI client's reset on the remote tab `index` as the reset tool runs it (busy
    // text, request; Stop waiting detaches it). remoteAiOutcome(): "pending", "ok", "stopped" or
    // the error id.
    Q_INVOKABLE [[nodiscard]] bool remoteAiReset(int index) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        if (tab == nullptr) {
            return false;
        }
        hwio::gui::RemoteJoinViewModel* join = tab->remoteJoin();
        const QPointer<hwio::gui::RemoteJoinViewModel> guard(join);
        if (!join->beginAiBusy(QStringLiteral("AI: Resetting…"), [this, guard] {
                if (!guard.isNull()) {
                    guard->detachAiOperation(m_aiOperation);
                    guard->endAiBusy();
                }
                m_aiOutcome = QStringLiteral("stopped");
            })) {
            return false;
        }
        m_aiOutcome = QStringLiteral("pending");
        auto requested = join->requestAiOperation(
            hwio::mcp::tools::RemoteOperationRequest{
                .kind = hwio::mcp::tools::RemoteOperationKind::Reset, .target = "app"},
            hwio::mcp::tools::RemoteOperationCallbacks{
                .progress = {}, .done = [this, guard](const hwio::Status& status) {
                    if (!guard.isNull()) {
                        guard->endAiBusy();
                    }
                    m_aiOutcome = status ? QStringLiteral("ok")
                                         : QString::fromLatin1(hwio::idOf(status.error().code));
                }});
        if (!requested) {
            join->endAiBusy();
            return false;
        }
        m_aiOperation = *requested;
        return true;
    }
    Q_INVOKABLE [[nodiscard]] QString remoteAiOutcome() const { return m_aiOutcome; }
    // "pending", "allowed" or the error id of the request number `index`.
    Q_INVOKABLE [[nodiscard]] QString consentOutcome(int index) const {
        return m_consentOutcomes.value(index);
    }
    // An activity entry as the server records it.
    Q_INVOKABLE void recordActivity(const QString& client, const QString& tool,
                                    const QString& result) {
        if (auto* mcp = m_app->findChild<hwio::gui::McpController*>(QString(),
                                                                    Qt::FindDirectChildrenOnly)) {
            hwio::mcp::ActivityEntry entry;
            entry.time = QDateTime::currentDateTimeUtc();
            entry.client = client.toStdString();
            entry.clientKey = entry.client;
            entry.tool = tool.toStdString();
            entry.deviceId = "jlink:801000001";
            entry.arguments = R"({"command":"lte state"})";
            entry.result = result.toStdString();
            entry.duration = std::chrono::milliseconds(300);
            mcp->activity()->record(std::move(entry));
        }
    }
    // An AI operation on a tab (GuiDeviceProvider::beginBusy / endBusy); aiCancelled() tells
    // whether the device bar's Cancel reached it.
    Q_INVOKABLE void setAiBusy(int index, bool busy) {
        hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index);
        if (tab == nullptr) {
            return;
        }
        if (busy) {
            m_aiCancelled = false;
            tab->setBusy(QStringLiteral("ai"), QStringLiteral("AI: Flashing…"),
                         QStringLiteral("An AI assistant is running an operation."),
                         [this] { m_aiCancelled = true; });
        } else {
            tab->clearBusy(QStringLiteral("ai"));
        }
    }
    Q_INVOKABLE [[nodiscard]] bool aiCancelled() const { return m_aiCancelled; }
    Q_INVOKABLE void setAiCommandActive(int index, bool active) {
        if (hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index); tab != nullptr) {
            tab->setAiCommandActive(active);
        }
    }
    // Probe refreshes of the MCP provider still waiting for a scan.
    Q_INVOKABLE [[nodiscard]] int mcpRefreshPending() const {
        auto* mcp =
            m_app->findChild<hwio::gui::McpController*>(QString(), Qt::FindDirectChildrenOnly);
        return mcp != nullptr ? static_cast<int>(mcp->provider().pendingRefreshes()) : 0;
    }
    // A tab marked as opened by an AI client (the AI badge).
    Q_INVOKABLE void setOpenedBy(int index, const QString& client) {
        if (hwio::gui::DeviceTabViewModel* tab = m_app->tabs()->at(index); tab != nullptr) {
            tab->setOpenedBy(client, client.toStdString());
        }
    }

private:
    [[nodiscard]] QUrl write(const QString& name, const QByteArray& bytes) const {
        const QString path = m_dir + QLatin1Char('/') + name;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            return {};
        }
        file.write(bytes);
        return QUrl::fromLocalFile(path);
    }

    // useScenario(): the probe scanner drops every library copy loaded before the new scenario
    // was written and delivers a scan made with a fresh one (bounded: 20 s per wait). False when
    // that did not happen in time. Decided by the scanner's scan counters, not by the probes the
    // scan shows: a scenario may list no probes, the same probes as the previous one, or make the
    // library fail.
    [[nodiscard]] bool syncProbeScanner() const {
        using Clock = std::chrono::steady_clock;
        constexpr std::chrono::seconds timeout{20};
        hwio::gui::ProbeScanner& scanner = m_app->probeScanner();
        // The pickers' holds are given back for a moment (only the scanner's count: every picker
        // keeps its own `active`), so that the worker drops its copy. No events run on the GUI
        // thread meanwhile, so no picker takes or gives back a hold in between.
        const int holds = scanner.activeCount();
        for (int i = 0; i < holds; ++i) {
            scanner.release();
        }
        // A copy from before the write lives on while a scan started before now runs (it may be
        // loading the copy, so libraryLoaded() is still false) or while libraryLoaded() is true.
        // With no picker the worker drops it after that scan or when it wakes.
        const std::uint64_t startedBefore = scanner.scansStarted();
        const Clock::time_point dropDeadline = Clock::now() + timeout;
        while ((scanner.scansFinished() < startedBefore || scanner.libraryLoaded()) &&
               Clock::now() < dropDeadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        const bool dropped = scanner.scansFinished() >= startedBefore && !scanner.libraryLoaded();
        // Every scan started from now on loads a new copy, which reads the new scenario.
        const std::uint64_t startedFresh = scanner.scansStarted();
        for (int i = 0; i < holds; ++i) {
            scanner.acquire(); // the first one scans at once
        }
        if (holds == 0) {
            scanner.scanNow(); // with a copy loaded for this scan only
        }
        if (!dropped) {
            qWarning() << "useScenario: the probe scanner kept its library copy";
            return false;
        }
        if (scanner.suspended()) {
            return true; // plan 0036: no scan now; the next one uses a new copy
        }
        // Scans run one at a time and the n-th started carries sequence n.
        const Clock::time_point deadline = Clock::now() + timeout;
        while (Clock::now() < deadline) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            const std::optional<hwio::gui::ProbeScan>& last = scanner.last();
            if (last && last->sequence > startedFresh) {
                return true;
            }
            if (scanner.suspended()) {
                return true; // suspended meanwhile: the copy was dropped, the next scan reloads
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        qWarning() << "useScenario: no probe scan of the new scenario within" << timeout.count()
                   << "s";
        return false;
    }

    hwio::gui::AppViewModel* m_app;
    QString m_dir;
    std::shared_ptr<hwio::hw::pcsc::FakePcscApi> m_nfc;      // plan 0042
    std::shared_ptr<bool> m_jlinkSoftware;                   // plan 0078: the quick lookup's answer
    std::unique_ptr<hwio::gui::StartupCheck> m_startupCheck; // runStartupCheck()
    std::unique_ptr<hwio::gui::DeviceTabViewModel> m_radiolessTab;        // radiolessTab()
    int m_probeScans = 0;                                                 // probeScanCount()
    std::unique_ptr<hwio::remote::testing::FakeRelay> m_relay;            // plan 0044
    std::unique_ptr<hwio::remote::testing::RawParticipant> m_participant; // declared after it
    QStringList m_openedUrls;                                             // interceptConsoleUrls()
    std::optional<hwio::firmware::test::HttpFixture> m_stickerFirmware;   // useStickerFirmware()
    QTcpServer m_blocker;                                                 // blockPort()
    QStringList m_consentOutcomes;                                        // requestConsent()
    bool m_aiCancelled = false;                                           // setAiBusy()
    QString m_aiOutcome;                                   // remoteAiReset() (plan 0062)
    hwio::mcp::tools::RemoteOperationId m_aiOperation = 0; // remoteAiReset()
};

class Setup : public QObject {
    Q_OBJECT

public slots:
    void applicationAvailable() {
        // Qt Test writes to stdout, which is fully buffered on a pipe (ctest): after an abnormal
        // end the whole test log was lost (seen on the Windows CI runners). Unbuffered instead.
        (void)std::setvbuf(stdout, nullptr, _IONBF, 0);
        QStandardPaths::setTestModeEnabled(true);
        hwio::initApplicationIdentity();
        QQuickStyle::setStyle(QStringLiteral("Material"));
        hwio::gui::loadBundledFonts();
        (void)hwio::gui::test::useFakeJLink(m_dir.path(), hwio::gui::test::twoProbesScenario);
        // No nRF Util in the Qt Quick tests (whatever is installed): deterministic prerequisites.
        qputenv("HWIO_NRFUTIL", QFile::encodeName(m_dir.path() + QStringLiteral("/no-nrfutil")));
        // Plan 0021: the designated LTE firmware comes from a local fixture (never the internet;
        // test-only overrides HWIO_DESIGNATED_URL / HWIO_DESIGNATED_SHA256).
        const QByteArray modem = hwio::firmware::test::zipBytes(
            {{.name = "firmware.update.image.segments.0.hex", .data = ":00000001FF\n"}});
        const QByteArray bundle = hwio::firmware::test::zipBytes(
            {{.name = "modem.zip", .data = modem.toStdString()},
             {.name = "application.hex",
              .data = hwio::firmware::test::hexRecord(0, 0x1000, {1, 2, 3, 4}) +
                      hwio::firmware::test::eofRecord()}});
        m_lteFirmware.emplace();
        m_lteFirmware->set(QStringLiteral("/chester/lte.zip"),
                           hwio::firmware::test::HttpFixture::Response::ok(bundle));
        qputenv("HWIO_DESIGNATED_URL",
                (m_lteFirmware->baseUrl() + QStringLiteral("/lte.zip")).toUtf8());
        qputenv("HWIO_DESIGNATED_SHA256",
                QCryptographicHash::hash(bundle, QCryptographicHash::Sha256).toHex());
        // The catalog (test-only HWIO_CATALOG_URL) answers one firmware page (ADR-0166); other IDs
        // are unknown (404).
        m_lteFirmware->set(
            QStringLiteral("/chester/001543e218a04ffdbf65082532202736"),
            hwio::firmware::test::HttpFixture::Response::ok(QByteArrayLiteral(
                "<h2>hio-chester-push-fm:v4.0.1</h2><div>Download the HEX file:</div>"
                "<div>SHA256 checksum: "
                "0c7a2286d945c1e12bf9b4f0620beff519a8ade36f98c1da33527d18fa568f5a</div>"
                "<div>Upload date/time</div><div>2026-09-07 12:13:53</div>")));
        qputenv("HWIO_CATALOG_URL", m_lteFirmware->baseUrl().toUtf8());
        // Plan 0016: the release list for the update check (test-only HWIO_UPDATE_URL): a version
        // newer than any build of this source tree, and a newer pre-release.
        const QByteArray releases =
            R"([{"tag_name":"v2.999.1-rc.1","draft":false,"prerelease":true},)"
            R"({"tag_name":"v2.999.0","draft":false,"prerelease":false,)"
            R"("html_url":"https://github.com/hardwario/monitor/releases/tag/v2.999.0"}])";
        m_lteFirmware->set(QStringLiteral("/repos/hardwario/monitor/releases"),
                           hwio::firmware::test::HttpFixture::Response::ok(releases));
        qputenv("HWIO_UPDATE_URL",
                (m_lteFirmware->origin() + QStringLiteral("/repos/hardwario/monitor/releases"))
                    .toUtf8());
    }

    // One AppViewModel per test file (per QML engine): QML bindings of one engine never outlive it
    // on a shared C++ object (seen as leaked binding guards under LeakSanitizer otherwise).
    void createApp() {
        // Plan 0009: tst_connect_wizard.qml runs against the real Connect wizard.
        const bool realConnectWizard = QCoreApplication::arguments()
                                           .join(QLatin1Char(' '))
                                           .contains(QStringLiteral("tst_connect_wizard"));
        // Plan 0056 (B8): tst_wizard.qml tests the global instance with the global test wizard
        // ("first-run-setup", registered before the real SetupWizard: the first registration
        // wins); the other files get the real setup wizard.
        const bool globalTestWizard = QCoreApplication::arguments()
                                          .join(QLatin1Char(' '))
                                          .contains(QStringLiteral("/tst_wizard.qml"));
        const std::filesystem::path root(m_dir.path().toStdU16String());
        std::optional<hwio::Settings> settings;
        if (auto opened = hwio::Settings::openFile(root / "Monitor.ini"); opened) {
            settings.emplace(std::move(*opened));
        }
        // Plan 0042: a simulated PC/SC service with one reader and no tag (never this machine's
        // smart-card service and reader); tst_sticker.qml places STICKERs through testSupport.
        m_nfc = std::make_shared<hwio::hw::pcsc::FakePcscApi>();
        m_nfc->addReader(std::string(QmlTestSupport::nfcReader));
        // Ownership: held here; the application is only the QObject parent so that the QML
        // singleton factory finds it. Destroyed by the next createApp() or cleanupTestCase(), i.e.
        // before the application.
        m_app.emplace(
            hwio::gui::AppOptions{
                .settings = std::move(settings),
                .registry =
                    hwio::device::RegistryOptions{
                        .instanceRoot = root / "instances",
                        .lockDirectory = root / "locks",
                        .consoleDirectory = root / "console",
                        .usbScanner = std::make_shared<hwio::test::FakeUsbProbeScanner>()},
                .scanInterval = std::chrono::milliseconds(300),
                .registerExtensions =
                    [realConnectWizard, globalTestWizard](hwio::gui::AppViewModel& app) {
                        // M4 (plan/features/0007): the test wizard as "connect-device". It is
                        // registered first, so it keeps that id and plan 0009's Connect wizard is
                        // not added - except for tst_connect_wizard.qml (one process per test
                        // file), which tests the real one.
                        if (!realConnectWizard) {
                            hwio::gui::test::registerTestWizard(
                                app, QUrl::fromLocalFile(QStringLiteral(QUICK_TEST_SOURCE_DIR
                                                                        "/qml/TestEmbedded.qml")));
                        }
                        if (globalTestWizard) {
                            hwio::gui::test::registerGlobalTestWizard(app);
                        }
                        hwio::gui::registerBuiltInPages(app);
                        hwio::gui::test::registerTestPage(
                            app, QUrl::fromLocalFile(
                                     QStringLiteral(QUICK_TEST_SOURCE_DIR "/qml/TestPage.qml")));
                    },
                // Plan 0015 B3: the crash notice reads the marker here (testSupport.simulateCrash).
                .crashDirectory = root / "crashes",
                .nfcApiFactory =
                    [nfc = m_nfc]() -> hwio::Result<std::shared_ptr<hwio::hw::pcsc::IPcscApi>> {
                    return std::shared_ptr<hwio::hw::pcsc::IPcscApi>(nfc);
                },
                // Plan 0068 (D18): a temporary database with the fake keychain (reporting none).
                .stickerDatabase =
                    [directory = root / "stickers"] {
                        hwio::stickerdb::StickerDatabaseHost::Options options;
                        options.open = [directory] {
                            auto store = std::make_shared<hwio::stickerdb::FakeKeychainStore>();
                            store->setAvailable(false);
                            hwio::stickerdb::StickerDatabase::Options db;
                            db.directory = directory;
                            db.keychain =
                                std::make_unique<hwio::stickerdb::FakeKeychain>(std::move(store));
                            return hwio::stickerdb::StickerDatabase::open(std::move(db));
                        };
                        return options;
                    },
                // Plan 0078: J-Link Software found / not found
                // (testSupport.setJLinkSoftwarePresent).
                .jlinkSoftwarePresent = [present = m_jlinkSoftware] { return *present; },
                // Plan 0078 (D18): the auto-detect watcher never sees this machine: a fake
                // hot-plug monitor, and a `jlink-presence` check that finds nothing (a set but
                // missing library override, a USB scanner without devices).
                .jlinkDetection = {.monitor =
                                       []() -> std::unique_ptr<hwio::diag::IUsbHotplugMonitor> {
                                       return std::make_unique<hwio::test::FakeUsbHotplugMonitor>();
                                   },
                                   .environment =
                                       [root] {
                                           hwio::diag::EnvironmentContext context;
                                           context.jlink.environment =
                                               root / "no-jlink" / "libjlinkarm.so";
                                           context.instanceRoot = root / "instances";
                                           context.lockDirectory = root / "locks";
                                           context.usbScanner =
                                               std::make_shared<hwio::test::FakeUsbProbeScanner>();
                                           return context;
                                       }}},
            QCoreApplication::instance());
        m_languageManager.emplace(m_app->settingsStore());
        m_app->setLanguageManager(&*m_languageManager);
        // The tests start in English whatever the system language is.
        if (!m_languageManager->apply(QStringLiteral("en"))) {
            qFatal("tst_gui: English could not be selected");
        }
        // Plan 0045: the tests start in the default mode, chosen (no mode question);
        // tst_settings resets it for the dialog test.
        if (!m_app->settingsStore()->setValue(QStringLiteral("ui/mode"),
                                              QStringLiteral("advanced"))) {
            qFatal("tst_gui: ui/mode could not be set");
        }
        // Plan 0078: J-Link is on (asked); tst_setup_wizard resets it for the question.
        *m_jlinkSoftware = true;
        if (!m_app->settingsStore()->setValue(QStringLiteral("ui/useJLink"),
                                              QStringLiteral("on"))) {
            qFatal("tst_gui: ui/useJLink could not be set");
        }
        m_support.emplace(&*m_app, m_dir.path(), m_nfc, m_jlinkSoftware);
    }

    void destroyApp() {
        m_support.reset();
        m_languageManager.reset();
        m_app.reset();
        // Objects handed to deleteLater() while the application was destroyed (a shell query
        // ended by its closing session): no event loop runs after the last test file, so they are
        // deleted here (LeakSanitizer).
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void qmlEngineAvailable(QQmlEngine* engine) {
        destroyApp();
        createApp();
        // The test file has finished (TestCase calls Qt.quit()): stop the probe scanner and the
        // diagnostics worker before QtQuickTest destroys the view and its TestResult objects,
        // which their log messages read through the test message handler (TSan, review 0005
        // round 1; the diagnostics worker: a report collection that a test closed (cancelled)
        // still finished its running check, plan 0041's PC/SC check, after the file ended). The
        // application itself is destroyed with the next engine or in cleanupTestCase().
        if (m_app) {
            QObject::connect(engine, &QQmlEngine::quit, &*m_app, [this] {
                if (m_app) {
                    m_app->probeScanner().stop();
                    m_app->diagWorker().stop();
                }
            });
        }
        if (m_languageManager) {
            m_languageManager->setEngine(engine);
        }
        if (m_support) {
            engine->rootContext()->setContextProperty(QStringLiteral("testSupport"), &*m_support);
        }
    }

    void cleanupTestCase() { destroyApp(); }

private:
    QTemporaryDir m_dir;
    std::optional<hwio::firmware::test::HttpFixture> m_lteFirmware; // plan 0021
    std::optional<hwio::gui::AppViewModel> m_app;
    std::optional<hwio::gui::LanguageManager> m_languageManager;
    std::optional<QmlTestSupport> m_support;
    std::shared_ptr<hwio::hw::pcsc::FakePcscApi> m_nfc; // plan 0042
    // Plan 0078: J-Link Software found by the quick lookup (QmlTestSupport changes it).
    std::shared_ptr<bool> m_jlinkSoftware = std::make_shared<bool>(true);
};

QUICK_TEST_MAIN_WITH_SETUP(tst_gui, Setup)

#include "tst_gui.moc"

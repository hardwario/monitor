// Plan 0068 phase D (D1, D2, D3): the global page "Saved STICKERs" (SavedStickersViewModel) and
// Settings → STICKER (StickerDatabaseService) against a temporary database with the fake keychain
// (D18): add (write-only keys, a saved key replaced only after a question), rename, tags, search,
// sort, delete, the change log, import review with the key choice, export with / without keys,
// the D12 line, the change-log retention setting. Security (plan 0068 "Tests and verification"):
// no key bytes - hex or base64 - in any model role, Q_PROPERTY of the new view models and the
// service, export without keys, or log line.

#include "gui_test_support.h"
#include "hwio/core/result.h"
#include "hwio/crypto/secret_key.h"
#include "hwio/sticker/config_schema.h"
#include "hwio/sticker/key_provider.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/stickerdb/types.h"
#include "pages/builtin_pages.h"
#include "viewmodels/app_view_model.h"
#include "viewmodels/sticker/saved_stickers_view_model.h"
#include "viewmodels/sticker_database_service.h"

#include <QAbstractItemModel>
#include <QByteArray>
#include <QFile>
#include <QIODevice>
#include <QMetaObject>
#include <QMetaProperty>
#include <QModelIndex>
#include <QObject>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtContainerFwd>
#include <QtCore/qnamespace.h>
#include <QtLogging>

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace {

using hwio::gui::AppViewModel;
using hwio::gui::SavedStickerListModel;
using hwio::gui::SavedStickersViewModel;
using hwio::gui::StickerDatabaseService;
using hwio::gui::test::waitFor;

constexpr std::uint32_t frontDoor = 2162190413;
constexpr std::uint32_t backDoor = 2162190414;
// Keys of the tests (never a real STICKER's).
const QString frontKey = QStringLiteral("00112233445566778899aabbccddeeff");
const QString frontKey2 = QStringLiteral("f0e1d2c3b4a5968778695a4b3c2d1e0f");
const QString vendorKey = QStringLiteral("0123456789abcdef0123456789abcdef");
const QString backKey = QStringLiteral("a1a2a3a4a5a6a7a8a9aaabacadaeafb0");

// Every spelling of a key that must never appear: hex (both cases) and base64.
QStringList forbiddenSpellings(const QStringList& keys) {
    QStringList out;
    for (const QString& key : keys) {
        out << key << key.toUpper();
        const QByteArray bytes = QByteArray::fromHex(key.toLatin1());
        out << QString::fromLatin1(bytes.toBase64())
            << QString::fromLatin1(
                   bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    }
    return out;
}

// The log lines written while a test runs (the message handler is a plain function).
struct LogCapture {
    std::mutex mutex;
    QStringList lines;   // guarded by mutex; bounded by the test's few lines
    bool active = false; // guarded by mutex
    QtMessageHandler previous = nullptr;
};

LogCapture& logCapture() {
    static LogCapture capture;
    return capture;
}

void captureLog(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    LogCapture& capture = logCapture();
    {
        const std::scoped_lock lock(capture.mutex);
        if (capture.active) {
            capture.lines.append(message);
        }
    }
    if (capture.previous != nullptr) {
        capture.previous(type, context, message);
    }
}

// Every readable property value of `object` as text (QVariantList / QVariantMap included).
QString propertiesText(const QObject& object) {
    QString text;
    const QMetaObject* meta = object.metaObject();
    for (int i = 0; i < meta->propertyCount(); ++i) {
        const QMetaProperty property = meta->property(i);
        const QVariant value = property.read(&object);
        text += QString::fromLatin1(property.name()) + QStringLiteral("=") + value.toString() +
                QStringLiteral(";");
        if (value.canConvert<QVariantList>()) {
            for (const QVariant& item : value.toList()) {
                text += item.toString();
                for (const QVariant& field : item.toMap()) {
                    text += field.toString();
                }
            }
        }
        if (value.canConvert<QStringList>()) {
            text += value.toStringList().join(QLatin1Char('|'));
        }
    }
    return text;
}

// Every role of every row of `model` as text.
QString modelText(const QAbstractItemModel& model) {
    QString text;
    const auto roles = model.roleNames();
    for (int row = 0; row < model.rowCount(); ++row) {
        for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
            text += model.data(model.index(row, 0), it.key()).toString() + QStringLiteral(";");
        }
    }
    return text;
}

class SavedStickersTest : public hwio::gui::test::GuiTest {
protected:
    void SetUp() override {
        GuiTest::SetUp();
        {
            const std::scoped_lock lock(logCapture().mutex);
            logCapture().lines.clear();
            logCapture().active = true;
        }
        logCapture().previous = qInstallMessageHandler(captureLog);
    }
    void TearDown() override {
        m_app.reset();
        qInstallMessageHandler(logCapture().previous);
        {
            const std::scoped_lock lock(logCapture().mutex);
            logCapture().active = false;
            logCapture().lines.clear();
        }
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
                .nfc = false,
                .nfcApiFactory = {},
                .stickerDatabase = stickerDatabase(),
                .jlinkSoftwarePresent = {},
                .jlinkDetection = {}});
        }
        return *m_app;
    }

    SavedStickersViewModel& vm() {
        auto* saved = qobject_cast<SavedStickersViewModel*>(
            app().globalPageViewModel(QString::fromLatin1(SavedStickersViewModel::pageId)));
        EXPECT_NE(saved, nullptr);
        return *saved;
    }

    StickerDatabaseService& db() { return *app().stickers(); }

    // Refreshes and waits until the list answered.
    bool reload() {
        vm().refresh();
        return waitFor([this] { return !vm().loading(); });
    }

    // Add… and wait for the save.
    bool addSticker(std::uint32_t serial, const QString& name, const QString& key,
                    const QString& vendor = {}, bool replace = false) {
        QSignalSpy added(&vm(), &SavedStickersViewModel::added);
        if (!vm().add(QString::number(serial), name, QStringLiteral("office"), key, vendor,
                      replace)) {
            return false;
        }
        return waitFor([&] { return added.count() == 1; }) &&
               waitFor([this] { return !vm().loading() && !vm().busy(); });
    }

    // The row of `serial` (-1 = not shown).
    int rowOf(std::uint32_t serial) {
        const auto& rows = vm().rows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            if (rows[i].serial == serial) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    QVariant role(std::uint32_t serial, int role) {
        const int row = rowOf(serial);
        return row < 0 ? QVariant() : vm().stickers()->data(vm().stickers()->index(row), role);
    }

    // The saved secret key of `serial` as hex ("" = none), through the service (C++ only).
    std::string savedKeyHex(std::uint32_t serial) {
        std::optional<std::string> hex;
        db().findKeys(serial, &vm(), [&](hwio::Result<std::optional<hwio::sticker::DeviceKeys>> r) {
            hex = (r && *r && (*r)->secretKey) ? (*r)->secretKey->toHexForStorage() : "";
        });
        EXPECT_TRUE(waitFor([&] { return hex.has_value(); }));
        return hex.value_or("");
    }

    std::filesystem::path writeFile(const char* name, const QByteArray& content) {
        const std::filesystem::path path = root() / name;
        QFile file(QString::fromStdU16String(path.u16string()));
        EXPECT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(content);
        return path;
    }

    static QUrl urlOf(const std::filesystem::path& path) {
        return QUrl::fromLocalFile(QString::fromStdU16String(path.u16string()));
    }

    static void expectNoKeys(const QString& where, const QString& text, const QStringList& keys) {
        for (const QString& spelling : forbiddenSpellings(keys)) {
            EXPECT_FALSE(text.contains(spelling, Qt::CaseSensitive))
                << where.toStdString() << " contains a key";
        }
    }

    // The log lines written so far in this test.
    static QString logText() {
        const std::scoped_lock lock(logCapture().mutex);
        return logCapture().lines.join(QLatin1Char('\n'));
    }

private:
    std::unique_ptr<AppViewModel> m_app;
};

TEST_F(SavedStickersTest, TheRowsHaveNoDatabaseUntilThePageAsks) {
    // The page view model exists from the start, but the database is not opened for it.
    (void)vm();
    EXPECT_EQ(db().pendingCount(), 0U);
    EXPECT_EQ(vm().countText(), QString());
    ASSERT_TRUE(reload());
    EXPECT_EQ(vm().stickers()->count(), 0);
    EXPECT_EQ(vm().countText(), QStringLiteral("Shown: 0"));
}

TEST_F(SavedStickersTest, AddRenameTagsSearchSortAndDelete) {
    ASSERT_TRUE(reload());
    // Validation as typed; the key is never quoted.
    EXPECT_FALSE(vm().serialError(QStringLiteral("abc")).isEmpty());
    EXPECT_FALSE(vm().serialError(QStringLiteral("0")).isEmpty());
    EXPECT_FALSE(vm().serialError(QStringLiteral("4294967296")).isEmpty());
    EXPECT_TRUE(vm().serialError(QStringLiteral("4294967295")).isEmpty());
    const QString badKey = QStringLiteral("00112233xyz");
    EXPECT_FALSE(vm().keyError(badKey, true).contains(badKey));
    EXPECT_FALSE(vm().keyError(QString(), true).isEmpty());
    EXPECT_TRUE(vm().keyError(QString(), false).isEmpty());
    EXPECT_FALSE(vm().keyError(QStringLiteral("00000000000000000000000000000000"), true).isEmpty());
    EXPECT_FALSE(vm().add(QStringLiteral("12"), {}, {}, badKey, {}));

    ASSERT_TRUE(addSticker(frontDoor, QStringLiteral("Front door"), frontKey, vendorKey));
    ASSERT_TRUE(addSticker(backDoor, QStringLiteral("Back door"), backKey));
    EXPECT_EQ(vm().view(), QStringLiteral("list"));
    EXPECT_EQ(vm().statusText(), QStringLiteral("Saved: STICKER 2162190414."));
    ASSERT_EQ(vm().stickers()->count(), 2);
    EXPECT_EQ(role(frontDoor, SavedStickerListModel::NameRole).toString(),
              QStringLiteral("Front door"));
    EXPECT_EQ(role(frontDoor, SavedStickerListModel::KeyStateRole).toString(),
              QStringLiteral("Key saved"));
    EXPECT_EQ(role(frontDoor, SavedStickerListModel::KeyStateIdRole).toString(),
              QStringLiteral("saved"));
    EXPECT_EQ(role(frontDoor, SavedStickerListModel::TagsRole).toString(),
              QStringLiteral("office"));
    EXPECT_EQ(role(frontDoor, SavedStickerListModel::LastSeenRole).toString(),
              QStringLiteral("Never"));
    EXPECT_EQ(savedKeyHex(frontDoor), frontKey.toStdString());

    // A saved key is replaced only after the question.
    QSignalSpy replace(&vm(), &SavedStickersViewModel::replaceKeyConfirmationNeeded);
    ASSERT_TRUE(vm().add(QString::number(frontDoor), {}, {}, frontKey2, {}));
    ASSERT_TRUE(waitFor([&] { return replace.count() == 1; }));
    EXPECT_EQ(replace.at(0).at(0).toString(),
              QStringLiteral("Replace the saved key of STICKER 2162190413?"));
    EXPECT_EQ(savedKeyHex(frontDoor), frontKey.toStdString());
    ASSERT_TRUE(addSticker(frontDoor, {}, frontKey2, {}, true));
    EXPECT_EQ(savedKeyHex(frontDoor), frontKey2.toStdString());
    EXPECT_EQ(role(frontDoor, SavedStickerListModel::NameRole).toString(),
              QStringLiteral("Front door")); // an empty name keeps the saved one

    // Rename and tags of the current row.
    vm().setCurrent(QString::number(backDoor));
    EXPECT_EQ(vm().current(), QStringLiteral("2162190414"));
    EXPECT_TRUE(role(backDoor, SavedStickerListModel::CurrentRole).toBool());
    ASSERT_TRUE(vm().rename(QString::number(backDoor), QStringLiteral("Garage")));
    ASSERT_TRUE(waitFor(
        [&] { return role(backDoor, SavedStickerListModel::NameRole).toString() == "Garage"; }));
    EXPECT_EQ(vm().currentName(), QStringLiteral("Garage"));
    ASSERT_TRUE(vm().setTags(QString::number(backDoor), QStringLiteral("north; floor 2, north")));
    ASSERT_TRUE(waitFor([&] { return vm().currentTags() == QStringLiteral("floor 2, north"); }));

    // Search (name, serial, tag) and sort.
    vm().setSearch(QStringLiteral("garage"));
    ASSERT_TRUE(waitFor([&] { return vm().stickers()->count() == 1 && !vm().loading(); }));
    vm().setSearch(QStringLiteral("2162190413"));
    ASSERT_TRUE(waitFor([&] { return rowOf(frontDoor) == 0 && vm().stickers()->count() == 1; }));
    vm().setSearch(QStringLiteral("NORTH"));
    ASSERT_TRUE(waitFor([&] { return rowOf(backDoor) == 0 && vm().stickers()->count() == 1; }));
    vm().setSearch(QString());
    ASSERT_TRUE(waitFor([&] { return vm().stickers()->count() == 2 && !vm().loading(); }));
    EXPECT_EQ(vm().sortColumn(), SavedStickersViewModel::SerialColumn);
    EXPECT_EQ(rowOf(frontDoor), 0);
    vm().sortBy(SavedStickersViewModel::NameColumn); // Front door < Garage
    EXPECT_EQ(rowOf(frontDoor), 0);
    vm().sortBy(SavedStickersViewModel::NameColumn); // descending
    EXPECT_FALSE(vm().sortAscending());
    EXPECT_EQ(rowOf(backDoor), 0);

    // Delete… (D16) asks with the count and the loss.
    vm().toggleSelected(QString::number(frontDoor));
    EXPECT_EQ(vm().selectedCount(), 1);
    EXPECT_TRUE(role(frontDoor, SavedStickerListModel::SelectedRole).toBool());
    EXPECT_EQ(vm().countText(), QStringLiteral("Shown: 2 · selected: 1"));
    EXPECT_TRUE(vm().deleteTitle().startsWith(QStringLiteral("Delete 1 saved STICKER")));
    EXPECT_EQ(vm().deleteText(),
              QStringLiteral("Their keys are deleted too; without a key a STICKER cannot be "
                             "configured over NFC. Export them first if you may need them."));
    vm().removeSelected();
    ASSERT_TRUE(waitFor([&] { return vm().stickers()->count() == 1 && !vm().busy(); }));
    EXPECT_EQ(rowOf(frontDoor), -1);
    EXPECT_EQ(vm().selectedCount(), 0);
    EXPECT_EQ(savedKeyHex(frontDoor), std::string());
}

TEST_F(SavedStickersTest, AddItsKeyKeepsTheRowAReadRecorded) {
    // D23: a STICKER read without a key is saved without one; "Add its key…" fills it in.
    db().recordRead(backDoor,
                    hwio::sticker::proto::BasicInfo{.serialNumber = backDoor,
                                                    .nonceCounter = 0,
                                                    .configVersion = 3,
                                                    .fwMajor = 2,
                                                    .fwMinor = 0,
                                                    .fwPatch = 1},
                    std::nullopt);
    ASSERT_TRUE(waitFor([&] { return db().pendingCount() == 0; }));
    ASSERT_TRUE(reload());
    EXPECT_EQ(role(backDoor, SavedStickerListModel::KeyStateRole).toString(),
              QStringLiteral("No key"));
    EXPECT_EQ(role(backDoor, SavedStickerListModel::FirmwareRole).toString(),
              QStringLiteral("2.0.1"));
    EXPECT_NE(role(backDoor, SavedStickerListModel::LastSeenRole).toString(),
              QStringLiteral("Never"));
    QSignalSpy opened(&vm(), &SavedStickersViewModel::addFormOpened);
    vm().showAdd(QString::number(backDoor));
    EXPECT_EQ(vm().view(), QStringLiteral("add"));
    ASSERT_EQ(opened.count(), 1);
    EXPECT_EQ(opened.at(0).at(0).toString(), QStringLiteral("2162190414"));
    ASSERT_TRUE(addSticker(backDoor, {}, backKey));
    EXPECT_EQ(role(backDoor, SavedStickerListModel::KeyStateRole).toString(),
              QStringLiteral("Key saved"));
    EXPECT_EQ(role(backDoor, SavedStickerListModel::FirmwareRole).toString(),
              QStringLiteral("2.0.1")); // the row was kept
}

TEST_F(SavedStickersTest, TheChangeLogOfTheCurrentRow) {
    hwio::sticker::proto::ConfigValues config;
    const hwio::sticker::Setting* report =
        hwio::sticker::findSetting("application.interval_report");
    ASSERT_NE(report, nullptr);
    config.set(report->group.value_or(hwio::sticker::proto::ConfigGroup{}), report->field,
               std::uint32_t{900});
    db().recordRead(frontDoor,
                    hwio::sticker::proto::BasicInfo{.serialNumber = frontDoor,
                                                    .nonceCounter = 0,
                                                    .configVersion = 3,
                                                    .fwMajor = 2,
                                                    .fwMinor = 0,
                                                    .fwPatch = 1},
                    config);
    ASSERT_TRUE(waitFor([&] { return db().pendingCount() == 0; }));
    ASSERT_TRUE(reload());
    vm().showSerial(QString::number(frontDoor));
    EXPECT_EQ(vm().search(), QStringLiteral("2162190413"));
    ASSERT_TRUE(waitFor([&] { return !vm().loading() && !vm().changeLogLoading(); }));
    EXPECT_EQ(vm().current(), QStringLiteral("2162190413"));
    ASSERT_EQ(vm().changeLog().size(), 1);
    const QVariantMap entry = vm().changeLog().front().toMap();
    EXPECT_EQ(entry.value(QStringLiteral("kind")).toString(), QStringLiteral("Read"));
    EXPECT_TRUE(entry.value(QStringLiteral("text")).toString().contains(QStringLiteral("900")))
        << entry.value(QStringLiteral("text")).toString().toStdString();
    EXPECT_TRUE(entry.value(QStringLiteral("text")).toString().contains(QStringLiteral("2.0.1")));
    vm().setCurrent(QString());
    EXPECT_TRUE(vm().changeLog().isEmpty());
}

TEST_F(SavedStickersTest, ImportReviewWithTheKeyChoiceForTheWholeImport) {
    ASSERT_TRUE(reload());
    ASSERT_TRUE(addSticker(frontDoor, QStringLiteral("Front door"), frontKey));
    const std::filesystem::path file =
        writeFile("import.csv", QByteArray("serial,name,secret_key,vendor_key,tags\n"
                                           "2162190413,Front door,") +
                                    frontKey2.toLatin1() +
                                    ",,office\n"
                                    "2162190414,Back door," +
                                    backKey.toLatin1() +
                                    ",,\n"
                                    "abc,Broken,,,\n");
    vm().importFile(urlOf(file));
    EXPECT_EQ(vm().view(), QStringLiteral("import"));
    ASSERT_TRUE(waitFor([&] { return vm().importReady(); }));
    EXPECT_EQ(vm().importSummary(),
              QStringLiteral("New: 1 · Updated: 1 · Unchanged: 0 · Skipped: 1"));
    ASSERT_EQ(vm().importIssues().size(), 1);
    EXPECT_TRUE(vm().importIssues().front().startsWith(QStringLiteral("Line 4: ")))
        << vm().importIssues().front().toStdString();
    ASSERT_EQ(vm().importConflicts().size(), 1);
    EXPECT_EQ(vm().importConflicts().front(),
              QStringLiteral("STICKER 2162190413 (Front door), line 2"));
    EXPECT_TRUE(vm().importCanApply());
    expectNoKeys(QStringLiteral("import review"), propertiesText(vm()), {frontKey2, backKey});

    // "Keep the saved keys": the conflicting key stays, the new STICKER gets its key.
    QSignalSpy keysChanged(&db(), &StickerDatabaseService::keysChanged);
    vm().applyImport(false);
    ASSERT_TRUE(waitFor([&] { return vm().view() == QStringLiteral("list") && !vm().busy(); }));
    EXPECT_EQ(vm().statusText(),
              QStringLiteral("Imported. New: 1 · updated: 0 · keys added or changed: 1"));
    EXPECT_GE(keysChanged.count(), 1);
    EXPECT_EQ(savedKeyHex(frontDoor), frontKey.toStdString());
    EXPECT_EQ(savedKeyHex(backDoor), backKey.toStdString());
    ASSERT_TRUE(waitFor([&] { return vm().stickers()->count() == 2 && !vm().loading(); }));

    // "Use the file's keys": the file's key; the replaced one is kept as the previous key.
    vm().importFile(urlOf(file));
    ASSERT_TRUE(waitFor([&] { return vm().importReady(); }));
    vm().applyImport(true);
    ASSERT_TRUE(waitFor([&] { return vm().view() == QStringLiteral("list") && !vm().busy(); }));
    EXPECT_EQ(savedKeyHex(frontDoor), frontKey2.toStdString());

    // A file that is no key CSV is an error of the review, nothing imported.
    vm().importFile(urlOf(writeFile("bad.csv", "hello\n")));
    ASSERT_TRUE(waitFor([&] { return !vm().busy(); }));
    EXPECT_FALSE(vm().importReady());
    EXPECT_TRUE(vm().error().valid());
    vm().dismissError();
    vm().showList();
}

TEST_F(SavedStickersTest, ExportWithAndWithoutKeysAndTheReminder) {
    ASSERT_TRUE(reload());
    ASSERT_TRUE(addSticker(frontDoor, QStringLiteral("Front door"), frontKey, vendorKey));
    ASSERT_TRUE(addSticker(backDoor, QStringLiteral("Back door"), backKey));
    db().refresh();
    ASSERT_TRUE(waitFor([&] { return db().info().has_value() && db().pendingCount() == 0; }));
    EXPECT_TRUE(db().exportReminder());
    EXPECT_TRUE(db().lastExportText().startsWith(QStringLiteral("No export with keys yet.")));
    EXPECT_TRUE(db().canProtectWithKeychain()); // the fake keychain reports none: the key file

    // Without keys (the default): Manager header, no key.
    vm().showExport();
    EXPECT_EQ(vm().view(), QStringLiteral("export"));
    EXPECT_FALSE(vm().exportWithKeys());
    EXPECT_FALSE(vm().exportVendorKeys());
    EXPECT_TRUE(vm().exportTags());
    EXPECT_FALSE(vm().exportSelection());
    vm().setExportVendorKeys(true); // only with keys
    EXPECT_FALSE(vm().exportVendorKeys());
    EXPECT_TRUE(vm().exportFileName().startsWith(QStringLiteral("saved-stickers-")));
    EXPECT_TRUE(vm().exportFileName().endsWith(QStringLiteral(".csv")));
    const std::filesystem::path without = root() / "without.csv";
    vm().exportTo(urlOf(without));
    ASSERT_TRUE(waitFor([&] { return vm().view() == QStringLiteral("list") && !vm().busy(); }));
    QFile plain(QString::fromStdU16String(without.u16string()));
    ASSERT_TRUE(plain.open(QIODevice::ReadOnly));
    const QString plainText = QString::fromUtf8(plain.readAll());
    EXPECT_TRUE(plainText.contains(QStringLiteral("2162190413")));
    expectNoKeys(QStringLiteral("export without keys"), plainText, {frontKey, vendorKey, backKey});
    EXPECT_TRUE(
        vm().statusText().startsWith(QStringLiteral("Exported STICKERs: 2 (with a secret key: 0)")))
        << vm().statusText().toStdString();

    // With keys, the selection only: the secret key, no vendor key; not a complete backup.
    vm().toggleSelected(QString::number(frontDoor));
    vm().showExport();
    EXPECT_TRUE(vm().exportSelection());
    vm().setExportWithKeys(true);
    const std::filesystem::path selected = root() / "selected.csv";
    vm().exportTo(urlOf(selected));
    ASSERT_TRUE(waitFor([&] { return vm().view() == QStringLiteral("list") && !vm().busy(); }));
    QFile some(QString::fromStdU16String(selected.u16string()));
    ASSERT_TRUE(some.open(QIODevice::ReadOnly));
    const QString someText = QString::fromUtf8(some.readAll());
    EXPECT_TRUE(someText.contains(frontKey));
    EXPECT_FALSE(someText.contains(vendorKey));
    EXPECT_FALSE(someText.contains(QStringLiteral("2162190414")));
    ASSERT_TRUE(waitFor([&] { return db().pendingCount() == 0; }));
    EXPECT_TRUE(db().exportReminder());

    // With keys, all (Settings → STICKER "Export…"): the reminder is cleared.
    vm().showExportWithKeys();
    EXPECT_EQ(vm().selectedCount(), 0);
    EXPECT_TRUE(vm().exportWithKeys());
    EXPECT_TRUE(vm().exportVendorKeys());
    vm().exportTo(urlOf(root() / "all.csv"));
    ASSERT_TRUE(waitFor([&] { return vm().view() == QStringLiteral("list") && !vm().busy(); }));
    ASSERT_TRUE(waitFor([&] { return db().pendingCount() == 0; }));
    EXPECT_FALSE(db().exportReminder());
    EXPECT_TRUE(db().lastExportText().startsWith(QStringLiteral("Last export with keys: ")))
        << db().lastExportText().toStdString();
}

TEST_F(SavedStickersTest, NoKeyInAnyRolePropertyOrLogLine) {
    ASSERT_TRUE(reload());
    ASSERT_TRUE(addSticker(frontDoor, QStringLiteral("Front door"), frontKey, vendorKey));
    ASSERT_TRUE(addSticker(frontDoor, {}, frontKey2, {}, true));
    const std::filesystem::path file =
        writeFile("keys.csv", QByteArray("serial,name,secret_key\n2162190414,Back door,") +
                                  backKey.toLatin1() + "\n");
    vm().importFile(urlOf(file));
    ASSERT_TRUE(waitFor([&] { return vm().importReady(); }));
    const QString review = propertiesText(vm());
    vm().applyImport(true);
    ASSERT_TRUE(waitFor([&] { return vm().view() == QStringLiteral("list") && !vm().busy(); }));
    vm().setCurrent(QString::number(frontDoor));
    vm().toggleSelected(QString::number(backDoor));
    ASSERT_TRUE(waitFor([&] { return !vm().loading() && !vm().changeLogLoading(); }));
    db().refresh();
    ASSERT_TRUE(waitFor([&] { return db().pendingCount() == 0; }));
    const QStringList keys{frontKey, frontKey2, vendorKey, backKey};
    expectNoKeys(QStringLiteral("import review properties"), review, keys);
    expectNoKeys(QStringLiteral("list model"), modelText(*vm().stickers()), keys);
    expectNoKeys(QStringLiteral("view model properties"), propertiesText(vm()), keys);
    expectNoKeys(QStringLiteral("service properties"), propertiesText(db()), keys);
    expectNoKeys(QStringLiteral("log"), logText(), keys);
}

TEST_F(SavedStickersTest, SettingsRetentionAndBatchSound) {
    EXPECT_EQ(db().retentionDays(), 90);
    EXPECT_FALSE(db().batchSound());
    db().setRetentionDays(30);
    EXPECT_EQ(db().retentionDays(), 30);
    EXPECT_EQ(app().settingsStore()->value(QStringLiteral("sticker/logRetentionDays")).toInt(), 30);
    db().setRetentionDays(45); // not offered: ignored
    EXPECT_EQ(db().retentionDays(), 30);
    db().setRetentionDays(0);
    EXPECT_EQ(db().retentionDays(), 0);
    ASSERT_TRUE(waitFor([&] { return db().pendingCount() == 0; }));
    EXPECT_EQ(StickerDatabaseService::retentionOf(0), hwio::stickerdb::Retention::Off);
    EXPECT_EQ(StickerDatabaseService::retentionOf(60), hwio::stickerdb::Retention::Days60);
    EXPECT_EQ(StickerDatabaseService::retentionOf(90), hwio::stickerdb::Retention::Days90);
    db().setBatchSound(true);
    EXPECT_TRUE(db().batchSound());
    EXPECT_TRUE(app().settingsStore()->value(QStringLiteral("sticker/batchSound")).toBool());
}

} // namespace

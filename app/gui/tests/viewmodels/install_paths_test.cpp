// shellQuote of the suggested CLI commands (plan/features/0025, review L-18); the paths of the
// portable zip (plan/features/0065, ADR-0446).

#include "install_paths.h"

#include <QDir>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QStringLiteral>
#include <QtSystemDetection>

#include <gtest/gtest.h>

#include <array>

namespace {

using hwio::gui::shellQuote;
namespace detail = hwio::gui::detail;

TEST(ShellQuote, WrapsInSingleQuotesAndEscapesSingleQuotes) {
    EXPECT_EQ(shellQuote(QStringLiteral("/Applications/HW.app")),
              QStringLiteral("'/Applications/HW.app'"));
    EXPECT_EQ(shellQuote(QStringLiteral("it's")), QStringLiteral("'it'\\''s'"));
    EXPECT_EQ(shellQuote(QStringLiteral("a \"b\" $HOME `id` c")),
              QStringLiteral("'a \"b\" $HOME `id` c'"));
    EXPECT_EQ(shellQuote(QString()), QStringLiteral("''"));
}

#ifndef Q_OS_WIN
// The quoted word reaches a POSIX shell as exactly the original text (nothing is expanded).
TEST(ShellQuote, PosixShellSeesTheOriginalText) {
    const std::array<QString, 5> samples{
        QStringLiteral("/Volumes/My Disk/it's here/HW.app/Contents/MacOS/hwio"),
        QStringLiteral("a\"b\"c"), QStringLiteral("$(touch /tmp/x) ${HOME} $HOME"),
        QStringLiteral("`id`; rm -rf x && echo y | cat"), QStringLiteral("'''")};
    for (const QString& sample : samples) {
        QProcess shell;
        shell.start(
            QStringLiteral("/bin/sh"),
            QStringList{QStringLiteral("-c"), QStringLiteral("printf %s ") + shellQuote(sample)});
        ASSERT_TRUE(shell.waitForFinished(10000)) << sample.toStdString();
        EXPECT_EQ(QString::fromUtf8(shell.readAllStandardOutput()), sample) << sample.toStdString();
    }
}
#endif

#ifdef Q_OS_WIN
const QString portableBin = QStringLiteral("C:/Users/Test User/Monitor p\u0159enosn\u00fd");
const QString exeSuffix = QStringLiteral(".exe");
#else
const QString portableBin = QStringLiteral("/home/test user/Monitor p\u0159enosn\u00fd");
const QString exeSuffix;
#endif

// zip: licences in licenses/ next to the executables, as msi (not the fallback ../licenses).
TEST(InstallPathsZip, LicencesNextToTheExecutables) {
    const QString expected = QDir(portableBin).absoluteFilePath(QStringLiteral("licenses"));
    EXPECT_EQ(detail::licencesDir(QStringLiteral("zip"), portableBin), expected);
    EXPECT_EQ(detail::licencesDir(QStringLiteral("msi"), portableBin), expected);
    EXPECT_EQ(detail::licencesDir(QStringLiteral("dev"), portableBin),
              QDir(portableBin).absoluteFilePath(QStringLiteral("../licenses")));
}

// zip: the full path of hwio(.exe) in the folder, as msi.
TEST(InstallPathsZip, CliCommandIsTheFullPath) {
    const QString expected = QDir::toNativeSeparators(
        QDir(portableBin).absoluteFilePath(QStringLiteral("hwio") + exeSuffix));
    EXPECT_EQ(detail::cliCommand(QStringLiteral("zip"), portableBin), expected);
    EXPECT_EQ(detail::cliCommand(QStringLiteral("msi"), portableBin), expected);
}

// zip: hwio is not on the PATH (About shows no PATH sentence); msi and deb are.
TEST(InstallPathsZip, CliIsNotOnPath) {
    EXPECT_FALSE(detail::cliOnPath(QStringLiteral("zip")));
    EXPECT_TRUE(detail::cliOnPath(QStringLiteral("msi")));
    EXPECT_TRUE(detail::cliOnPath(QStringLiteral("deb")));
    EXPECT_FALSE(detail::cliOnPath(QStringLiteral("appimage")));
    EXPECT_FALSE(detail::cliOnPath(QStringLiteral("macos-bundle")));
    EXPECT_FALSE(detail::cliOnPath(QStringLiteral("dev")));
}

} // namespace

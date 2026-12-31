// Plan 0083 (ADR-0533): `hwio-monitor 2>&1 | head` - the reader of the error output is gone. The
// real GUI program runs its --self-test (loads the main window with default settings and exits)
// with a pipe as stderr whose read end is already closed, so its first line there meets the closed
// pipe: no timing involved. POSIX only (Windows has no SIGPIPE).

#include "gui_test_support.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QIODevice>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QStringLiteral>

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <csignal>
#include <unistd.h>

namespace {

class ClosedStderrTest : public hwio::gui::test::GuiTest {
protected:
    // The test's environment (GuiTest: the fake J-Link library) with a private home: the program
    // never sees the user's settings, logs or crash files.
    [[nodiscard]] QProcessEnvironment environment() const {
        const QString home = QString::fromStdU16String((root() / "home").u16string());
        const QString runtime = home + QStringLiteral("/runtime");
        EXPECT_TRUE(QDir().mkpath(runtime));
        EXPECT_TRUE(QFile::setPermissions(
            runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("HOME"), home);
        env.insert(QStringLiteral("CFFIXED_USER_HOME"), home); // macOS: NSHomeDirectory()
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), home + QStringLiteral("/config"));
        env.insert(QStringLiteral("XDG_DATA_HOME"), home + QStringLiteral("/data"));
        env.insert(QStringLiteral("XDG_CACHE_HOME"), home + QStringLiteral("/cache"));
        env.insert(QStringLiteral("XDG_STATE_HOME"), home + QStringLiteral("/state"));
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        env.insert(QStringLiteral("HWIO_NO_CRASH_HANDLER"), QStringLiteral("1"));
        env.insert(QStringLiteral("HWIO_FAKE_BLE_SCENARIO"),
                   QStringLiteral(HWIO_BLE_SCENARIOS_DIR "/chester.json"));
        // The Qt Quick suppressions of tst_gui (tsan.supp of this test program has no QML).
        env.insert(QStringLiteral("TSAN_OPTIONS"), QStringLiteral(HWIO_QML_TSAN_OPTIONS));
        // Qt lists the plugins it tries on stderr before the application's own logging starts
        // (which writes only fatal messages there).
        env.insert(QStringLiteral("QT_DEBUG_PLUGINS"), QStringLiteral("1"));
        env.insert(QStringLiteral("QT_FORCE_STDERR_LOGGING"), QStringLiteral("1"));
        return env;
    }

    static void runSelfTest(QProcess& process) {
        // Guards against a hang only.
        constexpr std::chrono::milliseconds hangGuard = std::chrono::minutes(2);
        process.start(QStringLiteral(HWIO_GUI_PROGRAM), {QStringLiteral("--self-test")});
        const bool finished = process.waitForFinished(static_cast<int>(hangGuard.count()));
        if (!finished) {
            process.kill();
            process.waitForFinished();
        }
        ASSERT_TRUE(finished) << process.errorString().toStdString();
    }
};

TEST_F(ClosedStderrTest, DoesNotEndTheApplication) {
    // The program does write to stderr (otherwise the run below would prove nothing).
    QProcess open;
    open.setProcessEnvironment(environment());
    ASSERT_NO_FATAL_FAILURE(runSelfTest(open));
    const QByteArray errorOutput = open.readAllStandardError();
    ASSERT_EQ(open.exitStatus(), QProcess::NormalExit) << errorOutput.toStdString();
    ASSERT_EQ(open.exitCode(), 0) << errorOutput.toStdString();
    ASSERT_FALSE(errorOutput.isEmpty());

    std::array<int, 2> ends{};
    ASSERT_EQ(::pipe(ends.data()), 0);
    ASSERT_EQ(::close(ends[0]), 0); // the reader is gone before the program starts
    QFile writeEnd;
    ASSERT_TRUE(writeEnd.open(ends[1], QIODevice::WriteOnly, QFileDevice::AutoCloseHandle));
    QProcess closed;
    closed.setProcessEnvironment(environment());
    closed.setChildProcessModifier([descriptor = ends[1]] {
        (void)::dup2(descriptor, STDERR_FILENO);
        (void)std::signal(SIGPIPE, SIG_DFL); // as started from a shell, whatever this process does
    });
    ASSERT_NO_FATAL_FAILURE(runSelfTest(closed));
    EXPECT_EQ(closed.exitStatus(), QProcess::NormalExit) << "ended by signal " << closed.exitCode();
    EXPECT_EQ(closed.exitCode(), 0);
    EXPECT_TRUE(closed.readAllStandardOutput().contains("the main window was created"));
}

} // namespace

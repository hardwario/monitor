#pragma once

// Runs the real `hwio` executable (HWIO_CLI_EXECUTABLE) with QProcess in private config/data
// directories (shared by the end-to-end tests).

#include <QByteArray>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QUuid>

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace hwio::cli::test {

struct RunResult {
    int exitCode = -1;
    bool normalExit = false;
    std::string out;
    std::string err;
};

class CliProcess : public ::testing::Test {
protected:
    // Different in every run: for the ID or the content of a firmware that must not be in the cache
    // yet. On macOS and Windows the child's cache is the user's (QStandardPaths ignores
    // environment()), so it still has what an earlier run downloaded (plan 0082: repeated tests).
    [[nodiscard]] static QString uniqueId() {
        return QUuid::createUuid().toString(QUuid::Id128); // 32 hexadecimal digits
    }
    [[nodiscard]] static std::vector<std::uint8_t> uniqueBytes() {
        const QByteArray bytes = QUuid::createUuid().toRfc4122();
        return {bytes.begin(), bytes.end()};
    }

    // Every child gets private config/data directories, so tests never write the user's files.
    [[nodiscard]] QProcessEnvironment environment() const {
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        const QString root = m_home.path();
        env.insert(QStringLiteral("HOME"), root);
        env.insert(QStringLiteral("XDG_CONFIG_HOME"), root + QStringLiteral("/config"));
        env.insert(QStringLiteral("XDG_DATA_HOME"), root + QStringLiteral("/data"));
        env.insert(QStringLiteral("APPDATA"), root + QStringLiteral("/appdata"));
        env.insert(QStringLiteral("LOCALAPPDATA"), root + QStringLiteral("/localappdata"));
        env.remove(QStringLiteral("NO_COLOR"));
        // Plan 0047: the J-Link USB scan (no probe listed) reads this private sysfs tree, never the
        // machine's /sys (test builds only; empty: no SEGGER device unless a test adds one). The
        // USB access check (Linux) reads the same tree and the sibling "dev" as the device-node
        // root: a test that adds a SEGGER device creates its node there to make it accessible.
        QDir().mkpath(root + QStringLiteral("/sys/bus/usb/devices"));
        env.insert(QStringLiteral("HWIO_TEST_USB_SYSFS_ROOT"), root + QStringLiteral("/sys"));
        return env;
    }

    // `input` is written to the child's stdin, which is then closed. `workingDirectory`: of the
    // child ("" = this process's).
    [[nodiscard]] static RunResult run(const QStringList& args, const QProcessEnvironment& env,
                                       const QByteArray& input = {},
                                       const QString& workingDirectory = {}) {
        QProcess process;
        process.setProcessEnvironment(env);
        if (!workingDirectory.isEmpty()) {
            process.setWorkingDirectory(workingDirectory);
        }
        process.start(QStringLiteral(HWIO_CLI_EXECUTABLE), args);
        RunResult result;
        if (!process.waitForStarted(10000)) {
            return result;
        }
        process.write(input);
        process.closeWriteChannel();
        if (!process.waitForFinished(60000)) {
            process.kill();
            process.waitForFinished();
            // Keep what the hung process printed (diagnosis); exitCode stays -1.
            result.out = process.readAllStandardOutput().toStdString();
            result.err = "[killed after 60 s] " + process.readAllStandardError().toStdString();
            return result;
        }
        result.normalExit = process.exitStatus() == QProcess::NormalExit;
        result.exitCode = process.exitCode();
        result.out = process.readAllStandardOutput().toStdString();
        result.err = process.readAllStandardError().toStdString();
        normalizeLineEnds(result);
        return result;
    }

    // Human output goes through text-mode streams, which end lines with "\r\n" on Windows; the
    // tests compare "\n" (`--json` output is the same either way after this).
    static void normalizeLineEnds(RunResult& result) {
        for (std::string* text : {&result.out, &result.err}) {
            std::string normalized;
            normalized.reserve(text->size());
            for (std::size_t i = 0; i < text->size(); ++i) {
                if ((*text)[i] != '\r' || i + 1 >= text->size() || (*text)[i + 1] != '\n') {
                    normalized += (*text)[i];
                }
            }
            *text = std::move(normalized);
        }
    }

    [[nodiscard]] RunResult run(const QStringList& args) const { return run(args, environment()); }

    [[nodiscard]] QString home() const { return m_home.path(); }

    [[nodiscard]] QString logDir() const {
        return m_home.path() + QStringLiteral("/data/HARDWARIO/Monitor/logs");
    }

private:
    QTemporaryDir m_home;
};

} // namespace hwio::cli::test

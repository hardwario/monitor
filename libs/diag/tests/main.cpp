#include "hwio/core/app_identity.h"

#include <QCoreApplication>
#include <QStandardPaths>
#include <QtEnvironmentVariables>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

int main(int argc, char** argv) {
    ::testing::InitGoogleMock(&argc, argv);
    // Tests never touch the user's real settings or data directories.
    QStandardPaths::setTestModeEnabled(true);
    // Plan 0041: the NFC checks see the simulated reader, not this machine's (test builds only).
    qputenv("HWIO_FAKE_NFC_SCENARIO", HWIO_NFC_SCENARIOS_DIR "/sticker.json");
    const QCoreApplication app(argc, argv);
    hwio::initApplicationIdentity();
    return RUN_ALL_TESTS();
}

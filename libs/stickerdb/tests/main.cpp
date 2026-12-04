#include "hwio/core/app_identity.h"

#include <QCoreApplication>
#include <QStandardPaths>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

int main(int argc, char** argv) {
    ::testing::InitGoogleMock(&argc, argv);
    // No test may reach the user's folders (plan 0068 D18); the tests pass temporary folders.
    QStandardPaths::setTestModeEnabled(true);
    const QCoreApplication app(argc, argv);
    hwio::initApplicationIdentity();
    return RUN_ALL_TESTS();
}

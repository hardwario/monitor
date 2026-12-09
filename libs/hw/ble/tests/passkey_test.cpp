// Plan 0069 F1b (ADR-0471): the passkey parsing, the platform-neutral request bookkeeping of the
// own pairing agent (PasskeyRequests) and, on Linux, the BlueZ device path of BluezAgent and the
// pure parts of the app's own Device1.Pair call (plan 0069 S2a: reply mapping, adapter and device
// paths; the D-Bus call itself is checked on hardware, H1).

#include "hwio/hw/ble/types.h"
#include "mock_ble_api.h"
#include "passkey_requests.h"

#include <QtCore/qsystemdetection.h>

#ifdef Q_OS_LINUX
#include "linux/bluez_agent.h"
#include "linux/bluez_pair.h"

#include <QDBusError>
#include <QDBusObjectPath>
#include <QString>
#include <QStringLiteral>
#include <QVariant>
#endif

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace {

using hwio::ble::parsePasskey;
using hwio::ble::detail::PasskeyOutcome;
using hwio::ble::detail::PasskeyRequests;
using hwio::ble::test::runUntil;
using namespace std::chrono_literals;

TEST(Passkey, ParsesOneToSixDigits) {
    EXPECT_EQ(parsePasskey("123456"), 123456U);
    EXPECT_EQ(parsePasskey("000042"), 42U);
    EXPECT_EQ(parsePasskey("0"), 0U);
    EXPECT_EQ(parsePasskey(" 999999\n"), 999999U);
    EXPECT_FALSE(parsePasskey(""));
    EXPECT_FALSE(parsePasskey("   "));
    EXPECT_FALSE(parsePasskey("1234567"));
    EXPECT_FALSE(parsePasskey("12a456"));
    EXPECT_FALSE(parsePasskey("-1"));
    EXPECT_FALSE(parsePasskey("12 34"));
}

TEST(PasskeyRequests, AnswerRepliesOnceWithTheValue) {
    std::vector<std::optional<std::uint32_t>> replies;
    PasskeyRequests requests([](const auto&, std::uint64_t) {});
    const auto id = requests.add(
        "F1:22:33:44:55:66", [&](std::optional<std::uint32_t> value) { replies.push_back(value); });
    ASSERT_TRUE(id);
    EXPECT_TRUE(requests.waiting("f1:22:33:44:55:66"));
    EXPECT_FALSE(requests.answer("C0:11:22:33:44:55", id.value_or(0), 1U)); // another device
    EXPECT_TRUE(requests.answer("F1:22:33:44:55:66", id.value_or(0), 123456U));
    EXPECT_FALSE(requests.answer("F1:22:33:44:55:66", id.value_or(0), 123456U)); // once
    EXPECT_EQ(replies, (std::vector<std::optional<std::uint32_t>>{123456U}));
    EXPECT_EQ(requests.outcome("F1:22:33:44:55:66"), PasskeyOutcome::Answered);
    requests.forget("F1:22:33:44:55:66");
    EXPECT_EQ(requests.outcome("F1:22:33:44:55:66"), PasskeyOutcome::None);
}

TEST(PasskeyRequests, OutOfRangeAnswerAndCancelAreCancelled) {
    std::vector<std::optional<std::uint32_t>> replies;
    PasskeyRequests requests([](const auto&, std::uint64_t) {});
    const auto reply = [&](std::optional<std::uint32_t> value) { replies.push_back(value); };
    const auto first = requests.add("F1:22:33:44:55:66", reply);
    ASSERT_TRUE(first);
    EXPECT_TRUE(requests.answer("F1:22:33:44:55:66", first.value_or(0), 1000000U));
    EXPECT_EQ(requests.outcome("F1:22:33:44:55:66"), PasskeyOutcome::Cancelled);
    ASSERT_TRUE(requests.add("F1:22:33:44:55:66", reply));
    ASSERT_TRUE(requests.add("C0:11:22:33:44:55", reply));
    const auto cancelled = requests.cancel(std::string("F1:22:33:44:55:66"));
    ASSERT_EQ(cancelled.size(), 1U);
    EXPECT_EQ(requests.size(), 1U);
    EXPECT_EQ(replies, (std::vector<std::optional<std::uint32_t>>{std::nullopt, std::nullopt}));
}

TEST(PasskeyRequests, IsBounded) {
    int cancelled = 0;
    PasskeyRequests requests([](const auto&, std::uint64_t) {});
    for (std::size_t i = 0; i < PasskeyRequests::maxPending; ++i) {
        ASSERT_TRUE(requests.add("F1:22:33:44:55:66", [](std::optional<std::uint32_t>) {}));
    }
    EXPECT_FALSE(requests.add("F1:22:33:44:55:66", [&](std::optional<std::uint32_t> value) {
        cancelled += value ? 0 : 1;
    }));
    EXPECT_EQ(cancelled, 1);
}

TEST(PasskeyRequests, UnansweredRequestExpires) {
    std::vector<std::uint64_t> expired;
    std::optional<std::uint32_t> reply = 1U;
    PasskeyRequests requests(
        [&](const auto&, std::uint64_t request) { expired.push_back(request); }, 30ms);
    const auto id = requests.add("F1:22:33:44:55:66",
                                 [&](std::optional<std::uint32_t> value) { reply = value; });
    ASSERT_TRUE(id);
    ASSERT_TRUE(runUntil([&] { return !expired.empty(); }, 2s));
    EXPECT_EQ(expired, std::vector<std::uint64_t>{id.value_or(0)});
    EXPECT_FALSE(reply);
    EXPECT_EQ(requests.outcome("F1:22:33:44:55:66"), PasskeyOutcome::Cancelled);
}

TEST(PasskeyRequests, DestructionCancelsWaitingRequests) {
    std::optional<std::uint32_t> reply = 1U;
    {
        PasskeyRequests requests([](const auto&, std::uint64_t) {});
        ASSERT_TRUE(requests.add("F1:22:33:44:55:66",
                                 [&](std::optional<std::uint32_t> value) { reply = value; }));
    }
    EXPECT_FALSE(reply);
}

#ifdef Q_OS_LINUX
TEST(BluezAgent, DevicePathIsTheAddress) {
    using hwio::ble::detail::bluezDeviceId;
    EXPECT_EQ(bluezDeviceId("/org/bluez/hci0/dev_F1_22_33_44_55_66"), "F1:22:33:44:55:66");
    EXPECT_EQ(bluezDeviceId("/org/bluez/hci1/dev_f1_22_33_44_55_6a"), "F1:22:33:44:55:6A");
    EXPECT_FALSE(bluezDeviceId("/org/bluez/hci0"));
    EXPECT_FALSE(bluezDeviceId("/org/bluez/hci0/dev_F1_22_33"));
    EXPECT_FALSE(bluezDeviceId("/org/bluez/hci0/dev_F1_22_33_44_55_66/service0010"));
    EXPECT_FALSE(bluezDeviceId(""));
}

TEST(BluezPair, ReplyMapping) {
    using hwio::ble::detail::classifyPairReply;
    using hwio::ble::detail::PairReply;
    EXPECT_EQ(classifyPairReply(QDBusError::NoError, QString()), PairReply::Paired);
    EXPECT_EQ(classifyPairReply(QDBusError::Other, QStringLiteral("org.bluez.Error.AlreadyExists")),
              PairReply::Paired);
    for (const char* name :
         {"org.bluez.Error.AuthenticationFailed", "org.bluez.Error.AuthenticationCanceled",
          "org.bluez.Error.AuthenticationRejected", "org.bluez.Error.AuthenticationTimeout",
          "org.bluez.Error.InProgress", "org.bluez.Error.Failed"}) {
        EXPECT_EQ(classifyPairReply(QDBusError::Other, QString::fromLatin1(name)),
                  PairReply::Failed)
            << name;
    }
    EXPECT_EQ(classifyPairReply(QDBusError::UnknownObject,
                                QStringLiteral("org.freedesktop.DBus.Error.UnknownObject")),
              PairReply::Failed);
    EXPECT_EQ(classifyPairReply(QDBusError::NoReply,
                                QStringLiteral("org.freedesktop.DBus.Error.NoReply")),
              PairReply::TimedOut);
    EXPECT_EQ(classifyPairReply(QDBusError::Timeout,
                                QStringLiteral("org.freedesktop.DBus.Error.Timeout")),
              PairReply::TimedOut);
}

TEST(BluezPair, AdapterPathByAddress) {
    using hwio::ble::detail::bluezAdapterPath;
    using hwio::ble::detail::BluezObjects;
    BluezObjects objects;
    objects[QDBusObjectPath(QStringLiteral("/org/bluez"))]
           [QStringLiteral("org.bluez.AgentManager1")] = {};
    objects[QDBusObjectPath(QStringLiteral("/org/bluez/hci1"))][QStringLiteral(
        "org.bluez.Adapter1")] = {{QStringLiteral("Address"), QStringLiteral("00:1A:7D:DA:71:13")}};
    objects[QDBusObjectPath(QStringLiteral("/org/bluez/hci0"))][QStringLiteral(
        "org.bluez.Adapter1")] = {{QStringLiteral("Address"), QStringLiteral("AC:12:03:45:67:89")}};
    objects[QDBusObjectPath(QStringLiteral("/org/bluez/hci0/dev_F1_22_33_44_55_66"))]
           [QStringLiteral("org.bluez.Device1")] = {
               {QStringLiteral("Address"), QStringLiteral("00:1A:7D:DA:71:13")}};
    EXPECT_EQ(bluezAdapterPath(objects, QStringLiteral("00:1a:7d:da:71:13")),
              QStringLiteral("/org/bluez/hci1"));
    EXPECT_EQ(bluezAdapterPath(objects, QStringLiteral("AC:12:03:45:67:89")),
              QStringLiteral("/org/bluez/hci0"));
    EXPECT_EQ(bluezAdapterPath(objects, QString()), QStringLiteral("/org/bluez/hci0"));
    EXPECT_FALSE(bluezAdapterPath(objects, QStringLiteral("11:22:33:44:55:66")));
    EXPECT_FALSE(bluezAdapterPath(BluezObjects{}, QString()));
}

TEST(BluezPair, DevicePathIsTheInverseOfTheAgentsMapping) {
    using hwio::ble::detail::bluezDeviceId;
    using hwio::ble::detail::bluezDevicePath;
    EXPECT_EQ(bluezDevicePath(QStringLiteral("/org/bluez/hci0"), "F1:22:33:44:55:66"),
              QStringLiteral("/org/bluez/hci0/dev_F1_22_33_44_55_66"));
    const QString path = bluezDevicePath(QStringLiteral("/org/bluez/hci1"), "f1:22:33:44:55:6a");
    EXPECT_EQ(path, QStringLiteral("/org/bluez/hci1/dev_F1_22_33_44_55_6A"));
    EXPECT_EQ(bluezDeviceId(path.toStdString()), "F1:22:33:44:55:6A");
    EXPECT_TRUE(bluezDevicePath(QStringLiteral("/org/bluez/hci0"), "not-an-address").isEmpty());
}
#endif

} // namespace

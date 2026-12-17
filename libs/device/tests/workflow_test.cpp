// Flash / erase / recover workflows with a GMock IProgrammer (plan/features/0003, C2), the
// embedded nRF91 image (ADR-0039) and the operation progress reporter.

#include "fake_clock.h"
#include "flash_workflows.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/operation.h"
#include "hwio/device/profile.h"
#include "hwio/firmware/firmware_image.h"
#include "hwio/firmware/program_progress.h"
#include "hwio/hw/jlink/programmer.h"
#include "hwio/hw/jlink/types.h"
#include "operation_reporter.h"
#include "session_worker_target.h"

#include <QCryptographicHash>
#include <QFile>
#include <QIODevice>
#include <QString>
#include <QStringLiteral>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using hwio::ErrorCode;
using hwio::Status;
using hwio::device::EraseScope;
using hwio::device::FlashOptions;
using hwio::device::OperationKind;
using hwio::device::OperationProgress;
using hwio::device::ProfileRegistry;
using hwio::device::detail::WorkflowContext;
using hwio::firmware::FirmwareImage;
using hwio::firmware::ProgramPhase;
using hwio::firmware::ProgramProgress;
using hwio::firmware::Segment;
using hwio::jlink::ChipInfo;
using hwio::jlink::ResetMode;
using ::testing::_;
using ::testing::InSequence;
using ::testing::NiceMock;
using ::testing::Return;

class MockProgrammer : public hwio::jlink::IProgrammer {
public:
    MOCK_METHOD(hwio::Result<ChipInfo>, identify, (), (override));
    MOCK_METHOD(hwio::Result<hwio::jlink::DownloadReport>, program,
                (const FirmwareImage&, const hwio::firmware::ProgressFn&, std::stop_token),
                (override));
    MOCK_METHOD(Status, verify,
                (const FirmwareImage&, const hwio::firmware::ProgressFn&, std::stop_token),
                (override));
    MOCK_METHOD(hwio::Result<hwio::jlink::DownloadReport>, eraseCode,
                (hwio::firmware::AddressRange, const hwio::firmware::ProgressFn&, std::stop_token),
                (override));
    MOCK_METHOD(Status, eraseAll, (), (override));
    MOCK_METHOD(Status, recover, (std::stop_token), (override));
    MOCK_METHOD(Status, programRdpLevel0, (std::stop_token), (override));
    MOCK_METHOD((hwio::Result<std::vector<std::byte>>), readMemory,
                (std::uint32_t, std::size_t, hwio::jlink::AccessWidth), (override));
    MOCK_METHOD(Status, reset, (ResetMode), (override));
    MOCK_METHOD(Status, writeMemory,
                (std::uint32_t, std::span<const std::byte>, hwio::jlink::AccessWidth), (override));
    MOCK_METHOD(Status, halt, (), (override));
    MOCK_METHOD(Status, go, (), (override));
    MOCK_METHOD(hwio::Result<bool>, isHalted, (), (override));
    MOCK_METHOD(hwio::Result<std::uint32_t>, coreId, (), (override));
    MOCK_METHOD((hwio::Result<std::vector<hwio::jlink::RegisterValue>>), readRegisters, (),
                (override));
    MOCK_METHOD((hwio::Result<std::vector<hwio::jlink::MemoryZone>>), memoryZones, (), (override));
};

ChipInfo chip(std::uint32_t part) {
    return ChipInfo{.part = part,
                    .variant = 0,
                    .protectedChip = false,
                    .name = {},
                    .family = part == 0x52840 ? "nRF52" : "nRF91"};
}

// FICR unreadable: what the CTRL-AP IDR said (review R2).
ChipInfo unreadable(std::string_view family, bool protectedChip) {
    return ChipInfo{
        .part = 0, .variant = 0, .protectedChip = protectedChip, .name = {}, .family = family};
}

FirmwareImage image(const std::vector<std::pair<std::uint32_t, std::size_t>>& blocks,
                    std::uint8_t value = 0x5A) {
    std::vector<Segment> segments;
    segments.reserve(blocks.size());
    for (const auto& [address, size] : blocks) {
        segments.push_back(
            Segment{.address = address, .data = std::vector<std::byte>(size, std::byte{value})});
    }
    return *FirmwareImage::fromSegments(std::move(segments));
}

class Workflow : public ::testing::Test {
protected:
    Workflow() {
        ON_CALL(m_programmer, identify()).WillByDefault(Return(chip(0x52840)));
        ON_CALL(m_programmer, program(_, _, _))
            .WillByDefault(Return(hwio::Result<hwio::jlink::DownloadReport>{}));
        ON_CALL(m_programmer, verify(_, _, _)).WillByDefault(Return(Status{}));
        ON_CALL(m_programmer, reset(_)).WillByDefault(Return(Status{}));
        ON_CALL(m_programmer, eraseCode(_, _, _))
            .WillByDefault(Return(hwio::Result<hwio::jlink::DownloadReport>{}));
        ON_CALL(m_programmer, eraseAll()).WillByDefault(Return(Status{}));
        ON_CALL(m_programmer, recover(_)).WillByDefault(Return(Status{}));
    }

    WorkflowContext context(std::string_view targetId = "app",
                            std::string_view profileId = "chester") {
        const auto* profile = ProfileRegistry::find(profileId);
        const auto* target = hwio::device::findTarget(*profile, targetId);
        return WorkflowContext{
            .profile = profile,
            .target = target,
            .programmer = &m_programmer,
            .progress = [this](const ProgramProgress& p) { m_phases.push_back(p.phase); },
            .stop = {},
            .log = [this](const std::string& text) { m_log.push_back(text); },
            .connectAs =
                [this](std::string_view device) {
                    m_connectedAs.emplace_back(device);
                    return Status{};
                },
            .connectedDevice = std::string(target->jlinkDevice),
            .cpuHalted = false,
            .foundChip = std::nullopt,
            .part = nullptr,
            .download = std::nullopt};
    }

    NiceMock<MockProgrammer>& programmer() { return m_programmer; }

    [[nodiscard]] const std::vector<std::string>& log() const { return m_log; }
    [[nodiscard]] const std::vector<std::string>& connectedAs() const { return m_connectedAs; }

private:
    std::vector<ProgramPhase> m_phases;
    std::vector<std::string> m_log;
    std::vector<std::string> m_connectedAs;
    NiceMock<MockProgrammer> m_programmer;
};

TEST_F(Workflow, FlashSequence) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify());
        EXPECT_CALL(programmer(), reset(ResetMode::Halt));
        EXPECT_CALL(programmer(), program(_, _, _));
        EXPECT_CALL(programmer(), verify(_, _, _));
        EXPECT_CALL(programmer(), reset(ResetMode::Go));
    }
    auto ctx = context();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 1024}}), FlashOptions{});
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->name, "nRF52840");
    EXPECT_FALSE(ctx.cpuHalted);
    EXPECT_FALSE(log().empty());
}

TEST_F(Workflow, FlashHaltLeavesTheCpuHalted) {
    EXPECT_CALL(programmer(), reset(ResetMode::Halt)).Times(2);
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runFlash(
        ctx, image({{0x0, 16}}), FlashOptions{.halt = true, .allowUicr = false, .guided = false}));
    EXPECT_TRUE(ctx.cpuHalted);
}

TEST_F(Workflow, WrongFamily) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x9120)));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongFamily);
    EXPECT_EQ(result.error().message, "Expected the application MCU (nRF52840) but found nRF9151.");
    EXPECT_EQ(result.error().suggestion, "Connect the J-Link to the application connector.");
    EXPECT_EQ(result.error().wizard, hwio::WizardId::ConnectDevice);
}

// HIL H4 (Phase 0 item 0.5b): a session for lte with the probe on the app connector finds the
// nRF52840; the texts name the target by its display name, not its id.
TEST_F(Workflow, WrongFamilyOnTheLteTargetNamesTheLteConnector) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x52840)));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context("lte");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongFamily);
    EXPECT_EQ(result.error().message, "Expected the LTE MCU (nRF9151) but found nRF52840.");
    EXPECT_EQ(result.error().suggestion, "Connect the J-Link to the LTE connector.");
}

TEST_F(Workflow, UnknownPart) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x1234)));
    auto ctx = context();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().message,
              "Expected the application MCU (nRF52840) but found an unknown MCU (part 0x1234).");
}

TEST_F(Workflow, ProtectedChip) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(unreadable("nRF91", true)));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context("lte");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetProtected);
    EXPECT_EQ(result.error().message, "The LTE MCU is read-back protected.");
    EXPECT_EQ(result.error().suggestion, "Run `hwio chester lte recover` (erases the MCU).");
}

TEST_F(Workflow, OutOfRangeImageIsRejectedBeforeTheProbeIsUsed) {
    EXPECT_CALL(programmer(), identify()).Times(0);
    auto ctx = context();
    const auto ram = hwio::device::detail::runFlash(ctx, image({{0x20000000, 16}}), {});
    ASSERT_FALSE(ram);
    EXPECT_EQ(ram.error().code, ErrorCode::FirmwareOutOfRange);
    EXPECT_EQ(ram.error().message,
              "The firmware does not fit the application MCU (address 0x20000000).");
    const auto tooLong = hwio::device::detail::runFlash(ctx, image({{0xFFF00, 0x200}}), {});
    ASSERT_FALSE(tooLong);
    EXPECT_EQ(tooLong.error().message,
              "The firmware does not fit the application MCU (address 0x00100000).");
}

TEST_F(Workflow, UicrRecordsNeedAllowUicrAndThePibIsNeverWritten) {
    EXPECT_CALL(programmer(), identify()).Times(0);
    auto ctx = context();
    const auto uicr = hwio::device::detail::runFlash(ctx, image({{0x0, 16}, {0x10001200, 4}}), {});
    ASSERT_FALSE(uicr);
    EXPECT_EQ(uicr.error().code, ErrorCode::FirmwareUicrInImage);
    const auto pib = hwio::device::detail::runFlash(
        ctx, image({{0x100010F0, 0x20}}),
        FlashOptions{.halt = false, .allowUicr = true, .guided = false});
    ASSERT_FALSE(pib);
    EXPECT_EQ(pib.error().code, ErrorCode::FirmwareOutOfRange);
    EXPECT_EQ(pib.error().message,
              "The firmware writes into the Product Information Block (address 0x100010f0).");
}

TEST_F(Workflow, AllowUicrMergesAndKeepsThePib) {
    // The device's UICR: PIB bytes 0xAB at +0x80, the rest erased.
    std::vector<std::byte> device(0x1000, std::byte{0xFF});
    for (std::size_t i = 0x80; i < 0x100; ++i) {
        device[i] = std::byte{0xAB};
    }
    EXPECT_CALL(programmer(), readMemory(0x10001000U, 0x1000U, _)).WillOnce(Return(device));
    std::optional<FirmwareImage> written;
    EXPECT_CALL(programmer(), program(_, _, _))
        .WillOnce([&written](const FirmwareImage& firmware, const auto&, const std::stop_token&) {
            written = firmware;
            return hwio::Result<hwio::jlink::DownloadReport>{};
        });
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runFlash(
        ctx, image({{0x0, 16}, {0x10001200, 4}}, 0x11),
        FlashOptions{.halt = false, .allowUicr = true, .guided = false}));
    ASSERT_TRUE(written.has_value());
    const FirmwareImage writtenImage = written.value_or(FirmwareImage{});
    ASSERT_EQ(writtenImage.segments().size(), 2U);
    const Segment& page = writtenImage.segments()[1];
    EXPECT_EQ(page.address, 0x10001000U);
    ASSERT_EQ(page.data.size(), 0x1000U);
    EXPECT_EQ(page.data[0x80], std::byte{0xAB});  // the PIB from the device
    EXPECT_EQ(page.data[0x200], std::byte{0x11}); // the image's UICR record
    EXPECT_EQ(page.data[0x300], std::byte{0xFF});
}

TEST_F(Workflow, AllowUicrOnTheLteMcuLeavesThePibOut) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(chip(0x9120)));
    EXPECT_CALL(programmer(), readMemory(0x00FF8000U, 0x1000U, _))
        .WillOnce(Return(std::vector<std::byte>(0x1000, std::byte{0xFF})));
    std::optional<FirmwareImage> written;
    EXPECT_CALL(programmer(), program(_, _, _))
        .WillOnce([&written](const FirmwareImage& firmware, const auto&, const std::stop_token&) {
            written = firmware;
            return hwio::Result<hwio::jlink::DownloadReport>{};
        });
    auto ctx = context("lte");
    ASSERT_TRUE(hwio::device::detail::runFlash(
        ctx, image({{0x00FF8000, 4}}),
        FlashOptions{.halt = false, .allowUicr = true, .guided = false}));
    ASSERT_TRUE(written.has_value());
    EXPECT_FALSE(written.value_or(FirmwareImage{}).intersects(hwio::device::pibRange(*ctx.target)));
}

TEST_F(Workflow, LteReconnectsWithTheExactPartName) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(chip(0x9160)));
    auto ctx = context("lte");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_TRUE(result);
    EXPECT_EQ(result->name, "nRF9160");
    ASSERT_EQ(connectedAs().size(), 1U);
    EXPECT_EQ(connectedAs()[0], "NRF9160_xxAA");
}

// Plan 0050 (ADR-0376): the programmer's download report is kept for the operation result.
TEST_F(Workflow, FlashKeepsTheDownloadReport) {
    const hwio::jlink::DownloadReport unchanged{.affectedBytes = 0, .unchanged = true};
    EXPECT_CALL(programmer(), program(_, _, _))
        .WillOnce(Return(hwio::Result<hwio::jlink::DownloadReport>(unchanged)));
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {}));
    EXPECT_EQ(ctx.download, unchanged);
    const hwio::jlink::DownloadReport erased{.affectedBytes = 4096, .unchanged = false};
    EXPECT_CALL(programmer(), eraseCode(_, _, _))
        .WillOnce(Return(hwio::Result<hwio::jlink::DownloadReport>(erased)));
    auto eraseCtx = context();
    ASSERT_TRUE(hwio::device::detail::runErase(eraseCtx, EraseScope::Code));
    EXPECT_EQ(eraseCtx.download, erased);
}

TEST_F(Workflow, ProgramFailureNamesTheTarget) {
    EXPECT_CALL(programmer(), program(_, _, _))
        .WillOnce(Return(hwio::Result<hwio::jlink::DownloadReport>(
            std::unexpected(hwio::makeError(ErrorCode::TargetProgramFailed)))));
    EXPECT_CALL(programmer(), verify(_, _, _)).Times(0);
    auto ctx = context();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().message, "Programming the application MCU failed.");
    EXPECT_TRUE(ctx.cpuHalted); // halted before programming
}

TEST_F(Workflow, CancelIsPassedThrough) {
    EXPECT_CALL(programmer(), verify(_, _, _))
        .WillOnce(Return(Status(std::unexpected(hwio::makeError(ErrorCode::Cancelled)))));
    auto ctx = context();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::Cancelled);
}

TEST_F(Workflow, EraseScopes) {
    EXPECT_CALL(programmer(),
                eraseCode(hwio::firmware::AddressRange{.start = 0, .end = 0x100000}, _, _));
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runErase(ctx, EraseScope::Code));
    EXPECT_TRUE(ctx.cpuHalted);
    EXPECT_CALL(programmer(), eraseAll());
    ASSERT_TRUE(hwio::device::detail::runErase(ctx, EraseScope::All));
    EXPECT_CALL(programmer(), eraseAll())
        .WillOnce(Return(Status(std::unexpected(hwio::makeError(ErrorCode::TargetEraseFailed)))));
    const auto failed = hwio::device::detail::runErase(ctx, EraseScope::All);
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().message, "Erasing the application MCU failed.");
}

TEST_F(Workflow, RecoverAppWithoutImage) {
    EXPECT_CALL(programmer(), identify())
        .WillOnce(Return(unreadable("nRF52", true)))
        .WillOnce(Return(chip(0x52840)));
    int reconnects = 0;
    {
        InSequence order;
        EXPECT_CALL(programmer(), recover(_));
        EXPECT_CALL(programmer(), reset(ResetMode::Go));
    }
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context();
    const auto result = hwio::device::detail::runRecover(ctx, [&reconnects] {
        ++reconnects;
        return Status{};
    });
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(reconnects, 1);
    ASSERT_TRUE(result->has_value());
    EXPECT_EQ(result->value_or(ChipInfo{}).name, "nRF52840");
}

TEST_F(Workflow, RecoverLteProgramsTheDisableApProtectImage) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(chip(0x9120)));
    std::optional<FirmwareImage> written;
    {
        InSequence order;
        EXPECT_CALL(programmer(), recover(_));
        EXPECT_CALL(programmer(), program(_, _, _))
            .WillOnce(
                [&written](const FirmwareImage& firmware, const auto&, const std::stop_token&) {
                    written = firmware;
                    return hwio::Result<hwio::jlink::DownloadReport>{};
                });
        EXPECT_CALL(programmer(), verify(_, _, _));
        EXPECT_CALL(programmer(), reset(ResetMode::Go));
    }
    auto ctx = context("lte");
    ASSERT_TRUE(hwio::device::detail::runRecover(ctx, [] { return Status{}; }));
    ASSERT_TRUE(written.has_value());
    EXPECT_EQ(written.value_or(FirmwareImage{}).segments().front().address, 0U);
}

TEST_F(Workflow, RecoverFailure) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(chip(0x9120)));
    EXPECT_CALL(programmer(), recover(_))
        .WillOnce(Return(Status(std::unexpected(hwio::makeError(ErrorCode::TargetRecoverFailed)))));
    auto ctx = context("lte");
    const auto result = hwio::device::detail::runRecover(ctx, [] { return Status{}; });
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().message, "Recovering the LTE MCU failed.");
}

// Review R2: FICR unreadable and APPROTECT not enabled is no "protected"; the other family's
// CTRL-AP is the wrong connector; recover never runs without the expected family.
TEST_F(Workflow, UnreadableChipIsNotReportedAsProtected) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(unreadable("nRF52", false)));
    auto ctx = context();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetConnectFailed);
    EXPECT_EQ(result.error().message, "The type of the application MCU could not be read.");
}

TEST_F(Workflow, OtherFamilysCtrlApIsTheWrongConnector) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(unreadable("nRF91", false)));
    EXPECT_CALL(programmer(), recover(_)).Times(0);
    auto ctx = context();
    const auto flash = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(flash);
    EXPECT_EQ(flash.error().code, ErrorCode::TargetWrongFamily);
    EXPECT_EQ(flash.error().message,
              "Expected the application MCU (nRF52840) but found an nRF91 MCU.");
    const auto recover = hwio::device::detail::runRecover(ctx, [] { return Status{}; });
    ASSERT_FALSE(recover);
    EXPECT_EQ(recover.error().code, ErrorCode::TargetWrongFamily);
}

TEST_F(Workflow, RecoverNeedsTheExpectedFamily) {
    EXPECT_CALL(programmer(), identify())
        .WillOnce(Return(hwio::Result<ChipInfo>(
            std::unexpected(hwio::makeError(ErrorCode::TargetConnectFailed)))));
    EXPECT_CALL(programmer(), recover(_)).Times(0);
    auto ctx = context();
    const auto result = hwio::device::detail::runRecover(ctx, [] { return Status{}; });
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetConnectFailed);
    // An unprotected but unreadable chip of the right family can be recovered.
    EXPECT_CALL(programmer(), identify())
        .WillOnce(Return(unreadable("nRF52", false)))
        .WillOnce(Return(chip(0x52840)));
    EXPECT_CALL(programmer(), recover(_));
    EXPECT_TRUE(hwio::device::detail::runRecover(ctx, [] { return Status{}; }));
}

// HIL H7: the code-only erase resets and halts the target before it erases (the running firmware
// made the loader's erase fail at 0x0); a failed reset stops it.
TEST_F(Workflow, CodeEraseResetsAndHaltsFirst) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), reset(ResetMode::Halt));
        EXPECT_CALL(programmer(), eraseCode(_, _, _));
    }
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runErase(ctx, EraseScope::Code));
    EXPECT_CALL(programmer(), reset(ResetMode::Halt))
        .WillOnce(Return(Status(std::unexpected(hwio::makeError(ErrorCode::TargetConnectFailed)))));
    EXPECT_CALL(programmer(), eraseCode(_, _, _)).Times(0);
    const auto failed = hwio::device::detail::runErase(ctx, EraseScope::Code);
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code, ErrorCode::TargetConnectFailed);
}

// Review R5: a code-only erase that changes the PIB fails loudly.
TEST_F(Workflow, CodeEraseThatChangesThePibFails) {
    const std::vector<std::byte> pib(128, std::byte{0xBA});
    EXPECT_CALL(programmer(), readMemory(0x10001080U, 128U, _))
        .WillOnce(Return(pib))
        .WillOnce(Return(std::vector<std::byte>(128, std::byte{0xFF})));
    auto ctx = context();
    const auto result = hwio::device::detail::runErase(ctx, EraseScope::Code);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetEraseFailed);
    EXPECT_EQ(result.error().message, "Erasing the code flash of the application MCU also changed "
                                      "its Product Information Block.");
    EXPECT_CALL(programmer(), readMemory(0x10001080U, 128U, _))
        .Times(2)
        .WillRepeatedly(Return(pib));
    EXPECT_TRUE(hwio::device::detail::runErase(ctx, EraseScope::Code));
}

// Review R17: a PIB that cannot be read after the erase is an erase failure that says so.
TEST_F(Workflow, PibUnreadableAfterTheCodeEraseFails) {
    EXPECT_CALL(programmer(), readMemory(0x10001080U, 128U, _))
        .WillOnce(Return(std::vector<std::byte>(128, std::byte{0xBA})))
        .WillOnce(Return(hwio::Result<std::vector<std::byte>>(
            std::unexpected(hwio::makeError(ErrorCode::TargetConnectFailed, "read failed")))));
    auto ctx = context();
    const auto result = hwio::device::detail::runErase(ctx, EraseScope::Code);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetEraseFailed);
    EXPECT_EQ(result.error().message, "The Product Information Block of the application MCU could "
                                      "not be checked after the erase.");
    EXPECT_NE(result.error().detail.find("before: baba"), std::string::npos);
    // ADR-0186: the claim token and BLE passkey bytes (0x45-0x76) are never in the detail.
    const std::string hex =
        result.error().detail.substr(result.error().detail.find("before: ") + 8);
    ASSERT_EQ(hex.size(), 256U);
    std::string expected;
    for (std::size_t i = 0; i < 128; ++i) {
        expected += (i >= 0x45 && i <= 0x76) ? ".." : "ba";
    }
    EXPECT_EQ(hex, expected);
    EXPECT_EQ(
        result.error().suggestion,
        "Do not erase again. Run `hwio chester app pib read` and compare it with the bytes in "
        "the log (see Details); if they differ, contact HARDWARIO support.");
}

// Review R7: reset and memory reads check the family first.
TEST_F(Workflow, ResetAndReadMemoryCheckTheFamily) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(chip(0x9120)));
    EXPECT_CALL(programmer(), reset(_)).Times(0);
    EXPECT_CALL(programmer(), readMemory(_, _, _)).Times(0);
    auto ctx = context();
    const auto reset = hwio::device::detail::runReset(ctx, ResetMode::Go);
    ASSERT_FALSE(reset);
    EXPECT_EQ(reset.error().code, ErrorCode::TargetWrongFamily);
    const auto read =
        hwio::device::detail::runReadMemory(ctx, 0x10001080, 128, hwio::jlink::AccessWidth::Bits8);
    ASSERT_FALSE(read);
    EXPECT_EQ(read.error().code, ErrorCode::TargetWrongFamily);
}

// ADR-0039: the embedded image is py-hardwario's file, byte for byte, and covers 0x0-0xBA4.
TEST(DisableApProtectImage, HashAndLayout) {
    QFile file(QStringLiteral(":/hwio/device/nrf91_disable_ap_protect.hex"));
    ASSERT_TRUE(file.open(QIODevice::ReadOnly));
    const QByteArray text = file.readAll();
    EXPECT_EQ(text.size(), 8231);
    EXPECT_EQ(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex(),
              QByteArray("51a5af5228427a81d49e3233d5f33271f5f39425f7073a384652075ab4b8e8e8"));
    const auto image =
        hwio::device::detail::recoverImage(hwio::device::RecoverImage::Nrf91DisableApProtect);
    ASSERT_TRUE(image) << image.error().detail;
    ASSERT_EQ(image->segments().size(), 1U);
    EXPECT_EQ(image->segments()[0].address, 0U);
    EXPECT_EQ(image->segments()[0].range().end, 0xBA4U);
}

// ---- OperationReporter -----------------------------------------------------------------------

TEST(OperationReporterTest, PhasesMoveForwardAndUpdatesAreCoalesced) {
    hwio::jlink::test::FakeClock clock;
    std::vector<OperationProgress> emitted;
    const auto planned = hwio::device::plannedPhases(OperationKind::Flash, false);
    hwio::device::detail::OperationReporter reporter(
        OperationKind::Flash, planned, clock, std::chrono::milliseconds(100),
        [&emitted](const OperationProgress& p) { emitted.push_back(p); });
    reporter.phase(ProgramPhase::Connecting);
    reporter.update({.phase = ProgramPhase::Erasing, .done = 0, .total = 0});
    reporter.update({.phase = ProgramPhase::Programming, .done = 10, .total = 100});
    reporter.update({.phase = ProgramPhase::Programming, .done = 20, .total = 100}); // coalesced
    reporter.update({.phase = ProgramPhase::Erasing, .done = 5, .total = 9});        // not back
    ASSERT_EQ(emitted.size(), 3U);
    clock.advance(std::chrono::milliseconds(150));
    reporter.update({.phase = ProgramPhase::Programming, .done = 30, .total = 100});
    ASSERT_EQ(emitted.size(), 4U);
    EXPECT_EQ(emitted.back().phase, ProgramPhase::Programming);
    EXPECT_EQ(emitted.back().done, 30U);
    EXPECT_EQ(emitted.back().elapsed, std::chrono::milliseconds(150));
    reporter.update({.phase = ProgramPhase::Programming, .done = 40, .total = 100});
    reporter.flush(); // the final state
    ASSERT_EQ(emitted.size(), 5U);
    EXPECT_EQ(emitted.back().done, 40U);
    reporter.update({.phase = ProgramPhase::Recovering, .done = 0, .total = 0}); // unplanned
    EXPECT_EQ(emitted.back().phase, ProgramPhase::Programming);
    // A phase change first emits the coalesced last state of the previous phase.
    reporter.update({.phase = ProgramPhase::Programming, .done = 100, .total = 100});
    const std::size_t before = emitted.size();
    reporter.update({.phase = ProgramPhase::Verifying, .done = 0, .total = 100});
    ASSERT_EQ(emitted.size(), before + 2);
    EXPECT_EQ(emitted[before].phase, ProgramPhase::Programming);
    EXPECT_EQ(emitted[before].done, 100U);
    EXPECT_EQ(emitted.back().phase, ProgramPhase::Verifying);
    for (const OperationProgress& p : emitted) {
        EXPECT_EQ(p.kind, OperationKind::Flash);
        EXPECT_EQ(p.plannedPhases.size(), planned.size());
    }
}

TEST(OperationReporterTest, PlannedPhasesPerKind) {
    using hwio::device::plannedPhases;
    EXPECT_EQ(plannedPhases(OperationKind::Flash, true).front(), ProgramPhase::SwitchingTarget);
    EXPECT_EQ(plannedPhases(OperationKind::Flash, true).back(), ProgramPhase::Restoring);
    EXPECT_EQ(plannedPhases(OperationKind::Reset, false).size(), 2U);
    EXPECT_EQ(plannedPhases(OperationKind::LteBundle, false).front(), ProgramPhase::Modem);
    EXPECT_EQ(plannedPhases(OperationKind::Recover, false, true).size(), 6U);
    EXPECT_EQ(hwio::device::operationKindId(OperationKind::LteBundle), "lteBundle");
}

// ---- M6 target operations (plan/features/0013, session_worker_target.cpp)
// ------------------------

using hwio::jlink::AccessWidth;

TEST_F(Workflow, TargetOperationsCheckTheFamilyFirst) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(chip(0x9120))); // the other connector
    EXPECT_CALL(programmer(), halt()).Times(0);
    EXPECT_CALL(programmer(), writeMemory(_, _, _)).Times(0);
    auto ctx = context();
    EXPECT_EQ(hwio::device::detail::runHalt(ctx).error().code, ErrorCode::TargetWrongFamily);
    const std::vector<std::byte> data(4);
    EXPECT_EQ(hwio::device::detail::runWriteMemory(ctx, 0x20000000, data, AccessWidth::Bits32)
                  .error()
                  .code,
              ErrorCode::TargetWrongFamily);
}

TEST_F(Workflow, HaltGoAndStatus) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x52840)));
        EXPECT_CALL(programmer(), halt()).WillOnce(Return(Status{}));
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x52840)));
        EXPECT_CALL(programmer(), go()).WillOnce(Return(Status{}));
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x52840)));
        EXPECT_CALL(programmer(), isHalted()).WillOnce(Return(true));
        EXPECT_CALL(programmer(), coreId()).WillOnce(Return(0x2BA01477U));
    }
    auto ctx = context();
    const auto halted = hwio::device::detail::runHalt(ctx);
    ASSERT_TRUE(halted);
    EXPECT_TRUE(halted->halted);
    EXPECT_EQ(halted->deviceName, "NRF52840_xxAA");
    const auto running = hwio::device::detail::runGo(ctx);
    ASSERT_TRUE(running);
    EXPECT_FALSE(running->halted);
    const auto status = hwio::device::detail::runTargetStatus(ctx);
    ASSERT_TRUE(status);
    EXPECT_TRUE(status->halted);
    EXPECT_EQ(status->coreId, 0x2BA01477U);
    EXPECT_EQ(status->deviceName, "NRF52840_xxAA");
    EXPECT_FALSE(ctx.cpuHalted); // the worker decides about RTT (ADR-0157)
}

TEST_F(Workflow, WriteMemoryPassesWidthAndUnits) {
    const std::vector<std::byte> data{std::byte{1}, std::byte{2}};
    EXPECT_CALL(programmer(), writeMemory(0x40000000U, _, AccessWidth::Bits16))
        .WillOnce([&](std::uint32_t, std::span<const std::byte> bytes, AccessWidth) {
            EXPECT_TRUE(std::ranges::equal(bytes, data));
            return Status{};
        });
    auto ctx = context();
    EXPECT_TRUE(hwio::device::detail::runWriteMemory(ctx, 0x40000000, data, AccessWidth::Bits16));
}

// ADR-0160: the worker checks the flash controller again (DeviceSession checks at request time),
// before touching the target; both nRF91 aliases.
TEST_F(Workflow, WriteMemoryNeverTouchesTheFlashController) {
    EXPECT_CALL(programmer(), identify()).Times(0);
    EXPECT_CALL(programmer(), writeMemory(_, _, _)).Times(0);
    const std::vector<std::byte> word(4);
    auto app = context("app");
    const auto erased = hwio::device::detail::runWriteMemory(app, 0x4001E50C, word,
                                                             AccessWidth::Bits32); // ERASEALL
    ASSERT_FALSE(erased);
    EXPECT_EQ(erased.error().code, ErrorCode::TargetAddressOutOfRange);
    EXPECT_NE(erased.error().detail.find("denied 0x4001E000-0x4001F000"), std::string::npos);
    auto lte = context("lte");
    for (const std::uint32_t address : {0x5003950CU, 0x4003950CU}) { // ERASEALL, both aliases
        EXPECT_EQ(hwio::device::detail::runWriteMemory(lte, address, word, AccessWidth::Bits32)
                      .error()
                      .code,
                  ErrorCode::TargetAddressOutOfRange)
            << address;
    }
}

// ADR-0160: reads are unrestricted except a range that wraps past 0xFFFFFFFF.
TEST_F(Workflow, ReadMemoryRejectsAWrappingRange) {
    EXPECT_CALL(programmer(), readMemory(_, _, _)).Times(0);
    auto ctx = context();
    const auto wrapped =
        hwio::device::detail::runReadMemory(ctx, 0xFFFFFFFC, 8, AccessWidth::Bits8);
    ASSERT_FALSE(wrapped);
    EXPECT_EQ(wrapped.error().code, ErrorCode::TargetAddressOutOfRange);
}

// Review S6: without JLINKARM_GetId the status is still reported, without a core id; without
// JLINKARM_IsHalted it is not.
TEST_F(Workflow, TargetStatusWithoutCoreId) {
    EXPECT_CALL(programmer(), isHalted())
        .WillOnce(Return(false))
        .WillOnce(Return(std::unexpected(
            hwio::makeError(ErrorCode::DependencyJLinkFunctionMissing, "JLINKARM_IsHalted"))));
    EXPECT_CALL(programmer(), coreId())
        .WillOnce(Return(std::unexpected(
            hwio::makeError(ErrorCode::DependencyJLinkFunctionMissing, "JLINKARM_GetId"))));
    auto ctx = context();
    const auto status = hwio::device::detail::runTargetStatus(ctx);
    ASSERT_TRUE(status) << status.error().detail;
    EXPECT_FALSE(status->halted);
    EXPECT_FALSE(status->coreId.has_value());
    EXPECT_EQ(status->deviceName, "NRF52840_xxAA");
    const auto missing = hwio::device::detail::runTargetStatus(ctx);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::DependencyJLinkFunctionMissing);
    EXPECT_EQ(missing.error().detail, "JLINKARM_IsHalted");
}

TEST_F(Workflow, ReadMemoryPassesTheWidth) {
    EXPECT_CALL(programmer(), readMemory(0x20000000U, 8U, AccessWidth::Bits32))
        .WillOnce(Return(std::vector<std::byte>(8)));
    auto ctx = context();
    EXPECT_TRUE(hwio::device::detail::runReadMemory(ctx, 0x20000000, 8, AccessWidth::Bits32));
}

TEST_F(Workflow, RegistersAndZonesComeFromTheProgrammer) {
    EXPECT_CALL(programmer(), readRegisters())
        .WillOnce(Return(std::vector<hwio::jlink::RegisterValue>{{.name = "R0", .value = 3}}))
        .WillOnce(Return(std::unexpected(hwio::makeError(ErrorCode::TargetNotHalted))));
    EXPECT_CALL(programmer(), memoryZones())
        .WillOnce(Return(std::vector<hwio::jlink::MemoryZone>{}));
    auto ctx = context();
    EXPECT_EQ(hwio::device::detail::runReadRegisters(ctx)->size(), 1U);
    EXPECT_EQ(hwio::device::detail::runReadRegisters(ctx).error().code, ErrorCode::TargetNotHalted);
    EXPECT_TRUE(hwio::device::detail::runMemoryZones(ctx)->empty());
}

// Plan 0049 (ADR-0372): regs --halt on a running core: IsHalted -> Halt -> read -> Go.
TEST_F(Workflow, ReadRegistersHaltsARunningCoreAndLetsItRunAgain) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(chip(0x52840)));
        EXPECT_CALL(programmer(), isHalted()).WillOnce(Return(false));
        EXPECT_CALL(programmer(), halt()).WillOnce(Return(Status{}));
        EXPECT_CALL(programmer(), readRegisters())
            .WillOnce(Return(std::vector<hwio::jlink::RegisterValue>{{.name = "PC", .value = 7}}));
        EXPECT_CALL(programmer(), go()).WillOnce(Return(Status{}));
    }
    auto ctx = context();
    const auto registers = hwio::device::detail::runReadRegisters(ctx, true);
    ASSERT_TRUE(registers) << registers.error().detail;
    ASSERT_EQ(registers->size(), 1U);
    EXPECT_EQ((*registers)[0].value, 7U);
    EXPECT_FALSE(ctx.cpuHalted); // the worker decides about RTT (ADR-0157)
    EXPECT_NE(std::ranges::find(log(), "Halting the CPU to read the registers"), log().end());
    EXPECT_NE(std::ranges::find(log(), "Letting the CPU run again"), log().end());
}

// An already halted core stays halted: no Halt, no Go.
TEST_F(Workflow, ReadRegistersLeavesAHaltedCoreHalted) {
    EXPECT_CALL(programmer(), isHalted()).WillOnce(Return(true));
    EXPECT_CALL(programmer(), halt()).Times(0);
    EXPECT_CALL(programmer(), go()).Times(0);
    EXPECT_CALL(programmer(), readRegisters())
        .WillOnce(Return(std::vector<hwio::jlink::RegisterValue>{{.name = "R0", .value = 1}}));
    auto ctx = context();
    EXPECT_EQ(hwio::device::detail::runReadRegisters(ctx, true)->size(), 1U);
}

// Without the option nothing is halted or resumed (and IsHalted is left to the read).
TEST_F(Workflow, ReadRegistersWithoutTheOptionNeverHalts) {
    EXPECT_CALL(programmer(), isHalted()).Times(0);
    EXPECT_CALL(programmer(), halt()).Times(0);
    EXPECT_CALL(programmer(), go()).Times(0);
    EXPECT_CALL(programmer(), readRegisters())
        .WillOnce(Return(std::unexpected(hwio::makeError(ErrorCode::TargetNotHalted))));
    auto ctx = context();
    EXPECT_EQ(hwio::device::detail::runReadRegisters(ctx, false).error().code,
              ErrorCode::TargetNotHalted);
}

// A failed read still lets the CPU run again; the read error is the result (also when go fails:
// the first error wins).
TEST_F(Workflow, ReadRegistersFailureStillLetsTheCpuRun) {
    const auto readFailed = [] {
        return hwio::Result<std::vector<hwio::jlink::RegisterValue>>(std::unexpected(
            hwio::makeError(ErrorCode::TargetConnectFailed, "JLINKARM_ReadRegs returned -1")));
    };
    {
        InSequence order;
        EXPECT_CALL(programmer(), isHalted()).WillOnce(Return(false));
        EXPECT_CALL(programmer(), halt()).WillOnce(Return(Status{}));
        EXPECT_CALL(programmer(), readRegisters()).WillOnce(Return(readFailed()));
        EXPECT_CALL(programmer(), go()).WillOnce(Return(Status{}));
        EXPECT_CALL(programmer(), isHalted()).WillOnce(Return(false));
        EXPECT_CALL(programmer(), halt()).WillOnce(Return(Status{}));
        EXPECT_CALL(programmer(), readRegisters()).WillOnce(Return(readFailed()));
        EXPECT_CALL(programmer(), go())
            .WillOnce(Return(std::unexpected(
                hwio::makeError(ErrorCode::TargetConnectFailed, "JLINKARM_Go failed"))));
    }
    auto ctx = context();
    const auto first = hwio::device::detail::runReadRegisters(ctx, true);
    ASSERT_FALSE(first);
    EXPECT_EQ(first.error().detail, "JLINKARM_ReadRegs returned -1");
    const auto second = hwio::device::detail::runReadRegisters(ctx, true);
    ASSERT_FALSE(second);
    EXPECT_EQ(second.error().detail, "JLINKARM_ReadRegs returned -1");
}

// A successful read whose go fails reports the go error (the CPU may remain halted).
TEST_F(Workflow, ReadRegistersReportsAFailedGo) {
    EXPECT_CALL(programmer(), isHalted()).WillOnce(Return(false));
    EXPECT_CALL(programmer(), halt()).WillOnce(Return(Status{}));
    EXPECT_CALL(programmer(), readRegisters())
        .WillOnce(Return(std::vector<hwio::jlink::RegisterValue>{{.name = "R0", .value = 1}}));
    EXPECT_CALL(programmer(), go())
        .WillOnce(Return(std::unexpected(
            hwio::makeError(ErrorCode::TargetConnectFailed, "JLINKARM_Go failed"))));
    auto ctx = context();
    const auto registers = hwio::device::detail::runReadRegisters(ctx, true);
    ASSERT_FALSE(registers);
    EXPECT_EQ(registers.error().detail, "JLINKARM_Go failed");
    EXPECT_NE(std::ranges::find(log(), "Go failed: the CPU may remain halted"), log().end());
}

// A failed IsHalted or Halt reads nothing and resumes nothing.
TEST_F(Workflow, ReadRegistersStopsWhenTheHaltFails) {
    EXPECT_CALL(programmer(), isHalted())
        .WillOnce(Return(std::unexpected(
            hwio::makeError(ErrorCode::DependencyJLinkFunctionMissing, "JLINKARM_IsHalted"))))
        .WillOnce(Return(false));
    EXPECT_CALL(programmer(), halt())
        .WillOnce(Return(
            std::unexpected(hwio::makeError(ErrorCode::TargetConnectFailed, "JLINKARM_Halt"))));
    EXPECT_CALL(programmer(), readRegisters()).Times(0);
    EXPECT_CALL(programmer(), go()).Times(0);
    auto ctx = context();
    EXPECT_EQ(hwio::device::detail::runReadRegisters(ctx, true).error().code,
              ErrorCode::DependencyJLinkFunctionMissing);
    EXPECT_EQ(hwio::device::detail::runReadRegisters(ctx, true).error().detail, "JLINKARM_Halt");
}

TEST_F(Workflow, WriteFlashIsAFlashThatRunsAfterwards) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), reset(ResetMode::Halt));
        EXPECT_CALL(programmer(), program(_, _, _));
        EXPECT_CALL(programmer(), verify(_, _, _));
        EXPECT_CALL(programmer(), reset(ResetMode::Go));
    }
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runWriteFlash(ctx, image({{0x80000, 16}}), false));
    EXPECT_FALSE(ctx.cpuHalted);
}

TEST_F(Workflow, WriteFlashKeepsTheM2RangeRules) {
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context();
    // The PIB is never written, also with allowUicr; the UICR needs allowUicr; RAM is no flash.
    EXPECT_EQ(hwio::device::detail::runWriteFlash(ctx, image({{0x10001080, 4}}), true).error().code,
              ErrorCode::FirmwareOutOfRange);
    EXPECT_EQ(
        hwio::device::detail::runWriteFlash(ctx, image({{0x10001000, 4}}), false).error().code,
        ErrorCode::FirmwareUicrInImage);
    EXPECT_EQ(
        hwio::device::detail::runWriteFlash(ctx, image({{0x20000000, 4}}), false).error().code,
        ErrorCode::FirmwareOutOfRange);
}

TEST(OperationReporterTest, PlannedPhasesOfTheTargetOperations) {
    using hwio::device::plannedPhases;
    for (const OperationKind kind :
         {OperationKind::Halt, OperationKind::Go, OperationKind::TargetStatus,
          OperationKind::WriteMemory, OperationKind::ReadRegisters, OperationKind::MemoryZones}) {
        EXPECT_EQ(plannedPhases(kind, false).size(), 1U);
        EXPECT_EQ(plannedPhases(kind, true).size(), 3U);
        EXPECT_TRUE(hwio::device::isLightOperation(kind));
    }
    EXPECT_TRUE(hwio::device::isLightOperation(OperationKind::ReadMemory));
    EXPECT_FALSE(hwio::device::isLightOperation(OperationKind::WriteFlash));
    EXPECT_FALSE(hwio::device::isLightOperation(OperationKind::Reset));
    EXPECT_EQ(plannedPhases(OperationKind::WriteFlash, false).size(),
              plannedPhases(OperationKind::Flash, false).size());
    EXPECT_EQ(hwio::device::operationKindId(OperationKind::TargetStatus), "targetStatus");
    EXPECT_EQ(hwio::device::operationKindId(OperationKind::WriteFlash), "writeFlash");
    EXPECT_EQ(hwio::device::operationKindId(OperationKind::MemoryZones), "memoryZones");
}

// ---- plan 0039: STM32 targets (ADR-0275, ADR-0276, ADR-0353) ------------------------------------

ChipInfo stm32Chip(std::uint16_t devId, std::uint16_t kib, int rdp = 0,
                   std::uint32_t word = 0xFF5500AA) {
    ChipInfo info;
    info.family = "STM32L0";
    info.devId = devId;
    info.revId = 0x1038;
    info.flashSizeKib = kib;
    info.rdpLevel = rdp;
    info.protectedChip = rdp >= 1;
    info.optionWord = word;
    return info;
}

class Stm32Workflow : public Workflow {
protected:
    Stm32Workflow() {
        ON_CALL(programmer(), identify()).WillByDefault(Return(stm32Chip(0x417, 64)));
        ON_CALL(programmer(), programRdpLevel0(_)).WillByDefault(Return(Status{}));
    }
    WorkflowContext s1() { return context("stm32l0-cat3-64k", "stm32"); }
};

TEST_F(Stm32Workflow, FlashSequence) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify());
        EXPECT_CALL(programmer(), reset(ResetMode::Halt));
        EXPECT_CALL(programmer(), program(_, _, _));
        EXPECT_CALL(programmer(), verify(_, _, _));
        EXPECT_CALL(programmer(), reset(ResetMode::Go));
    }
    EXPECT_CALL(programmer(), eraseAll()).Times(0);
    auto ctx = s1();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x08000000, 1024}}), {});
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->name, "STM32L0 cat. 3, 64 KiB");
}

TEST_F(Stm32Workflow, FlashWithEraseAllErasesAfterTheHalt) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify());
        EXPECT_CALL(programmer(), reset(ResetMode::Halt));
        EXPECT_CALL(programmer(), eraseAll());
        EXPECT_CALL(programmer(), program(_, _, _));
        EXPECT_CALL(programmer(), verify(_, _, _));
        EXPECT_CALL(programmer(), reset(ResetMode::Go));
    }
    auto ctx = s1();
    ASSERT_TRUE(hwio::device::detail::runFlash(
        ctx, image({{0x08000000, 16}}),
        FlashOptions{.halt = false, .allowUicr = false, .eraseAll = true}));
}

TEST_F(Stm32Workflow, WrongChipStopsBeforeAnyWrite) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x447, 192)));
    EXPECT_CALL(programmer(), reset(_)).Times(0);
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = s1();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x08000000, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongChip);
    EXPECT_EQ(result.error().message,
              "The connected chip is STM32L0 cat. 5, 192 KiB (ID 0x447), not the selected "
              "STM32L0 cat. 3, 64 KiB.");
    EXPECT_EQ(result.error().suggestion,
              "Check that the cable is on the right connector, or choose STM32L0 cat. 5, 192 KiB "
              "(stm32l0-cat5-192k) as the chip.");
    EXPECT_NE(result.error().detail.find("found stm32l0-cat5-192k"), std::string::npos);
    ASSERT_TRUE(ctx.foundChip.has_value());
    const auto* found = hwio::device::detail::curatedPartOf(ctx.foundChip.value_or(ChipInfo{}));
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->id, "stm32l0-cat5-192k");
}

// Plan 0069 F3 (ADR-0473): a cat. 3 64 KiB die is stm32l0-cat3-64k or CHESTER-Z; the error names
// both and the CHESTER-Z entry flashes it.
TEST_F(Stm32Workflow, WrongChipNamesEveryPartWithTheSameDevIdAndSize) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64)));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context("stm32l0-cat5-192k", "stm32");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x08000000, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongChip);
    EXPECT_EQ(result.error().message,
              "The connected chip is STM32L0 cat. 3, 64 KiB / CHESTER-Z (ID 0x417), not the "
              "selected STM32L0 cat. 5, 192 KiB.");
    EXPECT_EQ(result.error().suggestion,
              "Check that the cable is on the right connector, or choose STM32L0 cat. 3, 64 KiB / "
              "CHESTER-Z (stm32l0-cat3-64k / chester-z) as the chip.");
    EXPECT_NE(result.error().detail.find("found stm32l0-cat3-64k / chester-z"), std::string::npos);
}

TEST_F(Stm32Workflow, ChesterZFlashesItsChip) {
    auto ctx = context("chester-z", "stm32");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x08000000, 1024}}), {});
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->name, "CHESTER-Z");
}

TEST(Stm32TargetOfChip, SharedDevIdPrefersTheSelectedTargetElseNone) {
    const auto* profile = hwio::device::ProfileRegistry::find("stm32");
    ASSERT_NE(profile, nullptr);
    const auto* chesterZ = hwio::device::findTarget(*profile, "chester-z");
    const auto* cat3 = hwio::device::findTarget(*profile, "stm32l0-cat3-64k");
    const auto* cat5 = hwio::device::findTarget(*profile, "stm32l0-cat5-192k");
    ASSERT_NE(chesterZ, nullptr);
    ASSERT_NE(cat3, nullptr);
    ASSERT_NE(cat5, nullptr);
    const ChipInfo die = stm32Chip(0x417, 64);
    EXPECT_EQ(hwio::device::detail::targetOfChip(*profile, die), nullptr);
    EXPECT_EQ(hwio::device::detail::targetOfChip(*profile, die, chesterZ), chesterZ);
    EXPECT_EQ(hwio::device::detail::targetOfChip(*profile, die, cat3), cat3);
    EXPECT_EQ(hwio::device::detail::targetOfChip(*profile, die, cat5), nullptr);
    EXPECT_EQ(hwio::device::detail::targetOfChip(*profile, stm32Chip(0x447, 192), chesterZ), cat5);
}

TEST_F(Stm32Workflow, UnknownChip) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x123, 0)));
    auto ctx = s1();
    const auto result = hwio::device::detail::runErase(ctx, hwio::device::EraseScope::All);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongChip);
    EXPECT_EQ(result.error().message,
              "The connected chip is an unknown chip (ID 0x123), not the selected STM32L0 cat. 3, "
              "64 KiB.");
    EXPECT_EQ(result.error().suggestion, "Check that the cable is on the right connector.");
}

// Phase 0 P0.3: F_SIZE not readable while running -> read again after the halt.
TEST_F(Stm32Workflow, SizeIsCheckedAgainAfterTheHalt) {
    EXPECT_CALL(programmer(), identify())
        .WillOnce(Return(stm32Chip(0x417, 0)))
        .WillOnce(Return(stm32Chip(0x417, 32)));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = s1();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x08000000, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongChip);
    const auto* found = hwio::device::detail::curatedPartOf(ctx.foundChip.value_or(ChipInfo{}));
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->id, "stm32l0-cat3-32k");
}

TEST_F(Stm32Workflow, ProtectedChipNamesTheUnlockCommand) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64, 1, 0xFF4400BB)));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    EXPECT_CALL(programmer(), eraseAll()).Times(0);
    auto ctx = s1();
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x08000000, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetProtected);
    EXPECT_EQ(result.error().message,
              "The chip is read-out protected (RDP level 1). Unlocking erases the whole chip, "
              "including its data EEPROM.");
    EXPECT_EQ(result.error().suggestion,
              "Unlock the chip (this erases it): `hwio stm32 unlock --chip stm32l0-cat3-64k`.");
}

TEST_F(Stm32Workflow, Level2IsPermanentEvenForUnlock) {
    EXPECT_CALL(programmer(), identify()).WillRepeatedly(Return(stm32Chip(0x417, 64, 2, 0x3300CC)));
    EXPECT_CALL(programmer(), programRdpLevel0(_)).Times(0);
    auto ctx = s1();
    const auto flashed = hwio::device::detail::runFlash(ctx, image({{0x08000000, 16}}), {});
    ASSERT_FALSE(flashed);
    EXPECT_EQ(flashed.error().code, ErrorCode::TargetPermanentlyProtected);
    const auto unlocked = hwio::device::detail::runUnlock(ctx, [] { return Status{}; });
    ASSERT_FALSE(unlocked);
    EXPECT_EQ(unlocked.error().code, ErrorCode::TargetPermanentlyProtected);
}

TEST_F(Stm32Workflow, EraseIsTheMassEraseEvenForCodeScope) {
    EXPECT_CALL(programmer(), eraseCode(_, _, _)).Times(0);
    EXPECT_CALL(programmer(), eraseAll());
    auto ctx = s1();
    ASSERT_TRUE(hwio::device::detail::runErase(ctx, hwio::device::EraseScope::Code));
}

TEST_F(Stm32Workflow, RecoverIsNotForStm32) {
    EXPECT_CALL(programmer(), recover(_)).Times(0);
    auto ctx = s1();
    const auto result = hwio::device::detail::runRecover(ctx, {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::UsageInvalidArgument);
}

TEST_F(Stm32Workflow, UnlockReconnectsAndChecksLevel0) {
    int reconnects = 0;
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64, 1, 0xFF4400BB)));
        EXPECT_CALL(programmer(), programRdpLevel0(_));
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64, 0)));
    }
    auto ctx = s1();
    const auto result = hwio::device::detail::runUnlock(ctx, [&] {
        ++reconnects;
        return Status{};
    });
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->rdpLevel, 0);
    EXPECT_EQ(result->name, "STM32L0 cat. 3, 64 KiB");
    EXPECT_EQ(reconnects, 1);
}

// ADR-0353 (Phase 0: the regression left 0x015500AA).
TEST_F(Stm32Workflow, UnlockRewritesANonCanonicalWordOnce) {
    {
        InSequence order;
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64, 1, 0xFF4400BB)));
        EXPECT_CALL(programmer(), programRdpLevel0(_));
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 0, 0, 0x015500AA)));
        EXPECT_CALL(programmer(), programRdpLevel0(_));
        EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64, 0)));
    }
    auto ctx = s1();
    const auto result = hwio::device::detail::runUnlock(ctx, [] { return Status{}; });
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->optionWord, 0xFF5500AAU);
}

TEST_F(Stm32Workflow, UnlockOfAnUnprotectedChipDoesNothing) {
    EXPECT_CALL(programmer(), programRdpLevel0(_)).Times(0);
    auto ctx = s1();
    ASSERT_TRUE(hwio::device::detail::runUnlock(ctx, [] { return Status{}; }));
}

TEST_F(Stm32Workflow, UnlockFailsWhenTheChipStaysProtected) {
    EXPECT_CALL(programmer(), identify())
        .WillOnce(Return(stm32Chip(0x417, 64, 1, 0xFF4400BB)))
        .WillOnce(Return(stm32Chip(0x417, 64, 1, 0xFF4400BB)));
    auto ctx = s1();
    const auto result = hwio::device::detail::runUnlock(ctx, [] { return Status{}; });
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetUnlockFailed);
}

TEST_F(Stm32Workflow, UnlockFailsWhenTheChipDoesNotComeBack) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(stm32Chip(0x417, 64, 1, 0xFF4400BB)));
    auto ctx = s1();
    const auto result = hwio::device::detail::runUnlock(
        ctx, [] { return Status{std::unexpected(hwio::makeError(ErrorCode::Timeout, "60 s"))}; });
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetUnlockFailed);
}

TEST(OperationKinds, UnlockPhasesAndId) {
    EXPECT_EQ(hwio::device::operationKindId(OperationKind::Unlock), "unlock");
    const auto same = hwio::device::plannedPhases(OperationKind::Unlock, false);
    ASSERT_EQ(same.size(), 2U);
    EXPECT_EQ(same[1], ProgramPhase::Unlocking);
    EXPECT_EQ(hwio::device::plannedPhases(OperationKind::Unlock, true).front(),
              ProgramPhase::SwitchingTarget);
}

// ---- plan 0057: generic Nordic chips (family targets, the identified part) ---------------------

ChipInfo nordicChip(std::uint32_t part, std::string_view family) {
    return ChipInfo{
        .part = part, .variant = 0x41414230, .protectedChip = false, .name = {}, .family = family};
}

// D3: a part of the target's own family that the profile does not list.
TEST_F(Workflow, UnknownPartOfTheRightFamily) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(nordicChip(0x52832, "nRF52")));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    auto ctx = context("nrf52", "nrf");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetUnknownPart);
    EXPECT_EQ(result.error().message, "The chip reports part 0x52832, which this version of "
                                      "HARDWARIO Monitor does not know.");
    EXPECT_EQ(result.error().cause, "The chip is newer than this version of HARDWARIO Monitor.");
    EXPECT_EQ(result.error().suggestion,
              "Update HARDWARIO Monitor, or report the part number to HARDWARIO.");
    EXPECT_EQ(result.error().detail, "nRF52 FICR part 0x52832 variant 0x41414230");
    EXPECT_EQ(ctx.part, nullptr);
}

// Another family stays target.wrong_family; the family display name is the target's.
TEST_F(Workflow, WrongFamilyOnANordicFamilyTarget) {
    EXPECT_CALL(programmer(), identify()).WillOnce(Return(nordicChip(0x9120, "nRF91")));
    auto ctx = context("nrf52", "nrf");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x0, 16}}), {});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::TargetWrongFamily);
    EXPECT_EQ(result.error().message, "Expected the nRF52 MCU (nRF52840) but found nRF9151.");
}

// The exact part's J-Link name, and its flash for the erase (a 1 MiB fill would run past a
// 512 KiB chip).
TEST_F(Workflow, FamilyTargetUsesTheIdentifiedPart) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(nordicChip(0x52833, "nRF52")));
    EXPECT_CALL(programmer(),
                eraseCode(hwio::firmware::AddressRange{.start = 0, .end = 0x80000}, _, _));
    auto ctx = context("nrf52", "nrf");
    const auto erased = hwio::device::detail::runErase(ctx, EraseScope::Code);
    ASSERT_TRUE(erased) << erased.error().detail;
    EXPECT_EQ(erased->name, "nRF52833");
    ASSERT_NE(ctx.part, nullptr);
    EXPECT_EQ(ctx.part->part, 0x52833U);
    EXPECT_EQ(connectedAs(), (std::vector<std::string>{"nRF52833_xxAA"}));
    EXPECT_EQ(ctx.connectedDevice, "nRF52833_xxAA");
}

// The image is checked against the family's flash first, then against the found part's.
TEST_F(Workflow, ImageLargerThanThePartsFlash) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(nordicChip(0x52833, "nRF52")));
    EXPECT_CALL(programmer(), program(_, _, _)).Times(0);
    EXPECT_CALL(programmer(), reset(_)).Times(0);
    auto ctx = context("nrf52", "nrf");
    const auto result =
        hwio::device::detail::runFlash(ctx, image({{0x0, 16}, {0x95FF0, 16}}), FlashOptions{});
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::FirmwareOutOfRange);
    EXPECT_EQ(result.error().message, "The image needs 600 KiB but the nRF52833 has 512 KiB of "
                                      "flash.");
    EXPECT_EQ(result.error().suggestion, "Check that the firmware is built for the nRF52833.");
    EXPECT_EQ(result.error().detail,
              "image code ends at 0x00096000; nRF52833 flash 0x00000000-0x00080000");
    // A whole MiB is named in MiB.
    const auto mib = hwio::device::detail::checkImageFitsPart(
        *ctx.target, hwio::device::findPart(*ctx.target, 0x52833), image({{0xFFFF0, 16}}));
    ASSERT_FALSE(mib);
    EXPECT_EQ(mib.error().message, "The image needs 1 MiB but the nRF52833 has 512 KiB of flash.");
    // UICR records do not count; an image inside the part's flash fits.
    EXPECT_TRUE(hwio::device::detail::checkImageFitsPart(
        *ctx.target, hwio::device::findPart(*ctx.target, 0x52833),
        image({{0x7FFF0, 16}, {0x10001000, 4}})));
    // The nRF52840 (the target's own flash) is checked by planImage() alone.
    EXPECT_TRUE(hwio::device::detail::checkImageFitsPart(
        *ctx.target, hwio::device::findPart(*ctx.target, 0x52840), image({{0xFFFF0, 16}})));
}

TEST_F(Workflow, FlashOnASmallerPartWithinItsFlash) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(nordicChip(0x52810, "nRF52")));
    EXPECT_CALL(programmer(), program(_, _, _));
    auto ctx = context("nrf52", "nrf");
    const auto result = hwio::device::detail::runFlash(ctx, image({{0x2FFF0, 16}}), FlashOptions{});
    ASSERT_TRUE(result) << result.error().detail;
    EXPECT_EQ(result->name, "nRF52810");
}

// A memory write is checked again with the found part's RAM (nRF52833: 128 KiB).
TEST_F(Workflow, MemoryWriteUsesThePartsRam) {
    ON_CALL(programmer(), identify()).WillByDefault(Return(nordicChip(0x52833, "nRF52")));
    EXPECT_CALL(programmer(), writeMemory(_, _, _)).Times(0);
    auto ctx = context("nrf52", "nrf");
    const std::vector<std::byte> data(4);
    const Status written = hwio::device::detail::runWriteMemory(ctx, 0x20030000, data,
                                                                hwio::jlink::AccessWidth::Bits32);
    ASSERT_FALSE(written);
    EXPECT_EQ(written.error().code, ErrorCode::TargetAddressOutOfRange);
}

// CHESTER is unchanged: the erase covers the target's flash, the part has no memory of its own.
TEST_F(Workflow, ChesterEraseKeepsTheTargetsFlash) {
    EXPECT_CALL(programmer(),
                eraseCode(hwio::firmware::AddressRange{.start = 0, .end = 0x100000}, _, _));
    auto ctx = context();
    ASSERT_TRUE(hwio::device::detail::runErase(ctx, EraseScope::Code));
    ASSERT_NE(ctx.part, nullptr);
    EXPECT_EQ(ctx.part->part, 0x52840U);
    EXPECT_TRUE(connectedAs().empty());
}

} // namespace

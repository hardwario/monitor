// Plan 0058 A1 / A2 (ADR-0406): the STM32WL family of the STM32 framework - identification, the
// L4-style option-byte sequence (FLASH_OPTR, CR.OPTSTRT, CR.OBL_LAUNCH) and the RDP level 2 guard
// of both option-byte methods - on a mocked IJLinkApi with a small STM32WL register model. The
// register model follows plan 0058 F19-F23 (unverified on hardware until Phase 0 P0.1 / P0.4).

#include "fake_clock.h"
#include "hwio/core/error.h"
#include "hwio/hw/jlink/jlink_api.h"
#include "hwio/hw/jlink/jlink_probe.h"
#include "hwio/hw/jlink/programmer.h"
#include "mock_jlink_api.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <expected>
#include <map>
#include <stop_token>
#include <string>
#include <utility>
#include <vector>

namespace {

using hwio::ErrorCode;
using hwio::jlink::JLinkProbe;
using hwio::jlink::JLinkProgrammer;
using hwio::jlink::ProgrammerConfig;
using hwio::jlink::Stm32OptionMethod;
using hwio::jlink::Stm32Protection;
using hwio::jlink::test::FakeClock;
using hwio::jlink::test::MockJLinkApi;
using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

// The STM32WL data of the device profile (libs/device/src/profiles/stm32_parts.h).
constexpr Stm32Protection wl{
    .family = "STM32WL",
    .idcodeAddress = 0xE0042000,
    .flashSizeAddress = 0x1FFF75E0,
    .flashInterface = 0x58004000,
    .pecrOffset = 0x14,
    .peKeyOffset = 0x08,
    .optKeyOffset = 0x0C,
    .srOffset = 0x10,
    .optrOffset = 0x20,
    .peKeys = {0x45670123, 0xCDEF89AB},
    .optKeys = {0x08192A3B, 0x4C5D6E7F},
    .peLockMask = 1U << 31U,
    .optLockMask = 1U << 30U,
    .oblLaunchMask = 1U << 27U,
    .busyMask = 1U << 16U,
    .errorMask = 0x0000C3FA,
    .optionErrorMask = 1U << 15U,
    .optionBytes = 0,
    .dataEepromArea = {},
    .method = Stm32OptionMethod::OptrRegister,
    .optStartMask = 1U << 17U,
    .erasedValue = 0xFF,
    .unlockVerified = false,
};

// The STM32L0 data (as in stm32_programmer_test.cpp) for the level 2 guard of the option word.
constexpr Stm32Protection l0{
    .family = "STM32L0",
    .idcodeAddress = 0x40015800,
    .flashSizeAddress = 0x1FF8007C,
    .flashInterface = 0x40022000,
    .pecrOffset = 0x04,
    .peKeyOffset = 0x0C,
    .optKeyOffset = 0x14,
    .srOffset = 0x18,
    .optrOffset = 0x1C,
    .peKeys = {0x89ABCDEF, 0x02030405},
    .optKeys = {0xFBEAD9C8, 0x24252627},
    .peLockMask = 1U << 0U,
    .optLockMask = 1U << 2U,
    .oblLaunchMask = 1U << 18U,
    .busyMask = 1U << 0U,
    .errorMask = 0x00032F00,
    .optionErrorMask = 1U << 11U,
    .optionBytes = 0x1FF80000,
    .dataEepromArea = {.start = 0x08080000, .end = 0x08082000},
};

constexpr std::uint32_t idcode = 0xE0042000;
constexpr std::uint32_t fsize = 0x1FFF75E0;
constexpr std::uint32_t keyr = 0x58004008;
constexpr std::uint32_t optkeyr = 0x5800400C;
constexpr std::uint32_t sr = 0x58004010;
constexpr std::uint32_t cr = 0x58004014;
constexpr std::uint32_t optr = 0x58004020;
constexpr std::uint32_t lockBits = 0xC0000000; // CR.LOCK | CR.OPTLOCK
constexpr std::uint32_t optStart = 1U << 17U;
constexpr std::uint32_t oblLaunch = 1U << 27U;

class Stm32WlProgrammer : public ::testing::Test {
protected:
    Stm32WlProgrammer() {
        // A STICKER (STM32WLE5CC) at RDP level 1.
        m_regs = {{idcode, 0x10016497},
                  {fsize, 0xFFFF0100},
                  {cr, lockBits},
                  {sr, 0x00000000},
                  {optr, 0x3FFFF0BB}};
        ON_CALL(m_api, has(_)).WillByDefault(Return(true));
        ON_CALL(m_api, halt()).WillByDefault(Return(0));
        ON_CALL(m_api, readU32(_))
            .WillByDefault([this](std::uint32_t address) -> std::expected<std::uint32_t, int> {
                const auto it = m_regs.find(address);
                if (it == m_regs.end()) {
                    return std::unexpected(-1);
                }
                return it->second;
            });
        ON_CALL(m_api, writeU32(_, _))
            .WillByDefault([this](std::uint32_t address, std::uint32_t v) {
                m_writes.emplace_back(address, v);
                if (address == keyr) {
                    m_keys.push_back(v);
                    if (m_keys == std::vector<std::uint32_t>{wl.peKeys[0], wl.peKeys[1]}) {
                        m_regs[cr] &= ~(1U << 31U);
                    }
                } else if (address == optkeyr && (m_regs[cr] & (1U << 31U)) == 0) {
                    m_optKeys.push_back(v);
                    if (m_optKeys == std::vector<std::uint32_t>{wl.optKeys[0], wl.optKeys[1]}) {
                        m_regs[cr] &= ~(1U << 30U);
                    }
                } else if (address == optr) {
                    if ((m_regs[cr] & (1U << 30U)) != 0) {
                        return 0; // OPTLOCK: ignored
                    }
                    m_regs[optr] = v;
                } else if (address == sr) {
                    m_regs[sr] &= ~v;
                } else if (address == cr) {
                    m_regs[cr] = v;
                    if ((v & oblLaunch) != 0) {
                        return m_failLaunch ? -1 : 0;
                    }
                }
                return 0;
            });
    }

    JLinkProgrammer& programmer() { return m_programmer; }
    NiceMock<MockJLinkApi>& api() { return m_api; }
    std::map<std::uint32_t, std::uint32_t>& regs() { return m_regs; }
    [[nodiscard]] const std::vector<std::pair<std::uint32_t, std::uint32_t>>& writes() const {
        return m_writes;
    }
    void failLaunch() { m_failLaunch = true; }

private:
    std::map<std::uint32_t, std::uint32_t> m_regs;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> m_writes;
    std::vector<std::uint32_t> m_keys;
    std::vector<std::uint32_t> m_optKeys;
    bool m_failLaunch = false;
    NiceMock<MockJLinkApi> m_api;
    FakeClock m_clock;
    JLinkProbe m_probe{m_api, m_clock};
    JLinkProgrammer m_programmer{m_api, m_probe, m_clock,
                                 ProgrammerConfig{.families = {}, .timing = {}, .stm32 = wl}};
};

TEST_F(Stm32WlProgrammer, IdentifiesDevIdSizeAndRdpLevel) {
    const auto chip = programmer().identify();
    ASSERT_TRUE(chip) << chip.error().detail;
    EXPECT_EQ(chip->family, "STM32WL");
    EXPECT_EQ(chip->devId, 0x497);
    EXPECT_EQ(chip->revId, 0x1001);
    EXPECT_EQ(chip->flashSizeKib, 256);
    EXPECT_EQ(chip->rdpLevel, 1);
    EXPECT_TRUE(chip->protectedChip);
    EXPECT_EQ(chip->optionWord, 0U) << "STM32WL has no RDP option word";
    regs()[optr] = 0x3FFFF0AA;
    EXPECT_EQ(programmer().identify()->rdpLevel, 0);
    regs()[optr] = 0x3FFFF0CC;
    EXPECT_EQ(programmer().identify()->rdpLevel, 2);
    regs()[sr] = 1U << 15U; // OPTVERR
    EXPECT_TRUE(programmer().identify()->optionError);
}

TEST_F(Stm32WlProgrammer, IdentifyReadsNoAddressZero) {
    EXPECT_CALL(api(), readU32(_)).Times(::testing::AnyNumber());
    EXPECT_CALL(api(), readU32(0U)).Times(0);
    EXPECT_CALL(api(), writeU32(_, _)).Times(0);
    ASSERT_TRUE(programmer().identify());
}

// Plan 0058 U2: unlock CR, unlock the options, OPTR with RDP 0xAA (other bits kept), OPTSTRT,
// wait BSY, OBL_LAUNCH.
TEST_F(Stm32WlProgrammer, ProgramRdpLevel0Sequence) {
    ASSERT_TRUE(programmer().programRdpLevel0({}));
    const std::vector<std::pair<std::uint32_t, std::uint32_t>> expected{
        {sr, 0x0000C3FA},      {keyr, 0x45670123},    {keyr, 0xCDEF89AB},
        {optkeyr, 0x08192A3B}, {optkeyr, 0x4C5D6E7F}, {optr, 0x3FFFF0AA},
        {cr, optStart},        {cr, oblLaunch}, // OPTSTRT is never written twice
    };
    EXPECT_EQ(writes(), expected);
    EXPECT_EQ(regs()[optr], 0x3FFFF0AAU);
}

TEST_F(Stm32WlProgrammer, OtherOptionBitsAreKept) {
    regs()[optr] = 0x2A5A61BB;
    ASSERT_TRUE(programmer().programRdpLevel0({}));
    EXPECT_EQ(regs()[optr], 0x2A5A61AAU);
}

// ADR-0276 / ADR-0406: no write ever puts 0xCC into the RDP byte of FLASH_OPTR.
TEST_F(Stm32WlProgrammer, NeverWritesLevel2) {
    regs()[optr] = 0x3FFFF0CC;
    ASSERT_TRUE(programmer().programRdpLevel0({}));
    for (const auto& [address, value] : writes()) {
        if (address == optr) {
            EXPECT_EQ(value & 0xFFU, 0xAAU);
        }
    }
}

TEST_F(Stm32WlProgrammer, StillLockedFails) {
    ON_CALL(api(), writeU32(keyr, _)).WillByDefault(Return(0)); // keys ignored
    const auto status = programmer().programRdpLevel0({});
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::TargetUnlockFailed);
    for (const auto& [address, value] : writes()) {
        EXPECT_NE(address, optr) << "FLASH_OPTR must not be written while locked";
        EXPECT_NE(address, cr) << "OPTSTRT / OBL_LAUNCH must not be set while locked";
    }
}

TEST_F(Stm32WlProgrammer, BusyThatNeverClearsTimesOut) {
    regs()[sr] = 1U << 16U; // BSY stays set
    ON_CALL(api(), writeU32(sr, _)).WillByDefault(Return(0));
    const auto status = programmer().programRdpLevel0({});
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::TargetUnlockFailed);
    EXPECT_NE(status.error().detail.find("BSY"), std::string::npos);
    for (const auto& [address, value] : writes()) {
        if (address == cr) {
            EXPECT_EQ(value & oblLaunch, 0U) << "no option-byte reload after a timeout";
        }
    }
}

TEST_F(Stm32WlProgrammer, AFailedReloadWriteIsExpected) {
    failLaunch(); // the chip resets during the CR write
    EXPECT_TRUE(programmer().programRdpLevel0({}));
}

TEST_F(Stm32WlProgrammer, CancelledBeforeItStarts) {
    std::stop_source stop;
    stop.request_stop();
    EXPECT_CALL(api(), writeU32(_, _)).Times(0);
    const auto status = programmer().programRdpLevel0(stop.get_token());
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error().code, ErrorCode::Cancelled);
}

// The RDP level 2 guard of both option-byte methods: a 32-bit memory write through the M6 path is
// refused by the device layer (writeDenied); the programmer itself never writes 0xCC through its
// own option-byte paths, which use writeStm32(). The guard is checked through
// stm32WritesRdpLevel2().
TEST(Stm32RdpGuard, CoversTheOptionWordAndTheOptrRegister) {
    using hwio::jlink::stm32WritesRdpLevel2;
    // STM32L0: the RDP option word.
    EXPECT_TRUE(stm32WritesRdpLevel2(l0, 0x1FF80000, 0xFF3300CC));
    EXPECT_FALSE(stm32WritesRdpLevel2(l0, 0x1FF80000, 0xFF5500AA));
    EXPECT_FALSE(stm32WritesRdpLevel2(l0, 0x1FF80000, 0xFF4400BB));
    // STM32WL: FLASH_OPTR.
    EXPECT_TRUE(stm32WritesRdpLevel2(wl, optr, 0x3FFFF0CC));
    EXPECT_FALSE(stm32WritesRdpLevel2(wl, optr, 0x3FFFF0AA));
    // Other registers may hold 0xCC in their low byte.
    EXPECT_FALSE(stm32WritesRdpLevel2(wl, sr, 0x000000CC));
    EXPECT_FALSE(stm32WritesRdpLevel2(wl, 0, 0x000000CC)) << "address 0 is not an option word";
}

} // namespace

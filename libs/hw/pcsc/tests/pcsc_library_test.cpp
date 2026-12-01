// PC/SC error mapping, reader quirks and loading a library that is not PC/SC (plan 0041 step 2).

#include "hwio/core/error.h"
#include "hwio/hw/pcsc/pcsc_library.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/types.h"

#include <gtest/gtest.h>

#include <filesystem>

namespace hwio::hw::pcsc {
namespace {

TEST(PcscErrors, MapsTheCodesUsersSee) {
    EXPECT_EQ(errorFromScard(0x8010001D, "x").code, ErrorCode::DependencyPcscNotFound);
    EXPECT_EQ(errorFromScard(0x8010001E, "x").code, ErrorCode::DependencyPcscNotFound);
    EXPECT_EQ(errorFromScard(0x8010002E, "x").code, ErrorCode::NfcNoReader);
    EXPECT_EQ(errorFromScard(0x8010000C, "x").code, ErrorCode::NfcNoTag);
    EXPECT_EQ(errorFromScard(0x80100069, "x").code, ErrorCode::NfcTagLost);
    EXPECT_EQ(errorFromScard(0x8010000B, "x").code, ErrorCode::NfcReaderInUse);
    EXPECT_EQ(errorFromScard(0x80100002, "x").code, ErrorCode::Cancelled);
    EXPECT_EQ(errorFromScard(0x8010000A, "x").code, ErrorCode::Timeout);
    const Error other = errorFromScard(0x80100001, "SCardTransmit");
    EXPECT_EQ(other.code, ErrorCode::NfcReaderFailed);
    EXPECT_EQ(other.detail, "SCardTransmit failed: PC/SC error 0x80100001");
}

TEST(ReaderQuirks, Acr1552IsVerifiedStandard) {
    const ReaderQuirks acr =
        quirksFor("ACS ACR1552 1S CL Reader [ACR1552 1S CL Reader PICC] 00 00");
    EXPECT_EQ(acr.id, QuirkId::Standard);
    EXPECT_EQ(acr.namePrefix, "ACS ACR1552");
    EXPECT_TRUE(acr.verified);
    EXPECT_EQ(acr.fieldRecovery, FieldRecovery::RfDataObjects);
    const ReaderQuirks other = quirksFor("Some Reader 0");
    EXPECT_EQ(other.id, QuirkId::Standard);
    EXPECT_TRUE(other.namePrefix.empty());
    EXPECT_FALSE(other.verified);
    EXPECT_EQ(quirkIdText(QuirkId::Standard), "standard");
}

// Plan 0041 addition 2026-11-24 (ADR-0412): RF off/on only on readers verified for it; the
// ACR1581 (RF off/on loses the tag until re-plugged) and unknown readers ask the user (N-1 c,
// N-2 c); the ACR1581 is not listed as tested before its HIL run (N-5).
TEST(ReaderQuirks, RfOffOnOnlyOnVerifiedReaders) {
    const ReaderQuirks acr1581 =
        quirksFor("ACS ACR1581 1S Dual Reader [ACR1581 1S Dual Reader PICC] 00 00");
    EXPECT_EQ(acr1581.namePrefix, "ACS ACR1581");
    EXPECT_EQ(acr1581.id, QuirkId::Standard);
    EXPECT_EQ(acr1581.fieldRecovery, FieldRecovery::AskUser);
    EXPECT_FALSE(acr1581.verified);
    EXPECT_EQ(quirksFor("Generic Smart Card Reader 00 00").fieldRecovery, FieldRecovery::AskUser);
    for (const ReaderQuirks& entry : knownReaderQuirks()) {
        if (entry.fieldRecovery == FieldRecovery::RfDataObjects) {
            EXPECT_TRUE(entry.verified) << entry.namePrefix;
        }
    }
    EXPECT_EQ(fieldRecoveryText(FieldRecovery::RfDataObjects), "rf-off-on");
    EXPECT_EQ(fieldRecoveryText(FieldRecovery::AskUser), "ask-user");
}

TEST(PcscLibrary, MissingLibraryIsADependencyError) {
    auto library = PcscLibrary::load(std::filesystem::path("/nonexistent/libpcsclite.so.1"));
    ASSERT_FALSE(library);
    EXPECT_EQ(library.error().code, ErrorCode::DependencyPcscNotFound);
}

} // namespace
} // namespace hwio::hw::pcsc

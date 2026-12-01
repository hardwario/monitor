// Iso15693Link on a GMock IPcscApi with the exact APDUs and responses of the ACR1552 feasibility
// record (plan 0041, Design -> PC/SC adapter).

#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/iso15693_link.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"
#include "mock_pcsc_api.h"

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::hw::pcsc {
namespace {

using test::bytesOf;
using test::MockPcscApi;
using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;

class Iso15693LinkTest : public ::testing::Test {
protected:
    void SetUp() override {
        ON_CALL(m_api, connect(_, _)).WillByDefault([this](Context&, std::string_view) {
            ++m_connects;
            return Result<Card>(Card(m_api, 7, 2));
        });
        ON_CALL(m_api, transmit(_, _, _))
            .WillByDefault([this](Card&, std::span<const std::byte> apdu,
                                  std::span<std::byte> out) -> Result<std::size_t> {
                m_sent.emplace_back(apdu.begin(), apdu.end());
                const auto it = m_responses.find(std::vector<std::byte>(apdu.begin(), apdu.end()));
                const std::vector<std::byte> response =
                    it != m_responses.end() ? it->second : bytesOf("6A 81");
                std::ranges::copy(response, out.begin());
                return response.size();
            });
        ON_CALL(m_api, disconnect(_, _)).WillByDefault([this](Card& card, Disposition d) {
            m_dispositions.push_back(d);
            card.release();
        });
        respond("FF C2 00 00 02 81 00", "C0 03 00 90 00 90 00");
        respond("FF C2 00 02 04 8F 02 02 00", "C0 03 00 90 00 8F 02 90 00 90 00");
        respond("FF C2 00 00 02 83 00", "C0 03 00 90 00 90 00");
        respond("FF C2 00 00 02 84 00", "C0 03 00 90 00 90 00");
        respond("FF C2 00 00 02 82 00", "C0 03 00 90 00 90 00");
        respond("FF CA 00 00 00", "D5 DE 5F 92 67 25 02 E0 90 00");
        respond("FF C2 00 01 06 95 04 02 AD 02 02",
                "C0 03 00 90 00 92 01 00 96 02 00 00 97 02 00 0C 90 00");
    }

    void respond(const char* apdu, const char* response) {
        m_responses[bytesOf(apdu)] = bytesOf(response);
    }

    NiceMock<MockPcscApi>& api() { return m_api; }
    Context& context() { return m_context; }
    std::map<std::vector<std::byte>, std::vector<std::byte>>& responses() { return m_responses; }
    std::vector<std::vector<std::byte>>& sent() { return m_sent; }
    std::vector<Disposition>& dispositions() { return m_dispositions; }
    std::vector<std::chrono::milliseconds>& sleeps() { return m_sleeps; }
    int& connects() { return m_connects; }
    Iso15693Link::Sleeper& sleeper() { return m_sleeper; }

private:
    NiceMock<MockPcscApi> m_api;
    Context m_context{m_api, 1};
    std::map<std::vector<std::byte>, std::vector<std::byte>> m_responses;
    std::vector<std::vector<std::byte>> m_sent;
    std::vector<Disposition> m_dispositions;
    std::vector<std::chrono::milliseconds> m_sleeps;
    int m_connects = 0;
    Iso15693Link::Sleeper m_sleeper = [this](std::chrono::milliseconds d) {
        m_sleeps.push_back(d);
    };
};

TEST_F(Iso15693LinkTest, OpenStartsTheTransparentSession) {
    Iso15693Link link(api(), context(), "ACS ACR1552 1S CL Reader PICC", sleeper());
    ASSERT_TRUE(link.open());
    ASSERT_EQ(sent().size(), 2U);
    EXPECT_EQ(sent()[0], bytesOf("FF C2 00 00 02 81 00"));
    EXPECT_EQ(sent()[1], bytesOf("FF C2 00 02 04 8F 02 02 00"));
    EXPECT_EQ(link.quirks().id, QuirkId::Standard);
}

TEST_F(Iso15693LinkTest, TransceiveParsesTheResponseObject) {
    Iso15693Link link(api(), context(), "reader", sleeper());
    ASSERT_TRUE(link.open());
    auto response = link.transceive(bytesOf("02 AD 02 02"), std::chrono::milliseconds(100));
    ASSERT_TRUE(response) << response.error().detail;
    EXPECT_EQ(*response, bytesOf("00 0C"));
    EXPECT_EQ(sent().back(), bytesOf("FF C2 00 01 06 95 04 02 AD 02 02"));
}

TEST_F(Iso15693LinkTest, MissingTagAnswerIsTagLost) {
    respond("FF C2 00 01 06 95 04 02 AD 0D 02", "C0 03 01 64 01 90 00");
    Iso15693Link link(api(), context(), "reader", sleeper());
    ASSERT_TRUE(link.open());
    auto response = link.transceive(bytesOf("02 AD 02 0D"), std::chrono::milliseconds(100));
    ASSERT_FALSE(response);
    EXPECT_EQ(response.error().code, ErrorCode::NfcTagLost);
}

TEST_F(Iso15693LinkTest, LongFramesUseExtendedLengths) {
    std::vector<std::byte> frame(260, std::byte{0x55});
    frame[0] = std::byte{0x02};
    Iso15693Link link(api(), context(), "reader", sleeper());
    ASSERT_TRUE(link.open());
    // The fake has no answer for this frame: only the APDU that was sent matters.
    [[maybe_unused]] const auto ignored = link.transceive(frame, std::chrono::milliseconds(100));
    const std::vector<std::byte>& apdu = sent().back();
    ASSERT_EQ(apdu.size(), 7U + 4U + 260U + 2U);
    EXPECT_EQ(std::vector<std::byte>(apdu.begin(), apdu.begin() + 11),
              bytesOf("FF C2 00 01 00 01 08 95 82 01 04"));
}

TEST_F(Iso15693LinkTest, UnsupportedReaderIsReported) {
    responses().erase(bytesOf("FF C2 00 00 02 81 00"));
    Iso15693Link link(api(), context(), "reader", sleeper());
    auto opened = link.open();
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().code, ErrorCode::NfcReaderUnsupported);
    EXPECT_FALSE(link.isOpen());
}

constexpr const char* acr1552 = "ACS ACR1552 1S CL Reader PICC";

TEST_F(Iso15693LinkTest, CycleFieldUsesRfOffAndOn) {
    Iso15693Link link(api(), context(), acr1552, sleeper());
    EXPECT_EQ(link.fieldRecovery(), FieldRecovery::RfDataObjects);
    ASSERT_TRUE(link.open());
    ASSERT_TRUE(link.cycleField(std::chrono::milliseconds(300), std::chrono::milliseconds(0)));
    ASSERT_GE(sent().size(), 4U);
    EXPECT_EQ(sent()[sent().size() - 2], bytesOf("FF C2 00 00 02 83 00"));
    EXPECT_EQ(sent().back(), bytesOf("FF C2 00 00 02 84 00"));
    EXPECT_EQ(sleeps(), (std::vector{std::chrono::milliseconds(300)}));
    EXPECT_EQ(connects(), 1);
}

TEST_F(Iso15693LinkTest, CycleFieldFallsBackToUnpowerAndReconnect) {
    responses().erase(bytesOf("FF C2 00 00 02 83 00"));
    Iso15693Link link(api(), context(), acr1552, sleeper());
    ASSERT_TRUE(link.open());
    ASSERT_TRUE(link.cycleField(std::chrono::milliseconds(300), std::chrono::milliseconds(0)));
    EXPECT_EQ(connects(), 2);
    ASSERT_FALSE(dispositions().empty());
    EXPECT_EQ(dispositions().front(), Disposition::Unpower);
    EXPECT_TRUE(link.isOpen());
}

// ADR-0412: an unknown reader never gets RF off/on or an unpower; it waits for the user to lift
// the STICKER (absent, then present) and connects again.
TEST_F(Iso15693LinkTest, UnknownReaderAsksTheUserInsteadOfRfOffOn) {
    std::vector<std::uint32_t> states{state::present | (4U << 16U), state::empty | (5U << 16U),
                                      state::present | (6U << 16U)};
    std::size_t next = 0;
    ON_CALL(api(), waitStatusChange(_, _, _))
        .WillByDefault([&](Context&, std::span<ReaderState> entries, std::chrono::milliseconds) {
            entries[0].eventState = states[std::min(next, states.size() - 1)] | state::changed;
            ++next;
            return Result<StatusChange>(StatusChange::Changed);
        });
    Iso15693Link link(api(), context(), "Some Reader 00 00", sleeper());
    EXPECT_EQ(link.fieldRecovery(), FieldRecovery::AskUser);
    ASSERT_TRUE(link.open());
    ASSERT_TRUE(link.cycleField(std::chrono::milliseconds(300), std::chrono::seconds(5)));
    for (const auto& apdu : sent()) {
        EXPECT_NE(apdu, bytesOf("FF C2 00 00 02 83 00"));
        EXPECT_NE(apdu, bytesOf("FF C2 00 00 02 84 00"));
    }
    EXPECT_EQ(connects(), 2);
    ASSERT_FALSE(dispositions().empty());
    EXPECT_EQ(dispositions().front(), Disposition::Leave);
    EXPECT_TRUE(link.isOpen());
    EXPECT_GE(next, 3U);
}

TEST_F(Iso15693LinkTest, TagIdAndCloseEndTheSession) {
    Iso15693Link link(api(), context(), "reader", sleeper());
    ASSERT_TRUE(link.open());
    auto uid = link.tagId();
    ASSERT_TRUE(uid);
    EXPECT_EQ(tagIdText(*uid), "E0 02 25 67 92 5F DE D5");
    link.close();
    EXPECT_EQ(sent().back(), bytesOf("FF C2 00 00 02 82 00"));
    EXPECT_FALSE(link.isOpen());
}

TEST(DataObjects, ParsesShortAndLongLengths) {
    const std::vector<std::byte> data = bytesOf("C0 03 00 90 00 97 81 02 AA BB");
    auto objects = parseDataObjects(data);
    ASSERT_TRUE(objects);
    ASSERT_EQ(objects->size(), 2U);
    EXPECT_EQ((*objects)[1].tag, std::byte{0x97});
    EXPECT_EQ((*objects)[1].value.size(), 2U);
    EXPECT_FALSE(parseDataObjects(bytesOf("97 05 00")));
    EXPECT_FALSE(parseDataObjects(bytesOf("97")));
}

} // namespace
} // namespace hwio::hw::pcsc

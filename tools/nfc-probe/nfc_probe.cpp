// nfc-probe - a diagnostic tool for NFC readers and STICKERs (plan 0041 step 1; test-only, not
// shipped). It connects to a PC/SC reader, prints the tag UID, starts the transparent ISO 15693
// session and runs the mailbox bootstrap (EH_CTRL, MB_EN, plain get_basic_info), printing every raw
// frame and response. No key is needed and nothing is written to the tag except MB_EN (cleared at
// the end).
//
//   nfc-probe [READER-SUBSTRING]

#include "hwio/hw/pcsc/iso15693_link.h"
#include "hwio/hw/pcsc/pcsc_library.h"
#include "hwio/hw/pcsc/reader_monitor.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "hwio/sticker/proto/messages.h"
#include "hwio/sticker/wire_codec.h"

#include <QCoreApplication>

#include <cstddef>
#include <format>
#include <iostream>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace {

using namespace std::chrono_literals;
namespace pcsc = hwio::hw::pcsc;

std::string hex(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte b : bytes) {
        text += std::format("{}{:02X}", text.empty() ? "" : " ", std::to_integer<unsigned>(b));
    }
    return text;
}

// One frame, retried as the mailbox driver does (6 x 4 ms), printed.
std::vector<std::byte> frame(pcsc::ITagLink& link, std::vector<std::byte> request) {
    for (int attempt = 1; attempt <= 6; ++attempt) {
        auto response = link.transceive(request, 200ms);
        std::cout << std::format("> {}\n< {}\n", hex(request),
                                 response ? hex(*response) : "error: " + response.error().detail);
        if (response && !response->empty() &&
            (std::to_integer<unsigned>((*response)[0]) & 1U) == 0) {
            return *response;
        }
    }
    return {};
}

std::byte b(unsigned v) { return static_cast<std::byte>(v); }

// Prints every reader and returns the first one matching `wanted` (or with a tag), or "".
std::string pickReader(const std::vector<pcsc::ReaderInfo>& readers, const std::string& wanted) {
    std::string reader;
    for (const pcsc::ReaderInfo& info : readers) {
        std::cout << std::format("reader: {}{}  ATR {}\n", info.name,
                                 info.tagPresent ? "  [tag]" : "", hex(info.atr));
        if (reader.empty() &&
            (wanted.empty() ? info.tagPresent : info.name.find(wanted) != std::string::npos)) {
            reader = info.name;
        }
    }
    return reader;
}

// Reads the mailbox message (length, then the message) and prints a BasicInfo reply.
void readReply(pcsc::ITagLink& link) {
    const std::vector<std::byte> length = frame(link, {b(0x02), b(0xAB), b(0x02)});
    if (length.size() <= 1) {
        return;
    }
    const std::vector<std::byte> reply =
        frame(link, {b(0x02), b(0xAC), b(0x02), b(0x00), length[1]});
    if (reply.size() <= 1) {
        return;
    }
    auto response = hwio::sticker::decodePlainFrame(std::span(reply).subspan(1), 1);
    if (!response) {
        return;
    }
    if (const auto* basic = std::get_if<hwio::sticker::proto::BasicInfo>(&response->body)) {
        std::cout << std::format("BasicInfo: serial {}, nonce {}, config {}, fw {}.{}.{}\n",
                                 basic->serialNumber, basic->nonceCounter, basic->configVersion,
                                 basic->fwMajor, basic->fwMinor, basic->fwPatch);
    }
}

// The mailbox bootstrap: EH_CTRL, MB_MODE, MB_EN, a plain get_basic_info and its reply.
void bootstrap(pcsc::ITagLink& link) {
    std::cout << "-- EH_CTRL_Dyn (VCC_ON = 0x08)\n";
    frame(link, {b(0x02), b(0xAD), b(0x02), b(0x02)});
    std::cout << "-- MB_MODE (static)\n";
    frame(link, {b(0x02), b(0xA0), b(0x02), b(0x0D)});
    std::cout << "-- MB_EN on\n";
    frame(link, {b(0x02), b(0xAE), b(0x02), b(0x0D), b(0x01)});
    frame(link, {b(0x02), b(0xAD), b(0x02), b(0x0D)});
    std::cout << "-- plain get_basic_info\n";
    const std::vector<std::byte> message =
        hwio::sticker::encodePlainFrame({.seq = 1, .body = hwio::sticker::proto::GetBasicInfo{}});
    std::vector<std::byte> write{b(0x02), b(0xAA), b(0x02),
                                 static_cast<std::byte>(message.size() - 1)};
    write.insert(write.end(), message.begin(), message.end());
    frame(link, write);
    for (int poll = 0; poll < 100; ++poll) {
        const std::vector<std::byte> ctrl = frame(link, {b(0x02), b(0xAD), b(0x02), b(0x0D)});
        if (ctrl.size() > 1 && (std::to_integer<unsigned>(ctrl[1]) & 0x02U) != 0) {
            readReply(link);
            break;
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const QCoreApplication app(argc, argv);
    const std::span<char*> args(argv, static_cast<std::size_t>(argc));
    const std::string wanted = args.size() > 1 ? args[1] : "";
    auto api = pcsc::PcscLibrary::load();
    if (!api) {
        std::cerr << api.error().message << " (" << api.error().detail << ")\n";
        return 1;
    }
    auto readers = pcsc::enumerateReaders(**api);
    if (!readers) {
        std::cerr << readers.error().message << " (" << readers.error().detail << ")\n";
        return 1;
    }
    const std::string reader = pickReader(*readers, wanted);
    if (reader.empty()) {
        std::cerr << "no reader with a tag\n";
        return 2;
    }
    auto context = (*api)->establish();
    if (!context) {
        std::cerr << context.error().detail << "\n";
        return 1;
    }
    pcsc::Iso15693Link link(**api, *context, reader);
    if (auto opened = link.open(); !opened) {
        std::cerr << opened.error().message << " (" << opened.error().detail << ")\n";
        return 3;
    }
    if (auto uid = link.tagId()) {
        std::cout << "UID: " << pcsc::tagIdText(*uid) << "\n";
    }
    bootstrap(link);
    std::cout << "-- MB_EN off\n";
    frame(link, {b(0x02), b(0xAE), b(0x02), b(0x0D), b(0x00)});
    link.close();
    return 0;
}

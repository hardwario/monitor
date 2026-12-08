#include "nfc_commands.h"

#include "cli_app.h"
#include "hwio/core/error.h"
#include "hwio/core/result.h"
#include "hwio/device/nfc_backend.h"
#include "hwio/hw/pcsc/reader_quirks.h"
#include "hwio/hw/pcsc/reader_worker.h"
#include "hwio/hw/pcsc/tag_link.h"
#include "hwio/hw/pcsc/types.h"
#include "nfc_support.h"
#include "output.h"
#include "terminal.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>

#include <CLI/CLI.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <future>
#include <iostream>
#include <memory>
#include <optional>
#include <qtypes.h>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::cli {

namespace {

using namespace std::chrono_literals;

QString q(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

std::optional<std::vector<std::byte>> parseHex(std::string_view text) {
    std::vector<std::byte> out;
    int high = -1;
    for (const char c : text) {
        int digit = -1;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else if (c == ' ' || c == ':' || c == '-' || c == '\t') {
            continue;
        } else {
            return std::nullopt;
        }
        if (high < 0) {
            high = digit;
        } else {
            out.push_back(static_cast<std::byte>((high << 4) | digit));
            high = -1;
        }
    }
    if (high >= 0) {
        return std::nullopt;
    }
    return out;
}

std::string spacedHex(std::span<const std::byte> bytes) {
    std::string text;
    for (const std::byte b : bytes) {
        text += std::format("{}{:02X}", text.empty() ? "" : " ", std::to_integer<unsigned>(b));
    }
    return text;
}

Result<CommandResult> readers(const Context& /*context*/) {
    auto api = device::createPcscApi();
    if (!api) {
        return std::unexpected(std::move(api).error());
    }
    auto list = listNfcReaders(**api);
    if (!list) {
        return std::unexpected(std::move(list).error());
    }
    QJsonArray rows;
    std::vector<std::vector<std::string>> table;
    for (const hw::pcsc::ReaderInfo& reader : *list) {
        const hw::pcsc::ReaderQuirks quirks = hw::pcsc::quirksFor(reader.name);
        QJsonObject row;
        row[QStringLiteral("name")] = q(reader.name);
        row[QStringLiteral("tagPresent")] = reader.tagPresent;
        row[QStringLiteral("inUse")] = reader.exclusive;
        row[QStringLiteral("atr")] = q(hexText(reader.atr));
        row[QStringLiteral("quirks")] = q(hw::pcsc::quirkIdText(quirks.id));
        row[QStringLiteral("verified")] = quirks.verified;
        row[QStringLiteral("fieldRecovery")] = q(hw::pcsc::fieldRecoveryText(quirks.fieldRecovery));
        rows.append(row);
        table.push_back(
            {reader.name, reader.tagPresent ? "tag present" : "—", reader.exclusive ? "in use" : "",
             std::string(hw::pcsc::quirkIdText(quirks.id)) + (quirks.verified ? "" : " (untested)"),
             std::string(hw::pcsc::fieldRecoveryText(quirks.fieldRecovery))});
    }
    std::string text = list->empty()
                           ? "No NFC reader found.\n"
                           : formatTable({"READER", "TAG", "", "QUIRKS", "FIELD RECOVERY"}, table);
    QJsonObject data;
    data[QStringLiteral("readers")] = rows;
    return CommandResult{.data = data, .humanText = std::move(text), .streamed = false};
}

struct ConsoleOptions {
    NfcOptions nfc;
};

// One console line: "cycle" or a raw frame.
struct ConsoleRequest {
    bool cycle = false;
    std::vector<std::byte> frame;
};

// Parses a console line; prints why and returns nullopt for a line that is not sent.
std::optional<ConsoleRequest> parseConsoleLine(const std::string& line) {
    if (line.find("cycle") != std::string::npos) {
        return ConsoleRequest{.cycle = true, .frame = {}};
    }
    std::optional<std::vector<std::byte>> frame = parseHex(line);
    if (!frame || frame->empty() || frame->size() > hw::pcsc::maxFrameSize) {
        std::cerr << "Not a frame: hex bytes expected (1 to 260).\n";
        return std::nullopt;
    }
    if (const std::optional<std::uint8_t> refused = refusedConsoleCommand(*frame)) {
        std::cerr << std::format("Refused: 0x{:02X} permanently locks the tag.\n", *refused);
        return std::nullopt;
    }
    return ConsoleRequest{.cycle = false, .frame = std::move(*frame)};
}

// What the user has to do for a "cycle" on readers that ask (ADR-0412, plan 0041 N-4).
constexpr std::string_view liftPrompt = "Lift the STICKER and place it back.\n";

// Runs one request on the reader worker (Ctrl+C stops the worker). The outer error: the worker
// did not take it.
Result<Result<std::vector<std::byte>>> exchange(hw::pcsc::ReaderWorker& worker,
                                                const ConsoleRequest& request,
                                                std::chrono::milliseconds wait,
                                                const std::stop_token& stop) {
    std::promise<Result<std::vector<std::byte>>> promise;
    auto future = promise.get_future();
    const Status posted = worker.post([&](hw::pcsc::ReaderWorker::Session& session) {
        auto link = session.acquire(wait);
        if (!link) {
            promise.set_value(std::unexpected(link.error()));
            return;
        }
        if (request.cycle) {
            // The reader's own method (ADR-0412): RF off/on only on readers verified for it.
            if ((*link)->fieldRecovery() == hw::pcsc::FieldRecovery::AskUser) {
                std::cerr << liftPrompt;
            }
            auto cycled = (*link)->cycleField(300ms, wait);
            promise.set_value(
                cycled ? Result<std::vector<std::byte>>{}
                       : Result<std::vector<std::byte>>(std::unexpected(cycled.error())));
            return;
        }
        auto response = (*link)->transceive(request.frame, 500ms);
        if (!response && response.error().code == ErrorCode::NfcTagLost) {
            session.release(hw::pcsc::Disposition::Leave);
        }
        promise.set_value(std::move(response));
    });
    if (!posted) {
        return std::unexpected(posted.error());
    }
    while (future.wait_for(100ms) != std::future_status::ready) {
        if (stop.stop_requested()) {
            worker.stop(); // cancels a wait for the tag; joins the worker
            if (future.wait_for(0ms) != std::future_status::ready) {
                // The job was dropped before it ran (it would have set the promise).
                return Result<std::vector<std::byte>>(
                    std::unexpected(makeError(ErrorCode::Cancelled, "stopped")));
            }
            break;
        }
    }
    return future.get();
}

std::string consoleResponseText(const ConsoleRequest& request,
                                const Result<std::vector<std::byte>>& response,
                                hw::pcsc::FieldRecovery recovery) {
    if (!response) {
        return "! " + response.error().message + " (" + response.error().detail + ")\n";
    }
    if (request.cycle) {
        return recovery == hw::pcsc::FieldRecovery::RfDataObjects
                   ? "< field cycled (RF off/on)\n"
                   : "< STICKER placed back (lifted by the user; no RF off/on on this reader)\n";
    }
    return "< " + spacedHex(*response) + "\n";
}

void printConsoleEvent(const Context& context, const ConsoleRequest& request,
                       const Result<std::vector<std::byte>>& response,
                       hw::pcsc::FieldRecovery recovery) {
    QJsonObject event;
    event[QStringLiteral("request")] = q(request.cycle ? "cycle" : spacedHex(request.frame));
    if (request.cycle) {
        event[QStringLiteral("fieldRecovery")] = q(hw::pcsc::fieldRecoveryText(recovery));
    }
    if (response) {
        event[QStringLiteral("response")] = q(spacedHex(*response));
    } else {
        event[QStringLiteral("error")] = q(idOf(response.error().code));
        event[QStringLiteral("detail")] = q(response.error().detail);
    }
    if (context.output != nullptr) {
        context.output->printEvent(event, consoleResponseText(request, response, recovery));
    }
}

Result<CommandResult> console(const Context& context, const ConsoleOptions& options) {
    auto api = device::createPcscApi();
    if (!api) {
        return std::unexpected(std::move(api).error());
    }
    auto list = listNfcReaders(**api);
    if (!list) {
        return std::unexpected(std::move(list).error());
    }
    auto reader = chooseReader(*list, options.nfc.reader);
    if (!reader) {
        return std::unexpected(std::move(reader).error());
    }
    hw::pcsc::ReaderWorker worker(*api, *reader);
    const auto wait =
        std::chrono::milliseconds(static_cast<std::int64_t>(options.nfc.waitSeconds * 1000));
    const bool human = context.mode == OutputMode::Human;
    const hw::pcsc::FieldRecovery recovery = hw::pcsc::quirksFor(*reader).fieldRecovery;
    if (human) {
        std::cerr << std::format(
            "Raw ISO 15693 console on {}.\nType a frame in hex (flags command [mfg] params, no "
            "CRC), e.g. \"02 AD 02 02\"; \"cycle\" {}; Ctrl+D ends.\nLock commands (0x22, 0x28, "
            "0x2A) are refused.\n",
            *reader,
            recovery == hw::pcsc::FieldRecovery::RfDataObjects
                ? "switches the RF field off and on"
                : "asks you to lift the STICKER and place it back (no RF off/on on this reader)");
    }
    StdinLineReader input;
    int frames = 0;
    while (!context.stop.stop_requested()) {
        std::optional<std::optional<std::string>> item = input.poll();
        if (!item) {
            continue;
        }
        if (!*item) {
            break; // end of input
        }
        const std::string line = **item;
        if (line.find_first_not_of(" \t\r") == std::string::npos) {
            continue;
        }
        const std::optional<ConsoleRequest> request = parseConsoleLine(line);
        if (!request) {
            continue;
        }
        auto response = exchange(worker, *request, wait, context.stop);
        if (!response) {
            return std::unexpected(std::move(response).error());
        }
        ++frames;
        printConsoleEvent(context, *request, *response, recovery);
    }
    QJsonObject data;
    data[QStringLiteral("frames")] = frames;
    return CommandResult{.data = data, .humanText = "", .streamed = true};
}

} // namespace

std::optional<std::uint8_t> refusedConsoleCommand(std::span<const std::byte> frame) {
    if (frame.size() < 2) {
        return std::nullopt;
    }
    const auto command = std::to_integer<std::uint8_t>(frame[1]);
    constexpr std::array<std::uint8_t, 3> locks{0x22, 0x28, 0x2A};
    for (const std::uint8_t lock : locks) {
        if (command == lock) {
            return command;
        }
    }
    return std::nullopt;
}

void registerNfcCommands(CLI::App& app, CommandSlot& slot, const GlobalOptions& /*globals*/) {
    CLI::App* nfc = app.add_subcommand("nfc", "NFC readers (PC/SC) and raw ISO 15693 frames");
    nfc->require_subcommand(1);

    CLI::App* readersCommand =
        nfc->add_subcommand("readers", "List the NFC readers and their tags");
    readersCommand->callback([&slot] { slot.command = readers; });

    auto consoleOptions = std::make_shared<ConsoleOptions>();
    CLI::App* consoleCommand = nfc->add_subcommand(
        "console", "Send raw ISO 15693 frames to the tag on the reader (lock commands refused)");
    addNfcOptions(*consoleCommand, consoleOptions->nfc);
    consoleCommand->callback([&slot, consoleOptions] {
        slot.command = [consoleOptions](const Context& context) {
            return console(context, *consoleOptions);
        };
    });
}

} // namespace hwio::cli

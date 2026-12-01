#include "cli_app.h"

#include "ble_commands.h"
#include "chester_commands.h"
#include "console_commands.h"
#include "diag_commands.h"
#include "hwio/core/error.h"
#include "hwio/core/json.h"
#include "hwio/core/localized_text.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/version.h"
#include "jlink_commands.h"
#include "mcp_command.h"
#include "nfc_commands.h"
#include "remote_commands.h"
#include "selftest.h"
#include "sticker_commands.h"
#include "stm32_commands.h"
#include "update_commands.h"

#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringLiteral>

#include <CLI/CLI.hpp>

#include <algorithm>
#include <expected>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hwio::cli {

namespace {

const std::map<std::string, log::Level>& logLevels() {
    // py-hardwario compatible names; "success" is an alias of "info".
    static const std::map<std::string, log::Level> levels{
        {"debug", log::Level::Debug},  {"info", log::Level::Info},
        {"success", log::Level::Info}, {"warning", log::Level::Warning},
        {"error", log::Level::Error},  {"critical", log::Level::Critical},
    };
    return levels;
}

Error usageError(std::string message) {
    Error error = makeError(ErrorCode::UsageInvalidArgument);
    setUntranslatedText(error, ErrorText::Message, std::move(message));
    clearText(error, ErrorText::Cause); // CLI11's message already says what is wrong
    setUntranslatedText(error, ErrorText::Suggestion, "Run `hwio --help`.");
    return error;
}

} // namespace

CliApp::CliApp()
    : m_app(std::make_unique<CLI::App>(
          "HARDWARIO Monitor command-line interface (console, logs and flashing of HARDWARIO "
          "devices).",
          "hwio")),
      m_logLevelName("critical") {
    CLI::App& app = *m_app;
    app.set_help_flag("-h,--help", "Print this help message and exit");
    app.add_flag("--version", m_options.version, "Print the version and exit");
    app.add_flag("--json", m_options.json,
                 "Machine-readable output: one JSON envelope per line on stdout");
    std::vector<std::string> levelNames;
    for (const auto& [name, level] : logLevels()) {
        levelNames.push_back(name);
    }
    app.add_option("--log-level", m_logLevelName,
                   "Log messages on stderr from this level up (the log file always gets all)")
        ->check(CLI::IsMember(levelNames))
        ->capture_default_str()
        ->option_text("{debug,info,success,warning,error,critical}");
    app.add_option("--jlink-library", m_options.jlinkLibrary,
                   "SEGGER J-Link library to use (default: $HWIO_JLINK_LIBRARY, the setting "
                   "jlink/libraryPath, or the installed J-Link Software)")
        ->option_text("PATH");
    app.add_option("--nrfutil", m_options.nrfutil,
                   "nRF Util for the modem firmware (default: $HWIO_NRFUTIL, the setting "
                   "nrfutil/path, the PATH, or ~/.nrfutil/bin)")
        ->option_text("PATH");
    app.require_subcommand(0, 1);
    app.fallthrough(true);

    registerSelftestCommands(app, m_slot);
    registerJLinkCommands(app, m_slot, m_options);
    registerChesterCommands(app, m_slot, m_options);
    registerStm32Commands(app, m_slot, m_options); // plan 0039
    registerBleCommands(app, m_slot, m_options);
    registerNfcCommands(app, m_slot, m_options);
    registerStickerCommands(app, m_slot, m_options);
    registerConsoleCommands(app, m_slot);
    registerDiagCommands(app, m_slot, m_options);
    registerMcpCommand(app, m_slot, m_options);
    registerRemoteCommands(app, m_slot, m_options);
    registerUpdateCommands(app, m_slot);
}

CliApp::~CliApp() = default;

Result<ParseOutcome> CliApp::parse(const std::vector<std::string>& args) {
    std::vector<std::string> reversed(args.rbegin(), args.rend()); // CLI11 consumes from the back
    try {
        m_app->parse(reversed);
    } catch (const CLI::CallForHelp&) {
        return helpOrExtras();
    } catch (const CLI::CallForAllHelp&) {
        return helpOrExtras();
    } catch (const CLI::ParseError& error) {
        return std::unexpected(usageError(error.what()));
    }
    m_options.logLevel = logLevels().at(m_logLevelName);
    if (!m_options.version && !m_slot.command) {
        return ParseOutcome::ShowHelp;
    }
    return ParseOutcome::Run;
}

// ADR-0423: CLI11 handles --help before it rejects arguments nobody took, so `hwio rtt --help`
// would print the help and exit 0 as if `rtt` existed. Arguments left over are the same usage
// error (exit 2, CLI11's text) as without --help.
Result<ParseOutcome> CliApp::helpOrExtras() const {
    const std::vector<std::string> extras = m_app->remaining(true);
    if (extras.empty()) {
        return ParseOutcome::ShowHelp;
    }
    return std::unexpected(usageError(CLI::ExtrasError(extras).what()));
}

std::string CliApp::helpText() const { return m_app->help(); }

Result<CommandResult> CliApp::run(const Context& context) const {
    if (m_options.version) {
        const BuildInfo info = buildInfo();
        QJsonObject data;
        data.insert(QStringLiteral("name"), QStringLiteral("hwio"));
        data.insert(QStringLiteral("version"), toQString(info.version));
        data.insert(QStringLiteral("gitHash"), toQString(info.gitHash));
        data.insert(QStringLiteral("qt"), toQString(info.qtRuntime));
        data.insert(QStringLiteral("compiler"), toQString(info.compiler));
        data.insert(QStringLiteral("package"), toQString(hwio::packageKind())); // plan 0065: "zip"
        return CommandResult{.data = data, .humanText = std::format("hwio {}", info.version)};
    }
    if (!m_slot.command) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected, "no command selected"));
    }
    return m_slot.command(context);
}

bool jsonRequested(const std::vector<std::string>& args) {
    const auto end = std::ranges::find(args, "--");
    return std::find(args.begin(), end, "--json") != end;
}

} // namespace hwio::cli

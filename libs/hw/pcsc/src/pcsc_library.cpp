#include "hwio/hw/pcsc/pcsc_library.h"

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/hw/pcsc/pcsc_api.h"
#include "hwio/hw/pcsc/types.h"
#include "pcsc_abi.h"

#include <QFunctionPointer>
#include <QLibrary>
#include <QLoggingCategory>
#include <QString>
#include <QtEnvironmentVariables>
#include <QtLogging>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::hw::pcsc {

namespace {

namespace fs = std::filesystem;

// Bound of the reader multi-string (maxReaders names of maxReaderNameSize bytes and separators).
constexpr std::size_t maxReaderListSize = (maxReaders * (maxReaderNameSize + 1)) + 1;

template <class Fn>
void resolveInto(QLibrary& library, const char* name, Fn& target,
                 std::vector<std::string>& missing) {
    const QFunctionPointer symbol = library.resolve(name);
    if (symbol == nullptr) {
        missing.emplace_back(name);
        return;
    }
    // Vendor adapter (ADR-0341, ADR-0028): the symbol has the type declared in pcsc_abi.h.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    target = reinterpret_cast<Fn>(symbol);
}

std::uint32_t code(abi::Long rv) noexcept { return static_cast<std::uint32_t>(rv); }

abi::ScardContext contextOf(RawHandle handle) noexcept {
    return static_cast<abi::ScardContext>(handle);
}

abi::ScardHandle cardOf(RawHandle handle) noexcept { return static_cast<abi::ScardHandle>(handle); }

abi::Dword timeoutOf(std::chrono::milliseconds timeout) noexcept {
    if (timeout.count() < 0) {
        return 0;
    }
    constexpr auto maxTimeout = static_cast<std::chrono::milliseconds::rep>(0x7FFFFFFF);
    return static_cast<abi::Dword>(std::min(timeout.count(), maxTimeout));
}

std::vector<std::string> splitMultiString(std::span<const char> chars) {
    std::vector<std::string> names;
    std::size_t start = 0;
    for (std::size_t i = 0; i < chars.size() && names.size() < maxReaders; ++i) {
        if (chars[i] != '\0') {
            continue;
        }
        if (i == start) {
            break; // the terminating empty string
        }
        const std::size_t length = std::min(i - start, maxReaderNameSize);
        names.emplace_back(chars.subspan(start, length).begin(),
                           chars.subspan(start, length).end());
        start = i + 1;
    }
    return names;
}

} // namespace

Error errorFromScard(std::uint32_t rv, std::string_view what) {
    std::string detail = std::format("{} failed: PC/SC error 0x{:08X}", what, rv);
    switch (rv) {
    case abi::eNoService:
    case abi::eServiceStopped:
        return makeError(ErrorCode::DependencyPcscNotFound, std::move(detail));
    case abi::eNoReadersAvailable:
    case abi::eUnknownReader:
    case abi::eReaderUnavailable:
        return makeError(ErrorCode::NfcNoReader, std::move(detail));
    case abi::eNoSmartcard:
        return makeError(ErrorCode::NfcNoTag, std::move(detail));
    case abi::wRemovedCard:
    case abi::wUnpoweredCard:
    case abi::wUnresponsiveCard:
    case abi::wResetCard:
    case abi::eNotTransacted:
        return makeError(ErrorCode::NfcTagLost, std::move(detail));
    case abi::eSharingViolation:
        return makeError(ErrorCode::NfcReaderInUse, std::move(detail));
    case abi::eCancelled:
        return makeError(ErrorCode::Cancelled, std::move(detail));
    case abi::eTimeout:
        return makeError(ErrorCode::Timeout, std::move(detail));
    case abi::eProtoMismatch:
        return makeError(ErrorCode::NfcReaderUnsupported, std::move(detail));
    default:
        return makeError(ErrorCode::NfcReaderFailed, std::move(detail));
    }
}

fs::path defaultLibraryPath() {
#ifdef HWIO_TEST_OVERRIDES
    // ADR-0341: test builds only.
    const QString overridePath = qEnvironmentVariable("HWIO_PCSC_LIBRARY");
    if (!overridePath.isEmpty()) {
        return {overridePath.toStdU16String()};
    }
#endif
#ifdef _WIN32
    return {"winscard.dll"};
#elifdef __APPLE__
    return {"/System/Library/Frameworks/PCSC.framework/PCSC"};
#else
    return {"libpcsclite.so.1"};
#endif
}

struct PcscLibrary::Impl {
    fs::path path;
    QLibrary library;
    abi::Functions fn;
};

Result<std::shared_ptr<PcscLibrary>> PcscLibrary::load(const fs::path& path) {
    auto impl = std::make_unique<Impl>();
    impl->path = path;
    impl->library.setFileName(QString::fromStdU16String(path.u16string()));
    if (!impl->library.load()) {
        return std::unexpected(makeError(ErrorCode::DependencyPcscNotFound,
                                         std::format("cannot load {}: {}", path.string(),
                                                     impl->library.errorString().toStdString())));
    }
    std::vector<std::string> missing;
    abi::Functions& fn = impl->fn;
    resolveInto(impl->library, "SCardEstablishContext", fn.establishContext, missing);
    resolveInto(impl->library, "SCardReleaseContext", fn.releaseContext, missing);
    resolveInto(impl->library, abi::symListReaders, fn.listReaders, missing);
    resolveInto(impl->library, abi::symGetStatusChange, fn.getStatusChange, missing);
    resolveInto(impl->library, abi::symConnect, fn.connect, missing);
    resolveInto(impl->library, "SCardDisconnect", fn.disconnect, missing);
    resolveInto(impl->library, "SCardTransmit", fn.transmit, missing);
    resolveInto(impl->library, "SCardControl", fn.control, missing);
    resolveInto(impl->library, "SCardCancel", fn.cancel, missing);
    if (!missing.empty()) {
        std::string names;
        for (const std::string& name : missing) {
            names += names.empty() ? name : ", " + name;
        }
        return std::unexpected(
            makeError(ErrorCode::DependencyPcscNotFound,
                      std::format("{} lacks the functions {}", path.string(), names)));
    }
    qCDebug(log::lcNfc).noquote() << "PC/SC library loaded:" << impl->library.fileName();
    return std::make_shared<PcscLibrary>(Passkey{}, std::move(impl));
}

PcscLibrary::PcscLibrary(Passkey /*key*/, std::unique_ptr<Impl> impl) : m_impl(std::move(impl)) {}

// The QLibrary stays loaded until process exit (QLibrary unloads only on explicit unload()), so
// late handle releases from other objects stay safe.
PcscLibrary::~PcscLibrary() = default;

const fs::path& PcscLibrary::path() const noexcept { return m_impl->path; }

Result<Context> PcscLibrary::establish() {
    abi::ScardContext context{};
    const abi::Long rv = m_impl->fn.establishContext(abi::scopeUser, nullptr, nullptr, &context);
    if (code(rv) != abi::success) {
        return std::unexpected(errorFromScard(code(rv), "SCardEstablishContext"));
    }
    return Context(*this, static_cast<RawHandle>(context));
}

Result<std::vector<std::string>> PcscLibrary::listReaders(Context& context) {
    abi::Dword length = 0;
    abi::Long rv = m_impl->fn.listReaders(contextOf(context.raw()), nullptr, nullptr, &length);
    if (code(rv) == abi::eNoReadersAvailable) {
        return std::vector<std::string>{};
    }
    if (code(rv) != abi::success) {
        return std::unexpected(errorFromScard(code(rv), "SCardListReaders"));
    }
    if (length == 0) {
        return std::vector<std::string>{};
    }
    // Readers can appear between the two calls: one retry with the new size.
    for (int attempt = 0; attempt < 2; ++attempt) {
        const std::size_t size = std::min<std::size_t>(length, maxReaderListSize);
        std::vector<char> buffer(size + 1, '\0');
        auto bufferLength = static_cast<abi::Dword>(size);
        rv =
            m_impl->fn.listReaders(contextOf(context.raw()), nullptr, buffer.data(), &bufferLength);
        if (code(rv) == abi::eNoReadersAvailable) {
            return std::vector<std::string>{};
        }
        if (code(rv) == abi::eInsufficientBuffer && length < maxReaderListSize) {
            length =
                bufferLength > length ? bufferLength : static_cast<abi::Dword>(maxReaderListSize);
            continue;
        }
        if (code(rv) != abi::success) {
            return std::unexpected(errorFromScard(code(rv), "SCardListReaders"));
        }
        return splitMultiString(std::span<const char>(buffer));
    }
    return std::unexpected(errorFromScard(abi::eInsufficientBuffer, "SCardListReaders"));
}

Result<StatusChange> PcscLibrary::waitStatusChange(Context& context, std::span<ReaderState> states,
                                                   std::chrono::milliseconds timeout) {
    if (states.size() > maxReaders + 1) {
        return std::unexpected(makeError(ErrorCode::InternalUnexpected,
                                         std::format("{} reader states", states.size())));
    }
    std::vector<abi::ReaderStateA> raw(states.size());
    for (std::size_t i = 0; i < states.size(); ++i) {
        raw[i].reader = states[i].reader.c_str();
        raw[i].userData = nullptr;
        raw[i].currentState = states[i].currentState;
        raw[i].eventState = 0;
        raw[i].atrLength = 0;
        raw[i].atr.fill(0);
    }
    const abi::Long rv =
        m_impl->fn.getStatusChange(contextOf(context.raw()), timeoutOf(timeout), raw.data(),
                                   static_cast<abi::Dword>(raw.size()));
    if (code(rv) == abi::eTimeout) {
        return StatusChange::Timeout;
    }
    if (code(rv) != abi::success) {
        return std::unexpected(errorFromScard(code(rv), "SCardGetStatusChange"));
    }
    for (std::size_t i = 0; i < states.size(); ++i) {
        states[i].eventState = static_cast<std::uint32_t>(raw[i].eventState);
        const std::size_t atrLength = std::min<std::size_t>(raw[i].atrLength, abi::maxAtrSize);
        states[i].atr.resize(atrLength);
        std::ranges::transform(std::span(raw[i].atr).first(atrLength), states[i].atr.begin(),
                               [](std::uint8_t b) { return std::byte{b}; });
    }
    return StatusChange::Changed;
}

Result<Card> PcscLibrary::connect(Context& context, std::string_view reader) {
    const std::string name(reader);
    abi::ScardHandle card{};
    abi::Dword protocol = 0;
    const abi::Long rv =
        m_impl->fn.connect(contextOf(context.raw()), name.c_str(), abi::shareExclusive,
                           abi::protocolT0 | abi::protocolT1, &card, &protocol);
    if (code(rv) != abi::success) {
        return std::unexpected(errorFromScard(code(rv), "SCardConnect"));
    }
    return Card(*this, static_cast<RawHandle>(card), static_cast<std::uint32_t>(protocol));
}

Result<std::size_t> PcscLibrary::transmit(Card& card, std::span<const std::byte> apdu,
                                          std::span<std::byte> out) {
    if (apdu.size() > maxApduSize) {
        return std::unexpected(
            makeError(ErrorCode::InternalUnexpected, std::format("APDU of {} B", apdu.size())));
    }
    const abi::IoRequest pci{.protocol = static_cast<abi::Dword>(card.protocol()),
                             .pciLength = sizeof(abi::IoRequest)};
    std::vector<std::uint8_t> send(apdu.size());
    std::ranges::transform(apdu, send.begin(),
                           [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
    std::vector<std::uint8_t> receive(out.size());
    auto receiveLength = static_cast<abi::Dword>(receive.size());
    const abi::Long rv = m_impl->fn.transmit(cardOf(card.raw()), &pci, send.data(),
                                             static_cast<abi::Dword>(send.size()), nullptr,
                                             receive.data(), &receiveLength);
    if (code(rv) != abi::success) {
        return std::unexpected(errorFromScard(code(rv), "SCardTransmit"));
    }
    const std::size_t length = std::min<std::size_t>(receiveLength, out.size());
    std::ranges::transform(std::span(receive).first(length), out.begin(),
                           [](std::uint8_t b) { return std::byte{b}; });
    return length;
}

Result<std::size_t> PcscLibrary::control(Card& card, std::uint32_t controlCode,
                                         std::span<const std::byte> in, std::span<std::byte> out) {
    abi::Dword returned = 0;
    const abi::Long rv =
        m_impl->fn.control(cardOf(card.raw()), abi::controlCode(controlCode), in.data(),
                           static_cast<abi::Dword>(in.size()), out.data(),
                           static_cast<abi::Dword>(out.size()), &returned);
    if (code(rv) != abi::success) {
        return std::unexpected(errorFromScard(code(rv), "SCardControl"));
    }
    return std::min<std::size_t>(returned, out.size());
}

void PcscLibrary::disconnect(Card& card, Disposition disposition) noexcept {
    if (!card.valid()) {
        return;
    }
    const abi::Long rv =
        m_impl->fn.disconnect(cardOf(card.raw()), static_cast<abi::Dword>(disposition));
    if (code(rv) != abi::success) {
        qCDebug(log::lcNfc).noquote()
            << QString::fromStdString(errorFromScard(code(rv), "SCardDisconnect").detail);
    }
    card.release();
}

void PcscLibrary::releaseContext(RawHandle context) noexcept {
    const abi::Long rv = m_impl->fn.releaseContext(contextOf(context));
    if (code(rv) != abi::success) {
        qCDebug(log::lcNfc).noquote()
            << QString::fromStdString(errorFromScard(code(rv), "SCardReleaseContext").detail);
    }
}

void PcscLibrary::cancel(RawHandle context) noexcept {
    const abi::Long rv = m_impl->fn.cancel(contextOf(context));
    if (code(rv) != abi::success && code(rv) != abi::eInvalidHandle) {
        qCDebug(log::lcNfc).noquote()
            << QString::fromStdString(errorFromScard(code(rv), "SCardCancel").detail);
    }
}

} // namespace hwio::hw::pcsc

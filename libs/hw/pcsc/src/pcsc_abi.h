#pragma once

// Own minimal declarations of the PC/SC (WinSCard) API (ADR-0341, ADR-0028 pattern). Private to
// libs/hw/pcsc. No vendor or OS header is included; every declaration was written from the public
// API documentation:
//   [MS]    Microsoft Learn, "Smart Card Functions" (winscard.h): SCardEstablishContext,
//           SCardListReadersA, SCardGetStatusChangeA, SCardConnectA, SCardTransmit,
//           SCardControl, SCardDisconnect, SCardReleaseContext, SCardCancel, SCARD_READERSTATEA,
//           SCARD_IO_REQUEST, SCARD_CTL_CODE, return codes
//   [PCSC]  pcsc-lite 2.x API documentation (pcsclite.h, winscard.h, wintypes.h, reader.h):
//           the same functions without the "A" suffix, DWORD / LONG = unsigned long / long,
//           MAX_ATR_SIZE 33, SCARD_CTL_CODE(code) = 0x42000000 + code
//   [APPLE] macOS PCSC.framework (PCSC/wintypes.h, winscard.h): DWORD / LONG = uint32_t /
//           int32_t, SCARDCONTEXT / SCARDHANDLE = int32_t, MAX_ATR_SIZE 33, SCARD_READERSTATE
//           declared with #pragma pack(1)
// Constants with the same value on every OS are in include/hwio/hw/pcsc/types.h (state bits,
// dispositions). Struct sizes are static_assert'ed below.

#include <array>
#include <cstddef>
#include <cstdint>

#if defined(_WIN32) && defined(_M_IX86)
#define HWIO_PCSC_STDCALL __stdcall
#else
#define HWIO_PCSC_STDCALL
#endif

namespace hwio::hw::pcsc::abi {

#if defined(_WIN32)
using Long = std::int32_t;           // LONG [MS]
using Dword = std::uint32_t;         // DWORD [MS]
using ScardContext = std::uintptr_t; // SCARDCONTEXT = ULONG_PTR [MS]
using ScardHandle = std::uintptr_t;  // SCARDHANDLE = ULONG_PTR [MS]
inline constexpr std::size_t maxAtrSize = 36;
inline constexpr Dword protocolRaw = 0x00010000;
#elif defined(__APPLE__)
using Long = std::int32_t;
using Dword = std::uint32_t;
using ScardContext = std::int32_t;
using ScardHandle = std::int32_t;
inline constexpr std::size_t maxAtrSize = 33;
inline constexpr Dword protocolRaw = 0x0004;
#else
// The pcsc-lite ABI uses long / unsigned long [PCSC].
using Long = long;
using Dword = unsigned long;
using ScardContext = long;
using ScardHandle = long;
inline constexpr std::size_t maxAtrSize = 33;
inline constexpr Dword protocolRaw = 0x0004;
#endif

// ---- constants [MS] [PCSC] ---------------------------------------------------------------------

inline constexpr Dword scopeUser = 0x0000;
inline constexpr Dword shareExclusive = 0x0001;
inline constexpr Dword protocolT0 = 0x0001;
inline constexpr Dword protocolT1 = 0x0002;
inline constexpr Dword infinite = 0xFFFFFFFF;

// Return codes, compared as uint32 (LONG is 64-bit with pcsc-lite).
inline constexpr std::uint32_t success = 0x00000000;
inline constexpr std::uint32_t eCancelled = 0x80100002;
inline constexpr std::uint32_t eInvalidHandle = 0x80100003;
inline constexpr std::uint32_t eInsufficientBuffer = 0x80100008;
inline constexpr std::uint32_t eUnknownReader = 0x80100009;
inline constexpr std::uint32_t eTimeout = 0x8010000A;
inline constexpr std::uint32_t eSharingViolation = 0x8010000B;
inline constexpr std::uint32_t eNoSmartcard = 0x8010000C;
inline constexpr std::uint32_t eProtoMismatch = 0x8010000F;
inline constexpr std::uint32_t eNotTransacted = 0x80100016;
inline constexpr std::uint32_t eReaderUnavailable = 0x80100017;
inline constexpr std::uint32_t eNoService = 0x8010001D;
inline constexpr std::uint32_t eServiceStopped = 0x8010001E;
inline constexpr std::uint32_t eNoReadersAvailable = 0x8010002E;
inline constexpr std::uint32_t wUnresponsiveCard = 0x80100066;
inline constexpr std::uint32_t wUnpoweredCard = 0x80100067;
inline constexpr std::uint32_t wResetCard = 0x80100068;
inline constexpr std::uint32_t wRemovedCard = 0x80100069;

// SCARD_CTL_CODE(code) [MS]: CTL_CODE(FILE_DEVICE_SMARTCARD = 0x31, code, METHOD_BUFFERED,
// FILE_ANY_ACCESS) = (0x31 << 16) | (code << 2); [PCSC] [APPLE]: 0x42000000 + code.
[[nodiscard]] constexpr Dword controlCode(std::uint32_t code) noexcept {
#if defined(_WIN32)
    return (Dword{0x31} << 16U) | (Dword{code} << 2U);
#else
    return static_cast<Dword>(0x42000000U + code);
#endif
}

// ---- structs ----------------------------------------------------------------------------------

#if defined(__APPLE__)
#pragma pack(push, 1)
#endif
// SCARD_READERSTATEA [MS] / SCARD_READERSTATE [PCSC] [APPLE]
struct ReaderStateA {
    const char* reader;
    void* userData;
    Dword currentState;
    Dword eventState;
    Dword atrLength;
    std::array<std::uint8_t, maxAtrSize> atr;
};
#if defined(__APPLE__)
#pragma pack(pop)
#endif

// SCARD_IO_REQUEST [MS] [PCSC]
struct IoRequest {
    Dword protocol;
    Dword pciLength;
};

#if defined(_WIN32) && defined(_WIN64)
static_assert(sizeof(ReaderStateA) == 64);
#elif defined(__APPLE__)
static_assert(sizeof(ReaderStateA) == 61);
#elif defined(__LP64__)
static_assert(sizeof(ReaderStateA) == 80);
#endif

// ---- functions ----------------------------------------------------------------------------------

using EstablishContextFn = Long(HWIO_PCSC_STDCALL*)(Dword scope, const void* reserved1,
                                                    const void* reserved2, ScardContext* context);
using ReleaseContextFn = Long(HWIO_PCSC_STDCALL*)(ScardContext context);
using ListReadersFn = Long(HWIO_PCSC_STDCALL*)(ScardContext context, const char* groups,
                                               char* readers, Dword* readersLength);
using GetStatusChangeFn = Long(HWIO_PCSC_STDCALL*)(ScardContext context, Dword timeoutMs,
                                                   ReaderStateA* states, Dword count);
using ConnectFn = Long(HWIO_PCSC_STDCALL*)(ScardContext context, const char* reader,
                                           Dword shareMode, Dword preferredProtocols,
                                           ScardHandle* card, Dword* activeProtocol);
using DisconnectFn = Long(HWIO_PCSC_STDCALL*)(ScardHandle card, Dword disposition);
using TransmitFn = Long(HWIO_PCSC_STDCALL*)(ScardHandle card, const IoRequest* sendPci,
                                            const std::uint8_t* sendBuffer, Dword sendLength,
                                            IoRequest* receivePci, std::uint8_t* receiveBuffer,
                                            Dword* receiveLength);
using ControlFn = Long(HWIO_PCSC_STDCALL*)(ScardHandle card, Dword controlCode,
                                           const void* inBuffer, Dword inLength, void* outBuffer,
                                           Dword outLength, Dword* bytesReturned);
using CancelFn = Long(HWIO_PCSC_STDCALL*)(ScardContext context);

struct Functions {
    EstablishContextFn establishContext = nullptr;
    ReleaseContextFn releaseContext = nullptr;
    ListReadersFn listReaders = nullptr;
    GetStatusChangeFn getStatusChange = nullptr;
    ConnectFn connect = nullptr;
    DisconnectFn disconnect = nullptr;
    TransmitFn transmit = nullptr;
    ControlFn control = nullptr;
    CancelFn cancel = nullptr;
};

// Symbol names: Windows exports the ANSI variants with an "A" suffix for the functions that take
// strings [MS]; pcsc-lite and macOS export the plain names [PCSC] [APPLE].
#if defined(_WIN32)
inline constexpr const char* symListReaders = "SCardListReadersA";
inline constexpr const char* symGetStatusChange = "SCardGetStatusChangeA";
inline constexpr const char* symConnect = "SCardConnectA";
#else
inline constexpr const char* symListReaders = "SCardListReaders";
inline constexpr const char* symGetStatusChange = "SCardGetStatusChange";
inline constexpr const char* symConnect = "SCardConnect";
#endif

} // namespace hwio::hw::pcsc::abi

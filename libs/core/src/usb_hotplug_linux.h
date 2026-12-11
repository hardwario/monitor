#pragma once

// Internal (Linux): the netlink uevent USB hot-plug monitor with an injectable socket opener, so
// tests can drive the real read path over a socketpair and the open-failure fallback
// (plan/features/0078 step 8b, ADR-0508, ADR-0514).

#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"

#include <functional>
#include <memory>

namespace hwio::diag {

// An owned file descriptor (closed on destruction); -1 = none.
class UniqueFd {
public:
    UniqueFd() = default;
    explicit UniqueFd(int fd) noexcept : m_fd(fd) {}
    UniqueFd(const UniqueFd&) = delete;
    UniqueFd& operator=(const UniqueFd&) = delete;
    UniqueFd(UniqueFd&& other) noexcept;
    UniqueFd& operator=(UniqueFd&& other) noexcept;
    ~UniqueFd();

    [[nodiscard]] int get() const noexcept { return m_fd; }
    void reset() noexcept;

private:
    int m_fd = -1;
};

// Opens a datagram socket that delivers uevent messages (one per datagram). Errors:
// io.read_failed.
using UeventSocketOpener = std::function<Result<UniqueFd>()>;

// The kernel's NETLINK_KOBJECT_UEVENT socket (group 1), non-blocking, close-on-exec.
[[nodiscard]] Result<UniqueFd> openUeventSocket();

// Reads at most maxUeventMessagesPerWakeup datagrams of at most maxUeventBytes each per socket
// activation (truncated datagrams and datagrams from a netlink sender other than the kernel are
// ignored); a failing opener makes start() fail, logged once per process at debug level.
[[nodiscard]] std::unique_ptr<IUsbHotplugMonitor>
netlinkUsbHotplugMonitor(UeventSocketOpener opener = openUeventSocket);

inline constexpr int maxUeventMessagesPerWakeup = 64;

} // namespace hwio::diag

// The Linux USB hot-plug monitor: kernel uevents over NETLINK_KOBJECT_UEVENT, no libudev
// (plan/features/0078 step 8b, ADR-0508, ADR-0514). Linux only.

#include "hwio/core/error.h"
#include "hwio/core/log.h"
#include "hwio/core/result.h"
#include "hwio/core/usb_hotplug_monitor.h"
#include "usb_hotplug_linux.h"
#include "usb_hotplug_match.h"

#include <QLoggingCategory>
#include <QObject>
#include <QSocketNotifier>
#include <QString>

#include <array>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <expected>
#include <format>
#include <linux/netlink.h>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace hwio::diag {

UniqueFd::UniqueFd(UniqueFd&& other) noexcept : m_fd(std::exchange(other.m_fd, -1)) {}

UniqueFd& UniqueFd::operator=(UniqueFd&& other) noexcept {
    if (this != &other) {
        reset();
        m_fd = std::exchange(other.m_fd, -1);
    }
    return *this;
}

UniqueFd::~UniqueFd() { reset(); }

void UniqueFd::reset() noexcept {
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

namespace {

constexpr unsigned kernelUeventGroup = 1; // udev's group 2 is not used (no libudev)

std::string errnoText(int error) { return std::generic_category().message(error); }

Error socketError(std::string_view call, int error) {
    return makeError(ErrorCode::IoReadFailed,
                     std::format("netlink uevent socket: {}: {}", call, errnoText(error)));
}

class NetlinkUsbHotplugMonitor final : public IUsbHotplugMonitor {
public:
    explicit NetlinkUsbHotplugMonitor(UeventSocketOpener opener) : m_opener(std::move(opener)) {}
    NetlinkUsbHotplugMonitor(const NetlinkUsbHotplugMonitor&) = delete;
    NetlinkUsbHotplugMonitor& operator=(const NetlinkUsbHotplugMonitor&) = delete;
    NetlinkUsbHotplugMonitor(NetlinkUsbHotplugMonitor&&) = delete;
    NetlinkUsbHotplugMonitor& operator=(NetlinkUsbHotplugMonitor&&) = delete;
    ~NetlinkUsbHotplugMonitor() override { stop(); }

protected:
    [[nodiscard]] Status startListening() override {
        Result<UniqueFd> socket =
            m_opener ? m_opener() : Result<UniqueFd>(std::unexpected(socketError("open", EINVAL)));
        if (!socket) {
            static std::atomic<bool> logged{false};
            if (!logged.exchange(true)) {
                qCDebug(log::lcCore).noquote() << "USB hot-plug notifications are not available:"
                                               << QString::fromStdString(socket.error().detail);
            }
            return std::unexpected(std::move(socket).error());
        }
        m_socket = std::move(*socket);
        m_notifier = std::make_unique<QSocketNotifier>(m_socket.get(), QSocketNotifier::Read);
        connect(m_notifier.get(), &QSocketNotifier::activated, this, [this] { readMessages(); });
        return {};
    }

    void stopListening() noexcept override {
        m_notifier.reset(); // owner thread: no activation after this
        m_socket.reset();
    }

private:
    void readMessages() {
        for (int i = 0; i < maxUeventMessagesPerWakeup; ++i) {
            sockaddr_nl sender{};
            iovec vector{.iov_base = m_buffer.data(), .iov_len = m_buffer.size()};
            msghdr header{};
            header.msg_name = &sender;
            header.msg_namelen = sizeof(sender);
            header.msg_iov = &vector;
            header.msg_iovlen = 1;
            const ssize_t received = ::recvmsg(m_socket.get(), &header, MSG_DONTWAIT);
            if (received < 0) {
                const int error = errno;
                if (error == EINTR) {
                    continue;
                }
                if (error == ENOBUFS) {
                    // The kernel dropped messages (overrun); an arrival may be lost. Not
                    // reported as one: a false offer is worse (the start / activation check
                    // still runs).
                    qCDebug(log::lcCore) << "USB hot-plug notifications overran";
                    continue;
                }
                if (error != EAGAIN && error != EWOULDBLOCK) {
                    stopReading(errnoText(error));
                }
                return;
            }
            if (received == 0) {
                stopReading("end of stream"); // a netlink socket never ends: the socket is gone
                return;
            }
            if ((static_cast<unsigned>(header.msg_flags) & MSG_TRUNC) != 0U) {
                continue; // larger than maxUeventBytes: not a kernel uevent
            }
            // Only the kernel (port 0) sends uevents; a socket without a netlink sender address
            // (tests: a socketpair) is ours.
            if (header.msg_namelen >= sizeof(sender) && sender.nl_family == AF_NETLINK &&
                sender.nl_pid != 0) {
                continue;
            }
            const auto size = static_cast<std::size_t>(received);
            if (isSeggerUsbAddUevent(std::span<const char>(m_buffer).first(size))) {
                reportArrival();
            }
        }
    }

    // A fatal socket error or the end of the stream: the socket stays readable, so the notifier
    // is disabled (no busy loop) and the reason logged once. Detection then relies on the start /
    // activation check until the monitor is restarted.
    void stopReading(const std::string& reason) {
        m_notifier->setEnabled(false);
        qCDebug(log::lcCore).noquote()
            << "USB hot-plug socket stopped:" << QString::fromStdString(reason);
    }

    UeventSocketOpener m_opener;
    UniqueFd m_socket;
    std::unique_ptr<QSocketNotifier> m_notifier; // owner thread, uses m_socket
    std::array<char, maxUeventBytes> m_buffer{};
};

} // namespace

Result<UniqueFd> openUeventSocket() {
    UniqueFd socket(
        ::socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT));
    if (socket.get() < 0) {
        return std::unexpected(socketError("socket", errno));
    }
    const sockaddr_nl address{
        .nl_family = AF_NETLINK, .nl_pad = 0, .nl_pid = 0, .nl_groups = kernelUeventGroup};
    // bind() takes a sockaddr: copy the netlink address into one (it is shorter), no cast.
    static_assert(sizeof(sockaddr_nl) <= sizeof(sockaddr));
    sockaddr generic{};
    std::memcpy(&generic, &address, sizeof(address));
    if (::bind(socket.get(), &generic, sizeof(address)) != 0) {
        return std::unexpected(socketError("bind", errno));
    }
    return socket;
}

std::unique_ptr<IUsbHotplugMonitor> netlinkUsbHotplugMonitor(UeventSocketOpener opener) {
    return std::make_unique<NetlinkUsbHotplugMonitor>(std::move(opener));
}

std::unique_ptr<IUsbHotplugMonitor> platformUsbHotplugMonitor() {
    return netlinkUsbHotplugMonitor(openUeventSocket);
}

} // namespace hwio::diag

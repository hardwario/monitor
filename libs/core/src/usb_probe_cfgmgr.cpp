// The platform-independent classification of SEGGER device nodes from the Windows Configuration
// Manager into physical J-Link probes (plan/features/0047 A2 and its implementation notes,
// ADR-0370).

#include "usb_probe_cfgmgr.h"

#include "hwio/core/result.h"
#include "hwio/core/usb_probe_scanner.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hwio::diag {

namespace {

constexpr std::string_view seggerPrefix = "usb\\vid_1366&pid_";
// Bound on the SEGGER nodes inspected (a composite probe has a parent and a few interfaces).
constexpr std::size_t maxSeggerNodes = maxUsbProbeDevices * 8;

std::string lower(std::string_view text) {
    std::string result(text);
    std::ranges::transform(result, result.begin(), [](char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return result;
}

bool isSegger(std::string_view id) { return lower(id).starts_with(seggerPrefix); }

bool isInterface(std::string_view id) { return lower(id).find("&mi_") != std::string::npos; }

bool isGenericService(std::string_view service) {
    const std::string name = lower(service);
    return std::ranges::any_of(genericUsbServices,
                               [&name](std::string_view generic) { return name == generic; });
}

std::optional<std::uint16_t> productIdOf(std::string_view id) {
    const std::string low = lower(id);
    const auto at = low.find("pid_");
    if (at == std::string::npos || low.size() < at + 8) {
        return std::nullopt;
    }
    const auto value = parseUsbNumber(std::string_view(low).substr(at + 4, 4), 16, 0xFFFF);
    if (!value) {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(*value);
}

std::optional<std::uint32_t> serialOf(std::string_view id) {
    const auto slash = id.rfind('\\');
    if (slash == std::string_view::npos) {
        return std::nullopt;
    }
    return parseUsbNumber(id.substr(slash + 1), 10, std::numeric_limits<std::uint32_t>::max());
}

struct Node {
    CfgMgrNodeStatus status;
    std::optional<std::string> service;
};

struct Group {
    std::string key; // the parent / device instance ID
    std::vector<Node> nodes;
};

// The services seen in the group, for diagnosis ("usbccgp, usbser, JLink").
std::string serviceList(const Group& group) {
    std::string services;
    for (const Node& node : group.nodes) {
        if (node.service) {
            if (!services.empty()) {
                services += ", ";
            }
            services += *node.service;
        }
    }
    return services;
}

UsbProbeDevice classify(const Group& group) {
    UsbProbeDevice device;
    device.instanceId = group.key.substr(0, maxUsbProbeIdLength);
    device.productId = productIdOf(group.key).value_or(0);
    device.serialNumber = serialOf(group.key);

    const std::string services = serviceList(group);
    bool working = false;
    std::optional<std::uint32_t> otherProblem;
    std::optional<std::uint32_t> missingProblem;
    bool notStarted = false;
    for (const Node& node : group.nodes) {
        const bool generic = node.service && isGenericService(*node.service);
        if (generic) {
            continue; // not evidence of a J-Link driver
        }
        const std::uint32_t problem = node.status.problem;
        if (node.service && node.status.started && problem == 0) {
            working = true;
        } else if (problem == cmProblemNotConfigured || problem == cmProblemFailedInstall) {
            missingProblem = missingProblem.value_or(problem);
        } else if (problem != 0) {
            otherProblem = otherProblem.value_or(problem);
        } else if (node.service) {
            notStarted = true;
        }
    }

    std::string detail;
    if (working) {
        device.driver = UsbProbeDevice::Driver::Working;
    } else if (otherProblem) {
        device.driver = UsbProbeDevice::Driver::Problem;
        device.problemCode = otherProblem;
        detail = std::format("problem code {}", *otherProblem);
    } else {
        device.driver = UsbProbeDevice::Driver::Missing;
        device.problemCode = missingProblem;
        if (missingProblem) {
            detail = std::format("problem code {}", *missingProblem);
        } else if (notStarted) {
            detail = "not started";
        } else {
            detail = "no driver";
        }
    }
    if (!services.empty()) {
        detail += detail.empty() ? std::format("services: {}", services)
                                 : std::format("; services: {}", services);
    }
    device.driverDetail = std::move(detail);
    return device;
}

class CfgMgrUsbProbeScanner final : public IUsbProbeScanner {
public:
    explicit CfgMgrUsbProbeScanner(std::unique_ptr<ICfgMgr> cfgMgr) : m_cfgMgr(std::move(cfgMgr)) {}

    [[nodiscard]] Result<std::vector<UsbProbeDevice>> scan() override {
        return scanCfgMgr(*m_cfgMgr);
    }

private:
    std::unique_ptr<ICfgMgr> m_cfgMgr;
};

} // namespace

std::optional<std::uint32_t> parseUsbNumber(std::string_view text, unsigned base,
                                            std::uint32_t maximum) {
    if (text.empty()) {
        return std::nullopt;
    }
    std::uint64_t value = 0;
    for (const char c : text) {
        unsigned digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<unsigned>(c - '0');
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = static_cast<unsigned>(c - 'a') + 10U;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = static_cast<unsigned>(c - 'A') + 10U;
        } else {
            return std::nullopt;
        }
        value = (value * base) + digit;
        if (value > maximum) {
            return std::nullopt;
        }
    }
    return static_cast<std::uint32_t>(value);
}

Result<std::vector<UsbProbeDevice>> scanCfgMgr(ICfgMgr& cfgMgr) {
    auto ids = cfgMgr.presentUsbDeviceIds();
    if (!ids) {
        return std::unexpected(std::move(ids.error()));
    }
    std::vector<Group> groups;
    std::size_t nodes = 0;
    for (const std::string& id : *ids) {
        if (!isSegger(id)) {
            continue;
        }
        if (++nodes > maxSeggerNodes) {
            break;
        }
        std::string key = id;
        if (isInterface(id)) {
            if (auto parent = cfgMgr.parentId(id); parent && isSegger(*parent)) {
                key = std::move(*parent);
            }
        }
        auto group = std::ranges::find_if(
            groups, [&key](const Group& g) { return lower(g.key) == lower(key); });
        if (group == groups.end()) {
            if (groups.size() >= maxUsbProbeDevices) {
                continue;
            }
            groups.push_back(Group{.key = std::move(key), .nodes = {}});
            group = std::prev(groups.end());
        }
        group->nodes.push_back(Node{.status = cfgMgr.status(id).value_or(CfgMgrNodeStatus{}),
                                    .service = cfgMgr.service(id)});
    }
    std::vector<UsbProbeDevice> devices;
    devices.reserve(groups.size());
    for (const Group& group : groups) {
        devices.push_back(classify(group));
    }
    return devices;
}

std::unique_ptr<IUsbProbeScanner> cfgMgrUsbProbeScanner(std::unique_ptr<ICfgMgr> cfgMgr) {
    return std::make_unique<CfgMgrUsbProbeScanner>(std::move(cfgMgr));
}

} // namespace hwio::diag

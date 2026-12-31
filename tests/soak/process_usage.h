#pragma once

// Resources of this process for the soak tests (plan/features/0082 B1), read from /proc.

#include <cstddef>
#include <optional>

namespace hwio::soak {

struct ProcessUsage {
    std::size_t residentKib = 0;
    std::size_t threads = 0;
    std::size_t handles = 0; // open file descriptors
};

// nullopt where /proc/self does not exist (macOS, Windows).
[[nodiscard]] std::optional<ProcessUsage> processUsage();

} // namespace hwio::soak

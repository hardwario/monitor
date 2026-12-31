#include "process_usage.h"

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>

namespace hwio::soak {

std::optional<ProcessUsage> processUsage() {
    ProcessUsage usage;
    std::ifstream status("/proc/self/status");
    // "VmRSS:	   12345 kB", "Threads:	7"
    for (std::string key; status >> key;) {
        if (key == "VmRSS:") {
            status >> usage.residentKib;
        } else if (key == "Threads:") {
            status >> usage.threads;
        }
    }
    std::error_code error;
    const std::filesystem::directory_iterator descriptors("/proc/self/fd", error);
    if (error || usage.residentKib == 0 || usage.threads == 0) {
        return std::nullopt;
    }
    // Includes the descriptor of this listing itself: the same one more in every reading.
    usage.handles = static_cast<std::size_t>(std::distance(begin(descriptors), end(descriptors)));
    return usage;
}

} // namespace hwio::soak

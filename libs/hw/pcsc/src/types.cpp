#include "hwio/hw/pcsc/types.h"

#include <cstddef>
#include <format>
#include <ranges>
#include <string>
#include <string_view>

namespace hwio::hw::pcsc {

std::string_view quirkIdText(QuirkId id) noexcept {
    switch (id) {
    case QuirkId::Standard:
        return "standard";
    }
    return "standard";
}

std::string_view fieldRecoveryText(FieldRecovery recovery) noexcept {
    switch (recovery) {
    case FieldRecovery::RfDataObjects:
        return "rf-off-on";
    case FieldRecovery::AskUser:
        return "ask-user";
    }
    return "ask-user";
}

std::string tagIdText(const TagId& id) {
    std::string text;
    for (auto it : std::ranges::reverse_view(id)) {
        if (!text.empty()) {
            text += ' ';
        }
        text += std::format("{:02X}", std::to_integer<unsigned>(it));
    }
    return text;
}

} // namespace hwio::hw::pcsc

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace NemuLink {

constexpr std::uint8_t kReportId = 0x7E;
constexpr int kReportLength = 37;

struct BatteryStatus {
    unsigned count = 0;
    std::array<int, 2> percent = {-1, -1};
};

inline std::optional<BatteryStatus> ParseBattery(const std::vector<std::uint8_t>& report) {
    // Offsets include the HID report ID. A longer buffer can include HID padding.
    if (report.size() < kReportLength || report[0] != kReportId || report[1] != 1 || report[6] != 2 ||
        report[16] != 'N' || report[17] != 'M' || report[18] != 'L' || report[19] != 'K' ||
        report[20] != 0x42 || report[21] != 1 || (report[22] != 1 && report[22] != 2))
        return std::nullopt;

    BatteryStatus status;
    status.count = report[22];
    for (unsigned source = 0; source < status.count; ++source) {
        const unsigned bit = 1u << source;
        const bool known = (report[23] & bit) != 0;
        const bool connected = (report[24] & bit) != 0;
        const int level = report[25 + source];
        if ((known && level > 100) || (connected && !known))
            return std::nullopt;
        if (known && connected)
            status.percent[source] = level;
    }
    return status;
}

}  // namespace NemuLink

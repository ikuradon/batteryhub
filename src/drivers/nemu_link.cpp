// nemu-link split keyboard battery status over the 2.4 GHz dongle.
// Report layout references:
// https://github.com/sekigon-gonnoc/zmk-feature-nemu-link/tree/7472dd0/include/zmk/nemu_link
//   battery_status.h, hid_feature_report.h
// https://github.com/sekigon-gonnoc/zmk-feature-nemu-link/blob/7472dd0/src/hid/feature_report.c
// https://github.com/ikuradon/zmk/blob/nemu-link/app/include/zmk/hid.h
// nemu-link Studio WebHID client (battery status and left/right source mapping).
// Read-only: GET_FEATURE on report 0x7E. SET_FEATURE on this report changes pairing keys.

#include "drivers.h"
#include "nemu_link_protocol.h"

namespace {

constexpr USHORT kVid = 0x1D50;
constexpr USHORT kPid = 0x615E;
constexpr const wchar_t* kKeys[] = {L"nemu-link:left", L"nemu-link:right"};
constexpr const wchar_t* kSideNames[] = {L" Left", L" Right"};

std::wstring ProductName(const PollContext& ctx, const HidColl& collection) {
    auto name = HidProduct(collection);
    if (!name.empty()) return name;
    for (const auto& other : ctx.colls) {
        if (&other != &collection && other.vid == kVid && other.pid == kPid) {
            name = HidProduct(other);
            if (!name.empty()) return name;
        }
    }
    return L"nemu-link Dongle";
}

}  // namespace

void PollNemuLink(PollContext& ctx) {
    if (ctx.IsClaimed(kVid, kPid)) return;

    const auto collections = ctx.Find(kVid, kPid, [](const HidColl& c) {
        return c.page() == 0xFF00 && c.usage() == 0x0001 && c.featLen() >= NemuLink::kReportLength;
    });

    // Keep instance suffixes consistent for both halves even when a half is disconnected.
    // StableKey only considers connected entries when it checks for a collision.
    std::array<unsigned, 2> instances{};
    for (const auto* collection : collections) {
        HidDev device;
        std::vector<BYTE> report;
        if (!device.OpenFeatureOnly(*collection) || !device.GetFeature(NemuLink::kReportId, report)) continue;
        const auto battery = NemuLink::ParseBattery(report);
        if (!battery) continue;

        const auto name = ProductName(ctx, *collection);
        const bool split = battery->count == 2;
        const auto instance = ++instances[battery->count - 1];
        const auto suffix = instance == 1 ? L"" : L"#" + std::to_wstring(instance);
        for (unsigned source = 0; source < battery->count; ++source) {
            DeviceStatus status;
            status.key = ctx.StableKey((split ? kKeys[source] : L"nemu-link") + suffix);
            status.name = name + (split ? kSideNames[source] : L"");
            status.kind = DeviceKind::Keyboard;
            status.via = L"2.4 GHz receiver";
            status.percent = battery->percent[source];
            status.connected = status.percent >= 0;
            ctx.Add(status, kVid, kPid);
        }
    }
}

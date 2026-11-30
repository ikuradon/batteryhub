// Production nemu-link poller with a simulated HID transport.
#include "../src/drivers/drivers.h"
#include "../src/drivers/nemu_link_protocol.h"

#include <algorithm>
#include <cstdio>

namespace {

int failures = 0;
int opens = 0;
int featureGets = 0;
bool openOk = true;
bool getOk = true;
std::vector<std::vector<BYTE>> replies;

void Check(bool ok, const char* expression, int line) {
    if (ok) return;
    std::printf("FAIL nemu-link:%d %s\n", line, expression);
    ++failures;
}
#define CHECK(x) Check((x), #x, __LINE__)

std::vector<BYTE> Battery() {
    std::vector<BYTE> reply(37, 0);
    reply[0] = 0x7E;
    reply[1] = 1;
    reply[6] = 2;
    reply[16] = 'N';
    reply[17] = 'M';
    reply[18] = 'L';
    reply[19] = 'K';
    reply[20] = 0x42;
    reply[21] = 1;
    reply[22] = 2;
    reply[23] = 3;
    reply[24] = 3;
    reply[25] = 80;
    reply[26] = 55;
    return reply;
}

PollContext Context() {
    opens = featureGets = 0;
    openOk = getOk = true;
    replies = {Battery()};
    HidColl c;
    c.vid = 0x1D50;
    c.pid = 0x615E;
    c.caps.UsagePage = 0xFF00;
    c.caps.Usage = 1;
    c.caps.FeatureReportByteLength = 37;
    c.product = L"nemu-link Dongle";
    PollContext ctx;
    ctx.colls = {c};
    return ctx;
}

void CheckStatus(const DeviceStatus& s, const wchar_t* key, const wchar_t* name, int percent) {
    CHECK(s.key == key);
    CHECK(s.name == name);
    CHECK(s.kind == DeviceKind::Keyboard);
    CHECK(s.via == L"2.4 GHz receiver");
    CHECK(s.percent == percent);
    CHECK(s.connected == (percent >= 0));
}

void CheckIgnored(PollContext& ctx, int expectedOpens, int expectedGets) {
    PollNemuLink(ctx);
    CHECK(ctx.out.empty() && ctx.claimed.empty());
    CHECK(opens == expectedOpens && featureGets == expectedGets);
}

}  // namespace

bool HidDev::OpenFeatureOnly(const HidColl&) { ++opens; return openOk; }
void HidDev::Close() {}
bool HidDev::GetFeature(BYTE reportId, std::vector<BYTE>& out) {
    CHECK(reportId == 0x7E);
    const auto index = static_cast<size_t>(featureGets++);
    if (!getOk || index >= replies.size()) return false;
    out = replies[index];
    return true;
}
bool HidDev::SetFeature(const std::vector<BYTE>&) { CHECK(false && "unexpected SET_FEATURE"); return false; }
bool HidDev::Write(const std::vector<BYTE>&, int) { CHECK(false && "unexpected write"); return false; }
std::wstring HidProduct(const HidColl& c) { return c.product; }

int main() {
    auto ctx = Context();
    PollNemuLink(ctx);
    CHECK(ctx.IsClaimed(0x1D50, 0x615E));
    CHECK(opens == 1 && featureGets == 1 && ctx.out.size() == 2);
    if (ctx.out.size() == 2) {
        CheckStatus(ctx.out[0], L"nemu-link:left", L"nemu-link Dongle Left", 80);
        CheckStatus(ctx.out[1], L"nemu-link:right", L"nemu-link Dongle Right", 55);
    }

    for (bool known : {true, false}) {
        ctx = Context();
        replies[0][23] = known ? 3 : 1;
        replies[0][24] = 1;
        replies[0][26] = known ? 55 : 255;
        PollNemuLink(ctx);
        CHECK(ctx.IsClaimed(0x1D50, 0x615E) && ctx.out.size() == 2);
        if (ctx.out.size() == 2) {
            CheckStatus(ctx.out[0], L"nemu-link:left", L"nemu-link Dongle Left", 80);
            CheckStatus(ctx.out[1], L"nemu-link:right", L"nemu-link Dongle Right", -1);
        }
    }

    ctx = Context();
    ctx.colls[0].product.clear();
    auto sibling = ctx.colls[0];
    sibling.caps.UsagePage = 1;
    sibling.product = L"Custom Dongle";
    ctx.colls.push_back(sibling);
    replies[0][22] = 1;
    replies[0][23] = replies[0][24] = 1;
    PollNemuLink(ctx);
    CHECK(ctx.out.size() == 1 && opens == 1);
    if (ctx.out.size() == 1) CheckStatus(ctx.out[0], L"nemu-link", L"Custom Dongle", 80);

    ctx = Context();
    ctx.colls[0].product.clear();
    ctx.colls[0].caps.FeatureReportByteLength = 64;
    replies[0].resize(64);
    replies[0][25] = 0;
    replies[0][26] = 100;
    PollNemuLink(ctx);
    CHECK(ctx.out.size() == 2);
    if (ctx.out.size() == 2) {
        CheckStatus(ctx.out[0], L"nemu-link:left", L"nemu-link Dongle Left", 0);
        CheckStatus(ctx.out[1], L"nemu-link:right", L"nemu-link Dongle Right", 100);
    }

    const std::pair<size_t, BYTE> malformed[] = {
        {0, 0x7C}, {1, 2}, {6, 1}, {16, 'X'}, {20, 0}, {21, 2},
        {22, 0}, {22, 3}, {26, 101}, {23, 1},
    };
    for (const auto& [offset, byte] : malformed) {
        ctx = Context();
        replies[0][offset] = byte;
        CHECK(!NemuLink::ParseBattery(replies[0]));
        CheckIgnored(ctx, 1, 1);
    }
    ctx = Context();
    std::fill(replies[0].begin() + 20, replies[0].end(), 0);
    CheckIgnored(ctx, 1, 1);
    ctx = Context();
    replies[0].resize(36);
    CheckIgnored(ctx, 1, 1);

    for (int field = 0; field < 5; ++field) {
        ctx = Context();
        auto& c = ctx.colls[0];
        switch (field) {
            case 0: c.vid = 0x1D51; break;
            case 1: c.pid = 0x615F; break;
            case 2: c.caps.UsagePage = 0xFF01; break;
            case 3: c.caps.Usage = 2; break;
            case 4: c.caps.FeatureReportByteLength = 36; break;
        }
        CheckIgnored(ctx, 0, 0);
    }
    ctx = Context();
    ctx.Claim(0x1D50, 0x615E);
    PollNemuLink(ctx);
    CHECK(ctx.out.empty() && opens == 0 && featureGets == 0);

    ctx = Context();
    openOk = false;
    CheckIgnored(ctx, 1, 0);
    ctx = Context();
    getOk = false;
    CheckIgnored(ctx, 1, 1);

    ctx = Context();
    auto second = ctx.colls[0];
    second.path = L"second-dongle";
    ctx.colls.push_back(second);
    replies[0][24] = 1;
    replies.push_back(Battery());
    PollNemuLink(ctx);
    CHECK(opens == 2 && featureGets == 2 && ctx.out.size() == 4);
    if (ctx.out.size() == 4) {
        CheckStatus(ctx.out[1], L"nemu-link:right", L"nemu-link Dongle Right", -1);
        CheckStatus(ctx.out[2], L"nemu-link:left#2", L"nemu-link Dongle Left", 80);
        CheckStatus(ctx.out[3], L"nemu-link:right#2", L"nemu-link Dongle Right", 55);
    }

    if (failures) return 1;
    std::puts("nemu-link driver tests passed.");
}

// The real-time turn timer (h3/adv/turn_duration.h) against the image's CTurnDuration on g_turnDuration: random
// states (durations from the lobby's table, 0, odd values; started, paused, warned) and random operation sequences -
// isOn, isExpired, checkForWarning, isClose, clear, setDuration, start, pause, resume - with the clock moved between
// them, g_inCampaign and g_currentPlayer (none, a local human, a computer, a remote human) varied. After every operation
// the result, the whole object (0x14 bytes), the warnings put into the chat line (the line and its value) and the clock
// (the number of time reads) must be equal.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/adv/turn_duration.h"
#include "test.h"

using h3::adv::TurnDuration;
using h3::adv::TurnDurationWorld;

namespace {

namespace td {  // GOG addresses
constexpr uint32_t kIsOn = 0x557a80, kIsExpired = 0x557aa0, kCheckForWarning = 0x557af0, kIsClose = 0x557d00;
constexpr uint32_t kClear = 0x557d60, kSetDuration = 0x557d70, kStart = 0x557d90, kPause = 0x557dd0;
constexpr uint32_t kResume = 0x557df0, kTurnDurationMsg = 0x553960;
constexpr uint32_t kTurnDuration = 0x69d630, kInCampaign = 0x69774c, kCurrentPlayer = 0x69ccb0, kGeneralText = 0x6a5d5c;
constexpr uint32_t kTimeGetTimeImport = 0x63a354;
}  // namespace td

uint32_t g_now = 0;
int g_reads = 0;
uint32_t __stdcall TestTime() {
    ++g_reads;
    return g_now;
}

std::vector<std::string> g_refWarnings;
std::vector<std::string> g_lineNames;
std::vector<const char*> g_lines;
alignas(4) uint8_t g_text[0x40];

std::string Warning(int line, double minutes, int seconds) {
    char buf[96];
    if (line == h3::adv::kTextTurnMinutesRemainingFormat)
        std::snprintf(buf, sizeof buf, "%d %.9g", line, minutes);
    else if (line == h3::adv::kTextTurnSecondsRemainingFormat)
        std::snprintf(buf, sizeof buf, "%d %d", line, seconds);
    else
        std::snprintf(buf, sizeof buf, "%d", line);
    return buf;
}

// CChatManager::turnDurationMsg(this, format, ...) (cdecl): the format is one of the fake genrltxt lines; the vararg
// is a double (the minutes) or an int (the seconds).
void __cdecl RecTurnDurationMsg(void*, const char* format, ...) {
    int line = -1;
    for (size_t i = 0; i < g_lines.size(); ++i)
        if (g_lines[i] == format) line = int(i);
    va_list a;
    va_start(a, format);
    double minutes = 0;
    int seconds = 0;
    if (line == h3::adv::kTextTurnMinutesRemainingFormat) minutes = va_arg(a, double);
    if (line == h3::adv::kTextTurnSecondsRemainingFormat) seconds = va_arg(a, int);
    va_end(a);
    g_refWarnings.push_back(Warning(line, minutes, seconds));
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

}  // namespace

TEST(Diff_TurnDuration) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using uistand::At;
    g_lineNames.assign(700, "");
    for (size_t i = 0; i < g_lineNames.size(); ++i) g_lineNames[i] = "line " + std::to_string(i);
    g_lines.clear();
    for (const std::string& s : g_lineNames) g_lines.push_back(s.c_str());
    std::memset(g_text, 0, sizeof g_text);
    {
        const uint32_t p = uint32_t(uintptr_t(g_lines.data()));
        std::memcpy(g_text + 0x20, &p, 4);
    }
    uint8_t saved[0x14], savedCampaign = At<uint8_t>(td::kInCampaign);
    std::memcpy(saved, &At<uint8_t>(td::kTurnDuration), sizeof saved);
    const uint32_t savedPlayer = At<uint32_t>(td::kCurrentPlayer), savedText = At<uint32_t>(td::kGeneralText);
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    {
        const uint32_t clock = uint32_t(uintptr_t(&TestTime));
        std::vector<uint8_t> slot(4);
        std::memcpy(slot.data(), &clock, 4);
        patches.push_back(std::make_unique<uistand::BytePatch>(td::kTimeGetTimeImport, slot));
    }
    patches.push_back(std::make_unique<uistand::BytePatch>(
        td::kTurnDurationMsg, uistand::Jump(td::kTurnDurationMsg, reinterpret_cast<const void*>(&RecTurnDurationMsg))));
    At<uint32_t>(td::kGeneralText) = uint32_t(uintptr_t(g_text));
    alignas(4) static uint8_t player[0x168];

    static const uint32_t kMinutes[11] = {1, 2, 4, 6, 8, 10, 15, 20, 25, 30, 0};
    std::mt19937 r(5150);
    int bad = 0, ops = 0, warnings = 0, expired = 0;
    const int n = test::Cases(4000);
    for (int c = 0; c < n && bad < 8; ++c) {
        TurnDuration mine;
        const int kind = Between(r, 0, 9);
        mine.currDuration = kind < 7 ? kMinutes[Between(r, 0, 10)] * 60000 : kind == 7 ? uint32_t(r()) : uint32_t(Between(r, 0, 300000));
        g_now = uint32_t(r()) % 2 ? uint32_t(Between(r, 1, 100000000)) : uint32_t(r());
        auto field = [&r](uint32_t near) {
            switch (Between(r, 0, 3)) {
            case 0: return 0u;
            case 1: return near - uint32_t(Between(r, 0, 2000000));
            case 2: return uint32_t(Between(r, 0, 2000000));
            default: return uint32_t(r());
            }
        };
        mine.turnStartTime = field(g_now);
        mine.lastWarned = field(g_now);
        mine.nextWarning = field(mine.currDuration);
        mine.pauseTime = r() % 3 ? 0 : field(g_now);
        TurnDurationWorld w;
        w.inCampaign = r() % 6 == 0;
        const int playerKind = Between(r, 0, 4);  // 0 none, 1-2 local human, 3 computer, 4 remote human
        w.hasCurrentPlayer = playerKind != 0;
        w.currentPlayerLocalHuman = playerKind == 1 || playerKind == 2;
        std::memset(player, 0, sizeof player);
        player[0xe1] = uint8_t(playerKind == 1 || playerKind == 2 || playerKind == 3);  // m_isLocal
        player[0xe2] = uint8_t(playerKind == 1 || playerKind == 2 || playerKind == 4);  // m_isHuman
        At<uint32_t>(td::kCurrentPlayer) = playerKind ? uint32_t(uintptr_t(player)) : 0;
        At<uint8_t>(td::kInCampaign) = uint8_t(w.inCampaign);
        std::vector<std::string> myWarnings;
        w.time = [] { return TestTime(); };
        w.warn = [&myWarnings](int line, double minutes, int seconds) { myWarnings.push_back(Warning(line, minutes, seconds)); };
        // One case in four aims checkForWarning at a remainder the drawn fields rarely give: 1..1.999 s ("one second"),
        // 29 s (announced as 30), 60..72 s (the "one minute" band above a minute), or any time left; the warning is
        // due, the player a local human, the timer running, and the first operation is the check.
        const bool aimed = r() % 4 == 0;
        if (aimed) {
            mine.currDuration = kMinutes[Between(r, 0, 9)] * 60000;
            static const int kLeft[4][2] = {{1000, 1999}, {29000, 29999}, {60001, 72000}, {0, 1800000}};
            const int* band = kLeft[Between(r, 0, 3)];
            const uint32_t left = uint32_t(Between(r, band[0], band[1]));
            mine.turnStartTime = g_now + left - mine.currDuration;
            if (mine.turnStartTime == 0) mine.turnStartTime = 1;
            mine.nextWarning = uint32_t(Between(r, 1, 5000));
            mine.lastWarned = g_now - mine.nextWarning - uint32_t(Between(r, 0, 3));
            if (mine.lastWarned == 0) mine.lastWarned = 1;
            mine.pauseTime = 0;
            w.inCampaign = false;
            w.hasCurrentPlayer = w.currentPlayerLocalHuman = true;
            At<uint8_t>(td::kInCampaign) = 0;
            player[0xe1] = player[0xe2] = 1;
            At<uint32_t>(td::kCurrentPlayer) = uint32_t(uintptr_t(player));
        }
        std::memcpy(&At<uint8_t>(td::kTurnDuration), &mine, sizeof mine);
        uint8_t* const obj = &At<uint8_t>(td::kTurnDuration);
        for (int k = Between(r, 1, 40), first = 1; k > 0 && bad < 8; --k, first = 0) {
            const int op = aimed && first ? 3 : Between(r, 0, 12);
            const uint32_t arg = r() % 2 ? uint32_t(Between(r, 0, 70000)) : kMinutes[Between(r, 0, 10)] * 60000;
            g_refWarnings.clear();
            myWarnings.clear();
            const uint32_t t0 = g_now;
            g_reads = 0;
            uint32_t refResult = 0;
            switch (op) {
            case 0: refResult = ref::CallThis<uint32_t>(td::kIsOn, obj) & 0xff; break;
            case 1: case 2: refResult = ref::CallThis<uint32_t>(td::kIsExpired, obj) & 0xff; break;
            case 3: case 4: case 5: ref::CallThis<void>(td::kCheckForWarning, obj); break;
            case 6: refResult = ref::CallThis<uint32_t>(td::kIsClose, obj, arg) & 0xff; break;
            case 7: ref::CallThis<void>(td::kClear, obj); break;
            case 8: ref::CallThis<void>(td::kSetDuration, obj, arg); break;
            case 9: case 10: ref::CallThis<void>(td::kStart, obj); break;
            case 11: ref::CallThis<void>(td::kPause, obj); break;
            default: ref::CallThis<void>(td::kResume, obj); break;
            }
            const int refReads = g_reads;
            g_now = t0;
            g_reads = 0;
            uint32_t myResult = 0;
            switch (op) {
            case 0: myResult = mine.IsOn(w); break;
            case 1: case 2: myResult = mine.IsExpired(w); break;
            case 3: case 4: case 5: mine.CheckForWarning(w); break;
            case 6: myResult = mine.IsClose(w, arg); break;
            case 7: mine.Clear(); break;
            case 8: mine.SetDuration(arg); break;
            case 9: case 10: mine.Start(w); break;
            case 11: mine.Pause(w); break;
            default: mine.Resume(w); break;
            }
            ++ops;
            if (op == 1 || op == 2) expired += int(myResult);
            warnings += int(myWarnings.size());
            std::string d;
            if (refResult != myResult) d = "result " + std::to_string(refResult) + " vs " + std::to_string(myResult);
            else if (std::memcmp(obj, &mine, sizeof mine) != 0) d = "the object";
            else if (g_refWarnings != myWarnings)
                d = "warnings " + (g_refWarnings.empty() ? std::string("-") : g_refWarnings[0]) + " vs " +
                    (myWarnings.empty() ? std::string("-") : myWarnings[0]);
            else if (refReads != g_reads) d = "time reads " + std::to_string(refReads) + " vs " + std::to_string(g_reads);
            if (!d.empty()) {
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " op " + std::to_string(op) + ": " + d);
                ++bad;
            }
            g_now += r() % 4 == 0 ? uint32_t(Between(r, 0, 200000)) : uint32_t(Between(r, 0, 3000));
        }
    }
    patches.clear();
    std::memcpy(&At<uint8_t>(td::kTurnDuration), saved, sizeof saved);
    At<uint8_t>(td::kInCampaign) = savedCampaign;
    At<uint32_t>(td::kCurrentPlayer) = savedPlayer;
    At<uint32_t>(td::kGeneralText) = savedText;
    std::printf("  %d operations, %d expired, %d warnings\n", ops, expired, warnings);
    CHECK(warnings > 0);
    CHECK(expired > 0);
    CHECK_EQ(bad, 0);
}

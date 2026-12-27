// OORR-Q7-8: hero::checkLevel GOG 0x4da720's g_dialogDeadline in a multiplayer game. game::isMultiplayer 0x4cec90 is
// g_remoteOn || g_mpNetProtocol == MP_HOTSEAT, so an ordinary Hot Seat game takes the isExpired call (0x4daa71/7b,
// 0x4daae8/af2, 0x4dabfc/c06) on every human level-up and, when a turn duration is set and has run out, the 15000 ms
// store (0x4daa7f, 0x4daaf6, 0x4dac0a) in all three window arms. 0x4daa39 (g_remoteOn's isLocalHuman) has no effect: its
// result is discarded. Ours: the app's levelUp (src/app/adventure.cpp) passes remoteOn || hotseat and
// TurnDuration::IsExpired to CheckLevelDeadline. isExpired tests m_pauseTime with `test eax,eax; ja` (GOG 0x557ac5):
// unsigned, so the decomp's `m_pauseTime <= 0` is ours `pauseTime == 0`.
#include <cstdint>

#include "h3/adv/turn_duration.h"
#include "h3/ui/screens/level_up.h"
#include "test.h"

using h3::adv::TurnDuration;
using h3::adv::TurnDurationWorld;
using h3::ui::screens::CheckLevelDeadline;
using h3::ui::screens::kCheckLevelExpiredDeadline;

namespace {
// The app's composition: the gate (g_remoteOn || hot seat) and the turn timer's isExpired.
uint32_t AppDeadline(uint32_t deadline, bool remoteOn, bool hotseat, const TurnDuration& td, const TurnDurationWorld& w) {
    return CheckLevelDeadline(deadline, remoteOn || hotseat, [&] { return td.IsExpired(w); });
}
}  // namespace

TEST(CheckLevel_MultiplayerDeadline) {
    uint32_t now = 100000;
    TurnDurationWorld w;
    w.time = [&] { return now; };
    TurnDuration td;
    td.SetDuration(60000);
    td.turnStartTime = 30000;  // 70 s ago: past the minute
    CHECK(td.IsExpired(w));
    // Hot seat, the timer run out: every window arm stores 15000 (whatever the constructor's deadline was).
    for (const uint32_t before : {0u, 2000u, 15000u, 0xFFFFFFFFu})
        CHECK_EQ(AppDeadline(before, false, true, td, w), kCheckLevelExpiredDeadline);
    // A network game, the same.
    CHECK_EQ(AppDeadline(0, true, false, td, w), kCheckLevelExpiredDeadline);
    // Neither: isMultiplayer false, isExpired not called, the deadline kept.
    bool called = false;
    CHECK_EQ(CheckLevelDeadline(1234, false, [&] { called = true; return true; }), 1234u);
    CHECK(!called);
    // Not past the duration yet: kept.
    now = 80000;  // 50 s
    CHECK(!td.IsExpired(w));
    CHECK_EQ(AppDeadline(0, false, true, td, w), 0u);
    // Exactly at the duration: `cmp; jbe` - not expired.
    now = 90000;
    CHECK(!td.IsExpired(w));
    now = 90001;
    CHECK(td.IsExpired(w));
    // The turn not started (turnStartTime 0), paused, no duration, a campaign, another seat's turn: not expired.
    TurnDuration t2 = td;
    t2.turnStartTime = 0;
    CHECK_EQ(AppDeadline(7, false, true, t2, w), 7u);
    t2 = td;
    t2.pauseTime = 1;
    CHECK_EQ(AppDeadline(7, false, true, t2, w), 7u);
    t2.pauseTime = 0x80000000u;  // unsigned: a "negative" pause time is a pause too
    CHECK_EQ(AppDeadline(7, false, true, t2, w), 7u);
    t2 = td;
    t2.currDuration = 0;
    CHECK_EQ(AppDeadline(7, false, true, t2, w), 7u);
    TurnDurationWorld campaign = w;
    campaign.inCampaign = true;
    CHECK_EQ(AppDeadline(7, false, true, td, campaign), 7u);
    TurnDurationWorld remoteSeat = w;
    remoteSeat.currentPlayerLocalHuman = false;
    CHECK_EQ(AppDeadline(7, false, true, td, remoteSeat), 7u);
    // No current player: isExpired goes on (the `test ecx,ecx; je` past isLocalHuman).
    TurnDurationWorld noPlayer = remoteSeat;
    noPlayer.hasCurrentPlayer = false;
    CHECK_EQ(AppDeadline(7, false, true, td, noPlayer), kCheckLevelExpiredDeadline);
}

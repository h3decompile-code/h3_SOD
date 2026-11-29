#pragma once
// The real-time turn timer (homm3-decomp remote.cpp; GOG addresses): CTurnDuration, the global g_turnDuration 0x69d630
// (0x14 bytes; the constructor 0x5522b0 leaves nextWarning alone).
//   isOn 0x557a80, isExpired 0x557aa0, checkForWarning 0x557af0, isClose 0x557d00, clear 0x557d60, setDuration
//   0x557d70, start 0x557d90, pause 0x557dd0, resume 0x557df0 (addTime is inlined into resume).
// The lobby sets the duration (updateTurnDuration, expanded in beginNewGame / beginSavedGame: g_turnDurationMinutes
// [setup's index] * 60000; the index 10, "unlimited", is 0 there); a local human's turn starts it
// (advManager::startLocalPlayerTurn, oldmain before the executive loop), game::nextPlayer and resetGame clear it.
// While it runs, advManager::main ends an expired turn (the expiry notice, clear, nextPlayer), CAdvPopup's and
// normalDialog's handlers close their windows, and the 60 ms poll (pollSound's g_timers[5] arm) calls
// checkForWarning, which puts the minutes or seconds left into the chat line.
#include <cstdint>
#include <functional>

namespace h3::adv {

// genrltxt.txt lines checkForWarning formats.
enum TurnDurationText : int {
    kTextTurnTimeExpired = 202,           // advManager::main's notice
    kTextTurnOneSecondRemaining = 627,
    kTextTurnSecondsRemainingFormat = 628,  // "%d"
    kTextTurnOneMinuteRemaining = 629,
    kTextTurnMinutesRemainingFormat = 630,  // "%.1f"-like: the minutes as a double
};

struct TurnDurationWorld {
    std::function<uint32_t()> time;  // GameTime::get 0x4f82e0 (timeGetTime): every call is a call of the original's
    bool inCampaign = false;          // g_inCampaign 0x69774c
    // g_currentPlayer: null (no player yet) or the player, and whether it is a local human (playerData::isLocalHuman
    // 0x4bad80).
    bool hasCurrentPlayer = true;
    bool currentPlayerLocalHuman = true;
    // g_chatMan.turnDurationMsg(text, value): the genrltxt line and, for the formats, the value (the minutes as the
    // double the vararg carries, or the seconds).
    std::function<void(int line, double minutes, int seconds)> warn;
};

struct TurnDuration {
    uint32_t lastWarned = 0;     // +0x0 m_lastWarned
    uint32_t turnStartTime = 0;  // +0x4 m_turnStartTime
    uint32_t currDuration = 0;   // +0x8 m_currDuration (ms; 0: off)
    uint32_t nextWarning = 0;    // +0xc m_nextWarning
    uint32_t pauseTime = 0;      // +0x10 m_pauseTime

    // isOn: a duration set and not in a campaign.
    bool IsOn(const TurnDurationWorld& w) const;
    // isExpired: no current player or a local human's, on, not paused, started and past the duration.
    bool IsExpired(const TurnDurationWorld& w) const;
    // checkForWarning: when the next warning is due, the time left into the chat line and the next warning's delay
    // (half the duration, the last minute, the last ten seconds, then every second until two seconds are left).
    void CheckForWarning(const TurnDurationWorld& w);
    // isClose(howClose): on, started, not paused and less than howClose ms left.
    bool IsClose(const TurnDurationWorld& w, uint32_t howClose) const;
    void Clear() { nextWarning = lastWarned = turnStartTime = 0; }
    void SetDuration(uint32_t ms) {
        turnStartTime = 0;
        currDuration = ms;
    }
    // start: when on, the start and the last warning now; the first warning after a quarter (more than a minute) or
    // half of the duration.
    void Start(const TurnDurationWorld& w);
    void AddTime(uint32_t howMuch) {
        turnStartTime += howMuch;
        lastWarned += howMuch;
    }
    void Pause(const TurnDurationWorld& w);
    void Resume(const TurnDurationWorld& w);
};

}  // namespace h3::adv

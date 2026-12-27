#include "h3/adv/turn_duration.h"

namespace h3::adv {

// CTurnDuration::isOn GOG 0x557a80.
bool TurnDuration::IsOn(const TurnDurationWorld& w) const {
    if (currDuration == 0) return false;
    if (w.inCampaign) return false;
    return true;
}

// CTurnDuration::isExpired GOG 0x557aa0.
bool TurnDuration::IsExpired(const TurnDurationWorld& w) const {
    // playerData::isLocalHuman 0x4bad80 is the world's flag.
    // host: time — GameTime::get GOG 0x4f82e0 (w.time(): every call is a call of the original's)
    if ((!w.hasCurrentPlayer || w.currentPlayerLocalHuman) && IsOn(w) && pauseTime == 0) {
        const uint32_t startTime = turnStartTime;
        if (startTime > 0 && w.time() - startTime > currDuration) return true;
    }
    return false;
}

// CTurnDuration::checkForWarning GOG 0x557af0 (g_chatMan.turnDurationMsg 0x553960 is the world's warn,
// playerData::isLocalHuman 0x4bad80 its flag).
// host: time — GameTime::get GOG 0x4f82e0 (w.time(): every call is a call of the original's)
void TurnDuration::CheckForWarning(const TurnDurationWorld& w) {
    if (!IsOn(w)) return;
    if (nextWarning == 0 || turnStartTime == 0 || lastWarned == 0) return;
    if (!w.hasCurrentPlayer || !w.currentPlayerLocalHuman) return;
    if (pauseTime > 0) return;
    const uint32_t currTime = w.time();
    const uint32_t last = lastWarned;
    if (w.time() - last < nextWarning) return;  // GameTime::elapsedSince
    const int32_t timeLeft = int32_t(turnStartTime - currTime + currDuration);
    if (timeLeft < 0) {
        nextWarning = 0;
        return;
    }
    if (timeLeft > 60000) {
        const float minutes = float(timeLeft) / 60000.0f;
        if (minutes >= 0.8 && minutes <= 1.2)
            w.warn(kTextTurnOneMinuteRemaining, 0, 0);
        else
            w.warn(kTextTurnMinutesRemainingFormat, double(minutes), 0);
    } else {
        int seconds = timeLeft / 1000;
        if (seconds == 29) seconds = 30;  // a 29-second remainder is announced as the 30-second mark
        if (seconds == 1)
            w.warn(kTextTurnOneSecondRemaining, 0, 0);
        else
            w.warn(kTextTurnSecondsRemainingFormat, 0, seconds);
    }
    lastWarned = currTime;
    // timeLeft is compared with the unsigned half as an unsigned value (it is not negative here).
    if (uint32_t(timeLeft) > currDuration / 2 && ((currDuration >> 1) << 1) > 120000)
        nextWarning = currDuration / 2;
    else if (timeLeft > 60000)
        nextWarning = turnStartTime - currTime + currDuration - 60000;
    else if (timeLeft > 10000)
        nextWarning = turnStartTime - currTime + currDuration - 10000;
    else if (timeLeft >= 2000)
        nextWarning = 1000;
    else
        nextWarning = 0;
}

// CTurnDuration::isClose GOG 0x557d00.
// host: time — GameTime::get GOG 0x4f82e0 (w.time(): every call is a call of the original's)
bool TurnDuration::IsClose(const TurnDurationWorld& w, uint32_t howClose) const {
    if (!IsOn(w)) return false;
    if (turnStartTime == 0 || pauseTime != 0) return false;
    if (w.time() + howClose <= turnStartTime + currDuration) return false;
    return true;
}

// CTurnDuration::start GOG 0x557d90.
// host: time — GameTime::get GOG 0x4f82e0 (w.time(): every call is a call of the original's)
void TurnDuration::Start(const TurnDurationWorld& w) {
    if (!IsOn(w)) return;
    lastWarned = turnStartTime = w.time();
    nextWarning = 0;
    nextWarning = currDuration > 60000 ? currDuration / 4 : currDuration / 2;
}

// CTurnDuration::pause GOG 0x557dd0.
// host: time — GameTime::get GOG 0x4f82e0 (w.time(): every call is a call of the original's)
void TurnDuration::Pause(const TurnDurationWorld& w) {
    if (turnStartTime != 0) pauseTime = w.time();
}

// CTurnDuration::resume GOG 0x557df0 (addTime inlined).
// host: time — GameTime::get GOG 0x4f82e0 (w.time(): every call is a call of the original's)
void TurnDuration::Resume(const TurnDurationWorld& w) {
    const uint32_t pausedAt = pauseTime;
    if (pausedAt != 0 && turnStartTime != 0) {
        const uint32_t pausedFor = w.time() - pausedAt;
        pauseTime = 0;
        AddTime(pausedFor);
    }
}

}  // namespace h3::adv

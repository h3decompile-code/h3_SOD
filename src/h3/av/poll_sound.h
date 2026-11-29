#pragma once
// pollSound GOG 0x4ed490 (kb.cpp): the poll every wait loop of the game runs. Despite its name it plays nothing: under
// a re-entry latch it lets the mouse manager move the cursor, every 200 ms (110 in a battle) steps the adventure map's
// animated colours (water, lava, the rivers) and every 60 ms polls the network and the turn timer's warning.
// The globals are the caller's (PollSoundState); everything the poll calls is the host's.
#include <cstdint>

namespace h3::av {

// The adventure manager's tilesets whose palettes cycle (g_advManager +0x80, +0x7c, +0x8c, +0x94, +0x98).
enum class CycleSprite { Ground8, Ground7, River1, River3, River4 };

struct PollSoundState {
    int32_t inPollSound = 0;       // g_inPollSound GOG 0x699578
    uint32_t colorCycleTimer = 0;  // g_timers[7] GOG 0x6989b4
    uint32_t remoteTimer = 0;      // g_timers[5] GOG 0x6989ac
};

class PollSoundHost {
public:
    virtual ~PollSoundHost() = default;
    virtual void CheckMouseUpdate() = 0;     // mouseManager::checkUpdate GOG 0x50d680
    virtual uint32_t Time() = 0;             // GameTime::get GOG 0x4f82e0 (read again for each deadline)
    virtual int32_t CombatActive() = 0;      // g_combatActive GOG 0x698a18 (1 and 3: the battle's faster cycle)
    virtual bool ColorCyclingEnabled() = 0;  // g_colorCyclingEnabled GOG 0x67f574
    virtual bool HasSprite(CycleSprite s) = 0;
    virtual void ColorCycle(CycleSprite s, int32_t first, int32_t last) = 0;  // CSprite::ColorCycle GOG 0x47bcd0 (-1)
    virtual void PollRemote() = 0;           // pollRemote GOG 0x5546b0
    virtual void CheckTurnWarning() = 0;     // CTurnDuration::checkForWarning GOG 0x557af0 on g_turnDuration
};

void PollSound(PollSoundState& s, PollSoundHost& h);

}  // namespace h3::av

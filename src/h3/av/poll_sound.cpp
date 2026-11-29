#include "h3/av/poll_sound.h"

namespace h3::av {

namespace {
// GameTime::isPast: the elapsed time since the deadline, signed (a deadline past the clock's wrap still compares).
bool IsPast(PollSoundHost& h, uint32_t deadline) { return int32_t(h.Time() - deadline) >= 0; }
}  // namespace

// pollSound GOG 0x4ed490.
void PollSound(PollSoundState& s, PollSoundHost& h) {
    if (s.inPollSound) return;
    s.inPollSound = 1;
    h.CheckMouseUpdate();
    if (IsPast(h, s.colorCycleTimer)) {
        const int32_t combat = h.CombatActive();
        s.colorCycleTimer = h.Time() + (combat == 1 || combat == 3 ? 110 : 200);
        if (h.ColorCyclingEnabled()) {
            if (h.HasSprite(CycleSprite::Ground8)) {
                h.ColorCycle(CycleSprite::Ground8, 0xe5, 0xf0);
                h.ColorCycle(CycleSprite::Ground8, 0xf2, 0xfd);
            }
            if (h.HasSprite(CycleSprite::Ground7)) h.ColorCycle(CycleSprite::Ground7, 0xf6, 0xfe);
            if (h.HasSprite(CycleSprite::River1)) {
                h.ColorCycle(CycleSprite::River1, 0xb7, 0xc2);
                h.ColorCycle(CycleSprite::River1, 0xc3, 0xc8);
            }
            if (h.HasSprite(CycleSprite::River3)) {
                h.ColorCycle(CycleSprite::River3, 0xe4, 0xef);
                h.ColorCycle(CycleSprite::River3, 0xb7, 0xbc);
                h.ColorCycle(CycleSprite::River3, 0xf0, 0xf5);
            }
            if (h.HasSprite(CycleSprite::River4)) h.ColorCycle(CycleSprite::River4, 0xf0, 0xf8);
        }
    }
    if (IsPast(h, s.remoteTimer)) {
        s.remoteTimer = h.Time() + 60;
        h.PollRemote();
        h.CheckTurnWarning();
    }
    s.inPollSound = 0;
}

}  // namespace h3::av

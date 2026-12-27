#pragma once
// The choice of HD Mod's "Invite a Hero" (HD.UI.Tavern.InviteHero; ui/screens/hd_tavern_invite.cpp): the next hero of the
// local player's tavern. HD's own globals (HD_SOD.dll 0x01119cd0, 0x01119da8, 0x01114930): the choice outlives the window
// and is not saved; the next opened tavern starts it anew.
#include <cstdint>
#include <vector>

#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

struct HdInviteState {
    static constexpr int kNobody = -1;
    std::vector<int32_t> heroes;  // who can be invited, by number
    int index = kNobody;          // in `heroes`; kNobody: the game chooses
    int32_t Chosen() const { return index >= 0 && size_t(index) < heroes.size() ? heroes[size_t(index)] : kNobody; }
    // One step round the list with "nobody" between its ends.
    void Turn(int step) {
        index += step;
        if (index < kNobody) index = int(heroes.size()) - 1;
        if (index >= int(heroes.size())) index = kNobody;
    }
};
inline HdInviteState& HdInvite() {
    static HdInviteState state;
    return state;
}

// HD.TE's window procedure 0x010bf540 runs: the option, and no word against it from SoD_SP's map maker (its gate). In a
// multiplayer game all it adds is the screen shown again after every move of the mouse.
inline bool HdInviteHandler() { return Current().hd.inviteHero && !SodSpFeature(kFeatureNoInvitation); }
// The tavern window has the invitation: a single player game besides.
inline bool HdInviteOn() { return HdInviteHandler() && !Multiplayer(); }
// game::replaceRecruit's getNewHeroId call (HiHook 0x4c83b1, 0x010bfbb0): the invited hero, kNobody: the game's choice.
// SoD_SP has no gate here.
inline int32_t HdInvitedRecruit(int32_t player, int32_t localPlayer) {
    if (!Current().hd.inviteHero || Multiplayer() || player != localPlayer) return HdInviteState::kNobody;
    return HdInvite().Chosen();
}

}  // namespace h3::mod

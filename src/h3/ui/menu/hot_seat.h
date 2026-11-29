#pragma once
// The hot seat's roster and the network player record (homm3-decomp remote.h CHotSeatMan, struct.h CNetPlayerInfo):
// the multiplayer window's hot-seat dialog fills the roster (multiplayer_window.h), the scenario selection seats its
// players and deletes it (lobby.h).
#include <cstdint>
#include <cstring>

namespace h3::ui::menu {

// CNetPlayerInfo (0x20; g_thisNetPlayerInfo 0x69d608).
struct NetPlayerInfo {
    uint32_t dpid = 0;    // +0x00
    char name[24] = {};   // +0x04
    int32_t version = 0;  // +0x1c
};
static_assert(sizeof(NetPlayerInfo) == 0x20, "CNetPlayerInfo");

// CHotSeatMan (0xac; g_hotSeatMan 0x69ca50): the hot seat's player names in their order.
struct HotSeatMan {
    int32_t playerCount = 0;
    char names[8][21] = {};
    // addPlayer (inlined in CHotSeatDlg::onOK): up to eight names.
    void AddPlayer(const char* name) {
        if (playerCount < 8) {
            std::strcpy(names[playerCount], name);
            ++playerCount;
        }
    }
    // getName (inlined in the lobby): null past the count.
    const char* GetName(int player) const { return player >= playerCount ? nullptr : names[player]; }
};
static_assert(sizeof(HotSeatMan) == 0xac, "CHotSeatMan");

}  // namespace h3::ui::menu

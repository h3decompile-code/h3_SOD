// What HD Mod adds to the network lobby's messages, and our own exchange of the options that change the rules.
//  - HD+ (HD_SOD 0x01094xxx, the lobby's message handler): a player without HD+ is refused, on either side.
//  - HD.UI.Ext.ScenarioMgr (0x010bfe80, message 0x8a3): the random map page's template, teams and roads shown to the
//    guests; the guests' list emptied when the host opens a folder.
//  - ours (kRsNetOptions, h3/mod/net_rules.h): the host's rules are everyone's. HD passes nothing of the kind but HD+'s
//    settings of message 0x8a2 / 4, of which "replay a battle" is the only one outside the tournament part.
// re/notes/net_game.md "HD Mod in a network game".
#include <algorithm>
#include <cstring>
#include <string>

#include "h3/content/text.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_ids.h"
#include "h3/ui/menu/lobby_net.h"

namespace h3::ui::menu {

namespace {

constexpr int kNewPlayerSize = 0x48, kPlayerPosSize = 0x7d4;  // the original's CNewPlayerMsg, CUpdatePlayerPosMsg
// A tag after the original's message: three numbers. HD+'s has a 0 at the end that nobody reads.
constexpr size_t kTagSize = 0xc;
constexpr int32_t kHdPlusTag = 4, kHdPlusProtocol = 0x15;
constexpr int32_t kOptionsTag = 0x4f334d48, kOptionsProtocol = 1;  // "HM3O"

// Message 0x8a3 (+0x18 the kind, +0x1c its data).
constexpr int32_t kHdTeams = 2, kHdKeepSettings = 3, kHdTemplate = 5, kHdRoads = 6, kHdNewList = 8;
// Every message: its size, then the header's end, where the seat or the clicked widget is.
constexpr size_t kSizeAt = 0x0c, kFirstAt = 0x14;
constexpr uint32_t kClickMsgSize = 0x18;
constexpr size_t kTagProtocolAt = 4;  // in a tag
constexpr size_t kKindAt = 0x18, kDataAt = 0x1c;
// Ours: +0x14 whether the game begins, +0x18 WriteNetOptions.
constexpr size_t kBeginsAt = 0x14, kOptionsAt = 0x18;

constexpr int kDialogTime = 15000;  // ms; the host waits 30 s for the game's transfer
constexpr size_t kMostLines = 8;

void PutTag(LobbyMsg& m, int32_t id, int32_t protocol) {
    const size_t at = m.bytes.size();
    m.bytes.resize(at + kTagSize);
    m.Put32(at, id);
    m.Put32(at + kTagProtocolAt, protocol);
    m.Put32(kSizeAt, int32_t(m.bytes.size()));
}

bool HasTag(const LobbyMsg& m, size_t from, int32_t id, int32_t protocol) {
    for (size_t at = from; at + kTagSize <= m.bytes.size(); at += kTagSize)
        if (m.I32(at) == id && m.I32(at + kTagProtocolAt) == protocol) return true;
    return false;
}

std::string WithPercents(const std::string& text) {
    std::string doubled;
    for (const char c : text) doubled.append(c == '%' ? "%%" : std::string(1, c));
    return doubled;
}

LobbyMsg HdSetupMsg(int32_t pos, int32_t kind, size_t dataSize) {
    LobbyMsg m(kRsHdSetup, uint32_t(kDataAt + dataSize));
    m.Put32(kFirstAt, pos);
    m.Put32(kKindAt, kind);
    return m;
}

}  // namespace

void PutHdPlusTag(LobbyMsg& m) { PutTag(m, kHdPlusTag, kHdPlusProtocol); }

bool LacksHdPlusTag(const LobbyMsg& m) {
    if (m.SubType() == kRsNewPlayer) return !HasTag(m, kNewPlayerSize, kHdPlusTag, kHdPlusProtocol);
    if (m.SubType() == kRsUpdatePlayerPos) return !HasTag(m, kPlayerPosSize, kHdPlusTag, kHdPlusProtocol);
    return false;
}

LobbyMsg RefusalMsg(const std::string& version, const std::string& text) {
    constexpr size_t kVersionAt = 0x14, kVersionSize = 0x14, kTextAt = 0x28;
    LobbyMsg m(kRsBadVersion, uint32_t(kTextAt + text.size() + 1));
    m.PutStr(kVersionAt, version.c_str(), kVersionSize);
    m.PutStr(kTextAt, text.c_str(), text.size());
    return m;
}

LobbyMsg HdTemplateMsg(int32_t pos, const std::string& line) {  // 0x010b1790
    LobbyMsg m = HdSetupMsg(pos, kHdTemplate, line.size() + 1);
    m.PutStr(kDataAt, line.c_str(), line.size());
    return m;
}

LobbyMsg HdTeamsMsg(int32_t pos, const HdTeams& teams) {
    LobbyMsg m = HdSetupMsg(pos, kHdTeams, teams.size());
    for (size_t i = 0; i < teams.size(); ++i) m.Put8(kDataAt + i, uint8_t(teams[i]));
    return m;
}

LobbyMsg HdRoadsMsg(int32_t pos, const rmg::RoadTicks& roads) {
    LobbyMsg m = HdSetupMsg(pos, kHdRoads, roads.size() * sizeof(int32_t));
    for (size_t i = 0; i < roads.size(); ++i) m.Put32(kDataAt + sizeof(int32_t) * i, roads[i]);
    return m;
}

LobbyMsg HdNewListMsg(int32_t pos) { return HdSetupMsg(pos, kHdNewList, 0); }

void LobbyWindow::PutNetTags(LobbyMsg& m) const {
    if (mod::HdPlus()) PutHdPlusTag(m);
    if (mod::NetOptionsNeeded(mod::Mods())) PutTag(m, kOptionsTag, kOptionsProtocol);
}

void LobbyWindow::TimedDialog(const std::string& text) {
    screens::NormalDialogArgs a;
    a.text = text;
    a.type = 1;
    a.x = kDialogTime;
    lw.Screens().host->NormalDialog(a);
}

void LobbyWindow::LeaveNetGame() {
    lw.net->RemoteCleanup();
    lobby.remoteOn = false;
    lobby.netProtocol = 0;
}

// CBadVersionMsg with a text of any length, as HD+ makes it: the receiver puts the two versions into it and leaves.
void LobbyWindow::SendRefusal(const std::string& text, uint32_t dpid) {
    LobbyMsg m = RefusalMsg(gameVersion, text);
    Transmit(m, dpid, false, true);
}

LobbyWindow::HdNet LobbyWindow::CheckNetTags(const LobbyMsg& msg) {
    const bool options = mod::NetOptionsNeeded(mod::Mods());
    if (msg.SubType() == kRsNewPlayer && IsHost()) {
        if (mod::HdPlus() && LacksHdPlusTag(msg)) {
            SendRefusal(content::CoreGameText("hd.net.guestRefused"), kNetBroadcastDpid);  // HD+ tells every player
            mod::NoteChange("HD+: a player without HD+ refused");
            Say(content::CoreGameText("hd.net.newPlayerWithout"));
            return HdNet::kTaken;
        }
        if (options && !HasTag(msg, kNewPlayerSize, kOptionsTag, kOptionsProtocol)) {
            SendRefusal(WithPercents(content::CoreGameText("net.options.guestRefused")), msg.DpidFrom());
            if (lw.chat) lw.chat->SystemMsg("%s", {content::CoreGameText("net.options.newPlayerWithout")}, *lw.chatHost);
            DisplayChat();
            return HdNet::kTaken;
        }
    }
    if (msg.SubType() == kRsUpdatePlayerPos) {
        if (mod::HdPlus() && LacksHdPlusTag(msg)) {
            SendRefusal(content::CoreGameText("hd.net.hostRefused"), kNetBroadcastDpid);
            LeaveNetGame();
            mod::NoteChange("HD+: a host without HD+ left");
            Say(content::CoreGameText("hd.net.hostWithout"));
            return HdNet::kLeave;
        }
        if (options && !HasTag(msg, kPlayerPosSize, kOptionsTag, kOptionsProtocol)) {
            LeaveNetGame();
            Say(content::CoreGameText("net.options.hostWithout"));
            return HdNet::kLeave;
        }
    }
    return HdNet::kPass;
}

void LobbyWindow::Say(const std::string& text) {
    screens::NormalDialogArgs a;
    a.text = text;
    a.type = 1;
    lw.Screens().host->NormalDialog(a);
}

// ---- The options ----

void LobbyWindow::SendNetOptions(uint32_t dpid, bool begins) {
    const mod::ModStore& store = mod::Mods();
    if (!lobby.remoteOn || !lw.net || !mod::NetOptionsNeeded(store)) return;
    const mod::NetOptions options = mod::CollectNetOptions(store, mod::Current());
    const std::vector<uint8_t> data = mod::WriteNetOptions(options);
    LobbyMsg m(kRsNetOptions, uint32_t(kOptionsAt + data.size()));
    m.Put32(kBeginsAt, begins);
    std::copy(data.begin(), data.end(), m.bytes.begin() + std::ptrdiff_t(kOptionsAt));
    Transmit(m, dpid, true, true);
    if (begins) lw.net->TakeNetRules(options.rules);
}

LobbyWindow::HdNet LobbyWindow::OnNetOptions(const LobbyMsg& msg) {
    if (IsHost()) return HdNet::kTaken;
    const mod::ModStore& store = mod::Mods();
    mod::NetOptions host;
    const bool read = msg.bytes.size() > kOptionsAt &&
                      mod::ReadNetOptions(msg.bytes.data() + kOptionsAt, msg.bytes.size() - kOptionsAt, host);
    const mod::NetComparison c = mod::CompareNetOptions(store, host, mod::CollectNetOptions(store, mod::Current()));
    if (!read || !c.wrongMods.empty()) {
        std::string names;
        for (const std::string& name : c.wrongMods) names += "\n" + name;
        LeaveNetGame();
        Say(content::CoreGameText("net.options.otherMods", {{"mods", names}}));
        return HdNet::kLeave;
    }
    std::string lines;
    for (size_t i = 0; i < c.different.size() && i < kMostLines; ++i)
        lines += "\n" + mod::NetDifferenceText(store, c.different[i]);
    if (c.different.size() > kMostLines)
        lines += "\n" + content::CoreText("net.options.more", {{"count", int(c.different.size() - kMostLines)}});
    const bool begins = msg.I32(kBeginsAt) != 0;
    std::string all;  // to tell a second time only what changed since
    for (const mod::NetDifference& d : c.different) all += mod::NetDifferenceText(store, d) + "\n";
    const bool told = all == netOptionsTold;
    netOptionsTold = all;
    if (!told && !lines.empty()) {
        const std::string text = content::CoreGameText("net.options.hostWins", {{"options", lines}});
        // at the begin the game's transfer waits for this player: into the chat, which stays on the map
        if (!begins) TimedDialog(text);
        else if (lw.chat) lw.chat->SystemMsg("%s", {text}, *lw.chatHost);
    }
    if (begins) lw.net->TakeNetRules(host.rules);
    return HdNet::kTaken;
}

// ---- The random map's page ----


bool LobbyWindow::TellsHdSetup() const { return lobby.remoteOn && lw.net && HdSetupOn() && IsHost(); }

void LobbyWindow::SendHdTemplate() {
    if (!TellsHdSetup()) return;
    LobbyMsg m = HdTemplateMsg(lobby.localGamePos, lobby.hdSetup.lines[size_t(lobby.hdSetup.chosen)]);
    Transmit(m, kNetBroadcastDpid, false, true);
}

void LobbyWindow::SendHdTeams() {
    if (!TellsHdSetup()) return;
    LobbyMsg m = HdTeamsMsg(lobby.localGamePos, lobby.hdSetup.teams);
    Transmit(m, kNetBroadcastDpid, false, true);
}

void LobbyWindow::SendHdRoads() {
    if (!TellsHdSetup()) return;
    LobbyMsg m = HdRoadsMsg(lobby.localGamePos, lobby.hdSetup.roads);
    Transmit(m, kNetBroadcastDpid, false, true);
}

// 0x010c4110: the host opened a folder; the scenarios' button first, so that the guests are on the list.
void LobbyWindow::SendHdNewList() {
    if (!lobby.remoteOn || saveMode || !lw.net || !IsHost()) return;
    LobbyMsg click(kRsClick, kClickMsgSize);
    click.Put32(kFirstAt, kLobbyScenarioOptions);
    Transmit(click, kNetBroadcastDpid, false, true);
    LobbyMsg m = HdNewListMsg(lobby.localGamePos);
    Transmit(m, kNetBroadcastDpid, false, true);
}

// 0x010bfe80's guest side. Every kind is taken off, whatever comes of it.
void LobbyWindow::OnHdSetupMsg(const LobbyMsg& msg) {
    if (IsHost()) return;
    HdScenarioSetup& s = lobby.hdSetup;
    switch (msg.I32(kKindAt)) {
    case kHdTeams:
        if (!HdSetupOn()) break;
        for (size_t i = 0; i < s.teams.size(); ++i) s.teams[i] = int8_t(msg.U8(kDataAt + i));
        if (randomMapSelected) RedrawHdSetup();
        break;
    case kHdKeepSettings:
        if (HdSetupOn()) KeepHdSettings();
        break;
    case kHdTemplate:
        if (HdSetupOn() && msg.bytes.size() > kDataAt) ShowHdHostTemplate(std::string(msg.Str(kDataAt), strnlen(msg.Str(kDataAt), msg.bytes.size() - kDataAt)));
        break;
    case kHdRoads:
        if (!HdSetupOn()) break;
        for (size_t i = 0; i < s.roads.size(); ++i) s.roads[i] = msg.I32(kDataAt + sizeof(int32_t) * i) != 0;
        ShowHdRoads();
        break;
    case kHdNewList:
        receivedMaps = false;
        currentMap = -1;
        SetCurrentMap(-1, true);
        break;
    default: break;
    }
    mod::NoteChange("HD.UI.Ext.ScenarioMgr: the host's random map page");
}

// The part of HandleNetMsg before the original's (HD's handlers run first, before its test of what is received).
LobbyWindow::HdNet LobbyWindow::HandleHdNetMsg(const LobbyMsg& msg) {
    const HdNet checked = CheckNetTags(msg);
    if (checked != HdNet::kPass) return checked;
    if (msg.SubType() == kRsNetOptions) return OnNetOptions(msg);
    if (msg.SubType() == kRsHdSetup) {
        OnHdSetupMsg(msg);
        return HdNet::kTaken;
    }
    if (msg.SubType() == kRsNewPlayer && TellsHdSetup()) {
        SendHdTemplate();
        SendHdTeams();
        SendHdRoads();
    }
    if (HdSetupOn() && IsHost()) {  // the page is the host's: what a guest says of it is dropped
        if (msg.SubType() == kRsNewSetupInfo) return HdNet::kTaken;
        const int id = msg.I32(0x14);
        const bool page = (id >= kLobbyRmgSizeLabel && id <= kLobbyRmgShowMaps) || id == kLobbyScenarioOptions ||
                          id == kLobbyAdvancedOptions || id == kLobbyRandomMapOptions;
        if (msg.SubType() == kRsClick && page) return HdNet::kTaken;
    }
    return HdNet::kPass;
}

}  // namespace h3::ui::menu

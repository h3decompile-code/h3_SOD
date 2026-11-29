// h3_game's network session: see net.h.
#include "app/net.h"

#include <cstring>
#include <map>
#include <optional>

#include "app/app.h"
#include "app/net_lobby.h"
#include "app/win.h"
#include "h3/save/load_game.h"

#undef GetCurrentDirectory
#undef RegOpenKey
#undef MessageBeep
#undef SetForegroundWindow
#undef IsIconic

namespace app {

using namespace h3::net;

namespace {
// One session per App (two Apps in one process - the two-instance test - each have theirs).
std::map<App*, std::unique_ptr<NetSession>>& Sessions() {
    static std::map<App*, std::unique_ptr<NetSession>> s;
    return s;
}
std::unique_ptr<NetSession>& Slot(App& app) { return Sessions()[&app]; }
// H3_NET=local: the in-process network every session of this process shares.
std::shared_ptr<transport::Network> SharedLocalNetwork() {
    static std::shared_ptr<transport::Network> n = std::make_shared<transport::LocalNetwork>();
    return n;
}
std::string EnvOr(const char* name, const char* fallback) {
    char buf[64];
    const DWORD n = GetEnvironmentVariableA(name, buf, sizeof buf);
    return n && n < sizeof buf ? std::string(buf, n) : std::string(fallback);
}
}  // namespace

NetSession& Net(App& app) {
    std::unique_ptr<NetSession>& s = Slot(app);
    if (!s) s = std::make_unique<NetSession>(app);
    return *s;
}

void ReleaseNet(App& app) { Sessions().erase(&app); }

NetSession* FindNet(App& app) {
    const auto it = Sessions().find(&app);
    return it == Sessions().end() ? nullptr : it->second.get();
}

NetSession::NetSession(App& a) : app(a) {
    session.playerDpid = [this](int32_t i) { return i >= 0 && i < kNumPlayers ? st.Dpid(i) : 0u; };
    st.videoGameState = 3;
    st.localGamePos = 0;
    lobbyNet = std::make_unique<AppNetLobby>(*this);
    trace_ = EnvOr("H3_NET_TRACE", "") == "1";  // the game's messages into the log
}

// The App may be gone by now (the sessions live until the process exits): only the session's own parts go.
NetSession::~NetSession() { dplay.reset(); }

void NetSession::AttachLobby() {
    const bool on = st.remoteOn != 0;
    const h3::game::Config& c = app.data.early.startup.prefs.config;
    std::memcpy(st.rcFile, c.rcFile, sizeof st.rcFile);
    std::memcpy(st.scFile, c.scFile, sizeof st.scFile);
    lobbyNet->chatHost.turnPrefix = on ? GeneralText(54) : "";
    turnPrefix_ = lobbyNet->chatHost.turnPrefix;
    lobbyNet->chatHost.turnPrefix = turnPrefix_.c_str();
    app.lobbyWorld.net = on ? lobbyNet.get() : nullptr;
    app.lobbyWorld.chat = on ? &lobbyNet->chat : nullptr;
    app.lobbyWorld.chatHost = on ? &lobbyNet->chatHost : nullptr;
}

void NetSession::Idle(bool wait) {
    const bool idle = app.ui.idlePoll;
    app.ui.idlePoll = true;
    app.platform.Pump();
    app.ui.idlePoll = idle;
    if (!wait) return;
    if (app.input) app.input->Flush();
    if (!app.platform.headless) ::Sleep(5);
}
std::string NetSession::ReceivedGamePath() { return lobbyNet->Path(h3::save::LoadGamePath(st.rcFile, "").c_str()); }

void NetSession::UseNetwork(std::shared_ptr<transport::Network> n) {
    network = std::move(n);
    service = std::make_unique<transport::Service>(network);
}

// --- ComHost: CLSID_DirectPlay / CLSID_DirectPlayLobby are our transport's objects ---

HResult NetSession::CoCreateInstance(const GUID& clsid, const GUID& iid, void** out) {
    if (!service) {
        if (EnvOr("H3_NET", "tcp") == "local") UseNetwork(SharedLocalNetwork());
        else UseNetwork(std::make_shared<transport::TcpNetwork>());
    }
    return service->Create(clsid, iid, out);
}
bool NetSession::GetCurrentDirectory(char* buffer, uint32_t size) { return ::GetCurrentDirectoryA(size, buffer) != 0; }
void* NetSession::GlobalAllocLock(uint32_t size) { return ::GlobalLock(::GlobalAlloc(GHND, size)); }

// --- the texts, the clock, the dialogs ---

const char* NetSession::GeneralText(int id) {
    text_ = id >= 0 && size_t(id) < app.data.general.size() ? app.data.general[size_t(id)] : std::string();
    return text_.c_str();
}
uint32_t NetSession::Time() { return app.Time(); }
void NetSession::ReceiveChat(const char* text, int32_t from) {
    chat.push_back({text ? text : "", from});
    app.Log(std::string("net chat: ") + (text ? text : ""));
}
void NetSession::RemoteCleanup() {
    RemoteCleanupNet(st, *this);
    app.RemoteCleanupLocal();
    AttachLobby();  // g_remoteOn off: the lobby is a single player's again
}
void NetSession::NormalDialog(const char* text) { NormalDialog(text, {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0}); }
bool NetSession::NormalDialogTimeOut(const char* text) {
    NormalDialog(text, {2, -1, -1, -1, 0, -1, 0, -1, 15000, -1, 0});
    return DialogReturn() == h3::ui::kReturnOk;
}
void NetSession::ShutDown() {
    app.Log("net: shutDown");
    app.gameCommand = 108;  // back to the main menu (the original exits the process)
}
void NetSession::Delay(uint32_t ms) { ::Sleep(ms); }

void NetSession::ChatSystemMsg(const std::string& text) { app.Log("net system: " + text); }
void NetSession::ChatPlayerDropMsg(const std::string& text) { app.Log("net drop: " + text); }
void NetSession::NormalDialog(const char* text, const std::array<int32_t, 11>& a) {
    h3::ui::screens::NormalDialogArgs d;
    d.text = text ? text : "";
    d.type = a[0], d.x = a[1], d.y = a[2], d.res1 = a[3], d.extra1 = a[4], d.res2 = a[5], d.extra2 = a[6];
    d.special = a[7], d.timeout = a[8], d.res3 = a[9], d.extra3 = a[10];
    app.RunNormalDialog(d);
}
// normalDialogTimeOut GOG 0x4f6530's arguments: the type, the time-out, x, y, three resources with their extras
// around the special button (normalDialog's order has the time-out after it).
void NetSession::NormalDialogTimeOut(const char* text, const std::array<int32_t, 11>& a) {
    NormalDialog(text, {a[0], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[1], a[9], a[10]});
}
int32_t NetSession::DialogReturn() { return app.wm ? app.wm->dialogReturn : 0; }

// --- g_dPlay ---

void NetSession::DestroyPlayer(uint32_t dpid) {
    if (dplay) dplay->DestroyPlayer(dpid);
}
void NetSession::CloseSession() {
    if (dplay) dplay->CloseSession();
}
void NetSession::DeleteDPlay() { dplay.reset(); }
void NetSession::WritePrefs() {
    std::memcpy(app.data.early.startup.prefs.config.networkDefaultName, st.networkDefaultName,
                sizeof st.networkDefaultName);
    app.WritePrefs();
}
int32_t NetSession::Transmit(const NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) {
    if (!st.remoteOn || !dplay) return 0;
    session.remoteOn = st.remoteOn, session.thisDpid = st.thisNetPlayerInfo.dpid, session.localGamePos = st.localGamePos;
    if (trace_) app.Log("net> " + std::to_string(msg->subType) + " to seat " + std::to_string(toWho) + " from seat " +
                        std::to_string(st.localGamePos));
    return dplay->TransmitRemoteData(const_cast<NetMsg*>(msg), toWho, compress, guaranteed) ? 1 : 0;
}
int32_t NetSession::TransmitDpid(const NetMsg* msg, uint32_t dpid, bool compress, bool guaranteed) {
    if (!st.remoteOn || !dplay) return 0;
    session.remoteOn = st.remoteOn, session.thisDpid = st.thisNetPlayerInfo.dpid, session.localGamePos = st.localGamePos;
    return dplay->TransmitRemoteDataDpid(const_cast<NetMsg*>(msg), dpid, compress, guaranteed) ? 1 : 0;
}
NetMsg* NetSession::GetRemoteData() {
    if (!dplay) return nullptr;
    dplay->PollRemote();
    NetMsg* m = h3::net::GetRemoteData(*dplay, 1);
    if (m && trace_) app.Log("net< " + std::to_string(m->subType) + " from seat " + std::to_string(m->from));
    return m;
}
std::vector<uint32_t> NetSession::EnumPlayers() {
    std::vector<uint32_t> ids;
    if (!dplay) return ids;
    AutoArray<DPlayPlayer> players;
    dplay->EnumPlayers(&players, nullptr, 0);
    for (uint32_t i = 0; i < players.GetCount(); ++i) ids.push_back(players.Get(i)->dpid);
    return ids;
}
std::string NetSession::PlayerName(int32_t pos) {
    if (pos < 0 || pos >= kNumPlayers) return {};
    const char* n = st.Name(pos);
    return n[0] ? std::string(n, strnlen(n, 20)) : app.ColorName(pos);
}

void NetSession::NewDPlay() { dplay = std::make_unique<DPlayHeroes>(*this, session, *this); }
bool NetSession::DPlayInit() { return dplay && dplay->Init(); }
void NetSession::DPlaySetGuid() {
    // guidHeroes3 (the exe's application GUID)
    static const GUID kHeroes3 = {0x7dd88720, 0x6a5b, 0x11d2, {0x8f, 0x87, 0x00, 0x60, 0x97, 0x6b, 0xaa, 0x48}};
    if (dplay) dplay->SetGuid(kHeroes3);
}
void NetSession::DPlayErrorDesc(char* out) {
    if (dplay) dplay->GetErrorDesc(dplay->LastError(), out);
    else std::strcpy(out, "Initialization failed!");
}
void NetSession::MessageBeep() {}
h3::net::NetConnection NetSession::CreateTcpipConnection(const char* address, const char* name) {
    if (!dplay) return 0;
    return h3::net::NetConnection(dplay->CreateTcpipConnection(const_cast<char*>(address), const_cast<char*>(name), nullptr));
}
h3::net::NetConnection NetSession::CreateIpxConnection(const char* name) {
    // IPX: our transport has no IPX provider; the session is TCP on this network.
    return CreateTcpipConnection("", name);
}
h3::net::NetConnection NetSession::CreateModemConnection(const char*, const char*) { return Unserved("modem connection"), 0u; }
h3::net::NetConnection NetSession::CreateSerialConnection(const char*, uintptr_t) { return Unserved("serial connection"), 0u; }
bool NetSession::DPlayInitConnection(h3::net::NetConnection c) {
    return dplay && c && dplay->InitConnection(reinterpret_cast<DPlayConnection*>(c));
}
void NetSession::DeleteConnection(h3::net::NetConnection c) { delete reinterpret_cast<DPlayConnection*>(c); }
bool NetSession::RegOpenKey(const char*) { return true; }  // never registered with the system's DirectPlay
bool NetSession::TestLobbied() { return dplay && dplay->TestLobbied(); }
void NetSession::RegisterApp(const char*, const char*, const char*, const char*) {}
bool NetSession::HostSession(const char* name, uint32_t flags, uint32_t maxPlayers) {
    return dplay && dplay->HostSession(const_cast<char*>(name), flags, maxPlayers, nullptr);
}
bool NetSession::EnumSessions(uint32_t timeout, uint32_t flags, uint32_t& count) {
    if (!dplay) return false;
    const bool ok = dplay->EnumSessions(&sessions, timeout, flags);
    count = sessions.GetCount();
    return ok;
}
bool NetSession::JoinFirstSession() {
    return dplay && sessions.GetCount() && dplay->JoinSession(&sessions.Get(0)->guidInstance, nullptr);
}
uint32_t NetSession::CreatePlayer(const char* name, int32_t version) {
    if (!dplay) return 0;
    const uint32_t id = dplay->CreatePlayer(const_cast<char*>(name), &version, sizeof version, nullptr);
    session.thisDpid = id;
    return id;
}
bool NetSession::GetConnectionSettings(LobbySettings&) { return false; }
bool NetSession::SetConnectionSettings(const LobbySettings&) { return false; }
bool NetSession::LobbyConnect() { return false; }

// --- the game's parts: the adventure game serves them while it runs ---

void NetSession::Unserved(const char* what) { app.Stub(std::string("net: ") + what); }
void NetSession::DisplayVcWinLoss(const uint8_t*, int32_t&, int32_t&) { Unserved("displayVCWinLoss"); }
void NetSession::DisplayLcWinLoss(const uint8_t*, int32_t&, int32_t&) { Unserved("displayLCWinLoss"); }
void NetSession::StoreVictoryCondition(const uint8_t*) { Unserved("victory condition"); }
void NetSession::SetPointer(int32_t frame, int32_t set) { app.SetPointer(frame, set); }
void NetSession::TextDialogOpen(const char* text) { app.Log(std::string("net: ") + (text ? text : "")); }
void NetSession::TextDialogClose() {}
void NetSession::HourGlassStart() {}
void NetSession::HourGlassStop() {}
bool NetSession::LoadGame(const char* file, int32_t isOrigData, int32_t isQuickLoad) {
    if (adventure.loadGame) return adventure.loadGame(file, isOrigData, isQuickLoad);
    return Unserved("loadGame"), false;
}
void NetSession::SaveGame(const char* file) {
    if (adventure.saveGame) return adventure.saveGame(file);
    Unserved("saveGame");
}
void NetSession::NextPlayer() {
    if (adventure.nextPlayer) return adventure.nextPlayer();
    Unserved("nextPlayer");
}
void NetSession::StartLocalPlayerTurnHook() {}
void NetSession::ComputeAdvNetControl() {
    if (adventure.computeControl) return adventure.computeControl();
    st.thisNetGotAdventureControl = 1;
}
void NetSession::CancelComputerScreen() {}
void NetSession::TurnDurationStart() { app.turnDuration.Start(app.TurnWorld()); }
void NetSession::TurnDurationClear() { app.turnDuration.Clear(); }
bool NetSession::TurnDurationExpired() { return app.TurnExpired(); }
void NetSession::StartAiTheme() {}
void NetSession::DoNewTurn() {
    if (adventure.doNewTurn) return adventure.doNewTurn();
    Unserved("doNewTurn");
}
void NetSession::UpdateHeroLocators() {}
void NetSession::UpdateTownLocators() {}
void NetSession::UpdateResourceDisplay(bool, bool) {}
void NetSession::MouseCoords(int32_t& x, int32_t& y) {
    int ix = 0, iy = 0;
    app.MouseCoords(ix, iy);
    x = ix, y = iy;
}
void NetSession::ProcessHover(int32_t, int32_t) {}
bool NetSession::IsIconic() { return false; }
void NetSession::ShowWindowRestore() {}
void NetSession::SetForegroundWindow() {}
void NetSession::Sleep(uint32_t ms) { ::Sleep(ms); }
void NetSession::StopMp3() {}
uint32_t NetSession::LoadPlaySample(const char*) { return 0; }
void NetSession::ClearMemSample(uint32_t) {}
void NetSession::OverrideBottomView(int32_t, int32_t) {}
void NetSession::UpdBottomView(bool, bool, bool) {}
void NetSession::SetVisibility(int32_t, int32_t, int32_t, int32_t, int32_t) { Unserved("setVisibility"); }
void NetSession::RedrawAfterVisibility() {
    if (adventure.redraw) adventure.redraw();
}
void NetSession::ExtendedDialog(const std::string& text, int32_t resource, int32_t qualifier) {
    app.RunExtendedDialog(text, {{resource, qualifier}});
}
void NetSession::HeroSwap(int32_t, int32_t) { Unserved("heroSwap"); }
// game::receiveSaveGame / transmitSaveGame (h3/net/save_transfer) over the per-user folder's files (app/net_lobby).
bool NetSession::ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) {
    const std::optional<int32_t> r = h3::net::ReceiveSaveGame(st, *this, *lobbyNet, fileSize, crc, from, inGame, isDiff);
    if (!r) return Unserved("receiveSaveGame (refused)"), false;
    return *r != 0;
}
bool NetSession::TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) {
    h3::net::SaveTransferWorld w;
    const std::optional<int32_t> r = h3::net::TransmitSaveGame(st, *this, *lobbyNet, w, toWho, thisPlayerDead, inGame, makeOrig);
    if (!r) return Unserved("transmitSaveGame (refused)"), false;
    return *r != 0;
}
void NetSession::DoNetCombat(NetMsg* msg) {
    if (adventure.doNetCombat) return adventure.doNetCombat(msg);
    Unserved("doNetCombat");
}
const char* NetSession::ColorName(int32_t player) {
    text_ = app.ColorName(player);
    return text_.c_str();
}
const char* NetSession::ResourceName(int32_t resource) {
    text_ = app.ResourceName(resource);
    return text_.c_str();
}
int32_t NetSession::HeroMobility(int32_t) { return Unserved("hero::getMobility"), 0; }
void NetSession::TeleportTo(int32_t, uint32_t, int32_t, int32_t, int32_t, int32_t) { Unserved("teleportTo"); }
void NetSession::ClaimMine(int32_t, int32_t, int32_t) { Unserved("claimMine"); }
void NetSession::ClaimTown(int32_t, int32_t, bool, bool) { Unserved("claimTown"); }
void NetSession::CreateBoat(int32_t, int32_t, int32_t, int32_t, bool, bool) { Unserved("createBoat"); }
void NetSession::EraseObject(uint32_t) { Unserved("eraseObject"); }
void NetSession::HeroDeallocate(int32_t, bool, bool) { Unserved("hero::deallocate"); }
void NetSession::HeroObscureCell(int32_t) {}
void NetSession::ClaimGenerator(int32_t, int32_t) { Unserved("claimGenerator"); }
void NetSession::ClaimGarrison(int32_t, int32_t) { Unserved("claimGarrison"); }
void NetSession::ClaimShipyard(uint32_t, int32_t) { Unserved("claimShipyard"); }
void NetSession::CompleteDraw(bool) {
    if (adventure.redraw) adventure.redraw();
}
void NetSession::UpdateScreen(int32_t, int32_t) {}
bool NetSession::HeroAt(int32_t, const uint8_t*) { return false; }
void NetSession::SetHeroContext(int32_t, int32_t, bool, bool) {}
void NetSession::SetTownContext(int32_t, bool, bool) {}
int32_t NetSession::MoveHero(int32_t, bool, uint8_t*) { return Unserved("moveHero"), -1; }
void NetSession::DoAiEvent(int32_t, const uint8_t*) { Unserved("doAIEvent"); }
bool NetSession::HeroExists(int32_t hero) { return hero >= 0 && hero < kNumHeroes; }
void NetSession::HeroRestoreCell(int32_t) {}
uint8_t* NetSession::HeroRecord(int32_t hero) { return adventure.heroRecord ? adventure.heroRecord(hero) : nullptr; }
void NetSession::CopyHero(int32_t hero, const uint8_t* record) {
    uint8_t* r = HeroRecord(hero);
    if (r && record) std::memcpy(r, record, kHeroRecordSize);
}
uint8_t* NetSession::TownRecord(int32_t town) { return adventure.townRecord ? adventure.townRecord(town) : nullptr; }
void NetSession::MapHeaderGet(const char*, const char*) { Unserved("NewSMapHeader::get"); }
// t_complex_net_message::readMessage GOG 0x512e00 with CCombatInitMsg::read GOG 0x4ad1f0 (h3/net's).
void NetSession::ReadCombatInit(const NetMsg* msg) {
    combatInit = h3::net::CombatInitMessage{};
    combatInit.ReadMessage(const_cast<NetMsg*>(msg));
}

}  // namespace app

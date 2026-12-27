// Diff test of the game side of a network game (h3/net/net_game.h) against the image (GOG only). The image runs over
// a fake g_game (the player records, the disabled flags, the calendar, the heroes and towns), a fake g_dPlay (its
// vtable: enumPlayers fills the image's own CAutoArray, isHost, destroyPlayer), fake managers and windows; its
// callees are trapped (difftest/call_trap.h) and log their calls in the same words as our host's methods. The
// transmissions run the image's own transmitRemoteData / CDPlayHeroes::transmitRemoteData down to
// CDPlayHeroes::sendIt (trapped: the message as sent, the destination id), which our host reproduces from the same
// state. Each round draws a state, a scripted world (the queued messages, the session's players, the host flag,
// the dialogs' answers, the loads, the transfers, the win/loss results, the window state) and one function, runs
// both sides and compares the call logs, the return values, the player records, the disabled flags and every
// global the functions write. The parked (abort-popup) message must be the same one on both sides.
//
// Whole-structure compare: not used here - the image runs over a fake game of which only the player records, the
// flags and the heroes the functions touch are meaningful; those are compared byte for byte.
#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/net/net_game.h"
#include "test.h"

using namespace h3::net;
using calltrap::Call;
using calltrap::Conv;

namespace {

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }
std::string Hex(const void* p, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    const uint8_t* b = static_cast<const uint8_t*>(p);
    for (size_t i = 0; i < n; ++i) s += d[b[i] >> 4], s += d[b[i] & 15];
    return s;
}

// Globals.
constexpr uint32_t kRemoteOn = 0x69954c, kGameMode = 0x69d804, kFollowPlayerMode = 0x682a38, kWeMoved = 0x69d80e,
                   kThisNetPlayerInfo = 0x69d608, kConfig = 0x698758, kVideoGameState = 0x69923c,
                   kNetLocalGamePos = 0x69cca8, kPlayerTurn = 0x69d810, kCurrentPlayer = 0x69ccb0,
                   kCurPlayerBit = 0x69ccc4, kCurWatchPlayer = 0x69778c, kMapVisibilityBit = 0x69ccbc,
                   kPlayerDrop = 0x69d80d, kDefeatedAll = 0x699510, kGameOver = 0x6972b8, kNormalVictory = 0x69951c,
                   kGoSolo = 0x691209, kSoloPos = 0x69120c, kAdvControl = 0x697788, kLocalGamePos = 0x699554,
                   kProtocol = 0x6989f0, kNumHumans = 0x699274, kLastCheater = 0x691678, kLastDebug = 0x69167c,
                   kDebugLevel = 0x6989c8, kForceSwitchMusic = 0x699544, kMonthType = 0x698834,
                   kMonthTypeExtra = 0x697748, kWeekType = 0x697750, kWeekTypeExtra = 0x6983fc, kText = 0x6973d8,
                   kGame = 0x6994e8, kGeneralText = 0x6a5d5c, kWindowManager = 0x699280, kAdvManager = 0x699268,
                   kSoundManager = 0x6993c4, kMouseManager = 0x699260, kDPlay = 0x69d808, kHwndApp = 0x699600,
                   kColors = 0x6a7df8, kResourceNames = 0x6a5e64, kTimers = 0x698998, kChat = 0x69d7b0;
// The game object.
constexpr uint32_t kGameSize = 0x50000, kPlayers = 0x20ad0, kDisabled = 0x1f636, kDay = 0x1f63e,
                   kIsCheater = 0x1f69c, kVictory = 0x1f89c, kHeroes = 0x21620, kTownsBegin = 0x21614;
constexpr int kNumTowns = 48, kTownSize = 0x168;
// The image's functions.
constexpr uint32_t kNew = 0x616ed2, kDelete = 0x60ab30, kAutoArrayAdd = 0x558410;

std::vector<std::string> g_log;
uint32_t g_clock = 0;
bool g_trace = false;
void L(const std::string& s) {
    g_log.push_back(s);
    if (g_trace) std::fprintf(stderr, "  %s\n", s.substr(0, 120).c_str()), std::fflush(stderr);
}

// The scripted world (each side gets its own copy).
struct Script {
    std::deque<std::vector<uint8_t>> msgs;
    std::vector<uint32_t> sessionIds;
    uint8_t isHost = 0;
    std::deque<int32_t> dialogReturns;
    uint8_t loadOk = 1, receiveOk = 1, transmitSaveOk = 1, sameTeam = 0, iconic = 0, sendOk = 1;
    int32_t won = 0, lost = 0, moveType = -1, mouseX = 0, mouseY = 0;
    std::deque<uint8_t> expired;
    // The session and the lobby.
    uint8_t hasDPlay = 1, dpInit = 1, initConn = 1, hostOk = 1, joinOk = 1, regOk = 0, lobbied = 0, settingsOk = 1,
            setOk = 1, connectOk = 1;
    uint8_t connOk[6] = {1, 1, 1, 1, 1, 1};
    std::deque<uint8_t> enumOk;
    uint32_t sessions = 1, createDpid = 0x909, res = 0x88770014u;
    NetGameHost::LobbySettings settings;
    int32_t PopReturn() {
        if (dialogReturns.empty()) return 0x7805;
        const int32_t r = dialogReturns.front();
        dialogReturns.pop_front();
        return r;
    }
    uint8_t PopExpired() {
        if (expired.empty()) return 1;
        const uint8_t r = expired.front();
        expired.pop_front();
        return r;
    }
};
Script g_img;

std::vector<std::string> g_texts;
std::vector<const char*> g_textPtrs;
char g_colorNames[8][16], g_resNames[8][16];
std::string PlayerNameOf(int32_t pos) { return "Name" + N(pos); }

std::string Formatted(const char* fmt, const uint32_t* args) {
    char b[2048];
    std::vsnprintf(b, sizeof b, fmt, reinterpret_cast<va_list>(const_cast<uint32_t*>(args)));
    return b;
}
std::string DialogLine(const char* kind, const char* text, const std::array<int32_t, 11>& a) {
    std::string s = std::string(kind) + " " + text;
    for (int32_t v : a) s += " " + N(v);
    return s;
}
int32_t Sext(uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); }
// type_point from a hero's shorts (hero::getLocation): the 10/10/4-bit fields.
uint32_t PointOf(const uint8_t* hero) {
    int16_t x, y, z;
    std::memcpy(&x, hero, 2), std::memcpy(&y, hero + 2, 2), std::memcpy(&z, hero + 4, 2);
    return (uint32_t(x) & 0x3ff) | ((uint32_t(y) & 0x3ff) << 16) | ((uint32_t(z) & 0xf) << 26);
}
bool SamePoint(uint32_t a, uint32_t b) {
    return Sext(a & 0x3ff, 10) == Sext(b & 0x3ff, 10) && Sext((a >> 16) & 0x3ff, 10) == Sext((b >> 16) & 0x3ff, 10) &&
           Sext((a >> 26) & 0xf, 4) == Sext((b >> 26) & 0xf, 4);
}

// The image world.
struct Image {
    uint8_t* game = nullptr;
    std::vector<uint8_t> towns = std::vector<uint8_t>(kNumTowns * kTownSize);
    alignas(4) uint8_t textRes[0x40] = {};
    alignas(4) uint8_t wm[0x100] = {};
    alignas(4) uint8_t adv[0x400] = {};
    alignas(4) uint8_t advWindow[0x100] = {};
    alignas(4) uint8_t sound[0x200] = {};
    alignas(4) uint8_t mouse[0x100] = {};
    alignas(4) uint8_t dplay[0x100] = {};
    uint32_t dplayVtable[64] = {};
    int32_t videoState = 0;
    Image() { game = static_cast<uint8_t*>(VirtualAlloc(nullptr, kGameSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)); }
    ~Image() { VirtualFree(game, 0, MEM_RELEASE); }
    uint8_t* Player(int i) { return game + kPlayers + kPlayerRecordSize * i; }
    uint8_t* Hero(int i) { return game + kHeroes + kHeroRecordSize * i; }
};
Image* g_image = nullptr;

int HeroIdOf(uint32_t ptr) { return int((ptr - uint32_t(uintptr_t(g_image->Hero(0)))) / kHeroRecordSize); }
int PlayerIdOf(uint32_t ptr) { return int((ptr - uint32_t(uintptr_t(g_image->Player(0)))) / kPlayerRecordSize); }

// Our host.
class Host : public NetGameHost {
public:
    Script sc;
    NetGameState* s = nullptr;
    bool dplay = true;
    std::vector<uint8_t> heroes = std::vector<uint8_t>(size_t(kNumHeroes) * kHeroRecordSize);
    std::vector<uint8_t> towns = std::vector<uint8_t>(kNumTowns * kTownSize);
    std::array<uint8_t, 0x4c> victory{};
    int32_t dialogReturn = 0;
    const char* GeneralText(int id) override { return g_textPtrs[size_t(id)]; }
    void ChatSystemMsg(const std::string& text) override { L("system " + text); }
    void ChatPlayerDropMsg(const std::string& text) override { L("drop_msg " + text); }
    void ReceiveChat(const char* text, int32_t from) override {
        L("player_name " + N(from));
        L("add_chat " + PlayerNameOf(from) + ": " + text);
    }
    void NormalDialog(const char* text, const std::array<int32_t, 11>& a) override { L(DialogLine("dialog", text, a)); }
    void NormalDialogTimeOut(const char* text, const std::array<int32_t, 11>& a) override {
        L(DialogLine("dialog_timeout", text, a));
        dialogReturn = sc.PopReturn();
    }
    int32_t DialogReturn() override { return dialogReturn; }
    void ShutDown() override { L("shut_down"); }
    bool chatCleared = false;
    void ClearChat() override { chatCleared = true; }
    bool HasDPlay() override { return dplay; }
    void DestroyPlayer(uint32_t id) override { L("destroy_player " + N(id)); }
    void CloseSession() override { L("close_session"); }
    void DeleteDPlay() override {
        L("delete_dplay");
        dplay = false;
    }
    void WritePrefs() override { L("write_prefs"); }
    // transmitRemoteData / CDPlayHeroes::transmitRemoteData(DPID) down to sendIt.
    int32_t Transmit(const NetMsg* msg, int32_t toWho, bool compress, bool guaranteed) override {
        if (!s->remoteOn || !dplay) return 0;
        uint32_t dpid = 0;
        if (toWho != 0x7f) {
            dpid = s->Dpid(toWho);
            if (!dpid) return 1;
        }
        return TransmitDpid(msg, dpid, compress, guaranteed);
    }
    int32_t TransmitDpid(const NetMsg* msg, uint32_t dpid, bool compress, bool guaranteed) override {
        if (!s->remoteOn || !dplay) return 0;
        std::vector<uint8_t> b(reinterpret_cast<const uint8_t*>(msg), reinterpret_cast<const uint8_t*>(msg) + msg->size);
        NetMsg h = *msg;
        h.from = s->localGamePos;
        h.dpidFrom = s->thisNetPlayerInfo.dpid;
        std::memcpy(b.data(), &h, sizeof h);
        if (compress) L("compress");
        L("send " + Hex(b.data(), b.size()) + " " + N(dpid) + " " + N(guaranteed));
        return sc.sendOk;
    }
    NetMsg* GetRemoteData() override {
        L("get_remote");
        if (sc.msgs.empty()) return nullptr;
        const std::vector<uint8_t> b = sc.msgs.front();
        sc.msgs.pop_front();
        NetMsg* m = NewMsg(uint32_t(b.size()));
        std::memcpy(m, b.data(), b.size());
        return m;
    }
    bool IsHost() override { return sc.isHost != 0; }
    std::vector<uint32_t> EnumPlayers() override {
        L("enum_players");
        return sc.sessionIds;
    }
    std::string PlayerName(int32_t pos) override {
        L("player_name " + N(pos));
        return PlayerNameOf(pos);
    }
    void DisplayVcWinLoss(const uint8_t* c, int32_t& won, int32_t& lost) override {
        L("vc " + Hex(c, 0x4c));
        won = sc.won, lost = sc.lost;
    }
    void DisplayLcWinLoss(const uint8_t* c, int32_t& won, int32_t& lost) override {
        L("lc " + Hex(c, 0x24));
        won = sc.won, lost = sc.lost;
    }
    void StoreVictoryCondition(const uint8_t* c) override { std::memcpy(victory.data(), c, 0x4c); }
    void SetPointer(int32_t f, int32_t set) override { L("set_pointer " + N(f) + " " + N(set)); }
    void TextDialogOpen(const char* text) override {
        L(std::string("text_dialog ") + text);
        L("open");
    }
    void TextDialogClose() override { L("close"); }
    void HourGlassStart() override { L("hourglass_start"); }
    void HourGlassStop() override { L("hourglass_stop"); }
    bool LoadGame(const char* file, int32_t a, int32_t b) override {
        L(std::string("load ") + file + " " + N(a) + " " + N(b));
        return sc.loadOk != 0;
    }
    void SaveGame(const char* file) override { L(std::string("save ") + file); }
    void NextPlayer() override { L("next_player"); }
    void ComputeAdvNetControl() override { L("net_control"); }
    void CancelComputerScreen() override { L("cancel_computer"); }
    void TurnDurationStart() override { L("turn_start"); }
    void TurnDurationClear() override { L("turn_clear"); }
    bool TurnDurationExpired() override {
        L("expired");
        return sc.PopExpired() != 0;
    }
    void StartAiTheme() override { L("ai_theme"); }
    uint32_t Time() override {
        L("time");
        return g_clock += 7;
    }
    void DoNewTurn() override { L("new_turn"); }
    void UpdateHeroLocators() override { L("hero_locators"); }
    void UpdateTownLocators() override { L("town_locators"); }
    void UpdateResourceDisplay(bool d, bool u) override { L("resources " + N(d) + " " + N(u)); }
    void MouseCoords(int32_t& x, int32_t& y) override {
        L("mouse_coords");
        x = sc.mouseX, y = sc.mouseY;
    }
    void ProcessHover(int32_t x, int32_t y) override { L("hover " + N(x) + " " + N(y)); }
    bool IsIconic() override {
        L("iconic");
        return sc.iconic != 0;
    }
    void ShowWindowRestore() override { L("show_window 9"); }
    void SetForegroundWindow() override { L("foreground"); }
    void Sleep(uint32_t ms) override { L("sleep " + N(ms)); }
    void StopMp3() override { L("stop_mp3"); }
    uint32_t LoadPlaySample(const char* name) override {
        L(std::string("play_sample ") + name);
        return 0x5a;
    }
    void ClearMemSample(uint32_t id) override { L("clear_sample " + N(id)); }
    void OverrideBottomView(int32_t v, int32_t t) override { L("override_bv " + N(v) + " " + N(t)); }
    void UpdBottomView(bool a, bool b, bool c) override { L("upd_bv " + N(a) + " " + N(b) + " " + N(c)); }
    void SetVisibility(int32_t x, int32_t y, int32_t z, int32_t p, int32_t r) override {
        L("set_visibility " + N(x) + " " + N(y) + " " + N(z) + " " + N(p) + " " + N(r) + " 0");
    }
    void RedrawAfterVisibility() override {
        L("radar_full 1 1 0 0 0");
        L("complete_draw_full 0 1");
        L("wm_update");
        Time();
        L("process_message");
    }
    void ExtendedDialog(const std::string& text, int32_t res, int32_t qual) override {
        L("extended " + text + " " + N(res) + " " + N(qual) + " -1 -1 15000");
    }
    void HeroSwap(int32_t l, int32_t r) override { L("hero_swap " + N(l) + " " + N(r)); }
    bool ReceiveSaveGame(int32_t size, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) override {
        L("receive_save " + N(size) + " " + N(crc) + " " + N(from) + " " + N(inGame) + " " + N(isDiff));
        return sc.receiveOk != 0;
    }
    bool TransmitSaveGame(int32_t to, int32_t dead, bool inGame, bool makeOrig) override {
        L("transmit_save " + N(to) + " " + N(dead) + " " + N(inGame) + " " + N(makeOrig));
        return sc.transmitSaveOk != 0;
    }
    void DoNetCombat(NetMsg* msg) override { L("net_combat " + N(msg->subType)); }
    const char* ColorName(int32_t p) override { return g_colorNames[p & 7]; }
    const char* ResourceName(int32_t r) override { return g_resNames[r & 7]; }
    int32_t HeroMobility(int32_t hero) override {
        L("mobility " + N(hero));
        return 1000 + 7 * hero;
    }
    void TeleportTo(int32_t hero, uint32_t pt, int32_t a, int32_t b, int32_t c, int32_t d) override {
        L("teleport " + N(hero) + " " + N(pt) + " " + N(a) + " " + N(b) + " " + N(c) + " " + N(d));
    }
    void ClaimMine(int32_t m, int32_t p, int32_t a) override { L("claim_mine " + N(m) + " " + N(p) + " " + N(a)); }
    void ClaimTown(int32_t t, int32_t p, bool a, bool b) override {
        L("claim_town " + N(t) + " " + N(p) + " " + N(a) + " " + N(b));
    }
    void CreateBoat(int32_t x, int32_t y, int32_t z, int32_t o, bool a, bool b) override {
        L("create_boat " + N(x) + " " + N(y) + " " + N(z) + " " + N(o) + " " + N(a) + " " + N(b));
    }
    void EraseObject(uint32_t pt) override {
        L("get_cell " + N(pt));
        L("erase " + N(pt) + " 0");
    }
    void HeroDeallocate(int32_t h, bool a, bool b) override { L("dealloc " + N(h) + " " + N(a) + " " + N(b)); }
    void HeroObscureCell(int32_t h) override { L("obscure " + N(h)); }
    void ClaimGenerator(int32_t i, int32_t p) override { L("claim_gen " + N(i) + " " + N(p)); }
    void ClaimGarrison(int32_t i, int32_t p) override { L("claim_garrison " + N(i) + " " + N(p)); }
    void ClaimShipyard(uint32_t pt, int32_t p) override { L("claim_shipyard " + N(pt) + " " + N(p)); }
    void CompleteDraw(bool f) override { L("complete_draw " + N(f)); }
    void UpdateScreen(int32_t a, int32_t b) override { L("update_screen " + N(a) + " " + N(b)); }
    bool HeroAt(int32_t hero, const uint8_t point[4]) override {
        uint32_t p;
        std::memcpy(&p, point, 4);
        return SamePoint(PointOf(HeroRecord(hero)), p);
    }
    void SetHeroContext(int32_t h, int32_t a, bool b, bool c) override {
        L("hero_context " + N(h) + " " + N(a) + " " + N(b) + " " + N(c));
    }
    void SetTownContext(int32_t t, bool a, bool b) override { L("town_context " + N(t) + " " + N(a) + " " + N(b)); }
    int32_t MoveHero(int32_t dir, bool standEnd, uint8_t trigger[4]) override {
        L("move_hero " + N(dir) + " " + N(standEnd));
        const uint32_t t = 0x00050003u;
        std::memcpy(trigger, &t, 4);
        return sc.moveType;
    }
    void DoAiEvent(int32_t hero, const uint8_t trigger[4]) override {
        uint32_t t;
        std::memcpy(&t, trigger, 4);
        L("ai_event " + N(hero) + " " + N(sc.moveType) + " " + N(t));
    }
    bool HeroExists(int32_t hero) override { return hero != -1; }
    void HeroRestoreCell(int32_t hero) override { L("restore_cell " + N(hero)); }
    uint8_t* HeroRecord(int32_t hero) override { return heroes.data() + size_t(hero) * kHeroRecordSize; }
    uint8_t* TownRecord(int32_t town) override { return towns.data() + size_t(town) * kTownSize; }
    void ReadCombatInit(const NetMsg*) override { L("read_combat_init"); }
    void NewDPlay() override {
        L("dplay_ctor");
        dplay = true;
        sc.res = 0;  // a new session's m_res
    }
    bool DPlayInit() override {
        L("dplay_init");
        return sc.dpInit != 0;
    }
    void DPlaySetGuid() override { L("set_guid"); }
    void DPlayErrorDesc(char* out) override {
        L("error_desc " + N(int32_t(sc.res)));
        std::snprintf(out, 32, "Err%d", int32_t(sc.res));
    }
    void MessageBeep() override { L("beep"); }
    uint32_t connections = 0;
    NetConnection Conn(int kind, const std::string& line) {
        L(line);
        return sc.connOk[kind] ? 0x100u + uint32_t(kind) : 0u;
    }
    NetConnection CreateTcpipConnection(const char* a, const char* n) override {
        return Conn(2, std::string("tcp ") + a + " " + n);
    }
    NetConnection CreateIpxConnection(const char* n) override { return Conn(1, std::string("ipx ") + n); }
    NetConnection CreateModemConnection(const char* n, const char* p) override {
        return Conn(5, std::string("modem ") + n + " " + (p ? p : "null"));
    }
    NetConnection CreateSerialConnection(const char* n, uintptr_t c) override {
        return Conn(4, std::string("serial ") + n + " " + N(uint32_t(c)));
    }
    bool DPlayInitConnection(NetConnection) override {
        L("init_connection");
        return sc.initConn != 0;
    }
    void DeleteConnection(NetConnection) override {}
    bool RegOpenKey(const char* key) override {
        L(std::string("reg_open ") + key);
        return sc.regOk != 0;
    }
    void RegCloseKey() override { L("reg_close"); }
    bool TestLobbied() override {
        L("test_lobbied");
        return sc.lobbied != 0;
    }
    void RegisterApp(const char* a, const char* f, const char* c, const char* e) override {
        L(std::string("register_app ") + a + " " + f + " [" + c + "] " + e);
    }
    bool HostSession(const char* n, uint32_t f, uint32_t m) override {
        L(std::string("host_session ") + n + " " + N(f) + " " + N(m));
        return sc.hostOk != 0;
    }
    bool EnumSessions(uint32_t t, uint32_t f, uint32_t& count) override {
        L("enum_sessions " + N(t) + " " + N(f));
        const uint8_t ok = sc.enumOk.empty() ? 1 : sc.enumOk.front();
        if (!sc.enumOk.empty()) sc.enumOk.pop_front();
        count = ok ? sc.sessions : 0;
        return ok != 0;
    }
    bool JoinFirstSession() override {
        L("join_session 77");
        return sc.joinOk != 0;
    }
    void DestroySessions() override {}
    uint32_t CreatePlayer(const char* name, int32_t version) override {
        L(std::string("create_player ") + name + " " + N(version));
        return sc.createDpid;
    }
    void MapHeaderGet(const char* p, const char* f) override { L(std::string("map_header ") + p + " " + f); }
    bool GetConnectionSettings(LobbySettings& out) override {
        L("get_settings");
        if (!sc.settingsOk) return false;
        out = sc.settings;
        return true;
    }
    bool SetConnectionSettings(const LobbySettings& in) override {
        L("set_settings " + N(in.flags) + " " + N(in.sessionFlags) + " " + in.playerName);
        return sc.setOk != 0;
    }
    bool LobbyConnect() override {
        L("connect");
        return sc.connectOk != 0;
    }
    void DeleteConnectionSettings() override {}
    void CopyHero(int32_t hero, const uint8_t* record) override {
        int32_t id;
        std::memcpy(&id, record + 0x1a, 4);
        L("hero_copy " + N(hero) + " " + N(id));
    }
};

// The image's state from ours, and back.
void ToImage(const NetGameState& s, Image& im, const Host& h) {
    for (int i = 0; i < kNumPlayers; ++i) std::memcpy(im.Player(i), s.players[size_t(i)].data(), kPlayerRecordSize);
    std::memcpy(im.game + kDisabled, s.playerDisabled.data(), 8);
    im.game[kDisabled - 2] = s.numPlayers, im.game[kDisabled - 1] = s.numDeadPlayers;
    std::memcpy(im.game + kDay, &s.day, 2), std::memcpy(im.game + kDay + 2, &s.week, 2),
        std::memcpy(im.game + kDay + 4, &s.month, 2);
    im.game[kIsCheater] = s.isCheater;
    std::memcpy(im.game + 0x1f879, s.teams.data(), 16);
    std::memcpy(im.game + kHeroes, h.heroes.data(), h.heroes.size());
    std::memcpy(im.towns.data(), h.towns.data(), h.towns.size());
    std::memset(im.game + kVictory, 0, 0x4c);
    At<int32_t>(kRemoteOn) = s.remoteOn;
    At<uint8_t>(kGameMode) = s.gameMode;
    At<uint8_t>(kFollowPlayerMode) = s.followPlayerMode;
    At<uint8_t>(kWeMoved) = s.weMoved;
    std::memcpy(&At<uint8_t>(kThisNetPlayerInfo), &s.thisNetPlayerInfo, sizeof s.thisNetPlayerInfo);
    std::memcpy(&At<uint8_t>(kConfig + 0xbf), s.networkDefaultName, 21);
    std::memcpy(&At<uint8_t>(kConfig + 0x98), s.rcFile, 13);
    std::memcpy(&At<uint8_t>(kConfig + 0xb2), s.scFile, 13);
    im.videoState = s.videoGameState;
    At<int32_t>(kNetLocalGamePos) = s.netLocalGamePos;
    At<int32_t>(kPlayerTurn) = s.playerTurn;
    At<uint32_t>(kCurrentPlayer) = s.currentPlayer == NetGameState::kNullPlayer
                                       ? 0
                                       : uint32_t(uintptr_t(im.Player(0))) + uint32_t(s.currentPlayer * kPlayerRecordSize);
    At<uint8_t>(kCurPlayerBit) = s.curPlayerBit;
    At<int32_t>(kCurWatchPlayer) = s.curWatchPlayer;
    At<uint8_t>(kMapVisibilityBit) = s.mapVisibilityBit;
    At<uint8_t>(kPlayerDrop) = s.playerDrop;
    At<int32_t>(kDefeatedAll) = s.defeatedAllPlayers;
    At<int32_t>(kGameOver) = s.gameOver;
    At<uint8_t>(kNormalVictory) = s.normalVictory;
    At<uint8_t>(kGoSolo) = s.goSolo;
    At<int32_t>(kSoloPos) = s.soloPos;
    At<int32_t>(kAdvControl) = s.thisNetGotAdventureControl;
    At<int32_t>(kLocalGamePos) = s.localGamePos;
    At<int32_t>(kProtocol) = s.mpNetProtocol;
    At<int32_t>(kNumHumans) = s.numHumanPlayers;
    At<int32_t>(kLastCheater) = s.lastCheaterState;
    At<int32_t>(kLastDebug) = s.lastDebugState;
    At<int32_t>(kDebugLevel) = s.debugLevel;
    At<uint32_t>(kForceSwitchMusic) = s.forceSwitchMusic;
    At<int32_t>(kMonthType) = s.monthType, At<int32_t>(kMonthTypeExtra) = s.monthTypeExtra;
    At<int32_t>(kWeekType) = s.weekType, At<int32_t>(kWeekTypeExtra) = s.weekTypeExtra;
    std::memcpy(&At<uint8_t>(kText), s.text, sizeof s.text);
    *reinterpret_cast<int32_t*>(im.sound + 0x84) = s.playSounds;
    At<uint8_t>(0x699550) = s.mPlayer, At<uint8_t>(0x699551) = s.mPlayerHost;
    std::memcpy(&At<uint8_t>(0x697758), s.tcpAddress, 21);
    At<int32_t>(0x6994e4) = s.mpBaseType;
    At<uint8_t>(0x69d814) = s.dpsdInside;
    At<uint8_t>(kConfig + 0xd4) = s.configAfterName;
    std::memcpy(&At<uint8_t>(0x6993e0), s.mapName, 256);
    std::memcpy(im.game + 0x1f6d9, s.setupFilename, 251);
    std::memcpy(im.game + 0x1f7d4, s.setupPath, 100);
    *reinterpret_cast<uint32_t*>(im.dplay + 0x40) = h.sc.res;
    *reinterpret_cast<int32_t*>(im.adv + 0xec) = s.lastHoverX;
    *reinterpret_cast<int32_t*>(im.adv + 0x394) = s.bottomViewType;
    *reinterpret_cast<int32_t*>(im.adv + 0x398) = s.bottomViewOverride;
    im.dplay[0x56] = h.sc.isHost;
}
NetGameState FromImage(Image& im, const NetGameState& like) {
    NetGameState s = like;
    for (int i = 0; i < kNumPlayers; ++i) std::memcpy(s.players[size_t(i)].data(), im.Player(i), kPlayerRecordSize);
    std::memcpy(s.playerDisabled.data(), im.game + kDisabled, 8);
    s.numPlayers = im.game[kDisabled - 2], s.numDeadPlayers = im.game[kDisabled - 1];
    std::memcpy(&s.day, im.game + kDay, 2), std::memcpy(&s.week, im.game + kDay + 2, 2),
        std::memcpy(&s.month, im.game + kDay + 4, 2);
    s.remoteOn = At<int32_t>(kRemoteOn);
    s.gameMode = At<uint8_t>(kGameMode);
    s.followPlayerMode = At<uint8_t>(kFollowPlayerMode);
    s.weMoved = At<uint8_t>(kWeMoved);
    std::memcpy(&s.thisNetPlayerInfo, &At<uint8_t>(kThisNetPlayerInfo), sizeof s.thisNetPlayerInfo);
    std::memcpy(s.networkDefaultName, &At<uint8_t>(kConfig + 0xbf), 21);
    s.netLocalGamePos = At<int32_t>(kNetLocalGamePos);
    s.playerTurn = At<int32_t>(kPlayerTurn);
    const uint32_t cp = At<uint32_t>(kCurrentPlayer);
    const int32_t delta = int32_t(cp - uint32_t(uintptr_t(im.Player(0))));
    s.currentPlayer = !cp ? NetGameState::kNullPlayer : delta % kPlayerRecordSize ? -100000 : delta / kPlayerRecordSize;
    s.curPlayerBit = At<uint8_t>(kCurPlayerBit);
    s.curWatchPlayer = At<int32_t>(kCurWatchPlayer);
    s.mapVisibilityBit = At<uint8_t>(kMapVisibilityBit);
    s.playerDrop = At<uint8_t>(kPlayerDrop);
    s.defeatedAllPlayers = At<int32_t>(kDefeatedAll);
    s.gameOver = At<int32_t>(kGameOver);
    s.normalVictory = At<uint8_t>(kNormalVictory);
    s.goSolo = At<uint8_t>(kGoSolo);
    s.soloPos = At<int32_t>(kSoloPos);
    s.thisNetGotAdventureControl = At<int32_t>(kAdvControl);
    s.numHumanPlayers = At<int32_t>(kNumHumans);
    s.lastCheaterState = At<int32_t>(kLastCheater);
    s.lastDebugState = At<int32_t>(kLastDebug);
    s.forceSwitchMusic = At<uint32_t>(kForceSwitchMusic);
    s.monthType = At<int32_t>(kMonthType), s.monthTypeExtra = At<int32_t>(kMonthTypeExtra);
    s.weekType = At<int32_t>(kWeekType), s.weekTypeExtra = At<int32_t>(kWeekTypeExtra);
    std::memcpy(s.text, &At<uint8_t>(kText), sizeof s.text);
    s.playSounds = *reinterpret_cast<int32_t*>(im.sound + 0x84);
    s.mpBaseType = At<int32_t>(0x6994e4);
    s.mpNetProtocol = At<int32_t>(kProtocol);
    s.gameMode = At<uint8_t>(kGameMode);
    s.dpsdInside = At<uint8_t>(0x69d814);
    s.configAfterName = At<uint8_t>(kConfig + 0xd4);
    std::memcpy(s.mapName, &At<uint8_t>(0x6993e0), 256);
    s.lastHoverX = *reinterpret_cast<int32_t*>(im.adv + 0xec);
    s.bottomViewType = *reinterpret_cast<int32_t*>(im.adv + 0x394);
    s.bottomViewOverride = *reinterpret_cast<int32_t*>(im.adv + 0x398);
    return s;
}
// Differences between two states, named.
std::vector<std::string> Diff(const NetGameState& a, const NetGameState& b) {
    std::vector<std::string> out;
    for (int i = 0; i < kNumPlayers; ++i)
        for (int k = 0; k < kPlayerRecordSize; ++k)
            if (a.players[size_t(i)][size_t(k)] != b.players[size_t(i)][size_t(k)]) {
                out.push_back("player " + N(i) + " +0x" + Hex(&k, 2) + " " + N(a.players[size_t(i)][size_t(k)]) + "/" +
                              N(b.players[size_t(i)][size_t(k)]));
                break;
            }
#define CMP(f) \
    if (a.f != b.f) out.push_back(#f " " + N(int64_t(a.f)) + "/" + N(int64_t(b.f)));
    for (int i = 0; i < 8; ++i) CMP(playerDisabled[size_t(i)]);
    CMP(numPlayers) CMP(numDeadPlayers) CMP(day) CMP(week) CMP(month)
    CMP(remoteOn) CMP(gameMode) CMP(followPlayerMode) CMP(weMoved) CMP(thisNetPlayerInfo.dpid)
    CMP(thisNetPlayerInfo.version) CMP(netLocalGamePos) CMP(playerTurn) CMP(currentPlayer) CMP(curPlayerBit)
    CMP(curWatchPlayer) CMP(mapVisibilityBit) CMP(playerDrop) CMP(defeatedAllPlayers) CMP(gameOver) CMP(normalVictory)
    CMP(goSolo) CMP(soloPos) CMP(thisNetGotAdventureControl) CMP(numHumanPlayers) CMP(lastCheaterState)
    CMP(lastDebugState) CMP(forceSwitchMusic) CMP(monthType) CMP(monthTypeExtra) CMP(weekType) CMP(weekTypeExtra)
    CMP(playSounds) CMP(lastHoverX) CMP(bottomViewType) CMP(bottomViewOverride) CMP(mpBaseType) CMP(mpNetProtocol)
    CMP(dpsdInside) CMP(configAfterName)
#undef CMP
    if (std::strcmp(a.thisNetPlayerInfo.name, b.thisNetPlayerInfo.name)) out.push_back("thisNetPlayerInfo.name");
    if (std::memcmp(a.networkDefaultName, b.networkDefaultName, 21)) out.push_back("networkDefaultName");
    if (std::strcmp(a.text, b.text)) out.push_back(std::string("g_text ") + a.text + " / " + b.text);
    if (std::strcmp(a.mapName, b.mapName)) out.push_back("g_mapName");
    return out;
}

// An image message from bytes (the image's heap: its destroyMsg frees it).
uint32_t ImageMsg(const std::vector<uint8_t>& b) {
    uint8_t* m = ref::CallCdecl<uint8_t*>(kNew, uint32_t(b.size()));
    std::memcpy(m, b.data(), b.size());
    return uint32_t(uintptr_t(m));
}

class Saved {
public:
    Saved(uint32_t at, size_t n) : p_(reinterpret_cast<uint8_t*>(uintptr_t(at))), bytes_(p_, p_ + n) {}
    ~Saved() {
        DWORD old;
        VirtualProtect(p_, bytes_.size(), PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(p_, bytes_.data(), bytes_.size());
        VirtualProtect(p_, bytes_.size(), old, &old);
    }

private:
    uint8_t* p_;
    std::vector<uint8_t> bytes_;
};

// The image's traps.
void InstallTraps(calltrap::Traps& t, Image& im) {
    auto log = [](const char* s) { return [s](const Call&) { L(s); return 0u; }; };
    t.Add(0x4f82e0, 0, Conv::Callee, [](const Call&) { L("time"); return g_clock += 7; });
    t.Add(0x50c1b0, 0, Conv::Callee, log("write_prefs"));
    t.Add(0x5532b0, 1, Conv::Callee, [](const Call&) { L("compress"); return 0u; });  // CDPlayHeroes::compressMsg
    t.Add(0x5533d0, 3, Conv::Callee, [](const Call& c) {  // CDPlayHeroes::sendIt(msg, dpidTo, guaranteed)
        const uint8_t* m = reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0)));
        uint32_t size;
        std::memcpy(&size, m + 12, 4);
        L("send " + Hex(m, size) + " " + N(c.A(1)) + " " + N(c.A(2) & 0xff));
        return uint32_t(g_img.sendOk);
    });
    t.Add(0x553040, 2, Conv::Callee, [](const Call&) {  // CDPlayHeroes::getRemoteData
        L("get_remote");
        if (g_img.msgs.empty()) return 0u;
        const uint32_t m = ImageMsg(g_img.msgs.front());
        g_img.msgs.pop_front();
        return m;
    });
    t.Add(0x553aa0, 0, Conv::Cdecl, [](const Call& c) {  // CChatManager::systemMsg(this, fmt, ...)
        L("system " + Formatted(reinterpret_cast<const char*>(uintptr_t(c.A(1))), c.args + 2));
        return 0u;
    });
    t.Add(0x553b60, 0, Conv::Cdecl, [](const Call& c) {  // CChatManager::playerDropMsg
        L("drop_msg " + Formatted(reinterpret_cast<const char*>(uintptr_t(c.A(1))), c.args + 2));
        return 0u;
    });
    t.Add(0x553840, 0, Conv::Cdecl, [](const Call& c) {  // CChatManager::addChat
        L("add_chat " + Formatted(reinterpret_cast<const char*>(uintptr_t(c.A(1))), c.args + 2));
        return 0u;
    });
    static char nameBuf[8][16];
    t.Add(0x4ceb60, 1, Conv::Callee, [](const Call& c) {  // game::getPlayerName
        L("player_name " + N(c.I(0)));
        char* b = nameBuf[c.A(0) & 7];
        std::snprintf(b, 16, "%s", PlayerNameOf(c.I(0)).c_str());
        return uint32_t(uintptr_t(b));
    });
    t.Add(0x4badb0, 0, Conv::Callee, [](const Call& c) {  // playerData::getName
        const int pos = PlayerIdOf(c.ecx);
        L("player_name " + N(pos));
        char* b = nameBuf[pos & 7];
        std::snprintf(b, 16, "%s", PlayerNameOf(pos).c_str());
        return uint32_t(uintptr_t(b));
    });
    auto dialog = [](const char* kind, bool timeout) {
        return [kind, timeout](const Call& c) {
            std::array<int32_t, 11> a{};
            a[0] = int32_t(c.edx);
            for (int i = 0; i < 10; ++i) a[size_t(i + 1)] = c.I(i);
            L(DialogLine(kind, reinterpret_cast<const char*>(uintptr_t(c.ecx)), a));
            if (timeout) *reinterpret_cast<int32_t*>(g_image->wm + 0x38) = g_img.PopReturn();
            return 0u;
        };
    };
    t.Add(0x4f6570, 10, Conv::Callee, dialog("dialog", false));
    t.Add(0x4f6530, 10, Conv::Callee, dialog("dialog_timeout", true));
    t.Add(0x4f3690, 0, Conv::Callee, log("shut_down"));
    t.Add(0x5296d0, 2, Conv::Callee, [](const Call& c) {
        L("same_team " + N(c.I(0)) + " " + N(c.I(1)));
        return uint32_t(g_img.sameTeam);
    });
    auto winloss = [](const char* kind, size_t n) {
        return [kind, n](const Call& c) {  // (condition&, won&, lost&, bool)
            L(std::string(kind) + " " + Hex(reinterpret_cast<const void*>(uintptr_t(c.ecx)), n));
            *reinterpret_cast<int32_t*>(uintptr_t(c.edx)) = g_img.won;
            *reinterpret_cast<int32_t*>(uintptr_t(c.A(0))) = g_img.lost;
            return 1u;
        };
    };
    t.Add(0x4f15e0, 2, Conv::Callee, winloss("vc", 0x4c));
    t.Add(0x4f2960, 2, Conv::Callee, winloss("lc", 0x24));
    t.Add(0x50cca0, 2, Conv::Callee, [](const Call& c) { L("set_pointer " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x4907e0, 1, Conv::Callee, [](const Call& c) { return c.ecx; });  // CTextDialog::CTextDialog
    t.Add(0x490820, 2, Conv::Callee, [](const Call& c) {                  // CTextDialog::setup
        L(std::string("text_dialog ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))));
        return 1u;
    });
    t.Add(0x5feae0, 2, Conv::Callee, log("open"));   // heroWindow::open
    t.Add(0x5fec60, 1, Conv::Callee, log("close"));  // heroWindow::close
    t.Add(0x48fe90, 0, Conv::Callee, [](const Call&) { return 0u; });  // TDialogBox::~TDialogBox
    t.Add(0x577790, 0, Conv::Callee, log("hourglass_start"));  // startMouseThread
    t.Add(0x577810, 0, Conv::Callee, log("hourglass_stop"));   // stopMouseThread
    t.Add(0x4bf330, 3, Conv::Callee, [](const Call& c) {
        L(std::string("load ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))) + " " + N(c.I(1)) + " " + N(c.I(2)));
        return uint32_t(g_img.loadOk);
    });
    t.Add(0x4beea0, 5, Conv::Callee, [](const Call& c) {
        L(std::string("save ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))));
        return 1u;
    });
    t.Add(0x4c6fe0, 0, Conv::Callee, log("next_player"));
    t.Add(0x41a660, 0, Conv::Callee, log("net_control"));
    t.Add(0x4ca530, 0, Conv::Callee, log("cancel_computer"));
    t.Add(0x557d90, 0, Conv::Callee, log("turn_start"));
    t.Add(0x557d60, 0, Conv::Callee, log("turn_clear"));
    t.Add(0x557aa0, 0, Conv::Callee, [](const Call&) { L("expired"); return uint32_t(g_img.PopExpired()); });
    t.Add(0x4c6f40, 0, Conv::Callee, log("ai_theme"));
    t.Add(0x4cc7d0, 0, Conv::Callee, log("new_turn"));
    t.Add(0x4032e0, 3, Conv::Callee, log("hero_locators"));
    t.Add(0x403420, 3, Conv::Callee, log("town_locators"));
    t.Add(0x403f00, 2, Conv::Callee, [](const Call& c) {
        L("resources " + N(c.A(0) & 0xff) + " " + N(c.A(1) & 0xff));
        return 0u;
    });
    t.Add(0x50d500, 2, Conv::Callee, [](const Call& c) {
        L("mouse_coords");
        *reinterpret_cast<int32_t*>(uintptr_t(c.A(0))) = g_img.mouseX;
        *reinterpret_cast<int32_t*>(uintptr_t(c.A(1))) = g_img.mouseY;
        return 0u;
    });
    t.Add(0x40e360, 2, Conv::Callee, [](const Call& c) { L("hover " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x59b010, 0, Conv::Callee, log("stop_mp3"));
    t.Add(0x59a470, 0, Conv::Callee, [](const Call& c) {
        L(std::string("play_sample ") + reinterpret_cast<const char*>(uintptr_t(c.ecx)));
        return 0x5au;
    });
    t.Add(0x59a410, 2, Conv::Callee, [](const Call& c) { L("clear_sample " + N(c.A(0))); return 0u; });
    t.Add(0x415d60, 2, Conv::Callee, [](const Call& c) { L("override_bv " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x415de0, 3, Conv::Callee, [](const Call& c) {
        L("upd_bv " + N(c.A(0) & 0xff) + " " + N(c.A(1) & 0xff) + " " + N(c.A(2) & 0xff));
        return 0u;
    });
    t.Add(0x49d160, 6, Conv::Callee, [](const Call& c) {
        L("set_visibility " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.I(2)) + " " + N(c.I(3)) + " " + N(c.I(4)) + " " +
          N(c.I(5)));
        return 0u;
    });
    t.Add(0x412c40, 6, Conv::Callee, [](const Call& c) {
        L("radar_full " + N(c.A(1) & 0xff) + " " + N(c.A(2) & 0xff) + " " + N(c.A(3) & 0xff) + " " + N(c.A(4) & 0xff) +
          " " + N(c.A(5) & 0xff));
        return 0u;
    });
    t.Add(0x40f3f0, 5, Conv::Callee, [](const Call& c) {
        L("complete_draw_full " + N(c.A(3) & 0xff) + " " + N(c.A(4) & 0xff));
        return 0u;
    });
    t.Add(0x602bd0, 4, Conv::Callee, log("wm_update"));
    t.Add(0x4f7fb0, 0, Conv::Callee, log("process_message"));
    t.Add(0x4f7690, 3, Conv::Callee, [](const Call& c) {  // extendedDialog(text, vector&, x, y, timeout)
        const uint32_t* v = reinterpret_cast<const uint32_t*>(uintptr_t(c.edx));
        const int32_t* first = reinterpret_cast<const int32_t*>(uintptr_t(v[1]));
        L(std::string("extended ") + reinterpret_cast<const char*>(uintptr_t(c.ecx)) + " " + N(first[0]) + " " +
          N(first[1]) + " " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.I(2)));
        return 0u;
    });
    t.Add(0x4aadf0, 2, Conv::Callee, [](const Call& c) {
        L("hero_swap " + N(HeroIdOf(c.A(0))) + " " + N(HeroIdOf(c.A(1))));
        return 0u;
    });
    t.Add(0x4cbd40, 5, Conv::Callee, [](const Call& c) {
        L("receive_save " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.I(2)) + " " + N(c.A(3) & 0xff) + " " +
          N(c.A(4) & 0xff));
        return uint32_t(g_img.receiveOk);
    });
    t.Add(0x4cafd0, 4, Conv::Callee, [](const Call& c) {
        L("transmit_save " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.A(2) & 0xff) + " " + N(c.A(3) & 0xff));
        return uint32_t(g_img.transmitSaveOk);
    });
    t.Add(0x4acd70, 1, Conv::Callee, [](const Call& c) {
        int32_t sub;
        std::memcpy(&sub, reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0))) + 8, 4);
        L("net_combat " + N(sub));
        return 1u;
    });
    t.Add(0x4e4d90, 0, Conv::Callee, [](const Call& c) {
        const int id = HeroIdOf(c.ecx);
        L("mobility " + N(id));
        return uint32_t(1000 + 7 * id);
    });
    t.Add(0x41d930, 6, Conv::Callee, [](const Call& c) {  // teleportTo(hero*, point, ...)
        L("teleport " + N(c.A(0) ? HeroIdOf(c.A(0)) : -1) + " " + N(c.A(1)) + " " + N(c.I(2)) + " " + N(c.A(3) & 0xff) +
          " " + N(c.A(4) & 0xff) + " " + N(c.A(5) & 0xff));
        return 0u;
    });
    t.Add(0x4c66e0, 3, Conv::Callee, [](const Call& c) {
        L("claim_mine " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.I(2)));
        return 0u;
    });
    t.Add(0x4c61e0, 4, Conv::Callee, [](const Call& c) {
        L("claim_town " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.A(2) & 0xff) + " " + N(c.A(3) & 0xff));
        return 0u;
    });
    t.Add(0x4bb250, 6, Conv::Callee, [](const Call& c) {
        L("create_boat " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.I(2)) + " " + N(c.I(3)) + " " + N(c.A(4) & 0xff) +
          " " + N(c.A(5) & 0xff));
        return 0u;
    });
    t.Add(0x412bd0, 1, Conv::Callee, [](const Call& c) { L("get_cell " + N(c.A(0))); return 0x1000u; });
    t.Add(0x4aabb0, 3, Conv::Callee, [](const Call& c) { L("erase " + N(c.A(1)) + " " + N(c.I(2))); return 0u; });
    t.Add(0x4d9ec0, 2, Conv::Callee, [](const Call& c) {
        L("dealloc " + N(HeroIdOf(c.ecx)) + " " + N(c.A(0) & 0xff) + " " + N(c.A(1) & 0xff));
        return 0u;
    });
    t.Add(0x4d75d0, 2, Conv::Callee, [](const Call& c) {  // obscureCell(type, id)
        L("obscure " + N(HeroIdOf(c.ecx)));
        (void)c;
        return 0u;
    });
    t.Add(0x4c67b0, 2, Conv::Callee, [](const Call& c) { L("claim_gen " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x4c6960, 2, Conv::Callee, [](const Call& c) { L("claim_garrison " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x4c6a30, 2, Conv::Callee, [](const Call& c) { L("claim_shipyard " + N(c.A(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x40f870, 1, Conv::Callee, [](const Call& c) { L("complete_draw " + N(c.A(0) & 0xff)); return 0u; });
    t.Add(0x40f270, 2, Conv::Callee, [](const Call& c) { L("update_screen " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(0x417b20, 4, Conv::Callee, [](const Call& c) {
        L("hero_context " + N(c.I(0)) + " " + N(c.I(1)) + " " + N(c.A(2) & 0xff) + " " + N(c.A(3) & 0xff));
        return 0u;
    });
    t.Add(0x417830, 3, Conv::Callee, [](const Call& c) {
        L("town_context " + N(c.I(0)) + " " + N(c.A(1) & 0xff) + " " + N(c.A(2) & 0xff));
        return 0u;
    });
    static uint8_t cell[0x20];
    t.Add(0x4805e0, 7, Conv::Callee, [](const Call& c) {  // moveHero(dir, standEnd, trigger&, ...)
        L("move_hero " + N(c.I(0)) + " " + N(c.A(1) & 0xff));
        *reinterpret_cast<uint32_t*>(uintptr_t(c.A(2))) = 0x00050003u;
        if (g_img.moveType < 0) return 0u;
        std::memset(cell, 0, sizeof cell);
        cell[0x1e] = uint8_t(g_img.moveType);  // NewmapCell::m_type
        return uint32_t(uintptr_t(cell));
    });
    t.Add(0x4acca0, 3, Conv::Callee, [](const Call& c) {
        const uint8_t* cl = reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0)));
        L("ai_event " + N(HeroIdOf(c.A(1))) + " " + N(cl[0x1e]) + " " + N(c.A(2)));
        return 0u;
    });
    t.Add(0x4d76e0, 0, Conv::Callee, [](const Call& c) { L("restore_cell " + N(HeroIdOf(c.ecx))); return 0u; });
    t.Add(0x512e00, 1, Conv::Callee, [](const Call&) { L("read_combat_init"); return 1u; });
    t.Add(0x406480, 1, Conv::Callee, [](const Call& c) {  // hero::operator=
        int32_t id;
        std::memcpy(&id, reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0))) + 0x1a, 4);
        L("hero_copy " + N(HeroIdOf(c.ecx)) + " " + N(id));
        return c.ecx;
    });
    t.Add(0x554e10, 0, Conv::Callee, [](const Call&) { return 0u; });  // CAnimatedDlg::tickAnimation
    t.Add(0x4ed490, 0, Conv::Callee, [](const Call&) { return 0u; });  // pollSound
    t.Add(0x490b20, 1, Conv::Callee, [](const Call&) { L("exit"); return 1u; });  // CTextDialog::exitDialog
    (void)im;
}

}  // namespace

TEST(Diff_NetGame) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 12) test::Fail(__FILE__, __LINE__, what);
    };
    Image im;
    g_image = &im;
    g_trace = std::getenv("H3_NETGAME_TRACE") != nullptr;
    Saved saved[] = {{kRemoteOn, 4},        {kGameMode, 1},       {kFollowPlayerMode, 1}, {kWeMoved, 1},
                     {kThisNetPlayerInfo, 0x20}, {kConfig + 0x98, 0x3c}, {kVideoGameState, 4}, {kNetLocalGamePos, 4},
                     {kPlayerTurn, 4},      {kCurrentPlayer, 4},  {kCurPlayerBit, 1},     {kCurWatchPlayer, 4},
                     {kMapVisibilityBit, 1}, {kPlayerDrop, 1},    {kDefeatedAll, 4},      {kGameOver, 4},
                     {kNormalVictory, 1},   {kGoSolo, 1},         {kSoloPos, 4},          {kAdvControl, 4},
                     {kLocalGamePos, 4},    {kProtocol, 4},       {kNumHumans, 4},        {kLastCheater, 4},
                     {kLastDebug, 4},       {kDebugLevel, 4},     {kForceSwitchMusic, 4}, {kMonthType, 4},
                     {kMonthTypeExtra, 4},  {kWeekType, 4},       {kWeekTypeExtra, 4},    {kText, 512},
                     {kGame, 4},            {kGeneralText, 4},    {kWindowManager, 4},    {kAdvManager, 4},
                     {kSoundManager, 4},    {kMouseManager, 4},   {kDPlay, 4},            {kHwndApp, 4},
                     {kColors, 32},         {kResourceNames, 32}, {kTimers, 4},           {0x63a0a8, 4}, {kChat, 0x30},
                     {0x699550, 2}, {0x697758, 21}, {0x6994e4, 4}, {0x69d814, 1}, {0x6993e0, 256}, {0x63a2fc, 4},
                     {0x63a008, 8},
                     {0x63a2a8, 12}};
    (void)saved;
    // genrltxt.
    g_texts.assign(700, std::string());
    for (size_t i = 0; i < g_texts.size(); ++i) g_texts[i] = "text" + N(int64_t(i));
    g_texts[6] = "%s was defeated";
    g_texts[14] = "%s's turn";
    g_texts[40] = "%s is active";
    g_texts[352] = "It is %s's turn";
    g_texts[359] = "Gift from %s";
    g_texts[360] = "%s asks for %s";
    g_texts[469] = "Computer";
    g_texts[470] = "%s dropped";
    g_textPtrs.clear();
    for (auto& s : g_texts) g_textPtrs.push_back(s.c_str());
    const uint32_t lines = uint32_t(uintptr_t(g_textPtrs.data()));
    std::memcpy(im.textRes + 0x20, &lines, 4);
    for (int i = 0; i < 8; ++i) {
        std::snprintf(g_colorNames[i], 16, "Color%d", i);
        std::snprintf(g_resNames[i], 16, "Res%d", i);
        At<uint32_t>(kColors + 4 * i) = uint32_t(uintptr_t(g_colorNames[i]));
        At<uint32_t>(kResourceNames + 4 * i) = uint32_t(uintptr_t(g_resNames[i]));
    }
    At<uint32_t>(kGame) = uint32_t(uintptr_t(im.game));
    At<uint32_t>(kGeneralText) = uint32_t(uintptr_t(im.textRes));
    At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(im.wm));
    At<uint32_t>(kAdvManager) = uint32_t(uintptr_t(im.adv));
    *reinterpret_cast<uint32_t*>(im.adv + 0x44) = uint32_t(uintptr_t(im.advWindow));
    At<uint32_t>(kSoundManager) = uint32_t(uintptr_t(im.sound));
    At<uint32_t>(kMouseManager) = uint32_t(uintptr_t(im.mouse));
    At<uint32_t>(kVideoGameState) = uint32_t(uintptr_t(&im.videoState));
    At<uint32_t>(kHwndApp) = 0x1234;
    alignas(4) static uint8_t chatLines[20 * 0x88];
    At<uint32_t>(kChat) = uint32_t(uintptr_t(chatLines));
    *reinterpret_cast<uint32_t*>(im.game + kTownsBegin) = uint32_t(uintptr_t(im.towns.data()));

    calltrap::Traps traps;
    InstallTraps(traps, im);
    // The fake g_dPlay: CDPlayHeroes' own vtable (0x640d04) with its DirectPlay calls trapped; isHost reads +0x56,
    // getLastError +0x40.
    traps.Add(0x497040, 1, Conv::Callee, [](const Call& c) { L("destroy_player " + N(c.A(0))); return 1u; });
    traps.Add(0x5522f0, 1, Conv::Callee, [](const Call&) { L("delete_dplay"); return 0u; });
    traps.Add(0x497290, 0, Conv::Callee, [](const Call&) { L("close_session"); return 1u; });
    traps.Add(0x498870, 0, Conv::Callee, [](const Call& c) {  // CDPlayLobby(): its fields zero (m_res 0)
        L("dplay_ctor");
        std::memset(reinterpret_cast<void*>(uintptr_t(c.ecx)), 0, 0x60);
        return c.ecx;
    });
    traps.Add(0x498a60, 0, Conv::Callee, [](const Call&) { L("dplay_init"); return uint32_t(g_img.dpInit); });
    traps.Add(0x496c70, 4, Conv::Callee, [](const Call&) { L("set_guid"); return 0u; });
    traps.Add(0x497c50, 2, Conv::Callee, [](const Call& c) {
        L("error_desc " + N(c.I(0)));
        std::snprintf(reinterpret_cast<char*>(uintptr_t(c.A(1))), 32, "Err%d", c.I(0));
        return 0u;
    });
    traps.Add(0x496d70, 1, Conv::Callee, [](const Call&) { L("init_connection"); return uint32_t(g_img.initConn); });
    traps.Add(0x496db0, 4, Conv::Callee, [](const Call& c) {
        L(std::string("host_session ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))) + " " + N(c.A(1)) + " " +
          N(c.A(2)));
        return uint32_t(g_img.hostOk);
    });
    traps.Add(0x497440, 3, Conv::Callee, [](const Call& c) {  // enumSessions(array, timeout, flags)
        L("enum_sessions " + N(c.A(1)) + " " + N(c.A(2)));
        const uint8_t ok = g_img.enumOk.empty() ? 1 : g_img.enumOk.front();
        if (!g_img.enumOk.empty()) g_img.enumOk.pop_front();
        if (ok)
            for (uint32_t k = 0; k < g_img.sessions; ++k) {
                uint8_t* e = ref::CallCdecl<uint8_t*>(kNew, 0x10cu);
                std::memset(e, 0, 0x10c);
                e[4] = uint8_t(77 + k);
                const uint32_t arr = c.A(0);
                const uint32_t add = *reinterpret_cast<const uint32_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(arr)) + 4));
                ref::CallThis<uint8_t>(add, reinterpret_cast<void*>(uintptr_t(arr)), static_cast<void*>(e));
            }
        return uint32_t(ok);
    });
    traps.Add(0x496e60, 2, Conv::Callee, [](const Call& c) {
        L("join_session " + N(*reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0)))));
        return uint32_t(g_img.joinOk);
    });
    traps.Add(0x496fc0, 4, Conv::Callee, [](const Call& c) {
        L(std::string("create_player ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))) + " " +
          N(*reinterpret_cast<const int32_t*>(uintptr_t(c.A(1)))));
        return g_img.createDpid;
    });
    traps.Add(0x4989a0, 8, Conv::Callee, [](const Call& c) {  // registerApp(app, file, cmd, GUID, exe)
        auto s = [&](int i) { return std::string(c.A(i) ? reinterpret_cast<const char*>(uintptr_t(c.A(i))) : "null"); };
        L("register_app " + s(0) + " " + s(1) + " [" + s(2) + "] " + s(7));
        return 1u;
    });
    auto conn = [](int kind) {
        uint8_t* e = ref::CallCdecl<uint8_t*>(kNew, 0x98u);
        std::memset(e, 0, 0x98);
        return g_img.connOk[kind] ? uint32_t(uintptr_t(e)) : 0u;
    };
    auto str = [](uint32_t p) { return std::string(p ? reinterpret_cast<const char*>(uintptr_t(p)) : "null"); };
    traps.Add(0x498d80, 3, Conv::Callee, [conn, str](const Call& c) {
        L("tcp " + str(c.A(0)) + " " + str(c.A(1)));
        return conn(2);
    });
    traps.Add(0x499150, 2, Conv::Callee, [conn, str](const Call& c) { L("ipx " + str(c.A(0))); return conn(1); });
    traps.Add(0x4994b0, 3, Conv::Callee, [conn, str](const Call& c) {
        L("modem " + str(c.A(0)) + " " + str(c.A(1)));
        return conn(5);
    });
    traps.Add(0x499700, 2, Conv::Callee, [conn, str](const Call& c) {
        L("serial " + str(c.A(0)) + " " + N(c.A(1)));
        return conn(4);
    });
    traps.Add(0x498b70, 0, Conv::Callee, [](const Call&) { L("test_lobbied"); return uint32_t(g_img.lobbied); });
    traps.Add(0x4c5e00, 3, Conv::Callee, [str](const Call& c) {
        L("map_header " + str(c.A(0)) + " " + str(c.A(1)));
        return 1u;
    });
    traps.Add(0x498ae0, 2, Conv::Callee, [](const Call&) {  // getConnectionSettings: one image block
        L("get_settings");
        if (!g_img.settingsOk) return 0u;
        uint8_t* b = ref::CallCdecl<uint8_t*>(kNew, 0x200u);
        std::memset(b, 0, 0x200);
        const uint32_t base = uint32_t(uintptr_t(b));
        auto put = [&](int at, uint32_t v) { std::memcpy(b + at, &v, 4); };
        put(4, g_img.settings.flags), put(8, base + 0x40), put(12, base + 0xa0);
        put(0x40 + 4, g_img.settings.sessionFlags), put(0x40 + 0x28, g_img.settings.maxPlayers);
        put(0x40 + 0x2c, g_img.settings.currentPlayers);
        put(0xa0 + 8, base + 0xc0);
        std::snprintf(reinterpret_cast<char*>(b + 0xc0), 0x100, "%s", g_img.settings.playerName.c_str());
        return base;
    });
    traps.Add(0x498be0, 2, Conv::Callee, [](const Call& c) {
        const uint8_t* b = reinterpret_cast<const uint8_t*>(uintptr_t(c.A(1)));
        uint32_t flags, sd, nm, sflags;
        std::memcpy(&flags, b + 4, 4), std::memcpy(&sd, b + 8, 4), std::memcpy(&nm, b + 12, 4);
        std::memcpy(&sflags, reinterpret_cast<const uint8_t*>(uintptr_t(sd)) + 4, 4);
        uint32_t name;
        std::memcpy(&name, reinterpret_cast<const uint8_t*>(uintptr_t(nm)) + 8, 4);
        L("set_settings " + N(flags) + " " + N(sflags) + " " + reinterpret_cast<const char*>(uintptr_t(name)));
        return uint32_t(g_img.setOk);
    });
    traps.Add(0x498cd0, 0, Conv::Callee, [](const Call&) { L("connect"); return uint32_t(g_img.connectOk); });
    traps.Add(0x497340, 3, Conv::Callee, [](const Call& c) {
        L("enum_players");
        for (uint32_t id : g_img.sessionIds) {
            uint8_t* e = ref::CallCdecl<uint8_t*>(kNew, 0x104u);
            std::memset(e, 0, 0x104);
            std::memcpy(e + 0x100, &id, 4);
            ref::CallThis<uint8_t>(kAutoArrayAdd, reinterpret_cast<void*>(uintptr_t(c.A(0))), static_cast<void*>(e));
        }
        return 1u;
    });
    *reinterpret_cast<uint32_t*>(im.dplay) = 0x640d04u;
    // The window imports.
    std::vector<std::unique_ptr<uistand::BytePatch>> iat;
    auto iatSlot = [&](uint32_t at, void* fn) {
        const uint32_t v = uint32_t(uintptr_t(fn));
        iat.push_back(std::make_unique<uistand::BytePatch>(at, std::vector<uint8_t>(reinterpret_cast<const uint8_t*>(&v),
                                                                                   reinterpret_cast<const uint8_t*>(&v) + 4)));
    };
    iatSlot(0x63a2a8, traps.Thunk(1, Conv::Callee, [](const Call&) { L("iconic"); return uint32_t(g_img.iconic); }));
    iatSlot(0x63a2ac, traps.Thunk(2, Conv::Callee, [](const Call& c) { L("show_window " + N(c.I(1))); return 1u; }));
    iatSlot(0x63a2b0, traps.Thunk(1, Conv::Callee, [](const Call&) { L("foreground"); return 1u; }));
    iatSlot(0x63a0a8, traps.Thunk(1, Conv::Callee, [](const Call& c) { L("sleep " + N(c.A(0))); return 0u; }));
    iatSlot(0x63a2fc, traps.Thunk(1, Conv::Callee, [](const Call&) { L("beep"); return 1u; }));
    iatSlot(0x63a00c, traps.Thunk(5, Conv::Callee, [](const Call& c) {
        L(std::string("reg_open ") + reinterpret_cast<const char*>(uintptr_t(c.A(1))));
        return g_img.regOk ? 0u : 2u;
    }));
    iatSlot(0x63a008, traps.Thunk(1, Conv::Callee, [](const Call&) { L("reg_close"); return 0u; }));

    // The adventure handler's vtable must dispatch to its handleNetMsg.
    constexpr uint32_t kAdvHandlerVt = 0x63a684;
    if (At<uint32_t>(kAdvHandlerVt + 12) != 0x405e30) fail("CAdvMgrNetMsgHandler vtable slot 3");

    std::mt19937 rng(0x405e30u);
    // GF-NET-OOR-1: a peer's player position outside 0..7 (RS_TURN_UPDATE, RS_PLAYER_DEAD, handlePlayerDead) one time
    // in four, from its own stream: the disabled flags' neighbours (-2, -1, 8..13), past them, and overlaid records.
    std::mt19937 oorStream(0x556780u);
    auto oorPos = [&oorStream](int32_t inRange) {
        static const int32_t kOor[] = {-3, -2, -1, 8, 9, 10, 11, 12, 13, 14, 20, 40};
        if (oorStream() % 4) return inRange;
        return kOor[oorStream() % (sizeof kOor / sizeof kOor[0])];
    };
    int oorRefused = 0, oorRan = 0;
    std::map<int, int> netEvents;  // GF-NET-09: kind * 100 + event
    auto r = [&](int n) { return n <= 0 ? 0 : int(rng() % uint32_t(n)); };
    std::map<int, int> ran;
    const int kKinds = 25;
    for (int round = 0; round < 8000 && bad < 12; ++round) {
        // The state.
        NetGameState s;
        Host host;
        const uint32_t ids[] = {0, 0x101, 0x202, 0x303, 0x404, 0x505, 0x606, 0x707, 0x808};
        for (int i = 0; i < kNumPlayers; ++i) {
            uint8_t* p = s.Player(i);
            for (int k = 0; k < kPlayerRecordSize; ++k) p[k] = uint8_t(r(4) ? 0 : r(256));
            s.SetDpid(i, ids[r(9)]);
            std::snprintf(s.Name(i), 21, "%s", r(3) ? ("P" + N(i)).c_str() : "Computer");
            p[player_field::kIsHuman] = uint8_t(r(3) ? 1 : 0);
            p[player_field::kIsLocal] = uint8_t(r(2));
            p[player_field::kNumHeroes] = uint8_t(r(4));
            for (int k = 0; k < 8; ++k) std::memcpy(p + player_field::kHeroes + 4 * k, &(const int32_t&)int32_t(r(kNumHeroes)), 4);
            for (int k = 0; k < 2; ++k) {
                const int32_t v = r(3) ? r(kNumHeroes) : -1;
                std::memcpy(p + player_field::kRecruits + 4 * k, &v, 4);
            }
            p[player_field::kNumTowns] = uint8_t(r(3));
            for (int k = 0; k < 4; ++k) p[player_field::kTownIds + k] = uint8_t(r(kNumTowns));
            s.playerDisabled[size_t(i)] = int8_t(r(5) == 0);
        }
        for (auto& b : host.heroes) b = uint8_t(r(256));
        for (int t = 0; t < kNumTowns; ++t) {
            const int32_t g = r(3) ? -1 : r(kNumHeroes);
            std::memcpy(host.towns.data() + t * kTownSize + 0x0c, &g, 4);
        }
        s.day = uint16_t(1 + r(7)), s.week = uint16_t(1 + r(4)), s.month = uint16_t(1 + r(3));
        s.isCheater = uint8_t(r(3) == 0);
        for (auto& x : s.teams) x = int8_t(r(3));
        s.remoteOn = r(6) ? 1 : 0;
        s.gameMode = uint8_t(r(4));
        s.weMoved = uint8_t(r(2));
        s.thisNetPlayerInfo.dpid = ids[1 + r(8)];
        std::snprintf(s.thisNetPlayerInfo.name, 24, "me");
        std::snprintf(s.networkDefaultName, 21, "Net%d", r(100));
        std::snprintf(s.rcFile, 13, "RMTrc.BIN");
        std::snprintf(s.scFile, 13, "RMTsc.BIN");
        s.videoGameState = r(5);
        s.netLocalGamePos = r(8);
        s.playerTurn = r(8);
        s.currentPlayer = r(8);
        s.curWatchPlayer = r(8);
        s.goSolo = uint8_t(r(4) == 0);
        s.bottomViewOverride = r(5);
        s.mPlayer = uint8_t(r(4) == 0), s.mPlayerHost = uint8_t(r(2));
        std::snprintf(s.tcpAddress, 21, "10.0.0.%d", r(256));
        s.mpBaseType = r(3);
        s.configAfterName = uint8_t(r(256));
        std::snprintf(s.mapName, 256, "old.h3m");
        std::snprintf(s.setupFilename, 251, "Map%d.h3m", r(100));
        std::snprintf(s.setupPath, 100, "Maps\\");
        s.soloPos = r(8);
        s.thisNetGotAdventureControl = r(2);
        s.localGamePos = r(8);
        // This machine's player is a human in the session (with no human seat left the original's getPriorPlayer
        // loops forever).
        s.Player(s.localGamePos)[player_field::kIsHuman] = 1;
        s.SetDpid(s.localGamePos, ids[1 + s.localGamePos]);
        s.mpNetProtocol = r(4) == 0 ? 3 : r(3);
        s.lastCheaterState = r(2), s.lastDebugState = r(2), s.debugLevel = r(3) - 1;
        s.monthType = r(10), s.monthTypeExtra = r(10), s.weekType = r(10), s.weekTypeExtra = r(10);
        s.playSounds = r(2);
        std::snprintf(s.text, sizeof s.text, "old");
        host.s = &s;
        host.dplay = true;
        // The script.
        Script sc;
        for (int k = 0; k < 9; ++k)
            if (r(3) || k == 1 + s.localGamePos) sc.sessionIds.push_back(ids[k]);
        sc.isHost = uint8_t(r(2));
        for (int k = 0; k < 4; ++k) sc.dialogReturns.push_back(r(3) == 0 ? 9999 : r(2) ? 0x7805 : 0x7806);
        for (int k = 0; k < 4; ++k) sc.expired.push_back(uint8_t(r(2)));
        sc.loadOk = uint8_t(r(2)), sc.receiveOk = uint8_t(r(3) != 0), sc.transmitSaveOk = uint8_t(r(3) != 0);
        sc.sameTeam = uint8_t(r(2)), sc.iconic = uint8_t(r(2)), sc.sendOk = uint8_t(r(4) != 0);
        sc.won = r(2), sc.lost = r(2), sc.moveType = r(3) == 0 ? -1 : (r(2) ? 3 : r(2) ? 8 : r(40));
        sc.mouseX = r(800), sc.mouseY = r(600);
        sc.hasDPlay = uint8_t(r(4) != 0), sc.dpInit = uint8_t(r(4) != 0), sc.initConn = uint8_t(r(4) != 0);
        sc.hostOk = uint8_t(r(4) != 0), sc.joinOk = uint8_t(r(4) != 0), sc.regOk = uint8_t(r(2)), sc.lobbied = uint8_t(r(2));
        sc.settingsOk = uint8_t(r(5) != 0), sc.setOk = uint8_t(r(5) != 0), sc.connectOk = uint8_t(r(4) != 0);
        for (auto& x : sc.connOk) x = uint8_t(r(5) != 0);
        for (int k = 0; k < 3; ++k) sc.enumOk.push_back(uint8_t(r(3) == 0));
        sc.sessions = uint32_t(r(3));
        sc.createDpid = r(5) ? 0x900u + uint32_t(r(100)) : 0u;
        sc.res = 0x88770000u + uint32_t(r(0x200));
        sc.settings.flags = uint32_t(r(4));
        sc.settings.sessionFlags = uint32_t(r(0x100));
        sc.settings.maxPlayers = uint32_t(r(9)), sc.settings.currentPlayers = uint32_t(r(9));
        sc.settings.playerName = r(6) ? "Lobby" + N(r(100)) : "ALobbyNameOfTwentyFiveChr";
        // A message (subtypes of every arm, payload random but in range where the original indexes its records).
        auto makeMsg = [&](int32_t sub) {
            std::vector<uint8_t> b(size_t(sub == kRsTradeRequest ? 0x938 : r(2) ? 0x100 : 0x938), 0);
            if (sub == kRsChat) b.resize(0x30);
            for (size_t k = 0x14; k < b.size(); ++k) b[k] = uint8_t(r(256));
            NetMsg h;
            h.from = r(8);
            h.dpidFrom = ids[r(9)];
            h.subType = sub;
            h.size = uint32_t(b.size());
            std::memcpy(b.data(), &h, sizeof h);
            auto put = [&](int at, int32_t v) { std::memcpy(&b[size_t(at)], &v, 4); };
            switch (sub) {
            case kRsTurnUpdate: case kRsPlayerDead: put(0x14, oorPos(r(8))); break;
            case kRsNormalWin: put(0x14, r(8)); break;
            case kRsPlayerDropped: put(0x14, r(2) ? int32_t(ids[r(9)]) : r(8)); break;
            case kRsPlayerDropUpdate: put(0x14, int32_t(ids[r(9)])); break;
            case kRsCombatType: put(0x14, r(3)); break;
            case kRsGift: put(0x14, r(8)), put(0x18, r(7)), put(0x1c, r(5000)); break;
            case kRsGiftRequest: put(0x14, r(8)), put(0x18, r(7)); break;
            case kRsTradeRequest: {
                const int32_t l = r(kNumHeroes), rr = r(kNumHeroes);
                std::memcpy(&b[0x14 + 0x1a], &l, 4);
                std::memcpy(&b[0x14 + kHeroRecordSize + 0x1a], &rr, 4);
                break;
            }
            case kRsChat: b[0x14 + size_t(r(20))] = 0, b.back() = 0; break;
            case kRsHeroLevelUpdate: put(0x14, r(4) ? r(kNumHeroes) : -1); break;
            case kRsMoveHero: b[0x14] = uint8_t(r(kNumHeroes)); break;
            case kRsTeleportHero: case kRsDeadHero: case kRsRecruitHero: case kRsHideHero:
                put(0x14, sub == kRsHideHero && r(4) == 0 ? -1 : r(kNumHeroes));
                break;
            case kRsReadyToPlay: break;
            default: break;
            }
            if (sub == kRsDeadHero && r(2)) {  // the hero where the message says
                const uint32_t pt = PointOf(host.HeroRecord(*reinterpret_cast<int32_t*>(&b[0x14])));
                put(0x18, int32_t(pt));
            }
            if (sub == kRsMoveHero && r(2)) {
                const uint32_t pt = PointOf(host.HeroRecord(b[0x14]));
                std::memcpy(&b[0x17], &pt, 4);
            }
            return b;
        };
        static const int32_t kSubs[] = {1000, kRsChat, kRsCombatInit, kRsTurnUpdate, kRsPlayerDropped,
                                        kRsPlayerDropUpdate, kRsPlayerDead, kRsPlayerWon, kRsPlayerLost,
                                        kRsSetVisibility, kRsResetVisibility, kRsCombatType, kRsTradeRequest,
                                        kRsPlayerActive, kRsGift, kRsGiftRequest, kRsSessionLost, kRsNormalWin,
                                        kRsSetAsHost, 1234, kRsMoveHero, kRsTeleportHero, kRsClaimMine, kRsClaimTown,
                                        kRsClaimGenerator, kRsClaimGarrison, kRsClaimShipyard, kRsBuildBoat,
                                        kRsEraseObject, kRsDeadHero, kRsRecruitHero, kRsDeadPlayer, kRsHideHero,
                                        1050, kRsHeroLevelUpdate, kRsReadyToPlay, kRsAllReadyToPlay};
        const int kind = r(kKinds);
        auto anySub = [&]() { return kSubs[r(int(sizeof kSubs / sizeof kSubs[0]))]; };
        // The case's parameters (drawn once for both sides).
        std::vector<uint8_t> arg = makeMsg(anySub());
        // GF-NET-07: one message in six handed straight to a handler (kinds 5..7, 9, 10, 12: no queue copies it by
        // its size) says a size below its payload's (the header alone, one byte more, the first field, ...): the
        // handlers read their fields whatever the size says (the buffer behind is the same zeroed bytes on both
        // sides), from their own stream.
        static std::mt19937 sizeStream(0x512e00u);
        if (round == 0) sizeStream.seed(0x512e00u);
        if ((kind == 5 || kind == 6 || kind == 7 || kind == 9 || kind == 10 || kind == 12) && sizeStream() % 6 == 0) {
            static const uint32_t kSizes[] = {0x14, 0x15, 0x18, 0x1b, 0x1c, 0x20, 0x30};
            const uint32_t sz = kSizes[sizeStream() % 7];
            if (sz < arg.size()) {
                reinterpret_cast<NetMsg*>(arg.data())->size = sz;
                ++ran[102];
            }
        }
        if (r(3)) sc.msgs.push_back(makeMsg(anySub()));
        const uint8_t inPopup = uint8_t(r(3) == 0), latch = uint8_t(r(2)), parked = uint8_t(r(4) == 0);
        int32_t pos = r(8);
        if (kind == 4 || kind == 8) pos = oorPos(pos);
        const int32_t flag = r(2), mpType = r(4);
        const uint32_t dpid = r(4) ? ids[r(9)] : 0xffffffffu;
        const uint32_t dlgStart = g_clock - uint32_t(r(6000)), dlgLast = g_clock - uint32_t(r(2000));
        std::array<uint8_t, 8> ready{};
        for (auto& x : ready) x = uint8_t(r(2));
        char name[32];
        std::snprintf(name, sizeof name, "%s", r(10) ? ("User" + N(r(1000))).c_str() : "AVeryLongNameThatOverflows");
        if (kind == 0 && std::strlen(name) >= 21) {  // past g_config's field in the original: refused by the port
            NetGameState o = s;
            if (InitRemote(o, host, mpType, name) != 0) fail("initRemote: a long name not refused");
            ++ran[100];
            continue;
        }
        if (kind == 5 || kind == 6 || kind == 7) {
            arg.assign(kind == 5 ? 0x64 : kind == 6 ? 0x3c : 0x18, 0);
            for (size_t k = 0; k < arg.size(); ++k) arg[k] = uint8_t(r(256));
            if (kind == 7) std::memcpy(&arg[0x14], &pos, 4);
        }
        NetPlayerInfo info;
        info.dpid = ids[r(9)];
        for (auto& ch : info.name) ch = char('a' + r(26));
        info.name[r(24)] = 0;
        info.version = r(9);
        const int op = r(5);
        // The game's network paths run with a session (g_dPlay is not checked); so does a lobby launch's connect.
        if (kind < 20 || (kind == 24 && !s.mPlayer)) sc.hasDPlay = 1;
        // GF-NET-09: the protocol's events at each phase, by turns from their own stream - the own turn / another
        // player's turn (kind 11: the adventure handler), the ready wait (16), the level-up wait (17), the remote
        // battle wait (18) - x {a seat's drop: the awaited / this machine's / another seat's / an unknown dpid; the
        // session lost; this machine made the host; RS_PLAYER_DEAD / WON / LOST and the normal win for a seat; a
        // ping; an unknown subtype; the same message twice}. One case in three of those kinds.
        static std::mt19937 eventStream(0x556430u);
        if (round == 0) eventStream.seed(0x556430u);
        int netEvent = -1;
        if ((kind == 11 || (kind >= 16 && kind <= 18)) && eventStream() % 3 == 0) netEvent = int(eventStream() % 13);
        auto eventMsg = [&]() {
            static const int32_t kEventSubs[] = {kRsPlayerDropped, kRsPlayerDropped, kRsPlayerDropped, kRsPlayerDropped,
                                                 kRsSessionLost,  kRsSetAsHost,     kRsPlayerDead,    kRsPlayerWon,
                                                 kRsPlayerLost,   kRsNormalWin,     kRsPing,          1234,
                                                 kRsReadyToPlay};
            std::vector<uint8_t> m = makeMsg(kEventSubs[netEvent]);
            NetMsg* h = reinterpret_cast<NetMsg*>(m.data());
            if (netEvent == 0) h->dpidFrom = s.Dpid(pos);                          // the awaited seat
            if (netEvent == 1) h->dpidFrom = s.Dpid(s.localGamePos);               // this machine's own seat
            if (netEvent == 2) h->dpidFrom = s.Dpid((pos + 1 + int32_t(eventStream() % 7)) % 8);  // another seat
            if (netEvent == 3) h->dpidFrom = 0xdead0000u + eventStream() % 0x100;  // a dpid no seat has
            if (netEvent >= 6 && netEvent <= 9) {
                const int32_t seat = int32_t(eventStream() % 8);
                std::memcpy(&m[0x14], &seat, 4);
            }
            ++netEvents[kind * 100 + netEvent];
            return m;
        };
        if (kind == 11 && netEvent >= 0) {
            arg = eventMsg();
            if (netEvent == 12 && !parked) sc.msgs.push_front(arg);  // twice
        }
        if (kind == 11 && !parked) sc.msgs.push_front(arg);
        // The waits for one player (the level-ups, the remote battle): one time in three that player's drop (its
        // seat's dpid: getGamePosFromDPID names the awaited seat).
        if ((kind == 17 || kind == 18) && r(3) == 0) {
            arg = makeMsg(kRsPlayerDropped);
            reinterpret_cast<NetMsg*>(arg.data())->dpidFrom = s.Dpid(pos);
        } else if (kind >= 16 && kind <= 18 && r(4) == 0) {
            // The waits' other arms (net/debug coverage round 2): this machine made the host (handleNewHost: a
            // remote current player is told), another seat's drop.
            arg = makeMsg(r(2) ? kRsSetAsHost : kRsPlayerDropped);
            if (reinterpret_cast<NetMsg*>(arg.data())->subType == kRsPlayerDropped)
                reinterpret_cast<NetMsg*>(arg.data())->dpidFrom = s.Dpid((pos + 1 + r(7)) % 8);
        }
        // GF-NET-12: every other ready wait gets a CReadyToPlayMsg whose m_from is outside 0..7 (m_playerReady[from]
        // written unchecked: the dialog's m_startTime / m_lastMsg, its handler, past the object), from its own stream.
        static const int32_t kStrayFrom[] = {-0x18, -0x15, -0x14, -0x11, -0x10, -1, 8, 9, 127};
        int32_t strayFrom = INT32_MIN;
        if (kind == 16 && (uint32_t(round) * 2654435761u >> 7) % 2 == 0) {
            NetMsg* m = reinterpret_cast<NetMsg*>(arg.data());
            m->subType = kRsReadyToPlay;
            strayFrom = kStrayFrom[(uint32_t(round) * 40503u >> 3) % (sizeof kStrayFrom / sizeof kStrayFrom[0])];
            m->from = strayFrom;
            ++ran[101];
        }
        if (kind >= 16 && kind <= 18 && netEvent >= 0 && strayFrom == INT32_MIN) {
            arg = eventMsg();
            if (netEvent == 12) sc.msgs.push_front(arg);  // the same message twice
        }
        if (kind >= 16 && kind <= 18) sc.msgs.push_front(arg);
        // handleRemoteDeadPlayerExit with no human seat left to take the turn (net-leftovers): this machine's own
        // seat dies (pos = the local game position, its seat disabled) and every other seat is a computer or
        // disabled: the inlined getNextHumanPlayer runs through all eight seats (0x4f4e5d). Drawn from its own stream.
        if (kind == 8 && (uint32_t(round) * 2654435761u >> 11) % 3 == 0) {
            if (s.mpNetProtocol == 3) s.mpNetProtocol = 0;
            s.remoteOn = 1;
            pos = s.localGamePos;
            for (int i = 0; i < 8; ++i)
                if (i == s.localGamePos || (uint32_t(round + i) * 40503u >> 5) % 2) s.playerDisabled[size_t(i)] = 1;
                else s.Player(i)[player_field::kIsHuman] = 0;
        }
        // The gifts' texts empty now and then (formatString's "" leaves the message without a buffer: the "" literal
        // goes to extendedDialog; net-leftovers), from their own stream.
        {
            static const char kEmpty[] = "";
            const bool empty = (uint32_t(round) * 2246822519u >> 13) % 5 == 0;
            g_textPtrs[359] = empty ? kEmpty : g_texts[359].c_str();
            g_textPtrs[360] = empty ? kEmpty : g_texts[360].c_str();
        }
        host.sc = sc;
        if (std::getenv("H3_NETGAME_TRACE")) std::fprintf(stderr, "round %d kind %d sub %d\n", round, kind, reinterpret_cast<const NetMsg*>(arg.data())->subType), std::fflush(stderr);
        g_img = sc;

        // The image.
        ToImage(s, im, host);
        At<uint32_t>(kDPlay) = sc.hasDPlay ? uint32_t(uintptr_t(im.dplay)) : 0u;
        host.dplay = sc.hasDPlay != 0;
        At<int32_t>(kChat + 8) = 5, At<uint8_t>(kChat + 0x14) = 0;
        At<uint32_t>(kTimers) = g_clock + 0x40000000u;  // the adventure animation timer far ahead
        *reinterpret_cast<int32_t*>(im.wm + 0x38) = 0;
        const uint32_t clock0 = g_clock;
        g_log.clear();
        int32_t theirRet = 0, ourRet = 0;
        int32_t theirKept = 0, ourKept = 0;  // the parked message's subtype (0: none)
        alignas(4) uint8_t handler[0x10] = {};
        const uint32_t imgArg = ImageMsg(arg);
        bool argFreed = false;
        alignas(4) static uint8_t dlg[0x1000];
        std::memset(dlg, 0, sizeof dlg);
        alignas(4) uint8_t message[0x20] = {};
        switch (kind) {
        case 0: theirRet = ref::CallFast<uint8_t>(0x554410, mpType, static_cast<const char*>(name)); break;
        case 1: ref::CallFast<void>(0x5562e0); break;
        case 2: ref::CallFast<void>(0x556430, dpid); break;
        case 3: ref::CallFast<void>(0x5565e0, dpid); break;
        case 4: ref::CallFast<void>(0x556780, pos, uint32_t(flag)); break;
        case 5: ref::CallFast<void>(0x556940, imgArg); break;
        case 6: ref::CallFast<void>(0x5569a0, imgArg); break;
        case 7: ref::CallFast<void>(0x5569f0, imgArg); break;
        case 8: ref::CallFast<void>(0x4f4c00, pos, uint32_t(flag)); break;
        case 9: ref::CallFast<void>(0x482390, imgArg); break;
        case 10:  // the base handler
            *reinterpret_cast<uint32_t*>(handler) = 0x640f14;
            handler[4] = inPopup;
            ref::CallThis<uint32_t>(0x557920, static_cast<void*>(handler), imgArg);
            argFreed = true;
            break;
        case 11: {  // the adventure handler through checkHandleNet (a parked message now and then)
            *reinterpret_cast<uint32_t*>(handler) = kAdvHandlerVt;
            handler[4] = latch;
            if (parked) *reinterpret_cast<uint32_t*>(handler + 8) = imgArg;
            uint8_t received = 0xcd;
            ref::CallThis<uint32_t>(0x557860, static_cast<void*>(handler), uint32_t(inPopup), static_cast<void*>(&received));
            theirRet = received;
            argFreed = parked;
            break;
        }
        case 12: ref::CallThis<void>(0x482010, static_cast<void*>(im.adv), imgArg); break;
        case 13: ref::CallFast<void>(0x419c80); break;
        case 14: ref::CallThis<void>(0x419e00, static_cast<void*>(im.adv)); break;
        case 15: ref::CallThis<void>(0x41a100, static_cast<void*>(im.adv), uint32_t(flag)); break;
        case 16:  // CWaitForReadyPlayersDlg
            std::memcpy(dlg + 0x78, &dlgStart, 4), std::memcpy(dlg + 0x7c, &dlgLast, 4);
            std::memcpy(dlg + 0x90, ready.data(), 8);
            theirRet = ref::CallThis<int32_t>(0x555190, static_cast<void*>(dlg), static_cast<void*>(message));
            break;
        case 17:  // CLevelPickWaitDlg
            std::memcpy(dlg + 0x78, &pos, 4);
            theirRet = ref::CallThis<int32_t>(0x556c20, static_cast<void*>(dlg), static_cast<void*>(message));
            break;
        case 18:  // CWaitForRemoteBattleDlg
            std::memcpy(dlg + 0x78, &pos, 4);
            theirRet = ref::CallThis<int32_t>(0x5570f0, static_cast<void*>(dlg), static_cast<void*>(message));
            break;
        case 20: theirRet = ref::CallFast<uint8_t>(0x5555b0); break;
        case 21: theirRet = ref::CallFast<uint8_t>(0x5556e0, flag ? static_cast<const char*>(name) : nullptr, uint32_t(pos)); break;
        case 22: theirRet = ref::CallFast<uint8_t>(0x555920); break;
        case 23: theirRet = ref::CallFast<uint8_t>(0x555aa0); break;
        case 24: theirRet = ref::CallFast<uint8_t>(0x555ef0); break;
        case 19:  // assignNetInfo, clearNetInfo, getGamePosFromDPID, CMCClaimGarrison, CNetPlayerInfo
            if (op == 0) ref::CallThis<void>(0x4ba130, static_cast<void*>(im.Player(pos)), static_cast<void*>(&info));
            if (op == 1) ref::CallThis<void>(0x4ba170, static_cast<void*>(im.Player(pos)));
            if (op == 2) theirRet = ref::CallThis<int32_t>(0x4cec20, static_cast<void*>(im.game), info.dpid);
            if (op == 3) {
                alignas(4) uint8_t m[0x1c];
                ref::CallThis<void*>(0x4c23e0, static_cast<void*>(m), pos, int32_t(info.dpid));
                L("claim_garrison_msg " + Hex(m, sizeof m));
            }
            if (op == 4) {
                alignas(4) uint8_t m[0x20];
                std::memset(m, 0xcd, sizeof m);
                ref::CallThis<void*>(0x57f720, static_cast<void*>(m));
                L("net_player_info " + Hex(m, 5) + " " + Hex(m + 0x1c, 4));
            }
            break;
        }
        if (!argFreed) ref::CallCdecl<void>(kDelete, reinterpret_cast<void*>(uintptr_t(imgArg)));
        const std::vector<std::string> theirLog = g_log;
        const NetGameState theirs = FromImage(im, s);
        const bool theirChatCleared = At<int32_t>(kChat + 8) == 0 && At<uint8_t>(kChat + 0x14) == 1;
        const bool theirDPlay = At<uint32_t>(kDPlay) != 0;
        const std::vector<uint8_t> theirHeroes(im.Hero(0), im.Hero(0) + host.heroes.size());
        std::array<uint8_t, 0x4c> theirVictory;
        std::memcpy(theirVictory.data(), im.game + kVictory, 0x4c);
        std::array<uint8_t, 8> theirReady;
        std::memcpy(theirReady.data(), dlg + 0x90, 8);
        uint32_t theirStart = 0, theirLast = 0;
        std::memcpy(&theirStart, dlg + 0x78, 4), std::memcpy(&theirLast, dlg + 0x7c, 4);
        // a stray write the port does not model: the byte the image set (the buffer was zeroed)
        const bool theirStray = strayFrom != INT32_MIN && (strayFrom < -0x18 || strayFrom >= -0x10) &&
                                dlg[0x90 + strayFrom] == 1;
        const uint8_t theirDropped = dlg[0x8c];
        if (const uint32_t abortMsg = *reinterpret_cast<uint32_t*>(handler + 8)) {
            std::memcpy(&theirKept, reinterpret_cast<const uint8_t*>(uintptr_t(abortMsg)) + 8, 4);
            ref::CallCdecl<void>(kDelete, reinterpret_cast<void*>(uintptr_t(abortMsg)));
        }

        // Ours.
        if (std::getenv("H3_NETGAME_TRACE")) std::fputs("ours\n", stderr), std::fflush(stderr);
        g_clock = clock0;
        g_log.clear();
        NetGameState ours = s;
        host.s = &ours;
        // The records the original lays over the game object for a position outside 0..7: the image's hero records
        // (as map::OverlaidPlayer gives them in the game); the rest unknown.
        ours.overlaidRecordByte = [&host](int32_t p, uint32_t off) -> std::optional<uint8_t> {
            const int64_t at = int64_t(kPlayers) + int64_t(p) * kPlayerRecordSize + off - int64_t(kHeroes);
            if (at < 0 || at >= int64_t(host.heroes.size())) return std::nullopt;
            return host.heroes[size_t(at)];
        };
        NetMsg* own = NewMsg(uint32_t(arg.size()));
        std::memcpy(own, arg.data(), arg.size());
        bool ownFreed = false;
        WaitForReadyPlayers wr;
        LevelPickWait lw;
        RemoteBattleWait rw;
        uint8_t ourDropped = 0;
        std::array<uint8_t, 8> ourReady{};
        switch (kind) {
        case 0: ourRet = InitRemote(ours, host, mpType, name); break;
        case 1: UpdateCurrentPlayers(ours, host); break;
        case 2: HandlePlayerDrop(ours, host, dpid); break;
        case 3: OnPlayerDropUpdateMsg(ours, host, dpid); break;
        case 4: HandlePlayerDead(ours, host, pos, uint8_t(flag)); break;
        case 5: HandlePlayerWon(ours, host, own); break;
        case 6: HandlePlayerLost(ours, host, own); break;
        case 7: HandleNormalWinMsg(ours, host, own); break;
        case 8: HandleRemoteDeadPlayerExit(ours, host, pos, uint8_t(flag)); break;
        case 9: SendMapChange(ours, host, own); break;
        case 10: {
            NetMsgHandlerBase h;
            h.inPopup = inPopup;
            h.BaseHandleNetMsg(ours, host, own);
            ownFreed = true;
            if (h.abortPopupMsg) ourKept = h.abortPopupMsg->subType, DestroyMsg(h.abortPopupMsg);
            break;
        }
        case 11: {
            AdvMgrNetMsgHandler h;
            h.inPopup = latch;
            if (parked) h.abortPopupMsg = own;
            uint8_t received = 0xcd;
            h.CheckHandleNet(ours, host, inPopup, &received);
            ourRet = received;
            ownFreed = parked;
            if (h.abortPopupMsg) ourKept = h.abortPopupMsg->subType, DestroyMsg(h.abortPopupMsg);
            break;
        }
        case 12: ProcessMapChangeNew(ours, host, own); break;
        case 13: PopupPlayerTurnInfo(ours, host); break;
        case 14: StartLocalPlayerTurn(ours, host); break;
        case 15: LoadRemote(ours, host, uint8_t(flag)); break;
        case 16:
            wr.startTime = dlgStart, wr.lastMsg = dlgLast, wr.playerReady = ready;
            ourRet = WaitForReadyPlayersHandle(ours, host, wr);
            ourReady = wr.playerReady;
            break;
        case 17:
            lw.fromWho = pos;
            ourRet = LevelPickWaitHandle(ours, host, lw);
            ourDropped = lw.playerDropped;
            break;
        case 18:
            rw.playerPos = pos;
            ourRet = RemoteBattleWaitHandle(ours, host, rw);
            (void)rw.combatInitMsgReceived;
            break;
        case 20: ourRet = CreateDPlayObject(ours, host); break;
        case 21: ourRet = InitConnection(ours, host, flag ? name : nullptr, uint32_t(pos)); break;
        case 22: ourRet = TestIfLobbyLaunched(ours, host); break;
        case 23: ourRet = HandleMPlayerLaunch(ours, host); break;
        case 24: ourRet = LobbyLaunchConnect(ours, host); break;
        case 19:
            if (op == 0) AssignNetInfo(ours, pos, info);
            if (op == 1) ClearNetInfo(ours, host, pos);
            if (op == 2) ourRet = GetGamePosFromDpid(ours, info.dpid);
            if (op == 3) {
                const MsgClaimGarrison m = MakeClaimGarrison(pos, int32_t(info.dpid));
                L("claim_garrison_msg " + Hex(&m, sizeof m));
            }
            if (op == 4) {
                const NetPlayerInfo m = MakeNetPlayerInfo(ours);
                L("net_player_info " + Hex(&m, 5) + " " + Hex(&m.version, 4));
            }
            break;
        }
        if (kind >= 16 && kind <= 18 && ourRet) L("exit");
        if (!ownFreed) DestroyMsg(own);
        const std::string where = "kind " + N(kind) + " round " + N(round) + " sub " +
                                  N(reinterpret_cast<const NetMsg*>(arg.data())->subType);
        // A refused step (GF-NET-OOR-1: a position outside 0..7 over unknown bytes, or the defeat dialog's flag frame)
        // leaves the state as it was; the image ran on over memory the port does not hold.
        if (!ours.refused.empty()) {
            ++oorRefused;
            NetGameState before = s;
            before.refused = ours.refused;
            // (a handler's queue may have run other messages first: the direct calls only)
            const std::vector<std::string> d = kind == 4 || kind == 8 ? Diff(before, ours) : std::vector<std::string>{};
            if (!d.empty()) fail(where + ": refused (" + ours.refused + ") after a change: " + d[0]);
            if (ours.refused.find("player") == std::string::npos) fail(where + ": refused: " + ours.refused);
            ++ran[kind];
            continue;
        }
        {
            const NetMsg* hm = reinterpret_cast<const NetMsg*>(arg.data());
            int32_t at = 0;
            std::memcpy(&at, arg.data() + 0x14, 4);
            if (((kind == 4 || kind == 8) && (pos < 0 || pos >= 8)) ||
                (kind >= 10 && kind <= 11 && (hm->subType == kRsTurnUpdate || hm->subType == kRsPlayerDead) &&
                 (at < 0 || at >= 8)))
                ++oorRan;
        }
        if (theirLog != g_log) {
            size_t k = 0;
            while (k < theirLog.size() && k < g_log.size() && theirLog[k] == g_log[k]) ++k;
            fail(where + ": call " + N(int64_t(k)) + ": image [" + (k < theirLog.size() ? theirLog[k] : "-") +
                 "], ours [" + (k < g_log.size() ? g_log[k] : "-") + "] (" + N(int64_t(theirLog.size())) + "/" +
                 N(int64_t(g_log.size())) + " calls)");
            static int dumps = 0;
            if (dumps++ < 4) {
                for (auto& l : theirLog) std::printf("      image: %s\n", l.substr(0, 160).c_str());
                for (auto& l : g_log) std::printf("      ours:  %s\n", l.substr(0, 160).c_str());
            }
        }
        const std::vector<std::string> d = Diff(theirs, ours);
        if (!d.empty()) fail(where + ": state " + d[0] + (d.size() > 1 ? " (+" + N(int64_t(d.size() - 1)) + ")" : ""));
        if (theirRet != ourRet) fail(where + ": result " + N(theirRet) + "/" + N(ourRet));
        if (theirKept != ourKept) fail(where + ": parked " + N(theirKept) + "/" + N(ourKept));
        if (theirHeroes != host.heroes) fail(where + ": heroes");
        if (theirChatCleared != host.chatCleared) fail(where + ": chat cleared");
        if (theirDPlay != host.dplay) fail(where + ": g_dPlay");
        if (kind == 5 && std::memcmp(theirVictory.data(), host.victory.data(), 0x4c) != 0) fail(where + ": victory");
        if (kind == 16 && theirReady != ourReady) fail(where + ": ready");
        if (kind == 16 && (theirStart != wr.startTime || theirLast != wr.lastMsg))
            fail(where + ": the wait's times " + N(int64_t(theirStart)) + "/" + N(int64_t(wr.startTime)) + " " +
                 N(int64_t(theirLast)) + "/" + N(int64_t(wr.lastMsg)));
        if (kind == 16 && theirStray != (wr.strayReadyFrom != INT32_MIN)) fail(where + ": the stray ready flag");
        if (kind == 17 && theirDropped != ourDropped) fail(where + ": dropped");
        ++ran[kind];
        if (std::getenv("H3_NETGAME_TRACE")) std::fputs("end\n", stderr), std::fflush(stderr);
    }
    std::printf("    GF-NET-OOR-1: positions outside 0..7 compared %d, refused %d\n", oorRan, oorRefused);
    if (oorRan == 0) fail("no position outside 0..7 compared");
    std::printf("    Diff_NetGame:");
    for (auto& [k, n] : ran) std::printf(" %d:%d", k, n);
    std::printf("\n");
    NEED_AT_LEAST("short_size_messages", ran[102], 1);  // GF-NET-07
    {  // GF-NET-09: every event at every phase
        int pairs = 0;
        for (int k : {11, 16, 17, 18})
            for (int e = 0; e < 13; ++e) pairs += netEvents[k * 100 + e] > 0;
        std::printf("    GF-NET-09: %d of 52 (phase, event) pairs met\n", pairs);
        NEED_AT_LEAST("phase_event_pairs", pairs, 52);
    }
    g_image = nullptr;
}

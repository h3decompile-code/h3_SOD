// h3_game's side of the network lobby and the save transfer: see net_lobby.h.
#include "app/net_lobby.h"
#include "h3/save/load_game.h"

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>

#include <cstring>

#include "app/app.h"
#include "app/net.h"
#include "app/win.h"
#include "app/win_wrappers.h"
#include "h3/game/hero_state.h"

namespace app {

using h3::ui::menu::LobbyMsg;
using namespace h3::net;

AppNetLobby::AppNetLobby(NetSession& n) : n_(n) {
    // The transfer files are in the game's DATA folder, which the original always has; the player's folder gets it here
    // (a guest that never saved a game could not take the host's).
    CreateDirectoryA(n_.app.opt.userDir.c_str(), nullptr);
    CreateDirectoryA((n_.app.opt.userDir + "\\DATA").c_str(), nullptr);
    chatHost.time = [this] { return Time(); };
    chatHost.samplePlaying = [this](uint32_t h) { return n_.app.ChatSamplePlaying(h); };
    chatHost.memorySample = [this](int sample) { return n_.app.ChatMemorySample(sample); };
    chatHost.turnClose = [](uint32_t) { return false; };
    chatHost.displayBlocked = [] { return false; };
}

AppNetLobby::~AppNetLobby() {
    if (file_) std::fclose(file_);
}

// --- LobbyNetHost ---

bool AppNetLobby::DPlayIsHost() { return n_.dplay && n_.dplay->IsHost(); }
bool AppNetLobby::HasDPlay() { return n_.dplay != nullptr; }
int AppNetLobby::Transmit(LobbyMsg& msg, uint32_t dpid, bool compress, bool guaranteed) {
    if (!n_.dplay) return 0;
    // The message is stamped with this machine's seat (g_localGamePos: the lobby's) and its id.
    n_.st.localGamePos = n_.session.localGamePos = n_.app.lobby.localGamePos;
    return n_.dplay->TransmitRemoteDataDpid(reinterpret_cast<NetMsg*>(msg.bytes.data()), dpid, compress, guaranteed) ? 1
                                                                                                                       : 0;
}
LobbyMsg AppNetLobby::GetRemoteData(bool remove, uint8_t* wasCompressed) {
    LobbyMsg out;
    if (!n_.dplay) return out;
    n_.dplay->PollRemote();
    NetMsg* m = n_.dplay->GetRemoteData(remove ? 1 : 0, wasCompressed);
    if (!m) return out;
    out.bytes.assign(reinterpret_cast<uint8_t*>(m), reinterpret_cast<uint8_t*>(m) + m->size);
    if (remove || (wasCompressed && *wasCompressed)) DestroyMsg(m);
    return out;
}
std::vector<std::pair<uint32_t, std::string>> AppNetLobby::PlayersWithData() {
    std::vector<std::pair<uint32_t, std::string>> out;
    if (!n_.dplay) return out;
    AutoArray<DPlayPlayer> players;
    n_.dplay->EnumPlayers(&players, nullptr, 0);
    for (uint32_t i = 0; i < players.GetCount(); ++i) {
        DPlayPlayer* p = players.Get(i);
        uint32_t size = 0;
        void* data = n_.dplay->GetPlayerData(p->dpid, &size, 0);
        if (!data) continue;
        ::operator delete(data);
        out.push_back({p->dpid, p->name});
    }
    return out;
}
void AppNetLobby::CloseSessionToJoins() {
    if (!n_.dplay) return;
    if (DpSessionDesc2* d = n_.dplay->GetCurrSession()) {
        d->flags |= 0x21;
        n_.dplay->UpdateSessionDesc(d);
        ::operator delete(d);
    }
}
uint32_t AppNetLobby::Time() { return n_.app.Time(); }

// getGameVersion (see the header): GetModuleFileNameA's exe stands for App::opt.exePath here.
const char* AppNetLobby::GameVersion() { return n_.app.GameVersion(); }
void AppNetLobby::TakeNetRules(const std::vector<h3::save::SavedRule>& rules) { n_.app.SetNetRules(rules); }
bool AppNetLobby::ReceiveSaveGame(int32_t fileSize, int32_t crc, int32_t from, uint8_t inGame, uint8_t isDiff) {
    return n_.ReceiveSaveGame(fileSize, crc, from, inGame, isDiff);
}
bool AppNetLobby::TransmitSaveGame(int32_t toWho, int32_t thisPlayerDead, bool inGame, bool makeOrig) {
    return n_.TransmitSaveGame(toWho, thisPlayerDead, inGame, makeOrig);
}
// game::loadGame(g_config.m_rcFile, 0, 1) and saveGame("orig.dat", 0, 0, 0, 1): the received file is in DATA.
void AppNetLobby::LoadReceivedGame() {
    const std::array<uint8_t, 8> local = n_.app.world.playerIsLocal;
    n_.app.LoadGame(Path(h3::save::LoadGamePath(n_.st.rcFile, "").c_str()));  // loadGame's RMT arm
    n_.app.world.playerIsLocal = local;  // the seats are the lobby's (the save does not hold them)
    n_.app.WriteSavedGame("orig.dat", false, false, false, true);
    // oldmain's command stays NEW_GAME for a new game's client: its start events run.
    n_.app.netStartEvents = !n_.app.menuLoadGame;
}
// transmitRemoteData GOG 0x5545f0: to a seat's player through the session.
int AppNetLobby::TransmitToSeat(LobbyMsg& msg, int32_t toWho, bool compress, bool guaranteed) {
    return n_.Transmit(reinterpret_cast<NetMsg*>(msg.bytes.data()), toWho, compress, guaranteed);
}
void AppNetLobby::ShutDown() { n_.ShutDown(); }
void AppNetLobby::RemoteCleanup() { n_.RemoteCleanup(); }
// --- SaveTransferHost ---

int32_t AppNetLobby::AdvStatus() { return 0; }
// advManager::bvMessage GOG 0x416210: the adventure screen's bottom view message (AUD-UI-13: was only logged).
void AppNetLobby::BvMessage(const char* text) {
    n_.app.Log(std::string("net: ") + (text ? text : ""));
    if (n_.app.bvMessage) n_.app.bvMessage(text ? text : "");
}
void AppNetLobby::CompleteDraw(bool force) { n_.CompleteDraw(force); }
bool AppNetLobby::SaveGame(const char* file, bool suffix, bool a, bool b, bool c) {
    return n_.app.WriteSavedGame(file, suffix, a, b, c);
}
void AppNetLobby::NextPlayer() { n_.NextPlayer(); }

std::string AppNetLobby::Path(const char* name) const {
    std::string s = name ? name : "";
    if (s.size() > 1 && s[1] == ':') return s;
    if (s.rfind(".\\", 0) == 0) s.erase(0, 2);
    return n_.app.opt.userDir + "\\" + s;
}
bool AppNetLobby::FileOpen(const char* name, int32_t mode) {
    FileClose();
    file_ = std::fopen(Path(name).c_str(), mode == int32_t(0x80000000u) ? "rb" : "wb");
    return file_ != nullptr;
}
uint32_t AppNetLobby::FileLength() {
    if (!file_) return 0;
    const long at = std::ftell(file_);
    std::fseek(file_, 0, SEEK_END);
    const long size = std::ftell(file_);
    std::fseek(file_, at, SEEK_SET);
    return uint32_t(size);
}
uint32_t AppNetLobby::FileRead(uint8_t* data, uint32_t n) { return file_ ? uint32_t(std::fread(data, 1, n, file_)) : 0; }
uint32_t AppNetLobby::FileWrite(const uint8_t* data, uint32_t n) {
    return file_ ? uint32_t(std::fwrite(data, 1, n, file_)) : 0;
}
void AppNetLobby::FileClose() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
}
void AppNetLobby::FileDelete(const char* name) { ::DeleteFileA(Path(name).c_str()); }
bool AppNetLobby::GzOpen(const char* name, const char* mode) {
    GzClose();
    if (mode && mode[0] == 'r') {
        gzIn_ = std::make_unique<h3::res::GzReader>();
        if (!gzIn_->Open(Path(name))) return gzIn_.reset(), false;
        return true;
    }
    gzOut_ = std::make_unique<h3::res::GzWriter>();
    if (!gzOut_->Open(Path(name), mode)) return gzOut_.reset(), false;
    return true;
}
int32_t AppNetLobby::GzWrite(const uint8_t* data, int32_t n) { return gzOut_ ? gzOut_->Write(data, unsigned(n)) : -2; }
int32_t AppNetLobby::GzRead(uint8_t* data, int32_t n) { return gzIn_ ? gzIn_->Read(data, unsigned(n)) : -1; }
void AppNetLobby::GzClose() {
    if (gzOut_) gzOut_->Close();
    gzOut_.reset();
    gzIn_.reset();
}
int32_t AppNetLobby::FileSize(const char* name) {
    struct _stat st;
    return _stat(Path(name).c_str(), &st) == 0 ? int32_t(st.st_size) : -1;
}
int32_t AppNetLobby::CrtOpen(const char* name, int32_t flags, int32_t mode) {
    return _open(Path(name).c_str(), flags, mode);
}
int32_t AppNetLobby::CrtRead(int32_t handle, uint8_t* data, int32_t n) {
    return handle < 0 ? -1 : _read(handle, data, unsigned(n));
}
int32_t AppNetLobby::CrtWrite(int32_t handle, const uint8_t* data, int32_t n) {
    return handle < 0 ? -1 : _write(handle, data, unsigned(n));
}
void AppNetLobby::CrtClose(int32_t handle) {
    if (handle >= 0) _close(handle);
}
// fileError: the original's fatal message and exit; here the game goes back to the main menu.
void AppNetLobby::FileError(const char* name) {
    n_.app.Log(std::string("net: file error ") + (name ? name : ""));
    n_.ShutDown();
}
void AppNetLobby::CheckDoMain() { n_.Idle(false); }
// The game's bytes past its player records (clearNetInfo on m_players[127], GF-IO-17): the heroes' records
// (game +0x21620, 156 x 0x492) hold them.
bool AppNetLobby::WriteGameBytes(uint32_t offset, const uint8_t* bytes, size_t n) {
    std::vector<h3::game::HeroState>& heroes = n_.app.state.game.heroes;
    if (heroes.empty()) return false;
    for (size_t k = 0; k < n; ++k)
        if (!h3::game::SetHeroRecordByte(heroes, heroes[0], int64_t(offset) + int64_t(k) - h3::game::kGameHeroes, bytes[k]))
            return false;
    return true;
}
void AppNetLobby::DestroyPlayer(uint32_t dpid) { n_.DestroyPlayer(dpid); }
void AppNetLobby::HandlePlayerDrop(uint32_t dpid) { h3::net::HandlePlayerDrop(n_.st, n_, dpid); }
void AppNetLobby::DPlayHandlePlayerDrop(uint32_t dpid) {
    if (n_.dplay) n_.dplay->HandlePlayerDrop(dpid);
}

}  // namespace app

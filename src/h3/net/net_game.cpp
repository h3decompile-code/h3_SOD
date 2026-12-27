// The game side of a network game (net_game.h). homm3-decomp remote.cpp, advmgr.cpp, cursor.cpp, kb.cpp, game.cpp;
// GOG addresses.
#include "h3/net/net_game.h"

#include "h3/mod/hdplus.h"

#include <cstdio>

#include "h3/mod/hdplus.h"

namespace h3::net {

namespace {
// genrltxt.txt rows.
constexpr int kTextPlayerDefeatedFormat = 6, kTextPlayerTurnFormat = 14, kTextActivePlayerFormat = 40,
              kTextLocalPlayerDefeated = 96, kTextSessionDestroyed = 329, kTextCheatDetected = 332,
              kTextDebugLevelDetected = 333, kTextPlayerTurnItsFormat = 352, kTextGiftReceivedFormat = 359,
              kTextResourceRequestFormat = 360, kTextDefaultPlayerName = 469, kTextPlayerDroppedFormat = 470,
              kTextLocalPlayerIsHost = 471, kTextPlayerDropReload = 659, kTextTeamVictory = 660,
              kTextTeamDefeat = 661, kTextPressEscToCancelSolo = 663;
constexpr int32_t kDialogReturnTimeout = 9999, kDialogReturnDecline = 0x7806;
constexpr int32_t kAll = 0x7f;  // NET_MESSAGE_RECIPIENT_ALL
// hero / town fields.
constexpr int kHeroMaxMovePoints = 0x49, kHeroMovePoints = 0x4d, kHeroIsSleeping = 0x11c, kTownGarrisonHero = 0x0c;

const std::array<int32_t, 11> kPlainDialog = {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};

std::string Format(const char* fmt, const char* a = nullptr, const char* b = nullptr) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, fmt ? fmt : "", a, b);
    return buf;
}
int32_t I32(const NetMsg* m, int at) {
    int32_t v;
    std::memcpy(&v, reinterpret_cast<const uint8_t*>(m) + at, 4);
    return v;
}
int32_t RecordI32(const uint8_t* rec, int at) {
    int32_t v;
    std::memcpy(&v, rec + at, 4);
    return v;
}
void SetRecordI32(uint8_t* rec, int at, int32_t v) { std::memcpy(rec + at, &v, 4); }
uint8_t Bit(int32_t pos) { return uint8_t(1u << (uint32_t(pos) & 31)); }  // `1 << pos` into a byte (x86 shl)
}  // namespace

uint8_t* NetGameState::DisabledByte(int32_t i) {
    if (i == -2) return &numPlayers;
    if (i == -1) return &numDeadPlayers;
    if (i >= 0 && i < kNumPlayers) return reinterpret_cast<uint8_t*>(&playerDisabled[size_t(i)]);
    uint16_t* const date[] = {&day, &week, &month};  // game +0x1f63e, +0x1f640, +0x1f642
    if (i >= kNumPlayers && i < kNumPlayers + 6) return reinterpret_cast<uint8_t*>(date[(i - kNumPlayers) / 2]) + (i & 1);
    return nullptr;
}

std::optional<bool> NetGameState::HumanAnyRecord(int32_t p) const {
    if (p >= 0 && p < kNumPlayers) return IsHumanRecord(p);
    if (!overlaidRecordByte) return std::nullopt;
    const std::optional<uint8_t> b = overlaidRecordByte(p, uint32_t(player_field::kIsHuman));
    if (!b) return std::nullopt;
    return *b != 0;
}

std::optional<std::string> NetGameState::NameAnyRecord(int32_t p) const {
    std::string name;
    for (uint32_t off = uint32_t(player_field::kName);; ++off) {
        // The byte's record: a name of 0..7 that runs past its record reads the next one (player 8's is overlaid).
        int32_t q = p;
        uint32_t at = off;
        while (q >= 0 && q < kNumPlayers && at >= uint32_t(kPlayerRecordSize)) ++q, at -= uint32_t(kPlayerRecordSize);
        std::optional<uint8_t> b;
        if (q >= 0 && q < kNumPlayers) b = Player(q)[at];
        else if (overlaidRecordByte) b = overlaidRecordByte(q, at);
        if (!b) return std::nullopt;
        if (*b == 0) return name;
        name.push_back(char(*b));
    }
}

namespace {

// strcpy into a player record's name: the bytes run on into the record's next fields as the original's do.
void CopyName(NetGameState& s, int player, const char* text) {
    const size_t room = size_t(kPlayerRecordSize - player_field::kName);
    const size_t n = std::strlen(text) + 1;
    std::memcpy(s.Name(player), text, n < room ? n : room);
}

// getPriorPlayer (remote.cpp, inlined): the human seat before `pos`, wrapping at 0; -1 where the original loops
// forever (no human seat).
int32_t GetPriorPlayer(const NetGameState& s, int32_t pos) {
    for (int k = 0; k < 9; ++k) {
        --pos;
        if (pos < 0) pos = 7;
        if (s.IsHuman(pos)) return pos;
    }
    return -1;
}
// getPlayerPos (remote.cpp, inlined into handlePlayerDrop).
int32_t GetPlayerPos(const NetGameState& s, uint32_t dpid) { return GetGamePosFromDpid(s, dpid); }

bool ValidPos(int32_t p) { return p >= 0 && p < kNumPlayers; }
}  // namespace

NetPlayerInfo MakeNetPlayerInfo(const NetGameState& s) {
    NetPlayerInfo i;
    i.dpid = 0;
    i.name[0] = 0;
    i.version = s.videoGameState;
    return i;
}

// playerData::assignNetInfo GOG 0x4ba130. Inlined here: playerData::setName (strncpy of 20: the 21st byte stays).
void AssignNetInfo(NetGameState& s, int player, const NetPlayerInfo& info) {
    std::strncpy(s.Name(player), info.name, 20);
    s.SetDpid(player, info.dpid);
    s.Player(player)[player_field::kIsHuman] = 1;
}

// playerData::clearNetInfo GOG 0x4ba170.
void ClearNetInfo(NetGameState& s, NetGameHost& h, int player) {
    CopyName(s, player, h.GeneralText(kTextDefaultPlayerName));
    s.SetDpid(player, 0);
    s.Player(player)[player_field::kIsHuman] = 0;
    s.Player(player)[player_field::kIsLocal] = 0;
}

// game::onSameTeam GOG 0x5296d0 (a header inline): a negative player is on no team.
bool OnSameTeam(const NetGameState& s, int32_t a, int32_t b) {
    if (a < 0 || b < 0) return false;
    return s.teams[size_t(a)] == s.teams[size_t(b)];
}

// game::getGamePosFromDPID GOG 0x4cec20.
int32_t GetGamePosFromDpid(const NetGameState& s, uint32_t dpid) {
    for (int i = 0; i < kNumPlayers; ++i)
        if (s.Dpid(i) == dpid) return i;
    return -1;
}

// game::getLocalPlayerGamePos GOG 0x4cea20 (game::getLastHuman inlined).
int32_t GetLocalPlayerGamePos(const NetGameState& s) {
    if (s.mpNetProtocol == 3) {
        const int32_t pos = s.netLocalGamePos;
        if (pos >= 0 && pos < kNumPlayers && s.IsHumanRecord(pos)) return pos;
        for (int i = kNumPlayers - 1; i >= 0; --i)
            if (s.IsHumanRecord(i)) return i;
        return 0;
    }
    return s.localGamePos;
}

// computeAdvNetControl GOG 0x41a660. Inlined here: game::isHuman GOG 0x4ce940, game::isLocalHuman GOG 0x4ce970 (false
// outside 0..7). The seats wrap with the signed remainder ((x + 1) % 8 of a seat 0..7).
bool ComputeAdvNetControl(NetGameState& s) {
    if (!s.remoteOn) {
        s.thisNetGotAdventureControl = 1;
        return true;
    }
    const int32_t cur = s.netLocalGamePos;
    // A seat outside 0..7 (a network game loaded from a save whose current player is outside them, OORU3-T3): the
    // original's second loop never meets it again - a hang - unless m_playerDisabled[cur] (a byte outside the flags)
    // sends it to the first live human, and advManager::open then reads unknown memory. App::LoadGame refuses such a
    // load on both machines, so this is not reached.
    if (cur < 0 || cur >= kNumPlayers) return false;
    auto localHuman = [&s](int32_t p) { return p >= 0 && p < kNumPlayers && s.IsLocalHumanRecord(p); };
    if (s.playerDisabled[size_t(cur)]) {
        for (int32_t p = (cur + 1) % kNumPlayers; p != cur; p = (p + 1) % kNumPlayers)
            if (!s.playerDisabled[size_t(p)] && s.IsHuman(p)) {
                s.thisNetGotAdventureControl = localHuman(p) ? 1 : 0;
                return true;
            }
    }
    int32_t lastHuman = -1;
    for (int32_t p = (cur + 1) % kNumPlayers; p != cur;) {
        p = (p + 1) % kNumPlayers;
        if (!s.playerDisabled[size_t(p)] && s.IsHuman(p)) lastHuman = p;
    }
    s.thisNetGotAdventureControl = localHuman(lastHuman) ? 1 : 0;
    return true;
}

// getNextHumanPlayer GOG 0x4f4ba0 (game::isHuman GOG 0x4ce940 inlined). A start below -1 reads the bytes before the
// disabled flags (C's % keeps the sign): m_numDeadPlayers / m_numPlayers, then unknown: refused as -2.
int32_t GetNextHumanPlayer(const NetGameState& s, int32_t start) {
    int32_t checked = 0;
    const int32_t originalStart = start;
    start = (start + 1) % 8;
    for (;;) {
        // A negative start (C's % keeps the sign) reads m_playerDisabled[start]: -1 / -2 are m_numDeadPlayers /
        // m_numPlayers (DisabledByte), below them unknown: refused as -2.
        const uint8_t* const disabled = s.DisabledByte(start);
        if (!disabled) return -2;
        if (s.IsHuman(start) && !*disabled) break;
        start = (start + 1) % 8;
        ++checked;
        if (checked >= kNumPlayers) return -1;
    }
    if (start == originalStart) return -1;
    return start;
}

// CMCClaimGarrison::CMCClaimGarrison GOG 0x4c23e0 (CMapChange / CNetMsg::CNetMsg GOG 0x4f2930 inlined).
MsgClaimGarrison MakeClaimGarrison(int32_t id, int32_t player) {
    MsgClaimGarrison m;
    m.h = NetMsg(kRsClaimGarrison, sizeof(MsgClaimGarrison));
    m.garrison = id;
    m.player = player;
    return m;
}

// createDPlayObject GOG 0x5555b0. Inlined here: CDPlayHeroes::CDPlayHeroes (remote.cpp:146, its base
// CDPlayLobby::CDPlayLobby is the host's NewDPlay). The original keeps the object in g_dPlay when its init fails.
// not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
// not ported (the host's): CDPlay::setGuid GOG 0x496c70
// not ported (the host's): CDPlayLobby::CDPlayLobby GOG 0x498870
// not ported (the host's): CDPlayLobby::init GOG 0x498a60
uint8_t CreateDPlayObject(NetGameState&, NetGameHost& h) {
    if (h.HasDPlay()) return 1;
    h.NewDPlay();
    if (!h.DPlayInit()) return 0;
    h.DPlaySetGuid();
    return 1;
}

// dpsd (remote.cpp:72, inlined into initConnection): three beeps, the error text into g_text and the game shut down
// with it; g_inside keeps a second error from nesting.
void Dpsd(NetGameState& s, NetGameHost& h, int line) {
    if (s.dpsdInside) return;
    s.dpsdInside = 1;
    char errorText[200];
    if (!h.HasDPlay())
        std::strcpy(errorText, "Initialization failed!");
    else
        h.DPlayErrorDesc(errorText);
    h.MessageBeep();
    h.MessageBeep();
    h.MessageBeep();
    std::snprintf(s.text, sizeof s.text, "DirectPlay Error:\n\n'%s'\n\n  File:'%s'\n Line# %d", errorText,
                  "C:\\Dev\\Heroes 3 Exp 2\\Game\\Remote.cpp", line);
    h.ShutDown();
    s.dpsdInside = 0;
}

// initConnection GOG 0x5556e0 (the protocol's connection created, the session's connection initialized with it and
// deleted). Inlined here: dpsd.
// not ported (the host's): shutDown GOG 0x4f3690
uint8_t InitConnection(NetGameState& s, NetGameHost& h, const char* addressOrPhone, uintptr_t comPortInfo) {
    if (!CreateDPlayObject(s, h)) {
        Dpsd(s, h, 1867);
        return 0;
    }
    NetConnection connection = 0;
    switch (s.mpNetProtocol) {
    case 2:  // MP_TCP
        connection = h.CreateTcpipConnection(addressOrPhone ? addressOrPhone : "", "TCP/IP Connection");
        break;
    case 1:  // MP_IPX
        connection = h.CreateIpxConnection("IPX Connection");
        break;
    case 5:  // MP_MODEM
        connection = h.CreateModemConnection("Modem Connection", addressOrPhone);
        break;
    case 4:  // MP_SERIAL
        connection = h.CreateSerialConnection("Serial Connection", comPortInfo);
        break;
    default:
        break;
    }
    if (!connection) {
        Dpsd(s, h, 1898);
        return 0;
    }
    if (!h.DPlayInitConnection(connection)) {
        h.DeleteConnection(connection);
        return 0;
    }
    h.DeleteConnection(connection);
    return 1;
}

// testIfLobbyLaunched GOG 0x555920: an MPlayer launch answers true; otherwise the session is created and asked
// whether a lobby launched the game - after registering the game with DirectPlay when its registry key is missing.
bool TestIfLobbyLaunched(NetGameState& s, NetGameHost& h) {
    if (s.mPlayer) return true;
    if (!CreateDPlayObject(s, h)) return false;
    if (!h.HasDPlay()) return false;
    static const char kKey[] = "SOFTWARE\\Microsoft\\DirectPlay\\Applications\\Heroes of Might and Magic III";
    if (h.RegOpenKey(kKey)) {
        h.RegCloseKey();
        return h.TestLobbied();
    }
    const char* appName = std::strrchr(kKey, '\\') + 1;
    h.RegisterApp(appName, "Heroes3.icd", "", "Heroes3.exe");
    return h.TestLobbied();
}

// handleMPlayerLaunch GOG 0x555aa0: the MPlayer host hosts "MPlayer Session" (4 players... flags 4, 8 players), a
// client joins the first session found in three tries a second apart; then initRemote (inlined) and this machine's
// player created with the game's version. not ported: CLogFile::log 0x404df0 (empty).
uint8_t HandleMPlayerLaunch(NetGameState& s, NetGameHost& h) {
    s.numHumanPlayers = 1;
    s.mpBaseType = 1;
    s.mpNetProtocol = 2;
    if (s.mPlayerHost) {
        if (!InitConnection(s, h, "", 0)) return 0;
        if (!h.HostSession("MPlayer Session", 4, 8)) return 0;
    } else {
        if (!InitConnection(s, h, s.tcpAddress, 0)) return 0;
        bool connected = false;
        for (int attempt = 0; attempt < 3; ++attempt) {
            uint32_t count = 0;
            if (h.EnumSessions(0, 2, count) && count > 0) {
                if (!h.JoinFirstSession()) {
                    h.DestroySessions();
                    return 0;
                }
                connected = true;
                break;
            }
            h.Sleep(1000);
        }
        h.DestroySessions();
        if (!connected) {
            h.NormalDialog(h.GeneralText(468), kPlainDialog);
            RemoteCleanupNet(s, h);
            return 0;
        }
    }
    // initRemote(MP_TCP, g_config.m_networkDefaultName): the name runs on into g_config +0xd4 when it fills the field.
    char name[23] = {};
    std::memcpy(name, s.networkDefaultName, 21);
    name[21] = char(s.configAfterName);
    InitRemote(s, h, 2, name);
    const int32_t version = s.videoGameState;
    s.thisNetPlayerInfo.dpid = h.CreatePlayer(name, version);
    if (!s.thisNetPlayerInfo.dpid) return 0;
    s.thisNetPlayerInfo.version = version;
    std::strcpy(s.thisNetPlayerInfo.name, name);
    return 1;
}

// lobbyLaunchConnect GOG 0x555ef0: the setup's map named and its header read; an MPlayer launch goes through
// handleMPlayerLaunch; otherwise the lobby's settings (a host's session made host-migrating and kept alive) are
// set and connected, the player's name taken from them (strncpy of 21 and a NUL at [21]: one byte past the field, into
// g_config +0xd4), then initRemote (inlined) and this machine's player created. CHourGlass (inlined) runs from the
// connect to the end. not ported: CLogFile::log 0x404df0 (empty).
// not ported (the host's): NewSMapHeader::get GOG 0x4c5e00, CDPlayLobby::connect GOG 0x498cd0 (NetGameHost::LobbyConnect)
// host: HourGlassStart - startMouseThread GOG 0x577790 (the inlined CHourGlass's constructor)
// host: HourGlassStop - stopMouseThread GOG 0x577810 (its destructor)
uint8_t LobbyLaunchConnect(NetGameState& s, NetGameHost& h) {
    std::strcpy(s.mapName, s.setupFilename);
    h.MapHeaderGet(s.setupPath, s.setupFilename);
    if (s.mPlayer) {
        if (HandleMPlayerLaunch(s, h)) return 1;
        RemoteCleanupNet(s, h);
        return 0;
    }
    NetGameHost::LobbySettings settings;
    if (!h.GetConnectionSettings(settings)) return 0;
    if (settings.flags & 2) settings.sessionFlags |= 0x4 | 0x40;  // DPLAY_SESSION_MIGRATE_HOST | KEEP_ALIVE
    if (!h.SetConnectionSettings(settings)) {
        h.DeleteConnectionSettings();
        return 0;
    }
    h.HourGlassStart();
    if (!h.LobbyConnect()) {
        char description[256];
        h.DPlayErrorDesc(description);  // for g_logFile.log, which writes nothing
        h.DeleteConnectionSettings();
        h.HourGlassStop();
        return 0;
    }
    std::strncpy(s.networkDefaultName, settings.playerName.c_str(), 21);
    h.DeleteConnectionSettings();
    s.configAfterName = 0;  // m_networkDefaultName[21] = 0
    s.mpNetProtocol = 2;
    s.numHumanPlayers = 1;
    s.mpBaseType = 1;
    // initRemote(MP_TCP, g_config.m_networkDefaultName): the name runs on into g_config +0xd4 when it fills the field.
    char name[23] = {};
    std::memcpy(name, s.networkDefaultName, 21);
    name[21] = char(s.configAfterName);
    InitRemote(s, h, 2, name);
    const int32_t version = s.videoGameState;
    s.thisNetPlayerInfo.dpid = h.CreatePlayer(name, version);
    if (!s.thisNetPlayerInfo.dpid) {
        h.HourGlassStop();
        return 0;
    }
    s.thisNetPlayerInfo.version = version;
    h.HourGlassStop();
    return 1;
}

// remoteCleanup GOG 0x5544b0. Inlined here: CChatManager::clearChat GOG 0x5540b0, CNetPlayerInfo's constructor (its
// name bytes after the first are stack garbage in the original's temporary; ours keep the old ones).
void RemoteCleanupNet(NetGameState& s, NetGameHost& h) {
    s.gameMode = 0;
    s.mpNetProtocol = 0;
    h.ClearChat();
    if (s.remoteOn) {
        if (h.HasDPlay()) {
            if (s.thisNetPlayerInfo.dpid) h.DestroyPlayer(s.thisNetPlayerInfo.dpid);
            h.CloseSession();
            h.DeleteDPlay();
        }
        s.remoteOn = 0;
        const NetPlayerInfo fresh = MakeNetPlayerInfo(s);
        s.thisNetPlayerInfo.dpid = fresh.dpid;
        s.thisNetPlayerInfo.name[0] = fresh.name[0];
        s.thisNetPlayerInfo.version = fresh.version;
    }
}

// initRemote GOG 0x554410. Inlined here: CNetPlayerInfo::CNetPlayerInfo GOG 0x57f720. A user name of 21 characters
// puts its NUL into the byte after g_config's field (configAfterName, as lobbyLaunchConnect's [21] does); a longer one
// runs on into the next preferences: refused (0).
// not ported: writePrefs GOG 0x50c1b0 - the host's (the preferences file).
uint8_t InitRemote(NetGameState& s, NetGameHost& h, int32_t mpType, const char* userName) {
    const size_t n = std::strlen(userName);
    if (n > sizeof s.networkDefaultName) return 0;
    char name[24] = {};
    std::memcpy(name, userName, n);
    s.gameMode = uint8_t(mpType);
    s.followPlayerMode = 0;
    s.weMoved = 0;
    s.thisNetPlayerInfo = MakeNetPlayerInfo(s);
    std::memcpy(s.networkDefaultName, name, n < sizeof s.networkDefaultName ? n + 1 : sizeof s.networkDefaultName);
    if (n == sizeof s.networkDefaultName) s.configAfterName = 0;
    std::memcpy(s.thisNetPlayerInfo.name, name, n + 1);
    h.WritePrefs();
    s.remoteOn = 1;
    return 1;
}

// updateCurrentPlayers GOG 0x5562e0. Inlined here: isValidHuman (remote.cpp:2174), CAutoArray's destroy.
// not ported: CDPlay::enumPlayers - the host's (the session's players).
// not ported (the host's or the dialog's): getCount GOG 0x49a010
void UpdateCurrentPlayers(NetGameState& s, NetGameHost& h) {
    const std::vector<uint32_t> ids = h.EnumPlayers();
    for (int i = 0; i < kNumPlayers; ++i) {
        const uint32_t dpid = s.Dpid(i);
        bool valid = false;
        if (dpid)
            for (uint32_t id : ids)
                if (id == dpid) valid = true;
        if (valid) continue;
        s.SetDpid(i, 0);
        s.Player(i)[player_field::kIsHuman] = 0;
        s.Player(i)[player_field::kIsLocal] = 0;
        CopyName(s, i, h.GeneralText(kTextDefaultPlayerName));
    }
    s.numHumanPlayers = int32_t(ids.size());
}

// handlePlayerDrop GOG 0x556430. Inlined here: getPlayerPos, getPriorPlayer (remote.cpp:2150 / 2161),
// CPlayerDropUpdateMsg's constructor. not ported: CLogFile::log 0x404df0 - the retail game.log writes nothing.
// not ported (the host's or the dialog's): CDPlayHeroes::sendIt GOG 0x5533d0
// not ported (the host's or the dialog's): CChatManager::playerDropMsg GOG 0x553b60
void HandlePlayerDrop(NetGameState& s, NetGameHost& h, uint32_t dpid) {
    const int32_t playerPos = GetPlayerPos(s, dpid);
    if (playerPos == -1) return;
    h.ChatPlayerDropMsg(Format(h.GeneralText(kTextPlayerDroppedFormat), s.Name(playerPos)));
    UpdateCurrentPlayers(s, h);
    if (s.playerTurn == playerPos && !s.playerDisabled[size_t(playerPos)]) {
        const int32_t prior = GetPriorPlayer(s, s.playerTurn);
        s.netLocalGamePos = prior;
        s.playerTurn = prior;
        if (h.IsHost()) {
            if (s.netLocalGamePos == GetLocalPlayerGamePos(s)) {
                OnPlayerDropUpdateMsg(s, h, dpid);
            } else {
                const MsgDpid msg{NetMsg(kRsPlayerDropUpdate, sizeof(MsgDpid)), dpid};
                h.Transmit(&msg.h, s.playerTurn, false, true);
            }
        }
    }
}

// handleNewHost (remote.cpp:2289, inlined into its callers). not ported: CLogFile::log 0x404df0 (empty).
void HandleNewHost(NetGameState& s, NetGameHost& h) {
    if (!s.IsHuman(s.playerTurn)) {
        s.netLocalGamePos = GetPriorPlayer(s, s.netLocalGamePos);
        if (s.netLocalGamePos == GetLocalPlayerGamePos(s)) {
            OnPlayerDropUpdateMsg(s, h, uint32_t(-1));
        } else {
            const MsgDpid msg{NetMsg(kRsPlayerDropUpdate, sizeof(MsgDpid)), uint32_t(-1)};
            h.Transmit(&msg.h, s.netLocalGamePos, false, true);
        }
    }
    h.ChatSystemMsg(Format(h.GeneralText(kTextLocalPlayerIsHost)));
}

// onPlayerDropUpdateMsg GOG 0x5565e0.
// not ported (the host's): CTextDialog's setup / open / close (dialogbox.cpp), game::loadGame GOG 0x4bf330
// not ported (the host's): game::nextPlayer GOG 0x4c6fe0, mouseManager::setPointer GOG 0x50cca0
// not ported (the host's): the inlined CHourGlass's startMouseThread GOG 0x577790 / stopMouseThread GOG 0x577810
// not ported: CLogFile::log 0x404df0 (empty).
// not ported (the host's or the dialog's): TDialogBox::~TDialogBox GOG 0x48fe90
// not ported (the host's or the dialog's): CTextDialog::CTextDialog GOG 0x4907e0
// host: TextDialogOpen - CTextDialog::setup GOG 0x490820 (the box's text, then open)
// host: TextDialogOpen - heroWindow::open GOG 0x5feae0 (the box opened)
// host: TextDialogClose - heroWindow::close GOG 0x5fec60 (the box closed)
void OnPlayerDropUpdateMsg(NetGameState& s, NetGameHost& h, uint32_t dpid) {
    h.SetPointer(1, 1);
    h.TextDialogOpen(h.GeneralText(kTextPlayerDropReload));
    h.SetPointer(0, 1);
    h.HourGlassStart();
    if (!h.LoadGame(s.scFile, 0, 0)) h.LoadGame(s.rcFile, 0, 0);
    h.TextDialogClose();
    h.HourGlassStop();
    if (h.DeferDropReload(dpid)) {
        h.HourGlassStop();  // the hourglass's destructor
        return;
    }
    OnPlayerDropUpdateResume(s, h, dpid);
}

void OnPlayerDropUpdateResume(NetGameState& s, NetGameHost& h, uint32_t dpid) {
    UpdateCurrentPlayers(s, h);
    const int32_t playerPos = GetGamePosFromDpid(s, dpid);
    if (playerPos != -1) ClearNetInfo(s, h, playerPos);
    s.netLocalGamePos = GetLocalPlayerGamePos(s);
    s.currentPlayer = s.netLocalGamePos;
    s.curPlayerBit = Bit(s.netLocalGamePos);
    s.playerTurn = s.netLocalGamePos;
    s.curWatchPlayer = GetLocalPlayerGamePos(s);
    s.mapVisibilityBit = Bit(s.curWatchPlayer);
    if (s.weMoved) {
        s.playerDrop = 1;
        h.NextPlayer();
    } else {
        StartLocalPlayerTurn(s, h);
    }
    h.HourGlassStop();  // the hourglass's destructor (stop again: CHourGlass::stop leaves its thread flag armed)
}

// handlePlayerDead GOG 0x556780. Inlined here: getNextHumanPlayer GOG 0x4f4ba0.
void HandlePlayerDead(NetGameState& s, NetGameHost& h, int32_t deadGuy, uint8_t showMsg) {
    // host: PlayerName - game::getPlayerName GOG 0x4ceb60 (the defeated player's name)
    // m_playerDisabled[deadGuy] with the peer's unchecked position (GF-NET-OOR-1): DisabledByte's neighbouring fields;
    // past them unknown. A position outside 0..7 in the dialog draws frame deadGuy of the eight player flags (the
    // sprite's frame table read past its end: unknown memory). Both refused before any effect.
    uint8_t* const flag = s.DisabledByte(deadGuy);
    const bool flagDialog = deadGuy != s.localGamePos && !s.goSolo && showMsg;
    if (!flag || (flagDialog && (deadGuy < 0 || deadGuy >= kNumPlayers))) {
        s.refused = "a dead player " + std::to_string(deadGuy) +
                    (flag ? ": the defeat dialog's flag frame outside the eight" : ": m_playerDisabled's byte is not known");
        return;
    }
    *flag = 1;
    if (deadGuy < 0 || deadGuy >= kNumPlayers) s.disabledNeighbourWritten = true;
    if (deadGuy == s.localGamePos) {
        RemoteCleanupNet(s, h);
        if (showMsg) {
            std::strcpy(s.text, h.GeneralText(kTextLocalPlayerDefeated));
            h.NormalDialog(s.text, kPlainDialog);
        }
        s.defeatedAllPlayers = 0;
        s.gameOver = 1;
    } else {
        if (!s.goSolo && showMsg) {
            const std::string name = h.PlayerName(deadGuy);
            std::snprintf(s.text, sizeof s.text, h.GeneralText(kTextPlayerDefeatedFormat), name.c_str());
            h.NormalDialog(s.text, {1, -1, -1, 10, deadGuy, -1, -1, -1, 5000, -1, 0});
        }
        if (deadGuy == s.playerTurn) {
            const int32_t next = GetNextHumanPlayer(s, deadGuy);
            s.currentPlayer = next;
            s.netLocalGamePos = next;
            s.playerTurn = next;
        }
    }
}

// handlePlayerWon GOG 0x556940 (CPlayerWonMsg: the winner +0x14, VictoryConditionStruct +0x18).
// not ported (the host's or the dialog's): displayVCWinLoss GOG 0x4f15e0
void HandlePlayerWon(NetGameState& s, NetGameHost& h, const NetMsg* msg) {
    const uint8_t* condition = reinterpret_cast<const uint8_t*>(msg) + 0x18;
    h.StoreVictoryCondition(condition);
    int32_t won = 0, lost = 0;
    s.gameOver = 1;
    h.DisplayVcWinLoss(condition, won, lost);
    if (lost) s.defeatedAllPlayers = 0;
    if (won) s.defeatedAllPlayers = 1;
}

// handlePlayerLost GOG 0x5569a0 (CPlayerLostMsg: the loser +0x14, LossConditionStruct +0x18).
// not ported (the host's or the dialog's): displayLCWinLoss GOG 0x4f2960
void HandlePlayerLost(NetGameState& s, NetGameHost& h, const NetMsg* msg) {
    int32_t won = 0, lost = 0;
    h.DisplayLcWinLoss(reinterpret_cast<const uint8_t*>(msg) + 0x18, won, lost);
    if (lost) s.defeatedAllPlayers = 0;
    if (won) s.defeatedAllPlayers = 1;
}

// handleNormalWinMsg GOG 0x5569f0 (CNormalWinMsg: the winner +0x14). Inlined here: game::onSameTeam GOG 0x5296d0.
void HandleNormalWinMsg(NetGameState& s, NetGameHost& h, const NetMsg* msg) {
    s.gameOver = 1;
    const int32_t local = GetLocalPlayerGamePos(s);
    if (OnSameTeam(s, I32(msg, 0x14), local)) {
        h.NormalDialog(h.GeneralText(kTextTeamVictory), kPlainDialog);
        s.defeatedAllPlayers = 1;
        s.normalVictory = 1;
    } else {
        h.NormalDialog(h.GeneralText(kTextTeamDefeat), kPlainDialog);
        s.defeatedAllPlayers = 0;
    }
}

// handleRemoteDeadPlayerExit GOG 0x4f4c00. Inlined here: getNextHumanPlayer GOG 0x4f4ba0, game::getHero GOG 0x4317d0,
// game::getTown GOG 0x42ba30, CPlayerDeadMsg's constructor; remoteCleanup GOG 0x5544b0 is RemoteCleanupNet.
// not ported (the host's): hero::getMobility GOG 0x4e4d90, game::transmitSaveGame GOG 0x4cafd0
// not ported (the host's): shutDown GOG 0x4f3690, transmitRemoteData GOG 0x5545f0 (the host's Transmit)
void HandleRemoteDeadPlayerExit(NetGameState& s, NetGameHost& h, int32_t dpGamePos, uint8_t showMsg) {
    if (!s.remoteOn) return;
    const MsgPlayerPos deadMsg{NetMsg(kRsPlayerDead, sizeof(MsgPlayerPos)), dpGamePos};
    if (dpGamePos == GetLocalPlayerGamePos(s)) {
        const int32_t next = GetNextHumanPlayer(s, dpGamePos);
        if (next != -1) {
            h.Transmit(&deadMsg.h, kAll, false, true);
            if (dpGamePos == s.netLocalGamePos) {
                s.netLocalGamePos = next;
                s.currentPlayer = next;
                s.curPlayerBit = Bit(next);
                const uint8_t* p = s.Player(s.netLocalGamePos);
                const int numHeroes = int8_t(p[player_field::kNumHeroes]);
                for (int i = 0; i < numHeroes; ++i) h.ResetHeroMobility(RecordI32(p, player_field::kHeroes + 4 * i), false);
                for (int i = 0; i < 2; ++i) {
                    const int32_t id = RecordI32(p, player_field::kRecruits + 4 * i);
                    if (id != -1) h.ResetHeroMobility(id, false);
                }
                const int numTowns = int8_t(p[player_field::kNumTowns]);
                for (int i = 0; i < numTowns; ++i) {
                    const int32_t garrison = h.TownGarrisonHero(int8_t(p[player_field::kTownIds + i]));
                    if (garrison >= 0) h.ResetHeroMobility(garrison, true);
                }
            }
            if (!h.TransmitSaveGame(next, 0, true, false)) h.ShutDown();
        }
        RemoteCleanupNet(s, h);
    } else {
        h.Transmit(&deadMsg.h, kAll, false, true);
        HandlePlayerDead(s, h, dpGamePos, showMsg);
    }
}

void NetGameHost::ResetHeroMobility(int32_t heroId, bool wake) {
    uint8_t* hero = HeroRecord(heroId);
    const int32_t mobility = HeroMobility(heroId);
    SetRecordI32(hero, kHeroMovePoints, mobility);
    SetRecordI32(hero, kHeroMaxMovePoints, mobility);
    if (wake) hero[kHeroIsSleeping] = 0;
}

void NetGameHost::PlaceRemoteRecruit(int32_t heroId, int16_t x, int16_t y, int16_t z, int8_t owner) {
    // type_obscuring_object::m_x / m_y / m_z, hero::m_flags, m_facing (kFacingE), m_owner.
    constexpr size_t kX = 0, kY = 2, kZ = 4, kFlags = 0x105, kFacing = 0x47, kOwner = 0x22;
    constexpr uint8_t kFacingE = 2;
    uint8_t* hero = HeroRecord(heroId);
    std::memcpy(hero + kX, &x, sizeof x);
    std::memcpy(hero + kY, &y, sizeof y);
    std::memcpy(hero + kZ, &z, sizeof z);
    SetRecordI32(hero, kFlags, 0);
    hero[kFacing] = kFacingE;
    hero[kOwner] = uint8_t(owner);
    HeroObscureCell(heroId);
}

int32_t NetGameHost::TownGarrisonHero(int32_t town) { return RecordI32(TownRecord(town), kTownGarrisonHero); }

// sendMapChange GOG 0x482390.
// not ported (the host's or the dialog's): transmitRemoteData GOG 0x5545f0
void SendMapChange(const NetGameState& s, NetGameHost& h, const NetMsg* change) {
    if (s.thisNetGotAdventureControl && s.remoteOn) h.Transmit(change, kAll, false, true);
}

// CNetMsgHandler::checkHandleNet GOG 0x557860. Inlined here: getRemoteData GOG 0x554400.
NetMsg* NetMsgHandlerBase::CheckHandleNet(NetGameState& s, NetGameHost& h, uint8_t popup, uint8_t* msgReceived) {
    if (msgReceived) *msgReceived = 0;
    inPopup = popup;
    if (abortPopupMsg) {
        if (popup) {
            *msgReceived = 1;  // unchecked in the original (every caller passes a flag here)
            return nullptr;
        }
        NetMsg* abort = abortPopupMsg;
        abortPopupMsg = nullptr;
        return HandleNetMsg(s, h, abort);
    }
    NetMsg* msg = h.GetRemoteData();
    if (!msg) return nullptr;
    if (msgReceived) *msgReceived = 1;
    return HandleNetMsg(s, h, msg);
}

// not ported (the host's or the dialog's): CDPlayHeroes::transmitRemoteData GOG 0x553220
// CNetMsgHandler::getAbortPopupMsg GOG 0x557900.
NetMsg* NetMsgHandlerBase::GetAbortPopupMsg() { return abortPopupMsg; }

// CNetMsgHandlerPause::checkHandleNet GOG 0x555170.
NetMsg* NetMsgHandlerPause::CheckHandleNet(NetGameState&, NetGameHost&, uint8_t, uint8_t*) { return nullptr; }

// CNetMsgHandlerPause::handleNetMsg GOG 0x555180.
NetMsg* NetMsgHandlerPause::HandleNetMsg(NetGameState&, NetGameHost&, NetMsg*) { return nullptr; }

// CDPlayHeroes::setNetMsgHandler GOG 0x553770 with CNetMsgHandler::copy GOG 0x555150.
void SetSessionNetMsgHandler(void** slot, NetMsgHandlerBase* h) {
    NetMsgHandlerBase* old = static_cast<NetMsgHandlerBase*>(*slot);
    *slot = h;
    if (old && h) h->Copy(*old);
}

// CNetMsgHandler::~CNetMsgHandler GOG 0x5578d0.
void DestroySessionNetMsgHandler(void** slot, NetMsgHandlerBase& h) {
    if (slot && *slot == &h) SetSessionNetMsgHandler(slot, nullptr);
}

// CNetMsgHandlerPause::CNetMsgHandlerPause GOG 0x557e30.
void ConstructSessionPause(void** slot, NetMsgHandlerPause& p) {
    p.inPopup = 0;
    p.abortPopupMsg = nullptr;
    if (slot) {
        p.save = static_cast<NetMsgHandlerBase*>(*slot);
        SetSessionNetMsgHandler(slot, &p);
    }
}

// CNetMsgHandlerPause::~CNetMsgHandlerPause GOG 0x557ee0, then CNetMsgHandler::~CNetMsgHandler GOG 0x5578d0.
void ViewHeroLeavePopup(int32_t remoteOn, void** slot) {
    if (!remoteOn || !slot) return;
    // Inlined here: CDPlayHeroes::getNetMsgHandler GOG 0x5537a0.
    if (auto* h = static_cast<NetMsgHandlerBase*>(*slot)) h->inPopup = 0;
}

void DestroySessionPause(void** slot, NetMsgHandlerPause& p) {
    if (slot) SetSessionNetMsgHandler(slot, p.save);
    DestroySessionNetMsgHandler(slot, p);
}

NetMsg* NetMsgHandlerBase::HandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg) {
    return BaseHandleNetMsg(s, h, msg);
}

// CNetMsgHandler::handleNetMsg GOG 0x557920. Inlined here: handleNewHost, destroyMsg GOG 0x555910.
NetMsg* NetMsgHandlerBase::BaseHandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg) {
    switch (msg->subType) {
    case kRsSetAsHost:
        if (inPopup) {
            abortPopupMsg = msg;
            return nullptr;
        }
        HandleNewHost(s, h);
        break;
    case kRsSessionLost:
        h.NormalDialog(h.GeneralText(kTextSessionDestroyed), kPlainDialog);
        h.ShutDown();
        break;
    default:
        break;
    }
    if (msg) DestroyMsg(msg);
    return nullptr;
}

// CAdvMgrNetMsgHandler::handleNetMsg GOG 0x405e30. Inlined here: handleTradeRequestMsg (advmgr.cpp:713, the two
// heroes' records copied into the game, no getHero guard), destroyMsg GOG 0x555910; the base's arms are
// BaseHandleNetMsg.
// not ported (the host's): game::receiveSaveGame GOG 0x4cbd40, advManager::doNetCombat GOG 0x4acd70
// not ported (the host's): game::setVisibility GOG 0x49d160, the redraws updateRadar GOG 0x412c40
// not ported (the host's): completeDraw GOG 0x40f3f0, heroWindowManager::updateScreen GOG 0x602bd0
// not ported (the host's): hero::operator= GOG 0x406480, advManager::heroSwap GOG 0x4aadf0
// not ported (the host's): advManager::updBottomView GOG 0x415de0, receiveChat GOG 0x554a20
// not ported (the host's): CChatManager::systemMsg GOG 0x553aa0, game::getPlayerName GOG 0x4ceb60
NetMsg* AdvMgrNetMsgHandler::HandleNetMsg(NetGameState& s, NetGameHost& h, NetMsg* msg) {
    const int32_t sub = msg->subType;
    if (sub >= kRsMapChangeStart && sub <= kRsMapChangeEnd) {
        ProcessMapChangeNew(s, h, msg);
        DestroyMsg(msg);
        return nullptr;
    }
    auto park = [&]() {
        abortPopupMsg = msg;
        return nullptr;
    };
    switch (sub) {
    case kRsGameTransmitInit:
        if (inPopup) return park();
        // CGameTransmitInitMsg: fileSize +0x14, crc +0x18, thisPlayerDead +0x1c, isDiff +0x20, makeOrig +0x21.
        if (h.ReceiveSaveGame(I32(msg, 0x14), I32(msg, 0x18), msg->from, 1, reinterpret_cast<const uint8_t*>(msg)[0x20])) {
            if (I32(msg, 0x1c)) HandleRemoteDeadPlayerExit(s, h, msg->from, 1);
            if (!s.refused.empty()) break;
            LoadRemote(s, h, reinterpret_cast<const uint8_t*>(msg)[0x21]);
        }
        break;
    case kRsChat:
        h.ReceiveChat(reinterpret_cast<const char*>(msg) + 0x14, msg->from);
        break;
    case kRsCombatInit:
        if (inPopup) return park();
        h.DoNetCombat(msg);
        break;
    case kRsTurnUpdate: {
        // The peer's position is not checked: outside 0..7 the record is the one laid over the game object
        // (GF-NET-OOR-1); its isHuman and name bytes are read before any effect, the step refused where unknown.
        const int32_t pos = I32(msg, 0x14);
        const std::optional<bool> human = s.HumanAnyRecord(pos);
        const std::optional<std::string> name = human && *human ? s.NameAnyRecord(pos) : std::optional<std::string>("");
        if (!human || !name) {
            s.refused = "a turn update's player " + std::to_string(pos) + ": its record's bytes are not known";
            break;
        }
        s.netLocalGamePos = pos;
        s.currentPlayer = pos;
        s.curPlayerBit = Bit(pos);
        if (!inPopup) {
            s.bottomViewType = 0;
            h.UpdBottomView(true, true, true);
        }
        if (*human) {
            h.ChatSystemMsg(Format(h.GeneralText(kTextPlayerTurnItsFormat), name->c_str()));
            s.playerTurn = s.netLocalGamePos;
        }
        break;
    }
    case kRsPlayerDropped:
        if (inPopup && GetGamePosFromDpid(s, msg->dpidFrom) == s.playerTurn) return park();
        // The original passes CPlayerDroppedMsg's game position (+0x14) as the DirectPlay id.
        HandlePlayerDrop(s, h, uint32_t(I32(msg, 0x14)));
        break;
    case kRsPlayerDropUpdate:
        if (inPopup) return park();
        OnPlayerDropUpdateMsg(s, h, uint32_t(I32(msg, 0x14)));
        break;
    case kRsPlayerDead:
        HandlePlayerDead(s, h, I32(msg, 0x14), 1);
        break;
    case kRsPlayerWon:
        if (inPopup) return park();
        HandlePlayerWon(s, h, msg);
        break;
    case kRsPlayerLost:
        if (inPopup) return park();
        HandlePlayerLost(s, h, msg);
        break;
    case kRsSetVisibility:
    case kRsResetVisibility: {
        // CSetVisibilityMsg / CResetVisibilityMsg: the point +0x14 (x, y, z bytes), the player +0x18, the range +0x1c.
        const uint16_t w0 = uint16_t(I32(msg, 0x14) & 0xffff), w1 = uint16_t(uint32_t(I32(msg, 0x14)) >> 16);
        auto sext = [](uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); };
        h.SetVisibility(sext(w0 & 0x3ff, 10), sext(w1 & 0x3ff, 10), sext((w1 >> 10) & 0xf, 4), I32(msg, 0x18),
                        I32(msg, 0x1c));
        h.RedrawAfterVisibility();
        break;
    }
    case kRsCombatType:
        SetRecordI32(s.Player(msg->from), player_field::kQuickCombat, I32(msg, 0x14));
        break;
    case kRsTradeRequest: {
        if (inPopup) return park();
        // CTradeRequestMsg: two hero records (+0x14, +0x4a6); each one's id at +0x1a.
        const uint8_t* left = reinterpret_cast<const uint8_t*>(msg) + 0x14;
        const uint8_t* right = left + kHeroRecordSize;
        const int32_t leftId = RecordI32(left, 0x1a), rightId = RecordI32(right, 0x1a);
        h.CopyHero(leftId, left);
        h.CopyHero(rightId, right);
        h.HeroSwap(leftId, rightId);
        break;
    }
    case kRsPlayerActive:
        h.ChatSystemMsg(Format(h.GeneralText(kTextActivePlayerFormat), h.PlayerName(GetLocalPlayerGamePos(s)).c_str()));
        break;
    case kRsGift:
        HandleGiftMsg(s, h, msg);
        break;
    case kRsGiftRequest:
        HandleGiftRequestMsg(s, h, msg);
        break;
    case kRsSessionLost:
        if (inPopup) return park();
        msg = BaseHandleNetMsg(s, h, msg);
        break;
    case kRsNormalWin:
        if (inPopup) return park();
        HandleNormalWinMsg(s, h, msg);
        break;
    default:
        msg = BaseHandleNetMsg(s, h, msg);
        break;
    }
    if (msg) DestroyMsg(msg);
    return nullptr;
}

// CAdvMgrNetMsgHandler::handleGiftRequestMsg GOG 0x406a20 (CGiftRequestMsg: the asker +0x14, the resource +0x18).
// not ported (the host's): formatString GOG 0x50c600 (the text: snprintf here), extendedDialog GOG 0x4f7690
void AdvMgrNetMsgHandler::HandleGiftRequestMsg(NetGameState& s, NetGameHost& h, const NetMsg* msg) {
    const int32_t greedy = I32(msg, 0x14), resource = I32(msg, 0x18);
    const char* who = s.IsHumanRecord(greedy) ? s.Name(greedy) : h.ColorName(greedy);
    const std::string text = Format(h.GeneralText(kTextResourceRequestFormat), who, h.ResourceName(resource));
    h.ExtendedDialog(text, resource, 0);
}

// CAdvMgrNetMsgHandler::handleGiftMsg GOG 0x406bf0 (CGiftMsg: the giver +0x14, the resource +0x18, the amount
// +0x1c). Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (never null).
// not ported (the host's): formatString GOG 0x50c600 (the text: snprintf here), extendedDialog GOG 0x4f7690
// not ported (the host's): TAdventureMapWindow::updateResourceDisplay GOG 0x403f00
void AdvMgrNetMsgHandler::HandleGiftMsg(NetGameState& s, NetGameHost& h, const NetMsg* msg) {
    const int32_t niceGuy = I32(msg, 0x14), resource = I32(msg, 0x18), qty = I32(msg, 0x1c);
    const char* who = s.IsHumanRecord(niceGuy) ? s.Name(niceGuy) : h.ColorName(niceGuy);
    const std::string text = Format(h.GeneralText(kTextGiftReceivedFormat), who);
    h.ExtendedDialog(text, resource, qty);
    uint8_t* local = s.Player(GetLocalPlayerGamePos(s));
    const int at = player_field::kResources + 4 * resource;
    SetRecordI32(local, at, RecordI32(local, at) + qty);
    h.UpdateResourceDisplay(!inPopup, true);
}

// advManager::processMapChangeNew GOG 0x482010. Inlined here: the on* arms of cursor.cpp (onTeleportHero,
// onClaimMine, onClaimTown, onBuildBoat, onEraseObject, onDeadHero, onRecruitHero, onDeadPlayer, onClaimGenerator,
// onClaimGarrison, onClaimShipYard), game::getHero GOG 0x4317d0 (null for -1). type_point::operator!= GOG 0x482340
// is the host's HeroAt.
// not ported (the host's): advManager::getCell GOG 0x412bd0 (onEraseObject's: the host's EraseObject)
// not ported (the host's or the dialog's): game::getCell GOG 0x42ed80
// not ported (the host's or the dialog's): type_obscuring_object::getLocation GOG 0x42ec70
void ProcessMapChangeNew(NetGameState& s, NetGameHost& h, const NetMsg* change) {
    // host: HeroDeallocate - hero::deallocate GOG 0x4d9ec0 (CMCDeadHero)
    // host: PlayerName - game::getPlayerName GOG 0x4ceb60 (CMCDeadPlayer's dialog)
        // host: HeroObscureCell - type_obscuring_object::obscureCell GOG 0x4d75d0 (CMCRecruitHero: PlaceRemoteRecruit's)
    const uint8_t* p = reinterpret_cast<const uint8_t*>(change);
    auto u32 = [&](int at) { return uint32_t(I32(change, at)); };
    switch (change->subType) {
    case kRsMoveHero:
        OnMoveHero(s, h, change);
        break;
    case kRsTeleportHero:  // CMCTeleportHero: the hero +0x14, the point +0x18
        h.TeleportTo(I32(change, 0x14), u32(0x18), 0, 1, 1, 0);
        break;
    case kRsClaimMine:  // CMCClaimMine: the mine (signed byte) +0x14, the player +0x18; const_remote_action (2)
        h.ClaimMine(int8_t(p[0x14]), I32(change, 0x18), 2);
        h.CompleteDraw(false);
        h.UpdateScreen(0, 0);
        break;
    case kRsClaimTown:  // CMCClaimTown: the town (signed byte) +0x14, the player +0x18
        h.ClaimTown(int8_t(p[0x14]), I32(change, 0x18), true, true);
        h.CompleteDraw(false);
        h.UpdateScreen(0, 0);
        break;
    case kRsBuildBoat: {  // CMCBuildBoat: the point +0x14, the player +0x18
        const uint32_t pt = u32(0x14);
        auto sext = [](uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); };
        h.CreateBoat(sext(pt & 0x3ff, 10), sext((pt >> 16) & 0x3ff, 10), sext((pt >> 26) & 0xf, 4),
                     I32(change, 0x18), true, true);
        h.CompleteDraw(false);
        h.UpdateScreen(0, 0);
        break;
    }
    case kRsEraseObject:  // CMCEraseObject: the point +0x14
        h.EraseObject(u32(0x14));
        h.CompleteDraw(false);
        h.UpdateScreen(0, 0);
        break;
    case kRsDeadHero: {  // CMCDeadHero: the hero +0x14, the point +0x18
        const int32_t heroId = I32(change, 0x14);
        if (!h.HeroAt(heroId, p + 0x18)) break;
        h.HeroDeallocate(heroId, true, true);
        h.CompleteDraw(false);
        h.UpdateScreen(0, 0);
        break;
    }
    case kRsRecruitHero: {  // CMCRecruitHero: the hero +0x14, the point +0x18, the player +0x1c
        const uint32_t pt = u32(0x18);  // game::getCell's lookup of it is inlined and unused
        const int32_t heroId = I32(change, 0x14);
        auto sext = [](uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); };
        const int16_t x = int16_t(sext(pt & 0x3ff, 10)), y = int16_t(sext((pt >> 16) & 0x3ff, 10)),
                      z = int16_t(sext((pt >> 26) & 0xf, 4));
        h.PlaceRemoteRecruit(heroId, x, y, z, int8_t(I32(change, 0x1c)));
        break;
    }
    case kRsDeadPlayer: {  // CMCDeadPlayer: the player +0x14
        const int32_t player = I32(change, 0x14);
        const std::string name = h.PlayerName(player);
        std::snprintf(s.text, sizeof s.text, h.GeneralText(kTextPlayerDefeatedFormat), name.c_str());
        h.NormalDialog(s.text, {1, -1, -1, 10, player, -1, -1, -1, 5000, -1, 0});
        break;
    }
    case kRsClaimGenerator:  // CMCClaimGenerator: the generator +0x14, the player +0x18
        h.ClaimGenerator(I32(change, 0x14), I32(change, 0x18));
        break;
    case kRsClaimGarrison:  // CMCClaimGarrison: the garrison +0x14, the player +0x18
        h.ClaimGarrison(I32(change, 0x14), I32(change, 0x18));
        break;
    case kRsClaimShipyard:  // CMCClaimShipYard: the point +0x14, the player +0x18
        h.ClaimShipyard(u32(0x14), I32(change, 0x18));
        break;
    case kRsHideHero:
        OnHideHero(s, h, change);
        break;
    default:
        break;
    }
}

// advManager::onMoveHero GOG 0x481ed0 (CMCMoveHero, packed: the hero +0x14, the direction +0x15, standEnd +0x16,
// the point +0x17).
// not ported (the host's): hero::getLocation GOG 0x42ec70 (inlined: the host's HeroAt)
// not ported (the host's): advManager::setHeroContext GOG 0x417b20, advManager::moveHero GOG 0x4805e0
// not ported (the host's): advManager::doAIEvent GOG 0x4acca0
void OnMoveHero(NetGameState&, NetGameHost& h, const NetMsg* change) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(change);
    const int32_t heroId = p[0x14];
    if (!h.HeroAt(heroId, p + 0x17)) return;
    h.SetHeroContext(heroId, 0, false, true);
    uint8_t trigger[4] = {};
    const int32_t cellType = h.MoveHero(int8_t(p[0x15]), p[0x16] != 0, trigger);
    // The event cell: an anchor point (ANCHOR_POINT 3) or a boat (BOAT 8).
    if (cellType == 3 || cellType == 8) h.DoAiEvent(heroId, trigger);
}

// advManager::onHideHero GOG 0x481fd0 (CMCHideHero: the hero +0x14).
// not ported (the host's or the dialog's): type_obscuring_object::restoreCell GOG 0x4d76e0
void OnHideHero(NetGameState&, NetGameHost& h, const NetMsg* change) {
    const int32_t heroId = I32(change, 0x14);
    if (h.HeroExists(heroId)) h.HeroRestoreCell(heroId);
}

// popupPlayerTurnInfo GOG 0x419c80. Inlined here: game::getLocalPlayer GOG 0x4ce9b0, advManager::overrideBottomView
// GOG 0x415d60 (the default view: only the override field).
// not ported here (the host's): the window calls (IsIconic / ShowWindow / SetForegroundWindow, Sleep),
// soundManager::stopMP3, mouseManager::setPointer, loadPlaySample / clearMemSample, normalDialogTimeOut,
// CTurnDuration::isExpired GOG 0x557aa0.
void PopupPlayerTurnInfo(NetGameState& s, NetGameHost& h) {
    // host: PlayerName - playerData::getName GOG 0x4badb0 (the local player's name)
    if (h.IsIconic()) h.ShowWindowRestore();
    h.StopMp3();
    h.SetForegroundWindow();
    h.SetPointer(0, 0);
    if (!s.IsLocalHumanRecord(s.currentPlayer)) s.bottomViewOverride = 0;  // overrideBottomView(DEFAULT, -1) inlined
    s.playSounds = 1;
    uint32_t sample = h.LoadPlaySample("SysMsg.wav");
    if (!s.goSolo) {
        const int32_t local = GetLocalPlayerGamePos(s);
        const std::string name = h.PlayerName(local);
        char text[256];
        std::snprintf(text, sizeof text, h.GeneralText(kTextPlayerTurnFormat), name.c_str());
        int32_t ret;
        do {
            h.NormalDialogTimeOut(text, {1, 15000, -1, -1, 10, local, -1, 0, -1, -1, 0});
            ret = h.DialogReturn();
            if (ret == kDialogReturnTimeout) {
                if (h.IsIconic()) h.ShowWindowRestore();
                h.SetForegroundWindow();
                h.Sleep(500);
                sample = h.LoadPlaySample("SysMsg.wav");
            }
        } while (ret == kDialogReturnTimeout && !h.TurnDurationExpired());
        h.ClearMemSample(sample);
    }
}

// advManager::startLocalPlayerTurn GOG 0x419e00. Inlined here: advManager::forceNewHover GOG 0x419570 (the mouse
// position re-hovered for a local human), CTurnUpdateMsg's constructor.
// not ported (the host's or the dialog's): CTurnDuration::start GOG 0x557d90
// not ported (the host's or the dialog's): computeAdvNetControl GOG 0x41a660
// not ported (the host's or the dialog's): transmitRemoteData GOG 0x5545f0
void StartLocalPlayerTurn(NetGameState& s, NetGameHost& h) {
    // host: DoNewTurn - game::doNewTurn GOG 0x4cc7d0
    h.StartLocalPlayerTurnHook();
    if (s.playerDisabled[size_t(s.netLocalGamePos)]) h.ComputeAdvNetControl();
    if (s.IsLocalHumanRecord(s.currentPlayer)) {
        if (s.goSolo) {
            s.goSolo = 0;
            h.NormalDialogTimeOut(h.GeneralText(kTextPressEscToCancelSolo), {2, 2000, -1, -1, -1, 0, -1, 0, -1, -1, 0});
            if (h.DialogReturn() == kDialogReturnDecline) {
                s.Player(s.soloPos)[player_field::kIsHuman] = 1;
                s.Player(s.soloPos)[player_field::kIsLocal] = 1;
                s.goSolo = 0;
                s.mapVisibilityBit = Bit(s.soloPos);
            } else {
                s.goSolo = 1;
            }
        }
        h.CancelComputerScreen();
        s.thisNetGotAdventureControl = 1;
        s.playSounds = 0;
        const MsgPlayerPos msg{NetMsg(kRsTurnUpdate, sizeof(MsgPlayerPos)), GetLocalPlayerGamePos(s)};
        h.Transmit(&msg.h, kAll, false, true);
        h.TurnDurationStart();
        PopupPlayerTurnInfo(s, h);
        if (mod::HdPlus() && s.remoteOn) h.SaveTurnBegin();  // HD.TE at 0x419ea8 (the host leaves the hot seat out)
        s.playerTurn = GetLocalPlayerGamePos(s);
        s.weMoved = 1;
    }
    if ((s.day != 1 || (s.week == 1 && s.month == 1)) && s.remoteOn && s.IsLocalHumanRecord(s.currentPlayer)) {
        s.playSounds = 1;
        h.StartAiTheme();
        s.playSounds = 0;
        s.forceSwitchMusic = h.Time();
    }
    h.DoNewTurn();
    h.UpdateHeroLocators();
    h.UpdateTownLocators();
    h.UpdateResourceDisplay(true, true);
    if (s.IsLocalHumanRecord(s.currentPlayer)) {
        int32_t x = 0, y = 0;
        h.MouseCoords(x, y);
        s.lastHoverX = -1;
        h.ProcessHover(x, y);
    }
    s.playSounds = 1;
    if (s.isCheater && !s.lastCheaterState) {
        s.lastCheaterState = 1;
        std::snprintf(s.text, sizeof s.text, "%s\n", h.GeneralText(kTextCheatDetected));
        h.NormalDialog(s.text, kPlainDialog);
    }
    if (s.debugLevel > 0 && !s.lastDebugState) {
        s.lastDebugState = 1;
        std::snprintf(s.text, sizeof s.text, "%s\n", h.GeneralText(kTextDebugLevelDetected));
        h.NormalDialog(s.text, kPlainDialog);
    }
}

// advManager::loadRemote GOG 0x41a100.
// not ported (the host's): CTurnDuration::clear GOG 0x557d60, CHourGlass's constructor GOG 0x557f80
// not ported (the host's): CHourGlass's destructor GOG 0x557fc0, game::loadGame GOG 0x4bf330
// not ported (the host's): game::saveGame GOG 0x4beea0
void LoadRemote(NetGameState& s, NetGameHost& h, uint8_t makeOrig) {
    h.TurnDurationClear();
    h.HourGlassStart();
    const int32_t monthType = s.monthType, monthTypeExtra = s.monthTypeExtra, weekType = s.weekType,
                  weekTypeExtra = s.weekTypeExtra;
    h.LoadGame(s.rcFile, 0, 1);
    if (makeOrig) h.SaveGame("orig.dat");
    s.monthType = monthType;
    s.monthTypeExtra = monthTypeExtra;
    s.weekType = weekType;
    s.weekTypeExtra = weekTypeExtra;
    h.HourGlassStop();
    StartLocalPlayerTurn(s, h);
    h.HourGlassStop();  // the hourglass's destructor: stop leaves the thread flag armed, so it stops again
}

void InitWaitForReadyPlayers(const NetGameState& s, WaitForReadyPlayers& w) {
    w.playerReady.fill(0);
    w.playerReady[size_t(s.localGamePos)] = 1;
    w.startTime = 0;
    w.lastMsg = 0;
}

// CWaitForReadyPlayersDlg::allPlayersReady (inlined): every human seat ready.
bool AllPlayersReady(const NetGameState& s, const WaitForReadyPlayers& w) {
    for (int i = 0; i < kNumPlayers; ++i)
        if (s.IsHuman(i) && !w.playerReady[size_t(i)]) return false;
    return true;
}

// CWaitForReadyPlayersDlg's layout: m_startTime +0x78, m_lastMsg +0x7c, the pause handler +0x80, m_playerReady +0x90.
constexpr int32_t kReadyToStartTime = 0x90 - 0x78, kReadyToHandler = 0x90 - 0x80;

// CWaitForReadyPlayersDlg::handleMessage GOG 0x555190. Inlined here: onPlayerDrop (remote.cpp:1813),
// CMessageKill::~CMessageKill GOG 0x474680 (the message destroyed on every exit), CReadyToPlayMsg's constructor.
// not ported (the dialog's): CAnimatedDlg::tickAnimation GOG 0x554e10, CTextDialog::exitDialog GOG 0x490b20
// not ported (the host's): CDPlayHeroes::transmitRemoteData GOG 0x553220 (the host's Transmit)
// host: ReceiveChat - game::getPlayerName GOG 0x4ceb60 (receiveChat, inlined by GOG: the "%s: %s" chat line)
int32_t WaitForReadyPlayersHandle(NetGameState& s, NetGameHost& h, WaitForReadyPlayers& w) {
    if (!mod::WaitsStill(h.Time() - w.lastMsg, 1001)) {
        if (!h.IsHost()) {
            const NetMsg ready(kRsReadyToPlay, sizeof(NetMsg));
            h.Transmit(&ready, kAll, false, true);
            w.lastMsg = h.Time();
        }
    }
    if (!mod::WaitsStill(h.Time() - w.startTime, 3000)) {
        NetMsg* msg = h.GetRemoteData();
        if (msg) {
            int32_t result = 0;
            switch (msg->subType) {
            case kRsPlayerDropped: {
                const int32_t pos = GetGamePosFromDpid(s, msg->dpidFrom);
                if (pos != -1) ClearNetInfo(s, h, pos);
                result = AllPlayersReady(s, w) ? 1 : 0;
                break;
            }
            case kRsSetAsHost:
                h.ChatSystemMsg(Format(h.GeneralText(kTextLocalPlayerIsHost)));
                break;
            case kRsSessionLost:
                h.NormalDialog(h.GeneralText(kTextSessionDestroyed), kPlainDialog);
                h.ShutDown();
                break;
            case kRsReadyToPlay: {
                const int32_t from = msg->from;  // m_playerReady[from] = 1 (+0x90), unchecked
                if (from >= 0 && from < kNumPlayers) {
                    w.playerReady[size_t(from)] = 1;
                } else if (from >= -kReadyToStartTime && from < -kReadyToHandler) {  // m_startTime / m_lastMsg
                    const int32_t at = from + kReadyToStartTime;
                    constexpr int32_t kFieldBytes = int32_t(sizeof(uint32_t)), kByteBits = 8;
                    constexpr uint32_t kByteMask = 0xffu;
                    uint32_t& field = at < kFieldBytes ? w.startTime : w.lastMsg;
                    const int shift = kByteBits * (at % kFieldBytes);
                    field = (field & ~(kByteMask << shift)) | (1u << shift);
                } else {
                    w.strayReadyFrom = from;
                }
                if (AllPlayersReady(s, w) && h.IsHost()) result = 1;
                break;
            }
            case kRsAllReadyToPlay:
                result = 1;
                break;
            case kRsChat:
                h.ReceiveChat(reinterpret_cast<const char*>(msg) + 0x14, msg->from);
                break;
            default:
                break;
            }
            DestroyMsg(msg);
            return result;
        }
    }
    return 0;
}

// CLevelPickWaitDlg::handleMessage GOG 0x556c20. Inlined here: onHeroLevelUpdate (remote.cpp:2567: the 28 secondary
// skill levels, the four primary skills and the skill count copied into the hero; hero::setPrimarySkills),
// onPlayerDrop (remote.cpp:2546), handleNewHost, CMessageKill's destructor.
// not ported (the host's or the dialog's): CDPlayHeroes::transmitRemoteData GOG 0x553220
// not ported (the host's or the dialog's): CAnimatedDlg::tickAnimation GOG 0x554e10
// not ported (the host's or the dialog's): CTextDialog::exitDialog GOG 0x490b20
// not ported (the host's or the dialog's): CNetMsg::CNetMsg GOG 0x4f2930
int32_t LevelPickWaitHandle(NetGameState& s, NetGameHost& h, LevelPickWait& w) {
    NetMsg* msg = h.GetRemoteData();
    if (!msg) return 0;
    int32_t result = 0;
    switch (msg->subType) {
    case kRsHeroLevelUpdate: {
        // CHeroLevelUpdateMsg: the hero +0x14, the skill levels +0x18 (28), the primary skills +0x34 (4), the count +0x38.
        const int32_t heroId = I32(msg, 0x14);
        // getHero(id): only -1 is NULL; any other id indexes m_heroes unchecked (GF-NET-12: an id outside 0..155 writes
        // into the game object around the hero array, not modelled - the host gives no record and the copy is skipped;
        // docs/findings.md).
        uint8_t* hero = heroId != -1 ? h.HeroRecord(heroId) : nullptr;
        if (hero) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(msg);
            std::memcpy(hero + 0xc9, p + 0x18, 28);   // hero::m_skillLevel
            std::memcpy(hero + 0x476, p + 0x34, 4);   // hero::m_stats
            std::memcpy(hero + 0x101, p + 0x38, 4);   // hero::m_skillCount
        }
        result = 1;
        break;
    }
    case kRsPlayerDropped: {
        const int32_t pos = GetGamePosFromDpid(s, msg->dpidFrom);
        if (pos == w.fromWho) {
            w.playerDropped = 1;
            HandlePlayerDrop(s, h, msg->dpidFrom);
            result = 1;
        } else {
            HandlePlayerDrop(s, h, msg->dpidFrom);
        }
        break;
    }
    case kRsSetAsHost:
        HandleNewHost(s, h);
        break;
    case kRsSessionLost:
        h.NormalDialog(h.GeneralText(kTextSessionDestroyed), kPlainDialog);
        h.ShutDown();
        break;
    case kRsChat:
        h.ReceiveChat(reinterpret_cast<const char*>(msg) + 0x14, msg->from);
        break;
    default:
        break;
    }
    DestroyMsg(msg);
    return result;
}

// CWaitForRemoteBattleDlg::handleMessage GOG 0x5570f0. Inlined here: onPlayerDrop (remote.cpp:2660), the
// CMessageKill that spares the combat-init message: the original never frees that one (read into the dialog's
// CCombatInitMsg and dropped); the port frees it after the read.
// not ported (the host's or the dialog's): CAnimatedDlg::tickAnimation GOG 0x554e10
// not ported (the host's or the dialog's): CTextDialog::exitDialog GOG 0x490b20
// not ported (the host's or the dialog's): t_complex_net_message::readMessage GOG 0x512e00
// host: ReceiveChat - game::getPlayerName GOG 0x4ceb60 (receiveChat, inlined by GOG: the "%s: %s" chat line)
int32_t RemoteBattleWaitHandle(NetGameState& s, NetGameHost& h, RemoteBattleWait& w) {
    NetMsg* msg = h.GetRemoteData();
    if (!msg) return 0;
    const bool kill = msg->subType != kRsCombatInit;
    int32_t result = 0;
    switch (msg->subType) {
    case kRsPlayerDropped: {
        const int32_t pos = GetGamePosFromDpid(s, msg->dpidFrom);
        HandlePlayerDrop(s, h, msg->dpidFrom);
        if (pos == w.playerPos) result = 1;
        break;
    }
    case kRsSetAsHost:
        h.ChatSystemMsg(Format(h.GeneralText(kTextLocalPlayerIsHost)));
        break;
    case kRsSessionLost:
        h.NormalDialog(h.GeneralText(kTextSessionDestroyed), kPlainDialog);
        h.ShutDown();
        break;
    case kRsCombatInit:
        h.ReadCombatInit(msg);
        w.combatInitMsgReceived = 1;
        result = 1;
        break;
    case kRsChat:
        h.ReceiveChat(reinterpret_cast<const char*>(msg) + 0x14, msg->from);
        break;
    default:
        break;
    }
    (void)kill;
    DestroyMsg(msg);
    return result;
}

}  // namespace h3::net

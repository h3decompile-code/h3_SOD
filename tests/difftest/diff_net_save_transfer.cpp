// The save game's transfer (h3/net/save_transfer: game::transmitSaveGame / receiveSaveGame) against the image over
// one script: a virtual file system (the save game::saveGame writes, data\orig.dat, the diff's gzip file - its
// contents kept raw on both sides), the other players' messages (the receivers' requests, acknowledgements,
// confirmations, drops, chat; the sender's blocks, out of order, lost or repeated, and the end message), a clock with
// jumps past the 30-second timeout and the retry prompts' answers. Every callee of the two functions is trapped on the
// image's side and logged in the same words as our host's calls; the messages sent are compared byte for byte (the
// init message's two padding bytes are stack garbage). Compared too: the return, the players' records, the globals.
#include <cstdio>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hero_stand.h"
#include "difftest/net_stub_host.h"
#include "h3/net/save_diff.h"
#include "h3/net/save_transfer.h"
#include "test.h"

using namespace h3::net;
using calltrap::Call;
using calltrap::Conv;

namespace {
namespace st {  // GOG addresses
constexpr uint32_t kTransmit = 0x4cafd0, kReceive = 0x4cbd40;
constexpr uint32_t kGameTime = 0x4f82e0, kPauseCtor = 0x557e30, kPauseDtor = 0x557ee0, kTrim = 0x41a1e0,
                   kSwitchMusic = 0x59a1e0, kBvMessage = 0x416210, kOverrideBv = 0x415d60, kUpdBv = 0x415de0,
                   kCompleteDraw = 0x40f870, kUpdateScreen = 0x40f270, kSaveGame = 0x4beea0, kNextPlayer = 0x4c6fe0;
constexpr uint32_t kFileCtor = 0x5ffb20, kFileDtor = 0x5ffb40, kFileClose = 0x5ffb70, kFileDelete = 0x5ffb90,
                   kFileOpen = 0x5ffbc0, kFileRead = 0x5ffc80, kFileWrite = 0x5ffc50, kFileLength = 0x5ffd90;
constexpr uint32_t kGzCtor = 0x4d6c50, kGzDtor = 0x4d6d60, kGzWrite = 0x4d6da0, kGzRead = 0x4d6d80;
constexpr uint32_t kFileSize = 0x50c5a0, kFileError = 0x4f3a60, kShutDown = 0x4f3690;
constexpr uint32_t kCrtOpen = 0x619b7d, kCrtClose = 0x619a9d, kCrtRead = 0x620d01, kCrtWrite = 0x62017f;
constexpr uint32_t kSmackCtor = 0x557410, kSmackDtor = 0x557430, kSmackSetup = 0x557460, kSmackStart = 0x557480,
                   kSmackPct = 0x5574b0, kSmackStop = 0x5575e0, kSmackSave = 0x557600, kSmackRestore = 0x5576b0;
constexpr uint32_t kDlgCtor = 0x557720, kDlgSetup = 0x490820, kDlgOpen = 0x5feae0, kDlgClose = 0x5fec60,
                   kDialogBoxDtor = 0x48fe90;
constexpr uint32_t kPollSound = 0x4ed490, kCheckDoMain = 0x5242d0, kGetRemoteData = 0x554400,
                   kTransmitData = 0x5545f0, kTransmitDpid = 0x554560, kNormalDialog = 0x4f6570,
                   kHandlePlayerDrop = 0x556430, kDPlayHandleDrop = 0x553580, kRemoteCleanup = 0x5544b0,
                   kReceiveChat = 0x554a20, kSystemMsg = 0x553aa0;
// Globals.
constexpr uint32_t kAdvManager = 0x699268, kSoundManager = 0x6993c4, kWindowManager = 0x699280, kDPlay = 0x69d808;
constexpr uint32_t kGeneralText = 0x6a5d5c, kConfig = 0x698758, kMpProtocol = 0x6989f0, kLobbyLaunched = 0x69d80c,
                   kPlayerDrop = 0x69d80d, kLocalGamePos = 0x699554, kNetLocalGamePos = 0x69cca8;
constexpr uint32_t kMonthType = 0x698834, kMonthTypeExtra = 0x697748, kWeekType = 0x697750, kWeekTypeExtra = 0x6983fc;
constexpr uint32_t kGamePlayers = 0x20ad0, kPlayerSize = 0x168, kPlayerDisabled = 0x1f636;
}  // namespace st

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
std::string Hash(const uint8_t* p, size_t n, const std::vector<size_t>& skip = {}) {
    uint32_t h = 2166136261u;
    for (size_t k = 0; k < n; ++k) {
        bool s = false;
        for (size_t q : skip) s = s || q == k;
        h = (h ^ (s ? 0u : p[k])) * 16777619u;
    }
    char b[16];
    std::snprintf(b, sizeof b, "%08x", h);
    return b;
}
std::string MsgLine(const char* what, const NetMsg* m, int64_t to, int a, int b) {
    std::vector<size_t> skip;
    if (m->subType == kRsGameTransmitInit) skip = {0x22, 0x23};
    return std::string(what) + " " + N(m->subType) + " size " + N(m->size) + " to " + N(to) + " " + N(a) + N(b) + " " +
           Hash(reinterpret_cast<const uint8_t*>(m), m->size, skip);
}

// One side's world: the files, the script's queues, the log.
struct Side {
    std::map<std::string, std::vector<uint8_t>> files;
    std::string openFile;
    int openMode = 0;
    bool gzWriting = false;
    std::string gzName;
    std::deque<std::vector<uint8_t>> messages;  // empty: no message this poll
    std::deque<uint32_t> clockSteps;
    std::deque<int32_t> answers;
    uint32_t clock = 0;
    int32_t dialogReturn = 0;
    std::vector<std::string> log;
    std::vector<uint8_t> save;  // what saveGame writes
    bool failGz = false;        // GF-NETSTUB-12: TGzFile's open fails (TOpenFailure)
    std::map<int32_t, std::string> handles;
    int32_t nextHandle = 3;
    uint32_t Time() {
        const uint32_t step = clockSteps.empty() ? 7u : clockSteps.front();
        if (!clockSteps.empty()) clockSteps.pop_front();
        clock += step;
        return clock;
    }
    std::vector<uint8_t> NextMessage() {
        if (messages.empty()) return {};
        std::vector<uint8_t> m = std::move(messages.front());
        messages.pop_front();
        return m;
    }
};
std::string Key(const char* name) {
    std::string k = name ? name : "";
    for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (k.rfind(".\\data\\", 0) == 0) k = "data\\" + k.substr(7);
    if (k.find('\\') == std::string::npos) k = "data\\" + k;
    return k;
}
Side* g_ref = nullptr;
Side* g_my = nullptr;

class Host : public nettest::StubNetGameHost, public SaveTransferHost {
public:
    Side& s;
    std::vector<std::string> texts;
    explicit Host(Side& side) : s(side) { texts.reserve(64); }
    std::map<uint32_t, uint8_t> gameWrites;  // WriteGameBytes: game offset -> byte
    bool WriteGameBytes(uint32_t offset, const uint8_t* bytes, size_t n) override {
        for (size_t k = 0; k < n; ++k) gameWrites[offset + uint32_t(k)] = bytes[k];
        return true;
    }
    void L(const std::string& l) {
        s.log.push_back(l);
        if (std::getenv("H3_TRACE")) std::fprintf(stderr, "    %s: %s\n", &s == g_ref ? "ref" : "my", l.c_str());
    }
    // NetGameHost.
    const char* GeneralText(int id) override {
        texts.push_back("text " + N(id));
        return texts.back().c_str();
    }
    uint32_t Time() override { return s.Time(); }
    void ShutDown() override { L("shut_down"); }
    int32_t Transmit(const NetMsg* m, int32_t toWho, bool c, bool g) override {
        L(MsgLine("transmit", m, toWho, c, g));
        return 1;
    }
    int32_t TransmitDpid(const NetMsg* m, uint32_t dpid, bool c, bool g) override {
        L(MsgLine("transmit_dpid", m, dpid, c, g));
        return 1;
    }
    NetMsg* GetRemoteData() override {
        std::vector<uint8_t> m = s.NextMessage();
        if (m.empty()) return nullptr;
        char* p = new char[m.size()];
        std::memcpy(p, m.data(), m.size());
        return reinterpret_cast<NetMsg*>(p);
    }
    void NormalDialog(const char* text, const std::array<int32_t, 11>& a) override {
        std::string l = std::string("dialog ") + text;
        for (int32_t v : a) l += " " + N(v);
        L(l);
        s.dialogReturn = s.answers.empty() ? 0x7806 : s.answers.front();
        if (!s.answers.empty()) s.answers.pop_front();
    }
    int32_t DialogReturn() override { return s.dialogReturn; }
    void ReceiveChat(const char* text, int32_t from) override { L(std::string("chat ") + text + " " + N(from)); }
    void ChatSystemMsg(const std::string& text) override { L("system " + text); }
    // SaveTransferHost.
    void PauseBegin() override { L("pause"); }
    void PauseEnd() override { L("~pause"); }
    void TrimLoopingSounds(int32_t m) override { L("trim " + N(m)); }
    void SwitchAmbientMusic(int32_t id) override { L("music " + N(id) + " sounds " + N(state ? state->playSounds : 0)); }
    const NetGameState* state = nullptr;
    int32_t AdvStatus() override { return advStatus; }
    void BvMessage(const char* t) override { L(std::string("bv ") + t); }
    void OverrideBottomView(int32_t v, int32_t t) override { L("override_bv " + N(v) + " " + N(t)); }
    void UpdBottomView(bool a, bool b, bool c) override { L("upd_bv " + N(a) + N(b) + N(c)); }
    void CompleteDraw(bool f) override { L("complete_draw " + N(f)); }
    void UpdateScreen(int32_t a, int32_t b) override { L("update_screen " + N(a) + " " + N(b)); }
    bool SaveGame(const char* file, bool a, bool b, bool c, bool d) override {
        L(std::string("save ") + file + " " + N(a) + N(b) + N(c) + N(d));
        s.files[Key(file)] = s.save;
        return true;
    }
    void NextPlayer() override { L("next_player"); }
    bool FileOpen(const char* name, int32_t mode) override {
        L(std::string("open ") + name + " " + N(mode));
        s.openFile = Key(name);
        s.openMode = mode;
        if (mode == int32_t(0x80000000u)) return s.files.count(s.openFile) != 0;
        s.files[s.openFile].clear();
        return true;
    }
    uint32_t FileLength() override {
        auto it = s.files.find(s.openFile);
        return it == s.files.end() ? 0u : uint32_t(it->second.size());
    }
    uint32_t FileRead(uint8_t* d, uint32_t n) override {
        auto it = s.files.find(s.openFile);
        if (it == s.files.end()) return 0;
        const uint32_t k = n < it->second.size() ? n : uint32_t(it->second.size());
        std::memcpy(d, it->second.data(), k);
        return k;
    }
    uint32_t FileWrite(const uint8_t* d, uint32_t n) override {
        s.files[s.openFile].assign(d, d + n);
        L("write " + N(n) + " " + Hash(d, n));
        return n;
    }
    void FileClose() override { L("close"); }
    void FileDelete(const char* name) override {
        L(std::string("delete ") + name);
        s.files.erase(Key(name));
    }
    bool GzOpen(const char* name, const char* mode) override {
        L(std::string("gz ") + name + " " + mode);
        if (s.failGz) return false;
        s.gzName = Key(name);
        if (mode[0] == 'w') s.files[s.gzName].clear();
        return true;
    }
    int32_t GzWrite(const uint8_t* d, int32_t n) override {
        s.files[s.gzName].assign(d, d + n);
        L("gz_write " + N(n));
        return n;
    }
    int32_t GzRead(uint8_t* d, int32_t n) override {
        const std::vector<uint8_t>& f = s.files[s.gzName];
        const int32_t k = n < int32_t(f.size()) ? n : int32_t(f.size());
        std::memcpy(d, f.data(), size_t(k));
        L("gz_read " + N(n));
        return k;
    }
    void GzClose() override { L("~gz"); }
    int32_t FileSize(const char* name) override {
        auto it = s.files.find(Key(name));
        L(std::string("file_size ") + name);
        return it == s.files.end() ? -1 : int32_t(it->second.size());
    }
    int32_t CrtOpen(const char* name, int32_t flags, int32_t mode) override {
        L(std::string("crt_open ") + name + " " + N(flags) + (flags & 0x100 ? " " + N(mode) : std::string()));
        if (!(flags & 0x100) && !s.files.count(Key(name))) return -1;
        if (flags & 0x100) s.files[Key(name)].clear();
        s.handles[s.nextHandle] = Key(name);
        return s.nextHandle++;
    }
    int32_t CrtRead(int32_t hd, uint8_t* d, int32_t n) override {
        L("crt_read " + N(n));
        const std::vector<uint8_t>& f = s.files[s.handles[hd]];
        const int32_t k = n < int32_t(f.size()) ? n : int32_t(f.size());
        std::memcpy(d, f.data(), size_t(k));
        return k;
    }
    int32_t CrtWrite(int32_t hd, const uint8_t* d, int32_t n) override {
        L("crt_write " + N(n) + " " + Hash(d, size_t(n)));
        if (s.handles.count(hd)) s.files[s.handles[hd]].assign(d, d + n);
        return n;
    }
    void CrtClose(int32_t) override { L("crt_close"); }
    void FileError(const char* name) override { L(std::string("file_error ") + name); }
    void SmackCtor() override { L("smack"); }
    void DialogCtor(uint8_t sending) override { L("dlg " + N(sending)); }
    void SmackSetup(int w, int x, int y, uint8_t snd, uint8_t t) override {
        L("smack_setup " + N(w) + " " + N(x) + " " + N(y) + " " + N(snd) + " " + N(t));
    }
    void SmackSaveScreen(int w) override { L("smack_save " + N(w)); }
    void DialogSetup() override { L("dlg_setup"); }
    void DialogOpen() override { L("dlg_open"); }
    void DialogClose() override { L("dlg_close"); }
    void SmackStart(int w) override { L("smack_start " + N(w)); }
    void SmackSetPercentage(int w, float p) override {
        char b[32];
        std::snprintf(b, sizeof b, "%a", double(p));
        L("smack_pct " + N(w) + " " + b);
    }
    void SmackStop(int w) override { L("smack_stop " + N(w)); }
    void SmackRestoreScreen(int w) override { L("smack_restore " + N(w)); }
    void DialogDtor() override { L("~dlg"); }
    void SmackDtor() override { L("~smack"); }
    void PollSound() override { L("poll"); }
    void CheckDoMain() override { L("check_do_main"); }
    void DestroyPlayer(uint32_t d) override { L("destroy_player " + N(d)); }
    void HandlePlayerDrop(uint32_t d) override { L("player_drop " + N(d)); }
    void DPlayHandlePlayerDrop(uint32_t d) override { L("dplay_player_drop " + N(d)); }
    void RemoteCleanup() override { L("remote_cleanup"); }
    int32_t advStatus = 0;
};

}  // namespace

TEST(Diff_NetSaveTransfer) {
    herotest::HeroStand hs;
    if (!hs.ok) SKIP("no game data");
    uint8_t* game = hs.g;
    Side ref, mine;
    g_ref = &ref;
    g_my = &mine;
    Host refHost(ref);  // the image's log lines are built with the same functions
    calltrap::Traps t;
    const auto L = [](const std::string& l) {
        g_ref->log.push_back(l);
        if (std::getenv("H3_TRACE")) std::fprintf(stderr, "    ref: %s\n", l.c_str());
    };
    // The fake managers.
    alignas(4) static uint8_t adv[0x400], sound[0x200], wm[0x100], dplay[0x200];
    alignas(4) static uint32_t dplayVtable[64];
    std::memset(adv, 0, sizeof adv), std::memset(sound, 0, sizeof sound), std::memset(wm, 0, sizeof wm),
        std::memset(dplay, 0, sizeof dplay);
    for (int k = 0; k < 64; ++k)
        dplayVtable[k] = uint32_t(uintptr_t(t.Thunk(1, Conv::Callee, [k](const Call& c) {
            g_ref->log.push_back(k == 8 ? "destroy_player " + N(c.A(0)) : "dplay slot " + N(k));
            return 0u;
        })));
    herotest::Put32(dplay, uint32_t(uintptr_t(dplayVtable)));
    std::vector<std::pair<uint32_t, uint32_t>> saved;
    for (uint32_t a : {st::kAdvManager, st::kSoundManager, st::kWindowManager, st::kDPlay, st::kGeneralText,
                       st::kMpProtocol, st::kLocalGamePos, st::kNetLocalGamePos, st::kMonthType, st::kMonthTypeExtra,
                       st::kWeekType, st::kWeekTypeExtra, st::kLobbyLaunched})
        saved.push_back({a, At<uint32_t>(a)});
    At<uint32_t>(st::kAdvManager) = uint32_t(uintptr_t(adv));
    At<uint32_t>(st::kSoundManager) = uint32_t(uintptr_t(sound));
    At<uint32_t>(st::kWindowManager) = uint32_t(uintptr_t(wm));
    At<uint32_t>(st::kDPlay) = uint32_t(uintptr_t(dplay));
    std::vector<std::string> lines;
    for (int i = 0; i < 500; ++i) lines.push_back("text " + N(i));
    std::vector<const char*> linePtrs;
    for (const auto& l : lines) linePtrs.push_back(l.c_str());
    alignas(4) static uint8_t fakeText[0x40];
    herotest::Put32(fakeText + 0x20, uint32_t(uintptr_t(linePtrs.data())));
    At<uint32_t>(st::kGeneralText) = uint32_t(uintptr_t(fakeText));
    uint8_t* config = reinterpret_cast<uint8_t*>(uintptr_t(st::kConfig));
    char savedSc[13], savedRc[13];
    std::memcpy(savedSc, config + 0xb2, 13);
    std::memcpy(savedRc, config + 0x98, 13);

    // The traps: each logs as our host does.
    t.Add(st::kGameTime, 0, Conv::Cdecl, [](const Call&) { return g_ref->Time(); });
    t.Add(st::kPauseCtor, 0, Conv::Callee, [L](const Call&) { L("pause"); return 0u; });
    t.Add(st::kPauseDtor, 0, Conv::Callee, [L](const Call&) { L("~pause"); return 0u; });
    t.Add(st::kTrim, 1, Conv::Callee, [L](const Call& c) { L("trim " + N(c.I(0))); return 0u; });
    t.Add(st::kSwitchMusic, 1, Conv::Callee, [L](const Call& c) {
        L("music " + N(c.I(0)) + " sounds " + N(int32_t(herotest::U32At(sound + 0x84))));
        return 0u;
    });
    t.Add(st::kBvMessage, 1, Conv::Callee, [L](const Call& c) {
        L(std::string("bv ") + reinterpret_cast<const char*>(uintptr_t(c.A(0))));
        return 0u;
    });
    t.Add(st::kOverrideBv, 2, Conv::Callee, [L](const Call& c) { L("override_bv " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(st::kUpdBv, 3, Conv::Callee, [L](const Call& c) {
        L("upd_bv " + N(c.A(0) & 0xff) + N(c.A(1) & 0xff) + N(c.A(2) & 0xff));
        return 0u;
    });
    t.Add(st::kCompleteDraw, 1, Conv::Callee, [L](const Call& c) { L("complete_draw " + N(c.A(0) & 0xff)); return 0u; });
    t.Add(st::kUpdateScreen, 2, Conv::Callee, [L](const Call& c) { L("update_screen " + N(c.I(0)) + " " + N(c.I(1))); return 0u; });
    t.Add(st::kSaveGame, 5, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.SaveGame(reinterpret_cast<const char*>(uintptr_t(c.A(0))), c.A(1) & 0xff, c.A(2) & 0xff,
                                         c.A(3) & 0xff, c.A(4) & 0xff));
    });
    t.Add(st::kNextPlayer, 0, Conv::Callee, [L](const Call&) { L("next_player"); return 0u; });
    t.Add(st::kFileCtor, 0, Conv::Callee, [](const Call& c) { return c.ecx; });
    t.Add(st::kFileDtor, 0, Conv::Callee, [](const Call&) { return 0u; });
    t.Add(st::kFileOpen, 2, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.FileOpen(reinterpret_cast<const char*>(uintptr_t(c.A(0))), c.I(1)));
    });
    t.Add(st::kFileLength, 0, Conv::Callee, [&refHost](const Call&) { return refHost.FileLength(); });
    t.Add(st::kFileRead, 2, Conv::Callee, [&refHost](const Call& c) {
        return refHost.FileRead(reinterpret_cast<uint8_t*>(uintptr_t(c.A(0))), c.A(1));
    });
    t.Add(st::kFileWrite, 2, Conv::Callee, [&refHost](const Call& c) {
        return refHost.FileWrite(reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0))), c.A(1));
    });
    t.Add(st::kFileClose, 0, Conv::Callee, [&refHost](const Call&) { refHost.FileClose(); return 1u; });
    t.Add(st::kFileDelete, 0, Conv::Callee, [&refHost](const Call& c) {
        refHost.FileDelete(reinterpret_cast<const char*>(uintptr_t(c.ecx)));
        return 1u;
    });
    t.Add(st::kGzCtor, 2, Conv::Callee, [&refHost](const Call& c) {
        refHost.GzOpen(reinterpret_cast<const char*>(uintptr_t(c.A(0))), reinterpret_cast<const char*>(uintptr_t(c.A(1))));
        return c.ecx;
    });
    t.Add(st::kGzWrite, 2, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.GzWrite(reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0))), c.I(1)));
    });
    t.Add(st::kGzRead, 2, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.GzRead(reinterpret_cast<uint8_t*>(uintptr_t(c.A(0))), c.I(1)));
    });
    t.Add(st::kGzDtor, 0, Conv::Callee, [&refHost](const Call&) { refHost.GzClose(); return 0u; });
    t.Add(st::kFileSize, 0, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.FileSize(reinterpret_cast<const char*>(uintptr_t(c.ecx))));
    });
    t.Add(st::kFileError, 0, Conv::Callee, [&refHost](const Call& c) {
        refHost.FileError(reinterpret_cast<const char*>(uintptr_t(c.ecx)));
        return 0u;
    });
    t.Add(st::kShutDown, 0, Conv::Callee, [L](const Call&) { L("shut_down"); return 0u; });
    t.Add(st::kCrtOpen, 0, Conv::Cdecl, [&refHost](const Call& c) {
        return uint32_t(refHost.CrtOpen(reinterpret_cast<const char*>(uintptr_t(c.A(0))), c.I(1), c.I(2)));
    });
    t.Add(st::kCrtRead, 0, Conv::Cdecl, [&refHost](const Call& c) {
        return uint32_t(refHost.CrtRead(c.I(0), reinterpret_cast<uint8_t*>(uintptr_t(c.A(1))), c.I(2)));
    });
    t.Add(st::kCrtWrite, 0, Conv::Cdecl, [&refHost](const Call& c) {
        return uint32_t(refHost.CrtWrite(c.I(0), reinterpret_cast<const uint8_t*>(uintptr_t(c.A(1))), c.I(2)));
    });
    t.Add(st::kCrtClose, 0, Conv::Cdecl, [&refHost](const Call& c) { refHost.CrtClose(c.I(0)); return 0u; });
    // The transfer's view: which smack by its object (the stand-alone one is constructed first).
    static uint32_t smackThis = 0, dlgThis = 0;
    const auto which = [](uint32_t self) { return self == smackThis ? 0 : self == dlgThis + 0x58 ? 1 : 9; };
    t.Add(st::kSmackCtor, 0, Conv::Callee, [L](const Call& c) { smackThis = c.ecx; L("smack"); return c.ecx; });
    t.Add(st::kDlgCtor, 1, Conv::Callee, [L](const Call& c) { dlgThis = c.ecx; L("dlg " + N(c.A(0) & 0xff)); return c.ecx; });
    t.Add(st::kSmackSetup, 4, Conv::Callee, [&refHost, which](const Call& c) {
        refHost.SmackSetup(which(c.ecx), c.I(0), c.I(1), uint8_t(c.A(2)), uint8_t(c.A(3)));
        return 0u;
    });
    t.Add(st::kSmackSave, 0, Conv::Callee, [&refHost, which](const Call& c) { refHost.SmackSaveScreen(which(c.ecx)); return 0u; });
    t.Add(st::kDlgSetup, 2, Conv::Callee, [L](const Call&) { L("dlg_setup"); return 1u; });
    t.Add(st::kDlgOpen, 2, Conv::Callee, [L](const Call&) { L("dlg_open"); return 0u; });
    t.Add(st::kDlgClose, 1, Conv::Callee, [L](const Call&) { L("dlg_close"); return 0u; });
    t.Add(st::kSmackStart, 0, Conv::Callee, [&refHost, which](const Call& c) { refHost.SmackStart(which(c.ecx)); return 0u; });
    t.Add(st::kSmackPct, 1, Conv::Callee, [&refHost, which](const Call& c) {
        refHost.SmackSetPercentage(which(c.ecx), c.F(0));
        return 0u;
    });
    t.Add(st::kSmackStop, 0, Conv::Callee, [&refHost, which](const Call& c) { refHost.SmackStop(which(c.ecx)); return 0u; });
    t.Add(st::kSmackRestore, 0, Conv::Callee, [&refHost, which](const Call& c) {
        refHost.SmackRestoreScreen(which(c.ecx));
        return 0u;
    });
    // ~CGameTransferDlg: its smack's destructor, then TDialogBox's; the stand-alone smack's destructor.
    t.Add(st::kSmackDtor, 0, Conv::Callee, [L](const Call& c) {
        if (c.ecx == smackThis) L("~smack");
        return 0u;
    });
    t.Add(st::kDialogBoxDtor, 0, Conv::Callee, [L](const Call&) { L("~dlg"); return 0u; });
    t.Add(st::kPollSound, 0, Conv::Cdecl, [L](const Call&) { L("poll"); return 0u; });
    t.Add(st::kCheckDoMain, 0, Conv::Callee, [L](const Call&) { L("check_do_main"); return 0u; });
    t.Add(st::kGetRemoteData, 0, Conv::Callee, [](const Call&) {
        std::vector<uint8_t> m = g_ref->NextMessage();
        if (m.empty()) return 0u;
        auto* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(herotest::hs::kNew, unsigned(m.size())));
        std::memcpy(p, m.data(), m.size());
        return uint32_t(uintptr_t(p));
    });
    t.Add(st::kTransmitData, 2, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.Transmit(reinterpret_cast<const NetMsg*>(uintptr_t(c.ecx)), int32_t(c.edx),
                                         c.A(0) & 0xff, c.A(1) & 0xff));
    });
    t.Add(st::kTransmitDpid, 2, Conv::Callee, [&refHost](const Call& c) {
        return uint32_t(refHost.TransmitDpid(reinterpret_cast<const NetMsg*>(uintptr_t(c.ecx)), c.edx, c.A(0) & 0xff,
                                             c.A(1) & 0xff));
    });
    t.Add(st::kNormalDialog, 10, Conv::Callee, [&refHost](const Call& c) {
        std::array<int32_t, 11> a{};
        a[0] = int32_t(c.edx);
        for (int i = 0; i < 10; ++i) a[size_t(i + 1)] = c.I(i);
        refHost.NormalDialog(reinterpret_cast<const char*>(uintptr_t(c.ecx)), a);
        herotest::Put32(wm + 0x38, uint32_t(g_ref->dialogReturn));
        return 0u;
    });
    t.Add(st::kHandlePlayerDrop, 0, Conv::Callee, [L](const Call& c) { L("player_drop " + N(c.ecx)); return 0u; });
    t.Add(st::kDPlayHandleDrop, 1, Conv::Callee, [L](const Call& c) { L("dplay_player_drop " + N(c.A(0))); return 0u; });
    t.Add(st::kRemoteCleanup, 0, Conv::Cdecl, [L](const Call&) { L("remote_cleanup"); return 0u; });
    t.Add(st::kReceiveChat, 0, Conv::Callee, [L](const Call& c) {
        L(std::string("chat ") + reinterpret_cast<const char*>(uintptr_t(c.ecx)) + " " + N(int32_t(c.edx)));
        return 0u;
    });
    t.Add(st::kSystemMsg, 0, Conv::Cdecl, [L](const Call& c) {
        L(std::string("system ") + reinterpret_cast<const char*>(uintptr_t(c.A(1))));
        return 0u;
    });

    NetGameState s;
    Host host(mine);
    host.state = &s;
    std::mt19937 r(0x4cafd0);
    int bad = 0, cases = 0, refused = 0, sends = 0, receives = 0, diffs = 0, failed = 0, record127 = 0, ladder = 0,
        zeroFaults = 0, shutDowns = 0;
    // GF-IO-17: a broadcast's drop clears m_players[127], game +0x2bd68 (hero 36's backpack).
    constexpr uint32_t kRecord127 = st::kGamePlayers + 127 * st::kPlayerSize;
    const std::vector<uint8_t> record127Saved(game + kRecord127, game + kRecord127 + st::kPlayerSize);
    // (its own generator: the cases' stream r stays the one the size ladder was verified with - drawn from r, the
    // shifted cases reached the image's CDiffFile::apply fault at GOG 0x490f60)
    std::mt19937 r127(0x2bd68);
    for (int c = 0; c < test::Cases(400) && bad < 8; ++c) {
        ref = Side{}, mine = Side{};
        host.gameWrites.clear();
        std::vector<uint8_t> past(game + kRecord127, game + kRecord127 + st::kPlayerSize);
        for (uint8_t& b : past) b = uint8_t(r127());
        std::memcpy(game + kRecord127, past.data(), past.size());
        const bool transmit = r() % 2 != 0;
        // The players and globals.
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = game + st::kGamePlayers + st::kPlayerSize * p;
            herotest::Put32(e + player_field::kDpid, uint32_t(100 + p));
            e[player_field::kIsHuman] = uint8_t(r() % 2);
            std::memcpy(s.Player(p), e, kPlayerRecordSize);
            game[st::kPlayerDisabled + p] = uint8_t(r() % 4 == 0);
            s.playerDisabled[size_t(p)] = int8_t(game[st::kPlayerDisabled + p]);
        }
        s.localGamePos = At<int32_t>(st::kLocalGamePos) = int32_t(r() % 8);
        s.netLocalGamePos = At<int32_t>(st::kNetLocalGamePos) = int32_t(r() % 8);
        s.mpNetProtocol = At<int32_t>(st::kMpProtocol) = int32_t(r() % 3);
        SaveTransferWorld w;
        w.lobbyLaunched = At<uint8_t>(st::kLobbyLaunched) = uint8_t(r() % 2);
        s.monthType = At<int32_t>(st::kMonthType) = int32_t(r() % 5);
        s.monthTypeExtra = At<int32_t>(st::kMonthTypeExtra) = int32_t(r() % 150);
        s.weekType = At<int32_t>(st::kWeekType) = int32_t(r() % 5);
        s.weekTypeExtra = At<int32_t>(st::kWeekTypeExtra) = int32_t(r() % 150);
        s.playerDrop = At<uint8_t>(st::kPlayerDrop) = uint8_t(r() % 2);
        s.playSounds = int32_t(r() % 3 == 0 ? 200 + r() % 50 : r() % 2);
        herotest::Put32(sound + 0x84, uint32_t(s.playSounds));
        s.currentTerrainMusic = int32_t(int8_t(r() % 3 == 0 ? -1 : int(r() % 10)));
        sound[0x80] = uint8_t(s.currentTerrainMusic);
        const int32_t status = r() % 2 ? 1 : 2;
        herotest::Put32(adv + 0x34, uint32_t(status));
        host.advStatus = refHost.advStatus = status;
        std::snprintf(s.scFile, sizeof s.scFile, "NETSC%u.GM1", unsigned(r() % 10));
        std::snprintf(s.rcFile, sizeof s.rcFile, "NETRC%u.GM1", unsigned(r() % 10));
        std::memcpy(config + 0xb2, s.scFile, 13);
        std::memcpy(config + 0x98, s.rcFile, 13);
        // The files and the save.
        // GF-NET-10: every fourth case a size of the ladder (0, 1, 0x1ff, the block's payload -1 / = / +1, two blocks,
        // a large save - 3 MB with H3_FULL); the rest 1..6000.
        static const size_t kLadder[] = {0,
                                         1,
                                         0x1ff,
                                         size_t(kTransmitPayload) - 1,
                                         size_t(kTransmitPayload),
                                         size_t(kTransmitPayload) + 1,
                                         2 * size_t(kTransmitPayload),
                                         2 * size_t(kTransmitPayload) + 1,
                                         0};
        size_t saveSize = size_t(Between(r, 1, 6000));
        bool large = false;
        if (c % 4 == 3) {
            const size_t k = size_t(c / 4) % (sizeof kLadder / sizeof kLadder[0]);
            // (the large save is sent only: the receive script's clock steps and messages are made for a few
            // blocks - over 3000 the image's CDiffFile::apply GOG 0x490f60 ran past its buffers and faulted)
            large = transmit && k + 1 == sizeof kLadder / sizeof kLadder[0];
            saveSize = large ? (test::Full() ? 3u << 20 : 96u << 10) : kLadder[k];
            ++ladder;
        }
        std::vector<uint8_t> save(saveSize);
        for (auto& b : save) b = uint8_t(r() % 7);
        std::vector<uint8_t> orig = save;
        for (int k = Between(r, 0, 30); k > 0 && !orig.empty(); --k) orig[r() % orig.size()] = uint8_t(r());
        if (r() % 3 == 0) orig.resize(size_t(Between(r, 1, 6000)), 3);
        const bool hasOrig = r() % 2 != 0;
        for (Side* sd : {&ref, &mine}) {
            sd->save = save;
            if (hasOrig) sd->files["data\\orig.dat"] = orig;
        }
        const uint32_t clock0 = uint32_t(r());
        ref.clock = mine.clock = clock0;
        // The script.
        std::deque<std::vector<uint8_t>> msgs;
        std::deque<uint32_t> steps;
        std::deque<int32_t> answers;
        auto header = [&](int32_t type, uint32_t size) {
            std::vector<uint8_t> m(size, 0);
            const NetMsg h(type, size);
            std::memcpy(m.data(), &h, sizeof h);
            herotest::Put32(m.data(), uint32_t(r() % 8));                    // from
            herotest::Put32(m.data() + 4, uint32_t(r() % 3 ? 100 + r() % 8 : r() % 4));  // dpidFrom
            return m;
        };
        const int32_t toWho = r() % 3 == 0 ? 0x7f : int32_t(r() % 8);
        const bool inGame = r() % 2 != 0;
        int32_t fileSize = 0, fromWho = 0;
        uint8_t isDiff = 0;
        if (transmit) {
            for (int k = Between(r, 0, 12); k > 0; --k) {
                const int kind = int(r() % 8);
                if (kind <= 1) {
                    msgs.push_back({});
                } else if (kind == 2) {
                    std::vector<uint8_t> m = header(kRsGameTransmitReq, 0x18);
                    // a block past the save: the image copies from outside it (the port refuses)
                    herotest::Put32(m.data() + 0x14, uint32_t(inGame && hasOrig ? 0 : Between(r, 0, int(save.size()) / 996)));
                    msgs.push_back(m);
                } else if (kind == 3) {
                    msgs.push_back(header(kRsGameTransmitAck, 0x14));
                } else if (kind == 4) {
                    msgs.push_back(header(kRsPlayerDropped, 0x14));
                } else if (kind == 5) {
                    std::vector<uint8_t> m = header(kRsChat, 0x14 + 24);
                    std::snprintf(reinterpret_cast<char*>(m.data() + 0x14), 24, "chat %u", unsigned(r() % 100));
                    msgs.push_back(m);
                } else {
                    msgs.push_back(header(kRsGameXferConfirmEnd, 0x14));
                }
            }
            for (int k = 0; k < 6; ++k) msgs.push_back(header(kRsGameXferConfirmEnd, 0x14));
        } else {
            fileSize = int32_t(save.size());
            fromWho = Between(r, -1, 9);
            isDiff = uint8_t(hasOrig && r() % 2);
            std::vector<uint8_t> payload = save;
            uint32_t diffSize = 0;
            if (isDiff) {
                const DiffMaker maker(orig.data(), int32_t(orig.size()), save.data(), int32_t(save.size()));
                const auto d = maker.MakeDiff();
                if (!d) continue;
                payload = *d;  // the gzip file's contents kept raw
                diffSize = uint32_t(d->size());
                fileSize = int32_t(payload.size());
                ++diffs;
            }
            const int32_t blocks = (fileSize + 995) / 996;
            std::vector<int32_t> order;
            for (int32_t b = 0; b < blocks; ++b)
                if (r() % 6) order.push_back(b);
            std::shuffle(order.begin(), order.end(), r);
            auto block = [&](int32_t b) {
                const int32_t size = std::min<int32_t>(996, fileSize - b * 996);
                std::vector<uint8_t> m = header(kRsGameTransmitMain, uint32_t(0x1c + size));
                herotest::Put32(m.data() + 0x14, uint32_t(b));
                herotest::Put32(m.data() + 0x18, uint32_t(size));
                std::memcpy(m.data() + 0x1c, payload.data() + b * 996, size_t(size));
                return m;
            };
            for (int32_t b : order) {
                msgs.push_back(block(b));
                if (r() % 5 == 0) msgs.push_back({});
                if (r() % 12 == 0) {
                    const int kind = int(r() % 3);
                    if (kind == 0) msgs.push_back(header(kRsSetAsHost, 0x14));
                    if (kind == 1) {
                        std::vector<uint8_t> m = header(kRsChat, 0x14 + 24);
                        std::snprintf(reinterpret_cast<char*>(m.data() + 0x14), 24, "chat %u", unsigned(r() % 100));
                        msgs.push_back(m);
                    }
                    if (kind == 2) msgs.push_back(header(kRsPlayerDropped, 0x14));
                }
            }
            std::vector<uint8_t> end = header(kRsGameTransmitEnd, 0x28);
            for (int k = 0; k < 4; ++k) herotest::Put32(end.data() + 0x14 + 4 * k, uint32_t(r() % 50));
            herotest::Put32(end.data() + 0x24, diffSize);
            msgs.push_back(end);
            for (int32_t b = 0; b < blocks; ++b) msgs.push_back(block(b));  // the resends
        }
        for (int k = 0; k < 400; ++k) steps.push_back(r() % 25 == 0 ? 31000u : uint32_t(r() % 50));
        for (int k = 0; k < 8; ++k) answers.push_back(r() % 2 ? 0x7805 : 0x7806);
        for (Side* sd : {&ref, &mine}) sd->messages = msgs, sd->clockSteps = steps, sd->answers = answers;
        const int32_t dead = int32_t(r() % 2), crc = int32_t(r());
        const bool makeOrig = r() % 2 == 0;
        // The image.
        const bool trace = std::getenv("H3_TRACE") != nullptr;
        if (trace)
            std::fprintf(stderr, "case %d %s size %u inGame %d toWho %d isDiff %d\n", c, transmit ? "transmit" : "receive",
                         unsigned(save.size()), int(inGame), toWho, int(isDiff));
        // Ours runs first; where it refuses, the image is not run. GF-NET-10: an empty payload makes the image's
        // transmitSaveGame divide by zero (`totalBlocks % fileSize`, GOG 0x4cb375). FULL-CRASH-16: a receive whose
        // end message never came (diffSize 0) has the image's CDiffFile::apply (GOG 0x490f60) read the header of an
        // empty block - heap bytes earlier tests left: in one worker's order it ran past its buffers and faulted.
        const bool emptySend = transmit && save.empty();
        const std::optional<int32_t> ours =
            transmit ? TransmitSaveGame(s, host, host, w, toWho, dead, inGame, makeOrig)
                     : ReceiveSaveGame(s, host, host, fileSize, crc, fromWho, uint8_t(inGame), isDiff);
        ++cases;
        (transmit ? sends : receives)++;
        if (!ours) {
            ++refused;
            zeroFaults += emptySend;
            if (trace) std::fprintf(stderr, "  ours refused: %s\n", mine.log.empty() ? "" : mine.log.back().c_str());
            continue;
        }
        int32_t refResult;
        if (transmit)
            refResult = ref::CallThis<int32_t>(st::kTransmit, static_cast<void*>(game), toWho, dead, int32_t(inGame),
                                               int32_t(makeOrig));
        else
            refResult = ref::CallThis<int32_t>(st::kReceive, static_cast<void*>(game), fileSize, crc, fromWho,
                                               int32_t(inGame), int32_t(isDiff));
        if (trace) std::fprintf(stderr, "  image %d, ours %d\n", refResult, *ours);
        failed += *ours == 0;
        std::string d;
        // GF-NETSTUB-12: the original's shutDown exits the process (the stand's trap returns, and the image runs on);
        // ours stops there: the calls compare up to it, and nothing after it counts.
        const auto refShut = std::find(ref.log.begin(), ref.log.end(), "shut_down");
        if (refShut != ref.log.end()) {
            ++shutDowns;
            ref.log.erase(refShut + 1, ref.log.end());
            const auto myShut = std::find(mine.log.begin(), mine.log.end(), "shut_down");
            if (myShut == mine.log.end()) d += "no shutDown ";
            else mine.log.erase(myShut + 1, mine.log.end());
            if (ref.log != mine.log) d += "calls before shutDown ";
            if (*ours != 0) d += "a result after shutDown ";
            if (!d.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "case " + N(c) + (transmit ? " transmit" : " receive") + ": " + d);
            continue;
        }
        if (refResult != *ours) d += "result " + N(refResult) + " vs " + N(*ours) + " ";
        // A diff (transmitSaveGame in a game with data\\orig.dat): its headers' padding bytes are the image's stack
        // garbage (h3/net/save_diff), so the file's bytes, its CRC in the init message and the blocks differ: the
        // two diffs must rebuild the same save, and the messages built from them are compared without their bytes.
        const auto diffIt = ref.files.find("data\\diff.dat");
        if (transmit && diffIt != ref.files.end() && mine.files.count("data\\diff.dat")) {
            const std::vector<uint8_t>& a = diffIt->second;
            const std::vector<uint8_t>& b = mine.files["data\\diff.dat"];
            const auto ra = ApplyDiff(a.data(), a.size(), orig.data(), orig.size());
            const auto rb = ApplyDiff(b.data(), b.size(), orig.data(), orig.size());
            if (!ra || !rb || *ra != *rb || a.size() != b.size()) d += "the diffs ";
            ref.files.erase(diffIt);
            mine.files.erase("data\\diff.dat");
            for (Side* sd : {&ref, &mine})
                for (std::string& l : sd->log)
                    if (l.rfind("transmit 1000 ", 0) == 0 || l.rfind("transmit 1001 ", 0) == 0) l.resize(l.size() - 9);
            ++diffs;
        }
        if (ref.log != mine.log) {
            size_t k = 0;
            while (k < ref.log.size() && k < mine.log.size() && ref.log[k] == mine.log[k]) ++k;
            d += "calls differ at " + N(int64_t(k)) + ": [" + (k < ref.log.size() ? ref.log[k] : "") + "] vs [" +
                 (k < mine.log.size() ? mine.log[k] : "") + "] ";
        }
        if (ref.files != mine.files) d += "files ";
        if (ref.messages.size() != mine.messages.size()) d += "messages taken ";
        for (int p = 0; p < 8; ++p)
            if (std::memcmp(game + st::kGamePlayers + st::kPlayerSize * p, s.Player(p), kPlayerRecordSize))
                d += "player " + N(p) + " ";
        if (At<uint8_t>(st::kPlayerDrop) != s.playerDrop) d += "g_playerDrop ";
        {
            std::vector<uint8_t> expected = past;
            for (const auto& [at, v] : host.gameWrites) {
                if (at < kRecord127 || at >= kRecord127 + st::kPlayerSize) d += "a write past record 127 ";
                else expected[at - kRecord127] = v;
            }
            record127 += !host.gameWrites.empty();
            if (std::memcmp(game + kRecord127, expected.data(), expected.size())) d += "record 127 ";
        }
        if (int32_t(herotest::U32At(sound + 0x84)) != s.playSounds) d += "playSounds ";
        if (At<int32_t>(st::kMonthType) != s.monthType || At<int32_t>(st::kMonthTypeExtra) != s.monthTypeExtra ||
            At<int32_t>(st::kWeekType) != s.weekType || At<int32_t>(st::kWeekTypeExtra) != s.weekTypeExtra)
            d += "month/week ";
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + N(c) + (transmit ? " transmit" : " receive") + ": " + d);
    }
    for (auto [a, v] : saved) At<uint32_t>(a) = v;
    std::memcpy(game + kRecord127, record127Saved.data(), record127Saved.size());
    std::memcpy(config + 0xb2, savedSc, 13);
    std::memcpy(config + 0x98, savedRc, 13);
    std::printf("  %d transfers (%d sent, %d received, %d diffs, %d failed, %d of the size ladder), %d refused (%d empty "
                "sends: the image divides by zero); %d cleared record 127; %d shut down\n", cases, sends, receives, diffs,
                failed, ladder, refused, zeroFaults, record127, shutDowns);
    // GF-NETSTUB-12: transmitSaveGame's TOpenFailure for the diff (game.cpp:8647: fileError(diff), shutDown, which
    // exits): ours writes the file error, shuts down and stops - no transfer, the pause ended. (The image's catch funclet
    // runs only for a C++ throw from TGzFile's constructor: ours alone.)
    {
        mine = Side{};
        mine.save = std::vector<uint8_t>(3000, 5);
        mine.files["data\\orig.dat"] = std::vector<uint8_t>(3000, 4);
        mine.failGz = true;
        SaveTransferWorld w;
        const std::optional<int32_t> r0 = TransmitSaveGame(s, host, host, w, 1, 0, true, false);
        CHECK(r0 && *r0 == 0);
        const auto shut = std::find(mine.log.begin(), mine.log.end(), "shut_down");
        CHECK(shut != mine.log.end() && shut != mine.log.begin() && (shut - 1)->rfind("file_error", 0) == 0);
        CHECK(!mine.log.empty() && mine.log.back() == "~pause");
        for (const std::string& l : mine.log) CHECK(l.rfind("transmit", 0) != 0 && l.rfind("crt_open", 0) != 0);
    }
    CHECK(sends > 0 && receives > 0);
    CHECK_EQ(bad, 0);
}

// The chat line (src/h3/ui/advmap/adv_chat.h) against the image's CChatManager and the free chat functions on the
// screens' stand (the image's texts are loaded there): a manager object of each side gets the same random operations -
// lines added (with texts at and past the records' 127 characters), the system, turn-duration, drop and enter lines,
// widget updates with the kill times running out on the test clock, pauses, positions, clears, sendChat with pings and
// whispers, receiveChat - and after every operation the records byte for byte, the fields, the widget buffer, the
// widget's text, the samples played and the messages sent must be equal.
#include <cstdio>
#include <cctype>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/adv/turn_duration.h"
#include "h3/ui/advmap/adv_chat.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::advmap;

namespace {

namespace cg {  // GOG addresses
constexpr uint32_t kAddChat = 0x553840, kTurnDurationMsg = 0x553960, kSystemMsg = 0x553aa0, kPlayerDropMsg = 0x553b60;
constexpr uint32_t kPlayerEnterMsg = 0x553c30, kUpdateWidget = 0x553d00, kHasOldChat = 0x553db0;
constexpr uint32_t kPauseTimeOuts = 0x554050, kResumeTimeOuts = 0x554060, kClearChat = 0x5540b0;
constexpr uint32_t kSetMaxLines = 0x5540d0, kSetPosition = 0x554170, kSendChat = 0x5547c0, kReceiveChat = 0x554a20;
constexpr uint32_t kChatMan = 0x69d7b0, kSoundManager = 0x6993c4, kAdvManager = 0x699268, kDPlay = 0x69d808;
constexpr uint32_t kMemorySample = 0x59a210, kGetSampleInfo = 0x59a030, kIsClose = 0x557d00;
constexpr uint32_t kTransmit = 0x5545f0, kGetPlayerName = 0x4ceb60, kTextWidget = 0x5bc280, kTextWidgetDtor = 0x5bc3b0;
constexpr uint32_t kShutDown = 0x553800, kTurnDuration = 0x69d630, kInCampaign = 0x69774c;
}  // namespace cg

// shutDown's samples on the image side: stand-in objects whose vtable slot 1 (the resource's dispose) is recorded.
std::vector<int> g_refDisposed;
struct FakeSample {
    const void* vtable;
};
FakeSample g_fakeSamples[5];
void __fastcall FakeSampleDispose(void* self, int) {
    g_refDisposed.push_back(int(static_cast<FakeSample*>(self) - g_fakeSamples));
}
const void* const kFakeSampleVtable[2] = {nullptr, reinterpret_cast<const void*>(&FakeSampleDispose)};

// turnDurationMsg's display test on the image side (net/debug coverage round 2): a stand-in adventure manager
// (+0x34 its status), a stand-in g_dPlay (+0xf0 the handler, +4 its popup latch).
uint8_t g_fakeAdvManager[0x40], g_fakeDPlay[0x100], g_fakeHandler[0x10];

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}
std::string RefString(const uint8_t* s) {  // VC6 std::string: {alloc, ptr, len, res}
    const char* p = Rd<const char*>(s, 4);
    const uint32_t n = Rd<uint32_t>(s, 8);
    return p ? std::string(p, n) : std::string();
}

// What both sides' outside calls did, in order.
struct Trace {
    std::vector<std::string> ref, mine;
    bool playing = false;  // getSampleInfo's answer
    bool close = false;    // isClose's answer
    uint32_t refHandle = 0, myHandle = 0;
    std::string names[8];
    std::string refName;  // the image's getPlayerName buffer
};
Trace* g_trace = nullptr;

int SampleId(const uint8_t* mgr, uint32_t sample) {
    for (int k = 0; k < 5; ++k)
        if (Rd<uint32_t>(mgr, 0x30 + 4 * k) == sample) return k + 1;
    return -1;
}
uint8_t g_refMgr[0x48];
uint8_t g_soundMgr[0x400];

uint32_t __fastcall RecMemorySample(void*, void*, uint32_t sample) {
    g_trace->ref.push_back("mem " + std::to_string(SampleId(g_refMgr, sample)));
    return ++g_trace->refHandle;
}
int __fastcall RecGetSampleInfo(void*, void*, uint32_t handle, int op) {
    g_trace->ref.push_back("info " + std::to_string(handle) + " " + std::to_string(op & 0xffff));
    return g_trace->playing ? 1 : 0;
}
bool __fastcall RecIsClose(void*, void*, uint32_t howClose) {
    g_trace->ref.push_back("close " + std::to_string(howClose));
    return g_trace->close;
}
int __cdecl RecTransmit(void*, int toWho, int, int) {
    g_trace->ref.push_back("tx " + std::to_string(toWho));
    return 0;
}
const char* __fastcall RecPlayerName(void*, void*, int pos) {
    if (pos >= 8 || pos < 0) pos = 0;
    g_trace->refName = g_trace->names[pos];
    return g_trace->refName.c_str();
}

std::string Word(std::mt19937& r) {
    std::string w;
    for (int k = Between(r, 1, 9); k > 0; --k) w += char('a' + r() % 26);
    return w;
}
std::string Text(std::mt19937& r, bool percent) {
    int target;
    switch (r() % 6) {
    case 0: target = Between(r, 125, 129); break;
    case 1: target = Between(r, 130, 300); break;
    case 2: target = 0; break;
    default: target = Between(r, 1, 60); break;
    }
    std::string s;
    while (int(s.size()) < target) {
        if (!s.empty()) s += r() % 9 ? " " : "\n";
        s += Word(r);
        if (percent && r() % 7 == 0) s += r() % 2 ? "%%%%" : "%%";
    }
    if (int(s.size()) > target) s.resize(size_t(target));
    while (!s.empty() && s.back() == '%') s.pop_back();
    return s;
}

std::string Compare(const uint8_t* ref, const ChatManager& m, const uint8_t* refWidget, const TextWidget& myWidget,
                    const std::vector<const void*>& refWidgets, const std::vector<const TextWidget*>& myWidgets) {
    const uint8_t* arr = Rd<const uint8_t*>(ref, 0);
    if (std::memcmp(arr, m.msgArray.data(), m.msgArray.size() * sizeof(ChatManager::Line)) != 0) {
        for (size_t i = 0; i < m.msgArray.size(); ++i)
            if (std::memcmp(arr + i * 0x88, &m.msgArray[i], 0x88) != 0)
                return "record " + std::to_string(i) + " '" + std::string(reinterpret_cast<const char*>(arr + i * 0x88), strnlen(reinterpret_cast<const char*>(arr + i * 0x88), 128)) +
                       "' " + std::to_string(Rd<uint32_t>(arr + i * 0x88, 0x80)) + "/" + std::to_string(arr[i * 0x88 + 0x84]) + " vs '" +
                       std::string(m.msgArray[i].text, strnlen(m.msgArray[i].text, 128)) + "' " + std::to_string(m.msgArray[i].killTime) + "/" + std::to_string(m.msgArray[i].isSystem);
    }
    auto field = [&](const char* name, int64_t a, int64_t b) -> std::string {
        return a == b ? "" : std::string(name) + " " + std::to_string(a) + " vs " + std::to_string(b);
    };
    std::string d;
    if (!(d = field("currMsg", Rd<int32_t>(ref, 4), m.currMsg)).empty()) return d;
    if (!(d = field("msgCount", Rd<int32_t>(ref, 8), m.msgCount)).empty()) return d;
    if (!(d = field("pauseTime", Rd<uint32_t>(ref, 0x10), m.pauseTime)).empty()) return d;
    if (!(d = field("changed", ref[0x14], m.changed)).empty()) return d;
    if (!(d = field("maxLines", Rd<int32_t>(ref, 0x1c), m.maxLines)).empty()) return d;
    if (!(d = field("position", Rd<int32_t>(ref, 0x20), m.position)).empty()) return d;
    if (!(d = field("chatKilled", ref[0x24], m.chatKilled)).empty()) return d;
    if (!(d = field("memSample", Rd<uint32_t>(ref, 0x28), m.chatMemSample)).empty()) return d;
    if (!(d = field("isSysMsg", ref[0x2c], m.isSysMsg)).empty()) return d;
    int refLast = -1, myLast = -1;
    for (size_t k = 0; k < refWidgets.size(); ++k) {
        if (Rd<const void*>(ref, 0x18) == refWidgets[k]) refLast = int(k);
        if (m.lastWidget == myWidgets[k]) myLast = int(k);
    }
    if (!(d = field("lastWidget", refLast, myLast)).empty()) return d;
    const char* wt = Rd<const char*>(ref, 0xc);
    if (std::string(wt, strnlen(wt, m.widgetText.size())) != m.WidgetText()) return "widget buffer";
    if (RefString(refWidget + 0x30) != myWidget.text)
        return "widget text '" + RefString(refWidget + 0x30) + "' vs '" + myWidget.text + "'";
    if (g_trace->ref != g_trace->mine) {
        std::string s = "calls " + std::to_string(g_trace->ref.size()) + " vs " + std::to_string(g_trace->mine.size());
        for (size_t i = 0; i < g_trace->ref.size() || i < g_trace->mine.size(); ++i) {
            const std::string a = i < g_trace->ref.size() ? g_trace->ref[i] : "-";
            const std::string b = i < g_trace->mine.size() ? g_trace->mine[i] : "-";
            if (a != b) return s + "; '" + a + "' vs '" + b + "'";
        }
        return s;
    }
    return "";
}

}  // namespace

// CChatManager and sendChat / receiveChat: random operation sequences on both sides.
TEST(Diff_AdvChat) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    Trace trace;
    g_trace = &trace;
    st.Patch(cg::kMemorySample, uistand::Jump(cg::kMemorySample, reinterpret_cast<const void*>(&RecMemorySample)));
    st.Patch(cg::kGetSampleInfo, uistand::Jump(cg::kGetSampleInfo, reinterpret_cast<const void*>(&RecGetSampleInfo)));
    st.Patch(cg::kIsClose, uistand::Jump(cg::kIsClose, reinterpret_cast<const void*>(&RecIsClose)));
    st.Patch(cg::kTransmit, uistand::Jump(cg::kTransmit, reinterpret_cast<const void*>(&RecTransmit)));
    st.Patch(cg::kGetPlayerName, uistand::Jump(cg::kGetPlayerName, reinterpret_cast<const void*>(&RecPlayerName)));
    st.SetGlobal(cg::kSoundManager, uint32_t(uintptr_t(g_soundMgr)));
    st.SetGlobal(cg::kAdvManager, 0);
    st.SetGlobal(cg::kDPlay, 0);

    ChatHost host;
    host.time = [] { return uistand::ClockTime(); };
    host.samplePlaying = [&](uint32_t handle) {
        trace.mine.push_back("info " + std::to_string(handle) + " 4");
        return trace.playing;
    };
    host.memorySample = [&](int sample) {
        trace.mine.push_back("mem " + std::to_string(sample));
        return ++trace.myHandle;
    };
    // turnDurationMsg's inlined isClose and display test: the image's g_turnDuration, g_inCampaign, adventure
    // manager and network handler as each turnDurationMsg operation draws them (off for the others).
    h3::adv::TurnDuration turn;
    bool inCampaign = false, blocked = false;
    host.turnClose = [&](uint32_t howClose) {
        h3::adv::TurnDurationWorld tw;
        tw.time = [] { return uistand::ClockTime(); };
        tw.inCampaign = inCampaign;
        return turn.IsClose(tw, howClose);
    };
    host.displayBlocked = [&] { return blocked; };
    uint8_t savedTurn[0x14], savedCampaign = *reinterpret_cast<uint8_t*>(uintptr_t(cg::kInCampaign));
    std::memcpy(savedTurn, reinterpret_cast<void*>(uintptr_t(cg::kTurnDuration)), sizeof savedTurn);
    int turnDisplays = 0, shutDowns = 0;
    host.turnPrefix = s.world.General(54);

    std::mt19937 r(7310);
    int bad = 0, cases = 0, ops = 0, skipped = 0, undefinedCases = 0, longLines = 0, kills = 0, widgetTexts = 0, pings = 0, whispers = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 8; ++c) {
        s.Reset(uint32_t(r()));
        trace.ref.clear();
        trace.mine.clear();
        trace.refHandle = trace.myHandle = 0;
        for (int p = 0; p < 8; ++p) {
            trace.names[p] = r() % 4 ? Word(r) : std::string("Player");
            uint8_t* rec = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            rec[0xe2] = uint8_t(r() % 2);
            std::memset(rec + 0xcc, 0, 21);
            const std::string rn = r() % 5 ? Word(r) : std::string();
            std::memcpy(rec + 0xcc, rn.c_str(), rn.size());
        }
        const int local = int(r() % 8);
        s.SetPlayers(local, local, local);

        // The managers: setMaxLines on a cleared object (as the constructor leaves it), the arrays zeroed (the
        // original's new[] leaves the text bytes past the first unset).
        std::memset(g_refMgr, 0, sizeof g_refMgr);
        const int lines = 20;
        std::memcpy(g_refMgr + 0x1c, &lines, 4);
        const int minus1 = -1;
        std::memcpy(g_refMgr + 0x20, &minus1, 4);
        g_refMgr[0x14] = 1;
        ref::CallThis<void>(cg::kSetMaxLines, static_cast<void*>(g_refMgr), lines);
        std::memset(Rd<void*>(g_refMgr, 0), 0, 20 * 0x88);
        std::memset(Rd<void*>(g_refMgr, 0xc), 0, 20 * 127);
        ChatManager mine(lines);
        if (r() % 5) {
            for (int k = 0; k < 5; ++k) {
                const uint32_t v = uint32_t(0x1000 + k);
                std::memcpy(g_refMgr + 0x30 + 4 * k, &v, 4);
            }
            mine.Init();
        }
        uint32_t refChatMan[0x12];
        std::memcpy(refChatMan, reinterpret_cast<void*>(uintptr_t(cg::kChatMan)), sizeof refChatMan);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(cg::kChatMan)), g_refMgr, sizeof g_refMgr);

        ChatWorld w;
        w.chat = &mine;
        w.host = &host;
        w.playerName = [&](int p) { return trace.names[(p >= 8 || p < 0) ? 0 : p]; };
        w.playerHuman = [&](int p) { return s.refGame[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p + 0xe2] != 0; };
        w.recordName = [&](int p) {
            return std::string(reinterpret_cast<const char*>(s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p + 0xcc));
        };
        w.localPlayer = local;
        w.pingCommand = s.world.General(73);
        w.pingPlayer = s.world.General(74);
        w.pingAll = s.world.General(75);
        w.whisperWire = s.world.General(474);
        w.whisperLine = s.world.General(475);
        // transmitRemoteData is inlined: with g_remoteOn clear nothing is sent.
        w.transmitChat = [](const std::string&, int) {};
        w.transmitPing = [](uint32_t, int) {};

        // Two text widgets of each side (the manager remembers the last one).
        std::vector<std::vector<uint8_t>> refWidgetMem;
        std::vector<std::unique_ptr<TextWidget>> myWidgets;
        std::vector<const void*> refW;
        std::vector<const TextWidget*> myW;
        for (int k = 0; k < 2; ++k) {
            const int width = Between(r, 60, 590);
            refWidgetMem.emplace_back(0x60, 0);
            ref::CallThis<void*>(cg::kTextWidget, static_cast<void*>(refWidgetMem.back().data()), 0, 0, width, 300, "",
                                 "smalfont.fnt", 1, 30 + k, 1, 0, 8);
            myWidgets.push_back(std::make_unique<TextWidget>(st.ui, 0, 0, width, 300, "", "smalfont.fnt", 1, 30 + k, 1, 0, 8));
            refW.push_back(refWidgetMem.back().data());
            myW.push_back(myWidgets.back().get());
        }

        uint8_t* refMan = reinterpret_cast<uint8_t*>(uintptr_t(cg::kChatMan));
        std::string d;
        const int steps = Between(r, 10, 60);
        for (int k = 0; k < steps && d.empty(); ++k) {
            if (!d.empty()) break;
            trace.playing = r() % 3 == 0;
            trace.close = r() % 2 == 0;
            if (r() % 3 == 0) uistand::g_clock += uint32_t(Between(r, 0, 30000));
            const uint32_t clock0 = uistand::g_clock;
            uint32_t refEnd = clock0;
            const int which = int(r() % 14);
            std::string t = Text(r, which >= 1 && which <= 4);
            if (t.size() > 126) ++longLines;
            const int widget = int(r() % 2);
            std::function<void()> refOp;
            std::function<void(ChatManager&)> myOp;
            bool refBool = false, myBool = false;
            void* refMgrP = static_cast<void*>(refMan);
            switch (which) {
            case 0:
                refOp = [&] { ref::CallCdecl<void>(cg::kAddChat, refMgrP, "%s", t.c_str()); };
                myOp = [&](ChatManager& m) { m.AddChat(t, host); };
                break;
            case 1:
                refOp = [&] { ref::CallCdecl<void>(cg::kSystemMsg, refMgrP, t.c_str()); };
                myOp = [&](ChatManager& m) { m.SystemMsg(t.c_str(), {}, host); };
                break;
            case 2: {
                // The display test's inputs: the adventure manager suspended (status 2) or not, a network handler in
                // a popup or not, the turn timer off / on (started, paused, close to its end or not, a campaign).
                std::memset(g_fakeAdvManager, 0, sizeof g_fakeAdvManager);
                std::memset(g_fakeDPlay, 0, sizeof g_fakeDPlay);
                std::memset(g_fakeHandler, 0, sizeof g_fakeHandler);
                const bool adv = r() % 2 == 0, dplay = r() % 2 == 0, handler = r() % 2 == 0;
                const int32_t status = r() % 2 ? 2 : int32_t(r() % 4);
                std::memcpy(g_fakeAdvManager + 0x34, &status, 4);
                g_fakeHandler[4] = uint8_t(r() % 2);
                if (handler) {
                    const uint32_t hp = uint32_t(uintptr_t(g_fakeHandler));
                    std::memcpy(g_fakeDPlay + 0xf0, &hp, 4);
                }
                blocked = (adv && status == 2) || (dplay && handler && g_fakeHandler[4]);
                turn = h3::adv::TurnDuration{};
                if (r() % 4) {
                    turn.currDuration = r() % 5 == 0 ? 0 : 60000u * (1 + r() % 3);
                    turn.turnStartTime = r() % 5 == 0 ? 0 : clock0 - uint32_t(r() % (turn.currDuration + 2));
                    turn.pauseTime = r() % 5 == 0 ? clock0 : 0;
                }
                inCampaign = r() % 6 == 0;
                refOp = [&, adv, dplay] {
                    *reinterpret_cast<uint32_t*>(uintptr_t(cg::kAdvManager)) = adv ? uint32_t(uintptr_t(g_fakeAdvManager)) : 0;
                    *reinterpret_cast<uint32_t*>(uintptr_t(cg::kDPlay)) = dplay ? uint32_t(uintptr_t(g_fakeDPlay)) : 0;
                    const uint32_t tb[5] = {turn.lastWarned, turn.turnStartTime, turn.currDuration, turn.nextWarning,
                                            turn.pauseTime};
                    std::memcpy(reinterpret_cast<void*>(uintptr_t(cg::kTurnDuration)), tb, sizeof tb);
                    *reinterpret_cast<uint8_t*>(uintptr_t(cg::kInCampaign)) = inCampaign;
                    ref::CallCdecl<void>(cg::kTurnDurationMsg, refMgrP, t.c_str());
                    *reinterpret_cast<uint32_t*>(uintptr_t(cg::kAdvManager)) = 0;
                    *reinterpret_cast<uint32_t*>(uintptr_t(cg::kDPlay)) = 0;
                    std::memcpy(reinterpret_cast<void*>(uintptr_t(cg::kTurnDuration)), savedTurn, sizeof savedTurn);
                    *reinterpret_cast<uint8_t*>(uintptr_t(cg::kInCampaign)) = savedCampaign;
                };
                myOp = [&](ChatManager& m) { m.TurnDurationMsg(t.c_str(), {}, host); };
                ++turnDisplays;
                break;
            }
            case 3:
                refOp = [&] { ref::CallCdecl<void>(cg::kPlayerDropMsg, refMgrP, t.c_str()); };
                myOp = [&](ChatManager& m) { m.PlayerDropMsg(t.c_str(), {}, host); };
                break;
            case 4:
                refOp = [&] { ref::CallCdecl<void>(cg::kPlayerEnterMsg, refMgrP, t.c_str()); };
                myOp = [&](ChatManager& m) { m.PlayerEnterMsg(t.c_str(), {}, host); };
                break;
            case 5:
            case 6:
            case 7: {
                const bool killOld = r() % 3 != 0;
                const int numLines = r() % 6 == 0 ? Between(r, 1, 20) : Between(r, 3, 8);
                refOp = [&, killOld, numLines] {
                    ref::CallThis<void>(cg::kUpdateWidget, refMgrP, const_cast<void*>(refW[size_t(widget)]), int(killOld),
                                        numLines);
                };
                myOp = [&, killOld, numLines](ChatManager& m) {
                    m.UpdateWidget(myWidgets[size_t(widget)].get(), killOld, numLines, host);
                };
                break;
            }
            case 8:
                refOp = [&] { refBool = ref::CallThis<uint8_t>(cg::kHasOldChat, refMgrP) != 0; };
                myOp = [&](ChatManager& m) { myBool = m.HasOldChat(host); };
                break;
            case 9:
                if (r() % 2) {
                    refOp = [&] { ref::CallThis<void>(cg::kPauseTimeOuts, refMgrP); };
                    myOp = [&](ChatManager& m) { m.PauseTimeOuts(host); };
                } else {
                    refOp = [&] { ref::CallThis<void>(cg::kResumeTimeOuts, refMgrP); };
                    myOp = [&](ChatManager& m) { m.ResumeTimeOuts(host); };
                }
                break;
            case 10:
                if (r() % 4 == 0) {
                    refOp = [&] { ref::CallThis<void>(cg::kClearChat, refMgrP); };
                    myOp = [&](ChatManager& m) { m.ClearChat(); };
                } else {
                    const int pos = Between(r, -2, 22);
                    refOp = [&, pos] { ref::CallThis<void>(cg::kSetPosition, refMgrP, pos); };
                    myOp = [&, pos](ChatManager& m) { m.SetPosition(pos); };
                }
                break;
            case 11:
            case 12: {
                if (t.size() > 120) t.resize(120);
                const int toWho = r() % 2 ? ChatEdit::kToAll : int(r() % 8);
                if (r() % 4 == 0) {
                    t = w.pingCommand;
                    if (r() % 2)
                        for (char& ch : t) ch = char(std::toupper(static_cast<unsigned char>(ch)));
                    ++pings;
                } else if (toWho != ChatEdit::kToAll) {
                    ++whispers;
                }
                refOp = [&, toWho] { ref::CallFast<void>(cg::kSendChat, t.c_str(), toWho); };
                myOp = [&, toWho](ChatManager& m) {
                    w.chat = &m;
                    SendChat(w, t.c_str(), toWho);
                    w.chat = &mine;
                };
                break;
            }
            case 13: {
                const int from = int(r() % 8);
                refOp = [&, from] { ref::CallFast<void>(cg::kReceiveChat, t.c_str(), from); };
                myOp = [&, from](ChatManager& m) {
                    w.chat = &m;
                    ReceiveChat(w, t.c_str(), from);
                    w.chat = &mine;
                };
                break;
            }
            }
            // A trial on a copy: an operation the original does not define (its buffers overflow) is skipped on both
            // sides, so the image's memory stays sound.
            {
                ChatManager trial = mine;
                trial.undefined = 0;
                const size_t traceN = trace.mine.size();
                const uint32_t handle = trace.myHandle;
                const std::string widgetText = myWidgets[size_t(widget)]->text;
                myOp(trial);
                trace.mine.resize(traceN);
                trace.myHandle = handle;
                myWidgets[size_t(widget)]->text = widgetText;
                uistand::g_clock = clock0;
                if (trial.undefined) {
                    ++skipped;
                    continue;
                }
            }
            const int countBefore = mine.msgCount;
            refOp();
            refEnd = uistand::g_clock;
            uistand::g_clock = clock0;
            myOp(mine);
            if (which >= 5 && which <= 7) {
                if (mine.msgCount < countBefore) ++kills;
                if (!myWidgets[size_t(widget)]->text.empty()) ++widgetTexts;
            }
            if (which == 8 && refBool != myBool) d = "hasOldChat";
            ++ops;
            if (which != 10 && uistand::g_clock != refEnd && d.empty() && !mine.undefined) d = "clock reads";
            if (mine.undefined) break;
            if (d.empty()) {
                const std::string cd = Compare(refMan, mine, static_cast<const uint8_t*>(refW[size_t(widget)]), *myWidgets[size_t(widget)], refW, myW);
                if (!cd.empty()) d = "op " + std::to_string(k) + " kind " + std::to_string(which) + ": " + cd;
            }
        }
        // The game's end on both sides now and then (net/debug coverage round 2): setMaxLines again over the arrays
        // (the old ones freed; the new ones zeroed as at the start), then shutDown with the samples disposed.
        if (d.empty() && !mine.undefined && r() % 3 == 0) {
            ref::CallThis<void>(cg::kSetMaxLines, static_cast<void*>(refMan), lines);
            std::memset(Rd<void*>(refMan, 0), 0, 20 * 0x88);
            std::memset(Rd<void*>(refMan, 0xc), 0, 20 * 127);
            mine.SetMaxLines(lines);
            const std::string cd = Compare(refMan, mine, static_cast<const uint8_t*>(refW[0]), *myWidgets[0], refW, myW);
            if (!cd.empty()) d = "setMaxLines again: " + cd;
            g_refDisposed.clear();
            std::vector<int> myDisposed;
            uint32_t loaded[5];
            std::memcpy(loaded, refMan + 0x30, sizeof loaded);
            for (int k = 0; k < 5; ++k) {
                g_fakeSamples[k].vtable = kFakeSampleVtable;
                const uint32_t f = loaded[k] ? uint32_t(uintptr_t(&g_fakeSamples[k])) : 0;
                std::memcpy(refMan + 0x30 + 4 * k, &f, 4);
            }
            ref::CallThis<void>(cg::kShutDown, static_cast<void*>(refMan));
            std::memcpy(refMan + 0x30, loaded, sizeof loaded);
            mine.ShutDown([&](int k, uint32_t) { myDisposed.push_back(k); });
            if (d.empty() && g_refDisposed != myDisposed)
                d = "shutDown disposed " + std::to_string(g_refDisposed.size()) + " vs " + std::to_string(myDisposed.size());
            ++shutDowns;
        }
        std::memcpy(reinterpret_cast<void*>(uintptr_t(cg::kChatMan)), refChatMan, sizeof refChatMan);
        for (auto& m : refWidgetMem) ref::CallThis<void>(cg::kTextWidgetDtor, static_cast<void*>(m.data()));
        ++cases;
        if (mine.undefined) {
            ++undefinedCases;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    g_trace = nullptr;
    std::printf("  %d sequences (%d not reproduced), %d operations (%d undefined in the original, skipped), %d long "
                "lines, %d kills, %d widget texts, %d pings, %d whispers\n",
                cases, undefinedCases, ops, skipped, longLines, kills, widgetTexts, pings, whispers);
    std::printf("  %d turn duration lines with their display test drawn, %d game ends (setMaxLines again, shutDown)\n",
                turnDisplays, shutDowns);
    CHECK(kills > 0);
    CHECK(widgetTexts > 0);
    CHECK(pings > 0);
    CHECK_EQ(bad, 0);
}

// GF-NET-02: what sendChat transmits in a network game. The image's sendChat (g_remoteOn on, a stand-in g_dPlay) with
// CDPlayHeroes::sendIt GOG 0x5533d0 recording the message from its subtype on (the header's from / dpidFrom are the
// transmission's stamp) and the recipient's dpid; the chat manager's addChat / systemMsg are no-ops (Diff_AdvChat
// covers them). Ours: SendChat's transmitChat / transmitPing building ChatMsgBytes / PingMsgBytes, sent as
// transmitRemoteData sends them (ALL: dpid 0; a seat: its record's dpid, none when 0). Recipients ALL and each seat
// (human or not, a dpid or 0); texts the ping command, empty, 1, 60, 126, 127, 200, 255, 300 bytes with '%' signs. A
// wire text of 127 bytes or more is not compared (m_text[127] is the stack's: strlen runs on), nor a whisper of 256
// and more (sprintf overflows transformedChat).
namespace ct {
constexpr uint32_t kSendIt = 0x5533d0, kGameTime = 0x4f82e0, kRemoteOn = 0x69954c;
constexpr uint32_t kPingTime = 0x00abcdef;
std::vector<std::string> g_wire;
uint8_t __fastcall ImgSendIt(void*, void*, const uint8_t* msg, uint32_t dpidTo, int32_t guaranteed) {
    uint32_t size = 0;
    std::memcpy(&size, msg + 12, 4);
    std::string b;
    for (uint32_t i = 8; i < size && i < 0x200; ++i) b += std::to_string(msg[i]) + ",";
    g_wire.push_back(b + " to " + std::to_string(dpidTo) + " " + std::to_string(guaranteed & 0xff));
    return 1;
}
void __cdecl ImgNoChat(void*, const char*) {}
uint32_t __cdecl ImgTime() { return kPingTime; }
}  // namespace ct

TEST(Diff_AdvChatTransmit) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    Trace trace;
    g_trace = &trace;
    for (int p = 0; p < 8; ++p) trace.names[p] = "Name" + std::to_string(p);
    st.Patch(ct::kSendIt, uistand::Jump(ct::kSendIt, reinterpret_cast<const void*>(&ct::ImgSendIt)));
    st.Patch(cg::kAddChat, uistand::Jump(cg::kAddChat, reinterpret_cast<const void*>(&ct::ImgNoChat)));
    st.Patch(cg::kSystemMsg, uistand::Jump(cg::kSystemMsg, reinterpret_cast<const void*>(&ct::ImgNoChat)));
    st.Patch(ct::kGameTime, uistand::Jump(ct::kGameTime, reinterpret_cast<const void*>(&ct::ImgTime)));
    st.Patch(cg::kGetPlayerName, uistand::Jump(cg::kGetPlayerName, reinterpret_cast<const void*>(&RecPlayerName)));
    alignas(4) static uint8_t fakeDPlay[0x400];
    std::memset(fakeDPlay, 0, sizeof fakeDPlay);
    st.SetGlobal(cg::kDPlay, uint32_t(uintptr_t(fakeDPlay)));
    st.SetGlobal(ct::kRemoteOn, 1);
    st.SetGlobal(cg::kSoundManager, uint32_t(uintptr_t(g_soundMgr)));
    st.SetGlobal(cg::kAdvManager, 0);

    ChatHost host;
    host.time = [] { return ct::kPingTime; };
    host.samplePlaying = [](uint32_t) { return false; };
    host.memorySample = [](int) { return 1u; };
    host.turnClose = [](uint32_t) { return false; };
    host.displayBlocked = [] { return false; };
    s.Reset(1);
    const int local = 0;
    s.SetPlayers(local, local, local);
    uint8_t* players = s.refGame + scrstand::g::kGamePlayers;
    std::vector<std::string> texts;
    texts.push_back(s.world.General(73));  // the ping command
    for (const size_t n : {0u, 1u, 60u, 126u, 127u, 200u, 255u, 300u}) {
        std::string t;
        for (size_t i = 0; i < n; ++i) t += i % 17 == 5 ? '%' : char('a' + i % 26);
        texts.push_back(t);
    }
    int cases = 0, bad = 0, sent = 0, undefinedCases = 0, noDpid = 0;
    for (int toWho = -1; toWho < 8; ++toWho)
        for (int variant = 0; variant < (toWho < 0 ? 1 : 3); ++variant)
            for (const std::string& text : texts) {
                const int to = toWho < 0 ? ChatEdit::kToAll : toWho;
                for (int p = 0; p < 8; ++p) {
                    uint8_t* rec = players + scrstand::g::kPlayerSize * p;
                    rec[0xe2] = uint8_t(p == to ? variant != 1 : p % 2);
                    const uint32_t dpid = p == to && variant == 2 ? 0u : uint32_t(0x5000 + p);
                    std::memcpy(rec + 0xc8, &dpid, 4);
                    std::memset(rec + 0xcc, 0, 21);
                    std::memcpy(rec + 0xcc, "Rec", 3);
                }
                ChatManager mine(20);
                ChatWorld w;
                w.chat = &mine;
                w.host = &host;
                w.playerName = [&](int p) { return trace.names[(p >= 8 || p < 0) ? 0 : p]; };
                w.playerHuman = [&](int p) { return players[scrstand::g::kPlayerSize * p + 0xe2] != 0; };
                w.recordName = [](int) { return std::string("Rec"); };
                w.localPlayer = local;
                w.pingCommand = s.world.General(73);
                w.pingPlayer = s.world.General(74);
                w.pingAll = s.world.General(75);
                w.whisperWire = s.world.General(474);
                w.whisperLine = s.world.General(475);
                std::vector<std::string> ours;
                std::string wireText;
                auto send = [&](const std::vector<uint8_t>& m, int who) {
                    uint32_t dpid = 0;
                    if (who != ChatEdit::kToAll) {
                        std::memcpy(&dpid, players + scrstand::g::kPlayerSize * who + 0xc8, 4);
                        if (!dpid) return;  // transmitRemoteData: a seat without a dpid gets nothing
                    }
                    uint32_t size = 0;
                    std::memcpy(&size, m.data() + 12, 4);
                    std::string b;
                    for (uint32_t i = 8; i < size && i < m.size(); ++i) b += std::to_string(m[i]) + ",";
                    ours.push_back(b + " to " + std::to_string(dpid) + " 0");
                };
                w.transmitChat = [&](const std::string& t, int who) {
                    wireText = t;
                    send(ChatMsgBytes(t), who);
                };
                w.transmitPing = [&](uint32_t time, int who) { send(PingMsgBytes(time), who); };
                SendChat(w, text.c_str(), to);
                ++cases;
                if (wireText.size() >= 127 || mine.undefined) {
                    ++undefinedCases;
                    continue;
                }
                ct::g_wire.clear();
                ref::CallFast<void>(cg::kSendChat, text.c_str(), to);
                if (ours.empty() && to != ChatEdit::kToAll) ++noDpid;
                sent += int(ct::g_wire.size());
                if (ct::g_wire != ours && bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "to " + std::to_string(to) + " variant " + std::to_string(variant) + " text " +
                                                       std::to_string(text.size()) + ": " +
                                                       (ct::g_wire.empty() ? std::string("-") : ct::g_wire[0]) + " vs " +
                                                       (ours.empty() ? std::string("-") : ours[0]));
            }
    std::printf("  %d cases: %d sent, %d to a seat without a dpid, %d not compared (127+ wire bytes, overflow)\n", cases,
                sent, noDpid, undefinedCases);
    CHECK_EQ(bad, 0);
    CHECK(sent > 0 && noDpid > 0);
}

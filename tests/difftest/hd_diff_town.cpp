// Block B5 part 1: HD's quick army management (QAM) and the town screen's helpers on the HD stand (re/notes/hd_mod.md
// "Block B5"). Method 1 of block B0 for logic: HD_SOD.dll's own functions are called on stand-in armies, over a
// stand-in creature table (level, speed) and GENRLTXT table, with the image as the original around them
// (hd::OriginalWith); ours (h3/town/hd_qam.h) runs on copies of the same armies. Compared: the return value, both
// armies after the call, the questions asked.
#include "difftest/hd_town_stand.h"


// FUN_010c9e40 (the dispatcher and every step behind it) against qam::Dispatch.
TEST(HdQam_Dispatch) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    Saved saved;
    hd::OriginalWith original({});
    if (HdAt(kTierTableRva) == 0) reinterpret_cast<void(__cdecl*)()>(HdSod() + kBuildTiersRva)();
    CHECK(HdAt(kTierTableRva) != 0);
    const int32_t limit = At<int32_t>(kCreatureLimit);
    std::printf("HdQam_Dispatch: the creature limit %d\n", limit);
    // Stand-in creature table: random levels and speeds (many equal, so the tie rules are exercised).
    std::mt19937 r(5101);
    std::vector<uint8_t> table(size_t(h3::game::kCreatureCount + 4) * kCreatureSize, 0);
    std::vector<h3::game::CreatureInfo> creatures(h3::game::kCreatureCount);
    for (int i = 0; i < h3::game::kCreatureCount; ++i) {
        creatures[size_t(i)].level = int32_t(r() % 4);
        creatures[size_t(i)].speed = int32_t(r() % 4);
        std::memcpy(&table[size_t(i) * kCreatureSize + kCreatureLevel], &creatures[size_t(i)].level, 4);
        std::memcpy(&table[size_t(i) * kCreatureSize + kCreatureSpeed], &creatures[size_t(i)].speed, 4);
    }
    At<uint32_t>(kCreaturesPtr) = U(table.data());
    std::vector<uint8_t> wm(0x100, 0), text(0x40, 0);
    std::vector<std::string> lines;
    std::vector<const char*> linePtrs;
    for (int i = 0; i < 40; ++i) lines.push_back("line " + std::to_string(i));
    for (const std::string& s : lines) linePtrs.push_back(s.c_str());
    *reinterpret_cast<uint32_t*>(&text[0x20]) = U(linePtrs.data());
    *reinterpret_cast<uint32_t*>(&text[0x24]) = U(linePtrs.data() + linePtrs.size());
    At<uint32_t>(kWindowManager) = U(wm.data());
    At<uint32_t>(kGeneralText) = U(text.data());
    calltrap::Traps traps;
    int32_t answer = 0;
    std::vector<std::string> hdAsked;
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call& c) {
        std::string args;
        for (int i = 0; i < 10; ++i) args += " " + std::to_string(c.I(i));
        hdAsked.push_back(std::string(reinterpret_cast<const char*>(uintptr_t(c.ecx))) + " / " +
                          std::to_string(c.edx) + args);
        *reinterpret_cast<int32_t*>(&wm[0x38]) = answer;
        return 0u;
    });
    const std::string kOursAsked = "line 13 / 2 -1 -1 -1 0 -1 0 -1 0 -1 0";
    using Dispatch = int32_t(__stdcall*)(int32_t, void*, int32_t, void*, int32_t, int32_t);
    const int32_t modes[] = {qam::kShift, qam::kCtrl,      qam::kCtrlShift, qam::kAlt, qam::kAltShift,
                             qam::kCtrlAlt, qam::kCtrlAltShift, 0, 2, 3, 0x22, 0x200};
    int bad = 0, cases = 0, handled = 0, changed = 0, asked = 0, refused = 0;
    std::array<int, 16> byMode{};
    for (int it = 0; it < 60000; ++it, ++cases) {
        ImageArmy a, b;
        const int kinds = 1 + int(r() % 4);
        RandomArmy(r, a.types, a.counts, kinds);
        RandomArmy(r, b.types, b.counts, kinds);
        if (r() % 3 == 0) std::memcpy(b.types, a.types, sizeof a.types);  // the same kinds in both armies
        const int32_t mode = modes[r() % (sizeof modes / sizeof modes[0])];
        const int32_t slot = r() % 8 == 0 ? -1 : int32_t(r() % 7);
        const bool hasOther = r() % 6 != 0;
        const int32_t owner = r() % 2 ? -1 : int32_t(r() % 150);
        const int32_t current = r() % 3 == 0 ? -2 : int32_t(r() % 7);
        const bool mode1 = r() % 2 != 0;
        answer = r() % 2 ? kYes : 0x7806;
        // The word before each army (HD may read types[-2] there): a random -1 or not.
        a.pad[2] = r() % 2 ? -1 : 5;
        b.pad[2] = r() % 2 ? -1 : 5;
        ImageArmy ha = a, hb = b;
        *HdVar("HD.Option.ArmyMngMode") = mode1 ? 1 : 0;
        hdAsked.clear();
        const int32_t hdRet = reinterpret_cast<Dispatch>(HdSod() + kDispatchRva)(
            mode, ha.types, slot, hasOther ? hb.types : nullptr, owner, current);
        // Ours.
        ImageArmy oa = a, ob = b;
        qam::Context c;
        c.creatures = &creatures;
        c.creatureLimit = limit;
        c.mode1 = mode1;
        std::vector<std::string> ourAsked;
        c.askDismiss = [&]() {
            ourAsked.push_back(kOursAsked);
            return answer == kYes;
        };
        const h3::town::ArmyRef oursOther{ob.types, ob.counts};
        const int32_t ourRet = qam::Dispatch(c, mode, h3::town::ArmyRef{oa.types, oa.counts}, slot,
                                             hasOther ? &oursOther : nullptr, owner, current);
        // Refused: Ctrl+Alt+Shift over an army without stacks, where HD hands FUN_010c9680 the uninitialized word
        // below its order array (FUN_010c9b20's [EBP-0x2c]): not comparable.
        if (c.refused) {
            ++refused;
            continue;
        }
        std::string d;
        if (hdRet != ourRet) d += " return HD " + std::to_string(hdRet) + " ours " + std::to_string(ourRet);
        if (std::memcmp(ha.types, oa.types, sizeof ha.types) || std::memcmp(ha.counts, oa.counts, sizeof ha.counts))
            d += " army HD" + ArmyText(ha.types, ha.counts) + " ours" + ArmyText(oa.types, oa.counts);
        if (std::memcmp(hb.types, ob.types, sizeof hb.types) || std::memcmp(hb.counts, ob.counts, sizeof hb.counts))
            d += " other HD" + ArmyText(hb.types, hb.counts) + " ours" + ArmyText(ob.types, ob.counts);
        if (hdAsked != ourAsked) d += " asked HD [" + (hdAsked.empty() ? "" : hdAsked[0]) + "] ours " +
                                     std::to_string(ourAsked.size());
        handled += hdRet != 0;
        asked += !hdAsked.empty();
        const bool moved = std::memcmp(&ha, &a, sizeof a) || std::memcmp(&hb, &b, sizeof b);
        changed += moved;
        if (moved) ++byMode[size_t(mode & 0xf)];
        if (!d.empty() && ++bad <= 12)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(it) + " mode " + std::to_string(mode) + " slot " +
                           std::to_string(slot) + " owner " + std::to_string(owner) + " current " +
                           std::to_string(current) + " mode1 " + std::to_string(mode1) + " other " +
                           std::to_string(hasOther) + " army" + ArmyText(a.types, a.counts) + " other" +
                           ArmyText(b.types, b.counts) + ":" + d);
    }
    std::printf("HdQam_Dispatch: %d cases, %d handled, %d changed an army, %d asked, %d refused\n", cases, handled,
                changed, asked, refused);
    CHECK_EQ(bad, 0);
    CHECK(changed > cases / 8);
    CHECK(refused < cases / 20);
    CHECK(asked > 0);
}

// FUN_010c95d0 (the town / garrison windows' commands 10 / 11) and FUN_010c8a90 (swap two slots of one army).
TEST(HdQam_MoveAllButOne) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    hd::OriginalWith original({});
    std::mt19937 r(5102);
    using AllButOne = int32_t(__stdcall*)(void*, int32_t, void*, int32_t);
    using Swap = void(__stdcall*)(void*, int32_t, int32_t);
    int bad = 0, moved = 0;
    for (int it = 0; it < 20000; ++it) {
        ImageArmy a, b;
        const int kinds = 1 + int(r() % 3);
        RandomArmy(r, a.types, a.counts, kinds);
        RandomArmy(r, b.types, b.counts, kinds);
        const int32_t i = int32_t(r() % 7), j = int32_t(r() % 7);
        ImageArmy ha = a, hb = b, oa = a, ob = b;
        std::string d;
        if (it % 2 == 0) {
            const int32_t hdRet = reinterpret_cast<AllButOne>(HdSod() + kAllButOneRva)(hb.types, j, ha.types, i);
            const int32_t ourRet =
                qam::MoveAllButOne(h3::town::ArmyRef{ob.types, ob.counts}, j, h3::town::ArmyRef{oa.types, oa.counts}, i);
            if (hdRet != ourRet) d += " return";
            moved += hdRet != 0;
        } else {
            reinterpret_cast<Swap>(HdSod() + kExchangeRva)(ha.types, i, j);
            qam::Exchange(h3::town::ArmyRef{oa.types, oa.counts}, i, h3::town::ArmyRef{oa.types, oa.counts}, j);
        }
        if (std::memcmp(&ha, &oa, sizeof ha) || std::memcmp(&hb, &ob, sizeof hb))
            d += " armies HD" + ArmyText(ha.types, ha.counts) + " /" + ArmyText(hb.types, hb.counts) + " ours" +
                 ArmyText(oa.types, oa.counts) + " /" + ArmyText(ob.types, ob.counts);
        if (!d.empty() && ++bad <= 10) test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + ":" + d);
    }
    std::printf("HdQam_MoveAllButOne: %d moved\n", moved);
    CHECK_EQ(bad, 0);
    CHECK(moved > 0);
}

namespace {
// The recruit window's AutoSet (HD.SoD 0x01038d30 open, 0x01038b20 main, 0x01038a00 set).
constexpr uint32_t kRecruitWindow = 0x69d638, kRecruitUpdate = 0x5507a0;
constexpr uint32_t kRecruitMain = 0x550d40;
constexpr uint32_t kRecruitOpenRva = 0x38d30, kRecruitMainRva = 0x38b20, kOffscreenRva = 0xca1e0;
constexpr uint32_t kMgrSelected = 0x58, kMgrMaxAvail = 0xac, kMgrNumberToBuy = 0xb8;
constexpr int32_t kMaxButton = 0x214, kCreature0 = 0x21a;

}  // namespace

// HD's AutoSet hooks against qam::RecruitClamp / RecruitMaxToggle / RecruitKeepOnSwitch composed as
// RecruitManager::Open / Main compose them: the window's amount after opening (Max 0 / 1), after the Max button and
// after a click on another creature (the original main simulated: Max sets all, a new creature sets 0 and its own
// maximum); the slider and the accept button follow the amount, one update(0, -1) and one draw per set.
TEST(HdRecruit_AutoSet) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const uint32_t savedWindow = At<uint32_t>(kRecruitWindow), savedTown = At<uint32_t>(kTownManager);
    const int32_t savedMax = *HdVar("HD.UI.RecruitDlg.AutoSet.Max");
    hd::OriginalWith original({});
    calltrap::Traps traps;
    std::vector<uint8_t> mgr(0x100, 0);
    auto field = [&](uint32_t off) -> int32_t& { return *reinterpret_cast<int32_t*>(mgr.data() + off); };
    int32_t slider = -100, accept = -100, updates = 0, draws = 0, origCalls = 0, badUpdate = 0;
    int32_t nextMax = 0, mainResult = 1;
    std::vector<void*> sliderVt(32, nullptr), acceptVt(32, nullptr), windowVt(32, nullptr);
    sliderVt[0x38 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call& c) { slider = c.I(0); return 0u; });
    acceptVt[0x24 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call& c) { accept = c.I(0) & 0xff; return 0u; });
    windowVt[0x14 / 4] = traps.Thunk(3, Conv::Callee, [&](const Call&) { ++draws; return 0u; });
    void* sliderObj[1] = {sliderVt.data()};
    void* acceptObj[1] = {acceptVt.data()};
    std::vector<void*> window(32, nullptr);
    window[0] = windowVt.data();
    window[0x50 / 4] = acceptObj;
    window[0x58 / 4] = sliderObj;
    At<uint32_t>(kRecruitWindow) = U(window.data());
    At<uint32_t>(kTownManager) = 0;
    traps.Add(kRecruitUpdate, 2, Conv::Callee, [&](const Call& c) {
        ++updates;
        if (c.I(0) != 0 || c.I(1) != -1) ++badUpdate;
        return 0u;
    });
    // FUN_010ca1e0 (the window's offscreen bitmaps, screen only): HD's code page made writable for the trap.
    DWORD oldProtect = 0;
    VirtualProtect(HdSod() + kOffscreenRva, 16, PAGE_EXECUTE_READWRITE, &oldProtect);
    traps.Add(U(HdSod() + kOffscreenRva), 2, Conv::Callee, [](const Call&) { return 0u; });
    // recruitUnit::main simulated: Max (deselect, not right) sets all; a click on another creature (select, not
    // right) picks it, sets 0 and the creature's maximum.
    void* origMain = traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        ++origCalls;
        const int32_t* msg = reinterpret_cast<const int32_t*>(uintptr_t(c.A(0)));
        const bool right = (msg[3] & 0x200) != 0;
        if (msg[0] == 0x200 && msg[1] == 0xd && msg[2] == kMaxButton && !right) field(kMgrNumberToBuy) = field(kMgrMaxAvail);
        if (msg[0] == 0x200 && msg[1] == 0xc && msg[2] >= kCreature0 && msg[2] < kCreature0 + 4 && !right &&
            field(kMgrSelected) != msg[2] - kCreature0) {
            field(kMgrSelected) = msg[2] - kCreature0;
            field(kMgrNumberToBuy) = 0;
            field(kMgrMaxAvail) = nextMax;
        }
        return uint32_t(mainResult);
    });
    FakeHook mainHook(traps, origMain);
    using Handler = int32_t(__stdcall*)(void*, void*, void*);
    const Handler hdMain = reinterpret_cast<Handler>(HdSod() + kRecruitMainRva);
    const Handler hdOpen = reinterpret_cast<Handler>(HdSod() + kRecruitOpenRva);
    traps.Add(kRecruitMain, 1, Conv::Callee, [&](const Call& c) {
        return uint32_t(hdMain(&mainHook, reinterpret_cast<void*>(uintptr_t(c.ecx)), reinterpret_cast<void*>(uintptr_t(c.A(0)))));
    });
    void* origOpen = traps.Thunk(1, Conv::Callee, [&](const Call&) {
        field(kMgrNumberToBuy) = 0;  // recruitUnit::open starts at 0
        return 0u;
    });
    FakeHook openHook(traps, origOpen);
    std::mt19937 r(5103);
    const int32_t maxima[] = {-3, -1, 0, 1, 2, 3, 7, 50, 1000, INT32_MAX};
    auto randomMax = [&]() { return r() % 3 == 0 ? maxima[r() % 10] : int32_t(r() % 12); };
    int bad = 0, cases = 0;
    for (int it = 0; it < 6000; ++it, ++cases) {
        const int kind = it % 3;
        const int32_t maxAvail = randomMax();
        nextMax = randomMax();
        mainResult = r() % 4 == 0 ? 2 : 1;
        const int32_t n0 = r() % 3 == 0 ? maxAvail : int32_t(r() % 14) - 2;
        const int32_t selected = int32_t(r() % 4);
        const bool maxOn = r() % 2 != 0;
        const uint32_t qual = r() % 4 == 0 ? 0x200u : r() % 3 == 0 ? 1u : 0u;
        std::fill(mgr.begin(), mgr.end(), uint8_t(0));
        field(kMgrMaxAvail) = maxAvail;
        field(kMgrNumberToBuy) = n0;
        field(kMgrSelected) = selected;
        *HdVar("HD.UI.RecruitDlg.AutoSet.Max") = maxOn ? 1 : 0;
        slider = accept = -100;
        updates = draws = origCalls = 0;
        int32_t msg[8] = {0x200, 0, 0, int32_t(qual), 0, 0, 0, 0};
        int32_t hdRet = 0;
        // Ours.
        int32_t n = n0, sets = 0, ourOrig = 0, ourRet = 0;
        const auto set = [&](int32_t v, int32_t m) {
            n = qam::RecruitClamp(v, m);
            ++sets;
        };
        if (kind == 0) {
            hdRet = hdOpen(&openHook, mgr.data(), msg);
            n = 0;  // the original open
            const int32_t keep = qam::RecruitMaxToggle(n, maxAvail);
            n = maxAvail;  // the original main's Max
            ourOrig = 1;
            set(keep, maxAvail);
            set(maxOn ? maxAvail : 1, maxAvail);
        } else if (kind == 1) {
            msg[1] = 0xd;
            msg[2] = kMaxButton;
            hdRet = hdMain(&mainHook, mgr.data(), msg);
            ourRet = 1;
            if (!(qual & 0x200)) {
                const int32_t keep = qam::RecruitMaxToggle(n, maxAvail);
                n = maxAvail;
                ourOrig = 1;
                set(keep, maxAvail);
            }
        } else {
            const int32_t k = int32_t(r() % 4);
            msg[1] = 0xc;
            msg[2] = kCreature0 + k;
            hdRet = hdMain(&mainHook, mgr.data(), msg);
            ourOrig = 1;
            ourRet = mainResult;
            if (!(qual & 0x200) && selected != k) {
                const int32_t keep = qam::RecruitKeepOnSwitch(n);
                n = 0;
                set(keep, nextMax);
            }
        }
        std::string d;
        if (field(kMgrNumberToBuy) != n) d += " amount HD " + std::to_string(field(kMgrNumberToBuy)) + " ours " + std::to_string(n);
        if (origCalls != ourOrig) d += " original calls " + std::to_string(origCalls);
        if (kind != 0 && hdRet != ourRet) d += " return " + std::to_string(hdRet);
        if (updates != sets || draws != sets) d += " updates " + std::to_string(updates) + " draws " + std::to_string(draws);
        if (sets && (slider != n || accept != (n != 0 ? 1 : 0))) d += " slider / accept";
        if (!d.empty() && ++bad <= 10)
            test::Fail(__FILE__, __LINE__,
                       "kind " + std::to_string(kind) + " max " + std::to_string(maxAvail) + " n " + std::to_string(n0) +
                           " next " + std::to_string(nextMax) + " qual " + std::to_string(qual) + ":" + d);
    }
    At<uint32_t>(kRecruitWindow) = savedWindow;
    At<uint32_t>(kTownManager) = savedTown;
    *HdVar("HD.UI.RecruitDlg.AutoSet.Max") = savedMax;
    std::printf("HdRecruit_AutoSet: %d cases\n", cases);
    CHECK_EQ(badUpdate, 0);
    CHECK_EQ(bad, 0);
}

TEST(HdTown_MainScripts) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    const int32_t savedMode = *HdVar("HD.Option.ArmyMngMode"), savedShow = *HdVar("HD.Town.ShowAvailableCreatures");
    *HdVar("HD.Town.ShowAvailableCreatures") = 0;
    hd::OriginalWith original({});
    if (HdAt(kTierTableRva) == 0) reinterpret_cast<void(__cdecl*)()>(HdSod() + kBuildTiersRva)();
    ImageCalls image(*o.port);
    Message passed;  // the message HD hands to the original
    FakeHook hook(image.traps, image.traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        ++image.originals;
        passed = RawMessage(Message()).Back(Message());
        std::memcpy(&passed, reinterpret_cast<const void*>(uintptr_t(c.A(0))), 24);
        return uint32_t(kOriginalReturn);
    }));
    using Handler = int32_t(__stdcall*)(void*, void*, void*);
    const Handler hdMain = reinterpret_cast<Handler>(HdSod() + kMainRva);
    std::mt19937 r(5104);
    std::map<int, int> refusedAt;
    int bad = 0, cases = 0, consumed = 0, passedOn = 0, moves = 0, opened = 0, armiesChanged = 0, refused = 0, asked = 0;
    const int n = test::Cases(2400);
    for (int c = 0; c < n && bad < 10; ++c) {
        const int local = int(r() % 8), current = r() % 10 == 0 ? (local + 1) % 8 : local;
        const int net = r() % 10 == 0 ? (local + 1) % 8 : local;
        RandomGame(r, o, local);
        o.world.localPlayer = o.world.watchPlayer = local;
        o.world.currentPlayer = current;
        o.world.netLocalPlayer = net;
        o.world.townToView = 0;
        if (o.game.towns[0].owner != local && o.game.playerTowns[size_t(local)].count == 0) continue;
        h3::mod::Current().hd.quickArmyMode = r() % 2 != 0;
        *HdVar("HD.Option.ArmyMngMode") = h3::mod::Current().hd.quickArmyMode ? 1 : 0;
        const GameCase before = Save(o.game);
        const Selection sel = RandomSelection(r, o.game, false);
        const Message msg = RandomMessage(r, false);
        const int answer = r() % 2 ? 0x7805 : 0x7806;
        // One run of ours: the screen opened over the case, the selection put, the message handled by `run`.
        struct Result {
            int ret = 0;
            std::string armies, heroes;
            Selection sel;
            std::vector<std::string> windows, calls;
            int dialogs = 0, marketCount = 0, marketHero = -1, command = 0;
            bool refused = false;
            int refusedAt = 0;
        };
        const auto ours = [&](const Message& in, bool originalOnly, bool image0) {
            Result res;
            Load(o.game, before);
            Contexts ctx(o, local, current);
            o.world.refused = o.world.crashed = false;
            sc::TownManager m(o.world, ctx.tw);
            m.Open();
            g_base = &m.Window();
            Put(m, sel);
            if (image0) {
                image.image.Build(o.game, 0, m, nullptr);
                image.image.PutSelection(sel);
            }
            o.windows.clear();
            o.host.dialogs.clear();
            o.host.calls.clear();
            o.host.answers.assign(4, answer);
            o.st.input->head = o.st.input->tail = 0;
            Message work = in;
            res.ret = originalOnly ? Access::MainOriginal(m, work) : m.Main(work);
            res.refused = o.world.refused;
            res.refusedAt = o.world.refusedAt;
            res.armies = "garrison" + StripArmy(m.garrisonStrip.get()) + " hero" + StripArmy(m.heroStrip.get());
            res.heroes = std::to_string(o.game.towns[0].garrisonHero) + " " + std::to_string(o.game.towns[0].visitingHero);
            res.sel = Get(m);
            res.windows = o.windows;
            res.calls = o.host.calls;
            res.dialogs = int(o.host.dialogs.size());
            res.marketCount = ctx.market.count, res.marketHero = ctx.market.hero;
            res.command = m.command;
            m.Close();
            g_base = nullptr;
            return res;
        };
        const Result mine = ours(msg, false, true);
        image.Start(local, net, current);
        image.answer = answer;
        *reinterpret_cast<int32_t*>(&image.wm[0x38]) = -1;
        RawMessage raw(msg);
        const int32_t hdRet = hdMain(&hook, image.image.mgr.data(), raw.v);
        if (mine.refused) {
            ++refused;
            ++refusedAt[mine.refusedAt];
            continue;
        }
        ++cases;
        const Selection hdSel = image.image.GetSelection();
        const std::string hdArmies = "garrison" + image.image.Army(1) + " hero" + image.image.Army(2);
        std::string d;
        const auto has = [&](const char* e) {
            return std::find(image.events.begin(), image.events.end(), e) != image.events.end();
        };
        const bool post = msg.id == 1 && (msg.codeX == 0x22 || msg.codeX == 0x30 || msg.codeX == 0x44);
        if (image.originals && !post) {
            ++passedOn;
            const Result orig = ours(passed, true, false);
            if (mine.ret != orig.ret) d += " return " + std::to_string(mine.ret) + " original's " + std::to_string(orig.ret);
            if (mine.armies != orig.armies) d += " armies " + mine.armies + " original's " + orig.armies;
            if (mine.sel.Text() != orig.sel.Text()) d += " selection" + mine.sel.Text() + " original's" + orig.sel.Text();
            if (mine.heroes != orig.heroes || mine.calls != orig.calls || mine.dialogs != orig.dialogs ||
                mine.command != orig.command)
                d += " calls";
        } else {
            ++consumed;
            if (mine.ret != hdRet) d += " return " + std::to_string(mine.ret) + " HD " + std::to_string(hdRet);
            const bool move = has("to garrison") || has("from garrison") || has("swap");
            const auto& t0 = before.towns[0];
            if (move) {
                ++moves;
                const std::string want = has("swap") ? std::to_string(t0.visitingHero) + " " + std::to_string(t0.garrisonHero)
                                         : has("to garrison") ? std::to_string(t0.visitingHero) + " -1"
                                                              : "-1 " + std::to_string(t0.garrisonHero);
                if (mine.heroes != want && mine.dialogs == 0) d += " heroes " + mine.heroes + " HD " + want;
            } else {
                if (mine.heroes != std::to_string(t0.garrisonHero) + " " + std::to_string(t0.visitingHero)) d += " heroes moved";
                if (mine.armies != hdArmies) d += " armies " + mine.armies + " HD " + hdArmies;
                if (mine.dialogs != int(has("dialog"))) d += " dialogs " + std::to_string(mine.dialogs);
                asked += has("dialog");
                armiesChanged += hdArmies != GameArmies(o.game, 0, -1, -1) && !image.events.size();
            }
            if (mine.sel.Text() != hdSel.Text()) d += " selection" + mine.sel.Text() + " HD" + hdSel.Text();
            const bool window = has("thieves") || has("market");
            if (mine.windows.empty() == window) d += window ? " HD opened a window" : " window " + mine.windows[0];
            opened += window;
            if (has("market")) {
                const uint32_t h = At<uint32_t>(kMkHero);
                const int hero = h ? int((h - U(image.image.Hero(0))) / h3::game::kHeroStateSize) : -1;
                if (At<int32_t>(kMkCount) != mine.marketCount || hero != mine.marketHero) d += " market";
            }
        }
        if (!d.empty()) {
            ++bad;
            std::string ev;
            for (const auto& e : image.events) ev += " " + e;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " " + MsgText(msg) + sel.Text() + " HD:" + ev +
                                               " originals " + std::to_string(image.originals) + ":" + d);
        }
    }
    *HdVar("HD.Option.ArmyMngMode") = savedMode;
    *HdVar("HD.Town.ShowAvailableCreatures") = savedShow;
    o.world.netLocalPlayer = -1;
    std::printf("HdTown_MainScripts: %d cases, %d consumed, %d passed on, %d hero moves, %d windows, %d questions, %d refused\n",
                cases, consumed, passedOn, moves, opened, asked, refused);
    for (const auto& [line, times] : refusedAt) std::printf("  refused at line %d: %d\n", line, times);
    CHECK_EQ(bad, 0);
    CHECK(consumed > cases / 5 && passedOn > cases / 10 && moves > 0 && opened > 0);
    CHECK(refused < n / 20);
}

// setArmyCommand's and doCommand's hooks in the town screen and in the garrison window (its handler's scripts too).
TEST(HdTown_Commands) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    const int32_t savedMode = *HdVar("HD.Option.ArmyMngMode");
    hd::OriginalWith original({});
    if (HdAt(kTierTableRva) == 0) reinterpret_cast<void(__cdecl*)()>(HdSod() + kBuildTiersRva)();
    ImageCalls image(*o.port);
    Message passed;
    const auto count = [&](const Call&) { return ++image.originals, uint32_t(kOriginalReturn); };
    FakeHook hookSet(image.traps, image.traps.Thunk(2, Conv::Callee, count));
    FakeHook hookDo(image.traps, image.traps.Thunk(3, Conv::Callee, count));
    FakeHook hookWindow(image.traps, image.traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        ++image.originals;
        std::memcpy(&passed, reinterpret_cast<const void*>(uintptr_t(c.A(0))), 24);
        return uint32_t(kOriginalReturn);
    }));
    const auto hdSet = reinterpret_cast<void(__stdcall*)(void*, void*, int32_t, int32_t)>(HdSod() + kSetArmyRva);
    const auto hdDo = reinterpret_cast<void(__stdcall*)(void*, void*, int32_t, int32_t, void*)>(HdSod() + kDoCommandRva);
    const auto hdWindow = reinterpret_cast<int32_t(__stdcall*)(void*, void*, void*)>(HdSod() + kGarrisonRva);
    std::mt19937 r(5105);
    std::map<int, int> refusedAt;
    int bad = 0, cases = 0, offered = 0, blocked = 0, allButOne = 0, consumed = 0, passedOn = 0, refused = 0;
    const int n = test::Cases(10000);
    for (int c = 0; c < n && bad < 10; ++c) {
        const bool garrison = r() % 2 != 0;
        const int local = int(r() % 8), current = r() % 10 == 0 ? (local + 1) % 8 : local;
        const int net = r() % 10 == 0 ? (local + 1) % 8 : local;
        RandomGame(r, o, local);
        o.world.localPlayer = o.world.watchPlayer = local;
        o.world.currentPlayer = current;
        o.world.netLocalPlayer = net;
        o.world.townToView = 0;
        if (o.game.playerTowns[size_t(local)].count == 0) continue;
        if (garrison && o.game.towns[0].visitingHero == -1) continue;
        // Half the cases: the visiting hero with one stack left (setArmyCommand's offer).
        auto& t = o.game.towns[0];
        if (r() % 2 && t.visitingHero != -1) {
            auto& h = o.game.heroes[size_t(t.visitingHero)];
            const int keep = int(r() % 7);
            for (int k = 0; k < 7; ++k)
                if (k != keep) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
        }
        h3::mod::Current().hd.quickArmyMode = r() % 2 != 0;
        *HdVar("HD.Option.ArmyMngMode") = h3::mod::Current().hd.quickArmyMode ? 1 : 0;
        Selection sel = RandomSelection(r, o.game, garrison);
        const int what = int(r() % 3);  // 0 setArmyCommand, 1 doCommand, 2 the garrison window's handler
        // Most of setArmyCommand's (and some of doCommand's) cases: the hero's stack onto the other strip, half of them
        // onto a slot of its kind.
        if (t.visitingHero != -1 && what < 2 && r() % 4) {
            const auto& h = o.game.heroes[size_t(t.visitingHero)];
            const int to = int(r() % 7);
            int from = int(r() % 7);
            for (int k = 0; k < 7 && h.armyTypes[from] == -1; ++k) from = (from + 1) % 7;
            if (h.armyTypes[from] != -1) {
                sel.strip[0] = sel.strip[1] = 2, sel.index[0] = sel.index[1] = from;
                sel.strip[2] = 1, sel.index[2] = to;
                sel.current[0] = -2, sel.current[1] = from;
                if (r() % 2 && (garrison || t.garrisonHero == -1)) t.garrisonTypes[to] = h.armyTypes[from], t.garrisonCounts[to] = 5;
            }
        }
        if (what == 2 && !garrison) continue;
        const GameCase before = Save(o.game);
        static const int kCommands[] = {4, 7, 9, 10, 11, 0, 3};
        const int command = kCommands[r() % 7];
        const bool split = r() % 4 == 0;
        const Message msg = RandomMessage(r, true);
        const int answer = r() % 2 ? 0x7805 : 0x7806;
        // The slots the hooks index through their strips: the game always has both set there.
        if (what == 0 && (sel.index[1] < 0 || sel.index[2] < 0)) continue;
        const int garrisonOwner = r() % 4 ? local : -1;
        int ourRet = 0;
        bool handled = false;
        Selection ourSel;
        std::string ourArmies, d;
        int ourCommand = -5, ourDialogs = 0;
        std::string ourStatus;
        int32_t top[14];
        const auto with = [&](bool originalOnly, bool image0, const Message& in) {
            Load(o.game, before);
            std::memcpy(top, o.game.towns[0].garrisonTypes, 28);
            std::memcpy(top + 7, o.game.towns[0].garrisonCounts, 28);
            o.world.refused = o.world.crashed = false;
            o.windows.clear();
            o.host.dialogs.clear();
            o.host.answers.assign(4, answer);
            static int32_t hdTop[14];
            std::memcpy(hdTop, top, sizeof top);
            const auto run = [&](auto& m, auto& target) {
                Put(m, sel);
                m.command = -5;
                m.statusText.clear();
                if (image0) {
                    image.image.Build(o.game, garrison ? -1 : 0, m, garrison ? hdTop : nullptr);
                    image.image.PutSelection(sel);
                    image.image.M<int32_t>(0x19c) = -5;
                }
                if (what == 0) handled = Access::SetArmy(target, split);
                if (what == 1) handled = Access::DoCommand(target, command);
                ourSel = Get(m);
                ourArmies = StripArmy(m.garrisonStrip.get()) + " /" + StripArmy(m.heroStrip.get());
                ourCommand = m.command;
                ourStatus = m.statusText;
                ourDialogs = int(o.host.dialogs.size());
            };
            if (garrison) {
                sc::GarrisonManager gm;
                sc::GarrisonWindow w(o.world, gm, o.game.towns[0].visitingHero, garrisonOwner, h3::town::ArmyRef{top, top + 7});
                g_base = &w;
                if (what == 2) {
                    Put(gm, sel);
                    if (image0) {
                        image.image.Build(o.game, -1, gm, hdTop);
                        image.image.PutSelection(sel);
                    }
                    Message work = in;
                    ourRet = originalOnly ? Access::WindowOriginal(w, work) : w.WindowHandler(work);
                    ourSel = Get(gm);
                    ourArmies = StripArmy(gm.garrisonStrip.get()) + " /" + StripArmy(gm.heroStrip.get());
                    ourDialogs = int(o.host.dialogs.size());
                } else {
                    run(gm, w);
                }
                g_base = nullptr;
            } else {
                Contexts ctx(o, local, current);
                sc::TownManager m(o.world, ctx.tw);
                m.Open();
                g_base = &m.Window();
                run(m, m);
                m.Close();
                g_base = nullptr;
            }
        };
        with(false, true, msg);
        const bool ourRefused = o.world.refused;
        if (ourRefused) ++refusedAt[o.world.refusedAt];
        // A garrison window's hero moves read the NULL town in HD's handler (ours: the crash refusal); 10 / 11 come only
        // from a complete selection.
        if (ourRefused || (what == 1 && (command == 10 || command == 11) &&
                           (sel.index[1] < 0 || sel.index[2] < 0 || !sel.strip[1] || !sel.strip[2]))) {
            ++refused;
            continue;
        }
        image.Start(local, net, current);
        image.answer = answer;
        if (what == 0) hdSet(&hookSet, image.image.mgr.data(), split, 0);  // joinDialog: only handed on
        if (what == 1) hdDo(&hookDo, image.image.mgr.data(), command, garrison, nullptr);
        RawMessage raw(msg);
        int32_t hdRet = 0;
        if (what == 2) hdRet = hdWindow(&hookWindow, nullptr, raw.v);
        ++cases;
        const std::string hdArmies = image.image.Army(1) + " /" + image.image.Army(2);
        if (what == 2) {
            const bool post = msg.id == 1 && msg.codeX == 0x44;
            if (image.originals && !post) {
                ++passedOn;
                const int ret = ourRet, dialogs = ourDialogs;
                const Selection s = ourSel;
                const std::string a = ourArmies;
                with(true, false, passed);
                if (ret != ourRet || dialogs != ourDialogs || s.Text() != ourSel.Text() || a != ourArmies)
                    d += " not as the original: return " + std::to_string(ret) + " / " + std::to_string(ourRet) + s.Text() +
                         " /" + ourSel.Text();
            } else {
                ++consumed;
                if (ourRet != hdRet) d += " return " + std::to_string(ourRet) + " HD " + std::to_string(hdRet);
                if (ourArmies != hdArmies) d += " armies" + ourArmies + " HD" + hdArmies;
                if (ourSel.Text() != image.image.GetSelection().Text())
                    d += " selection" + ourSel.Text() + " HD" + image.image.GetSelection().Text();
                if (ourDialogs != int(image.events.size())) d += " dialogs";
            }
        } else {
            if (handled != (image.originals == 0)) d += handled ? " ours handled" : " HD handled";
            if (ourArmies != hdArmies) d += " armies" + ourArmies + " HD" + hdArmies;
            if (what == 0) {
                const std::string status = reinterpret_cast<const char*>(&image.image.mgr[0x144]);
                offered += handled;
                if (ourCommand != image.image.M<int32_t>(0x19c)) d += " command " + std::to_string(ourCommand);
                if (ourStatus != status) d += " text '" + ourStatus + "' HD '" + status + "'";
            } else {
                if (ourSel.Text() != image.image.GetSelection().Text())
                    d += " selection" + ourSel.Text() + " HD" + image.image.GetSelection().Text();
                (command >= 10 ? allButOne : blocked) += handled;
            }
        }
        if (!d.empty()) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (garrison ? " garrison" : " town") + " what " +
                                               std::to_string(what) + " command " + std::to_string(command) + " " +
                                               MsgText(msg) + sel.Text() + ":" + d);
        }
    }
    *HdVar("HD.Option.ArmyMngMode") = savedMode;
    o.world.netLocalPlayer = -1;
    std::printf("HdTown_Commands: %d cases, %d offers, %d blocked, %d all but one, window %d consumed %d passed on, %d refused\n",
                cases, offered, blocked, allButOne, consumed, passedOn, refused);
    for (const auto& [line, times] : refusedAt) std::printf("  refused at line %d: %d\n", line, times);
    CHECK_EQ(bad, 0);
    CHECK(offered > 20 && blocked > 0 && allButOne > 0 && consumed > 0 && passedOn > 0);
}

// Town.ShowAvailableCreatures: the panel's texts after setBonusDisplay (0x0100c870) and the status line over them; the
// pack ExchangeHeroesCastle's E key and the town list's quick view with no town in the cell.
TEST(HdTown_ShowAvailable) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    const int32_t savedShow = *HdVar("HD.Town.ShowAvailableCreatures");
    *HdVar("HD.Town.ShowAvailableCreatures") = 1;
    hd::OriginalWith original({});
    ImageCalls image(*o.port);
    FakeHook hook(image.traps, image.traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++image.originals, 1u; }));
    const auto hdBonus = reinterpret_cast<int32_t(__stdcall*)(void*, void*, void*)>(HdSod() + kBonusRva);
    const auto hdMain = reinterpret_cast<int32_t(__stdcall*)(void*, void*, void*)>(HdSod() + kMainRva);
    std::vector<int32_t> built;
    std::string builtFont;
    FakeHook textHook(image.traps, image.traps.Thunk(11, Conv::Callee, [&](const Call& c) {
        built = {c.I(0), c.I(1), c.I(2), c.I(3), c.I(6), c.I(7), c.I(8), c.I(9)};
        builtFont = reinterpret_cast<const char*>(uintptr_t(c.A(5)));
        return 0u;
    }));
    const auto hdText = reinterpret_cast<void(__stdcall*)(void*, void*, int, int, int, int, const char*, const char*, int, int,
                                                          int, int, int)>(HdSod() + kPanelTextRva);
    std::mt19937 r(5106);
    int bad = 0, cases = 0, hovers = 0, meetings = 0, quick = 0;
    std::string sample;
    const int n = test::Cases(600);
    for (int c = 0; c < n && bad < 10; ++c) {
        const int local = int(r() % 8);
        RandomGame(r, o, local);
        o.world.localPlayer = o.world.watchPlayer = o.world.currentPlayer = local;
        o.world.netLocalPlayer = -1;
        o.world.townToView = 0;
        if (o.game.playerTowns[size_t(local)].count == 0) continue;
        const GameCase before = Save(o.game);
        std::string d;
        // The texts the original leaves (the option off), then ours with the option.
        std::array<std::string, 8> plain;
        std::array<std::array<int32_t, 7>, 8> place{};  // the original's TextWidget: x, y, w, h, color, id, justify
        o.world.refused = false;
        h3::mod::Current().hd.showAvailable = false;
        {
            Contexts ctx(o, local, local);
            sc::TownManager m(o.world, ctx.tw);
            m.Open();
            for (size_t k = 0; k < 8; ++k) {
                const auto* w = m.Window().growthBonusText[k];
                plain[k] = w->text;
                place[k] = {w->x, w->y, w->width, w->height, w->color, w->id, int32_t(w->justify)};
            }
            m.Close();
        }
        Load(o.game, before);
        h3::mod::Current().hd.showAvailable = true;
        h3::mod::Current().ours.exchangeHeroes = true;
        h3::mod::Current().hd.fixTownQuickView = true;
        Contexts ctx(o, local, local);
        sc::TownManager m(o.world, ctx.tw);
        m.Open();
        g_base = &m.Window();
        if (o.world.refused) {
            m.Close();
            continue;
        }
        ++cases;
        image.image.Build(o.game, 0, m, nullptr);
        std::memcpy(&image.image.mgr[0x1cc], m.state.currentDwelling.data(), m.state.currentDwelling.size());
        image.Start(local, local, local);
        for (size_t k = 0; k < 8; ++k) image.widgetText[k] = plain[k], image.widgetObj[k][0x34 / 4] = U(plain[k].c_str());
        hdBonus(&hook, image.windowObj.data(), image.image.Town(0));
        // The texts' constructor call through HD's hook (0x0100c680): what HD hands to the original TextWidget is what
        // our widget holds (the font's and the widget's pixels: Diff_Font_Draw, Diff_Ui*).
        for (size_t k = 0; k < 8; ++k) {
            const auto& p = place[k];
            built.clear();
            hdText(&textHook, nullptr, p[0], p[1], p[2], p[3], "", "smalfont.fnt", p[4], p[5], p[6], 0, 8);
            const auto* w = m.Window().growthBonusText[k];
            const std::vector<int32_t> mine = {w->x, w->y, w->width, w->height, w->color, w->id, int32_t(w->justify), w->backColor};
            if (built != mine || builtFont != "tiny.fnt" || w->font != o.st.ui.GetFont("tiny.fnt")) d += " widget " + std::to_string(k);
        }
        const int32_t* growth = reinterpret_cast<const int32_t*>(HdSod() + kGrowthRva);
        for (size_t k = 0; k < 8; ++k) {
            const auto* w = m.Window().growthBonusText[k];
            if (w->text != image.widgetText[k]) d += " text " + std::to_string(k) + " '" + w->text + "' HD '" + image.widgetText[k] + "'";
            if (m.hdGrowth[k] != growth[k])
                d += " growth " + std::to_string(k) + " " + std::to_string(m.hdGrowth[k]) + " HD " + std::to_string(growth[k]);
        }
        // The status line over each cell. HD's text is of its language file: the creature's name in front and the
        // number are compared.
        for (int k = 0; k < 8 && d.empty(); ++k) {
            const auto* w = m.Window().growthBonusText[size_t(k)];
            Message msg;
            msg.id = 4;
            msg.mouseX = msg.codeX = w->x + 3;
            msg.mouseY = msg.codeY = w->y + 3;
            image.hover = m.Window().FindWidget(msg.mouseX, msg.mouseY);
            if (image.hover != 0xac + k) d += " hit " + std::to_string(image.hover);
            image.originals = 0;
            RawMessage raw(msg);
            image.widgetText[8].clear();
            hdMain(&hook, image.image.mgr.data(), raw.v);
            const std::string hd = image.widgetText[8];
            m.statusText = "none";
            m.Main(msg);
            const bool mineTold = m.statusText.find("{Growth: ") != std::string::npos;
            if (mineTold != (image.originals == 0)) d += " hover " + std::to_string(k);
            if (mineTold && d.empty()) {
                ++hovers;
                sample = hd;
                const std::string name = m.statusText.substr(0, m.statusText.find(". {"));
                if (hd.compare(0, name.size(), name) != 0 || hd.find(" " + std::to_string(m.hdGrowth[size_t(k)])) == std::string::npos)
                    d += " status '" + m.statusText + "' HD '" + hd + "'";
            }
        }
        // E: the heroes' meeting only with both heroes (the pack's 0x10001000).
        Message key;
        key.id = 2;
        key.codeX = 0x12;
        const auto& t = o.game.towns[0];
        const bool both = t.garrisonHero != -1 && t.visitingHero != -1;
        const int ret = m.Main(key);
        if (both != (ctx.meetings.size() == 1) || (both && (ctx.meetings[0] != std::make_pair(t.garrisonHero, t.visitingHero) || ret != 1)))
            d += " meeting";
        meetings += both;
        // A right click on a cell with -1 during another player's turn: nothing opens; with a town its quick view does.
        const int other = (local + 3) % 8;
        o.world.currentPlayer = other;
        o.game.playerTowns[size_t(other)].towns[0] = -1;
        o.game.playerTowns[size_t(other)].count = 0;
        Message right;
        right.id = 0x200;
        right.codeX = 14;
        right.codeY = 155;
        right.qualifier = 0x200;
        for (int code : {12, 14}) {
            right.codeX = code;
            o.host.calls.clear();
            Message work = right;
            m.Main(work);
            if (!o.host.calls.empty()) d += " quick view of no town";
            o.game.playerTowns[size_t(other)].towns[0] = 0;
            work = right;
            m.Main(work);
            quick += !o.host.calls.empty();
            o.game.playerTowns[size_t(other)].towns[0] = -1;
        }
        m.Close();
        g_base = nullptr;
        if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ":" + d);
    }
    *HdVar("HD.Town.ShowAvailableCreatures") = savedShow;
    std::printf("HdTown_ShowAvailable: %d cases, %d hovers (HD: '%s'), %d meetings, %d quick views\n", cases, hovers,
                sample.c_str(), meetings, quick);
    CHECK_EQ(bad, 0);
    CHECK(hovers > 0 && meetings > 0 && quick > 0);
}

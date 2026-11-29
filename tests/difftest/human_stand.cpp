#include "difftest/human_stand.h"

#include "h3/combat/next_army.h"
#include "h3/combat/siege.h"

using namespace h3::combat;
using combat_stand::AttackStand;
using combat_stand::Put32;
using combat_stand::Vp;
using h3mtest::At;
using h3mtest::U32At;

namespace human_stand {

namespace {

void __fastcall Stub0(void*, void*) {}
void __fastcall Stub1(void*, void*, int) {}
void __fastcall Stub2(void*, void*, int, int) {}
void __fastcall Stub6(void*, void*, int, int, int, int, int, int) {}

uint8_t* g_windowManager = nullptr;
std::vector<uint8_t> g_answers;
size_t g_nextAnswer = 0;
int g_dialogs = 0;
// normalDialog: a question (type 2) takes the next scripted answer (none left: decline).
void __fastcall ImageDialog(const char*, int type, int, int, int, int, int, int, int, int, int, int) {
    ++g_dialogs;
    if (type != 2) return;
    const bool yes = g_nextAnswer < g_answers.size() && g_answers[g_nextAnswer] != 0;
    ++g_nextAnswer;
    Put32(g_windowManager + 0x38, uint32_t(yes ? kDialogAccept : kDialogDecline));
}

int32_t I32(const uint8_t* p) { return int32_t(U32At(p)); }

}  // namespace

EntryPatch::EntryPatch(ref::Addr func, const void* thunk) : at_(At<uint8_t>(func)) {
    std::memcpy(saved_, at_, 5);
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
    at_[0] = 0xE9;
    std::memcpy(at_ + 1, &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}
EntryPatch::~EntryPatch() {
    std::memcpy(at_, saved_, 5);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

// H3_DEBUG_VEH set: every exception's code, address and the image return addresses on the stack go to stderr.
LONG CALLBACK DebugVeh(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "exception %08lx at %p:", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    for (int k = 0; k < 96; ++k)
        if (sp[k] >= 0x401000 && sp[k] < 0x640000) std::fprintf(stderr, " [%d]%08x", k, sp[k]);
    std::fprintf(stderr, "\n");
    return EXCEPTION_CONTINUE_SEARCH;
}

Patches::Patches() : windowManager_(0x100, 0) {
    static const bool veh = std::getenv("H3_DEBUG_VEH") && AddVectoredExceptionHandler(1, DebugVeh);
    (void)veh;

    const std::pair<ref::Addr, const void*> stubs[] = {
        {hc::kSetPointer, reinterpret_cast<const void*>(&Stub2)},
        {hc::kForceMouseMove, reinterpret_cast<const void*>(&Stub0)},
        {hc::kFlushInput, reinterpret_cast<const void*>(&Stub0)},
        {hc::kDrawFrame, reinterpret_cast<const void*>(&Stub6)},
        {hc::kUpdateGrid, reinterpret_cast<const void*>(&Stub2)},
        {hc::kViewArmy, reinterpret_cast<const void*>(&Stub2)},
        {hc::kViewTowers, reinterpret_cast<const void*>(&Stub1)},
        {hc::kNormalDialog, reinterpret_cast<const void*>(&ImageDialog)},
    };
    for (const auto& st : stubs) patches_.push_back(std::make_unique<EntryPatch>(st.first, st.second));
    uint32_t* wm = At<uint32_t>(hc::kWindowManager);
    savedWm_ = *wm;
    if (!*wm) *wm = uint32_t(uintptr_t(windowManager_.data()));
    g_windowManager = reinterpret_cast<uint8_t*>(uintptr_t(*wm));
    for (int k = 0; k < 4; ++k) std::memcpy(At<uint8_t>(hc::kLimits[k]), hc::kLimitValues[k], 16);
    Script({});
}
Patches::~Patches() {
    while (!patches_.empty()) patches_.pop_back();  // last first: a function patched twice gets its own bytes back
    *At<uint32_t>(hc::kWindowManager) = savedWm_;
}
void Patches::Script(const std::vector<uint8_t>& answers) {
    g_answers = answers;
    g_nextAnswer = 0;
    g_dialogs = 0;
}
int Patches::Dialogs() { return g_dialogs; }

// A point inside the hex (its centre, moved by up to 21 x 20 pixels).
void PointIn(std::mt19937& r, int32_t hex, int32_t& x, int32_t& y) {
    const int32_t row = hex / kHexColumns, col = hex % kHexColumns;
    x = col * 44 + 36 + (row & 1 ? 0 : 22) + int32_t(r() % 43) - 21;
    y = 112 + row * 42 + int32_t(r() % 41) - 20;
}

// processCombatMsg's mouse move onto the cell under (x, y) and the select there, with the image's functions.
void ImageClick(AttackStand& s, int32_t x, int32_t y) {
    uint8_t* cm = s.cm;
    const bool comp = ref::CallThis<uint8_t>(hc::kIsComputerNow, Vp(cm)) != 0;
    if ((I32(cm + 0x132c4) || *At<uint8_t>(hc::kGoSolo)) && comp) return;
    const int32_t h = ref::CallThis<int32_t>(hc::kGridIndex, Vp(cm), x, y);
    if (h == I32(cm + 0x132d4) && h != -1) {
        if (I32(cm + 0x132e0) == kCommandAttack) ref::CallThis<uint8_t>(hc::kMouseDir, Vp(cm), x, y, h);
    } else {
        Put32(cm + 0x132d4, uint32_t(h));
        Put32(cm + 0x132dc, uint32_t(-99));
        Put32(cm + 0x132e0, uint32_t(ref::CallThis<int32_t>(hc::kGetCommand, Vp(cm), h)));
        Put32(cm + 0x1342c, 6);
        if (I32(cm + 0x132e0) == kCommandAttack) {
            ref::CallThis<void>(hc::kDirections, Vp(cm), h);
            ref::CallThis<uint8_t>(hc::kMouseDir, Vp(cm), x, y, h);
        }
    }
    Put32(cm + 0x132dc, U32At(cm + 0x132e0));
    if (I32(cm + 0x132b4)) ref::CallThis<void>(hc::kDoCommand, Vp(cm), I32(cm + 0x132e0));
}

void WriteOptions(const CombatOptions& o) {
    uint8_t* config = At<uint8_t>(hc::kConfig);
    Put32(config + 0x3c, uint32_t(o.autoCreatures));
    Put32(config + 0x40, uint32_t(o.autoSpells));
    Put32(config + 0x44, uint32_t(o.catapult));
    Put32(config + 0x48, uint32_t(o.ballista));
    Put32(config + 0x4c, uint32_t(o.firstAidTent));
    *At<uint8_t>(hc::kGoSolo) = o.goSolo;
}

std::optional<bool> ChooseHumanTurn(std::mt19937& r, Battle& b, LoopInputs& in, const PathConstants& pk,
                                    const CombatContext& c, h3::Random& rng, HumanTurn& turn,
                                    TurnCounters& counters) {
    struct Hidden {
        Battle& b;
        ~Hidden() { b.field.hidden = true; }
    } hidden{b};
    b.field.hidden = false;
    ++counters.turns;
    ButtonInputs bin;
    bin.answers = in.answers;
    bin.gold = in.gold;
    bin.surrenderCost = &in.surrenderCost;
    const int32_t side = b.currentActiveSide;
    const BattleStack& cur = b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)});
    auto press = [&](int32_t button) -> std::optional<bool> {
        turn.inputs.push_back(HumanInput{button, 0, 0});
        ++counters.buttons;
        const std::optional<ButtonEffect> effect = PressButton(b, button, bin, c);
        if (!effect) return std::nullopt;
        if (*effect == ButtonEffect::GetControl) {
            turn.autoCombat = true;
            ++counters.autoOn;
            if (!GetControl(b, *in.search, *in.retreat, pk, c, rng)) return std::nullopt;
        } else if (*effect == ButtonEffect::EndPlacement) {
            turn.endPlacement = true;
            ++counters.endPlacements;
            b.field.hidden = true;  // replayed in a quick combat (the window's end of the placement is drawing)
            if (!ResetBattleRound(b, c, rng)) return std::nullopt;
            if (!NextArmy(b, true, in.heroes, *in.search, *in.retreat, pk, c, rng)) return std::nullopt;
        }
        return true;
    };
    for (int k = 0; k < 4; ++k) {
        const std::optional<bool> comp = IsComputerAction(b);
        if (!comp) return std::nullopt;
        if (*comp) return true;  // auto combat took over: the computer's choice in main
        const uint32_t pick = r() % 12;
        if (pick < 8) {  // a click
            int32_t hex = int32_t(r() % kHexCount);
            const int sd = pick < 4 ? 1 - side : side;
            if (pick < 6 && side >= 0 && side <= 1) {
                const StackRef t = combat_stand::PickStack(r, b, sd);
                if (!t.Null()) hex = b.At(t).position;
            } else if (pick == 6 && (cur.info.flags & (1u << 5)) && b.field.siege) {
                hex = kWallTargets[r() % kWallTargetCount].targetHex;
            }
            int32_t x, y;
            PointIn(r, hex, x, y);
            turn.inputs.push_back(HumanInput{0, x, y});
            ++counters.clicks;
            if (!ClickCell(b, *in.search, x, y, pk, c)) return std::nullopt;
            const int32_t command = b.combatCommand;
            ++counters.commands[size_t(command >= 0 && command <= 22 ? command : 0)];
        } else if (b.tacticsPhase) {
            if (!press(pick < 10 ? kButtonEndPlacement : kButtonPlacementWait)) return std::nullopt;
            if (turn.endPlacement) return true;
        } else {
            // The buttons the control panel enables (getControl): surrender with both heroes unless defending a
            // town, retreat with a hero (a defending town only for a Stronghold with its special building: left
            // out), wait outside the second phase.
            std::vector<int32_t> enabled = {kButtonDefend, kButtonAutoCombat};
            const bool both = b.field.heroes[0] && b.field.heroes[1];
            if (both && !(b.field.hasTown && side == 1)) enabled.push_back(kButtonSurrender);
            if (b.field.heroes[size_t(side)] && !(side == 1 && b.field.hasTown)) enabled.push_back(kButtonRetreat);
            if (!b.waitPhase) enabled.push_back(kButtonWait);
            if (!press(enabled[r() % enabled.size()])) return std::nullopt;
        }
        if (b.nextAction != 0 || turn.autoCombat) return true;
    }
    ++counters.fallbacks;
    return press(b.tacticsPhase ? kButtonPlacementWait : kButtonDefend);
}

void ReplayHumanTurn(AttackStand& s, const HumanTurn& turn) {
    uint32_t* quick = At<uint32_t>(combat_stand::ca::kQuickCombat);
    for (const HumanInput& in : turn.inputs) {
        if (in.button == kButtonEndPlacement) {
            uint32_t msg[8] = {0x200, 13, uint32_t(in.button), 0, 0, 0, 0, 0};
            ref::CallThis<int32_t>(hc::kProcessMsg, Vp(s.cm), Vp(msg));
            continue;
        }
        *quick = 0;
        if (in.button == 0) {
            ImageClick(s, in.x, in.y);
        } else if (in.button == kButtonAutoCombat) {
            // processCombatMsg's toggle: the flag and getControl (the control panel's buttons are drawing).
            Put32(s.cm + 0x132c4, U32At(s.cm + 0x132c4) ? 0u : 1u);
            if (U32At(s.cm + 0x132c4)) ref::CallThis<void>(hc::kGetControl, Vp(s.cm));
        } else {
            uint32_t msg[8] = {0x200, 13, uint32_t(in.button), 0, 0, 0, 0, 0};
            ref::CallThis<int32_t>(hc::kProcessMsg, Vp(s.cm), Vp(msg));
        }
        *quick = 1;
    }
}

}  // namespace human_stand

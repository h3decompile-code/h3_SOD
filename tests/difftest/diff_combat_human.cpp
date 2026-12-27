// Diff tests of the human side of a battle (h3/combat/human) on the shared stand (combat_stand.h): a visible battle
// (the quick combat option off) in the image, the image's own functions against ours.
#include <map>

#include "difftest/combat_stand.h"
#include "difftest/human_stand.h"
#include "h3/combat/human.h"
#include "h3/combat/siege.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/spell_hints.h"

using namespace combat_stand;

using namespace human_stand;

// The human side's control in a visible battle, ours against the image's on random battles (the shared stand's, the
// quick combat option off): isComputerAction(army) of every stack (the war machines, auto combat and its options,
// the solo seat, the players' human flags, the placement phase); getGridIndex on random points; a click on a cell
// (an enemy, an own stack, any cell, the castle's towers, the heroes) at a random point of it, as processCombatMsg's
// mouse move and select do it — getCommand, setCombatDirections and checkSetMouseDirection for an attack, then
// doCommand — and sometimes a second click on the same cell; the combat window's buttons through the image's
// processCombatMsg (defend, wait, retreat and surrender with scripted answers, the auto combat toggle with
// getControl). After each the combat manager, the heroes, g_surrenderCost, the dialogs and the RNG must match. The
// image's cursor, drawing, view windows and input calls are stubbed.
TEST(Diff_CombatHuman_Commands) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    uint8_t* config = At<uint8_t>(hc::kConfig);
    std::vector<uint8_t> savedConfig(config + 0x3c, config + 0x50);
    uint8_t* goSolo = At<uint8_t>(hc::kGoSolo);
    const uint8_t savedSolo = *goSolo;
    int32_t* costVar = At<int32_t>(hc::kSurrenderCost);
    const int32_t savedCost = *costVar;
    std::vector<uint8_t> savedPlayers(s.Game() + hc::kPlayers, s.Game() + hc::kPlayers + 8 * hc::kPlayerSize);
    *At<uint32_t>(ca::kQuickCombat) = 0;  // a visible battle (restored by the stand)
    Patches patches;

    std::mt19937 r(9091);
    std::mt19937 rc(9092);  // the catapult cases
    std::mt19937 re(9093);  // the two-hex stack at the grid's ends
    std::mt19937 rt(9094);  // the arrow towers
    h3::Random rng;
    Counter computer, grid, world, rngs, dialogs;
    int refused = 0, clicks = 0, again = 0, buttons = 0, placements = 0, sieges = 0, edges = 0, edgeRefused = 0;
    int towers = 0, towersRefused = 0;
    int commands[23] = {}, actions[13] = {}, pressed[8] = {};
    for (int it = 0; it < test::Cases(2400); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        f.hidden = false;
        f.hasMoat = 0;
        b.obstacles.clear();
        b.obstacleIndex.fill(-1);
        if (r() % 3 == 0) {  // a siege: the castle's towers and walls
            f.siege = int32_t(1 + r() % 3);
            f.hasTown = true;
            for (int32_t& wl : b.wallLevel) wl = int32_t(r() % 3);
            ++sieges;
        }
        // The players: side 0 player 0, side 1 player 1 (or none); human or computer, local or not.
        for (int k = 0; k < 2; ++k) {
            b.playerIds[size_t(k)] = k == 1 && r() % 5 == 0 ? -1 : k;
            const bool human = b.playerIds[size_t(k)] >= 0 && r() % 4 != 0;
            b.notAi[size_t(k)] = uint8_t(human);
            b.localHuman[size_t(k)] = uint8_t(human && r() % 4 != 0);
            w.heroes[k].owner = int8_t(k);
            w.heroes[k].bodyArtifacts[17].id = -1;  // no spellbook: getControl's doSpellAI casts nothing
            for (int sk : {10, 20, 27}) w.heroes[k].secSkill[sk] = int8_t(r() % 3 == 0 ? 0 : r() % 4);
        }
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = s.Game() + hc::kPlayers + p * hc::kPlayerSize;
            const int k = p < 2 && b.playerIds[size_t(p)] == p ? p : -1;
            pe[0xe2] = uint8_t(k >= 0 && b.notAi[size_t(k)]);
            pe[0xe1] = uint8_t(k >= 0 && b.localHuman[size_t(k)]);
            Put32(pe + 0xb4, uint32_t(r() % 3 ? r() % 200000 : r() % 3000));
        }
        CombatOptions& o = b.options;
        o.autoCreatures = int32_t(r() % 2);
        o.autoSpells = int32_t(r() % 2);
        o.catapult = int32_t(r() % 2);
        o.ballista = int32_t(r() % 2);
        o.firstAidTent = int32_t(r() % 2);
        o.goSolo = uint8_t(r() % 8 == 0);
        b.autoCombat = int32_t(r() % 4 == 0);
        b.autoRetreat = uint8_t(r() % 2);
        b.thisNetHasControl = 1;
        b.tacticsPhase = uint8_t(r() % 6 == 0);
        b.placementDepth = int32_t(r() % 2 ? 1 + r() % 3 : -int32_t(1 + r() % 3));
        placements += b.tacticsPhase;
        b.lastCellIndex = r() % 2 ? -1 : int32_t(r() % kHexCount);
        b.lastCommand = -99;
        b.combatCommand = int32_t(r() % 8);
        b.lastAttackCursor = 6;
        // The acting stack: a stack on the grid, now and then a war machine.
        const StackRef cur = PickStack(r, b, int(r() % 2));
        if (cur.Null()) continue;
        BattleStack& cs = b.At(cur);
        if (r() % 5 == 0) {
            static const int32_t kMachines[] = {0x91, 0x92, 0x93, 0x0d, 0x33, 0x86};
            cs.type = kMachines[r() % 6];
            cs.info = s.stats[size_t(cs.type)];
            cs.info.spellCharges = int32_t(r() % 3);
        }
        // The attacker's catapult in a siege (its own stream: the other cases stay as they were): getCommand's
        // bombard-wall arms at the keep, the upper tower and the wall targets.
        const bool catapultCase = f.siege && cur.side == 0 && rc() % 3 == 0;
        if (catapultCase) {
            cs.type = 0x91;
            cs.info = s.stats[size_t(cs.type)];
            b.tacticsPhase = uint8_t(rc() % 8 == 0);
        }
        // An arrow tower a human shoots with (the defender's hero has Ballistics): it stands off the field, and the
        // mouse on an empty cell asks for its walk (searchArray::setMoat writes past its 187 bytes there).
        const bool towerCase = f.siege && cur.side == 1 && rt() % 3 == 0;
        if (towerCase) {
            static const int32_t kPlaces[] = {251, 254, 255};
            for (int32_t h = 0; h < kHexCount; ++h)
                if (f.cellSide[size_t(h)] == cur.side && f.cellIndex[size_t(h)] == cur.index) {
                    f.cellSide[size_t(h)] = -1;
                    f.cellIndex[size_t(h)] = -1;
                    f.cellSecondHex[size_t(h)] = -1;
                }
            cs.type = 0x95;
            cs.info = s.stats[size_t(cs.type)];
            cs.position = kPlaces[rt() % 3];
            for (auto& bits : f.obstacleBits) bits &= ~0x04;  // quicksand without its obstacle record: refused
            b.tacticsPhase = 0;
        }
        // A two-hex stack pointed at an enemy on hex 1 (facing right) or 185 (facing left), its own stream: the first
        // approach hex 0 / 186 puts the second hex at -1 / 187, which setCombatDirections reads as manager +0x19e
        // (gridShade[151]) / +0x53de (heroReaction[2]) (CMB-F01).
        int32_t edgeHex = -1;
        if (!catapultCase && (cs.info.flags & kDoubleWide) && re() % 6 == 0) {
            const bool right = re() % 2 == 0;
            const int32_t at = right ? 1 : kHexCount - 2;
            const int enemy = 1 - cur.side;
            for (int32_t i = 0; i < b.stackCount[size_t(enemy)] && edgeHex < 0; ++i) {
                BattleStack& t = b.stacks[size_t(enemy)][size_t(i)];
                if ((t.info.flags & (kDoubleWide | kStackGone)) || f.cellSide[size_t(at)] >= 0) continue;
                if (OnGrid(t.position) && f.cellSide[size_t(t.position)] == enemy && f.cellIndex[size_t(t.position)] == i) {
                    f.cellSide[size_t(t.position)] = -1;
                    f.cellIndex[size_t(t.position)] = -1;
                    f.cellSecondHex[size_t(t.position)] = -1;
                }
                t.position = at;
                f.cellSide[size_t(at)] = int8_t(enemy);
                f.cellIndex[size_t(at)] = int8_t(i);
                f.cellSecondHex[size_t(at)] = 0;
                edgeHex = at;
            }
            if (edgeHex >= 0) {
                cs.orientation = right ? 1 : 0;
                b.gridShade[151] = uint8_t(re() % 4 == 0 ? 1 + re() % 255 : 0);
                b.heroReaction[2] = uint8_t(re() % 4 == 0 ? 1 + re() % 255 : 0);
            }
        }
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        b.currentActiveSide = ControllingSide(cs);
        if (b.currentActiveSide < 0 || b.currentActiveSide > 1) continue;
        b.nextAction = 0;
        b.nextActionExtra = b.nextActionGridIndex = b.nextActionGridIndex2 = 0;
        WriteWorld(s, w);
        Put32(s.cm + 0x132c4, uint32_t(b.autoCombat));
        s.cm[0x1402f] = b.autoRetreat;
        WriteOptions(o);
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        CombatContext c = s.Context(w.b.field, int32_t(r() % 3));
        auto extra = [&](const Battle& m) {
            return [&m](uint8_t* e) {
                Put32(e + 0x132c4, uint32_t(m.autoCombat));
                e[0x1402f] = m.autoRetreat;
            };
        };
        // isComputerAction of every stack.
        for (int sd = 0; sd < 2; ++sd)
            for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i) {
                const StackRef sr{int8_t(sd), int8_t(i)};
                const std::optional<bool> ours = IsComputerAction(b, sr);
                if (!ours) continue;
                const bool image = ref::CallThis<uint8_t>(hc::kIsComputerArmy, Vp(s.cm), Vp(s.Stack(sr))) != 0;
                computer.Check(*ours == image, "it " + Str(it) + " isComputerAction " + Str(sd) + "/" + Str(i) +
                                                   ": " + Str(*ours) + "/" + Str(image));
            }
        for (int k = 0; k < 4; ++k) {
            const int32_t x = int32_t(r() % 830) - 15, y = int32_t(r() % 630) - 15;
            const int32_t image = ref::CallThis<int32_t>(hc::kGridIndex, Vp(s.cm), x, y);
            grid.Check(GridIndex(x, y) == image, "getGridIndex " + Str(x) + "," + Str(y));
        }
        World ours = w;
        CombatContext oc = s.Context(ours.b.field, c.mapKind);
        CombatSearch q;
        RetreatWorld rw;
        Seed(rng, r());
        const std::vector<uint8_t> snapshot = Snapshot(s);
        const uint32_t state = rng.State();
        std::string what;
        const uint32_t op = r() % 3;
        DialogAnswers answers;
        int32_t cost = int32_t(0x5ec0ffee);
        *costVar = cost;
        Patches::Script({});
        bool done = false;
        if (op != 2) {  // a click
            int32_t hex;
            const uint32_t pick = r() % 8;
            const StackRef t = PickStack(r, b, pick < 3 ? 1 - cur.side : cur.side);
            if (pick < 4 && !t.Null()) {
                hex = b.At(t).position;
            } else if (pick == 4 && (cs.info.flags & (1u << 5)) && f.siege) {  // a catapult at a wall target
                hex = kWallTargets[r() % kWallTargetCount].targetHex;
            } else if (pick == 4 && !t.Null()) {  // an own stack (first aid, the spells)
                hex = b.At(t).position;
            } else {
                hex = int32_t(r() % kHexCount);
            }
            if (edgeHex >= 0) hex = edgeHex;
            int32_t x, y;
            PointIn(r, hex, x, y);
            static const int32_t kPoints[4][2] = {{30, 70}, {770, 70}, {770, 250}, {600, 40}};
            if (r() % 10 == 0) {  // the heroes, the keep, the upper tower
                const int k = int(r() % 4);
                x = kPoints[k][0];
                y = kPoints[k][1];
            }
            if (catapultCase) {
                const uint32_t aim = rc() % 3;
                if (aim < 2) {  // the keep or the upper tower
                    x = kPoints[2 + aim][0];
                    y = kPoints[2 + aim][1];
                } else {  // a wall target
                    PointIn(rc, kWallTargets[rc() % kWallTargetCount].targetHex, x, y);
                }
            }
            const bool twice = op == 1;
            int32_t x2, y2;
            PointIn(r, hex, x2, y2);
            done = ClickCell(ours.b, q, x, y, pk, oc).has_value();
            if (done && twice) done = ClickCell(ours.b, q, x2, y2, pk, oc).has_value();
            what = "click " + Str(x) + "," + Str(y) + (twice ? " twice" : "");
            if (edgeHex >= 0) ++(done ? edges : edgeRefused);
            if (towerCase) ++(done ? towers : towersRefused);
            if (done) {
                ++clicks;
                again += twice;
                ref::CallCdecl<void>(ca::kSrand, state);
                ImageClick(s, x, y);
                if (twice) ImageClick(s, x2, y2);
                const int32_t command = ours.b.combatCommand;
                ++commands[size_t(command >= 0 && command <= 22 ? command : 0)];
            }
        } else {  // a button
            static const int32_t kButtons[] = {kButtonDefend, kButtonWait, kButtonRetreat, kButtonSurrender,
                                               kButtonAutoCombat, kButtonPlacementWait, kButtonAutoCombat,
                                               kButtonCastSpell};  // not the options (a window)
            const int bi = int(r() % 8);
            const int32_t button = kButtons[bi];
            for (int k = 0; k < 2; ++k) answers.answers.push_back(uint8_t(r() % 2));
            Patches::Script(answers.answers);
            ButtonInputs bin;
            bin.answers = &answers;
            std::array<int32_t, 8> gold{};
            for (int p = 0; p < 8; ++p)
                gold[size_t(p)] = int32_t(U32At(s.Game() + hc::kPlayers + p * hc::kPlayerSize + 0xb4));
            bin.gold = &gold;
            bin.surrenderCost = &cost;
            const std::optional<ButtonEffect> effect = PressButton(ours.b, button, bin, oc);
            if (effect && *effect == ButtonEffect::GetControl) done = GetControl(ours.b, q, rw, pk, oc, rng).has_value();
            else done = effect.has_value();
            what = "button " + Str(button);
            if (done) {
                ++buttons;
                ++pressed[bi];
                ref::CallCdecl<void>(ca::kSrand, state);
                if (button == kButtonAutoCombat) {
                    // processCombatMsg's toggle: the flag, the image's getControl; the control panel's buttons
                    // (a virtual call on the window's sub-window) are drawing and left out.
                    Put32(s.cm + 0x132c4, U32At(s.cm + 0x132c4) ? 0u : 1u);
                    if (U32At(s.cm + 0x132c4)) ref::CallThis<void>(hc::kGetControl, Vp(s.cm));
                } else {
                    uint32_t msg[8] = {0x200, 13, uint32_t(button), 0, 0, 0, 0, 0};
                    ref::CallThis<int32_t>(hc::kProcessMsg, Vp(s.cm), Vp(msg));
                }
                dialogs.Check(int(answers.shown.size()) == Patches::Dialogs(),
                              "it " + Str(it) + " " + what + " dialogs " + Str(int(answers.shown.size())) + "/" +
                                  Str(Patches::Dialogs()));
            }
        }
        if (!done) {
            ++refused;
            continue;
        }
        ++actions[size_t(ours.b.nextAction >= 0 && ours.b.nextAction <= 12 ? ours.b.nextAction : 0)];
        const std::string where = "it " + Str(it) + " " + what;
        const std::string d = DiffWorld(s, ours, snapshot, extra(ours.b));
        world.Check(d.empty(), where + " world: " + d);
        rngs.Check(SameRng(rng), where + " rng");
        world.Check(*costVar == cost, where + " g_surrenderCost " + Str(*costVar) + "/" + Str(cost));
    }
    *pfSlot = savedPf;
    std::memcpy(config + 0x3c, savedConfig.data(), savedConfig.size());
    *goSolo = savedSolo;
    *costVar = savedCost;
    std::memcpy(s.Game() + hc::kPlayers, savedPlayers.data(), savedPlayers.size());
    std::printf("  clicks %d (again %d), buttons %d, refused %d; sieges %d, placements %d\n", clicks, again, buttons,
                refused, sieges, placements);
    std::printf("  the two-hex stack at the grid's ends: %d clicks, %d refused\n", edges, edgeRefused);
    std::printf("  the arrow towers: %d clicks, %d refused\n", towers, towersRefused);
    std::printf("  commands:");
    for (int k = 0; k <= 22; ++k)
        if (commands[k]) std::printf(" %d:%d", k, commands[k]);
    std::printf("\n  next actions:");
    for (int k = 0; k <= 12; ++k)
        if (actions[k]) std::printf(" %d:%d", k, actions[k]);
    std::printf("\n  buttons:");
    for (int k = 0; k < 8; ++k) std::printf(" %d", pressed[k]);
    std::printf("\n  isComputerAction %d, getGridIndex %d\n", computer.runs, grid.runs);
    for (const Counter* k : {&computer, &grid, &world, &rngs, &dialogs}) CHECK_EQ(k->bad, 0);
    for (int k : {kCommandWalk, kCommandFly, kCommandShoot, kCommandViewArmy, kCommandAttack}) CHECK(commands[k] > 0);
    for (int k : {2, 3, 4, 6, 7, 8}) CHECK(actions[k] > 0);
    CHECK(towers > 0);
    if (!g_bias) CHECK_EQ(towersRefused, 0);  // boundary values put an enemy off the grid: refused by design
}

namespace {

// The image's modal target loops (heroWindowManager::doDialog) fed with the scripted clicks: a mouse move to the
// cell's centre and a left click, or a right click for -1, until the handler turns the message into the widget
// message that ends the loop.
std::vector<int32_t> g_clicks;
size_t g_click = 0;
// cov23: handleCastSpell (GOG 0x5a3070) also gets key messages (its case 0x5a317a), from a stream of its own: a key
// other than Escape now and then before a click (ignored: the loop goes on) and Escape (key 1) in place of a right
// click for -1 (the same cancel). Ours has no key: its clicks are the same.
std::mt19937 g_keyRng(0x5a317a);
int g_keyMessages = 0;
// The screen point the stand's doDialog clicks for a cell (its centre).
int32_t ClickX(int32_t hex) { return hex % kHexColumns * 44 + 36 + (hex / kHexColumns & 1 ? 0 : 22); }
int32_t ClickY(int32_t hex) { return 112 + hex / kHexColumns * 42; }
int __fastcall FakeDoDialog(void*, void*, void*, int(__fastcall* handler)(uint32_t*), int) {  // handlers: message& in ECX
    const bool castSpell = uint32_t(uintptr_t(handler)) == 0x5a3070u;
    while (g_click < g_clicks.size()) {
        const int32_t hex = g_clicks[g_click++];
        if (castSpell && g_keyRng() % 4 == 0) {
            static const uint32_t kKeys[] = {0x1c, 0x39, 0x21, 0x14, 0x48, 2};
            uint32_t key[8] = {1, kKeys[g_keyRng() % 6], 0, 0, 0, 0, 0, 0};
            handler(key);
            ++g_keyMessages;
        }
        if (hex == -1) {
            uint32_t msg[8] = {0x20, 0, 0, 0, 0, 0, 0, 0};
            if (castSpell && g_keyRng() % 2) {
                msg[0] = 1;  // Escape
                msg[1] = 1;
                ++g_keyMessages;
            }
            handler(msg);
            return 0;
        }
        const uint32_t x = uint32_t(ClickX(hex)), y = uint32_t(ClickY(hex));
        uint32_t move[8] = {4, x, y, 0, x, y, 0, 0};
        handler(move);
        uint32_t click[8] = {8, x, y, 0, x, y, 0, 0};
        handler(click);
        if (click[0] == 0x200) return 0;
    }
    return 0;
}
void* __fastcall FakePeekEvent(void*, void*, uint32_t* out) {
    std::memset(out, 0, 32);
    return out;
}
void __fastcall SpellStub0(void*, void*) {}
void __fastcall SpellStub1(void*, void*, int) {}
void __fastcall SpellStub3(void*, void*, int, int, int) {}
void __fastcall SpellStub2(void*, void*, int, int) {}
void __fastcall SpellStub4(void*, void*, int, int, int, int) {}
// mouseManager::getPosition: a point off the battlefield (no cell under the pointer when the spell starts).
void __fastcall FakeMousePosition(void*, void*, int32_t* x, int32_t* y) { *x = *y = -500; }

namespace sc {
constexpr ref::Addr kInitiateSpell = {0x59ef60, 0x59f0c0};  // thiscall cm::(spell, creatureSpell)
constexpr ref::Addr kDoDialog = {0x602ae0, 0};              // thiscall heroWindowManager::(window*, handler, int)
constexpr ref::Addr kPeekEvent = {0x4ec710, 0};             // thiscall inputManager::() -> message (hidden pointer)
constexpr ref::Addr kDoAnimations = {0x473970, 0};          // thiscall cm::()
constexpr ref::Addr kTargetMessage = {0x5a89a0, 0};         // thiscall cm::(spell, hex, int)
constexpr ref::Addr kFailureReason = {0x5a2f70, 0};         // thiscall cm::(spell, text, hex)
constexpr ref::Addr kChangeHighlighter = {0x477550, 0};     // thiscall cm::(hex)
constexpr ref::Addr kHighlighterOff = {0x477740, 0};        // thiscall cm::(bool)
constexpr ref::Addr kCombatMessage = {0x4729d0, 0};         // thiscall TCombatWindow::(text, int, int)
constexpr ref::Addr kWallIndex = {0x688378, 0};             // handleCastWallSpell's held cell (not reset on a cast)
}  // namespace sc

}  // namespace

// A human's hero spell (or a faerie dragon's) and its targets, ours against the image's
// combatManager::initiateSpell in a visible battle: every combat spell but the five area spells (their hover
// highlighting is drawing), scripted clicks (enemies, own stacks, any cell, a right click) fed to the image's target
// handlers through a stand-in doDialog. The combat manager (the order, its cells, the Magic Mirror's bounce, the
// cleared area highlights), the heroes, the dialogs and the RNG must match.
// area: the five area spells only (Frost Ring, Fireball, Inferno, Meteor Shower, Berserk) with the grid options drawn
// at random: setCombatGrid GOG 0x479fc0 and markAreaHighlights GOG 0x59f8a0 (drawing and the hover marks, cleared
// before the handlers return) are no-ops in the image, the pointer starts off the field.
static void HumanSpells(bool area) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    uint8_t* config = At<uint8_t>(hc::kConfig);
    std::vector<uint8_t> savedConfig(config + 0x3c, config + 0x70);
    std::memset(config + 0x64, 0, 12);  // no combat grid, mouse hex or shading (setCombatGrid draws)
    *At<uint32_t>(ca::kQuickCombat) = 0;
    Patches patches;
    const std::pair<ref::Addr, const void*> stubs[] = {
        {sc::kDoDialog, reinterpret_cast<const void*>(&FakeDoDialog)},
        {sc::kPeekEvent, reinterpret_cast<const void*>(&FakePeekEvent)},
        {sc::kDoAnimations, reinterpret_cast<const void*>(&SpellStub0)},
        {sc::kTargetMessage, reinterpret_cast<const void*>(&SpellStub3)},
        {sc::kFailureReason, reinterpret_cast<const void*>(&SpellStub3)},
        {sc::kChangeHighlighter, reinterpret_cast<const void*>(&SpellStub1)},
        {sc::kHighlighterOff, reinterpret_cast<const void*>(&SpellStub1)},
        {sc::kCombatMessage, reinterpret_cast<const void*>(&SpellStub3)},
    };
    std::vector<std::unique_ptr<EntryPatch>> spellPatches;
    for (const auto& st : stubs) spellPatches.push_back(std::make_unique<EntryPatch>(st.first, st.second));
    if (area) {
        const std::pair<ref::Addr, const void*> areaStubs[] = {
            {ref::Addr{0x4798f0, 0}, reinterpret_cast<const void*>(&SpellStub4)},         // setCombatGrid
            {ref::Addr{0x59fbb0, 0}, reinterpret_cast<const void*>(&SpellStub1)},         // markAreaHighlights (__fastcall)
            {ref::Addr{0x50d700, 0}, reinterpret_cast<const void*>(&FakeMousePosition)},  // mouseManager::getPosition
            {ref::Addr{0x493a20, 0}, reinterpret_cast<const void*>(&SpellStub3)},         // updateMouseGrid(hex, hexes, allow)
            {ref::Addr{0x493f10, 0}, reinterpret_cast<const void*>(&SpellStub2)},         // updateMouseGrid(hex, allow)
        };
        for (const auto& st : areaStubs) spellPatches.push_back(std::make_unique<EntryPatch>(st.first, st.second));
    }
    std::mt19937 ra(4242);
    std::mt19937 r(31337);
    h3::Random rng;
    Counter world, rngs, dialogs;
    int refused = 0, cast = 0, cancelled = 0, mirrored = 0, messages = 0, creature = 0;
    int staleWalls = 0;  // H-2: walls cast on the dialog's held cell without a move
    int sacrificePairs = 0, summonLimits = 0;  // COV-4 (below)
    int bySpell[70] = {};
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        f.hidden = false;
        f.hasMoat = 0;
        b.obstacles.clear();
        b.obstacleIndex.fill(-1);
        if (r() % 4 == 0) {
            f.siege = int32_t(1 + r() % 3);
            f.hasTown = true;
        }
        const StackRef cur = PickStack(r, b, int(r() % 2));
        if (cur.Null()) continue;
        b.currentMonSide = cur.side;
        b.currentMonIndex = cur.index;
        const int32_t side = ControllingSide(b.At(cur));
        if (side < 0 || side > 1 || !w.hasHero[side]) continue;
        b.currentActiveSide = side;
        b.spellsCast[size_t(side)] = r() % 8 == 0;
        b.debugFlags[0] = 0;
        for (int k = 0; k < 2; ++k) {
            b.summonedElemental[size_t(k)] = r() % 2 ? -1 : int32_t(0x70 + r() % 4);
            b.onNativeTerrain[size_t(k)] = uint8_t(r() % 2);
        }
        for (int sd = 0; sd < 2; ++sd)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(sd)][size_t(i)];
                st.highlightContour = uint8_t(r() % 4 == 0);
                if (r() % 6 == 0) st.magicMirror = int32_t(r() % 101);
                if (r() % 6 == 0) st.spellDuration[36] = int32_t(1 + r() % 3);
            }
        HeroState& hero = w.heroes[side];
        hero.bodyArtifacts[17].id = 0;
        // The school levels, one in eight out of range (a hacked map's hero): validSpellTarget's switch on the mastery
        // (Remove Obstacle: none for a mastery outside 0..3), the walls' and Teleport's thresholds.
        static const int8_t kOddLevels[] = {-2, -1, 4, 5, 7};
        for (int sk : {14, 15, 16, 17})
            hero.secSkill[sk] = r() % 8 == 0 ? kOddLevels[r() % 5] : int8_t(r() % 4);
        int32_t spell;
        do {
            spell = int32_t(10 + r() % 60);
        } while ((spell >= 20 && spell <= 23) || spell == 59);
        if (area) {
            static const int32_t kAreaSpells[] = {20, 21, 22, 23, 59, 12, 13, 12, 13};  // and Force Field, Fire Wall
            spell = kAreaSpells[ra() % 9];
            for (uint32_t off : {0x64u, 0x68u, 0x6cu}) Put32(config + off, uint32_t(ra() % 2));
        } else {
            // Coverage round 15 (from the area run's own stream, unused here: the other draws unchanged): Clone with
            // 20 stacks on the side (the army limit's message, initiateSpell GOG 0x59f453) and a female hero (the
            // summon limit's pronoun, 0x59f5d0; RandomHero's raw isFemale is almost never 0).
            if (spell == 65 && ra() % 3 == 0) b.stackCount[size_t(side)] = 20;
            if (ra() % 2) hero.isFemale = 0;
        }
        const bool creatureSpell = r() % 6 == 0;
        SpellClicks clicks;
        for (int k = int(1 + r() % 4); k > 0; --k) {
            const uint32_t pick = r() % 10;
            int32_t hex = int32_t(r() % kHexCount);
            if (pick < 6) {
                const StackRef t = PickStack(r, b, pick < 3 ? 1 - side : side);
                if (!t.Null()) hex = b.At(t).position;
            } else if (pick == 9) {
                hex = -1;
            }
            clicks.hexes.push_back(hex);
        }
        // COV-4 (a stream of its own; the draws above unchanged), the single-spell run only:
        //  - Sacrifice: one case in two the clicks are a hurt stack of the side and another of its living stacks, so
        //    the first dialog takes a stack and the victim's dialog (initiateSpell GOG 0x59f341) runs (the random
        //    clicks seldom gave the first a valid target);
        //  - a summon spell with 20 stacks on the side and no elemental summoned yet: the limit message names
        //    m_summonedElemental -1 with the inlined getArmyName's "" (GOG 0x59f61a).
        if (!area) {
            std::mt19937 rq(uint32_t(it) * 0x59f341u + 4u);
            if (spell == 40 && rq() % 2 == 0) {
                // Sacrifice: a living hurt stack of the side to raise, then another living stack of the side (not
                // undead, not summoned) to give its life, then a right click if the second click took nothing.
                constexpr uint32_t kAliveFlag = 1u << 4, kUndeadFlag = 1u << 18, kSummonedFlag = 1u << 22;
                std::vector<int32_t> fit;
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                    const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                    if (x.position >= 0 && x.position < kHexCount && x.count > 0 && !(x.info.flags & kStackGone) &&
                        (x.info.flags & kAliveFlag) && !(x.info.flags & (kUndeadFlag | kSummonedFlag)) &&
                        ControllingSide(x) == side && x.spellDuration[34] == 0)  // no Anti-Magic
                        fit.push_back(i);
                }
                if (fit.size() >= 2) {
                    const size_t a = rq() % fit.size(), v = (a + 1 + rq() % (fit.size() - 1)) % fit.size();
                    BattleStack& raised = b.stacks[size_t(side)][size_t(fit[a])];
                    raised.startCount = raised.count + 1 + int32_t(rq() % 20);
                    hero.secSkill[14] = int8_t(1 + rq() % 3);  // Fire Magic: Sacrifice's level
                    clicks.hexes = {raised.position, b.stacks[size_t(side)][size_t(fit[v])].position, -1};
                    ++sacrificePairs;
                }
            }
            if (spell >= 66 && spell <= 69 && rq() % 2 == 0) {
                b.stackCount[size_t(side)] = 20;
                b.summonedElemental[size_t(side)] = -1;
                ++summonLimits;
            }
        }
        // H-2 (q7-combat; a stream of its own): Force Field / Fire Wall cast again without a mouse move. The wall
        // dialog's held cell (g_castWallIndexToCastOn) is never reset, so a click on the cell an earlier cast left
        // there (no move onto another cell first) takes it unchecked - occupied or not. Ours: the screen's dialog
        // (SpellClicks::dialog) hands the held cell back as it is.
        int32_t staleWall = -1;
        if (area && (spell == 12 || spell == 13)) {
            std::mt19937 rw(uint32_t(it) * 7919u + 2u);
            if (rw() % 2 == 0) {
                staleWall = int32_t(rw() % kHexCount);
                if (rw() % 2 == 0) {  // most often a stack's cell: one the check would refuse now
                    const StackRef t = PickStack(rw, b, -1);
                    if (!t.Null() && b.At(t).position >= 0 && b.At(t).position < kHexCount) staleWall = b.At(t).position;
                }
                // The held cell is one a mouse move once resolved (getGridIndex): the right column's cells under
                // the keep's rectangle (rows 2..5 of column 16) resolve to 254 at their centre, so no move ever held
                // them - not a held cell (the image's move onto the point resolves elsewhere and drops it).
                if (GridIndex(ClickX(staleWall), ClickY(staleWall)) != staleWall) staleWall = -1;
            }
            if (staleWall != -1) {
                clicks.hexes = {staleWall};
                clicks.dialog = [staleWall](TargetDialog) -> std::optional<int32_t> { return staleWall; };
                ++staleWalls;
            }
        }
        WriteWorld(s, w);
        *At<int32_t>(sc::kWallIndex) = staleWall;
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, int32_t(r() % 3));
        Seed(rng, r());
        const uint32_t state = rng.State();
        const std::vector<uint8_t> snapshot = Snapshot(s);
        DialogAnswers log;
        const std::optional<bool> done = InitiateSpell(ours.b, spell, creatureSpell, clicks, &log, c, rng);
        if (!done) {
            ++refused;
            continue;
        }
        Patches::Script({});
        g_clicks = clicks.hexes;
        g_click = 0;
        ref::CallCdecl<void>(ca::kSrand, state);
        ref::CallThis<void>(sc::kInitiateSpell, Vp(s.cm), spell, int32_t(creatureSpell));
        const std::string where = "it " + Str(it) + " spell " + Str(spell) + (creatureSpell ? " creature" : "");
        const std::string d = DiffWorld(s, ours, snapshot);
        world.Check(d.empty(), where + " world: " + d);
        rngs.Check(SameRng(rng), where + " rng");
        dialogs.Check(int(log.shown.size()) == Patches::Dialogs(),
                      where + " dialogs " + Str(int(log.shown.size())) + "/" + Str(Patches::Dialogs()));
        cast += ours.b.nextAction != 0;
        cancelled += ours.b.nextAction == 0 && log.shown.empty();
        mirrored += ours.b.nextActionGridIndex2 != -1 && spell != 63 && spell != 40;
        messages += !log.shown.empty();
        creature += creatureSpell;
        ++bySpell[spell];
    }
    std::memcpy(config + 0x3c, savedConfig.data(), savedConfig.size());
    int spells = 0;
    for (int k = 0; k < 70; ++k) spells += bySpell[k] > 0;
    std::printf("  initiateSpell %d (spells %d, as the creature's %d): ordered %d, cancelled %d, messages %d, bounced "
                "off a Magic Mirror %d; refused %d; key messages to handleCastSpell %d\n", world.runs, spells, creature,
                cast, cancelled, messages, mirrored, refused, g_keyMessages);
    if (area) std::printf("  walls cast on the held cell without a move (H-2) %d\n", staleWalls);
    if (!area)
        std::printf("  COV-4: Sacrifice on a hurt stack then a victim %d, summons with 20 stacks and none summoned %d\n",
                    sacrificePairs, summonLimits);
    for (const Counter* k : {&world, &rngs, &dialogs}) CHECK_EQ(k->bad, 0);
    CHECK(cast > 0 && cancelled > 0 && (area || (messages > 0 && mirrored > 0)));
    CHECK(!area || staleWalls > 0);
}

TEST(Diff_CombatHuman_Spells) { HumanSpells(false); }
// The five area spells of a human's hero (initiateSpell's area arm with the grid options).
TEST(Diff_CombatHuman_AreaSpells) { HumanSpells(true); }

namespace {
namespace sh {
constexpr ref::Addr kFailureReason = {0x5a2b90, 0};  // thiscall cm::getFailureReason(std::string* out, spell, msg, hex)
constexpr ref::Addr kDisplayReason = {0x5a2f70, 0};  // thiscall cm::displayFailureReason(spell, msg, hex)
constexpr ref::Addr kTargetMessage = {0x5a89a0, 0};  // thiscall cm::spellTargetMessage(spell, hex, first)
constexpr ref::Addr kCombatMessage = {0x4729d0, 0};  // thiscall TCombatWindow::combatMessage(text, int, int)
constexpr ref::Addr kSourcePicked = {0x6a3d0c, 0};   // g_teleportSourcePicked
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0};    // genrltxt.txt resource: line pointers at +0x20
}  // namespace sh

std::string g_logged;
int g_logs = 0;
void __fastcall CaptureCombatMessage(void*, void*, const char* text, int, int) {
    g_logged = text ? text : "(null)";
    ++g_logs;
}

// genrltxt.txt for both sides: "<g index ...>" with the conversions of the lines the hints format.
struct FakeHintTexts {
    std::vector<std::string> lines;
    std::vector<const char*> ptrs;
    uint32_t saved;
    uint8_t res[0x40] = {};
    FakeHintTexts() {
        for (int i = 0; i < 1000; ++i) {
            std::string s = "<g" + std::to_string(i);
            if (i == 171 || i == 180 || i == 181 || i == 28) s += " %s %s";
            if (i == 172 || i == 178 || i == 182 || i == 549 || i == 550 || i == 27) s += " %s";
            if (i == 155) s += " %s";              // the wall section destroyed
            if (i == 156) s += " %s %d %d-%d";     // the wall section's status
            lines.push_back(s + ">");
        }
        for (const std::string& l : lines) ptrs.push_back(l.c_str());
        saved = *At<uint32_t>(sh::kGeneralText);
        Put32(res + 0x20, uint32_t(uintptr_t(ptrs.data())));
        *At<uint32_t>(sh::kGeneralText) = uint32_t(uintptr_t(res));
    }
    ~FakeHintTexts() { *At<uint32_t>(sh::kGeneralText) = saved; }
};
}  // namespace

// The spell target's hint line (h3/ui/combat/spell_hints) against the image's getFailureReason and
// spellTargetMessage on random visible battles: every spell, cells with an enemy, an own stack, a corpse or nothing,
// Anti-Magic on the target at levels around the spell's, the current side's hero or none, Teleport before and after
// its source is picked, Sacrifice's both clicks.
TEST(Diff_CombatHuman_SpellHints) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    FakeHintTexts fake;
    h3::ui::SpellHintTexts texts;
    texts.general = [&fake](int i) { return i >= 0 && i < 1000 ? fake.lines[size_t(i)].c_str() : ""; };
    texts.armyName = [&s](int type, int count) {
        const auto& c = s.db.creatures;
        if (type < 0 || size_t(type) >= c.size()) return "";
        return count == 1 ? c[size_t(type)].nameSingular.c_str() : c[size_t(type)].namePlural.c_str();
    };
    std::vector<std::unique_ptr<EntryPatch>> patches;
    patches.push_back(std::make_unique<EntryPatch>(sh::kCombatMessage, reinterpret_cast<const void*>(&CaptureCombatMessage)));
    uint8_t* picked = At<uint8_t>(sh::kSourcePicked);
    const uint8_t savedPicked = *picked;
    std::mt19937 r(5150);
    std::mt19937 sacrificeRng(5153), r2(5157);
    std::mt19937 oorRng(0x5a2880);
    std::mt19937 windowRng(0x5a2add);
    int forcedSacrifice = 0, oorCases = 0, windowCases = 0, withoutHero = 0;
    Counter reasons, messages;
    int refused = 0;
    int kinds[12] = {};
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.field.hidden = false;
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        if (r() % 3 == 0) {  // Anti-Magic on some stacks, at levels around the spells'
            for (int sd = 0; sd < 2; ++sd)
                for (BattleStack& st : b.stacks[size_t(sd)]) {
                    if (r() % 3) continue;
                    st.spellDuration[34] = int32_t(r() % 3);
                    st.antiMagic = int32_t(r() % 7) - 1;
                }
        }
        int32_t spell = r() % 6 ? int32_t(10 + r() % 60) : int32_t(r() % 10);
        int32_t hex = int32_t(r() % kHexCount);
        const uint32_t pick = r() % 10;
        if (pick < 6) {
            const StackRef t = PickStack(r, b, pick < 3 ? 1 - side : side);
            if (!t.Null()) hex = b.At(t).position;
        }
        bool first = r() % 2;
        const bool sourcePicked = r() % 3 == 0;
        // Now and then Sacrifice's first click on a wounded living stack of the side (findResurrectionTarget's
        // target, the hint 549: uitest10), from a stream of its own.
        if (sacrificeRng() % 16 == 0) {
            const StackRef t = PickStack(r2, b, side);
            if (!t.Null() && b.At(t).count >= 1) {
                BattleStack& st = b.At(t);
                if (st.startCount <= st.count) st.startCount = st.count + 1 + int32_t(sacrificeRng() % 5);
                spell = 40;
                first = true;
                hex = st.position;
                ++forcedSacrifice;
            }
        }
        // Now and then (a stream of its own, uitest11) the cell's stack of a type outside 0..150 (a hacked map's stack;
        // getName's "" arm, 0x5a29e9 / 0x5a8792 / 0x5a887b): only where neither side reads the creature's record by
        // the type (the original reads the exe past akCreatureTypeTraits, ours refuses such stacks) - the Anti-Magic
        // refusal before getSpellWorkChance, and the target lines that take the cell's stack as it is.
        bool outOfRange = false;
        if (oorRng() % 8 == 0 && hex >= 0 && hex < kHexCount && b.field.cellSide[size_t(hex)] >= 0 &&
            spell >= 0 && size_t(spell) < s.db.spells.size() && (s.db.spells[size_t(spell)].flags & 0x70) &&
            spell != 38 && spell != 39 && !(spell == 40 && first)) {
            const StackRef t = h3::combat::CellStack(b, hex);
            if (!t.Null() && !t.Bad()) {
                static const int32_t kTypes[] = {-1, -2, -149, 151, 152, 200, 1000, 0x7fff, -0x8000};
                BattleStack& st = b.At(t);
                st.type = kTypes[oorRng() % 9];
                st.spellDuration[34] = 1 + int32_t(oorRng() % 3);  // Anti-Magic above every spell level
                st.antiMagic = 6;
                outOfRange = true;
                ++oorCases;
            }
        }
        // cov23 (a stream of its own): the cell's stack of a type past the table whose record the original reads from
        // the exe's data after it (151..181: the creature window; 150 is getName's own and reads name pointers there),
        // without Anti-Magic: getSpellWorkChance on that record (the immune / no-effect lines with getName's "",
        // 0x5a2add / 0x5a2b37) and Sacrifice's first click on such a stack (findResurrectionTarget, 0x5a8731).
        if (!outOfRange && windowRng() % 5 == 0 && hex >= 0 && hex < kHexCount && b.field.cellSide[size_t(hex)] >= 0 &&
            spell >= 0 && size_t(spell) < s.db.spells.size() && (s.db.spells[size_t(spell)].flags & 0x70)) {
            const StackRef t = h3::combat::CellStack(b, hex);
            if (!t.Null() && !t.Bad()) {
                BattleStack& st = b.At(t);
                st.type = int32_t(151 + windowRng() % 31);
                st.spellDuration[34] = 0;
                outOfRange = true;
                ++windowCases;
            }
        }
        WriteWorld(s, w);
        const CombatContext c = s.Context(b.field, int32_t(r() % 3));
        // getFailureReason; now and then (a stream of its own, uitest10) an empty caller's text (the returned
        // string without a buffer, shown as "") and a hex off the field (the caller's text returned as it is).
        const char* msg = sacrificeRng() % 5 == 0 ? "" : "<msg>";
        int32_t reasonHex = sacrificeRng() % 12 == 0 ? (sacrificeRng() % 2 ? -1 : kHexCount) : hex;
        if (outOfRange) reasonHex = hex;
        const std::optional<std::string> ours = h3::ui::FailureReason(b, spell, msg, reasonHex, texts, c);
        if (ours) {
            uint8_t out[16] = {};
            ref::CallThis<void*>(sh::kFailureReason, Vp(s.cm), Vp(out), spell, msg, reasonHex);
            const std::string theirs = TakeImageString(out);
            reasons.Check(theirs == *ours, "it " + Str(it) + " getFailureReason spell " + Str(spell) + " hex " + Str(reasonHex) +
                                               ": \"" + theirs + "\" / \"" + *ours + "\"");
            const std::optional<std::string> shown = h3::ui::DisplayFailureReason(b, spell, msg, reasonHex, texts, c);
            g_logs = 0;
            ref::CallThis<void>(sh::kDisplayReason, Vp(s.cm), spell, msg, reasonHex);
            reasons.Check(shown && g_logs == 1 && g_logged == *shown, "it " + Str(it) + " displayFailureReason");
            const size_t k = ours->rfind("<g", 0) == 0 ? size_t(std::atoi(ours->c_str() + 2)) : 0;
            static const size_t kReasons[] = {171, 172, 178, 180, 181, 182};
            for (size_t j = 0; j < 6; ++j)
                if (k == kReasons[j]) ++kinds[j];
        } else {
            ++refused;
        }
        // spellTargetMessage
        // SoD_SP's handler of the line (0x1000bbe0) takes a side without a hero for one that has it: hero::getSpellLevel
        // (HD+'s hook 0x4e52f0 answers it) and then getSpellDamageBonus (0x4e59d0, no hook) read a NULL hero. The mod
        // itself faults there; ours leaves the line as it is.
        const bool nullHero = h3::mod::SodSpLoaded() && !b.field.heroes[size_t(side)];
        if (nullHero) ++withoutHero;
        const std::optional<std::string> line =
            nullHero ? std::nullopt : h3::ui::SpellTargetMessage(b, spell, hex, first, sourcePicked, texts, c);
        if (line) {
            *At<uint32_t>(ca::kQuickCombat) = 0;
            *picked = uint8_t(sourcePicked);
            // Remove Obstacle's line is copied with `rep movs`, which leaves edi past the text in g_text: SoD_SP takes
            // the bytes there for the square. Set to a square without a stack, as a longer Russian line leaves them.
            if (spell == 0x40 && h3::mod::SodSpLoaded())
                std::memset(reinterpret_cast<void*>(uintptr_t(ref::Addr{0x697428, 0})), 0xff, 0x80);
            g_logs = 0;
            ref::CallThis<void>(sh::kTargetMessage, Vp(s.cm), spell, hex, uint32_t(first));
            *At<uint32_t>(ca::kQuickCombat) = 1;
            messages.Check(g_logs == 1 && g_logged == *line, "it " + Str(it) + " spellTargetMessage spell " + Str(spell) +
                                                                 " hex " + Str(hex) + ": \"" + g_logged + "\" / \"" +
                                                                 *line + "\"");
            if (line->find("<g28") == 0) ++kinds[7];
            if (line->find("<g27") == 0) ++kinds[8];
            if (line->find("<g549") == 0 || line->find("<g550") == 0) ++kinds[9];
            if (*line == "<g26>" || *line == "<g551>") ++kinds[10];
        } else {
            ++refused;
        }
    }
    *picked = savedPicked;
    std::printf("  getFailureReason %d (171:%d 172:%d 178:%d 180:%d 181:%d 182:%d), spellTargetMessage %d (on a stack %d, "
                "none %d, sacrifice %d, fixed %d), refused %d, Sacrifice first clicks forced %d, stacks of a type "
                "outside 0..150 %d (past the table, read there: %d)\n",
                reasons.runs, kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], kinds[5], messages.runs, kinds[7],
                kinds[8], kinds[9], kinds[10], refused, forcedSacrifice, oorCases, windowCases);
    if (withoutHero) std::printf("  %d lines of a side without a hero left out (SoD_SP reads a NULL hero)\n", withoutHero);
    CHECK_EQ(reasons.bad, 0);
    CHECK_EQ(messages.bad, 0);
    for (int k : {0, 1, 2, 3, 4, 5, 7, 8, 9, 10}) CHECK(kinds[k] > 0);
}

namespace {
// genrltxt.txt for both sides with the formats showCreatureSpellError reads.
struct FakeErrorTexts {
    std::vector<std::string> lines;
    std::vector<const char*> ptrs;
    uint32_t saved;
    uint8_t res[0x40] = {};
    FakeErrorTexts() {
        for (int i = 0; i < 1000; ++i) {
            std::string s = "<g" + std::to_string(i);
            if (i == 181 || i == 703 || i == 704 || i == 706 || i == 707) s += " %s %s";
            if (i == 697 || i == 698 || i == 701 || i == 702) s += " %s";
            lines.push_back(s + ">");
        }
        for (const std::string& l : lines) ptrs.push_back(l.c_str());
        saved = *At<uint32_t>(sh::kGeneralText);
        Put32(res + 0x20, uint32_t(uintptr_t(ptrs.data())));
        *At<uint32_t>(sh::kGeneralText) = uint32_t(uintptr_t(res));
    }
    ~FakeErrorTexts() { *At<uint32_t>(sh::kGeneralText) = saved; }
};
constexpr uint32_t kShowCreatureSpellError = 0x4922f0;  // GOG: thiscall cm::showCreatureSpellError(buffer, army*)
}  // namespace

// combatMessage's creature spell errors (h3/ui/combat/spell_hints CreatureSpellError) against the image's
// showCreatureSpellError on random visible battles: the current stack made an archangel, a pit lord, an ogre mage or
// another creature, with and without its spell; the hovered cell with an own or enemy stack, a corpse, nothing or an
// obstacle; targets alive or not, immobilized or not, at their starting count or below; cursed ground, the anti-magic
// garrison and the Orb of Inhibition on either hero.
TEST(Diff_CombatHuman_CreatureSpellError) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    FakeErrorTexts fake;
    h3::ui::SpellHintTexts texts;
    texts.general = [&fake](int i) { return i >= 0 && i < 1000 ? fake.lines[size_t(i)].c_str() : ""; };
    texts.armyName = [&s](int type, int count) {
        const auto& c = s.db.creatures;
        if (type < 0 || size_t(type) >= c.size()) return "";
        return count == 1 ? c[size_t(type)].nameSingular.c_str() : c[size_t(type)].namePlural.c_str();
    };
    static const int32_t kCasters[] = {0x0d, 0x33, 0x5b, 0x0d, 0x33, 0x5b, 0x0c, 0x32};
    std::mt19937 r(0x4922f);
    std::mt19937 biasRng(0x4927d);
    std::mt19937 oorRng(0x49263);
    Counter errors;
    int refused = 0, shown = 0, archangelBias = 0, oorCases = 0;
    std::map<std::string, int> kinds;
    for (int it = 0; it < test::Cases(8000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.field.hidden = false;
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        StackRef cur = PickStack(r, b, side);
        if (cur.Null()) continue;
        BattleStack& caster = b.At(cur);
        caster.type = kCasters[r() % 8];
        caster.info.spellCharges = r() % 5 ? 1 : 0;
        if (r() % 3 == 0) caster.count = 1;
        // The hovered cell: an own stack, an enemy, or anywhere (corpses, obstacles, nothing).
        const uint32_t pick = r() % 10;
        int32_t hex = int32_t(r() % kHexCount);
        StackRef t;
        if (pick < 7) t = PickStack(r, b, pick < 5 ? side : 1 - side);
        if (!t.Null()) hex = b.At(t).position;
        if (r() % 20 == 0) hex = r() % 2 ? -1 : kHexCount;
        b.lastCellIndex = hex;
        for (int sd = 0; sd < 2; ++sd)
            for (BattleStack& st : b.stacks[size_t(sd)]) {
                if (r() % 4 == 0) st.info.flags ^= 0x200000;  // immobilized
                if (r() % 4 == 0) st.info.flags ^= 0x10;      // alive
                if (r() % 3 == 0) st.startCount = st.count + int32_t(r() % 30);
            }
        if (r() % 3 == 0) {  // the newest corpses of the acting side on a free cell
            for (int k = 0; k < 4; ++k) {
                const int32_t h = int32_t(r() % kHexCount);
                h3::combat::DeadList& d = b.dead[size_t(h)];
                if (d.count < h3::combat::kDeadPerHex) {
                    d.side[d.count] = int8_t(r() % 2);
                    d.index[d.count] = int8_t(r() % h3::combat::kStacksPerSide);
                    ++d.count;
                }
            }
        }
        // Now and then (a stream of its own, uitest10) archangels short of power: several of them (the plural line)
        // over a single wounded living stack of their side with more hit points than they raise (0x4927d3: the
        // target's singular name).
        if (biasRng() % 10 == 0 && !t.Null() && t.side == cur.side && !(t == cur)) {
            caster.type = 0x0d;
            caster.count = 2 + int32_t(biasRng() % 2);
            BattleStack& target = b.At(t);
            target.type = biasRng() % 2 ? 0x53 : 0x84;  // a black dragon, an azure dragon
            target.info.hitPoints = biasRng() % 2 ? 300 : 1000;
            target.info.flags |= 0x10;   // alive
            target.info.flags &= ~0x200000u;
            target.count = 1;
            target.startCount = 2 + int32_t(biasRng() % 5);
            ++archangelBias;
        }
        // Now and then (a stream of its own, uitest11) the target of an archangel short of power or of a pit lord over
        // too small a corpse is a stack of a type outside 0..150 (a hacked map's stack: getName's "" arm, 0x49263b /
        // 0x492686 / 0x492761 / 0x4927e9; the caster's own name is always in range - dead rows). Not with the ogre
        // mage: its arm reads the target's record by the type (getSpellWorkChance), past akCreatureTypeTraits.
        if (oorRng() % 6 == 0 && !t.Null() && t.side == cur.side && !(t == cur)) {
            static const int32_t kTypes[] = {-1, -2, -149, 151, 152, 200, 1000, 0x7fff, -0x8000};
            BattleStack& target = b.At(t);
            const bool pitLord = oorRng() % 2 != 0;
            caster.type = pitLord ? 0x33 : 0x0d;
            caster.info.spellCharges = 1;
            caster.count = oorRng() % 2 ? 1 : 2 + int32_t(oorRng() % 2);
            target.type = kTypes[oorRng() % 9];
            target.info.flags |= 0x10;  // alive
            target.count = oorRng() % 2 ? 1 : 2 + int32_t(oorRng() % 3);
            target.startCount = target.count + 1 + int32_t(oorRng() % 3);
            if (pitLord) {
                target.info.flags |= 0x200000u;  // a corpse (immobilized)
                target.info.hitPoints = 1 + int32_t(oorRng() % 5);  // the life below one demon's
            } else {
                target.info.flags &= ~0x200000u;
                target.info.hitPoints = 1000 + int32_t(oorRng() % 500);  // more than the archangels raise
            }
            ++oorCases;
        }
        b.field.specialTerrain = r() % 8 == 0 ? 2 : int32_t(r() % 2);
        b.antiMagicGarrison = r() % 8 == 0;
        for (int k = 0; k < 2; ++k)
            if (w.hasHero[k] && r() % 8 == 0) w.heroes[k].bodyArtifacts[r() % 13].id = 0x7e;  // the Orb of Inhibition
        WriteWorld(s, w);
        const CombatContext c = s.Context(b.field, int32_t(r() % 3));
        const h3::ui::CreatureSpellErrorResult ours = h3::ui::CreatureSpellError(b, cur, texts, c);
        if (ours.refused) {
            ++refused;
            continue;
        }
        char buffer[768];
        std::strcpy(buffer, "<unchanged>");
        const bool theirs =
            ref::CallThis<uint8_t>(kShowCreatureSpellError, Vp(s.cm), Vp(buffer), Vp(s.Stack(cur))) != 0;
        errors.Check(theirs == ours.shown && (!theirs || ours.text == buffer),
                     "it " + Str(it) + " caster " + Str(caster.type) + " hex " + Str(hex) + ": image " +
                         Str(int(theirs)) + " \"" + buffer + "\", port " + Str(int(ours.shown)) + " \"" + ours.text +
                         "\"");
        if (ours.shown) {
            ++shown;
            ++kinds[ours.text.substr(0, 5)];
        }
    }
    std::printf("  %d cases (%d archangels short of power, %d targets of a type outside 0..150), %d messages, %d "
                "refused; by line:", errors.runs, archangelBias, oorCases, shown, refused);
    for (const auto& [k, n] : kinds) std::printf(" %s %d", k.c_str() + 2, n);
    std::printf("\n");
    CHECK_EQ(errors.bad, 0);
    CHECK(kinds.size() >= 10);
}

namespace {
std::string g_dialogText;
int g_dialogType = 0, g_dialogCount = 0;
int __fastcall CaptureNormalDialog(const char* text, int type, int, int, int, int, int, int, int, int, int, int) {
    g_dialogText = text ? text : "(null)";
    g_dialogType = type;
    ++g_dialogCount;
    return 0;
}
}  // namespace

// The castle's towers (combat::TowerString / ViewCastleBallistaText) against the image's combatManager::getTowerString
// GOG 0x47a2d0 and viewCastleBallista GOG 0x47a380 on random battles: every fortification level, the town types, the
// town's buildings (calcNumLevelArchers), the sections standing or destroyed (levels around 0), direct calls of the
// string with odd archer counts and skills; the dialog's text and type must match.
TEST(Diff_CombatCastleTowers) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    constexpr ref::Addr kLoadWalls = {0x462570, 0};        // fastcall combatManager::loadWallTraitsTable
    constexpr ref::Addr kTowerString = {0x479c00, 0};      // thiscall cm::getTowerString(std::string* out, wall, n, skill)
    constexpr ref::Addr kViewBallista = {0x479cb0, 0};     // thiscall cm::viewCastleBallista(isQuickInfo)
    constexpr ref::Addr kNormalDialogAt = {0x4f6c00, 0};   // fastcall normalDialog(text, type, 10 more)
    CHECK(ref::CallFast<uint8_t>(kLoadWalls) == 1);
    FakeHintTexts fake;
    const h3::combat::GeneralText general = [&fake](int32_t i) {
        return i >= 0 && i < 1000 ? fake.lines[size_t(i)] : std::string();
    };
    std::vector<std::unique_ptr<EntryPatch>> patches;
    patches.push_back(std::make_unique<EntryPatch>(kNormalDialogAt, reinterpret_cast<const void*>(&CaptureNormalDialog)));
    std::mt19937 r(47380);
    Counter strings, dialogs;
    int refused = 0, shown = 0, castles = 0, destroyed = 0;
    for (int it = 0; it < test::Cases(4000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.field.hasTown = r() % 16 != 0;
        b.field.siege = int32_t(r() % 4);
        b.field.townType = uint8_t(r() % 9);
        for (int32_t& level : b.wallLevel) level = int32_t(r() % 5) - 1;
        WriteWorld(s, w);
        if (!b.field.hasTown) continue;  // the image reads the null town: not run
        // getTowerString directly: any section, archers and skill around 0.
        const int32_t wall = int32_t(r() % 18), archers = int32_t(r() % 40) - 5, skill = int32_t(r() % 30) - 5;
        const std::optional<std::string> mine = h3::combat::TowerString(b, wall, archers, skill, s.db.walls, general);
        if (mine) {
            uint8_t out[16] = {};
            ref::CallThis<void*>(kTowerString, Vp(s.cm), Vp(out), wall, archers, skill);
            const std::string theirs = TakeImageString(out);
            strings.Check(theirs == *mine, "it " + Str(it) + " wall " + Str(wall) + ": \"" + theirs + "\" / \"" + *mine +
                                               "\"");
            destroyed += b.wallLevel[size_t(wall)] <= 0;
        } else {
            ++refused;
        }
        // viewCastleBallista, quick info or not.
        const int quick = int(r() % 2);
        std::string text;
        const std::optional<bool> ours = h3::combat::ViewCastleBallistaText(b, s.db.walls, general, text);
        if (!ours) {
            ++refused;
            continue;
        }
        g_dialogCount = 0;
        ref::CallThis<void>(kViewBallista, Vp(s.cm), quick);
        const bool theirShown = g_dialogCount == 1;
        dialogs.Check(theirShown == *ours && (!*ours || (g_dialogText == text && g_dialogType == (quick ? 4 : 1))),
                      "it " + Str(it) + " siege " + Str(b.field.siege) + ": image " + Str(int(theirShown)) + " \"" +
                          g_dialogText + "\", port " + Str(int(*ours)) + " \"" + text + "\"");
        shown += *ours;
        castles += *ours && b.field.siege == 3;
    }
    std::printf("  %d strings (%d destroyed), %d dialogs (%d castles), %d refused\n", strings.runs, destroyed, shown,
                castles, refused);
    CHECK_EQ(strings.bad, 0);
    CHECK_EQ(dialogs.bad, 0);
    CHECK(shown > 0 && castles > 0 && destroyed > 0);
}

namespace {
namespace vs {
constexpr ref::Addr kViewSpells = {0x59ec10, 0};  // thiscall combatManager::viewSpells() -> int
constexpr ref::Addr kBookCtor = {0x59c0f0, 0};    // thiscall TSpellbookWindow(hero&, army*, context, magicTerrain)
constexpr ref::Addr kDoModal = {0x5ffa20, 0};     // thiscall heroWindow::DoModal(int)
constexpr ref::Addr kBookDtor = {0x59cbf0, 0};    // thiscall TSpellbookWindow::~TSpellbookWindow()
constexpr int32_t kCancel = 0x7801;               // DIALOG_RETURN_CANCEL
}  // namespace vs

int32_t g_bookChoice = -1;
int g_booksOpened = 0;
void* __fastcall FakeBookCtor(void* self, void*, void*, void*, int, int) {
    ++g_booksOpened;
    return self;
}
int __fastcall FakeDoModal(void*, void*, int) {
    uint8_t* wm = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(hc::kWindowManager)));
    Put32(wm + 0x38, uint32_t(g_bookChoice == -1 ? vs::kCancel : g_bookChoice));
    return 0;
}
void __fastcall FakeBookDtor(void*, void*) {}
}  // namespace

// combatManager::viewSpells, ours (ViewSpells) against the image's on random visible battles: the side's hero or none,
// a spell already cast this round (with and without the debug flag), the anti-magic garrison, the Orb of Inhibition
// on either hero, the spell book's choice (any spell or closed: the TSpellbookWindow and its DoModal stubbed to
// return it), cursed ground (the restriction code 2) for spells above level 1, the Recanter's Cloak on either hero
// for spells above level 2. The result and the number of messages must match.
TEST(Diff_CombatHuman_ViewSpells) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (!Eng()) SKIP("ENG addresses only");
    Patches patches;
    EntryPatch ctor(vs::kBookCtor, reinterpret_cast<const void*>(&FakeBookCtor));
    EntryPatch modal(vs::kDoModal, reinterpret_cast<const void*>(&FakeDoModal));
    EntryPatch dtor(vs::kBookDtor, reinterpret_cast<const void*>(&FakeBookDtor));
    std::mt19937 r(4711);
    Counter results, dialogs;
    int refused = 0, opened = 0, chosen = 0, messages = 0;
    for (int it = 0; it < test::Cases(2000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.field.hidden = false;
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        b.spellsCast[size_t(side)] = r() % 6 == 0;
        b.debugFlags[0] = r() % 4 == 0;
        b.antiMagicGarrison = r() % 8 == 0;
        b.field.specialTerrain = int32_t(r() % 4);
        for (int k = 0; k < 2; ++k) {
            HeroState& h = w.heroes[k];
            for (const int32_t art : {0x7e, 0x53})
                if (r() % 8 == 0) h.bodyArtifacts[r() % 19] = {art, -1};
        }
        const int32_t choice = r() % 8 == 0 ? -1 : int32_t(r() % 70);
        WriteWorld(s, w);
        s.cm[0x13d74] = b.debugFlags[0];  // m_debugNoSpellLimit (WriteWorld leaves the debug flags)
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, int32_t(r() % 3));
        DialogAnswers log;
        const std::optional<int32_t> o = ViewSpells(ours.b, choice, &log, c);
        if (!o) {
            ++refused;
            continue;
        }
        Patches::Script({});
        g_bookChoice = choice;
        const int before = g_booksOpened;
        const int32_t theirs = ref::CallThis<int32_t>(vs::kViewSpells, Vp(s.cm));
        const std::string where = "it " + Str(it) + " side " + Str(side) + " choice " + Str(choice);
        results.Check(theirs == *o, where + ": result " + Str(theirs) + "/" + Str(*o));
        dialogs.Check(int(log.shown.size()) == Patches::Dialogs(),
                      where + ": dialogs " + Str(int(log.shown.size())) + "/" + Str(Patches::Dialogs()));
        opened += g_booksOpened != before;
        chosen += *o >= 0;
        messages += !log.shown.empty();
    }
    std::printf("  viewSpells %d: the book opened %d, a spell chosen %d, a message %d; refused %d\n", results.runs,
                opened, chosen, messages, refused);
    for (const Counter* k : {&results, &dialogs}) CHECK_EQ(k->bad, 0);
    CHECK(opened > 0 && chosen > 0 && messages > 0);
}

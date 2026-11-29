#include "app/combat.h"
#include "h3/map/player_record.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>

#include <map>

#include "app/app.h"
#include "app/av.h"
#include "app/net.h"
#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/net/net_combat.h"
#include "h3/combat/battle_start.h"
#include "h3/combat/human.h"
#include "h3/game/hero_level.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/combat/combat_results.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/input.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/view_army.h"

namespace app {

using namespace h3;
using Result = adv::VisitWorld::HumanBattleResult;

namespace {

constexpr int32_t kAngelicAlliance = 0x81;
constexpr int32_t kPointerSetCombat = 2, kPointerArrow = 6;
constexpr int32_t kAllWidgetsLow = -65535, kAllWidgetsHigh = 65535;

// The sounds of the battle through the playback host (app/av.h); without it the named ones are logged stubs.
//  - the stacks' samples: army::loadResources GOG 0x43d9f0's sample part, done on a stack's first sound here (the
//    samples are cached by name, as GetSample's are): "<prefix>move.82M" (not for a siege weapon), "attk" ("shot" for
//    the ballista, "wnce" for the other siege weapons), "wnce", "kill", "dfnd" ("wnce" for a siege weapon), "shot"
//    for a shooter, the master genie and the ogre mage, "ext1" / "ext2" for the vampires and the devils; volume 64,
//    channel 3, looping only the walk (memLooping = id != 0); army::playSample GOG 0x43d540 (memorySample),
//    army::stopSample GOG 0x43d580 (stopSample of its handle), army::waitSample (waitSample(handle, -1)); released
//    with the battle (army::initClean's dispose);
//  - loadPlaySample and waitEndSample(handle, -1) (the missiles' hit, the drawbridge), launchSample(name, -1, 3).
class Sounds : public ui::CombatSoundHost {
public:
    Sounds(App& a, const combat::Battle& battle, const game::GameDatabase& db) : app(a), b(battle), db_(db) {}
    ~Sounds() override {
        if (!app.av) return;
        for (auto& stack : samples)
            for (res::SampleResource* s : stack.second)
                if (s) app.av->DisposeSample(s);
    }
    res::SampleResource* StackSample(combat::StackRef r, int32_t id) {
        if (!app.av || r.Null() || r.Bad() || id < 0 || id >= 8) return nullptr;
        const int key = r.side * 32 + r.index;
        auto it = samples.find(key);
        if (it == samples.end()) it = samples.emplace(key, Load(b.At(r))).first;
        return it->second[size_t(id)];
    }
    void PlaySample(combat::StackRef r, int32_t sample) override {
        if (res::SampleResource* s = StackSample(r, sample)) app.av->MemorySample(s);
    }
    void StopSample(combat::StackRef r, int32_t sample) override {
        if (res::SampleResource* s = StackSample(r, sample)) app.av->StopSample(s->hsample);
    }
    void WaitSample(combat::StackRef r, int32_t sample) override {
        if (res::SampleResource* s = StackSample(r, sample)) app.av->WaitSample(s->hsample, -1);
    }
    int32_t PlaySound(const std::string& name) override {
        if (!app.av) {
            app.Stub("loadPlaySample " + name);
            return -1;
        }
        played.push_back(app.av->LoadPlaySample(name.c_str()));
        return int32_t(played.size() - 1);
    }
    void WaitSound(int32_t sound) override {
        if (!app.av || sound < 0 || size_t(sound) >= played.size()) return;
        app.av->WaitEndSample(played[size_t(sound)], -1);
        played[size_t(sound)] = {};
    }
    void LaunchSound(const std::string& name) override {
        if (app.av) return app.av->LaunchSample(name.c_str(), -1, 3);
        app.Stub("launchSample " + name);
    }

    App& app;

private:
    using StackSamples = std::array<res::SampleResource*, 8>;
    StackSamples Load(const combat::BattleStack& s) {
        StackSamples out{};
        const int32_t type = s.type;
        std::string prefix;
        if (type >= 0 && size_t(type) < db_.creatures.size()) {
            prefix = db_.creatures[size_t(type)].soundName;
        } else {
            // UI round 22: a type outside the table formats the exe row's prefix (row -596: "ah02_.def"; no such
            // sample - the original's ResourceManager reports it, ours plays none).
            const std::optional<game::CreatureInfo> row =
                app.data.heroTables.creatures ? game::CreatureInfoAt(app.data.heroTables, type) : std::nullopt;
            if (!row) return out;
            prefix = row->soundName;
        }
        const uint32_t flags = s.info.flags;
        const bool siege = (flags & combat::kSiegeWeapon) != 0;
        constexpr int32_t kBallista = 146, kMasterGenie = 37, kOgreMage = 89, kVampire = 62, kVampireLord = 63,
                          kDevil = 54, kArchDevil = 55;
        auto get = [&](const char* suffix) { return app.av->GetSample((prefix + suffix).c_str()); };
        out[combat::kSampleWalk] = siege ? nullptr : get("move.82M");
        out[combat::kSampleAttack] = get(type == kBallista ? "shot.82M" : siege ? "wnce.82M" : "attk.82M");
        out[combat::kSampleWince] = get("wnce.82M");
        out[combat::kSampleDie] = get("kill.82M");
        out[combat::kSampleDefend] = get(siege ? "wnce.82M" : "dfnd.82M");
        if ((flags & combat::kShooter) || type == kMasterGenie || type == kOgreMage)
            out[combat::kSampleShoot] = get("shot.82M");
        if (type == kVampire || type == kVampireLord || type == kDevil || type == kArchDevil) {
            out[combat::kSamplePreWalk] = get("ext1.82M");
            out[combat::kSamplePostWalk] = get("ext2.82M");
        }
        for (int i = 0; i < 8; ++i)
            if (res::SampleResource* x = out[size_t(i)]) {
                x->param1 = 64;              // memVolume
                x->param0 = 3;               // memCindex
                x->param2 = i != 0 ? 1 : 0;  // memLooping: the walk loops
            }
        return out;
    }
    const combat::Battle& b;
    const game::GameDatabase& db_;
    std::map<int, StackSamples> samples;
    std::vector<av::Sample2> played;
};

// combatManager::freeArmies GOG 0x4639e0: g_soundManager->stopAllSamples(1) (Diff_LeftoverWrappers checks the image's
// call).
static void FreeArmies(App& app) {
    if (app.av) app.av->StopAllSamples(true);
}

}  // namespace

std::optional<Result> RunHumanBattle(const CombatHostData& host, const adv::VisitWorld::HumanBattle& in) {
    App& app = *host.app;
    map::NewMapGame& g = *host.game;
    GameData& d = app.data;
    const game::GameDatabase& db = d.early.db;
    const play::AiData& ai = *host.ai;
    auto fail = [&app](const std::string& what) -> std::optional<Result> {
        app.Log("combat: " + what);
        return std::nullopt;
    };
    if (in.leftHero < 0 || size_t(in.leftHero) >= g.heroes.size() || !in.rightArmy) return fail("the sides");
    game::HeroState& left = g.heroes[size_t(in.leftHero)];
    game::HeroState* right =
        in.rightHero >= 0 && size_t(in.rightHero) < g.heroes.size() ? &g.heroes[size_t(in.rightHero)] : nullptr;

    // The exe's tables.
    combat::StartExeData sd;
    combat::StartConstants start;
    if (!d.Layout(sd) || !combat::LoadStartConstants(d.exe, sd, start)) return fail("the start constants");
    // A siege of a town type outside 0..8 (a hacked map or save): the rows past the tables, known for the GOG exe.
    if (d.gog && !combat::LoadOorSiegeRows(d.exe, start)) return fail("the out-of-range siege rows");
    combat::PathExeData pd;
    combat::PathConstants pk;
    if (!d.Layout(pd) || !combat::LoadPathConstants(d.exe, pd, pk)) return fail("the path constants");
    ui::CombatScreenExeData cd;
    ui::CombatScreenTables tables;
    if (!d.Layout(cd) || !ui::LoadCombatScreenTables(d.exe, cd, tables)) return fail("the screen tables");

    // setupCombat's inputs.
    combat::StartInputs si;
    si.heroes = {&left, right};
    for (size_t k = 0; k < 7; ++k) {
        si.groupTypes[0][k] = left.armyTypes[k];
        si.groupCounts[0][k] = left.armyCounts[k];
        si.groupTypes[1][k] = in.rightArmy->types[k];
        si.groupCounts[1][k] = in.rightArmy->counts[k];
    }
    si.rightPlayer = in.rightPlayer;
    combat::StartTown town;
    const game::TownState* defendingTown =
        in.rightTown >= 0 && size_t(in.rightTown) < g.towns.size() ? &g.towns[size_t(in.rightTown)] : nullptr;
    if (defendingTown) {
        town.type = int8_t(defendingTown->type);
        town.built = defendingTown->built;
        town.built2 = defendingTown->builtIncluded;
        town.legal = defendingTown->buildable;
        si.town = &town;
    }
    std::vector<combat::MineInfo> mines;
    for (const map::Mine& m : g.map.map.objects.mines) mines.push_back({m.type, m.abandoned});
    const int32_t px = int32_t(in.point & 0x3ff), py = int32_t((in.point >> 16) & 0x3ff),
                  pz = int32_t((in.point >> 26) & 0xf);
    const int32_t size = g.map.map.body.size;
    const std::optional<combat::BattleSite> site =
        combat::SiteAt(g.map.map.body, g.map.map.objects, g.heroes, &mines, size, size, px, py, pz);
    if (!site) return fail("the battle's site");
    si.site = *site;
    for (int p = 0; p < 8; ++p) {
        combat::StartPlayer& sp = si.players[size_t(p)];
        sp.human = g.players[size_t(p)].human;
        sp.localHuman = uint8_t(sp.human && app.world.playerIsLocal[size_t(p)]);
        const std::optional<bool> alliance = adv::HasGivenArtifact(g, p, kAngelicAlliance, *ai.tables);
        sp.angelicAlliance = uint8_t(alliance.value_or(false));
    }
    si.x = px;
    si.y = py;
    si.seed = in.seed;
    si.surrounded = in.alternateLayout;  // setupCombat's last argument: the creature banks' surrounded layout
    si.start = &start;
    si.walls = &db.walls;
    si.heroInfo = &db.heroes;

    // The battle and its logic's worlds.
    auto battle = std::make_unique<combat::Battle>();
    combat::Battle& b = *battle;
    b.field.hidden = false;
    const game::Config& cfg = d.early.startup.prefs.config;
    b.options.autoCreatures = cfg.combatAutoCreatures;
    b.options.autoSpells = cfg.combatAutoSpells;
    b.options.catapult = cfg.combatCatapult;
    b.options.ballista = cfg.combatBallista;
    b.options.firstAidTent = cfg.combatFirstAidTent;
    combat::CombatContext c;
    c.field = &b.field;
    c.tables = ai.tables;
    c.creatures = host.stats;
    c.spells = &db.spells;
    c.constants = ai.constants;
    c.attack = ai.attack;
    c.mapKind = g.mapKind;
    c.now = app.Time();
    Random& rng = g.rng;
    combat::StartGlobals sg;
    if (!combat::SetupCombat(b, si, c, rng, sg)) return fail("setupCombat");
    if (in.level) in.level->lastSeed = sg.lastSeed;
    g.lastSeed = sg.lastSeed;

    combat::LuckMoraleWorld ownLw;
    const combat::LuckMoraleWorld* lw = in.artifacts ? in.artifacts->towns : nullptr;
    if (!lw) {
        ownLw.masks = ai.masks;
        ownLw.mapKind = g.mapKind;
        for (const game::TownState& t : g.towns) {
            combat::TownBuildings tb;
            tb.type = t.type;
            std::memcpy(tb.built, &t.built, 8);
            std::memcpy(tb.built2, &t.builtIncluded, 8);
            ownLw.towns.push_back(tb);
        }
        for (int p = 0; p < 8; ++p) {
            ownLw.players[size_t(p)].townsCount = g.playerTowns[size_t(p)].count;
            for (size_t k = 0; k < 48 && k < g.playerTowns[size_t(p)].towns.size(); ++k)
                ownLw.players[size_t(p)].towns[k] = g.playerTowns[size_t(p)].towns[k];
        }
        lw = &ownLw;
    }
    combat::RetreatWorld rw;
    rw.difficulty = g.difficulty;
    rw.victoryType = int8_t(g.map.header.U8(0x30));
    rw.victoryHeroId = g.map.header.I32(0x64);
    rw.artifactValue = [&in](const game::HeroArtifact& a, int32_t player) -> std::optional<int32_t> {
        if (!in.artifacts) return std::nullopt;
        return adv::AiValueOfArtifactForPlayer(a, player, *in.artifacts);
    };
    std::array<int32_t, 8> gold{};
    for (int p = 0; p < 8; ++p) gold[size_t(p)] = g.players[size_t(p)].resources[6];
    combat::TownBuildings defending;
    combat::AiTown aiTown;
    if (defendingTown) {
        defending.type = defendingTown->type;
        std::memcpy(defending.built, &defendingTown->built, 8);
        std::memcpy(defending.built2, &defendingTown->builtIncluded, 8);
        aiTown.built = defendingTown->built;
        aiTown.owner = defendingTown->owner;
        aiTown.number = defendingTown->number;
    }
    combat::CombatSearch search;
    combat::LoopInputs loop;
    loop.heroes = {&left, right};
    loop.search = &search;
    loop.retreat = &rw;
    loop.path = &pk;
    loop.ballistics = &db.ballistics;
    loop.now = app.Time();
    loop.gold = &gold;
    loop.luckWorld = lw;
    loop.town = defendingTown ? &defending : nullptr;
    loop.cellSpecial = site->specialTerrain;
    loop.aiTown = defendingTown ? &aiTown : nullptr;
    combat::DialogAnswers answers;
    loop.answers = &answers;
    // A network game: the battle's messages over the session (combatManager::main's getRemoteData, the actions sent
    // by the machine in control, the end of the placement; g_combatControlNetPos names the other side's seat).
    combat::LoopNet loopNet;
    if (Net(app).RemoteOn()) {
        NetSession& net = Net(app);
        b.options.network = 1;
        loopNet.getRemoteData = [&net] {
            std::vector<uint8_t> out;
            if (h3::net::NetMsg* m = net.GetRemoteData()) {
                out.assign(reinterpret_cast<const uint8_t*>(m), reinterpret_cast<const uint8_t*>(m) + m->size);
                h3::net::DestroyMsg(m);
            }
            return out;
        };
        loopNet.receiveChat = [&net](const char* text, int32_t from) { net.ReceiveChat(text, from); };
        loopNet.playerDrop = [&net, &b, &app](uint32_t dpid) {
            h3::net::CombatDropWorld w;
            w.playerIds = b.playerIds;
            w.sideRetreated1 = &b.f132b0[1];
            w.resetCycleTimers = [] {};
            w.checkWin = [](int32_t&, int32_t&) {};
            int32_t id = 0, code = 0;
            const bool handled = h3::net::HandleCombatPlayerDrop(net.st, net, w, dpid, id, code);
            (void)app;
            return handled && id == 0x4000;
        };
        loopNet.transmit = [&net](const std::vector<uint8_t>& msg, int32_t side) {
            std::vector<uint8_t> copy = msg;
            const int32_t toWho = net.st.combatControlNetPos[size_t(1 - side) & 1];
            return net.Transmit(reinterpret_cast<h3::net::NetMsg*>(copy.data()), toWho, false, true) != 0;
        };
        loopNet.time = [&app] { return app.Time(); };
        loop.net = &loopNet;
    }
    // aiCheckRetreat reads the acting side's owner: its gold, towns and player.
    auto prepareSide = [&](int32_t side) {
        if (side < 0 || side > 1) return;
        const int32_t player = b.playerIds[size_t(side)];
        rw.playerId = player;
        rw.towns.clear();
        rw.defendingBuilt = defendingTown ? defendingTown->builtIncluded : 0;
        if (player < 0 || player > 7) return;
        rw.gold = gold[size_t(player)];
        const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
        // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h); a slot
        // in unknown memory is passed as a missing town (aiCheckRetreat refuses it).
        for (int k = 0; k < pt.count; ++k) {
            combat::RetreatWorld::Town t;
            const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, k);
            const int32_t id = slot ? *slot : -1;
            t.exists = slot && id >= 0 && size_t(id) < g.towns.size();
            if (t.exists) {
                t.built = g.towns[size_t(id)].builtIncluded;
                t.defending = id == in.rightTown;
            }
            rw.towns.push_back(t);
        }
    };

    // The screen, the window and the view the logic draws through.
    ui::CombatScreen scr;
    scr.ui = &app.ui;
    scr.data.tables = &tables;
    scr.data.db = &db;
    scr.data.heroTables = &d.heroTables;  // UI round 22: the rows past the creature table
    scr.data.mapKind = g.mapKind;
    scr.data.start = &start;  // a hero class outside 0..17: the rows past the class table (GOG)
    scr.prefs = {cfg.showCombatGrid, cfg.showCombatMouseHex, cfg.combatShadeLevel, cfg.combatArmyInfoLevel,
                 cfg.combatSpeed};
    scr.tinyFont = app.ui.GetFont("tiny.fnt");
    scr.systemPalette = &d.systemPalette;
    for (int p = 0; p < 8; ++p)
        scr.localHumanPlayers[size_t(p)] = uint8_t(g.players[size_t(p)].human && app.world.playerIsLocal[size_t(p)]);
    scr.remoteOn = Net(app).RemoteOn() ? 1 : 0;  // safeRandom: the clock in a network game
    scr.immersion = [](const char*) {};
    ui::CombatView view(scr, b, db);
    Sounds sounds(app, b, db);
    view.sounds = &sounds;
    view.search = &search;
    view.path = &pk;
    view.context = &c;
    std::unique_ptr<ui::CombatWindow> window;
    std::unique_ptr<ui::CombatWindowLink> windowLink;  // drawFrame's chat text and info panels
    ui::CombatWindowWorld ww;
    ww.texts = &db.texts;
    ww.localPlayer = host.localPlayer;
    ww.quickCombat = false;
    view.message = [&window](const std::string& text, bool keep, bool priority) {
        if (window) window->CombatMessage(text.c_str(), keep, priority);
    };
    // combatManager::open's visible start: stopAllSamples(1), "battle%02d.wav" by loadPlaySample, the fade out; after
    // the fade in, waitEndSample(sample, 10000) and the combat music startMP3("combat%02d", 0, 1).
    av::Sample2 openingSample;
    view.battleOpening = [&app, &openingSample](int32_t sample) {
        if (app.av) {
            app.av->StopAllSamples(true);
            char name[20];
            std::snprintf(name, sizeof name, "battle%02d.wav", sample);
            openingSample = app.av->LoadPlaySample(name);
        } else {
            app.Stub("battle sample " + std::to_string(sample));
        }
        app.wm->FadeScreen(1, 4, true);
    };
    view.battleOpened = [&](int32_t music) {
        ui::OpenCombatScreen(scr, b);
        scr.combatShowIt = 1;
        ww.bothHuman = b.notAi[0] && b.notAi[1];
        ww.panelPlayer = b.playerIds[size_t(b.currentActiveSide & 1)];
        window = std::make_unique<ui::CombatWindow>(app.ui, ww, b.tacticsPhase != 0);
        windowLink = std::make_unique<ui::CombatWindowLink>(*window);
        scr.window = windowLink.get();
        app.wm->AddWindow(window.get(), -1, true);
        ui::DrawFrame(scr, b, true, false, false, 0, true, false);
        window->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        app.ui.timers[0] = app.Time();
        // combatManager::open's kbChangeMenu(g_gameMenu) GOG 0x4f8180 and the combat menu's three debug items
        // unchecked (CheckMenuItem(g_activeMenu, 0xb798 / 0xb79c / 0xb79b, MF_UNCHECKED)).
        app.KbChangeMenu(app.menuBar.gameMenu);
        for (uint32_t item : {0xb798u, 0xb79cu, 0xb79bu}) app.CheckMenuItem(item, 0);
        app.wm->UpdateScreen();
        app.SetPointer(kPointerArrow, kPointerSetCombat);
        app.ShowPointer(true);
        app.wm->FadeScreen(0, 4, false);
        if (app.av) {
            app.av->WaitEndSample(openingSample, 10000);
            char name[100];
            std::snprintf(name, sizeof name, "combat%02d", music);
            app.av->StartMp3(name, 0, true);
        } else {
            app.Stub("combat music " + std::to_string(music));
        }
        app.ui.timers[8] = app.Time();
    };
    // combatManager::open GOG 0x462a20's tactics help (uitest11: was a stub): for the placing side's local human player
    // with the help still enabled (playerData +0x88, m_placementHelpEnabled), normalDialogTimeOut(genrltxt 373, 1,
    // 10000, ...) and the flag cleared (it is saved with the player: once per player and game).
    view.placementHelp = [&app, &g, &view](int32_t player) {
        constexpr size_t kPlacementHelp = 0x88;
        constexpr int32_t kTextPlacementHelp = 373;
        if (player < 0 || player > 7) return;
        std::array<uint8_t, 0x168>& raw = app.state.rest.players[size_t(player)].raw;
        if (!raw[kPlacementHelp]) return;
        if (!g.players[size_t(player)].human || !app.world.playerIsLocal[size_t(player)]) return;  // isLocalHuman
        app.RunNormalDialog(ui::screens::NormalDialogTimeOut(view.General(kTextPlacementHelp), 1, 10000));
        raw[kPlacementHelp] = 0;
    };
    view.inputFlush = [&app] { app.input->Flush(); };
    view.placementEnded = [&window] {
        if (window) window->EndPlacementPhase();
    };
    view.spellButtonDimmed = [&window] {
        if (window) window->WidgetSetStatus(ui::kCombatSpell, 0x4008);
    };
    view.actionStart = [&window, &app](bool hasAction) {
        if (!window) return;
        window->ClearCombatMessages();
        for (auto& p : window->heroPanels)
            if (p) p->UnShow();
        for (auto& p : window->creaturePanels)
            if (p) p->UnShow();
        if (hasAction) app.SetPointer(kPointerArrow, kPointerSetCombat);
    };
    view.controlStart = [&] {
        if (!b.autoCombat && !b.options.goSolo) app.input->Flush();
        app.SetPointer(kPointerArrow, kPointerSetCombat);
    };
    // getControl GOG 0x4782d0's buttons (h3/ui/combat/combat_window.h, CombatControlButtons).
    view.controlButtons = [&] {
        if (!window) return;
        const int32_t player = b.playerIds[size_t(b.currentActiveSide & 1)];
        const bool local = player >= 0 && player < 8 && g.players[size_t(player)].human && app.world.playerIsLocal[size_t(player)];
        ui::CombatControlButtons(*window, b, local, defendingTown ? &defending : nullptr, *ai.masks, *c.tables);
    };
    view.mouseReset = [&](bool humanSide) {
        if (humanSide) {
            if (window) window->ClearCombatMessages();
            app.input->ForceMouseMove();
        } else {
            app.SetPointer(kPointerArrow, kPointerSetCombat);
        }
    };
    b.view = &view;

    prepareSide(b.currentActiveSide);
    if (!combat::OpenBattle(b, si, loop, c, rng, sg) || !window) {
        if (window) app.wm->RemoveWindow(window.get());
        scr.window = nullptr;
        ui::CloseCombatScreen(scr, b);
        return fail("combatManager::open");
    }

    // The battle: combatManager::main over the executive until checkWin ends it.
    combat::BattleEndInputs end;
    end.heroes = {&left, right};
    end.level = in.level;
    end.heroWorld = in.artifacts ? in.artifacts->heroWorld : nullptr;
    std::optional<map::OwnedArtifactContext> owned;  // the loot's giveArtifact asks the local player (notify 1)
    if (host.owned) {
        owned = *host.owned;
        owned->localPlayer = host.localPlayer;
        end.owned = &*owned;
    }
    end.world = lw;
    ui::CombatManagerWorld mw;
    mw.loop = &loop;
    mw.end = &end;
    mw.context = &c;
    mw.rng = &rng;
    mw.db = &db;
    mw.gold = &gold;
    mw.prepareSide = prepareSide;
    mw.dialog = [&app](const std::string& text, int32_t type) {
        ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = type;
        return app.RunNormalDialog(a);
    };
    // viewSpells' book: TSpellbookWindow(hero, the other side's army group, the combat context, the battle's spell
    // restriction) run modally; the spell chosen or -1 (cancel).
    mw.spellBook = [&](int32_t side) {
        const game::HeroState* h = b.field.heroes[size_t(side)];
        if (!h || h < g.heroes.data() || h >= g.heroes.data() + g.heroes.size()) return -1;
        ui::screens::SpellbookWindow book(app.world, int(h - g.heroes.data()), b.armyGroupTypes[size_t(1 - side)].data(),
                                          ui::screens::kContextCombat, b.field.specialTerrain);
        book.DoModal(false);
        const int r = app.ui.wm->dialogReturn;
        return r == ui::screens::SpellbookWindow::kCancel || r < 0 ? -1 : int32_t(r);
    };
    // combatSystemOptions: the options window over g_config, then the screen's and the battle's copies of the options.
    game::Config& config = d.early.startup.prefs.config;
    mw.optionsWindow = [&](int32_t side) {
        ui::CombatOptionsInputs oi;
        oi.config = &config;
        oi.texts = &db.texts;
        oi.panelPlayer = b.playerIds[size_t(side)];
        oi.directSound = app.av && app.av->SoundActive();  // g_soundManager->m_ds
        oi.message = [&app](const char* text) {
            ui::screens::NormalDialogArgs a;
            a.text = text;
            app.RunNormalDialog(a);
        };
        oi.adjustMusicVolumes = [&app] {
            if (app.av) return app.av->AdjustMusicVolumes();
            app.Stub("soundManager::adjustMusicVolumes");
        };
        oi.adjustSoundVolumes = [&app] {
            if (app.av) return app.av->AdjustSoundVolumes();
            app.Stub("soundManager::adjustSoundVolumes");
        };
        oi.writePrefs = [&app] { app.WritePrefs(); };  // writePrefs 0x50c1b0 (h3_game's own registry copy)
        ui::CombatOptionsWindow options(app.ui, oi);
        options.RunModal();
        scr.prefs = {config.showCombatGrid, config.showCombatMouseHex, config.combatShadeLevel,
                     config.combatArmyInfoLevel, config.combatSpeed};
        b.options.autoCreatures = config.combatAutoCreatures;
        b.options.autoSpells = config.combatAutoSpells;
        b.options.catapult = config.combatCatapult;
        b.options.ballista = config.combatBallista;
        b.options.firstAidTent = config.combatFirstAidTent;
    };
    mw.setPointer = [&app](int32_t frame, int32_t set) { app.SetPointer(frame, set); };
    // combatManager::viewArmy GOG 0x468860: the creature window by the stack's cell (h3/ui/screens/view_army.h); the
    // Faerie Dragon's cast button casts its spell as the F key does (initiateSpell(spell, 1), a move becomes a cast).
    ui::CombatManager* managerPtr = nullptr;  // set once the manager exists (the cast button's initiateSpell)
    mw.viewArmy = [&](combat::StackRef r, bool quick) {
        if (r.Null() || r.Bad()) return;
        const combat::BattleStack& s = b.At(r);
        if (s.position < 0 || s.position >= combat::kHexCount) return app.Stub("combatManager::viewArmy: a stack off the grid");
        app.world.refused = false;
        const bool cast = ui::screens::ViewBattleArmy(app.world, b, r, b.squareX[size_t(s.position)],
                                                      b.squareY[size_t(s.position)], quick, c, *lw);
        if (app.world.refused) app.Log("combatManager::viewArmy met what is not reproduced");
        if (!cast) return;
        // initiateSpell(spell, 1) with its target dialog (the manager's), then a hero's order becomes the creature's.
        if (!managerPtr || !managerPtr->InitiateSpell(s.faerieDragonSpell, true)) return;
        if (b.nextAction == 1) b.nextAction = 10;
    };
    mw.refused = [&app](const std::string& what) { app.Log("combat refused: " + what); };
    if (std::getenv("H3_NET_TRACE")) mw.trace = [&app](const std::string& what) { app.Log("combat: " + what); };
    combat::VictoryPageTexts pageTexts;
    pageTexts.general = [&db](int32_t line) { return ui::screens::TextLine(db.texts, game::TextFileId::General, line); };
    pageTexts.spellName = [&db](int32_t spell) {
        return spell >= 0 && size_t(spell) < db.spells.size() ? db.spells[size_t(spell)].name : std::string();
    };
    end.pageTexts = &pageTexts;
    end.windowHost = true;  // the local human's experience after the results window (VictoryAfterWindow)
    ui::CombatManager manager(app.ui, scr, view, *window, b, mw);
    managerPtr = &manager;
    app.battle = &b;
    // The menu's commands while the battle runs (handleAppSpecificMenuCommands GOG 0x4f4350 through Game::MenuCommand):
    // g_combatManager active, its side and heroes (the game's records), its debug flags, m_backgroundDrawn,
    // cheatKillSide GOG 0x4693a0, placeAllObstacles GOG 0x466a70, drawFrame(1, 0, 0, 0, 1, 0) GOG 0x494440.
    app.battleMenuWorld = [&](adv::MenuCheatWorld& w) {
        w.combatActive = true;
        w.combatSide = b.currentActiveSide;
        for (size_t side = 0; side < 2; ++side) w.combatHeroes[side] = const_cast<game::HeroState*>(b.field.heroes[side]);
        w.combatDebugFlags = b.debugFlags.data();
        w.combatBackgroundDrawn = &scr.backgroundDrawn;
        w.cheatKillSide = [&](int32_t side, bool& cheated) {
            return combat::CheatKillSide(b, side, cheated, rng) ? 0 : map::kNotReproduced;
        };
        w.placeAllObstacles = [&] { return combat::PlaceAllObstacles(b, start, c, rng) ? 0 : map::kNotReproduced; };
        w.drawFrame = [&] { ui::DrawFrame(scr, b, true, false, false, 0, true, false); };
    };
    ui::screens::ExecutiveDialog(app.world, manager);
    app.battleMenuWorld = nullptr;
    app.battle = nullptr;
    app.Log(std::string("combat: the manager ended (") + (manager.over ? "over" : "not over") +
            (manager.failed ? ", failed: " + manager.failure : std::string()) + ", winner " + std::to_string(b.winner) + ")");

    if (manager.over) {
        // The army groups back (updateArmyGroup wrote them): the visiting hero's, the right side's (a defending hero's too).
        for (size_t k = 0; k < 7; ++k) {
            left.armyTypes[k] = b.armyGroupTypes[0][k];
            left.armyCounts[k] = b.armyGroupCounts[0][k];
            in.rightArmy->types[k] = b.armyGroupTypes[1][k];
            in.rightArmy->counts[k] = b.armyGroupCounts[1][k];
            if (right) {
                right->armyTypes[k] = b.armyGroupTypes[1][k];
                right->armyCounts[k] = b.armyGroupCounts[1][k];
            }
        }
        for (int p = 0; p < 8; ++p) g.players[size_t(p)].resources[6] = gold[size_t(p)];
    }

    // doVictory's UI after the logic: the log cleared, the pointer, the screen darkened, the results window with its
    // music; for the local human winner the pages of the spells Eagle Eye learned and of the looted artifacts (their
    // pickup samples' rolls were made by DoVictory).
    if (manager.result && manager.result->windowSide >= 0) {
        const combat::BattleResult& res = *manager.result;
        window->CombatMessage("", false, false);
        app.SetPointer(kPointerArrow, kPointerSetCombat);
        app.wm->screen->Darken(0, 0, 800, 600);
        app.wm->UpdateScreen();
        ui::CombatResultsInputs ri;
        ri.attacker = &left;
        ri.defender = right;
        ri.mySide = res.windowSide;
        ri.winningSide = res.winner;
        ri.isSiege = b.field.hasTown != 0;
        ri.experience = res.windowExperience;
        ri.surrendered = end.surrendered;
        ri.retreated = end.retreated;
        ri.localPlayer = host.localPlayer;
        ri.battle = &b;
        ri.db = &db;
        ri.tables = &d.heroTables;  // oor-battle: a hero-less side's stack named by the exe's row
        ri.videoOpen = [&app](int32_t id) { app.VideoOpen(id, 272, 89, 0, 0, 1, 1, 1); };
        ri.videoClose = [&app] { app.VideoClose(); };
        {
            ui::CombatResultsWindow results(app.ui, ri);
            // startMP3(g_combatResultMusic[g_combatResult], 1, 1): played once.
            if (app.av)
                app.av->StartMp3(ui::kCombatResultMusic[results.combatResult], 1, true);
            else
                app.Stub(std::string("startMP3 ") + ui::kCombatResultMusic[results.combatResult]);
            results.RunModal();
        }
        // doVictory after the window: the local human winner's experience, the pages' pickup rolls.
        if (!combat::VictoryAfterWindow(b, *manager.result, end)) app.Log("combat: doVictory's experience refused");
        // showEagleEye GOG 0x476fe0 and showLootedArtifacts GOG 0x4772b0 (combat::EagleEyePages, LootedArtifactPages):
        // each page's pickup sample, then extendedDialog(text, rewards, -1, -1, 0).
        for (const combat::VictoryPage& page : manager.result->pages) {
            char name[20];
            std::snprintf(name, sizeof name, "pickup%02d.82M", page.pickupSample);
            if (app.av)
                app.av->LaunchSample(name, -1, 3);
            else
                app.Stub(std::string("launchSample ") + name);
            app.RunExtendedDialog(page.text, page.rewards);
        }
    }
    // close: freeArmies, the screen faded, the window and the pictures released.
    FreeArmies(app);
    app.wm->FadeScreen(1, 4, true);
    app.wm->RemoveWindow(window.get());
    scr.window = nullptr;
    windowLink.reset();
    window.reset();
    ui::CloseCombatScreen(scr, b);
    b.view = nullptr;
    if (!manager.over) return fail("the battle did not end: " + manager.failure);

    Result r;
    r.winner = b.winner;
    app.lastBattleWinner = b.winner, ++app.battlesFought;
    r.raisedCount = b.raisedCount;
    r.raisedType = b.raisedType;
    r.retreated = end.retreated != 0;  // g_combatRetreated / g_combatSurrendered for doCombat's heroLoses
    r.surrendered = end.surrendered != 0;
    return r;
}

}  // namespace app

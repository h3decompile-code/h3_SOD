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
#include "app/control/access.h"
#include "app/av.h"
#include "app/host_effects.h"
#include "app/net.h"
#include "app/recorder.h"
#include "app/replay/player.h"
#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/combat/hd_replay.h"
#include "h3/content/text.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/net/net_combat.h"
#include "h3/combat/battle_start.h"
#include "h3/combat/human.h"
#include "h3/core/refusal.h"
#include "h3/game/hero_level.h"
#include "h3/game/victory.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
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

// A quick combat's combatManager under the executive (callManager GOG 0x4b0c70's mainLoop 0x4b0e40): one message per
// main GOG 0x4740d0, with nothing to draw and every stack the computer's (isComputerAction), so the battle takes one
// step per loop pass and the input is polled between the steps as the original polls it. `step` runs one main and
// gives false once the battle is over (or failed): the executive's loop is then terminated (checkWin's command).
class HiddenCombatManager : public ui::screens::Manager {
public:
    explicit HiddenCombatManager(std::function<bool()> step) : step_(std::move(step)) {}
    int Open() override {
        status = 1;
        return 0;
    }
    void Close() override {}
    // host: playerDrop - CNetMsgHandler::setAbortPopupMsg GOG 0x557910 (a handled drop parked in the battle's pause:
    // h3::net::CombatNetPause::ParkDroppedMsg from loopNet.playerDrop)
    int Main(ui::Message& msg) override {
        if (done_ || !step_()) {
            done_ = true;
            msg.id = ui::kMsgExecutive;
            msg.codeX = ui::screens::kExecTerminate;
            return ui::kForward;
        }
        return ui::kConsume;
    }

private:
    std::function<bool()> step_;
    bool done_ = false;
};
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
        if (!app.av || r.Null() || r.Bad() || id < 0 || id >= kStackSamples) return nullptr;
        const int key = r.side * 32 + r.index;
        auto it = samples.find(key);
        if (it == samples.end()) it = samples.emplace(key, Load(b.At(r))).first;
        return it->second[size_t(id)];
    }
    // army::playSample GOG 0x43d540: memorySample(m_armySample[id]) - recorded by its name with or without the
    // playback host (the headless App loads no samples).
    void PlaySample(combat::StackRef r, int32_t sample) override {
        // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (every caller in h3/combat tests Shown(b) first)
        if (r.Null() || r.Bad() || sample < 0 || sample >= kStackSamples) return;
        const SampleNames names = Names(b.At(r));
        const std::string& name = names[size_t(sample)];
        if (name.empty()) return;
        app.SoundMemorySampleNamed(name.c_str(), kStackSampleChannel, kStackSampleVolume,
                                   sample != combat::kSampleWalk ? 1 : 0);
        if (!Heard()) return;
        if (res::SampleResource* s = StackSample(r, sample)) app.av->MemorySample(s);
    }
    void StopSample(combat::StackRef r, int32_t sample) override {
        // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (every caller in h3/combat tests Shown(b) first)
        if (res::SampleResource* s = StackSample(r, sample)) app.av->StopSample(s->hsample);
    }
    // A replay played faster than x1 does not wait for its sounds: they last as long as ever.
    int32_t SoundTime() const { return app.ui.passBattleFrame ? 1 : -1; }
    // Not while a replay goes ahead to a place.
    bool Heard() const { return app.platform.sound && !app.soundHeld; }
    void WaitSample(combat::StackRef r, int32_t sample) override {
        if (!Heard()) return;
        if (res::SampleResource* s = StackSample(r, sample)) app.av->WaitSample(s->hsample, SoundTime());
    }
    int32_t PlaySound(const std::string& name) override {
        app.HostEffect(fx::LoadPlaySample(name.c_str()));  // the request (App::SoundLoadPlaySample's record)
        if (!app.av || !Heard()) return -1;
        played.push_back(app.av->LoadPlaySample(name.c_str()));
        return int32_t(played.size() - 1);
    }
    void WaitSound(int32_t sound) override {
        if (!app.av || sound < 0 || size_t(sound) >= played.size()) return;
        app.av->WaitEndSample(played[size_t(sound)], SoundTime());
        played[size_t(sound)] = {};
    }
    void LaunchSound(const std::string& name) override {
        const char* sample = name == combat::BattleView::NullSoundName() ? nullptr : name.c_str();
        app.HostEffect(fx::LaunchSample(sample, -1, 3));  // the request (App::SoundLaunchSample's record)
        if (app.av && sample && Heard()) app.av->LaunchSample(sample, -1, 3);  // launchSample returns on a null name
    }
    void StopAllSamples() override { app.SoundStopAllSamples(false); }

    // ResourceManager::GetSample(name) (a fresh resource: channel 0, volume 127, param2 1), memorySample per use - its
    // record names the resource's fields as the original's (App::SoundMemorySample) - waitSample(handle, -1), Dispose.
    void OpenSoundResource(const std::string& name) override {
        resourceName = name;
        resource = app.av ? app.av->GetSample(name.c_str()) : nullptr;
    }
    int32_t PlayResourceSound(const std::string& name) override {
        if (resource) {
            const h3::av::MilesHandle h = app.SoundMemorySampleHandle(resource);
            resourcePlayed.push_back(h);
            return int32_t(resourcePlayed.size() - 1);
        }
        // The headless App: the record of a fresh resource's fields (res::SampleResource's defaults).
        constexpr int32_t kFreshChannel = 0, kFreshVolume = 0x7f, kFreshParam2 = 1;
        app.SoundMemorySampleNamed(name.c_str(), kFreshChannel, kFreshVolume, kFreshParam2);
        return -1;
    }
    void WaitResourceSound(int32_t sound) override {
        if (!app.av || sound < 0 || size_t(sound) >= resourcePlayed.size()) return;
        app.av->WaitSample(resourcePlayed[size_t(sound)], SoundTime());
    }
    void CloseSoundResource(const std::string& name) override {
        if (resource && name == resourceName) app.av->DisposeSample(resource);
        resource = nullptr;
        resourcePlayed.clear();
    }

    App& app;

private:
    res::SampleResource* resource = nullptr;
    std::string resourceName;
    std::vector<h3::av::MilesHandle> resourcePlayed;
    static constexpr int32_t kStackSamples = 8, kStackSampleChannel = 3, kStackSampleVolume = 64;
    using StackSamples = std::array<res::SampleResource*, kStackSamples>;
    using SampleNames = std::array<std::string, kStackSamples>;
    // army::loadResources' sample names (an empty name: no sample of that kind).
    SampleNames Names(const combat::BattleStack& s) {
        SampleNames out{};
        const int32_t type = s.type;
        std::string prefix;
        if (type >= 0 && size_t(type) < db_.creatures.size()) {
            prefix = mod::CreatureSoundName(type, db_.creatures[size_t(type)].soundName);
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
        constexpr int32_t kBallista = 146, kMasterGenie = 37, kOgreMage = 91, kVampire = 62, kVampireLord = 63,
                          kDevil = 54, kArchDevil = 55;
        auto get = [&](const char* suffix) { return prefix + suffix; };
        out[combat::kSampleWalk] = siege ? std::string() : get("move.82M");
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
        return out;
    }
    StackSamples Load(const combat::BattleStack& s) {
        StackSamples out{};
        const SampleNames names = Names(s);
        for (int i = 0; i < kStackSamples; ++i) {
            if (names[size_t(i)].empty()) continue;
            res::SampleResource* x = out[size_t(i)] = app.av->GetSample(names[size_t(i)].c_str());
            if (!x) continue;
            x->param1 = kStackSampleVolume;  // memVolume
            x->param0 = kStackSampleChannel;  // memCindex
            x->param2 = i != 0 ? 1 : 0;       // memLooping: the walk loops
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
static void FreeArmies(App& app) { app.SoundStopAllSamples(true); }

}  // namespace

// One fight. replay: null, or HD's replay is offered in the results window and *replay says it was chosen (what follows
// the window in doVictory was skipped then, and the caller puts the sides back).
static std::optional<Result> FightBattle(const CombatHostData& host, const adv::VisitWorld::HumanBattle& in,
                                         bool* replay) {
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

    // HD.UI.Ext.CombatMgr bit 2 (doCombat's HiHook 0x4ad160, handler 0x010b3580; block B1): the quick finish's state
    // from the sides, then AskQB's question (a network battle of the local human against a non-human with quick combat
    // on): any answer but Yes fights this battle on the screen (g_config's quick combat 0 until it ends, then 1). Not
    // ported: the handler's bottom view of the local left hero (advManager +0x398 = 3, updBottomView(0, 1, 1)).
    combat::HdQuickFinish& hdQuick = combat::HdQuickFinishState();
    game::Config& hdConfig = d.early.startup.prefs.config;
    struct HdQuickGuard {
        combat::HdQuickFinish& q;
        game::Config& config;
        bool restoreQuick = false;
        ~HdQuickGuard() {
            if (restoreQuick) config.quickCombat = 1;
            q.quickCombat = nullptr;
            q.haveHiddenInput = false;
        }
    } hdQuickGuard{hdQuick, hdConfig};
    if (hdQuick.firstOfReplayable) {  // doSpellAI's test of the replay (RunHumanBattle)
        for (int p = 0; p < 8; ++p) hdQuick.human[size_t(p)] = g.players[size_t(p)].human ? 1 : 0;
        hdQuick.quickCombat = &hdConfig.quickCombat;
    }
    if (combat::HdQuickFinishOn()) {
        combat::HdDoCombatInput hi;
        hi.leftHero = true;
        hi.leftOwner = left.owner;
        hi.rightHero = right != nullptr;
        hi.rightOwner = right ? right->owner : int8_t(-1);
        hi.rightPlayer = in.rightPlayer;
        hi.rightTown = in.rightTown >= 0 && size_t(in.rightTown) < g.towns.size();
        hi.rightTownOwner = hi.rightTown ? g.towns[size_t(in.rightTown)].owner : int8_t(-1);
        hi.localPlayer = host.localPlayer;
        for (int p = 0; p < 8; ++p) hi.human[size_t(p)] = g.players[size_t(p)].human ? 1 : 0;
        combat::HdDoCombatEntry(hi, hdQuick);
        hdQuick.human = hi.human;
        hdQuick.quickCombat = &hdConfig.quickCombat;
        if (combat::HdAsksQuickBattle(hdQuick, Net(app).RemoteOn())) {
            const size_t line = combat::HdAskQuickBattleLine(d.general.size());
            ui::screens::NormalDialogArgs a;
            a.text = combat::HdAskQuickBattleText(d.general.empty() ? std::string() : d.general[line]);
            a.type = 2;
            if (app.RunNormalDialog(a) != combat::kDialogAccept) {
                hdConfig.quickCombat = 0;
                hdQuickGuard.restoreQuick = true;
            }
        }
    }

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
        // L1-08: a refused read (a hacked hero or town list) refuses the battle, as hasGivenArtifact's other callers do;
        // the original reads the heroes unchecked (playerData::hasGivenArtifact GOG 0x4bacb0).
        if (!alliance) return fail("hasGivenArtifact: a player's hero or town outside the game");
        sp.angelicAlliance = uint8_t(*alliance);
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
    b.options.goSolo = app.goSolo ? 1 : 0;  // g_goSolo GOG 0x691209 (L2A-G2-2: the battle reads it)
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
    // combatManager::isQuickCombat GOG 0x46a080 (parity P4: h3_game fought every battle of a human side on the screen,
    // whatever the quick combat option said): not in a tutorial; a network battle of two humans only when both
    // players' quick combat words are set; otherwise g_config's quick combat. A quick combat is hidden: the computer
    // plays every stack, no screen, then doVictory's results.
    {
        combat::HiddenBattleInput hb;
        hb.tutorial = g.tutorial ? 1 : 0;
        hb.network = Net(app).RemoteOn() ? 1 : 0;
        for (size_t k = 0; k < 2; ++k) {
            hb.notAi[k] = b.notAi[k];
            const int32_t player = b.playerIds[k];
            if (hb.network && player >= 0 && player < h3::net::kNumPlayers)
                std::memcpy(&hb.playerFlag[k], Net(app).st.Player(player) + h3::net::player_field::kQuickCombat, 4);
        }
        hb.quickCombat = cfg.quickCombat;
        b.field.hidden = combat::IsHiddenBattle(hb);
        hdQuick.hiddenInput = hb;  // HD's quick finish refreshes the flag when it changes the quick combat word
        hdQuick.haveHiddenInput = true;
    }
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
    // checkGetAIMove GOG 0x477f10's questions to a human side the computer plays (auto combat, a quick combat): an
    // overwhelmed hero's retreat (with auto retreat on) and the offer to buy the army free (the cost with the gold
    // icon): formatString(general text, the side's hero's name[, the cost]) in normalDialog(text, 2, ...) (parity P4:
    // h3_game had no answer and the battle stopped there).
    answers.ask = [&app, &b, &db](int32_t textId, int32_t side, int32_t value) {
        const game::HeroState* h = side == 0 || side == 1 ? b.field.heroes[size_t(side)] : nullptr;
        const std::string name = h ? game::HeroNameText(*h) : std::string();
        const std::string format = ui::screens::TextLine(db.texts, game::TextFileId::General, textId);
        ui::screens::NormalDialogArgs a;
        a.text = ui::FormatText(format.c_str(), name.c_str(), value);
        a.type = 2;
        if (textId == combat::kTextSaveArmyPrompt) {
            a.res1 = 6;  // the gold
            a.extra1 = value;
        }
        // The offer is taken by its button only; the retreat is dropped by the refusal only (GOG 0x477ee0).
        const int32_t answer = app.RunNormalDialog(a);
        return textId == combat::kTextSaveArmyPrompt ? answer == combat::kDialogAccept : answer != combat::kDialogDecline;
    };
    // A network game: the battle's messages over the session (combatManager::main's getRemoteData, the actions sent
    // by the machine in control, the end of the placement; g_combatControlNetPos names the other side's seat).
    combat::LoopNet loopNet;
    // combatManager::m_netMsgHandlerPause (h3::net::CombatNetPause): from open's end to close.
    std::optional<h3::net::CombatNetPause> netPause;
    std::vector<uint8_t> lastNetMsg;  // the message main read last (a dropped player's is parked in the pause)
    if (Net(app).RemoteOn()) {
        NetSession& net = Net(app);
        b.options.network = 1;
        loopNet.getRemoteData = [&net, &lastNetMsg] {
            std::vector<uint8_t> out;
            if (h3::net::NetMsg* m = net.GetRemoteData()) {
                out.assign(reinterpret_cast<const uint8_t*>(m), reinterpret_cast<const uint8_t*>(m) + m->size);
                h3::net::DestroyMsg(m);
            }
            lastNetMsg = out;
            return out;
        };
        loopNet.receiveChat = [&net](const char* text, int32_t from) { net.ReceiveChat(text, from); };
        loopNet.playerDrop = [&net, &b, &app, &netPause, &lastNetMsg](uint32_t dpid) {
            h3::net::CombatDropWorld w;
            w.playerIds = b.playerIds;
            w.sideRetreated1 = &b.f132b0[1];
            w.resetCycleTimers = [] {};
            w.checkWin = [](int32_t&, int32_t&) {};
            int32_t id = 0, code = 0;
            const bool handled = h3::net::HandleCombatPlayerDrop(net.st, net, w, dpid, id, code);
            (void)app;
            // CNetMsgHandler::setAbortPopupMsg GOG 0x557910 on m_netMsgHandlerPause: the drop kept for the adventure.
            if (handled && netPause) netPause->ParkDroppedMsg(lastNetMsg);
            return handled && id == 0x4000;
        };
        loopNet.transmit = [&net](const std::vector<uint8_t>& msg, int32_t side) {
            std::vector<uint8_t> copy = msg;
            const int32_t toWho = net.st.combatControlNetPos[size_t(1 - side) & 1];
            return net.Transmit(reinterpret_cast<h3::net::NetMsg*>(copy.data()), toWho, false, true) != 0;
        };
        // shutDown(0) GOG 0x4f3690 after a failed action send: the session's ShutDown (the original exits the process;
        // ours leaves the battle as it stands and returns to the main menu: NetSession::ShutDown).
        loopNet.shutDown = [&net] { net.ShutDown(); };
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
    rw.prepare = prepareSide;

    // The screen, the window and the view the logic draws through.
    ui::CombatScreen scr;
    scr.ui = &app.ui;
    scr.data.tables = &tables;
    scr.data.db = &db;
    scr.data.heroTables = &d.heroTables;  // UI round 22: the rows past the creature table
    scr.data.mapKind = g.mapKind;
    scr.data.start = &start;  // a hero class outside 0..17: the rows past the class table (GOG)
    // SoD_SP switched off with one of its speeds chosen: what checkConfigFile makes of it at the next start.
    const int32_t combatSpeed = cfg.combatSpeed > mod::LastCombatSpeed() ? 0 : cfg.combatSpeed;
    scr.prefs = {cfg.showCombatGrid, cfg.showCombatMouseHex, cfg.combatShadeLevel, cfg.combatArmyInfoLevel,
                 combatSpeed};
    scr.tinyFont = app.ui.GetFont("tiny.fnt");
    scr.systemPalette = &d.systemPalette;
    for (int p = 0; p < 8; ++p)
        scr.localHumanPlayers[size_t(p)] = uint8_t(g.players[size_t(p)].human && app.world.playerIsLocal[size_t(p)]);
    scr.remoteOn = Net(app).RemoteOn() ? 1 : 0;  // safeRandom: the clock in a network game
    scr.immersion = [](const char*) {};
    scr.pollSound = [&app] { app.PollSound(); };  // pollSound GOG 0x4ed490 (drawFrame's rows, doAnimations)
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
    ww.infoLevel = [&scr] { return scr.prefs.armyInfoLevel; };
    ww.chat = host.chat;
    ww.chatHost = host.chatHost;
    // CCombatChatEdit::sendChat GOG 0x4726b0: outside a multiplayer game checkCombatCheatCode GOG 0x472010 first (the
    // current side's hero; a code used replaces the line with the cheater's text and marks the game), then ::sendChat
    // (parity P4: the line did nothing).
    static constexpr size_t kTextCheater = 261;  // GENRLTXT: GENERAL_TEXT_CHEATER
    combat::Battle* chatBattle = &b;
    ww.sendChat = [&host, &chatBattle, &app, &g, &d, &in](ui::advmap::ChatEdit&, const char* text, int toWho) {
        std::string line = text ? text : "";
        // SoD_SP's HiHook on checkCombatCheatCode (0x471b60): not run on a map whose maker switched the cheats off.
        const bool cheatsOff = mod::SodSpLoaded() && mod::SodSpSessionState().features[mod::kFeatureNoCombatCheats];
        if (!host.multiplayer && !cheatsOff && chatBattle && in.artifacts && in.artifacts->heroWorld) {
            combat::Battle& cb = *chatBattle;
            combat::CombatCheatContext cc;
            const int32_t side = cb.currentActiveSide;
            cc.hero = side >= 0 && side < 2 ? const_cast<game::HeroState*>(cb.field.heroes[size_t(side)]) : nullptr;
            cc.tables = &d.heroTables;
            cc.heroWorld = in.artifacts->heroWorld;
            cc.cheaterText = d.general.size() > kTextCheater ? d.general[kTextCheater].c_str() : "";
            // VictoryConditionStruct::checkForArtifactWin after the spellbook (artifact 0) was given: the map's
            // victory is acquiring the spellbook (header +0x30 the victory type, +0x34 the artifact; such a map's
            // cheat ends in checkEndGame inside the battle: host.checkEndGame).
            cc.artifactWin = int8_t(g.map.header.U8(0x30)) == game::kVictoryArtifact && g.map.header.I32(0x34) == 0;
            cc.campaignCheater = host.campaignCheater;
            cc.checkArtifactWin = host.checkArtifactWin;
            cc.checkEndGame = host.checkEndGame;
            bool cheated = false;
            const std::string typed = line;
            if (!combat::CheckCombatCheatCode(cb, line, cc, cheated, g.rng))
                app.Log("combat: checkCombatCheatCode not reproduced");
            if (cheated) app.NoteCheat(typed);
            if (cheated && host.cheater) *host.cheater = 1;
        }
        if (host.sendChat) host.sendChat(line.c_str(), toWho);
    };
    // TCombatWindow::processRightSelect GOG 0x472a50: getQuickviewSize, then normalDialog(text, 4) centred on the
    // screen while the button is held (parity P4: the bar's right-click help was never shown).
    ww.rightClickHelp = [&app](const char* text, int, int) {
        int width = 0, height = 0;
        ui::QuickviewSize(app.ui, text, *app.mediumFont, width, height);
        ui::screens::NormalDialogArgs a;
        a.text = text;
        a.type = ui::kMbPopup;
        a.x = (ui::Layout().w - width) / 2;
        a.y = (ui::Layout().h - height) / 2;
        app.RunNormalDialog(a);
    };
    view.message = [&window, &app](const std::string& text, bool keep, bool priority) {
        if (window) window->CombatMessage(text.c_str(), keep, priority);
        if (keep && app.onBattleLog) app.onBattleLog(text);
    };
    // normalDialog(text, 1) shown by the battle (castSpell's incantation without effect, mirrorImage without a cell).
    view.noticeDialog = [&app](const std::string& text) {
        ui::screens::NormalDialogArgs a;
        a.text = text;
        app.RunNormalDialog(a);
    };
    // combatManager::open's visible start: stopAllSamples(1), "battle%02d.wav" by loadPlaySample, the fade out; after
    // the fade in, waitEndSample(sample, 10000) and the combat music startMP3("combat%02d", 0, 1).
    av::Sample2 openingSample;
    view.battleOpening = [&app, &openingSample](int32_t sample) {
        app.SoundStopAllSamples(true);
        char name[20];
        std::snprintf(name, sizeof name, "battle%02d.wav", sample);
        openingSample = app.SoundLoadPlaySample(name);
        if (!app.platform.sound) av::HdBattleMusicState() = av::kBattleMusicNone;  // an earlier battle's opening, still sounding, holds this one's music back no more
        if (!app.ui.hd) app.wm->FadeScreen(1, 4, true);  // HD_SOD 0x0103b8f0 leaves out this call's (0x462eb1)
    };
    view.battleOpened = [&](int32_t music) {
        ui::OpenCombatScreen(scr, b);
        scr.combatShowIt = 1;
        ww.bothHuman = b.notAi[0] && b.notAi[1];
        ww.panelPlayer = b.playerIds[size_t(b.currentActiveSide & 1)];
        ww.panels = ui::SodSpPanelSet::Of(app.ui, b);
        ww.sodSpArchive = app.opt.gameDir + "\\_HD3_Data\\Packs\\SoD_SP\\SoD_SP.lod";
        window = std::make_unique<ui::CombatWindow>(app.ui, ww, b.tacticsPhase != 0);
        windowLink = std::make_unique<ui::CombatWindowLink>(*window);
        scr.window = windowLink.get();
        // HD leaves out the fade before the window (battleOpening), so the player saw it for a frame without its field:
        // the map through a frame. Ours shows the screen once it is drawn whole.
        if (app.ui.hd) app.battleHold.emplace(app.platform);
        app.wm->AddWindow(window.get(), -1, true);
        // combatManager::open GOG 0x462ed0..0x462efa: in the placement phase, the wait and placement-done buttons
        // dimmed (WIDGET_DIMMED | WIDGET_UPDATE) when the placing side is not a local human (game::isLocalHuman:
        // false for a player outside 0..7).
        if (b.tacticsPhase) {
            const int32_t placing = b.playerIds[size_t(b.currentActiveSide & 1)];
            const bool localHuman = placing >= 0 && placing < 8 && g.players[size_t(placing)].human &&
                                    app.world.playerIsLocal[size_t(placing)];
            if (!localHuman) {
                constexpr int32_t kDimmedUpdate = 0x4008;
                window->WidgetSetStatus(ui::kCombatWait, kDimmedUpdate);
                window->WidgetSetStatus(ui::kCombatPlacementDone, kDimmedUpdate);
                app.HostEffect(fx::CombatOpenWidgetStatus(ui::kCombatWait, kDimmedUpdate));
                app.HostEffect(fx::CombatOpenWidgetStatus(ui::kCombatPlacementDone, kDimmedUpdate));
            }
        }
        ui::DrawFrame(scr, b, true, false, false, 0, true, false);
        window->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        if (window->panels) {
            window->panels->RefreshQueue(b);
            window->panels->DrawQuick();
        }
        app.ui.timers[0] = app.Time();
        // combatManager::open's kbChangeMenu(g_gameMenu) GOG 0x4f8180 and the combat menu's three debug items
        // unchecked (CheckMenuItem(g_activeMenu, 0xb798 / 0xb79c / 0xb79b, MF_UNCHECKED)).
        app.KbChangeMenu(app.menuBar.gameMenu);
        for (uint32_t item : {0xb798u, 0xb79cu, 0xb79bu}) app.CheckMenuItem(item, 0);
        app.battleHold.reset();
        app.wm->UpdateScreen();
        app.SetPointer(kPointerArrow, kPointerSetCombat);
        app.ShowPointer(true);
        app.wm->FadeScreen(0, 4, false);
        if (app.av) app.av->WaitEndSample(openingSample, 10000);
        char name[100];
        std::snprintf(name, sizeof name, "combat%02d", music);
        // HD.Option.AsyncSounds: the call 0x462c65 skipped while the battle sample's state is 1 (0x01036500).
        if (!av::HdSkipCombatMusic()) app.SoundStartMp3(name, 0, true);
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
    // open's stopAllSamples(1) GOG 0x462a20 runs in a quick combat too (the visible one: battleOpening).
    if (b.field.hidden) app.SoundStopAllSamples(true);
    // open's g_chatMan.pauseTimeOuts GOG 0x554050 before the combat window and resumeTimeOuts GOG 0x554060 at its end
    // (after the placement help): the chat lines on screen keep the time the opening took (visible and quick).
    if (host.chat && host.chatHost) host.chat->PauseTimeOuts(*host.chatHost);
    // g_combatActive: OpenBattle sets it (open's m_combatCycleType, 1), close clears it; pollSound reads it while the
    // battle runs (the colour cycling's 110 ms). The guard detaches it on every return.
    struct CombatActive {
        App& a;
        ~CombatActive() { a.combatActive = nullptr, a.viewer.overBattle = false; }
    } combatActive{app};
    app.combatActive = &sg.combatActive;
    const std::optional<bool> opened = combat::OpenBattle(b, si, loop, c, rng, sg);
    // open cleared g_config.showCombatMouseHex and restores it only on the visible path (StartGlobals).
    if (opened && sg.mouseHexCleared) hdConfig.showCombatMouseHex = 0;
    if (opened && host.chat && host.chatHost) host.chat->ResumeTimeOuts(*host.chatHost);
    if (!opened || (!window && !b.field.hidden)) {
        if (window) app.wm->RemoveWindow(window.get());
        scr.window = nullptr;
        ui::CloseCombatScreen(scr, b);
        return fail("combatManager::open");
    }
    // The end of combatManager::open: new CNetMsgHandlerPause GOG 0x557e30 (with g_dPlay it takes the session's slot).
    netPause.emplace(Net(app).SessionHandlerSlot());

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
    if (mod::SodSpLoaded()) {  // doCombat's HiHook 0x1000dde0
        ui::CombatManager::ForgetWallTarget();
        combat::SodSpDefendAll() = {};
    }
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
    mw.leaves = app.viewer.leaves;
    mw.leaveGame = [&](int32_t, bool quick) {
        using Kind = ui::menu::GameTypeWindow;
        if (quick) app.quickLoad = app.lobby.inCampaign ? Kind::kCampaign : Kind::kSingle;
    };
    mw.stackEffects = [&](combat::StackRef r) {
        ui::StackEffectsWindow w(app.ui, b.At(r), app.world.localPlayer);
        app.wm->DoQuickView(&w);
    };
    mw.viewHero = [&](int32_t side) {
        if (const game::HeroState* h = b.field.heroes[size_t(side & 1)]) app.LookAtHero(h->id);
    };
    mw.pickQuickSpell = [&](int32_t side) -> int32_t {
        const std::vector<int32_t> spells = ui::QuickSpellPicker::SpellsOf(b.field.heroes[size_t(side & 1)], *c.spells);
        if (spells.empty()) return -1;
        ui::QuickSpellPicker picker(app.ui, spells, *c.spells, app.world.localPlayer);
        picker.quickInfo = [&app](int32_t spell, const std::string& text) {
            ui::screens::NormalDialogArgs a;
            a.text = text;
            a.type = ui::kMbPopup;
            a.res1 = ui::kResSpell;
            a.extra1 = spell;
            app.RunNormalDialog(a);
        };
        picker.Run([&app](int frame, int set) { app.SetPointer(frame, set); }, app.pointerFrame, app.pointerSet);
        return picker.chosen;
    };
    mw.sodspOptions = [&](bool colours) {
        app.SodSpOptions(colours, [&](int option) {
            // the queue's text option: its cells drawn anew
            constexpr int kBattleQueueText = 23;
            if (option == kBattleQueueText && window && window->panels) window->panels->DrawQueue(b, false);
        });
    };
    ui::CombatManager* managerPtr = nullptr;  // set once the manager exists (the cast button's initiateSpell)
    // combatSystemOptions: the options window over g_config, then the screen's and the battle's copies of the options.
    game::Config& config = d.early.startup.prefs.config;
    // F5..F8 and setCombatGrid: g_config's display options and writePrefs (the Options window and the next battle see
    // them).
    mw.prefsChanged = [&config, &app](const ui::CombatDisplayPrefs& p) {
        config.showCombatGrid = p.showGrid;
        config.showCombatMouseHex = p.showMouseHex;
        config.combatShadeLevel = p.shadeLevel;
        config.combatArmyInfoLevel = p.armyInfoLevel;
        app.WritePrefs();
    };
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
        oi.localPlayer = app.world.localPlayer;
        oi.network = scr.remoteOn != 0;
        oi.canRestart = !app.MapFileGone() && !(app.viewer.player && app.viewer.player->InTrialNow());
        oi.leaves = app.viewer.leaves;
        oi.question = [&app](const char* text) {
            ui::screens::NormalDialogArgs a;
            a.text = text;
            a.type = ui::kMbYesNo;
            return app.RunNormalDialog(a) == combat::kDialogAccept;
        };
        {
            ui::CombatOptionsWindow options(app.ui, oi);
            options.RunModal();
            if (options.quit) throw QuitRequested{};
            if (options.leave != -1) {
                managerPtr->leave = options.leave;
                return;
            }
        }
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
    // The screen's first refusal names its source (a refused drawing step makes the logic's step refuse with no reason
    // of its own: "combatManager::main").
    mw.refused = [&app, &scr](const std::string& what) {
        std::string where;
        if (scr.refused)
            where = std::string(" (the screen refused at ") + (scr.refusedFile ? scr.refusedFile : "?") + ":" +
                    std::to_string(scr.refusedAt) + ")";
        const std::string sites = refusal::SitesText(40);
        app.Log("combat refused: " + what + where + (sites.empty() ? "" : "; refused in this battle:\n" + sites));
    };
    mw.writePrefs = [&app] { app.WritePrefs(); };
    if (app.ui.hd)
        mw.hdCombatMusic = [&app, &hdConfig] {
            if (!av::HdStartsCombatMusic(hdConfig.quickCombat)) return;
            constexpr int kTracks = 4;
            char name[20];
            std::snprintf(name, sizeof name, "combat%02d", 1 + std::rand() % kTracks);  // HD's own rand, not the game's
            app.SoundStartMp3(name, 0, true);
            app.Log(std::string("combat: the opening sound has ended, music ") + name);
        };
    if (app.viewer.player) app.battleMusic = mw.hdCombatMusic;
    app.platform.wheelDelta = 0;  // what was turned before the battle
    mw.takeWheel = [&app] { return app.platform.TakeWheelNotches(); };
    mw.toggleHeroInfo = [&app] {
        app.SetHdSwitch("alwaysHeroInfo", &mod::Options::Hd::alwaysHeroInfo, !mod::Current().hd.alwaysHeroInfo,
                        App::OwnSet::kKeep);
    };
    if (std::getenv("H3_NET_TRACE")) mw.trace = [&app](const std::string& what) { app.Log("combat: " + what); };
    combat::VictoryPageTexts pageTexts;
    pageTexts.general = [&db](int32_t line) { return ui::screens::TextLine(db.texts, game::TextFileId::General, line); };
    pageTexts.spellName = [&db](int32_t spell) {
        return spell >= 0 && size_t(spell) < db.spells.size() ? db.spells[size_t(spell)].name : std::string();
    };
    end.pageTexts = &pageTexts;
    end.windowHost = true;  // the local human's experience after the results window (VictoryAfterWindow)
    // doVictory's g_dialogDeadline (L2A-G2-2): g_thisNetGotAdventureControl (the session's in a network game) and the
    // game's clock.
    end.adventureControl = Net(app).RemoteOn() ? Net(app).st.thisNetGotAdventureControl != 0 : app.adventureControl;
    end.time = [&app] { return app.Time(); };
    refusal::ResetSites();
    bool over = false;
    std::optional<combat::BattleResult> battleResult;
    std::string failure;
    int leave = -1;
    if (app.recorder) app.recorder->BattleBegins(b);
    // The screen of another size under the open battle, its results' window over it included (App::resizeOpen).
    const auto drawWhole = [&] {
        scr.backgroundDrawn = 0;  // with the grid and the shaded cells
        ui::DrawFrame(scr, b, true, false, false, 0, true, false);
        window->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        if (window->panels) window->panels->RefreshQueue(b), window->panels->Redraw(b);
    };
    app.battleResized = [&] {
        if (!window) return;
        ww.panels = ui::SodSpPanelSet::Of(app.ui, b);
        window->Resized();
    };
    app.drawBattleWindow = [&](const ui::Window& w) {
        if (&w != window.get()) return false;
        const bool drawn = !battleResult && !app.ui.delaying;  // in an animation its last picture stays: nothing is drawn past its turn
        if (drawn) drawWhole();
        window->ShowOwedPanels();
        // After it the field is not drawn any more: its picture, darkened with the rest of the screen, is put there again.
        if (battleResult) app.wm->Full()->Darken(0, 0, app.wm->Full()->Width(), app.wm->Full()->Height());
        return drawn;
    };
    struct NoResize {
        App& app;
        ~NoResize() { app.battleResized = nullptr, app.drawBattleWindow = nullptr; }
    } noResize{app};
    if (b.field.hidden) {
        // A quick combat: combatManager::main over the executive (HiddenCombatManager), message by message until
        // checkWin's doVictory. The loop's messages (the Shackles of War's refusals) are shown as the manager shows
        // them.
        app.battle = &b;
        // resetCycleTimers' timeGetTime: the host's clock when the step reaches it (the clock moves during a step).
        loop.clock = [&app]() { return app.Time(); };
        HiddenCombatManager hidden([&]() -> bool {
            loop.now = app.Time();
            prepareSide(b.currentActiveSide);
            h3::refusal::Clear();
            const std::optional<combat::LoopStep> o = combat::CombatMain(b, loop, c, rng);
            if (loop.answers) {
                for (int32_t text : loop.answers->told) {
                    const int32_t side = b.currentActiveSide;
                    const game::HeroState* h = side == 0 || side == 1 ? b.field.heroes[size_t(side)] : nullptr;
                    const std::string name = h ? game::HeroNameText(*h) : std::string();
                    mw.dialog(ui::FormatText(view.General(text).c_str(), name.c_str()), 1);
                }
                loop.answers->told.clear();
            }
            if (!o) {
                failure = "combatManager::main (" + h3::refusal::FirstText() + ")";
                return false;
            }
            if (*o == combat::LoopStep::Exit || *o == combat::LoopStep::ShutDown) {
                over = true;
                return false;
            }
            if (*o == combat::LoopStep::Over) {
                battleResult = combat::FinishBattle(b, end, c);
                if (!battleResult) failure = "checkWin: doVictory";
                over = true;
                return false;
            }
            return true;
        });
        ui::screens::ExecutiveDialog(app.world, hidden);
        app.battle = nullptr;
        app.Log(std::string("combat: the quick combat ended (") + (over ? "over" : "not over") +
                (failure.empty() ? std::string() : ", failed: " + failure) + ", winner " + std::to_string(b.winner) + ")");
    } else {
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
    app.viewer.overBattle = true;
    app.redrawBattle = drawWhole;
    // A replay's way back inside the battle, or into the same battle begun again: the pictures are kept by their names.
    struct Kept {
        combat::Battle b;
        combat::StartGlobals sg;
        std::array<int32_t, 8> gold;
        combat::SodSpDefend defend;
        combat::HdCombatHover hover;
        ui::CombatManager::TargetStatics targets;
        ui::CombatDisplayPrefs prefs;
        std::vector<std::string> pictures;
        std::vector<std::string> messages;
        int32_t messageCount, messageStart;
        uint32_t messageTime;
    };
    const auto eachPicture = [&scr](const auto& f) {
        for (auto* sprites : {&scr.stackSprites, &scr.missileSprites})
            for (auto& side : *sprites)
                for (res::Def*& d : side) f(d);
        for (res::Def*& d : scr.obstacleSprites) f(d);
    };
    app.keepBattle = [&]() -> std::shared_ptr<const void> {
        std::vector<std::string> pictures;
        eachPicture([&](const res::Def* d) { pictures.push_back(d ? d->Name() : ""); });
        return std::make_shared<Kept>(Kept{b, sg, gold, combat::SodSpDefendAll(), combat::HdCombatHoverState(),
                                           ui::CombatManager::targetStatics_, scr.prefs, std::move(pictures), window->messages, window->messageCount, window->messageStart,
                                           window->messageTime});
    };
    app.putBattle = [&](const void* kept) {
        const Kept& k = *static_cast<const Kept*>(kept);
        if (k.b.tacticsPhase != b.tacticsPhase) return false;  // the bar of the placement phase is another one
        combat::BattleView* const shownBy = b.view;
        b = k.b, sg = k.sg, gold = k.gold;
        b.view = shownBy;
        for (size_t i = k.b.obstacles.size(); i < scr.obstacleSprites.size(); ++i) app.ui.Dispose(scr.obstacleSprites[i]);
        scr.obstacleSprites.resize(k.b.obstacles.size(), nullptr);
        size_t at = 0;
        eachPicture([&](res::Def*& d) {
            const std::string name = at < k.pictures.size() ? k.pictures[at] : std::string();
            ++at;
            if (name == (d ? d->Name() : "")) return;
            if (d) app.ui.Dispose(d);
            d = name.empty() ? nullptr : app.ui.GetSprite(name.c_str());
        });
        combat::SodSpDefendAll() = k.defend;
        combat::HdCombatHoverState() = k.hover;
        ui::CombatManager::targetStatics_ = k.targets;
        scr.prefs = k.prefs;
        scr.lastMouseGridIndex = -1;
        scr.oldMouseHexes.clear();
        window->messages = k.messages;
        window->messageCount = k.messageCount;
        window->ShowMessages(k.messageStart);
        window->messageTime = k.messageTime;
        for (auto& p : window->heroPanels)
            if (p) p->UnShow();
        for (auto& p : window->creaturePanels)
            if (p) p->UnShow();
        view.ControlButtons();
        return true;
    };
    // Also when the game is left from inside the battle.
    struct NoRedraw {
        App& app;
        ~NoRedraw() { app.redrawBattle = nullptr, app.keepBattle = nullptr, app.putBattle = nullptr, app.battleMusic = nullptr; }
    } noRedraw{app};
    control::BattleAccess access;
    access.path = &pk;
    access.context = &c;
    access.loop = &loop;
    access.manager = &manager;
    access.window = window.get();
    app.battleAccess = &access;
    ui::screens::ExecutiveDialog(app.world, manager);
    app.battleAccess = nullptr;
    app.redrawBattle = nullptr;
    app.battleMenuWorld = nullptr;
    app.battle = nullptr;
    app.Log(std::string("combat: the manager ended (") + (manager.over ? "over" : "not over") +
            (manager.failed ? ", failed: " + manager.failure : std::string()) + ", winner " + std::to_string(b.winner) + ")");
    over = manager.over;
    leave = manager.leave;
    battleResult = manager.result;
    failure = manager.failure;
    managerPtr = nullptr;
    }
    if (app.recorder) app.recorder->BattleEnds(b);

    if (over) {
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
        in.rightPlace.Put(*in.rightArmy);
        for (int p = 0; p < 8; ++p) g.players[size_t(p)].resources[6] = gold[size_t(p)];
    }

    // doVictory's UI after the logic (GOG 0x477470, whoever won; parity P4): freeArmies (stopAllSamples(1)), the log
    // cleared (a no-op: checkWin set m_battleOver first, so the last line stays under the darkened screen), the
    // pointer, the screen darkened; then the results window with its music; for the local human winner the pages of
    // the spells Eagle Eye learned and of the looted artifacts (their pickup samples' rolls were made by DoVictory).
    if (battleResult) {
        ww.battleOver = true;  // checkWin: m_battleOver = 1 before doVictory
        FreeArmies(app);
        if (window) window->CombatMessage("", false, false);  // not in a quick combat
        app.SetPointer(kPointerArrow, kPointerSetCombat);
        app.ShowPointer(true);
        if (!b.field.hidden) {  // not in a quick combat
            // the whole surface, as HD's patches at ENG 0x47714e..0x47716d; at 800x600 the original's screen
            ui::Bitmap16& all = *app.wm->Full();
            all.Darken(0, 0, all.Width(), all.Height());
            app.wm->UpdateFull(0, 0, all.Width(), all.Height());
        }
    }
    if (battleResult && battleResult->windowSide >= 0) {
        const combat::BattleResult& res = *battleResult;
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
        if (replay) ri.replayQuestion = content::CoreGameText("hd.battle.apply");
        ri.watched = bool(app.viewer.refuses);
        {
            ui::CombatResultsWindow results(app.ui, ri);
            results.dialogDeadline = replay ? 0 : res.dialogDeadline;  // g_dialogDeadline: the handler accepts once it passed
            // startMP3(g_combatResultMusic[g_combatResult], 1, 1): played once.
            app.SoundStartMp3(ui::kCombatResultMusic[results.combatResult], 1, true);
            results.RunModal();
            if (replay && app.wm->dialogReturn == ui::CombatResultsWindow::kReplay) *replay = true;
        }
        const bool thrownAway = replay && *replay;
        // doVictory after the window: the local human winner's experience, the pages' pickup rolls.
        if (!thrownAway && !combat::VictoryAfterWindow(b, *battleResult, end)) app.Log("combat: doVictory's experience refused");
        // showEagleEye GOG 0x476fe0 and showLootedArtifacts GOG 0x4772b0 (combat::EagleEyePages, LootedArtifactPages):
        // each page's pickup sample, then extendedDialog(text, rewards, -1, -1, dialogtimeout). The page's roll is drawn here, after
        // the page before it was shown (R-1: the rolls interleave with the dialogs, as the original's).
        for (combat::VictoryPage& page : battleResult->pages) {
            if (thrownAway) break;
            if (page.pickupSample == 0) page.pickupSample = combat::PickupSampleRoll(*end.level->rng);
            char name[20];
            std::snprintf(name, sizeof name, "pickup%02d.82M", page.pickupSample);
            app.SoundLaunchSample(name, -1, 3);
            app.RunExtendedDialog(page.text, page.rewards, -1, -1, res.dialogTimeout);
        }
    }
    // HD's quick finish ended when main returned 2 (after doVictory): close sees quick combat off again.
    if (combat::HdQuickFinishOn() && hdQuick.haveHiddenInput) combat::HdRefreshHidden(hdQuick, b);
    // close GOG 0x4630e0: the screen faded (not in a quick combat), the window removed, freeArmies, the pictures
    // released (parity P4: ours stopped the samples before the fade).
    if (!b.field.hidden) app.wm->FadeScreen(1, 4, true);
    sg.combatActive = 0;  // close's g_combatActive = 0
    // Without the fade (a large screen, HD Mod) the closing shows what lay under the window: the map of before the battle,
    // with the results window of the quick fight when this battle was fought again after it. Ours shows the next whole
    // picture, the map or the new battle.
    if (app.ui.hd) app.battleHold.emplace(app.platform);
    app.viewer.overBattle = false;
    if (window) app.wm->RemoveWindow(window.get());
    FreeArmies(app);
    scr.window = nullptr;
    windowLink.reset();
    window.reset();
    if (!b.field.hidden) ui::CloseCombatScreen(scr, b);
    // close's delete m_netMsgHandlerPause (~CNetMsgHandlerPause GOG 0x557ee0): the saved handler back, a parked drop
    // with it.
    netPause.reset();
    b.view = nullptr;
    if (leave != -1) throw LeaveGame{leave};
    if (!over) return fail("the battle did not end: " + failure);

    Result r;
    r.winner = b.winner;
    app.lastBattleWinner = b.winner, ++app.battlesFought;
    r.raisedCount = b.raisedCount;
    r.raisedType = b.raisedType;
    r.retreated = end.retreated != 0;  // g_combatRetreated / g_combatSurrendered for doCombat's heroLoses
    r.surrendered = end.surrendered != 0;
    return r;
}

// The battle, with HD's replay around it (doCombat's HiHook 0x01089da0; h3/combat/hd_replay.h).
std::optional<Result> RunHumanBattle(const CombatHostData& host, const adv::VisitWorld::HumanBattle& in) {
    map::NewMapGame& g = *host.game;
    struct EndHold {  // FightBattle's, however the battle is left
        App& app;
        ~EndHold() { app.battleHold.reset(); }
    } endHold{*host.app};
    // HD+'s doCombat handler (0x01089dc3), before anything else: every battle starts with HD.QuickCombat.
    if (mod::HdPlus()) {
        mod::NoteChange("HD.QuickCombat");
        host.app->data.early.startup.prefs.config.quickCombat = mod::Current().hd.quickCombat ? 1 : 0;
    }
    if (!mod::Current().hd.replayBattle || Net(*host.app).RemoteOn() || !in.rightArmy || in.leftHero < 0 ||
        size_t(in.leftHero) >= g.heroes.size())
        return FightBattle(host, in, nullptr);
    game::HeroState* left = &g.heroes[size_t(in.leftHero)];
    game::HeroState* right =
        in.rightHero >= 0 && size_t(in.rightHero) < g.heroes.size() ? &g.heroes[size_t(in.rightHero)] : nullptr;
    combat::HdQuickFinish sides;
    combat::HdDoCombatInput hi;
    hi.leftHero = true;
    hi.leftOwner = left->owner;
    hi.rightHero = right != nullptr;
    hi.rightOwner = right ? right->owner : int8_t(-1);
    hi.rightPlayer = in.rightPlayer;
    hi.rightTown = in.rightTown >= 0 && size_t(in.rightTown) < g.towns.size();
    hi.rightTownOwner = hi.rightTown ? g.towns[size_t(in.rightTown)].owner : int8_t(-1);
    hi.localPlayer = host.localPlayer;
    for (int p = 0; p < 8; ++p) hi.human[size_t(p)] = g.players[size_t(p)].human ? 1 : 0;
    combat::HdReplaySides(hi, sides);

    game::Config& config = host.app->data.early.startup.prefs.config;
    struct QuickCombatBack {  // HD sets the word from its own setting at the next battle
        game::Config& config;
        int32_t before;
        bool changed = false;
        ~QuickCombatBack() {
            if (changed) config.quickCombat = before;
        }
    } quick{config, config.quickCombat};
    const auto onScreen = [&] {
        config.quickCombat = 0;
        quick.changed = true;
    };
    const bool multiplayer = host.multiplayer;  // a hot seat game here
    if (combat::HdHumansFightOnScreen(sides)) onScreen();
    const combat::HdReplayRule rule = combat::HdReplayFor(sides, multiplayer, config.quickCombat != 0);
    if (!rule.offered) return FightBattle(host, in, nullptr);

    mod::NoteChange("HD+.ReplayableQB");
    const combat::HdBattleSnapshot before(left, right, *in.rightArmy, g);
    struct FirstFight {  // the human side's hero casts nothing in it when it is a quick one (doSpellAI's hook)
        bool& on = combat::HdQuickFinishState().firstOfReplayable;
        FirstFight() { on = true; }
        ~FirstFight() { on = false; }
    } first;
    bool offered = true;
    for (;;) {
        bool replay = false;
        const std::optional<Result> r = FightBattle(host, in, offered ? &replay : nullptr);
        if (!r || !replay) return r;
        host.app->Log("combat: the result is thrown away, the battle is fought again");
        before.Restore(left, right, *in.rightArmy, g);
        in.rightPlace.Put(*in.rightArmy);
        first.on = false;
        onScreen();
        offered = rule.repeats;
    }
}

}  // namespace app

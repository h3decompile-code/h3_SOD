#include "difftest/human_battle_stand.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "difftest/combat_stand.h"
#include "difftest/human_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/rng_trace.h"
#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/av/game_sound.h"
#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/battle_start.h"
#include "h3/combat/human.h"
#include "h3/core/refusal.h"
#include "h3/map/player_record.h"
#include "h3/ui/combat/combat_view.h"

using namespace h3::combat;
using combat_stand::ImageNew;
using combat_stand::ImageNewManager;
using combat_stand::Put32;
using combat_stand::Vp;
using h3::game::EndGameDialog;
using h3mtest::At;
using h3mtest::I32At;
using h3mtest::U32At;

namespace humanbattle {
namespace {

constexpr ref::Addr kDoCombat = {0x4ad160, 0}, kCallManager = {0x4b09d0, 0}, kWaitForPlayer = {0x4ca500, 0};
constexpr uint32_t kDoCombatSize = 0x1531;
constexpr ref::Addr kOpen = {0x462600, 0}, kMain = {0x473a00, 0}, kClose = {0x462e40, 0};
constexpr ref::Addr kLoadIcons = {0x462f50, 0}, kFreeIcons = {0x4630e0, 0};
constexpr ref::Addr kPauseTimeOuts = {0x554450, 0}, kResumeTimeOuts = {0x554460, 0};
constexpr ref::Addr kResultsCtor = {0x46fe20, 0}, kResultsDtor = {0x4715c0, 0}, kResultsModal = {0x4716c0, 0};
constexpr ref::Addr kCombatManager = {0x699420, 0}, kMouseManager = {0x6992b0, 0};
constexpr ref::Addr kRetreated = {0x6985f3, 0}, kSurrendered = {0x697794, 0};
constexpr ref::Addr kLoadWalls = {0x462570, 0}, kLoadBallistics = {0x4d74b0, 0}, kSetCtor = {0x462470, 0};
constexpr ref::Addr kInitHeroes = {0x4e6850, 0}, kInitClasses = {0x4e69d0, 0};
constexpr ref::Addr kLocalPos = {0x4ce6e0, 0};  // thiscall game::getLocalPlayerGamePos()
constexpr ref::Addr kBlackoutPlayer = {0x69942c, 0}, kNumHumans = {0x6992c4, 0}, kRemoteOn = {0x69959c, 0};
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};
constexpr uint32_t kConfigCombatOptions = 0x3c, kCombatOptionsSize = 0x14, kConfigMouseHex = 0x68;
constexpr int32_t kResultsWindow = -121;
constexpr int32_t kAngelicAlliance = 129;
constexpr int kMaxSteps = 20000;  // checkWin ends a quick combat after round 30

Stand* g_stand = nullptr;

// What main left: the round, the stack to act, every stack's creature, count, place and wounds; the generator only to
// name where the sides parted.
struct Step {
    uint32_t rng = 0;
    std::vector<int32_t> state;
};
using Steps = std::vector<Step>;

Step ImageStep(const uint8_t* cm) {
    Step s;
    s.rng = rngtrace::On() ? rngtrace::ImageState() : 0;  // not traced on the HD stand
    s.state = {I32At(cm + 0x13d6c), I32At(cm + 0x132b8), I32At(cm + 0x132bc)};
    for (int side = 0; side < 2; ++side)
        for (int k = 0; k < I32At(cm + 0x54bc + 4 * side) && k < kStacksPerSide; ++k) {
            const uint8_t* a = cm + 0x54cc + size_t(side * kStacksPerSide + k) * 0x548;
            for (uint32_t off : {0x34u, 0x4cu, 0x38u, 0x58u}) s.state.push_back(I32At(a + off));
        }
    return s;
}
Step OurStep(const Battle& b, const h3::Random& rng) {
    Step s;
    s.rng = rngtrace::On() ? rng.State() : 0;
    s.state = {b.turnNumber, b.currentMonSide, b.currentMonIndex};
    for (int side = 0; side < 2; ++side)
        for (int k = 0; k < b.stackCount[size_t(side)] && k < kStacksPerSide; ++k) {
            const BattleStack& a = b.stacks[size_t(side)][size_t(k)];
            for (int32_t v : {a.type, a.count, a.position, a.healthLost}) s.state.push_back(v);
        }
    return s;
}
std::string StepText(const Step& s) {
    char head[64];
    std::snprintf(head, sizeof head, "rng %08x", s.rng);
    std::string t = head;
    for (int32_t v : s.state) t += " " + std::to_string(v);
    return t;
}

void __fastcall Stub0(void*, void*) {}
// The heroes' pictures of loadIcons: castSpell reads their sequences in a quick combat too. Empty ones here.
alignas(8) uint8_t g_heroSprites[2][0x400];
void __fastcall LoadIcons(uint8_t* cm, void*) {
    constexpr uint32_t kHeroSprites = 0x5404;
    for (uint32_t k = 0; k < 2; ++k) Put32(cm + kHeroSprites + 4 * k, uint32_t(uintptr_t(g_heroSprites[k])));
}
// The pictures of open (loadIcons) and close (freeIcons) are not loaded otherwise; what the obstacles and the towers' archers
// loaded leaves the image's cache here.
void __fastcall FreeIcons(uint8_t* cm, void*) {
    auto release = [](uint32_t sprite) {
        if (!sprite) return;
        const uint32_t vtable = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(sprite)));
        ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable)) + 4), Vp(reinterpret_cast<void*>(uintptr_t(sprite))));
    };
    const uint32_t first = U32At(cm + 0x13d5c), last = U32At(cm + 0x13d60);
    for (uint32_t e = first; e && e < last; e += 0x18) release(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(e))));
    Put32(cm + 0x13d60, first);
    for (int q = 0; q < 3; ++q)
        for (uint32_t off : {4u, 8u}) {
            uint8_t* slot = cm + 0x13d78 + 0x24 * q + off;
            release(U32At(slot));
            Put32(slot, 0);
        }
}
EndGameDialog ResultsRecord(int32_t mySide, int32_t winningSide, bool siege, int32_t experience) {
    EndGameDialog d;
    d.text = "results";
    d.args = {kResultsWindow, mySide, winningSide, siege, experience, 0, 0, 0, 0, 0, 0};
    return d;
}
void* __fastcall ResultsCtor(void* self, void*, const void*, const void*, int32_t mySide, int32_t winningSide,
                             int32_t siege, int32_t experience) {
    if (g_stand && g_stand->host.image) g_stand->host.image(ResultsRecord(mySide, winningSide, (siege & 0xff) != 0, experience));
    return self;
}

}  // namespace

struct Stand::Impl {
    const h3::res::ExeImage& exe;
    const h3::game::GameDatabase& db;
    uint8_t* game;
    StartConstants start;
    PathConstants path;
    uint8_t* cm = nullptr;
    uint8_t* mouse = nullptr;
    std::vector<Steps> ours, image;
    std::string imageError;
    nmtest::Saved<uint32_t> savedCm{kCombatManager};
    nmtest::Saved<uint8_t> savedRetreated{kRetreated}, savedSurrendered{kSurrendered};
    nmtest::Saved<uint32_t> savedSeed{ref::Addr{0x66d840, 0}}, savedActive{ref::Addr{0x698a68, 0}};
    uint8_t savedOptions[kCombatOptionsSize] = {};
    uint32_t savedMouseHex = 0;

    Impl(const h3::res::ExeImage& e, const h3::game::GameDatabase& d, uint8_t* g) : exe(e), db(d), game(g) {
        uint8_t* config = At<uint8_t>(human_stand::hc::kConfig);
        std::memcpy(savedOptions, config + kConfigCombatOptions, sizeof savedOptions);
        std::memcpy(&savedMouseHex, config + kConfigMouseHex, 4);
        std::memset(config + kConfigCombatOptions, 0, sizeof savedOptions);
    }
    ~Impl() {
        uint8_t* config = At<uint8_t>(human_stand::hc::kConfig);
        std::memcpy(config + kConfigCombatOptions, savedOptions, sizeof savedOptions);
        std::memcpy(config + kConfigMouseHex, &savedMouseHex, 4);
        if (mouse) DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mouse + 0x78));
    }
    void ImageBattle(uint8_t* manager);
};

// executive::callManager of doCombat: the combat manager opened, run and closed.
void Stand::Impl::ImageBattle(uint8_t* manager) {
    Steps steps;
    {
        using human_stand::EntryPatch;
        // In the battle only, over whatever the games' own patches put there (undone last first).
        std::vector<std::unique_ptr<EntryPatch>> stubs;
        auto stub = [&stubs](ref::Addr at, const void* f) { stubs.push_back(std::make_unique<EntryPatch>(at, f)); };
        stub(kLoadIcons, reinterpret_cast<const void*>(&LoadIcons));
        stub(kFreeIcons, reinterpret_cast<const void*>(&FreeIcons));
        stub(kPauseTimeOuts, reinterpret_cast<const void*>(&Stub0));
        stub(kResumeTimeOuts, reinterpret_cast<const void*>(&Stub0));
        stub(human_stand::hc::kForceMouseMove, reinterpret_cast<const void*>(&Stub0));
        stub(combat_stand::ca::kDelay, reinterpret_cast<const void*>(&Stub0));  // fastcall (ms)
        stub(kResultsCtor, reinterpret_cast<const void*>(&ResultsCtor));
        stub(kResultsDtor, reinterpret_cast<const void*>(&Stub0));
        stub(kResultsModal, reinterpret_cast<const void*>(&Stub0));
        // What isQuickCombat GOG 0x46a080 reads, for the battle only: the option, no tutorial, and both humans' own words
        // (a network battle of two humans).
        nmtest::Saved<uint32_t> option(combat_stand::ca::kQuickCombat);
        *option.p = 1;
        constexpr uint32_t kTutorial = 0x1f69d, kPlayerQuickCombat = 0xe4;
        const uint8_t tutorial = game[kTutorial];
        game[kTutorial] = 0;
        std::array<uint32_t, 8> words{};
        for (int p = 0; p < 8; ++p) {
            uint8_t* word = nmtest::PlayerAt(game, p) + kPlayerQuickCombat;
            std::memcpy(&words[size_t(p)], word, 4);
            Put32(word, 1);
        }
        nmtest::Saved<uint32_t> mouseSlot(kMouseManager);
        *mouseSlot.p = uint32_t(uintptr_t(mouse));
        ref::CallThis<int32_t>(kOpen, Vp(manager), int32_t(-1));
        steps.push_back(ImageStep(manager));
        int32_t over = 0;
        for (int k = 0; k < kMaxSteps && over != 2; ++k) {
            uint8_t msg[0x20] = {};
            over = ref::CallThis<int32_t>(kMain, Vp(manager), Vp(msg));
            steps.push_back(ImageStep(manager));
        }
        if (over != 2) imageError = "the image's battle did not end in " + std::to_string(kMaxSteps) + " steps";
        ref::CallThis<void>(kClose, Vp(manager));
        for (int p = 0; p < 8; ++p) Put32(nmtest::PlayerAt(game, p) + kPlayerQuickCombat, words[size_t(p)]);
        game[kTutorial] = tutorial;
        while (!stubs.empty()) stubs.pop_back();
    }
    image.push_back(std::move(steps));
}

namespace {
int __fastcall ImgCallManager(void*, void*, uint8_t* manager);
// game::waitForPlayer before the battle: its gate and its message (the image's normalDialog, which the games record).
void __fastcall ImgWaitForPlayer(void*, void*, const char* text, int32_t player) {
    if (!*At<int32_t>(kBlackoutPlayer) || *At<int32_t>(kNumHumans) <= 1 || *At<int32_t>(kRemoteOn)) return;
    ref::CallFast<void>(kNormalDialog, text, 1, -1, -1, 10, player, -1, 0, -1, 0, -1, 0);
}
}  // namespace

struct Access {
    static void Run(Stand& s, uint8_t* manager);
};

Stand::Stand(const h3::res::ExeImage& exe, const h3::game::GameDatabase& db, uint8_t* imageGame)
    : impl_(std::make_unique<Impl>(exe, db, imageGame)) {
    if (!LoadStartConstants(exe, ref::ExeFor<StartExeData>(), impl_->start) || !LoadOorSiegeRows(exe, impl_->start)) {
        error_ = "the start constants";
        return;
    }
    if (!LoadPathConstants(exe, ref::ExeFor<PathExeData>(), impl_->path)) {
        error_ = "the path constants";
        return;
    }
    for (ref::Addr table : {kLoadWalls, kLoadBallistics, kInitHeroes, kInitClasses})
        if (ref::CallFast<uint8_t>(table) != 1) {
            error_ = "the image's battle tables";
            return;
        }
    impl_->cm = ImageNewManager(kCombatManagerSize);
    for (uint32_t set : {0x545cu, 0x546cu}) ref::CallThis<void*>(kSetCtor, Vp(impl_->cm + set));
    impl_->mouse = ImageNew(0x100);
    Put32(impl_->mouse + 0x68, 1000000);  // never shown
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(impl_->mouse + 0x78));
    *impl_->savedCm.p = uint32_t(uintptr_t(impl_->cm));
    g_stand = this;
}
Stand::~Stand() {
    if (g_stand == this) g_stand = nullptr;
}

void Stand::AddPatches(aiturn::Patches& p) {
    p.Add(kDoCombat, kCallManager, 0, kDoCombatSize, reinterpret_cast<const void*>(&ImgCallManager));
    p.Add(kDoCombat, kWaitForPlayer, 0, kDoCombatSize, reinterpret_cast<const void*>(&ImgWaitForPlayer));
}

void Access::Run(Stand& s, uint8_t* manager) {
    ++s.counts.imageFought;
    s.impl_->ImageBattle(manager);
}
namespace {
int __fastcall ImgCallManager(void*, void*, uint8_t* manager) {
    if (g_stand) Access::Run(*g_stand, manager);
    return 0;
}
}  // namespace

void Stand::Forget() {
    impl_->ours.clear();
    impl_->image.clear();
    impl_->imageError.clear();
}

std::string Stand::Compare() {
    std::string d = impl_->imageError;
    if (d.empty() && impl_->ours.size() != impl_->image.size())
        d = "the battles fought " + std::to_string(impl_->image.size()) + "/" + std::to_string(impl_->ours.size());
    for (size_t b = 0; d.empty() && b < impl_->ours.size(); ++b) {
        const Steps &mine = impl_->ours[b], &theirs = impl_->image[b];
        for (size_t k = 0; k < mine.size() || k < theirs.size(); ++k) {
            if (k < mine.size() && k < theirs.size() && mine[k].state == theirs[k].state) continue;
            // The generator may have parted a step or more before the stacks did.
            size_t drawn = k;
            for (size_t q = 0; q < k; ++q)
                if (mine[q].rng != theirs[q].rng) {
                    drawn = q;
                    break;
                }
            d = "battle " + std::to_string(b) + " step " + std::to_string(k) + " of " + std::to_string(theirs.size()) + "/" +
                std::to_string(mine.size()) + (drawn < k ? " (the generator from step " + std::to_string(drawn) + ")" : "") +
                "\n    before " + (k ? StepText(theirs[k - 1]) : "-") + "\n    image  " +
                (k < theirs.size() ? StepText(theirs[k]) : "over") + "\n    ours   " +
                (k < mine.size() ? StepText(mine[k]) : "over");
            break;
        }
    }
    Forget();
    return d;
}

std::optional<h3::adv::VisitWorld::HumanBattleResult> Stand::Fight(h3::play::GameState& st, const h3::play::AiData& ai,
                                                                   const h3::adv::VisitWorld::HumanBattle& in) {
    h3::map::NewMapGame& g = st.game;
    const h3::game::GameDatabase& db = impl_->db;
    if (in.leftHero < 0 || size_t(in.leftHero) >= g.heroes.size() || !in.rightArmy || !in.level) return H3_REFUSED;
    h3::game::HeroState& left = g.heroes[size_t(in.leftHero)];
    h3::game::HeroState* right =
        in.rightHero >= 0 && size_t(in.rightHero) < g.heroes.size() ? &g.heroes[size_t(in.rightHero)] : nullptr;
    StartInputs si;
    si.heroes = {&left, right};
    for (size_t k = 0; k < 7; ++k) {
        si.groupTypes[0][k] = left.armyTypes[k];
        si.groupCounts[0][k] = left.armyCounts[k];
        si.groupTypes[1][k] = in.rightArmy->types[k];
        si.groupCounts[1][k] = in.rightArmy->counts[k];
    }
    si.rightPlayer = in.rightPlayer;
    StartTown town;
    const h3::game::TownState* defendingTown =
        in.rightTown >= 0 && size_t(in.rightTown) < g.towns.size() ? &g.towns[size_t(in.rightTown)] : nullptr;
    if (defendingTown) {
        town.type = int8_t(defendingTown->type);
        town.built = defendingTown->built;
        town.built2 = defendingTown->builtIncluded;
        town.legal = defendingTown->buildable;
        si.town = &town;
    }
    std::vector<MineInfo> mines;
    for (const h3::map::Mine& m : g.map.map.objects.mines) mines.push_back({m.type, m.abandoned});
    const int32_t px = int32_t(in.point & 0x3ff), py = int32_t((in.point >> 16) & 0x3ff), pz = int32_t((in.point >> 26) & 0xf);
    const int32_t size = g.map.map.body.size;
    const std::optional<BattleSite> site = SiteAt(g.map.map.body, g.map.map.objects, g.heroes, &mines, size, size, px, py, pz);
    if (!site) return H3_REFUSED;
    si.site = *site;
    for (int p = 0; p < 8; ++p) {
        StartPlayer& sp = si.players[size_t(p)];
        sp.human = g.players[size_t(p)].human;
        sp.localHuman = uint8_t(sp.human && st.rest.players[size_t(p)].raw[0xe1]);
        const std::optional<bool> alliance = h3::adv::HasGivenArtifact(g, p, kAngelicAlliance, *ai.tables);
        if (!alliance) return H3_REFUSED;
        sp.angelicAlliance = uint8_t(*alliance);
    }
    si.x = px;
    si.y = py;
    si.seed = in.seed;
    si.surrounded = in.alternateLayout;
    si.start = &impl_->start;
    si.walls = &db.walls;
    si.heroInfo = &db.heroes;

    auto battle = std::make_unique<Battle>();
    Battle& b = *battle;
    b.field.hidden = true;  // a quick combat whatever the options say (ImageBattle)
    CombatContext c;
    c.field = &b.field;
    c.tables = ai.tables;
    c.creatures = ai.stats;
    c.spells = &db.spells;
    c.constants = ai.constants;
    c.attack = ai.attack;
    c.mapKind = g.mapKind;
    h3::Random& rng = g.rng;
    StartGlobals sg;
    if (!SetupCombat(b, si, c, rng, sg)) return H3_REFUSED;
    in.level->lastSeed = sg.lastSeed;
    g.lastSeed = sg.lastSeed;

    const LuckMoraleWorld* lw = in.artifacts ? in.artifacts->towns : nullptr;
    if (!lw) return H3_REFUSED;
    RetreatWorld rw;
    rw.difficulty = g.difficulty;
    rw.victoryType = int8_t(g.map.header.U8(0x30));
    rw.victoryHeroId = g.map.header.I32(0x64);
    rw.artifactValue = [&in](const h3::game::HeroArtifact& a, int32_t player) -> std::optional<int32_t> {
        return h3::adv::AiValueOfArtifactForPlayer(a, player, *in.artifacts);
    };
    std::array<int32_t, 8> gold{};
    for (int p = 0; p < 8; ++p) gold[size_t(p)] = g.players[size_t(p)].resources[6];
    TownBuildings defending;
    AiTown aiTown;
    if (defendingTown) {
        defending.type = defendingTown->type;
        std::memcpy(defending.built, &defendingTown->built, 8);
        std::memcpy(defending.built2, &defendingTown->builtIncluded, 8);
        aiTown.built = defendingTown->built;
        aiTown.owner = defendingTown->owner;
        aiTown.number = defendingTown->number;
    }
    rw.prepare = [&](int32_t side) {
        if (side < 0 || side > 1) return;
        const int32_t player = b.playerIds[size_t(side)];
        rw.playerId = player;
        rw.towns.clear();
        rw.defendingBuilt = defendingTown ? defendingTown->builtIncluded : 0;
        if (player < 0 || player > 7) return;
        rw.gold = gold[size_t(player)];
        const h3::map::PlayerTowns& pt = g.playerTowns[size_t(player)];
        for (int k = 0; k < pt.count; ++k) {
            RetreatWorld::Town t;
            const std::optional<int8_t> slot = h3::map::PlayerTownAt(pt.towns, player, k);
            const int32_t id = slot ? *slot : -1;
            t.exists = slot && id >= 0 && size_t(id) < g.towns.size();
            if (t.exists) {
                t.built = g.towns[size_t(id)].builtIncluded;
                t.defending = id == in.rightTown;
            }
            rw.towns.push_back(t);
        }
    };
    const std::vector<std::string>& general = *ai.general;
    const auto line = [&general](int32_t id) { return id >= 0 && size_t(id) < general.size() ? general[size_t(id)] : std::string(); };
    // normalDialog(text, type, -1, -1, res, extra, -1, 0, -1, 0, -1, 0): recorded and answered from the script.
    const auto dialog = [this](const std::string& text, int32_t type, int32_t res, int32_t extra) {
        EndGameDialog d;
        d.text = text;
        d.args = {type, -1, -1, res, extra, -1, 0, -1, 0, -1, 0};
        host.ours(d);
        return host.answer();
    };
    const auto heroName = [&b](int32_t side) {
        const h3::game::HeroState* h = side == 0 || side == 1 ? b.field.heroes[size_t(side)] : nullptr;
        return h ? h3::game::HeroNameText(*h) : std::string();
    };
    CombatSearch search;
    LoopInputs loop;
    loop.heroes = {&left, right};
    loop.search = &search;
    loop.retreat = &rw;
    loop.path = &impl_->path;
    loop.ballistics = &db.ballistics;
    loop.gold = &gold;
    loop.luckWorld = lw;
    loop.town = defendingTown ? &defending : nullptr;
    loop.cellSpecial = site->specialTerrain;
    loop.aiTown = defendingTown ? &aiTown : nullptr;
    DialogAnswers answers;
    loop.answers = &answers;
    answers.ask = [&](int32_t textId, int32_t side, int32_t value) {
        const std::string text = h3::ui::FormatText(line(textId).c_str(), heroName(side).c_str(), value);
        constexpr int32_t kGoldIcon = 6;
        const bool offer = textId == kTextSaveArmyPrompt;
        const int32_t answer = dialog(text, 2, offer ? kGoldIcon : -1, offer ? value : 0);
        return offer ? answer == kDialogAccept : answer != kDialogDecline;  // as checkGetAIMove GOG 0x477ee0 asks
    };
    rw.prepare(b.currentActiveSide);
    if (!OpenBattle(b, si, loop, c, rng, sg)) return H3_REFUSED;

    BattleEndInputs end;
    end.heroes = {&left, right};
    end.level = in.level;
    end.heroWorld = in.artifacts->heroWorld;
    end.world = lw;
    h3::map::OwnedArtifactContext owned;
    owned.tables = ai.tables;
    owned.world = in.artifacts->heroWorld;
    owned.players = &g.players;
    owned.header = &g.map.header;
    owned.isDead = &g.isDead;
    owned.activePlayerSet = st.currentPlayer >= 0;
    owned.currentPlayer = st.currentPlayer;
    owned.bigCampaignIndex = g.bigCampaignIndex;
    owned.campaignMapIndex = g.campaignMapIndex;
    owned.localPlayer = ref::CallThis<int32_t>(kLocalPos, Vp(impl_->game));
    owned.askAssembly = [&](int32_t combination) {
        const auto& arts = *ai.tables->artifacts;
        const std::string name = combination >= 0 && size_t(combination) < arts.size() ? arts[size_t(combination)].name : std::string();
        constexpr int32_t kAssembleText = 733, kArtifactIcon = 8;
        return dialog(h3::ui::FormatText(line(kAssembleText).c_str(), name.c_str()), 2, kArtifactIcon, combination) == kDialogAccept;
    };
    end.owned = &owned;
    VictoryPageTexts texts;
    texts.general = line;
    texts.spellName = [&db](int32_t spell) {
        return spell >= 0 && size_t(spell) < db.spells.size() ? db.spells[size_t(spell)].name : std::string();
    };
    end.pageTexts = &texts;
    end.windowHost = true;
    end.adventureControl = ai.adventureControl;
    Steps steps{OurStep(b, rng)};
    std::optional<BattleResult> result;
    for (int k = 0; k < kMaxSteps && !result; ++k) {
        rw.prepare(b.currentActiveSide);
        const std::optional<LoopStep> o = CombatMain(b, loop, c, rng);
        for (int32_t text : answers.told)
            dialog(h3::ui::FormatText(line(text).c_str(), heroName(b.currentActiveSide).c_str()), 1, -1, 0);
        answers.told.clear();
        if (!o || *o == LoopStep::Exit || *o == LoopStep::ShutDown) return H3_REFUSED;
        if (*o == LoopStep::Over) {
            result = FinishBattle(b, end, c);
            if (!result) return H3_REFUSED;
        }
        if (!result) steps.push_back(OurStep(b, rng));
    }
    if (!result) return H3_REFUSED;
    if (result->windowSide >= 0) {
        host.ours(ResultsRecord(result->windowSide, result->winner, b.field.hasTown != 0, result->windowExperience));
        if (!VictoryAfterWindow(b, *result, end)) return H3_REFUSED;
        for (VictoryPage& page : result->pages) {
            if (page.pickupSample == 0) page.pickupSample = PickupSampleRoll(*end.level->rng);
            char name[20];
            std::snprintf(name, sizeof name, "pickup%02d.82M", page.pickupSample);
            h3::av::LaunchSample(name, -1, 3);
            host.extended(page.text, page.rewards, result->dialogTimeout);
        }
    }
    steps.push_back(OurStep(b, rng));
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
    ++counts.fought;
    counts.won += b.winner == 0;
    counts.lost += b.winner == 1;
    counts.drawn += b.winner == -1;
    counts.sieges += b.field.hasTown != 0;
    counts.heroes += right != nullptr;
    counts.defended += b.notAi[1] != 0;
    counts.retreats += end.retreated;
    counts.surrenders += end.surrendered;
    counts.raised += b.raisedCount > 0;
    counts.steps += int(steps.size());
    impl_->ours.push_back(std::move(steps));
    h3::adv::VisitWorld::HumanBattleResult r;
    r.winner = b.winner;
    r.raisedCount = b.raisedCount;
    r.raisedType = b.raisedType;
    r.retreated = end.retreated;
    r.surrendered = end.surrendered;
    return r;
}

}  // namespace humanbattle

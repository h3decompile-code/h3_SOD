// Diff tests of the end of a hidden battle (h3/combat/battle_end) on the shared stand (combat_stand.h).
#include "difftest/combat_stand.h"
#include "difftest/human_stand.h"
#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"

using namespace combat_stand;
using h3::game::HeroArtifact;
using h3::game::HeroLevelConstants;
using h3::game::HeroLevelWorld;
using h3::game::HeroWorld;

namespace {

constexpr ref::Addr kCheckWin = {0x475c20, 0x476280};       // thiscall cm::(message*) -> int
constexpr ref::Addr kRetreated = {0x6985f3, 0x697613};      // u8 g_combatRetreated
constexpr ref::Addr kSurrendered = {0x697794, 0x6967b4};    // u8 g_combatSurrendered
constexpr ref::Addr kGoSolo = {0x691259, 0x690279};         // u8 g_goSolo: no results window
constexpr ref::Addr kDialogDeadline = {0x6977d4, 0x6967f4};
constexpr ref::Addr kSoundManager = {0x699414, 0x69843c};
constexpr ref::Addr kMouseManager = {0x6992b0, 0x6982d8};
constexpr ref::Addr kLastSeed = {0x67fbe4, 0x67ebec};       // sRand's seed (checkLevel reseeds)
constexpr ref::Addr kNetLocalGamePos = {0x69cca8, 0};      // g_netLocalGamePos (giveArtifact's notify)
constexpr ref::Addr kTerrainStats = {0x6818b0, 0x6808b8};   // aiExamineMap: double[4]
constexpr ref::Addr kSetCtor = {0x462470, 0x462a20};        // thiscall std::set<SpellID>::set
constexpr ref::Addr kSetInsert = {0x5a9760, 0x5a98a0};      // thiscall set::insert(pair* out, const SpellID*)
constexpr ref::Addr kCloakAddend = {0x63eb24, 0x63db04};    // float: getNecromancyFactor's Cloak of the Undead King
constexpr uint32_t kBanned = 0x4e658, kMapInfo = 0x1f86c, kPlayers = 0x20ad0, kPlayerSize = 0x168, kTowns = 0x21614;
constexpr uint32_t kTownSize = 0x168;

template <class T>
struct Saved {
    T* p;
    T v;
    explicit Saved(ref::Addr a) : p(At<T>(a)), v(*p) {}
    ~Saved() { *p = v; }
};

// The hero fields that differ between our record and the image's.
std::string HeroDiff(const HeroState& h, const uint8_t* image) {
    std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
    h3::game::HeroToBytes(h, buf.data());
    std::string out;
    for (const h3::game::HeroField& f : h3::game::HeroFields())
        if (f.offset < h3::game::kHeroBiographyOffset || f.offset >= h3::game::kHeroBiographyOffset + 16)
            if (std::memcmp(buf.data() + f.offset, image + f.offset, f.size) != 0) {
                char tmp[64];
                uint32_t at = f.offset;
                while (image[at] == buf[at]) ++at;
                std::snprintf(tmp, sizeof tmp, "(+%x %02x/%02x) ", at, image[at], buf[at]);
                out += std::string(f.name) + tmp;
            }
    return out;
}

// The local human winner's results window and its pages of rewards: stubs (the window is drawing, the sounds and the
// dialogs are counted).
int g_pages = 0;
// The image's pages: extendedDialog's text and rewards (std::vector<type_dialog_resource>: _First +4, _Last +8, 8-byte
// records), and the sample name launchSample got before each.
struct ImagePage {
    std::string text;
    std::vector<std::pair<int32_t, int32_t>> rewards;
    std::string sample;
    int timeout = 0;  // extendedDialog's timeout (L2A-G2-2: doVictory's dialogtimeout)
};
std::vector<ImagePage> g_imagePages;
std::string g_lastSample;
void* __fastcall ResultsCtor(void* self, void*, int, int, int, int, int, int) { return self; }
void __fastcall ResultsStub0(void*, void*) {}
void __fastcall ResultsStub3(void*, void*, int, int, int) {}
int __fastcall ResultsSample(const char* name, int, int) {
    g_lastSample = name ? name : "";
    return 0;
}
void __fastcall ResultsPage(const char* text, const void* rewards, int, int, int timeout) {
    ++g_pages;
    ImagePage page;
    page.timeout = timeout;
    page.text = text ? text : "";
    const uint8_t* v = static_cast<const uint8_t*>(rewards);
    const uint8_t* first = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(v + 4)));
    const uint8_t* last = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(v + 8)));
    for (const uint8_t* q = first; q && q < last; q += 8) page.rewards.push_back({int32_t(U32At(q)), int32_t(U32At(q + 4))});
    page.sample = g_lastSample;
    g_imagePages.push_back(page);
}
constexpr ref::Addr kGeneralTextPtr = {0x6a5dc4, 0};  // TTextResource* g_generalText: line pointers at +0x20
constexpr ref::Addr kSpellTablePtr = {0x687fa8, 0};   // akSpellTraits (0x88 each, the name at +0x10)
// L2A-G2-2: doVictory's g_dialogDeadline as the results window's doModal sees it, and GameTime::get (ENG 0x4f8970,
// GOG 0x4f82e0) as a counter both sides read.
constexpr ref::Addr kGameTimeGet = {0x4f8970, 0};
int g_modals = 0;
uint32_t g_modalDeadline = 0, g_victoryClock = 0;
void __fastcall ResultsModal(void*, void*) {
    ++g_modals;
    g_modalDeadline = *At<uint32_t>(ref::Addr{0x6977d4, 0x6967f4});  // g_dialogDeadline
}
uint32_t __fastcall VictoryClock(void*, void*) { return g_victoryClock += 7; }
constexpr ref::Addr kResultsCtor = {0x46fe20, 0};    // thiscall TCombatResultsWindow::(6 args)
constexpr ref::Addr kResultsDtor = {0x4715c0, 0};    // thiscall TCombatResultsWindow::~()
constexpr ref::Addr kDoModal = {0x4716c0, 0};        // thiscall TCombatResultsWindow::doModal()
constexpr ref::Addr kStartMp3 = {0x59afb0, 0};       // thiscall soundManager::startMP3(name, loop, stop)
constexpr ref::Addr kLaunchSample = {0x59a890, 0};   // fastcall launchSample(name, -1, 3)
constexpr ref::Addr kExtendedDialog = {0x4f7d20, 0};  // fastcall extendedDialog(text, vector*, x, y, timeout)

}  // namespace

// The end of a hidden battle (h3/combat/battle_end), ours against the image's combatManager::checkWin on battles that
// are over (a side wiped out, both, a retreat or a surrender): the winner, doVictory's casualties into the army groups,
// necromancy, the experience with its level-ups, raiseSkeletons, Eagle Eye's spells, the looted artifacts, the
// defender's skills and mana, the heroes' battle-long bonuses. The combat manager, the heroes, both army groups, the
// retreat and surrender globals, the message and the RNG must match.
TEST(Diff_CombatVictory) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    HeroLevelConstants levelConsts;
    if (!h3::game::LoadHeroLevelConstants(s.exe, ref::ExeFor<h3::game::HeroLevelExeData>(), levelConsts)) {
        test::Fail(__FILE__, __LINE__, "level constants");
        return;
    }
    CHECK(*At<float>(kCloakAddend) == 0.3f);
    // The level-ups read the hero and class tables (hotraits.txt, hctraits.txt) the stand does not load.
    for (ref::Addr init : {ref::Addr{0x4e6850, 0x4e6530}, ref::Addr{0x4e69d0, 0x4e66b0}})
        CHECK(ref::CallFast<uint8_t>(init) == 1);
    Saved<uint8_t> retreatedG(kRetreated), surrenderedG(kSurrendered), goSolo(kGoSolo);
    Saved<uint32_t> deadline(kDialogDeadline), soundSlot(kSoundManager), mouseSlot(kMouseManager), seedG(kLastSeed);
    Saved<int32_t> localPos(kNetLocalGamePos);
    *goSolo.p = 1;
    *soundSlot.p = uint32_t(uintptr_t(ImageNew(0x200)));  // m_ds 0: stopAllSamples returns
    uint8_t* mouse = ImageNew(0x100);
    Put32(mouse + 0x68, 1000000);  // the hide count: showPointer never reaches 0 (it would draw)
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(mouse + 0x78));
    *mouseSlot.p = uint32_t(uintptr_t(mouse));
    std::vector<uint8_t> savedGame(s.Game() + kPlayers, s.Game() + kPlayers + 8 * kPlayerSize);
    const uint32_t savedTowns = U32At(s.Game() + kTowns);
    std::vector<uint8_t> savedBanned(s.Game() + kBanned, s.Game() + kBanned + 28);
    const uint8_t savedMaxLevel = s.Game()[kMapInfo + 0x0b];
    h3::game::HeroLevelWorld outsideLev;
    OutsideSetup outside(s, outsideLev);  // the level-ups weigh the heroes' armies
    std::mt19937 r(9191);
    h3::Random rng;
    Counter result, world, groups, globals, rngs;
    int refused = 0, winners[3] = {}, raised = 0, levelUps = 0, ownedLevelUps = 0, looted = 0, learned = 0;
    int combinationBits = 0;  // battles where the loot set a player's combination bit
    std::mt19937 rl(7373);  // the local human players (their own stream)
    std::mt19937 rn(6161);  // necromancers at the factor's limit over huge losses (cov19; their own stream)
    std::mt19937 rk(2020);  // cov20: the dead hero's worn artifacts cut to none or one (its own stream)
    int necroLimit = 0;
    int lootSmall = 0;  // cov20
    int localWins = 0, localPages = 0, pageTexts = 0, fullPages = 0;
    // The pages' texts as the image holds them (its genrltxt.txt lines and spell names).
    h3::combat::VictoryPageTexts victoryTexts;
    victoryTexts.general = [](int32_t line) -> std::string {
        const uint8_t* res = Ptr(At<uint8_t>(kGeneralTextPtr));
        const uint8_t* lines = res ? Ptr(res + 0x20) : nullptr;
        const char* l = lines ? reinterpret_cast<const char*>(uintptr_t(U32At(lines + 4 * line))) : nullptr;
        return l ? l : "";
    };
    victoryTexts.spellName = [](int32_t spell) -> std::string {
        const uint8_t* table = Ptr(At<uint8_t>(kSpellTablePtr));
        const char* n = table ? reinterpret_cast<const char*>(uintptr_t(U32At(table + 0x88 * spell + 0x10))) : nullptr;
        return n ? n : "";
    };
    Counter pages;
    human_stand::Patches humanPatches;  // normalDialog (the level cap's message) and the drawing
    const std::pair<ref::Addr, const void*> resultsStubs[] = {
        {kResultsCtor, reinterpret_cast<const void*>(&ResultsCtor)},
        {kResultsDtor, reinterpret_cast<const void*>(&ResultsStub0)},
        {kDoModal, reinterpret_cast<const void*>(&ResultsModal)},
        {kGameTimeGet, reinterpret_cast<const void*>(&VictoryClock)},
        {kStartMp3, reinterpret_cast<const void*>(&ResultsStub3)},
        {kLaunchSample, reinterpret_cast<const void*>(&ResultsSample)},
        {kExtendedDialog, reinterpret_cast<const void*>(&ResultsPage)},
    };
    std::vector<std::unique_ptr<human_stand::EntryPatch>> resultsPatches;
    for (const auto& st : resultsStubs)
        resultsPatches.push_back(std::make_unique<human_stand::EntryPatch>(st.first, st.second));
    int upgraded = 0, retreats = 0;
    std::mt19937 deadlineR(0x477470);  // L2A-G2-2's flags
    Counter deadlines;
    int deadlineSet = 0, pageTimeouts = 0;
    const int32_t remoteOnWas = ref::CurrentBuild() == ref::Build::Gog ? *reinterpret_cast<int32_t*>(uintptr_t(0x69954c)) : 0;
    const int32_t controlWas = ref::CurrentBuild() == ref::Build::Gog ? *reinterpret_cast<int32_t*>(uintptr_t(0x697788)) : 0;
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        BattleField& f = b.field;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.turnNumber = int32_t(r() % 31);
        f.hasTown = r() % 3 == 0;
        for (int side = 0; side < 2; ++side) {
            for (int i = b.stackCount[size_t(side)]; i < 20; ++i) b.stacks[size_t(side)][size_t(i)].type = -1;
            for (int i = 0; i < b.stackCount[size_t(side)]; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                st.slotIndex = int32_t(r() % 9) - 1;
                st.foreverDead = r() % 5 == 0 ? int32_t(r() % 6) : 0;
                if (r() % 3 == 0) st.startCount = st.count + int32_t(r() % 40);
            }
        }
        {
            // cov19 (its own stream): the visited objects' battle-long flags (+0x105, applyBattleWinTemps' mask
            // 0x3e31fffc: the derelict ship's 0x800 among them, GOG 0x4da681) on one hero in three.
            std::mt19937 fq(uint32_t(it) * 5003u + 1u);
            for (int k = 0; k < 2; ++k)
                if (w.hasHero[k] && fq() % 3 == 0) w.heroes[k].flags |= (fq() | fq() << 16) & 0x3e31fffcu;
        }
        // How it ended.
        const int kind = int(r() % 5);
        const int loserSide = int(r() % 2);
        auto wipe = [&](int side) {
            for (int i = 0; i < 20; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                if (st.type == -1) continue;
                if (r() % 3) st.info.flags |= kStackGone;
                else st.type = -1;
                if (r() % 2) st.count = 0;
            }
        };
        if (kind <= 1) wipe(loserSide);
        if (kind == 2) {
            wipe(0);
            wipe(1);
        }
        if (kind == 3) b.f132b0[size_t(loserSide)] = 1;
        if (kind == 4) b.f132b2[size_t(loserSide)] = 1;
        const int32_t side = int32_t(r() % 2);
        b.currentActiveSide = side;
        // The army groups (in the image's memory: types at +0, counts at +0x1c).
        uint8_t* group[2] = {ImageNew(0x38), ImageNew(0x38)};
        for (int k = 0; k < 2; ++k) {
            b.hasArmyGroup[size_t(k)] = true;
            for (int i = 0; i < 7; ++i) {
                b.armyGroupTypes[size_t(k)][size_t(i)] = r() % 3 ? -1 : int32_t(r() % 145);
                b.armyGroupCounts[size_t(k)][size_t(i)] = int32_t(r() % 50);
            }
            b.playerIds[size_t(k)] = r() % 4 == 0 ? -1 : int32_t(r() % 8);
        }
        // Full groups without undead now and then: raiseSkeletons' add fails, the upgrade's too (on a RoE map the
        // inlined upgradedCreatureType tests the elementals first).
        if (r() % 6 == 0)
            for (int k = 0; k < 2; ++k)
                for (int i = 0; i < 7; ++i) {
                    b.armyGroupTypes[size_t(k)][size_t(i)] = int32_t(20 + 3 * i);
                    b.armyGroupCounts[size_t(k)][size_t(i)] = int32_t(1 + r() % 50);
                }
        b.originalAttack = int32_t(r() % 30);
        b.originalDefense = int32_t(r() % 30);
        b.originalPower = int32_t(r() % 30);
        b.originalMana = int32_t(r() % 100);
        // Heroes able to level up; necromancers; Eagle Eye's spells; artifacts to loot.
        for (int k = 0; k < 2; ++k) {
            HeroState& h = w.heroes[k];
            h.heroClass = int8_t(r() % 18);
            h.level = int16_t(1 + r() % 25);
            h.experience = *h3::game::ExperienceForLevel(h.level, levelConsts) + int32_t(r() % 500);
            for (int8_t& sk : h.secSkill) sk = 0;
            for (int8_t& sk : h.secSkillPosition) sk = 0;
            h.secSkillCount = 0;
            for (int n = int(r() % 8); n > 0; --n) {
                const int sk = int(r() % 28);
                if (h.secSkill[sk]) continue;
                h.secSkill[sk] = int8_t(1 + r() % 3);
                h.secSkillPosition[sk] = int8_t(++h.secSkillCount);
            }
            if (r() % 3 == 0) h.secSkill[12] = int8_t(1 + r() % 3);  // Necromancy
            for (int q = 0; q < 7; ++q) {  // the hero's army (an owned hero's level-up weighs it)
                h.armyTypes[q] = r() % 3 ? -1 : int32_t(r() % 145);
                h.armyCounts[q] = int32_t(r() % 100);
            }
            h.owner = r() % 2 ? int8_t(-1) : int8_t(r() % 8);
            for (HeroArtifact& a : h.backpack) a = {-1, -1};
            h.backpackCount = 0;
            for (int n = int(r() % 4); n > 0; --n) {
                h.backpack[h.backpackCount] = {int32_t(r() % 2 ? 2 + r() % 10 : r() % 140), -1};
                ++h.backpackCount;
            }
            for (int sp = 0; sp < 70; ++sp) h.learnedSpells[sp] = h.availableSpells[sp] = uint8_t(r() % 4 == 0);
            if (r() % 2) h.bodyArtifacts[17] = {0, -1};
            if (r() % 6 == 0) h.bodyArtifacts[3] = {0x82, -1};
            b.eagleEye[size_t(k)].clear();
            // Up to 19 spells: past a page of eight too.
            for (int n = int(r() % 5 == 0 ? r() % 20 : r() % 4); n > 0; --n)
                b.eagleEye[size_t(k)].insert(int32_t(r() % 70));
            for (int sl : {7, 8, 9}) if (r() % 3 == 0) h.bodyArtifacts[sl] = {0x36 + int32_t(r() % 3), -1};
        }
        // A necromancy specialist (Isra 69, Vidomina 78) at level 40 with Expert Necromancy and the three necromancy
        // artifacts: the factor reaches the limit 1.0; a stack of each side lost tens of millions (hacked counts):
        // float(hitPoints * killed) rounds up past killed raised hit points, the clamp of raised to killed
        // (doVictory GOG 0x477661) (cov19).
        const int necroBefore = necroLimit;
        if (rn() % 8 == 0) {
            ++necroLimit;
            for (int k = 0; k < 2; ++k) {
                HeroState& h = w.heroes[k];
                h.id = rn() % 2 ? 69 : 78;
                h.level = 40;
                h.experience = *h3::game::ExperienceForLevel(h.level, levelConsts);
                h.secSkill[12] = 3;
                h.bodyArtifacts[7] = {0x36, -1};
                h.bodyArtifacts[8] = {0x37, -1};
                h.bodyArtifacts[9] = {0x38, -1};
                for (int i = 0; i < b.stackCount[size_t(k)]; ++i) {
                    BattleStack& st = b.stacks[size_t(k)][size_t(i)];
                    if (st.type < 0 || rn() % 2) continue;
                    if (st.count < 0) st.count = 0;
                    st.startCount = st.count + int32_t(45000000 + rn() % 300000000);
                    break;
                }
            }
        }
        // cov20: one battle in three, every hero wears no lootable artifact (or, half of the time, only one) while its
        // backpack holds lootable ones: lootDeadHero's inlined push_back of the first backpack artifact finds a full
        // vector of size 0 (begin NULL, doVictory's fresh local) or 1 and grows it to one (GOG 0x46a1cf, 0x46a1d8).
        if (rk() % 3 == 0 && necroLimit == necroBefore) {
            ++lootSmall;
            for (int k = 0; k < 2; ++k) {
                HeroState& h = w.heroes[k];
                for (int sl = 0; sl < 17; ++sl) h.bodyArtifacts[sl] = {-1, -1};
                if (rk() % 2) h.bodyArtifacts[3] = {0x82, -1};
                for (int n = int(1 + rk() % 3); n > 0 && h.backpackCount < 64; --n) {
                    h.backpack[h.backpackCount] = {int32_t(7 + rk() % 120), -1};
                    ++h.backpackCount;
                }
            }
        }
        // The owners' towns (necropolis bonuses).
        LuckMoraleWorld lw;
        lw.masks = &s.masks;
        lw.mapKind = mapKind;
        const int townCount = 6;
        uint8_t* towns = ImageNew(townCount * kTownSize);
        for (int t = 0; t < townCount; ++t) {
            TownBuildings tb;
            tb.type = uint8_t(r() % 2 ? 4 : r() % 9);
            tb.built2[0] = uint32_t(r()) & (r() % 2 ? 0xffffffffu : 0u);
            tb.built2[1] = uint32_t(r());
            towns[t * kTownSize + 4] = tb.type;
            std::memcpy(towns + t * kTownSize + 0x158, tb.built2, 8);
            lw.towns.push_back(tb);
        }
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = s.Game() + kPlayers + p * kPlayerSize;
            pe[0xe2] = 0;
            const int n = int(r() % 3);
            pe[0x3e] = uint8_t(n);
            lw.players[size_t(p)].townsCount = int8_t(n);
            for (int t = 0; t < n; ++t) {
                const int8_t id = int8_t(r() % 30 == 0 ? -1 : int(r() % townCount));
                pe[0x40 + t] = uint8_t(id);
                lw.players[size_t(p)].towns[t] = id;
            }
        }
        // The local human players (game::isHuman +0xe2 and isLocalHuman +0xe1): +0x54a4 and +0x54a6 of their sides.
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = s.Game() + kPlayers + p * kPlayerSize;
            const bool local = rl() % 3 == 0;
            pe[0xe2] = pe[0xe1] = uint8_t(local);
        }
        for (int k = 0; k < 2; ++k) {
            const int32_t p = b.playerIds[size_t(k)];
            const bool local = p >= 0 && s.Game()[kPlayers + uint32_t(p) * kPlayerSize + 0xe1];
            b.notAi[size_t(k)] = b.localHuman[size_t(k)] = uint8_t(local);
        }
        Put32(s.Game() + kTowns, uint32_t(uintptr_t(towns)));
        // The level-up inputs.
        HeroWorld hw;
        hw.mapKind = mapKind;
        HeroLevelWorld lev;
        lev.tables = &s.tables;
        lev.constants = &levelConsts;
        lev.world = &hw;
        std::array<uint8_t, 28> banned{};
        std::memcpy(s.Game() + kBanned, banned.data(), banned.size());
        lev.bannedSkills = banned.data();
        lev.maxHeroLevel = uint8_t(r() % 5 == 0 ? 1 + r() % 30 : 0);
        s.Game()[kMapInfo + 0x0b] = lev.maxHeroLevel;
        std::memcpy(lev.terrain, At<void>(kTerrainStats), sizeof lev.terrain);
        lev.rng = &rng;
        lev.lastSeed = uint32_t(r());
        OutsideSetup::Read(s, lev);
        *seedG.p = lev.lastSeed;
        const bool retreatedBefore = r() % 8 == 0;
        *retreatedG.p = uint8_t(retreatedBefore);
        *surrenderedG.p = 0;
        WriteWorld(s, w);
        for (int k = 0; k < 2; ++k) {
            for (int i = 0; i < 7; ++i) {
                Put32(group[k] + 4 * i, uint32_t(b.armyGroupTypes[size_t(k)][size_t(i)]));
                Put32(group[k] + 0x1c + 4 * i, uint32_t(b.armyGroupCounts[size_t(k)][size_t(i)]));
            }
            Put32(s.cm + 0x54c4 + 4 * k, uint32_t(uintptr_t(group[k])));
            // Eagle Eye's spells (+0x545c, std::set<SpellID> of 0x10 bytes per side).
            uint8_t* set = s.cm + 0x545c + 0x10 * k;
            ref::CallThis<void*>(kSetCtor, Vp(set));
            for (int32_t spell : b.eagleEye[size_t(k)]) {
                uint8_t out[8];
                ref::CallThis<void*>(kSetInsert, Vp(set), Vp(out), &spell);
            }
        }
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        BattleEndInputs in;
        in.heroes = {ours.hasHero[0] ? &ours.heroes[0] : nullptr, ours.hasHero[1] ? &ours.heroes[1] : nullptr};
        in.level = &lev;
        in.heroWorld = &hw;
        in.world = &lw;
        in.retreated = retreatedBefore;
        in.pageTexts = &victoryTexts;
        // lootDeadHero's giveArtifact(art, 1, 0) with the owner's branches: the players' combination bits (+0xE8) at
        // random on both sides, g_netLocalGamePos at random (the assembly question to that player is not answered
        // here: ours refuses it and the image does not run).
        h3::map::NewMapPlayers owners;
        std::array<uint32_t, 8> bitsBefore{};
        for (int p = 0; p < 8; ++p) {
            uint8_t* pe = s.Game() + kPlayers + p * kPlayerSize;
            owners[size_t(p)].human = pe[0xe2];
            owners[size_t(p)].combinations = r() % 2 ? 0u : uint32_t(r() & 0xfff);
            Put32(pe + 0xe8, owners[size_t(p)].combinations);
            bitsBefore[size_t(p)] = owners[size_t(p)].combinations;
        }
        *localPos.p = int32_t(r() % 8);
        h3::map::OwnedArtifactContext owned;
        owned.tables = &s.tables;
        owned.world = &hw;
        owned.players = &owners;
        owned.localPlayer = *localPos.p;
        in.owned = &owned;
        // L2A-G2-2: g_goSolo, g_remoteOn (GOG 0x69954c) and g_thisNetGotAdventureControl (GOG 0x697788) at random
        // (their own stream; the network pair on GOG only): doVictory's g_dialogDeadline and the pages' timeout.
        const bool gog = ref::CurrentBuild() == ref::Build::Gog;
        const uint8_t solo = uint8_t(deadlineR() % 2);
        const int32_t remote = gog ? int32_t(deadlineR() % 2) : 0;
        const int32_t control = gog ? int32_t(deadlineR() % 2) : 1;
        *goSolo.p = solo;
        if (gog) {
            *reinterpret_cast<int32_t*>(uintptr_t(0x69954c)) = remote;
            *reinterpret_cast<int32_t*>(uintptr_t(0x697788)) = control;
        }
        // A network battle of two humans is hidden only when both players' quick-combat words are on
        // (combatManager::isQuickCombat GOG 0x46a4a0): the stand's battle is a quick combat.
        if (remote && ours.b.notAi[0] && ours.b.notAi[1])
            for (int k = 0; k < 2; ++k)
                if (ours.b.playerIds[size_t(k)] >= 0 && ours.b.playerIds[size_t(k)] < 8)
                    Put32(s.Game() + kPlayers + uint32_t(ours.b.playerIds[size_t(k)]) * kPlayerSize + 0xe4, 1);
        ours.b.options.goSolo = solo;
        ours.b.options.network = remote;
        in.adventureControl = control != 0;
        in.time = [] { return g_victoryClock += 7; };
        const uint32_t clock0 = 0x10000u * uint32_t(it + 1);
        g_victoryClock = clock0;
        const std::vector<uint8_t> snapshot = Snapshot(s);
        Seed(rng, r());
        const uint32_t state = rng.State();
        if (!CombatIsOver(ours.b)) continue;  // checkWin returns at once
        const std::optional<BattleResult> o = FinishBattle(ours.b, in, c);
        const uint32_t ourClock = g_victoryClock;
        g_victoryClock = clock0;
        if (!o) {
            ++refused;
            continue;
        }
        ref::CallCdecl<void>(ca::kSrand, state);
        g_pages = 0;
        g_imagePages.clear();
        g_modals = 0;
        g_modalDeadline = 0;
        uint8_t msg[0x20] = {};
        const int32_t i = ref::CallThis<int32_t>(kCheckWin, Vp(s.cm), Vp(msg));
        {  // L2A-G2-2: the window's deadline, the pages' timeout, the clock reads, g_dialogDeadline cleared at the end
            std::string dl;
            const int ourModals = o->windowSide >= 0 ? 1 : 0;
            if (g_modals != ourModals) dl += "windows " + Str(g_modals) + "/" + Str(ourModals) + " ";
            if (g_modals && g_modalDeadline != o->dialogDeadline)
                dl += "deadline " + Str(int64_t(g_modalDeadline) - clock0) + "/" + Str(int64_t(o->dialogDeadline) - clock0) + " ";
            for (const ImagePage& page : g_imagePages)
                if (page.timeout != o->dialogTimeout) dl += "page timeout " + Str(page.timeout) + "/" + Str(o->dialogTimeout) + " ";
            if (g_victoryClock != ourClock) dl += "clock " + Str(g_victoryClock - clock0) + "/" + Str(ourClock - clock0) + " ";
            if (*deadline.p != 0) dl += "g_dialogDeadline left " + Str(*deadline.p) + " ";
            deadlines.Check(dl.empty(), "it " + Str(it) + " solo " + Str(solo) + " remote " + Str(remote) + " control " +
                                            Str(control) + ": " + dl);
            deadlineSet += g_modals && o->dialogDeadline != 0;
            pageTimeouts += !g_imagePages.empty() && o->dialogTimeout != 0;
        }
        pages.Check(g_pages == o->dialogPages, "it " + Str(it) + " pages " + Str(g_pages) + "/" + Str(o->dialogPages));
        // showEagleEye / showLootedArtifacts: each page's text, rewards and pickup sample.
        if (g_imagePages.size() == o->pages.size())
            for (size_t k = 0; k < o->pages.size(); ++k) {
                const ImagePage& theirs = g_imagePages[k];
                const h3::combat::VictoryPage& mine = o->pages[k];
                char sample[32];
                std::snprintf(sample, sizeof sample, "pickup%02d.82M", mine.pickupSample);
                pages.Check(theirs.text == mine.text && theirs.rewards == mine.rewards && theirs.sample == sample,
                            "it " + Str(it) + " page " + Str(int64_t(k)) + ": \"" + theirs.text + "\" / \"" + mine.text +
                                "\" " + theirs.sample + " / " + sample);
                pageTexts += !mine.text.empty();
                fullPages += mine.rewards.size() == 8;
            }
        localWins += o->resultsWindow;
        localPages += o->dialogPages;
        const std::string where = "it " + Str(it) + " kind " + Str(kind) + " winner " + Str(o->winner);
        result.Check(i == 1 && U32At(msg) == 0x4000 && U32At(msg + 4) == 1, where + ": " + Str(i));
        std::string d = DiffWorld(s, ours, snapshot);
        for (int k = 0; k < 2; ++k)
            if (d.find("hero" + Str(k)) != std::string::npos) d += "[" + HeroDiff(ours.heroes[k], s.heroes[k]) + "] ";
        world.Check(d.empty(), where + " world: " + d);
        std::string g;
        for (int k = 0; k < 2; ++k)
            for (int q = 0; q < 7; ++q) {
                if (int32_t(U32At(group[k] + 4 * q)) != ours.b.armyGroupTypes[size_t(k)][size_t(q)]) g += "type ";
                if (int32_t(U32At(group[k] + 0x1c + 4 * q)) != ours.b.armyGroupCounts[size_t(k)][size_t(q)]) g += "count ";
            }
        groups.Check(g.empty(), where + " groups: " + g);
        globals.Check(*retreatedG.p == uint8_t(in.retreated) && *surrenderedG.p == uint8_t(in.surrendered) &&
                          *seedG.p == lev.lastSeed,
                      where + " globals");
        rngs.Check(SameRng(rng), where + " rng");
        std::string bits;
        bool setBit = false;
        for (int p = 0; p < 8; ++p) {
            const uint32_t theirs = U32At(s.Game() + kPlayers + p * kPlayerSize + 0xe8);
            if (theirs != owners[size_t(p)].combinations) bits += "player " + Str(p) + " ";
            setBit = setBit || bitsBefore[size_t(p)] != theirs;
        }
        globals.Check(bits.empty(), where + " combination bits: " + bits);
        combinationBits += setBit;
        ++winners[o->winner + 1];
        raised += ours.b.raisedCount > 0;
        upgraded += ours.b.raisedCount > 0 && ours.b.raisedType != NecromancyCreature(ours.heroes[o->winner < 0 ? 0 : o->winner], c);
        looted += int(o->looted.size());
        retreats += in.retreated;
        for (int k = 0; k < 2; ++k) {
            levelUps += ours.heroes[k].level > w.heroes[k].level;
            ownedLevelUps += ours.heroes[k].level > w.heroes[k].level && w.heroes[k].owner >= 0;
            for (int sp = 0; sp < 70; ++sp) learned += ours.heroes[k].learnedSpells[sp] > w.heroes[k].learnedSpells[sp];
        }
    }
    std::memcpy(s.Game() + kPlayers, savedGame.data(), savedGame.size());
    Put32(s.Game() + kTowns, savedTowns);
    std::memcpy(s.Game() + kBanned, savedBanned.data(), savedBanned.size());
    s.Game()[kMapInfo + 0x0b] = savedMaxLevel;
    std::printf("  battles ended %d (winner none %d, attacker %d, defender %d), refused %d; raised %d (upgraded %d), "
                "level-ups %d (owned heroes, weighing their armies, %d), looted %d, spells learned %d, after a retreat "
                "%d\n",
                result.runs, winners[0], winners[1], winners[2], refused, raised, upgraded, levelUps, ownedLevelUps, looted, learned, retreats);
    std::printf("  necromancers at the limit %d (cov19); battles with at most one worn artifact to loot %d (cov20)\n",
                necroLimit, lootSmall);
    std::printf("  combination bits set by the loot: %d\n", combinationBits);
    std::printf("  local human winners %d (pages of spells and artifacts %d, %d with a text, %d full)\n", localWins,
                localPages, pageTexts, fullPages);
    if (ref::CurrentBuild() == ref::Build::Gog) {
        *reinterpret_cast<int32_t*>(uintptr_t(0x69954c)) = remoteOnWas;
        *reinterpret_cast<int32_t*>(uintptr_t(0x697788)) = controlWas;
    }
    std::printf("  L2A-G2-2: results windows with g_dialogDeadline set %d, pages with a timeout %d; equal %d of %d\n",
                deadlineSet, pageTimeouts, deadlines.runs - deadlines.bad, deadlines.runs);
    for (const Counter* k : {&result, &world, &groups, &globals, &rngs, &pages, &deadlines}) CHECK_EQ(k->bad, 0);
    CHECK(deadlineSet > 0);
    CHECK(localWins > 0 && localPages > 0);
    CHECK(winners[0] > 0 && winners[1] > 0 && winners[2] > 0);
    CHECK(raised > 0 && levelUps > 0 && ownedLevelUps > 0 && looted > 0 && learned > 0 && retreats > 0);
}

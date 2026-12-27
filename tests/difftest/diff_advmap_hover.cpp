// The adventure map's hover line (h3/ui/advmap/adv_hover.h, GOG only): the test maps after newMap on both sides,
// then the image's advManager::setRolloverText on every cell against the port's text, with random local players,
// current heroes, watch players, the view cell (the cursor's 9, 8 included) and random visit state on both sides (the
// players' info flags and object flags, the obelisks, the border tents, the current hero's visit flags). The image's
// drawRolloverText is trapped and records the text.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>

#include "difftest/hd_plus_watch.h"
#include "difftest/advmap_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_marks.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "h3/res/gzip.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/advmap/adv_hover.h"
#include "test.h"

using namespace h3::ui::advmap;

namespace {

namespace hv {  // GOG addresses
constexpr advstand::g::GogAddr kSetRollover = 0x40b150, kWindowBroadcast = 0x5fee40;
constexpr advstand::g::GogAddr kInitAdvObjNames = 0x5b92d0, kInitResources = 0x5b9310, kInitMineNames = 0x5b9340;
constexpr advstand::g::GogAddr kInitTentColors = 0x5b9880, kInitArrayText = 0x5b9cc0, kInitGenerators = 0x405d20;
constexpr advstand::g::GogAddr kInitExtraInfo = 0x405d80;
constexpr advstand::g::GogAddr kCurWatchPlayer = 0x69778c, kNetLocalGamePos = 0x69cca8, kInCampaign = 0x69774c;
constexpr advstand::g::GogAddr kQuickViewText = 0x6a79ec, kOwnedBy = 0x6a5898, kTentColors = 0x6a7520, kInfoNames = 0x69127c;
constexpr advstand::g::GogAddr kGenerators1 = 0x6914fc, kGenerators4 = 0x691354, kMines = 0x6a74d0, kArmySizes = 0x6a5bb8;
constexpr advstand::g::GogAddr kTreePrices = 0x6a64d8, kTownTypes = 0x6a74f0;
// advManager::quickInfo with its normalDialog and getQuickviewSize, the terrain names and the debug level.
constexpr advstand::g::GogAddr kQuickInfo = 0x4137c0, kNormalDialog = 0x4f6570, kQuickviewSize = 0x4f62a0;
constexpr advstand::g::GogAddr kInitTerrainNames = 0x5b92a0, kTerrainNames = 0x6a5e84, kDebugLevel = 0x6989c8;
// Game object fields.
constexpr uint32_t kInfoFlags = 0x4e344, kKeymasters = 0x4e364, kObelisks = 0x4e3e9;
}  // namespace hv

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}

int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

std::string g_refText;
int g_refDraws = 0;
// setRolloverText's inlined drawRolloverText: m_advWindow->broadcastMessage(0x200, 3, 200, text) (heroWindow::
// broadcastMessage, thiscall), then the window's drawWindow (its vtable's slot 5) and the rollover widget's rectangle
// to the screen.
int __fastcall RefWindowBroadcast(void*, void*, int msg, int code, int id, int extra) {
    if (msg == 0x200 && code == 3 && id == 200) {
        const char* text = reinterpret_cast<const char*>(uintptr_t(uint32_t(extra)));
        g_refText = text ? text : "";
        ++g_refDraws;
    }
    return 0;
}
void __fastcall RefDrawWindow(void*, void*, int, int, int) {}

// quickInfo's popup: normalDialog(text, 4, x, y, ...) recorded; getQuickviewSize answers a size made from the text's
// length (both sides use the same), so the clamps of the position are met.
std::string g_quickText;
int g_quickType = 0, g_quickX = 0, g_quickY = 0, g_quickDialogs = 0;
void __fastcall RefNormalDialog(const char* text, int type, int x, int y, int, int, int, int, int, int, int, int) {
    g_quickText = text ? text : "";
    g_quickType = type;
    g_quickX = x;
    g_quickY = y;
    ++g_quickDialogs;
}
void QuickSize(const char* text, int* width, int* height) {
    const int n = int(std::strlen(text));
    *width = 64 + (n * 7) % 400;
    *height = 40 + (n * 13) % 500;
}
void __fastcall RefQuickviewSize(const char* text, int* width, int* height) { QuickSize(text, width, height); }
uint32_t g_windowVtable[16];
alignas(4) uint8_t g_rolloverWidget[0x40];

// The fake adventure window's parts setRolloverText reads.
void PrepareWindow(uint8_t* window) {
    for (uint32_t& e : g_windowVtable) e = uint32_t(uintptr_t(&RefDrawWindow));
    const uint32_t vt = uint32_t(uintptr_t(g_windowVtable));
    std::memcpy(window, &vt, 4);
    const uint32_t widget = uint32_t(uintptr_t(g_rolloverWidget));
    std::memcpy(window + 0x60, &widget, 4);
    const int16_t rect[4] = {7, 553, 592, 18};
    std::memcpy(g_rolloverWidget + 0x18, rect, 8);
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// The image's table of n strings at va against ours ("" or the first difference).
std::string CompareTable(const char* what, uint32_t va, const char* const* ours, size_t n) {
    if (!ours) return std::string(what) + ": ours missing";
    for (size_t i = 0; i < n; ++i) {
        const char* theirs = At<const char*>(va + uint32_t(4 * i));
        if (!theirs || !ours[i] || std::strcmp(theirs, ours[i]) != 0)
            return std::string(what) + "[" + std::to_string(i) + "]: '" + (theirs ? theirs : "(null)") + "' / '" +
                   (ours[i] ? ours[i] : "(null)") + "'";
    }
    return "";
}


// The out-of-range recheck's edited LOD texts (re/notes/oor-recheck-advmap.md), for one map, on both sides and put
// back on destruction: seerhut.txt's quest description (m_text3) and log format (m_text4) cells of every quest type,
// text variant and column set empty (TSeerHutTextColumn g_seerHutTextB 0x69f0e8 - the seer huts' - and
// g_seerHutTextA 0x69e728 - the quest guards' -, 0x340 per variant, 0x50 per quest type, the VC6 strings' buffer,
// length and capacity cleared as an empty cell leaves them), objnames.txt's lines 83 (a seer hut not met) and 215 (a
// quest guard) and every terrname.txt line empty. The returned strings of getQuestDescription, the guards' and huts'
// rollover / quick-info texts and quickInfo's terrain line are then empty (their c_str "" arms). oor-close-texts: every
// crbanks.txt name empty too (g_constCreatureBankTraits, *0x67029c, 0x190 per bank type, m_name's VC6 string at +0:
// buffer, length and capacity cleared): getCreatureBankHelpText's strcpy of the name takes c_str's "" arm (0x40d419).
class EditedTexts {
public:
    EditedTexts(h3::game::SeerHutTexts& ours, HoverTexts& texts) : ours_(ours), texts_(texts) {
        for (uint32_t base : {kSeer, kGuard})
            for (uint32_t v = 0; v < 3; ++v)
                for (uint32_t type = 1; type <= 9; ++type)
                    for (uint32_t k : {3u, 4u}) {
                        uint8_t* str = reinterpret_cast<uint8_t*>(uintptr_t(base + 0x340 * v + 0x50 * type + 0x10 * k));
                        Saved sv;
                        sv.at = str;
                        std::memcpy(sv.bytes, str, 16);
                        image_.push_back(sv);
                        std::memset(str + 4, 0, 12);
                    }
        for (h3::game::SeerHutColumn* col : {&ours_.seer[0], &ours_.seer[1], &ours_.seer[2], &ours_.guard[0],
                                             &ours_.guard[1], &ours_.guard[2]}) {
            columns_.push_back(*col);
            for (size_t type = 1; type <= 9; ++type) {
                (*col)[5 * type + 3].clear();
                (*col)[5 * type + 4].clear();
            }
        }
        objectNames_ = texts_.objectNames;
        names_.assign(objectNames_, objectNames_ + 232);
        names_[83] = names_[215] = "";
        texts_.objectNames = names_.data();
        terrainNames_ = texts_.terrainNames;
        terrains_.assign(terrainNames_, terrainNames_ + 10);
        for (const char*& t : terrains_) t = "";
        texts_.terrainNames = terrains_.data();
        for (uint32_t line : {83u, 215u}) Table(kObjNames, line);
        for (uint32_t line = 0; line < 10; ++line) Table(kTerrains, line);
        if (const uint32_t banks = *reinterpret_cast<const uint32_t*>(uintptr_t(kBankTraits)); banks && texts_.bankNames)
            for (size_t type = 0; type < texts_.bankNames->size(); ++type) {
                uint8_t* str = reinterpret_cast<uint8_t*>(uintptr_t(banks + 0x190 * uint32_t(type)));
                Saved sv;
                sv.at = str;
                std::memcpy(sv.bytes, str, 16);
                image_.push_back(sv);
                std::memset(str + 4, 0, 12);
            }
        bankNames_ = texts_.bankNames;
        if (bankNames_) {
            banks_.assign(bankNames_->size(), std::string());
            texts_.bankNames = &banks_;
        }
    }
    ~EditedTexts() {
        for (const Saved& sv : image_) std::memcpy(sv.at, sv.bytes, 16);
        for (const auto& [at, old] : tables_) *at = old;
        h3::game::SeerHutColumn* cols[6] = {&ours_.seer[0], &ours_.seer[1], &ours_.seer[2],
                                           &ours_.guard[0], &ours_.guard[1], &ours_.guard[2]};
        for (size_t c = 0; c < 6 && c < columns_.size(); ++c) *cols[c] = columns_[c];
        texts_.objectNames = objectNames_;
        texts_.terrainNames = terrainNames_;
        texts_.bankNames = bankNames_;
    }
    EditedTexts(const EditedTexts&) = delete;
    EditedTexts& operator=(const EditedTexts&) = delete;

private:
    static constexpr advstand::g::GogAddr kSeer = 0x69f0e8, kGuard = 0x69e728, kObjNames = 0x6a79ec, kTerrains = 0x6a5e84;
    static constexpr advstand::g::GogAddr kBankTraits = 0x67029c;  // g_constCreatureBankTraits (a pointer)
    struct Saved {
        uint8_t* at;
        uint8_t bytes[16];
    };
    void Table(uint32_t table, uint32_t line) {
        const char** at = reinterpret_cast<const char**>(uintptr_t(table + 4 * line));
        tables_.push_back({at, *at});
        *at = "";
    }
    h3::game::SeerHutTexts& ours_;
    HoverTexts& texts_;
    std::vector<Saved> image_;
    std::vector<h3::game::SeerHutColumn> columns_;
    std::vector<std::pair<const char**, const char*>> tables_;
    const char* const* objectNames_ = nullptr;
    const char* const* terrainNames_ = nullptr;
    std::vector<const char*> names_, terrains_;
    const std::vector<std::string>* bankNames_ = nullptr;
    std::vector<std::string> banks_;
};

}  // namespace

TEST(Diff_AdvMapHover) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    // The image's text tables, ours from the database's texts.
    for (uint32_t f : {hv::kInitAdvObjNames, hv::kInitResources, hv::kInitMineNames, hv::kInitTentColors,
                       hv::kInitArrayText, hv::kInitGenerators, hv::kInitExtraInfo, hv::kInitTerrainNames})
        if (ref::CallFast<uint8_t>(f) == 0) {
            test::Fail(__FILE__, __LINE__, "an image text initializer failed");
            return;
        }
    HoverTexts texts;
    if (!HoverTextsFrom(s.db.texts, texts)) {
        test::Fail(__FILE__, __LINE__, "our hover texts");
        return;
    }
    texts.creatures = &s.db.creatures;
    texts.classes = &s.db.heroClasses;
    texts.spells = &s.db.spells;
    texts.skills = &s.db.secondarySkills;
    std::vector<std::string> bankNames;
    for (const h3::game::CreatureBankSetup& b : s.db.creatureBanks) bankNames.push_back(b.name);
    texts.bankNames = &bankNames;
    // SP-F61 (ours only: the image faults in formatString on it): a guard army with creature 150 (g_creatureTypeLast,
    // the row past the 150-row table) alone or among others in the full list, alone in the total: not reproduced (the
    // total of a mixed army names "creatures", not 150: 6 of the 10); types 151, -2 and 149 keep their texts.
    {
        int undefined150 = 0, others = 0;
        for (const bool full : {false, true})
            for (const int32_t other : {-1, 5, 151, -2, 149}) {
                h3::map::Army a;
                for (int k = 0; k < 7; ++k) a.types[k] = -1, a.counts[k] = 0;
                a.types[0] = 150, a.counts[0] = 12;
                if (other != -1) a.types[3] = other, a.counts[3] = 3;
                try {
                    ArmyHelpText(texts, a, full);
                } catch (...) {
                    ++undefined150;
                }
                a.types[0] = other == -1 ? 151 : other;
                try {
                    ArmyHelpText(texts, a, full);
                    ++others;
                } catch (...) {
                }
            }
        std::printf("  SP-F61: %d of 10 guard armies with creature 150 not reproduced (6 expected), %d of 10 others described\n",
                    undefined150, others);
        CHECK_EQ(undefined150, 6);
        CHECK_EQ(others, 10);
    }
    // The quest texts as newMap's setDefaultText had them (its context is the stand's, on our game).
    h3::map::QuestTextContext questCtx;
    questCtx.texts = &s.questTexts;
    questCtx.artifacts = &s.db.artifacts;
    questCtx.creatures = &s.db.creatures;
    h3::map::NewMapGame* questGame = nullptr;
    texts.questDescription = [&](const h3::map::Quest& q) -> std::optional<std::string> {
        questCtx.heroes = questGame ? &questGame->heroes : nullptr;
        return QuestDescription(q, questCtx);
    };
    const std::vector<std::string>& seerNames = s.ls->texts.seerHut.names;
    texts.seerName = [&](const h3::map::SeerHut& hut) { return SeerName(hut, seerNames); };
    for (const std::string& d :
         {CompareTable("objnames", hv::kQuickViewText, texts.objectNames, 232),
          CompareTable("ownedBy", hv::kOwnedBy, texts.ownedBy, 8),
          CompareTable("tentColors", hv::kTentColors, texts.tentColors, 8),
          CompareTable("xtrainfo", hv::kInfoNames, texts.infoNames, 28),
          CompareTable("crgen1", hv::kGenerators1, texts.generators1, 80),
          CompareTable("crgen4", hv::kGenerators4, texts.generators4, 2),
          CompareTable("minename", hv::kMines, texts.mines, 8),
          CompareTable("armySizes", hv::kArmySizes, texts.armySizes, 27),
          CompareTable("treePrices", hv::kTreePrices, texts.treePrices, 3),
          CompareTable("townTypes", hv::kTownTypes, texts.townTypes, 10),
          CompareTable("terrainNames", hv::kTerrainNames, texts.terrainNames, 10)})
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, "text table " + d);
            return;
        }

    // The image's secondary skill names (akSSkillTraits 0x67dcf0: 0x10 per skill, the name first; the stand does not
    // load sstraits.txt): ours, for the witch huts' skill line; restored at the end.
    struct SkillNames {
        uint8_t* table = nullptr;
        std::vector<uint32_t> saved;
        ~SkillNames() {
            for (size_t k = 0; k < saved.size(); ++k) std::memcpy(table + 0x10 * k, &saved[k], 4);
        }
    } skillNames;
    skillNames.table = reinterpret_cast<uint8_t*>(uintptr_t(At<uint32_t>(advstand::g::GogAddr(0x67dcf0))));
    if (skillNames.table)
        for (size_t k = 0; k < s.db.secondarySkills.size() && k < 28; ++k) {
            uint32_t old;
            std::memcpy(&old, skillNames.table + 0x10 * k, 4);
            skillNames.saved.push_back(old);
            const uint32_t p = uint32_t(uintptr_t(s.db.secondarySkills[k].name.c_str()));
            std::memcpy(skillNames.table + 0x10 * k, &p, 4);
        }
    uistand::BytePatch drawPatch(hv::kWindowBroadcast,
                                 uistand::Jump(hv::kWindowBroadcast, reinterpret_cast<const void*>(&RefWindowBroadcast)));
    PrepareWindow(as.refAdvWindow);
    uistand::BytePatch dialogPatch(hv::kNormalDialog,
                                   uistand::Jump(hv::kNormalDialog, reinterpret_cast<const void*>(&RefNormalDialog)));
    uistand::BytePatch sizePatch(hv::kQuickviewSize,
                                 uistand::Jump(hv::kQuickviewSize, reinterpret_cast<const void*>(&RefQuickviewSize)));
    advstand::SavedGlobal savedWatch(hv::kCurWatchPlayer, 4), savedNet(hv::kNetLocalGamePos, 4),
        savedCampaign(hv::kInCampaign, 1), savedDebug(hv::kDebugLevel, 4);
    At<uint8_t>(hv::kInCampaign) = 0;
    At<int32_t>(hv::kDebugLevel) = 0;
    // The adventure window's chat line (+0x58) without the focus (+0x6d).
    alignas(4) static uint8_t chatEdit[0x80] = {};
    {
        const uint32_t p = uint32_t(uintptr_t(chatEdit));
        std::memcpy(as.refAdvWindow + 0x58, &p, 4);
    }

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    std::map<std::string, int> counts;
    std::map<int32_t, int> byType;
    int bad = 0, mapsRun = 0, texts0 = 0, refused = 0, quick = 0, quickRefused = 0;
    std::map<int32_t, int> quickByType;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) {
            ++counts["maps skipped (newMap)"];
            continue;
        }
        ++mapsRun;
        as.BindMap(game);
        questGame = &game;
        AdvMapWorld& w = as.world;
        // The out-of-range recheck (its own stream): one map in three with edited LOD texts (EditedTexts).
        std::unique_ptr<EditedTexts> edited;
        if (std::mt19937(uint32_t(mi * 2654435761u + 0x413b34u))() % 3 == 0) {
            edited = std::make_unique<EditedTexts>(s.ls->texts.seerHut, texts);
            ++counts["maps with edited LOD texts (the oor recheck)"];
        }
        std::mt19937 r(uint32_t(mi * 6151 + 29));
        std::mt19937 hideR(uint32_t(mi * 3301 + 11));
        // The lifted current hero's fields the adjuster rewrites (obscureCell / restoreCell: +0x07..+0x17) and the
        // towns' visiting heroes, the image's against ours after each of its calls.
        // Our side's lifted-hero fields before a call of ours, put back when ours refuses (the image's is not run).
        struct LiftedSnapshot {
            h3::game::HeroState hero;
            std::vector<int32_t> visitors;
        };
        auto takeLifted = [&] {
            LiftedSnapshot l;
            if (w.currentHero >= 0) l.hero = game.heroes[size_t(w.currentHero)];
            for (const h3::game::TownState& t : game.towns) l.visitors.push_back(t.visitingHero);
            return l;
        };
        auto putLifted = [&](const LiftedSnapshot& l) {
            if (w.currentHero >= 0) game.heroes[size_t(w.currentHero)] = l.hero;
            for (size_t t = 0; t < game.towns.size() && t < l.visitors.size(); ++t) game.towns[t].visitingHero = l.visitors[t];
        };
        // The position's bits 10..15 and 30..31 are undefined in the original (getLocation's type_point is a stack
        // temporary whose bit fields alone are written): compared without them, then ours takes the image's.
        auto liftedDiff = [&]() -> std::string {
            if (w.currentHero < 0) return {};
            h3::game::HeroState& h = game.heroes[size_t(w.currentHero)];
            const uint8_t* he = nmtest::HeroAt(g, w.currentHero);
            constexpr uint32_t kDefined = 0x3fff03ffu;
            if ((h3mtest::U32At(he + 0x07) & kDefined) == (h.mixedPosition & kDefined))
                h.mixedPosition = h3mtest::U32At(he + 0x07);
            if (he[0x06] != h.isVisible || h3mtest::U32At(he + 0x07) != h.mixedPosition ||
                int32_t(h3mtest::U32At(he + 0x0c)) != h.objectTypeUnder || he[0x10] != h.objectBelowFlag ||
                h3mtest::U32At(he + 0x14) != h.objectBelowSetup)
                return "the current hero's lifted-object fields: visible " + std::to_string(he[0x06]) + "/" +
                       std::to_string(h.isVisible) + " position " + std::to_string(h3mtest::U32At(he + 0x07)) + "/" +
                       std::to_string(h.mixedPosition) + " type " + std::to_string(int32_t(h3mtest::U32At(he + 0x0c))) +
                       "/" + std::to_string(h.objectTypeUnder) + " flag " + std::to_string(he[0x10]) + "/" +
                       std::to_string(h.objectBelowFlag) + " data " + std::to_string(h3mtest::U32At(he + 0x14)) + "/" +
                       std::to_string(h.objectBelowSetup);
            const uint8_t* towns = h3mtest::Ptr(g + nmtest::nm::kTowns + 4);
            for (size_t t = 0; t < game.towns.size(); ++t)
                if (int32_t(h3mtest::U32At(towns + t * h3::game::kTownStateSize + 0x10)) != game.towns[t].visitingHero)
                    return "town " + std::to_string(t) + "'s visiting hero";
            return {};
        };
        {
            // The players that visited each object whose cell keeps them (ExtraInfoUnion::playerKnowsCell, bits 5..12
            // of the setup word: the creature banks, the shrines, the windmills, the pyramids...): a new map has none,
            // a game in progress any; both sides alike.
            static const int32_t kKnownTypes[] = {16, 24, 25, 30, 63, 84, 85, 88, 89, 90, 102, 105, 108, 109, 112, 113};
            uint8_t* cells = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(s.ls->fm + 0xd0)));
            std::vector<h3::map::MapCell>& ours = game.map.map.body.cells;
            for (size_t ci = 0; ci < ours.size(); ++ci) {
                if (std::find(std::begin(kKnownTypes), std::end(kKnownTypes), ours[ci].objectType) == std::end(kKnownTypes))
                    continue;
                const uint32_t bits = r() % 3 == 0 ? 0u : r() % 3 == 0 ? 0xffu : uint32_t(r() & 0xff);
                ours[ci].setup = (ours[ci].setup & ~(0xffu << 5)) | bits << 5;
                // The creature banks' looted flag (bit 25): a bank fought and emptied.
                static const int32_t kBanks[] = {16, 24, 25, 84, 85};
                if (std::find(std::begin(kBanks), std::end(kBanks), ours[ci].objectType) != std::end(kBanks) && r() % 4 == 0)
                    ours[ci].setup |= 0x2000000u;
                std::memcpy(cells + ci * h3::map::kCellSize, &ours[ci].setup, 4);
            }
            // uitest8, its own stream: the corpses', lean-tos', magic springs' and mystical gardens' state bits
            // (5..12 above their item id: emptied / full) of a game in progress, with the players' visit flags below.
            std::mt19937 rs(uint32_t(mi * 2654435761u + 8u));
            for (size_t ci = 0; ci < ours.size(); ++ci) {
                const int32_t t = ours[ci].objectType;
                if (t != 22 && t != 39 && t != 48 && t != 55) continue;
                const uint32_t bits = rs() % 3 == 0 ? 0u : uint32_t(rs() & 0xff);
                ours[ci].setup = (ours[ci].setup & ~(0xffu << 5)) | bits << 5;
                std::memcpy(cells + ci * h3::map::kCellSize, &ours[ci].setup, 4);
            }
            // uitest13, its own stream: the water wheels' gold (bits 0..4, 500 per unit) of a game in progress - 0 once
            // a hero took it this week (setWaterWheelHelpText's "visited" arm, 0x40cea5 / quickInfo 0x4157e4).
            std::mt19937 rw(uint32_t(mi * 40503u + 13u));
            for (size_t ci = 0; ci < ours.size(); ++ci) {
                if (ours[ci].objectType != 109 || rw() % 2) continue;
                ours[ci].setup = (ours[ci].setup & ~0x1fu) | uint32_t(rw() % 3);
                std::memcpy(cells + ci * h3::map::kCellSize, &ours[ci].setup, 4);
            }
            // uitest13, its own stream: a monster's subtype outside 0..150 on a quarter of the monster triggers (a
            // hacked map or save): the hover names it through getArmyName's "" arm (0x40c36e).
            std::mt19937 rm(uint32_t(mi * 69069u + 54u));
            for (size_t ci = 0; ci < ours.size(); ++ci) {
                if (ours[ci].objectType != 54 || !(ours[ci].flags & 0x1000) || rm() % 4) continue;
                ours[ci].objectSubtype = int16_t(rm() % 2 ? Between(rm, 151, 32767) : -Between(rm, 1, 32768));
                std::memcpy(cells + ci * h3::map::kCellSize + 0x22, &ours[ci].objectSubtype, 2);
            }
            // uitest13, its own stream: a third of the creature banks get crafted guards (a hacked save): seven stacks
            // of seven creatures (getArmyHelpText's full list to its end, 0x40ad77), or a guard type outside 0..150
            // alone or among others (getArmyName's "" in the full list 0x40ad4f and the single-stack text 0x40adb4).
            std::vector<h3::map::CreatureBank>& banks = game.lists.creatureBanks;
            uint8_t* imageBanks = const_cast<uint8_t*>(h3mtest::Ptr(g + 0x4e3d8 + 4));
            std::mt19937 rb(uint32_t(mi * 2246822519u + 16u));
            for (size_t bi = 0; imageBanks && bi < banks.size(); ++bi) {
                if (rb() % 3) continue;
                h3::map::Army& a = banks[bi].guards;
                const int mode = int(rb() % 3);
                for (int k = 0; k < 7; ++k) a.types[k] = -1, a.counts[k] = 0;
                const auto odd = [&] { return rb() % 2 ? Between(rb, 151, 30000) : -Between(rb, 2, 30000); };
                if (mode == 0) {
                    const int first = int(rb() % 130);
                    for (int k = 0; k < 7; ++k) a.types[k] = first + 2 * k, a.counts[k] = Between(rb, 1, 60);
                } else if (mode == 1) {
                    const int k = int(rb() % 7);
                    a.types[k] = odd(), a.counts[k] = Between(rb, 1, 400);
                } else {
                    for (int k = 0; k < 7; ++k)
                        if (rb() % 2) a.types[k] = rb() % 3 ? int32_t(rb() % 140) : odd(), a.counts[k] = Between(rb, 1, 90);
                }
                std::memcpy(imageBanks + 0x6c * bi, a.types, sizeof a.types);
                std::memcpy(imageBanks + 0x6c * bi + 0x1c, a.counts, sizeof a.counts);
            }
        }
        // uitest14, its own stream: a sixth of the towns with a name never allocated (a map's custom town name of
        // length 0: the VC6 string's null buffer, setRolloverText's "" for it, 0x40ca53); put back after the map.
        struct EmptiedName {
            size_t town;
            uint8_t image[16];
            std::string ours;
        };
        std::vector<EmptiedName> emptiedNames;
        {
            uint8_t* imageTowns = const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4));
            std::mt19937 rn(uint32_t(mi * 362437u + 14u));
            for (size_t t = 0; imageTowns && t < game.towns.size(); ++t) {
                if (rn() % 6) continue;
                EmptiedName e;
                e.town = t;
                std::memcpy(e.image, imageTowns + t * h3::game::kTownStateSize + 0xc4, 16);
                e.ours = game.towns[t].name;
                emptiedNames.push_back(e);
                std::memset(imageTowns + t * h3::game::kTownStateSize + 0xc8, 0, 12);  // buffer, length, capacity
                game.towns[t].name.clear();
            }
        }
        {
            // uitest14 (a stream of its own): half the map's monster quests (type 4) are a hacked save's, their monster
            // outside 0..150 (-2.. or 151..): type_monster_quest::getQuestDescription's getArmyName "" arm (0x56eb63)
            // in the seer huts' and quest guards' hovers and log lines; nothing reads the creature table for it.
            h3::map::MapObjects& o = game.map.map.objects;
            const uint8_t* fm = s.ls->fm;
            const uint32_t* quests = reinterpret_cast<const uint32_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(fm + 0xB4)));
            const size_t questCount =
                size_t(*reinterpret_cast<const int32_t*>(fm + 0xB8) - *reinterpret_cast<const int32_t*>(fm + 0xB4)) / 4;
            std::mt19937 rq(uint32_t(mi * 2654435761u + 0x56eb63u));
            for (size_t i = 0; quests && i < o.quests.size() && i < questCount; ++i) {
                h3::map::Quest& q = o.quests[i];
                if (q.type != 4 || rq() % 2) continue;
                q.monster = rq() % 2 ? Between(rq, 151, 30000) : -Between(rq, 2, 30000);
                std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(quests[i])) + 0x48, &q.monster, 4);
                ++counts["monster quests of a creature past the table (uitest14)"];
            }
        }
        {
            // The players that met each seer hut and quest guard (NewfullMap +0x60 / +0x70: 0x13 / 5 bytes, +4).
            h3::map::MapObjects& o = game.map.map.objects;
            const uint8_t* fm = s.ls->fm;
            uint8_t* huts = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(fm + 0x64)));
            uint8_t* guards = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(fm + 0x74)));
            for (size_t i = 0; i < o.seerHuts.size(); ++i) huts[i * 0x13 + 4] = o.seerHuts[i].visited = uint8_t(r());
            for (size_t i = 0; i < o.questGuards.size(); ++i) guards[i * 5 + 4] = o.questGuards[i].visited = uint8_t(r());
            // The quest log's lines: TSeerHut::getSeerLogText 0x574070 / TQuestGuard::getQuestLogText 0x572d60 of the
            // image (thiscall, the std::string returned through the hidden pointer) against ours.
            questCtx.heroes = &game.heroes;
            auto logOf = [&](uint32_t fn, uint8_t* object, std::string& out) {
                alignas(4) uint8_t ret[16] = {};
                if (!Guarded([&] { ref::CallThis<void*>(fn, static_cast<void*>(object), static_cast<void*>(ret)); })) return false;
                const char* p = *reinterpret_cast<const char* const*>(ret + 4);
                const uint32_t n = *reinterpret_cast<const uint32_t*>(ret + 8);
                out = p ? std::string(p, n) : std::string();
                return true;
            };
            for (size_t i = 0; i < o.seerHuts.size(); ++i) {
                const h3::map::SeerHut& hut = o.seerHuts[i];
                if (hut.quest < 0 || !*reinterpret_cast<const uint32_t*>(huts + i * 0x13)) continue;
                const std::optional<std::string> seer = SeerName(hut, seerNames);
                const std::optional<std::string> ours =
                    seer ? QuestLogText(o.quests[size_t(hut.quest)], questCtx, &*seer) : std::nullopt;
                std::string theirs;
                if (!ours) {
                    ++counts["quest log not reproduced"];
                } else if (!logOf(uint32_t(advstand::g::GogAddr(0x574070)), huts + i * 0x13, theirs) || theirs != *ours) {
                    fail(name + " seer hut " + std::to_string(i) + " log: '" + theirs + "' / '" + *ours + "'");
                } else {
                    ++counts["quest log lines alike"];
                }
            }
            for (size_t i = 0; i < o.questGuards.size(); ++i) {
                const h3::map::QuestGuard& guard = o.questGuards[i];
                if (guard.quest < 0 || !*reinterpret_cast<const uint32_t*>(guards + i * 5)) continue;
                const std::optional<std::string> ours = QuestLogText(o.quests[size_t(guard.quest)], questCtx, nullptr);
                std::string theirs;
                if (!ours) {
                    ++counts["quest log not reproduced"];
                } else if (!logOf(uint32_t(advstand::g::GogAddr(0x572d60)), guards + i * 5, theirs) || theirs != *ours) {
                    fail(name + " quest guard " + std::to_string(i) + " log: '" + theirs + "' / '" + *ours + "'");
                } else {
                    ++counts["quest log lines alike"];
                }
            }
        }
        const h3::map::MapBody& body = game.map.map.body;
        uint8_t* imageCells = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(s.ls->fm + 0xd0)));
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);
        HoverWorld hw;
        hw.texts = &texts;
        hw.artifacts = &s.db.artifacts;  // (read with HD.TE's names of the artifacts only)
        const size_t step = test::Full() ? 1 : 3;
        for (size_t ci = size_t(r() % step); ci < body.cells.size() && bad < 10; ci += step) {
            if (ci % 61 == 0 || ci < step) {
                // A new configuration: the local player, its current hero, the watch player, the visit state.
                const int p = Between(r, 0, 7);
                w.localPlayer = p;
                int32_t hero = -1;
                if (!mapHeroes.empty() && r() % 4 != 0) hero = mapHeroes[r() % mapHeroes.size()];
                w.currentHero = w.localHero = hero;
                w.currentPlayer = p;
                uint8_t* player = nmtest::PlayerAt(g, p);
                nmtest::Put32(player + 4, uint32_t(hero));
                game.players[size_t(p)].currentHero = hero;
                At<int32_t>(advstand::g::kLocalGamePos) = p;
                At<int32_t>(advstand::g::kNetProtocol) = 0;
                At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
                hw.curWatchPlayer = Between(r, -1, 7);
                hw.netLocalGamePos = r() % 8 == 0 ? -1 : Between(r, 0, 7);  // -1: no seat (the guarded reads)
                At<int32_t>(hv::kCurWatchPlayer) = hw.curWatchPlayer;
                hdopt::HdPlusWatch();
                At<int32_t>(hv::kNetLocalGamePos) = hw.netLocalGamePos;
                h3::adv::VisitState& v = game.visits;
                for (size_t i = 0; i < v.infoFlags.size(); ++i) g[hv::kInfoFlags + i] = v.infoFlags[i] = uint8_t(r());
                for (size_t i = 0; i < v.keymasters.size(); ++i) g[hv::kKeymasters + i] = v.keymasters[i] = uint8_t(r());
                for (size_t i = 0; i < v.obelisks.size(); ++i) g[hv::kObelisks + i] = v.obelisks[i] = uint8_t(r());
                if (h3::mod::HdMapRules()) {  // HD+'s marks of the universities, a stream of their own
                    std::mt19937 rm(uint32_t(mi * 104729 + ci));
                    v.universities.assign(rm() % 40, 0);
                    for (uint8_t& b : v.universities) b = uint8_t(rm());
#ifdef H3_HD_STAND
                    hdmarks::Give(v.universities);
#endif
                }
                for (int q = 0; q < 8; ++q) {
                    h3::adv::VisitState::Player& vp = v.players[size_t(q)];
                    vp.gardens = r();
                    vp.springs = r();
                    vp.corpses = r();
                    vp.leanTos = r();
                    uint8_t* pq = nmtest::PlayerAt(g, q);
                    nmtest::Put32(pq + 0xb8, vp.gardens);
                    nmtest::Put32(pq + 0xbc, vp.springs);
                    nmtest::Put32(pq + 0xc0, vp.corpses);
                    nmtest::Put32(pq + 0xc4, vp.leanTos);
                }
                if (hero >= 0) {
                    h3::game::HeroState& h = game.heroes[size_t(hero)];
                    uint8_t* he = nmtest::HeroAt(g, hero);
                    for (int k = 0; k < 10; ++k) {
                        h.visitedObjects[k] = r();
                        nmtest::Put32(he + 0x57 + 4 * k, h.visitedObjects[k]);
                    }
                    h.flags = (h.flags & 0x40000u) | (r() & ~0x40000u & ~0x1000000u);
                    nmtest::Put32(he + 0x105, h.flags);
                    // uitest8: the current hero lifted off the map (m_valid 0, as during its move) on a quarter of
                    // the configurations: type_cell_adjuster's mobile-hero arm at the view cell (9, 8).
                    if (hideR() % 4 == 0) he[0x06] = h.isVisible = 0;
                }
                as.WriteWorld(w);
            }
            const h3::map::MapCell& cell = body.cells[ci];
            const h3::ui::ScreenLayout& lay = w.layout;
            const int rx = r() % 8 == 0 ? lay.viewCX : Between(r, -1, lay.viewW);
            const int ry = r() % 8 == 0 ? lay.viewCY : Between(r, -1, lay.viewH);
            {
                // quickInfo of the same cell through the view: the origin put so that (rx, ry) is the cell; every
                // 16th case shifted off the map (the border's text).
                const int size = body.size;
                const int cx = int(ci % size_t(size)), cy = int(ci / size_t(size) % size_t(size));
                const int cz = int(ci / (size_t(size) * size_t(size)));
                int ox = cx - rx, oy = cy - ry;
                // (Not with HD.TE: its handler reads the cell before anything asks whether there is one.)
                if (r() % 16 == 0 && !lay.hd) (r() % 2 ? ox : oy) += r() % 2 ? size : -size;
                nmtest::Put32(s.adv.data() + 0xe4, (uint32_t(ox) & 0x3ff) | (uint32_t(oy) & 0x3ff) << 16 |
                                                       (uint32_t(cz) & 0xf) << 26);
                const LiftedSnapshot before = takeLifted();
                const std::optional<std::string> q = QuickInfoText(w, hw, Point::Make(ox, oy, cz), rx, ry, cz);
                // HD.TE shows an artifact in a window of its own (HdPicture_MapArtifact).
                const bool hdArtifact = lay.hd && cell.objectType == int32_t(h3::content::ObjectType::Artifact);
                if (!q || hdArtifact) {
                    putLifted(before);  // the image's quickInfo is not run
                    ++quickRefused;
                } else {
                    g_quickDialogs = 0;
                    if (!Guarded([&] {
                            ref::CallThis<void>(hv::kQuickInfo, static_cast<void*>(s.adv.data()), rx, ry, cz);
                        })) {
                        fail(name + " cell " + std::to_string(ci) + ": the image's quickInfo faulted");
                        continue;
                    }
                    if (const std::string d = liftedDiff(); !d.empty())
                        fail(name + " cell " + std::to_string(ci) + " quickInfo: " + d);
                    int qw = 0, qh = 0, qx = 0, qy = 0;
                    QuickSize(q->c_str(), &qw, &qh);
                    QuickInfoPosition(rx, ry, qw, qh, qx, qy);
                    ++quick;
                    ++quickByType[cell.objectType];
                    if (g_quickDialogs != 1 || g_quickText != *q || g_quickType != 4 || g_quickX != qx || g_quickY != qy)
                        fail(name + " cell " + std::to_string(ci) + " quickInfo (type " + std::to_string(cell.objectType) +
                             ", view " + std::to_string(rx) + ", " + std::to_string(ry) + "): '" + g_quickText + "' " +
                             std::to_string(g_quickX) + "," + std::to_string(g_quickY) + " / '" + *q + "' " +
                             std::to_string(qx) + "," + std::to_string(qy));
                }
            }

            const LiftedSnapshot before = takeLifted();
            const std::optional<std::string> ours = RolloverText(w, hw, cell, rx, ry);
            if (!ours) {
                putLifted(before);  // the image's setRolloverText is not run
                ++refused;
                ++counts["not reproduced: type " + std::to_string(cell.objectType)];
                continue;
            }
            g_refText.clear();
            g_refDraws = 0;
            void* refCell = imageCells + ci * h3::map::kCellSize;
            if (!Guarded([&] {
                    ref::CallThis<void>(hv::kSetRollover, static_cast<void*>(s.adv.data()), refCell, rx, ry);
                })) {
                fail(name + " cell " + std::to_string(ci) + ": the image's setRolloverText faulted");
                continue;
            }
            ++texts0;
            ++byType[cell.objectType];
            if (const std::string d = liftedDiff(); !d.empty()) fail(name + " cell " + std::to_string(ci) + ": " + d);
            if (g_refDraws != 1 || g_refText != *ours)
                fail(name + " cell " + std::to_string(ci) + " (type " + std::to_string(cell.objectType) + ", view " +
                     std::to_string(rx) + ", " + std::to_string(ry) + "): '" + g_refText + "' / '" + *ours + "'");
        }
        // uitest13, its own stream: a boat standing on another cell's trigger (the trigger cell of a multi-cell object
        // made a boat's cell, the boat obscuring it): type_cell_adjuster::getTriggerCell's boat arm (0x40b0b1) lifts
        // the boat off for the hover / quick view and the adjuster's restore puts it back (setRolloverText 0x40d159 /
        // 0x40d166, quickInfo 0x415a85 / 0x415a92). A boat lands on a land object's cell in a hacked map or save
        // only; both sides alike, put back after the case.
        std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
        // A map without boats gets one for these cases on both sides (the image's vector<boat> given a block of the
        // image's heap, taken back after them).
        const bool madeBoat = boats.empty();
        uint32_t savedBoatVector[3] = {};
        std::memcpy(savedBoatVector, g + 0x4e3b8 + 4, sizeof savedBoatVector);
        if (madeBoat) {
            h3::map::Boat nb;
            nb.hero = -1;
            nb.unknown1b = 2;
            boats.push_back(nb);
            uint8_t* block = ref::CallCdecl<uint8_t*>(uint32_t(advstand::g::GogAddr(0x616ed2)), 0x28u);
            std::memset(block, 0, 0x28);
            std::memset(block, 0xff, 6);
            block[0x1b] = 2;
            nmtest::Put32(block + 0x20, 0xffffffffu);
            const uint32_t vec[3] = {uint32_t(uintptr_t(block)), uint32_t(uintptr_t(block + 0x28)),
                                     uint32_t(uintptr_t(block + 0x28))};
            std::memcpy(g + 0x4e3b8 + 4, vec, sizeof vec);
        }
        uint8_t* imageBoats = const_cast<uint8_t*>(h3mtest::Ptr(g + 0x4e3b8 + 4));
        std::mt19937 boatR(uint32_t(mi * 92821u + 13u));
        for (int bc = 0, tries = 0; !boats.empty() && imageBoats && bc < 4 && tries < 4000 && bad < 10; ++tries) {
            const size_t ci = boatR() % body.cells.size();
            std::vector<h3::map::MapCell>& cellsW = game.map.map.body.cells;
            const h3::map::MapCell& cell = cellsW[ci];
            const h3::map::MapCell* trig = TriggerCell(w, cell);
            if (!trig || trig == &cell || trig->objectType == 8 || trig->objectType == 34 ||
                cell.objectType == 8)  // (the trigger made a boat cell differs from the cell then)
                continue;
            ++bc;
            const size_t ti = size_t(trig - cellsW.data());
            h3::map::MapCell& t = cellsW[ti];
            const int size = body.size;
            const int tx = int(ti % size_t(size)), ty = int(ti / size_t(size) % size_t(size));
            const int tz = int(ti / (size_t(size) * size_t(size)));
            const size_t id = boatR() % boats.size();
            const h3::map::Boat savedBoat = boats[id];
            const h3::map::MapCell savedT = t;
            uint8_t savedImageBoat[0x28], savedImageT[h3::map::kCellSize];
            uint8_t* ib = imageBoats + 0x28 * id;
            uint8_t* it = imageCells + ti * h3::map::kCellSize;
            std::memcpy(savedImageBoat, ib, sizeof savedImageBoat);
            std::memcpy(savedImageT, it, sizeof savedImageT);
            h3::map::Boat& b = boats[id];
            b.x = b.px = uint16_t(tx);
            b.y = b.py = uint16_t(ty);
            b.z = uint16_t(tz);
            b.pz = uint8_t(tz);
            b.obscuring = 1;
            b.active = 1;
            b.index = uint8_t(id);
            b.cellObjectType = t.objectType;
            b.cellEntrance = (t.flags & 0x1000) != 0;
            b.cellSetup = t.setup;
            const uint32_t pos = (uint32_t(tx) & 0x3ff) | (uint32_t(ty) & 0x3ff) << 16 | (uint32_t(tz) & 0xf) << 26;
            std::memcpy(ib + 0, &b.x, 2);
            std::memcpy(ib + 2, &b.y, 2);
            std::memcpy(ib + 4, &b.z, 2);
            ib[0x06] = 1;
            nmtest::Put32(ib + 0x07, (h3mtest::U32At(ib + 0x07) & ~0x3fff03ffu) | pos);
            nmtest::Put32(ib + 0x0c, uint32_t(b.cellObjectType));
            ib[0x10] = b.cellEntrance;
            nmtest::Put32(ib + 0x14, b.cellSetup);
            ib[0x18] = 1;
            ib[0x19] = b.index;
            t.objectType = 8;
            t.setup = uint32_t(id);
            nmtest::Put32(it + 0x1e, 8);
            nmtest::Put32(it + 0x00, uint32_t(id));
            {  // uitest14: NewmapCell::getMapExtraInfo GOG 0x4fcc30 of the boat's cell: the boat's saved setup (0x4fcc65)
                uint32_t extra = 0;
                const uint32_t theirs = ref::CallThis<uint32_t>(uint32_t(advstand::g::GogAddr(0x4fcc30)), static_cast<void*>(it));
                if (!CellMapExtraInfo(w, t, extra) || extra != theirs)
                    fail(name + " boat cell " + std::to_string(ti) + ": getMapExtraInfo " + std::to_string(theirs) + " / " +
                         std::to_string(extra));
                ++counts["boat cells' extra info"];
            }
            const int rx = Between(boatR, 0, w.layout.viewW - 1), ry = Between(boatR, 0, w.layout.viewH - 1);
            const int cx = int(ci % size_t(size)), cy = int(ci / size_t(size) % size_t(size));
            const int cz = int(ci / (size_t(size) * size_t(size)));
            const int ox = cx - rx, oy = cy - ry;
            nmtest::Put32(s.adv.data() + 0xe4,
                          (uint32_t(ox) & 0x3ff) | (uint32_t(oy) & 0x3ff) << 16 | (uint32_t(cz) & 0xf) << 26);
            const std::optional<std::string> q = QuickInfoText(w, hw, Point::Make(ox, oy, cz), rx, ry, cz);
            if (!q) {
                ++counts["lifted boat: quickInfo not reproduced"];
            } else {
                g_quickDialogs = 0;
                if (!Guarded([&] { ref::CallThis<void>(hv::kQuickInfo, static_cast<void*>(s.adv.data()), rx, ry, cz); }))
                    fail(name + " lifted boat cell " + std::to_string(ci) + ": the image's quickInfo faulted");
                else if (g_quickDialogs != 1 || g_quickText != *q)
                    fail(name + " lifted boat cell " + std::to_string(ci) + " quickInfo: '" + g_quickText + "' / '" + *q + "'");
                else
                    ++counts["lifted boat: quickInfo alike"];
            }
            const std::optional<std::string> ours = RolloverText(w, hw, cell, rx, ry);
            if (!ours) {
                ++counts["lifted boat: hover not reproduced"];
            } else {
                g_refText.clear();
                g_refDraws = 0;
                void* refCell = imageCells + ci * h3::map::kCellSize;
                if (!Guarded([&] { ref::CallThis<void>(hv::kSetRollover, static_cast<void*>(s.adv.data()), refCell, rx, ry); }))
                    fail(name + " lifted boat cell " + std::to_string(ci) + ": the image's setRolloverText faulted");
                else if (g_refDraws != 1 || g_refText != *ours)
                    fail(name + " lifted boat cell " + std::to_string(ci) + ": '" + g_refText + "' / '" + *ours + "'");
                else
                    ++counts["lifted boat: hover alike"];
            }
            boats[id] = savedBoat;
            t = savedT;
            std::memcpy(ib, savedImageBoat, sizeof savedImageBoat);
            std::memcpy(it, savedImageT, sizeof savedImageT);
        }
        if (!emptiedNames.empty()) {
            uint8_t* imageTowns = const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4));
            for (const EmptiedName& e : emptiedNames) {
                std::memcpy(imageTowns + e.town * h3::game::kTownStateSize + 0xc4, e.image, 16);
                game.towns[e.town].name = e.ours;
            }
            counts["towns with a null name"] += int(emptiedNames.size());
        }
        if (madeBoat) {
            boats.clear();
            ref::CallCdecl<void>(uint32_t(advstand::g::GogAddr(0x60ab30)), static_cast<void*>(imageBoats));  // operator delete
            std::memcpy(g + 0x4e3b8 + 4, savedBoatVector, sizeof savedBoatVector);
        }
        // uitest14: NewmapCell::getTriggerCell GOG 0x4fcaa0 over the map's cells with the object list never allocated
        // (a hacked map whose cells name objects but which holds none: the list's size() of NULL, 0x4fcaf7), against
        // TriggerCell with ours emptied; the image's list and ours put back after it.
        {
            std::vector<h3::map::MapObject>& objs = game.map.map.objects.objects;
            uint32_t savedObjVector[3];
            std::memcpy(savedObjVector, g + 0x1fb84, sizeof savedObjVector);
            std::vector<h3::map::MapObject> keptObjs;
            keptObjs.swap(objs);
            std::memset(g + 0x1fb84, 0, sizeof savedObjVector);
            const std::vector<h3::map::MapCell>& cellsR = game.map.map.body.cells;
            int asked = 0;
            for (size_t ci = 0; ci < cellsR.size() && asked < 40 && bad < 10; ci += 1 + ci % 7) {
                const h3::map::MapCell& cell = cellsR[ci];
                if (cell.objectType == 0 && ci % 5) continue;
                ++asked;
                uint8_t* refCell = imageCells + ci * h3::map::kCellSize;
                const uint8_t* r = ref::CallThis<uint8_t*>(uint32_t(advstand::g::GogAddr(0x4fcaa0)), static_cast<void*>(refCell));
                const h3::map::MapCell* m = TriggerCell(w, cell);
                const long long ri = r ? (long long)((r - imageCells) / h3::map::kCellSize) : -1;
                const long long mi2 = m ? (long long)(m - cellsR.data()) : -1;
                if (ri != mi2)
                    fail(name + " cell " + std::to_string(ci) + " (type " + std::to_string(cell.objectType) +
                         ") trigger without objects: " + std::to_string(ri) + " / " + std::to_string(mi2));
            }
            counts["trigger cells without objects"] += asked;
            keptObjs.swap(objs);
            std::memcpy(g + 0x1fb84, savedObjVector, sizeof savedObjVector);
        }
    }
    std::printf("  advmap hover: %d maps, %d texts, %d not reproduced, %zu object types\n", mapsRun, texts0, refused,
                byType.size());
    std::printf("  quickInfo: %d texts, %d not reproduced, %zu object types\n", quick, quickRefused, quickByType.size());
    for (const auto& [why, n] : counts) std::printf("    %s: %d\n", why.c_str(), n);
    CHECK(mapsRun > 0);
    CHECK(texts0 > 0);
    CHECK(quick > 0);
}

namespace {

namespace hp {  // GOG addresses
constexpr advstand::g::GogAddr kProcessHover = 0x40e360, kWaitingHover = 0x40deb0;
constexpr advstand::g::GogAddr kSetPointer = 0x50cca0, kMouseCoords = 0x50d500, kSeedTo = 0x4194a0, kWindowHover = 0x403010;
constexpr advstand::g::GogAddr kSearchArray = 0x699284, kMouseManager = 0x699260, kCurPlayerBit = 0x69ccc4;
constexpr size_t kPathRecord = 0x1e;
}  // namespace hp

std::vector<int> g_refPointers;
int g_refSeeds = 0, g_refWindowHovers = 0;
int g_mouseX = 0, g_mouseY = 0;
alignas(4) uint8_t g_mouse[0x80];
alignas(4) uint8_t g_search[0x70];
uint32_t g_resultSlots[4];

void __fastcall RefSetPointer(void* mm, void*, int frame, int) {
    g_refPointers.push_back(frame);
    std::memcpy(static_cast<uint8_t*>(mm) + 0x50, &frame, 4);
}
void __fastcall RefMouseCoords(void*, void*, int* x, int* y) {
    *x = g_mouseX;
    *y = g_mouseY;
}
void __fastcall RefSeedTo(void*, void*, uint32_t) { ++g_refSeeds; }
void __fastcall RefWindowHover(void*, void*, int, int) { ++g_refWindowHovers; }

uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

}  // namespace

TEST(Diff_AdvMapPointer) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = h3mtest::MapFiles(gameDir);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    for (uint32_t f : {hv::kInitAdvObjNames, hv::kInitResources, hv::kInitMineNames, hv::kInitTentColors,
                       hv::kInitArrayText, hv::kInitGenerators, hv::kInitExtraInfo})
        if (ref::CallFast<uint8_t>(f) == 0) {
            test::Fail(__FILE__, __LINE__, "an image text initializer failed");
            return;
        }
    HoverTexts texts;
    if (!HoverTextsFrom(s.db.texts, texts)) {
        test::Fail(__FILE__, __LINE__, "our hover texts");
        return;
    }
    texts.creatures = &s.db.creatures;
    texts.classes = &s.db.heroClasses;
    texts.spells = &s.db.spells;
    texts.skills = &s.db.secondarySkills;
    std::vector<std::string> bankNames;
    for (const h3::game::CreatureBankSetup& b : s.db.creatureBanks) bankNames.push_back(b.name);
    texts.bankNames = &bankNames;

    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, const void* to) {
        patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, to)));
    };
    jump(hv::kWindowBroadcast, reinterpret_cast<const void*>(&RefWindowBroadcast));
    PrepareWindow(as.refAdvWindow);
    jump(hp::kSetPointer, reinterpret_cast<const void*>(&RefSetPointer));
    jump(hp::kMouseCoords, reinterpret_cast<const void*>(&RefMouseCoords));
    jump(hp::kSeedTo, reinterpret_cast<const void*>(&RefSeedTo));
    jump(hp::kWindowHover, reinterpret_cast<const void*>(&RefWindowHover));
    if (ref::CurrentBuild() == ref::Build::Eng) {
        // HD's two handlers of the window's own hover (compared by HdAdv_Texts and HdAdv_PanelAndLists) stay out.
        constexpr uint32_t kHoverCall = 0x40eb47, kWaitingHoverCall = 0x40e1cc;
        for (uint32_t at : {kHoverCall, kWaitingHoverCall}) {
            auto call = uistand::Jump(at, reinterpret_cast<const void*>(&RefWindowHover));
            call[0] = 0xe8;
            patches.push_back(std::make_unique<uistand::BytePatch>(at, call));
        }
    }
    std::vector<std::unique_ptr<advstand::SavedGlobal>> saved;
    for (uint32_t a : {hv::kCurWatchPlayer, hv::kNetLocalGamePos, hp::kSearchArray, hp::kMouseManager})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 4));
    saved.push_back(std::make_unique<advstand::SavedGlobal>(hv::kInCampaign, 1));
    saved.push_back(std::make_unique<advstand::SavedGlobal>(hp::kCurPlayerBit, 1));
    At<uint8_t>(hv::kInCampaign) = 0;
    // The stand-in search and mouse only while the cases run: newMap uses the image's searchArray.
    const uint32_t imageSearch = At<uint32_t>(hp::kSearchArray), imageMouse = At<uint32_t>(hp::kMouseManager);
    alignas(4) static uint8_t chatEdit[0x80] = {};
    alignas(4) static uint8_t mapWidget[0x40] = {};
    const h3::ui::ScreenLayout& lay = as.world.layout;
    {
        const uint32_t p = uint32_t(uintptr_t(chatEdit));
        std::memcpy(as.refAdvWindow + 0x58, &p, 4);
        const uint32_t m = uint32_t(uintptr_t(mapWidget));
        std::memcpy(as.refAdvWindow + 0x50, &m, 4);
        const int16_t rect[4] = {8, 8, int16_t(592 + lay.dx), int16_t(576 + lay.dy)};
        std::memcpy(mapWidget + 0x18, rect, 8);
    }
    HoverControl hc;
    hc.mapRect = {8, 8, 592 + lay.dx, 576 + lay.dy};
    hc.objectTypes = &s.db.objectTypes;

    uint8_t* g = s.ls->g;
    h3::map::NewMapGame game;
    std::map<std::string, int> counts;
    int bad = 0, mapsRun = 0, hovers = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        At<uint32_t>(hp::kSearchArray) = imageSearch;
        At<uint32_t>(hp::kMouseManager) = imageMouse;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) {
            ++counts["maps skipped (newMap)"];
            continue;
        }
        ++mapsRun;
        At<uint32_t>(hp::kSearchArray) = uint32_t(uintptr_t(g_search));
        At<uint32_t>(hp::kMouseManager) = uint32_t(uintptr_t(g_mouse));
        as.BindMap(game);
        AdvMapWorld& w = as.world;
        const int levels = game.map.map.body.underground ? 2 : 1;
        std::mt19937 r(uint32_t(mi * 7717 + 5));
        {  // L2B-B01: town::hasGarrison GOG 0x5bdfe0 (processHover's town arm) against TownHasGarrison, with crafted
           // garrison heroes, visiting heroes and slots on both sides; put back after each case.
            uint8_t* imageTowns = const_cast<uint8_t*>(h3mtest::Ptr(g + nmtest::nm::kTowns + 4));
            std::mt19937 gr(uint32_t(mi * 6151 + 3));
            const size_t heroCount = game.heroes.size();
            for (size_t t = 0; t < game.towns.size() && heroCount > 0 && bad < 10; ++t) {
                h3::game::TownState& town = game.towns[t];
                uint8_t* it = imageTowns + t * h3::game::kTownStateSize;
                const h3::game::TownState savedTown = town;
                std::vector<uint8_t> savedImage(it, it + h3::game::kTownStateSize);
                for (int k = 0; k < 6 && bad < 10; ++k) {
                    const int32_t gh = gr() % 3 ? int32_t(gr() % heroCount) : -1;
                    town.garrisonHero = gh;
                    town.visitingHero = gr() % 4 == 0 ? int32_t(gr() % heroCount) : -1;
                    for (int32_t& type : town.garrisonTypes) type = gr() % 3 == 0 ? int32_t(gr() % 150) : -1;
                    nmtest::Put32(it + 0x0c, uint32_t(town.garrisonHero));
                    nmtest::Put32(it + 0x10, uint32_t(town.visitingHero));
                    std::memcpy(it + 0xe0, town.garrisonTypes, sizeof town.garrisonTypes);
                    int32_t savedArmy[h3::game::kArmySlotCount] = {};
                    uint8_t savedImageArmy[sizeof savedArmy] = {};
                    if (gh >= 0) {
                        h3::game::HeroState& h = game.heroes[size_t(gh)];
                        std::memcpy(savedArmy, h.armyTypes, sizeof savedArmy);
                        std::memcpy(savedImageArmy, nmtest::HeroAt(g, gh) + 0x91, sizeof savedImageArmy);
                        const bool empty = gr() % 2 != 0;
                        for (int32_t& type : h.armyTypes) type = empty || gr() % 3 ? -1 : int32_t(gr() % 150);
                        std::memcpy(nmtest::HeroAt(g, gh) + 0x91, h.armyTypes, sizeof h.armyTypes);
                    }
                    const bool theirs = ref::CallThis<uint8_t>(uint32_t(advstand::g::GogAddr(0x5bdfe0)), static_cast<void*>(it)) != 0;
                    const std::optional<bool> ours = TownHasGarrison(w, town);
                    if (!ours || *ours != theirs)
                        fail(name + " town " + std::to_string(t) + " case " + std::to_string(k) + " hasGarrison: " +
                             std::to_string(theirs) + " / " + (ours ? std::to_string(*ours) : "not reproduced") +
                             " (garrison hero " + std::to_string(gh) + ", visiting " +
                             std::to_string(town.visitingHero) + ")");
                    ++counts[gh >= 0 ? "L2B-B01: hasGarrison with a garrison hero" : "L2B-B01: hasGarrison, no garrison hero"];
                    if (gh >= 0) {
                        std::memcpy(game.heroes[size_t(gh)].armyTypes, savedArmy, sizeof savedArmy);
                        std::memcpy(nmtest::HeroAt(g, gh) + 0x91, savedImageArmy, sizeof savedImageArmy);
                    }
                }
                town = savedTown;
                std::memcpy(it, savedImage.data(), savedImage.size());
            }
        }
        std::mt19937 craftR(uint32_t(mi * 4219 + 77));
        std::mt19937 lhR(uint32_t(mi * 3301 + 19));  // uitest9
        std::mt19937 edgeR(uint32_t(mi * 2917 + 41));
        std::vector<uint8_t> pathCells(size_t(levels) * 2 * size_t(w.mapWidth) * size_t(w.mapHeight) * hp::kPathRecord);
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);
        HoverWorld hw;
        hw.texts = &texts;
        hw.artifacts = &s.db.artifacts;
        const int cases = test::Full() ? 400 : 120;
        for (int k = 0; k < cases && bad < 10; ++k) {
            const std::string where = name + " case " + std::to_string(k);
            const int p = Between(r, 0, 7);
            uint8_t* player = nmtest::PlayerAt(g, p);
            const uint8_t savedLocal = player[0xe1], savedHuman = player[0xe2];
            player[0xe1] = uint8_t(r() % 4 != 0);
            player[0xe2] = uint8_t(r() % 4 != 0);
            const uint8_t ourHuman = game.players[size_t(p)].human;
            game.players[size_t(p)].human = player[0xe2];
            At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(player));
            At<int32_t>(advstand::g::kLocalGamePos) = p;
            At<int32_t>(advstand::g::kNetProtocol) = 0;
            w.localPlayer = p;
            w.currentPlayerHuman = player[0xe2] != 0;
            w.currentPlayerLocalHuman = player[0xe1] && player[0xe2];
            for (int q = 0; q < 8; ++q) {
                const uint8_t* pq = nmtest::PlayerAt(g, q);
                hc.localHuman[size_t(q)] = pq[0xe1] && pq[0xe2];
            }
            int32_t hero = -1;
            if (!mapHeroes.empty() && r() % 4 != 0) hero = mapHeroes[r() % mapHeroes.size()];
            w.currentHero = w.localHero = hero;
            nmtest::Put32(player + 4, uint32_t(hero));
            game.players[size_t(p)].currentHero = hero;
            const int8_t town = int8_t(Between(r, -1, 3));
            player[0x3f] = uint8_t(town);
            const int8_t ourTown = game.players[size_t(p)].currentTown;
            game.players[size_t(p)].currentTown = town;
            hw.curWatchPlayer = Between(r, -1, 7);
            hw.netLocalGamePos = r() % 2 ? p : Between(r, 0, 7);
            At<int32_t>(hv::kCurWatchPlayer) = hw.curWatchPlayer;
            hdopt::HdPlusWatch();
            At<int32_t>(hv::kNetLocalGamePos) = hw.netLocalGamePos;
            hc.curPlayerBit = r() % 3 == 0 ? uint8_t(r()) : uint8_t(1u << p);
            At<uint8_t>(hp::kCurPlayerBit) = hc.curPlayerBit;
            as.WriteWorld(w);

            AdvMapView v;
            v.radarOrigin = Point::Make(Between(r, -lay.viewCX, w.mapWidth - 1 - lay.viewCX),
                                        Between(r, -lay.viewCY, w.mapHeight - 1 - lay.viewCY),
                                        Between(r, 0, levels - 1));
            if (hero >= 0 && r() % 2) {
                const h3::game::HeroState& h = game.heroes[size_t(hero)];
                v.radarOrigin = Point::Make(h.x - lay.viewCX, h.y - lay.viewCY, h.z);
            }
            v.cursorType = r() % 3 == 0 ? 8 : 34;
            v.debugViewAll = r() % 8 == 0;
            v.lastHoverX = Between(r, -1, lay.viewW);
            v.lastHoverY = Between(r, -1, lay.viewH + 1);
            v.advCommand = Between(r, -1, 8);
            g_mouseX = r() % 5 == 0 ? Between(r, -10, lay.w + 10) : Between(r, 8, lay.w - 201);
            g_mouseY = r() % 5 == 0 ? Between(r, -10, lay.h + 10) : Between(r, 8, lay.h - 17);
            if (r() % 3 == 0) {  // the hero's own cell or its neighbours
                g_mouseX = 8 + 32 * Between(r, lay.viewCX - 1, lay.viewCX + 1) + Between(r, 0, 31) - 8;
                g_mouseY = 8 + 32 * Between(r, lay.viewCY - 1, lay.viewCY + 1) + Between(r, 0, 31) - 8;
            }
            // uitest9: on a third of the cases (their own stream) the pointer over a town or a hero of the map whose
            // owner (another player) becomes a local human, the hero's owner the network seat on half of them:
            // processWaitingHover's own-town and own-hero arms (another local human's objects during a turn).
            int lhOwner = -1;
            uint8_t lhSaved[2] = {};
            {
                std::mt19937& lr = lhR;
                if (lr() % 3 == 0) {
                    int ox = 0, oy = 0, oz = 0, owner = -1;
                    const bool heroKind = lr() % 2 && !mapHeroes.empty();
                    if (heroKind) {
                        const h3::game::HeroState& lh = game.heroes[size_t(mapHeroes[lr() % mapHeroes.size()])];
                        ox = lh.x, oy = lh.y, oz = lh.z, owner = lh.owner;
                    } else if (!game.towns.empty()) {
                        const h3::game::TownState& lt = game.towns[lr() % game.towns.size()];
                        ox = lt.x, oy = lt.y, oz = lt.z, owner = lt.owner;
                    }
                    if (owner >= 0 && owner < 8 && owner != p && oz >= 0 && oz < levels) {
                        const int cx = Between(lr, 1, lay.viewW - 2), cy = Between(lr, 1, lay.viewH - 1);
                        v.radarOrigin = Point::Make(ox - cx, oy - cy, oz);
                        g_mouseX = 32 * cx + Between(lr, 0, 31);
                        g_mouseY = 32 * cy + Between(lr, 0, 31);
                        uint8_t* po = nmtest::PlayerAt(g, owner);
                        lhSaved[0] = po[0xe1], lhSaved[1] = po[0xe2];
                        po[0xe1] = po[0xe2] = 1;
                        hc.localHuman[size_t(owner)] = 1;
                        lhOwner = owner;
                        if (heroKind && lr() % 2) {
                            hw.netLocalGamePos = owner;
                            At<int32_t>(hv::kNetLocalGamePos) = owner;
                        }
                        ++counts[heroKind ? "uitest9: a local human's hero under the pointer"
                                          : "uitest9: a local human's town under the pointer"];
                    }
                }
            }
            int frame0 = Between(r, 0, 45);
            // The scroll pointers (32..39) kept near the screen's edges, dropped away from them.
            if (edgeR() % 4 == 0) {
                const auto beside = [&](int size) { return edgeR() % 2 ? Between(edgeR, -2, 20) : size - Between(edgeR, -2, 34); };
                frame0 = Between(edgeR, 31, 40);
                g_mouseX = edgeR() % 3 ? beside(lay.w) : Between(edgeR, 0, lay.w - 1);
                g_mouseY = edgeR() % 3 ? beside(lay.h) : Between(edgeR, 0, lay.h - 1);
                ++counts["a scroll pointer near the screen's edge"];
            }
            int myFrame = frame0;
            // The search cell under the pointer (both sides).
            for (uint8_t& b : pathCells) b = 0;
            const int hx = v.radarOrigin.x + g_mouseX / 32, hy = v.radarOrigin.y + g_mouseY / 32;
            PathCellInfo pc;
            pc.visited = r() % 4 != 0;
            pc.cost = Between(r, 0, 6000);
            // uitest8: a crafted cell under the pointer on a third of the cases (its own stream: the other draws stay
            // as they were): the owned shipyard of the selection and zone-of-control arms, a hero / boat / shipwreck
            // on water, an anchor point, a hero in a boat over land, path costs past three turns. Both sides alike,
            // put back after the case.
            struct CraftedCell {
                size_t index = 0;
                uint8_t image[h3::map::kCellSize] = {};
                uint32_t setup = 0;
                uint8_t terrain = 0;
                uint16_t flags = 0;
                int32_t type = 0;
            };
            std::optional<CraftedCell> crafted;
            std::string craftInfo;
            int32_t boatHero = -1;
            uint32_t boatHeroFlags = 0, boatHeroImageFlags = 0;
            uint8_t* imageCells = reinterpret_cast<uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(s.ls->fm + 0xd0)));
            if (hx >= 0 && hy >= 0 && hx < w.mapWidth && hy < w.mapHeight && craftR() % 3 == 0) {
                CraftedCell c;
                c.index = (size_t(v.radarOrigin.z) * size_t(w.mapHeight) + size_t(hy)) * size_t(w.mapWidth) + size_t(hx);
                h3::map::MapCell& mc = game.map.map.body.cells[c.index];
                uint8_t* ic = imageCells + c.index * h3::map::kCellSize;
                std::memcpy(c.image, ic, h3::map::kCellSize);
                c.setup = mc.setup;
                c.terrain = mc.terrain;
                c.flags = mc.flags;
                c.type = mc.objectType;
                crafted = c;
                const std::vector<h3::map::Boat>& boats = game.map.map.objects.boats;
                bool badTown = false;
                switch (craftR() % 7) {
                case 6:  // BT-Q7-1: a town footprint cell (not the trigger) whose extraInfo is -1 or past the towns
                    mc.objectType = 98;
                    mc.setup = craftR() % 2 ? 0xffffffffu : uint32_t(game.towns.size());
                    badTown = true;
                    break;
                case 0: {  // a shipyard, owned by a team mate, the player or no one
                    mc.objectType = 87;
                    const int k = int(craftR() % 4);
                    const int8_t owner = int8_t(k == 0 ? -1 : k == 1 ? hw.netLocalGamePos : k == 2 ? p : Between(craftR, 0, 7));
                    mc.setup = (mc.setup & ~0xffu) | uint8_t(owner);
                    break;
                }
                case 1:  // a hero on water
                    if (!mapHeroes.empty()) {
                        mc.objectType = 34;
                        mc.setup = uint32_t(mapHeroes[craftR() % mapHeroes.size()]);
                        mc.terrain = 8;
                    }
                    break;
                case 2:  // a boat
                    if (!boats.empty()) {
                        mc.objectType = 8;
                        mc.setup = uint32_t(craftR() % boats.size());
                        if (craftR() % 2) mc.terrain = 8;
                    }
                    break;
                case 3:  // a shipwreck on water
                    mc.objectType = 85;
                    mc.terrain = 8;
                    break;
                case 4:  // an anchor point
                    mc.objectType = 3;
                    break;
                default:  // the terrain only
                    mc.terrain = craftR() % 2 ? 8 : uint8_t(craftR() % 10);
                    break;
                }
                if (craftR() % 2) mc.flags ^= 0x1000;  // the trigger
                if (badTown) {
                    mc.flags &= uint16_t(~0x1000u);  // processHover tests m_isTrigger before reading the town
                    ++counts["BT-Q7-1: a non-trigger town cell with a bad town id"];
                }
                if (craftR() % 4 == 0) mc.flags ^= 0x100;  // a monster's zone
                std::memcpy(ic, &mc.setup, 4);
                ic[4] = mc.terrain;
                std::memcpy(ic + 0xc, &mc.flags, 2);
                std::memcpy(ic + 0x1e, &mc.objectType, 4);
                if (craftR() % 3 == 0) pc.cost = Between(craftR, 0, 65535);  // past three turns
                if (hero >= 0 && craftR() % 3 == 0) {  // the current hero in a boat (bit 18)
                    boatHero = hero;
                    h3::game::HeroState& bh = game.heroes[size_t(hero)];
                    boatHeroFlags = bh.flags;
                    boatHeroImageFlags = Get32(nmtest::HeroAt(g, hero) + 0x105);
                    bh.flags |= 0x40000u;
                    nmtest::Put32(nmtest::HeroAt(g, hero) + 0x105, boatHeroImageFlags | 0x40000u);
                }
                ++counts["crafted cells"];
                craftInfo = " (crafted cell: type " + std::to_string(crafted->type) + " -> " +
                            std::to_string(mc.objectType) + ", setup " + std::to_string(mc.setup) + ", terrain " +
                            std::to_string(mc.terrain) + ", flags " + std::to_string(mc.flags) + ", draws " +
                            std::to_string(mc.draws.size()) + ", hero " + std::to_string(hero) + ", in boat " +
                            std::to_string(boatHero >= 0) + ")";
            }
            auto uncraft = [&] {
                if (crafted) {
                    h3::map::MapCell& mc = game.map.map.body.cells[crafted->index];
                    mc.setup = crafted->setup;
                    mc.terrain = crafted->terrain;
                    mc.flags = crafted->flags;
                    mc.objectType = crafted->type;
                    std::memcpy(imageCells + crafted->index * h3::map::kCellSize, crafted->image, h3::map::kCellSize);
                }
                if (boatHero >= 0) {
                    game.heroes[size_t(boatHero)].flags = boatHeroFlags;
                    nmtest::Put32(nmtest::HeroAt(g, boatHero) + 0x105, boatHeroImageFlags);
                }
            };
            if (hx >= 0 && hy >= 0 && hx < w.mapWidth && hy < w.mapHeight) {
                uint8_t* rec = pathCells.data() + ((size_t(v.radarOrigin.z) * 2 * size_t(w.mapHeight) + size_t(hy)) *
                                                       size_t(w.mapWidth) + size_t(hx)) * hp::kPathRecord;
                nmtest::Put32(rec + 4, pc.visited ? 1u : 0u);
                const uint16_t cost = uint16_t(pc.cost);
                std::memcpy(rec + 0x18, &cost, 2);
            }
            std::memset(g_search, 0, sizeof g_search);
            nmtest::Put32(g_search + 0x24, uint32_t(uintptr_t(pathCells.data())));
            nmtest::Put32(g_search + 0x4c, uint32_t(uintptr_t(g_resultSlots)));
            nmtest::Put32(g_search + 0x50, uint32_t(uintptr_t(g_resultSlots + 2)));
            nmtest::Put32(g_search + 0x54, uint32_t(uintptr_t(g_resultSlots + 4)));
            auto restore = [&] {
                uncraft();
                if (lhOwner >= 0) {
                    uint8_t* po = nmtest::PlayerAt(g, lhOwner);
                    po[0xe1] = lhSaved[0], po[0xe2] = lhSaved[1];
                }
                player[0xe1] = savedLocal;
                player[0xe2] = savedHuman;
                player[0x3f] = uint8_t(ourTown);
                game.players[size_t(p)].human = ourHuman;
                game.players[size_t(p)].currentTown = ourTown;
            };

            // Ours.
            AdvMapView mine = v;
            std::vector<int> ourPointers;
            int ourSeeds = 0, ourWindow = 0, ourClears = 0;
            std::string ourText;
            int ourTexts = 0;
            hw.drawRolloverText = [&](const std::string& t) {
                ourText = t;
                ++ourTexts;
            };
            HoverHost host;
            host.setPointer = [&](int f) {
                ourPointers.push_back(f);
                myFrame = f;
            };
            host.pointerFrame = [&] { return myFrame; };
            host.mouseCoords = [](int& x, int& y) {
                x = g_mouseX;
                y = g_mouseY;
            };
            host.seedTo = [&](Point) { ++ourSeeds; };
            host.pathCell = [&](Point) { return std::optional<PathCellInfo>(pc); };
            host.clearPath = [&] { ++ourClears; };
            host.windowHover = [&](int, int) { ++ourWindow; };
            const std::optional<int> ours = ProcessHover(mine, w, hw, hc, host, g_mouseX, g_mouseY);
            if (!ours) {
                ++counts["not reproduced"];
                restore();
                continue;
            }

            // The image's.
            as.WriteView(v);
            uint8_t* adv = s.adv.data();
            adv[0x3d] = v.debugViewAll;
            nmtest::Put32(adv + 0x40, uint32_t(v.advCommand));
            nmtest::Put32(adv + 0xec, uint32_t(v.lastHoverX));
            nmtest::Put32(adv + 0xf0, uint32_t(v.lastHoverY));
            nmtest::Put32(adv + 0x1f0, uint32_t(v.cursorType));
            std::memcpy(g_mouse + 0x50, &frame0, 4);
            g_refPointers.clear();
            g_refSeeds = g_refWindowHovers = 0;
            g_refText.clear();
            g_refDraws = 0;
            int theirs = 0;
            if (!Guarded([&] {
                    theirs = ref::CallThis<int>(hp::kProcessHover, static_cast<void*>(adv), g_mouseX, g_mouseY);
                })) {
                restore();
                fail(where + ": the image's processHover faulted");
                continue;
            }
            restore();
            ++hovers;
            ++counts[w.currentPlayerLocalHuman ? "processHover" : "processWaitingHover"];
            const bool theirClear = Get32(g_search + 0x50) == Get32(g_search + 0x4c);
            std::string d;
            if (theirs != *ours)
                d = "result";
            else if (g_refPointers != ourPointers)
                d = "pointers " + std::to_string(g_refPointers.size()) + "/" + std::to_string(ourPointers.size()) +
                    (g_refPointers.empty() || ourPointers.empty()
                         ? std::string()
                         : " " + std::to_string(g_refPointers.back()) + "/" + std::to_string(ourPointers.back()));
            else if (int32_t(Get32(adv + 0x40)) != mine.advCommand)
                d = "advCommand " + std::to_string(int32_t(Get32(adv + 0x40))) + "/" + std::to_string(mine.advCommand);
            else if (int32_t(Get32(adv + 0xec)) != mine.lastHoverX || int32_t(Get32(adv + 0xf0)) != mine.lastHoverY)
                d = "the hover cell";
            else if (g_refSeeds != ourSeeds || g_refWindowHovers != ourWindow || theirClear != (ourClears > 0))
                d = "seeds " + std::to_string(g_refSeeds) + "/" + std::to_string(ourSeeds) + " window " +
                    std::to_string(g_refWindowHovers) + "/" + std::to_string(ourWindow) + " clear " +
                    std::to_string(theirClear) + "/" + std::to_string(ourClears);
            else if (g_refDraws != ourTexts || g_refText != ourText)
                d = "the rollover text '" + g_refText + "' / '" + ourText + "'";
            if (!d.empty()) d += craftInfo;
            if (!d.empty()) fail(where + ": " + d);
        }
    }
    std::printf("  advmap pointer: %d maps, %d hovers\n", mapsRun, hovers);
    for (const auto& [why, n] : counts) std::printf("    %s: %d\n", why.c_str(), n);
    CHECK(mapsRun > 0);
    CHECK(hovers > 0);
}

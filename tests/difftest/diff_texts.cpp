// earlySetup text diff test (h3/game/texts.h, spec re/notes/texts.md): the chain of loaders in earlySetup order
// (with a repeat of 5–8 and InitializeAdvObjectTypeTraitsTable between them) on both sides; at every step —
// the result, the resource global (the same object as in the cache), all pointer arrays (by content), high scores,
// seer hut, campaign tables; at the end — the ref of each resource in the cache.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/game/adventure_data.h"
#include "h3/game/texts.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::res;
using h3::game::TextFileId;
using h3::game::TextInit;
using h3::game::TextTableId;

namespace difftexts {
void RestoreImageTexts(const ExeImage& exe);  // diff_early_setup.cpp: the image's text tables as a fresh image holds them
}

namespace {
bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
uint32_t U32(uint32_t va) {
    uint32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(va)), 4);
    return v;
}
std::string Str(uint32_t va) {
    const char* p = reinterpret_cast<const char*>(uintptr_t(U32(va)));
    return p ? p : "<NULL>";
}
void* RefCached(const char* key) {
    for (const ref::RefCacheEntry& e : ref::RefCacheItems())
        if (_stricmp(e.key.c_str(), key) == 0) return e.item;
    return nullptr;
}
void RefPurge(const char* key) {
    for (int guard = 0; guard < 100; ++guard) {
        void* item = RefCached(key);
        if (!item) return;
        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item);
    }
}
int RefRefs(void* item) {
    int v;
    std::memcpy(&v, static_cast<uint8_t*>(item) + 0x18, 4);
    return v;
}

// Pointer array in the image: address, stride, how many, starting from which element of our vector.
struct Seg {
    ref::Addr va;
    int count;
    int from = 0;
    int stride = 4;
};
struct FileCheck {
    TextInit init;
    ref::Addr fn;
    TextFileId id;
    const char* key;
    ref::Addr res;  // {0,0} — no global
    std::vector<Seg> segs;
};
struct TableCheck {
    TextInit init;
    ref::Addr fn;
    TextTableId id;
    const char* key;
    ref::Addr res;
    std::vector<Seg> a, b;
};

const std::vector<FileCheck>& Files() {
    static const std::vector<FileCheck> v = {
        {TextInit::General, {0x5b9460, 0x5b9540}, TextFileId::General, "genrltxt.txt", {0x6a5dc4, 0x6a4ddc}, {}},
        {TextInit::CustomCampaign, {0x5b9480, 0x5b9560}, TextFileId::CustomCampaign, "campbttn.txt", {0x6a6ce0, 0x6a5cf8}, {{{0x6a5920, 0x6a4938}, 67}}},
        {TextInit::MineEvent, {0x5b94c0, 0x5b95a0}, TextFileId::MineEvent, "mineevnt.txt", {0x6a5fe4, 0x6a4ffc}, {{{0x6a5e88, 0x6a4ea0}, 8}}},
        {TextInit::AdventureEvent, {0x49dd50, 0x49de80}, TextFileId::AdventureEvent, "advevent.txt", {0x696a68, 0x695a88}, {}},
        {TextInit::ArtifactEvent, {0x49dd70, 0x49dea0}, TextFileId::ArtifactEvent, "artevent.txt", {0x696cc0, 0x695ce0}, {{{0x696a7c, 0x695a9c}, 144}}},
        {TextInit::RandomSign, {0x49ddb0, 0x49dee0}, TextFileId::RandomSign, "randsign.txt", {0x696a6c, 0x695a8c}, {{{0x696cc4, 0x695ce4}, 25}}},
        {TextInit::RandomTavern, {0x4b8110, 0x4b8220}, TextFileId::RandomTavern, "randtvrn.txt", {0x6972e4, 0x696304}, {{{0x696dec, 0x695e0c}, 256}}},
        {TextInit::TerrainNames, {0x5b9610, 0x5b96f0}, TextFileId::TerrainNames, "terrname.txt", {0x6a7774, 0x6a678c}, {{{0x6a5eec, 0x6a4f04}, 10}}},
        {TextInit::AdvObjNames, {0x5b9640, 0x5b9720}, TextFileId::AdvObjNames, "objnames.txt", {0x6a6cb0, 0x6a5cc8}, {{{0x6a7a54, 0x6a6a6c}, 232}}},
        {TextInit::ResourceNames, {0x5b9680, 0x5b9760}, TextFileId::ResourceNames, "restypes.txt", {0x6a5390, 0x6a43a8}, {{{0x6a5ecc, 0x6a4ee4}, 8}}},
        {TextInit::MineNames, {0x5b96b0, 0x5b9790}, TextFileId::MineNames, "minename.txt", {0x6a5438, 0x6a4450}, {{{0x6a7538, 0x6a6550}, 8}}},
        {TextInit::PlayerColors, {0x5b96e0, 0x5b97c0}, TextFileId::PlayerColors, "plcolors.txt", {0x6a7584, 0x6a659c}, {{{0x6a7e60, 0x6a6e78}, 8}}},
        {TextInit::PrimaryStatNames, {0x5b9730, 0x5b9810}, TextFileId::PrimaryStatNames, "priskill.txt", {0x6a6c5c, 0x6a5c74}, {{{0x6a53f8, 0x6a4410}, 4}}},
        {TextInit::SecondarySkillLevelNames, {0x5b9760, 0x5b9840}, TextFileId::SkillLevelNames, "skilllev.txt", {0x6a7f68, 0x6a6f80},
         {{{0x6a75d8, 0x6a65f0}, 3}, {{0x6a5db4, 0x6a4dcc}, 3, 3}}},
        {TextInit::CreatureGeneratorNames, {0x405cb0, 0x405cd0}, TextFileId::CrGen1, "crgen1.txt", {0x6913a0, 0x6903c0}, {{{0x69154c, 0x69056c}, 80}}},
        {TextInit::CreatureGeneratorNames, {0x405cb0, 0x405cd0}, TextFileId::CrGen4, "crgen4.txt", {0x69168c, 0x6906ac}, {{{0x6913a4, 0x6903c4}, 2}}},
        {TextInit::VCDescriptions, {0x577dd0, 0x577a70}, TextFileId::VCDescriptions, "vcdesc.txt", {0x69fc84, 0x69eca0}, {{{0x69fbcc, 0x69ebe8}, 14}}},
        {TextInit::LCDescriptions, {0x577e00, 0x577aa0}, TextFileId::LCDescriptions, "lcdesc.txt", {0x69fc50, 0x69ec6c}, {{{0x69fc74, 0x69ec90}, 4}}},
        {TextInit::TurnDuration, {0x577e30, 0x577ad0}, TextFileId::TurnDuration, "turndur.txt", {0x69fb70, 0x69eb8c}, {{{0x69fba0, 0x69ebbc}, 11}}},
        {TextInit::ExtraInfo, {0x405d10, 0x405d30}, TextFileId::ExtraInfo, "xtrainfo.txt", {0x6913b8, 0x6903d8}, {{{0x6912cc, 0x6902ec}, 28}}},
        {TextInit::HeroBios, {0x5b99f0, 0x5b9ad0}, TextFileId::HeroBios, "HeroBios.txt", {0x6a5820, 0x6a4838}, {{{0x6a6740, 0x6a5758}, 163}}},
        {TextInit::Castle, {0x5b9a30, 0x5b9b10}, TextFileId::CastleInfo, "CastInfo.txt", {0x6a7770, 0x6a6788}, {{{0x6a5c90, 0x6a4ca8}, 7}}},
        {TextInit::Tavern, {0x5b9a60, 0x5b9b40}, TextFileId::TavernInfo, "TvrnInfo.txt", {0x6a7df8, 0x6a6e10}, {{{0x6a5ea8, 0x6a4ec0}, 8}}},
        {TextInit::Hall, {0x5b9a90, 0x5b9b70}, TextFileId::HallInfo, "HallInfo.txt", {0x6a5f14, 0x6a4f2c}, {{{0x6a7490, 0x6a64a8}, 10}}},
        {TextInit::Town, {0x5b9ac0, 0x5b9ba0}, TextFileId::TownCommand, "TCommand.txt", {0x6a62f8, 0x6a5310}, {{{0x6a5dec, 0x6a4e04}, 35}}},
        {TextInit::Overview, {0x5b9b00, 0x5b9be0}, TextFileId::Overview, "Overview.txt", {0x6a75b8, 0x6a65d0}, {{{0x6a7f28, 0x6a6f40}, 16}}},
        {TextInit::Hero, {0x5b9b30, 0x5b9c10}, TextFileId::HeroScreen, "HeroScrn.txt", {0x6a7830, 0x6a6848}, {{{0x6a807c, 0x6a7094}, 33}}},
        {TextInit::Credits, {0x5b9bb0, 0x5b9c90}, TextFileId::Credits, "Credits.txt", {0x6a74b8, 0x6a64d0}, {{{0x6a7768, 0x6a6780}, 2}}},
        {TextInit::TentColors, {0x5b9bf0, 0x5b9cd0}, TextFileId::TentColors, "TentColr.txt", {0x6a62f4, 0x6a530c}, {{{0x6a7588, 0x6a65a0}, 8}}},
        {TextInit::WinSetup, {0x5fff20, 0x600150}, TextFileId::WinSetup, "jktext.txt", {0, 0}, {{{0x68c764, 0x68b784}, 37, 0, 8}}},
        {TextInit::ArrayText, {0x5ba030, 0x5ba110}, TextFileId::ArrayText, "Arraytxt.txt", {0x6a60ac, 0x6a50c4}, {}},  // blocks below
    };
    return v;
}

// Arraytxt.txt arrays (kArrayTextBlocks order).
const ref::Addr kArrayTextVa[24] = {
    {0x6a75a8, 0x6a65c0}, {0x6a55f4, 0x6a460c}, {0x6a5f18, 0x6a4f30}, {0x6a5900, 0x6a4918}, {0x6a7a2c, 0x6a6a44},
    {0x6a7778, 0x6a6790}, {0x6a5394, 0x6a43ac}, {0x6a5824, 0x6a483c}, {0x6a7810, 0x6a6828}, {0x6a7dfc, 0x6a6e14},
    {0x6a7854, 0x6a686c}, {0x6a5cb0, 0x6a4cc8}, {0x6a5d8c, 0x6a4da4}, {0x6a77fc, 0x6a6814}, {0x6a5c20, 0x6a4c38},
    {0x6a6540, 0x6a5558}, {0x6a7e80, 0x6a6e98}, {0x6a7868, 0x6a6880}, {0x6a5e7c, 0x6a4e94}, {0x6a7558, 0x6a6570},
    {0x6a8100, 0x6a7118}, {0x6a5cd4, 0x6a4cec}, {0x6a62fc, 0x6a5314}, {0x6a5dc8, 0x6a4de0}};
// Help.txt pairs (kHelpBlocks order), pair stride 8.
const ref::Addr kHelpVa[23] = {
    {0x6a6c88, 0x6a5ca0}, {0x6a6c60, 0x6a5c78}, {0x6a6ce8, 0x6a5d00}, {0x6a65d8, 0x6a55f0}, {0x6a5748, 0x6a4760},
    {0x6a75e8, 0x6a6600}, {0x6a6598, 0x6a55b0}, {0x6a69d0, 0x6a59e8}, {0x6a5610, 0x6a4628}, {0x6a74c0, 0x6a64d8},
    {0x6a5338, 0x6a4350}, {0x6a5a30, 0x6a4a48}, {0x6a5fe8, 0x6a5000}, {0x6a75c0, 0x6a65d8}, {0x6a77b8, 0x6a67d0},
    {0x6a66a0, 0x6a56b8}, {0x6a7838, 0x6a6850}, {0x6a58d0, 0x6a48e8}, {0x6a5410, 0x6a4428}, {0x6a7e10, 0x6a6e28},
    {0x6a6cb8, 0x6a5cd0}, {0x6a7f00, 0x6a6f18}, {0x6a7e40, 0x6a6e58}};

const std::vector<TableCheck>& Tables() {
    static const std::vector<TableCheck> v = {
        {TextInit::CampaignRegionNames, {0x5b94f0, 0x5b95d0}, TextTableId::Regions, "regions.txt", {0x6a5c8c, 0x6a4ca4}, {{{0x6a8020, 0x6a7038}, 23}}, {}},
        {TextInit::HighScoreDefaults, {0x5b9540, 0x5b9620}, TextTableId::HighScores, "CampHigh.txt", {0x6a7850, 0x6a6868},
         {{{0x6a7f70, 0x6a6f88}, 44}}, {{{0x6a5f34, 0x6a4f4c}, 44}}},
        {TextInit::Help, {0x5b9c20, 0x5b9d00}, TextTableId::Help, "Help.txt", {0x6a7580, 0x6a6598}, {}, {}},  // blocks below
        {TextInit::NeutralBuildings, {0x5b97c0, 0x5b98a0}, TextTableId::NeutralBuildings, "bldgneut.txt", {0x6a65d0, 0x6a55e8},
         {{{0x6a654c, 0x6a5564}, 19}}, {{{0x6a7e8c, 0x6a6ea4}, 28}}},
        {TextInit::SpecialBuildings, {0x5b9850, 0x5b9930}, TextTableId::SpecialBuildings, "bldgspec.txt", {0x6a60a8, 0x6a50c0},
         {{{0x6a543c, 0x6a4454}, 110}}, {{{0x6a7874, 0x6a688c}, 110}}},
        {TextInit::Dwellings, {0x5b98e0, 0x5b99c0}, TextTableId::Dwellings, "dwelling.txt", {0x6a62f0, 0x6a5308},
         {{{0x6a6310, 0x6a5328}, 140}}, {{{0x6a6a2c, 0x6a5a44}, 140}}},
        {TextInit::TownNames, {0x5b9970, 0x5b9a50}, TextTableId::TownNames, "townname.txt", {0x6a7df4, 0x6a6e0c}, {{{0x6a60b0, 0x6a50c8}, 144}}, {}},
        {TextInit::CampaignDialog, {0x5b9b70, 0x5b9c50}, TextTableId::CampaignDialog, "CampDiag.txt", {0x6a5ec8, 0x6a4ee0}, {{{0x6a5d28, 0x6a4d40}, 24}}, {}},
    };
    return v;
}

namespace a {
constexpr ref::Addr kSeerHut = {0x56c6b0, 0x56c3e0};
constexpr ref::Addr kSeerCols = {0x69f148, 0x69e160}, kGuardCols = {0x69e788, 0x69d7a0}, kSeerNames = {0x69fb08, 0x69eb20};
constexpr ref::Addr kMusic = {0x45de30, 0x45e3e0}, kMusicNames = {0x66c094, 0x66b0b4};
constexpr ref::Addr kMapTraits = {0x45dac0, 0x45e070}, kCampaigns = {0x663538, 0x662558}, kScenarioTable = {0x63bc50, 0x63ac30};
constexpr ref::Addr kHighScoreMgr = {0x69941c, 0x698444};
constexpr ref::Addr kInitObjTypes = {0x41b6b0, 0x41b5c0};
constexpr ref::Addr kEmpty = {0x691260, 0x690280};
}  // namespace a

std::string VcString(uint32_t va) {  // std::string VC6: {u8 allocator; char* ptr; u32 len; u32 res}
    const char* p = reinterpret_cast<const char*>(uintptr_t(U32(va + 4)));
    return p ? std::string(p, U32(va + 8)) : std::string();
}

struct Ctx {
    LodSet set;
    ExeImage exe;
    ResourceCache cache;
    ResourceContext ctx;
    h3::game::GameTexts texts;
    h3::game::TextExeData data;
    int bad = 0;
    void Fail(const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, __LINE__, what);
    }
    bool Ptr(uint32_t va, const char* mine, const std::string& what) {
        if (!mine) { Fail(what + ": our value is missing"); return false; }
        const uint32_t p = U32(va);
        const bool empty = mine == h3::game::kEmptyText;
        if (empty != (p == uint32_t(a::kEmpty))) { Fail(what + ": empty stub string"); return false; }
        if (Str(va) != mine) { Fail(what + ": '" + Str(va) + "' vs '" + mine + "'"); return false; }
        return true;
    }
    void Segs(const std::vector<Seg>& segs, const std::vector<const char*>& mine, const std::string& what) {
        for (const Seg& s : segs)
            for (int k = 0; k < s.count; ++k) {
                const size_t i = size_t(s.from + k);
                if (!Ptr(uint32_t(s.va) + uint32_t(s.stride * k), i < mine.size() ? mine[i] : nullptr, what + "[" + std::to_string(i) + "]")) return;
            }
    }
    void Res(ref::Addr va, const char* key, const ResourceItem* mine, const std::string& what) {
        if (!uint32_t(va)) return;
        void* item = RefCached(key);
        if (U32(va) != uint32_t(uintptr_t(item)) || !item || !mine) Fail(what + ": resource global");
    }
};
}  // namespace

TEST(Diff_Texts) {
    Ctx c;
    const std::string dataDir = test::OriginalDir() + "/Data";
    c.set.Open(dataDir);
    if (!c.set.Lod(0).IsOpen()) SKIP("no game data");
    if (!c.exe.Open(ref::ExePath())) SKIP("no exe");
    if (!Eng()) c.data.campaignTable = 0x662558;
    ref::ToBuild(c.data);
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    c.ctx.cache = &c.cache;
    c.ctx.lods = &c.set;
    c.ctx.mode = 3;

    std::vector<const char*> keys = {"seerhut.txt", "CmpMusic.txt", "camptext.txt"};
    for (const FileCheck& f : Files()) keys.push_back(f.key);
    for (const TableCheck& t : Tables()) keys.push_back(t.key);
    for (const char* k : keys) RefPurge(k);
    std::vector<uint8_t> highScores(0x8d4, 0);  // highScoreManager (in the game it is created by initMainClasses)
    const uint32_t mgr = uint32_t(uintptr_t(highScores.data()));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(a::kHighScoreMgr))), &mgr, 4);

    auto runFile = [&](TextInit init) {
        bool first = true;
        for (const FileCheck& f : Files()) {
            if (f.init != init) continue;
            if (first) {
                const bool theirs = ref::CallFast<uint8_t>(f.fn) != 0;
                const bool ours = h3::game::RunTextInit(init, c.ctx, c.exe, c.data, c.texts);
                if (theirs != ours || !ours) c.Fail(std::string(f.key) + ": result");
                first = false;
            }
            const h3::game::TextFileSlot& s = c.texts.File(f.id);
            c.Res(f.res, f.key, s.res, f.key);
            c.Segs(f.segs, s.lines, f.key);
            if (f.id == TextFileId::ArrayText) {
                int from = 0;
                for (int b = 0; b < 24; ++b) {
                    c.Segs({{kArrayTextVa[b], h3::game::kArrayTextBlocks[b].count, from}}, s.lines, "Arraytxt." + std::to_string(b));
                    from += h3::game::kArrayTextBlocks[b].count;
                }
            }
        }
    };
    auto runTable = [&](TextInit init) {
        for (const TableCheck& t : Tables()) {
            if (t.init != init) continue;
            const bool theirs = ref::CallFast<uint8_t>(t.fn) != 0;
            const bool ours = h3::game::RunTextInit(init, c.ctx, c.exe, c.data, c.texts);
            if (theirs != ours || !ours) c.Fail(std::string(t.key) + ": result");
            const h3::game::TextTableSlot& s = c.texts.Table(t.id);
            c.Res(t.res, t.key, s.res, t.key);
            c.Segs(t.a, s.a, std::string(t.key) + ".a");
            c.Segs(t.b, s.b, std::string(t.key) + ".b");
            if (t.id == TextTableId::Help) {
                int from = 0;
                for (int b = 0; b < 23; ++b) {
                    const int n = h3::game::kHelpBlocks[b].count;
                    c.Segs({{kHelpVa[b], n, from, 8}}, s.a, "Help.a." + std::to_string(b));
                    c.Segs({{{uint32_t(kHelpVa[b].eng) + 4, uint32_t(kHelpVa[b].rus) + 4}, n, from, 8}}, s.b, "Help.b." + std::to_string(b));
                    from += n;
                }
            }
            if (t.id == TextTableId::HighScores) {
                // resetHighScores: +0x38..+0x8cf are fully defined.
                for (size_t off = 0x38; off < 0x8d0; ++off) {
                    const size_t rec = (off - 0x38) / 0x64, in = (off - 0x38) % 0x64;
                    const h3::game::HighScoreRecord& r = rec < 11 ? c.texts.highScores.campaign[rec] : c.texts.highScores.scenario[rec - 11];
                    uint8_t want = 0;
                    if (in < 0x29) want = uint8_t(r.name[in]);
                    else if (in < 0x52) want = uint8_t(r.place[in - 0x29]);
                    else if (in >= 0x54 && in < 0x58) want = uint8_t(uint32_t(r.score) >> (8 * (in - 0x54)));
                    else if (in >= 0x58 && in < 0x5c) want = uint8_t(uint32_t(r.days) >> (8 * (in - 0x58)));
                    if (highScores[off] != want) { c.Fail("high scores +" + std::to_string(off)); break; }
                }
            }
        }
    };
    auto seerHut = [&]() {
        // The image's name vector is never cleared (other tests may have called the loader): compare what this call appends.
        const uint32_t before = (U32(uint32_t(a::kSeerNames) + 8) - U32(uint32_t(a::kSeerNames) + 4)) / 0x10;
        const bool theirs = ref::CallFast<uint8_t>(a::kSeerHut) != 0;
        const bool ours = h3::game::RunTextInit(TextInit::SeerHut, c.ctx, c.exe, c.data, c.texts);
        if (theirs != ours || !ours) c.Fail("seerhut: result");
        for (int k = 0; k < 3; ++k)
            for (int n = 0; n < 52; ++n) {
                if (VcString(uint32_t(a::kSeerCols) + 0x340u * k + 0x10u * n) != c.texts.seerHut.seer[k][n]) c.Fail("seer " + std::to_string(k) + "." + std::to_string(n));
                if (VcString(uint32_t(a::kGuardCols) + 0x340u * k + 0x10u * n) != c.texts.seerHut.guard[k][n]) c.Fail("guard " + std::to_string(k) + "." + std::to_string(n));
            }
        const uint32_t b = U32(uint32_t(a::kSeerNames) + 4) + 0x10 * before, e = U32(uint32_t(a::kSeerNames) + 8);
        if ((e - b) / 0x10 != c.texts.seerHut.names.size()) c.Fail("seerhut: name count");
        for (size_t i = 0; i < c.texts.seerHut.names.size() && b + 0x10 * i < e; ++i)
            if (VcString(b + uint32_t(0x10 * i)) != c.texts.seerHut.names[i]) c.Fail("seerhut: name " + std::to_string(i));
    };
    auto music = [&]() {
        const bool theirs = ref::CallFast<uint8_t>(a::kMusic) != 0;
        const bool ours = h3::game::RunTextInit(TextInit::CampaignMusic, c.ctx, c.exe, c.data, c.texts);
        if (theirs != ours || !ours) c.Fail("CmpMusic: result");
        for (int i = 0; i < 49; ++i)
            if (Str(uint32_t(a::kMusicNames) + 8u * i) != c.texts.campaign.music[i]) c.Fail("CmpMusic " + std::to_string(i));
    };
    auto mapTraits = [&]() {
        const bool theirs = ref::CallFast<uint8_t>(a::kMapTraits) != 0;
        const bool ours = h3::game::RunTextInit(TextInit::CampaignMapTraits, c.ctx, c.exe, c.data, c.texts);
        if (theirs != ours || !ours) c.Fail("camptext: result");
        int scen = 0;
        for (int k = 0; k < 21; ++k) {
            const uint32_t rec = uint32_t(a::kCampaigns) + 0x10u * k;
            const int32_t count = int32_t(U32(rec + 8));
            if (count > 0 && Str(rec) != c.texts.campaign.names[k]) c.Fail("campaign " + std::to_string(k));
            const uint32_t arr = U32(uint32_t(a::kScenarioTable) + 4u * k);
            for (int j = 0; j < count; ++j, ++scen)
                if (size_t(j) >= c.texts.campaign.scenarios[k].size() || Str(arr + 0x6cu * j) != c.texts.campaign.scenarios[k][j])
                    c.Fail("scenario " + std::to_string(k) + "." + std::to_string(j));
        }
        std::printf("  camptext: 20 campaigns, %d scenarios (#1 '%s')\n", scen, c.texts.campaign.names[1].c_str());
    };

    // earlySetup order (texts.md §1): the trait tables, except #25, do not affect the texts.
    runFile(TextInit::General);
    runFile(TextInit::CustomCampaign);
    seerHut();
    runFile(TextInit::MineEvent);
    for (int rep = 0; rep < 2; ++rep) {
        if (rep == 1) {
            runTable(TextInit::CampaignRegionNames);
            runTable(TextInit::HighScoreDefaults);
            for (TextInit i : {TextInit::TerrainNames, TextInit::AdvObjNames, TextInit::ResourceNames, TextInit::MineNames,
                               TextInit::PlayerColors, TextInit::PrimaryStatNames, TextInit::SecondarySkillLevelNames,
                               TextInit::CreatureGeneratorNames})
                runFile(i);
        }
        for (TextInit i : {TextInit::AdventureEvent, TextInit::ArtifactEvent, TextInit::RandomSign, TextInit::RandomTavern}) runFile(i);
    }
    // #25: InitializeAdvObjectTypeTraitsTable takes objnames.txt via GetText and releases it.
    {
        ref::CallFast<void>(a::kInitObjTypes);
        TextFileResource* names = LoadTextFileCached(c.ctx, "objnames.txt");
        h3::game::ObjectTypeExeData od;
        if (!Eng())
            for (uint32_t* v : {&od.idPairs, &od.idPairsEnd, &od.decor, &od.decorEnd, &od.canBeRemoved, &od.canBeRemovedEnd,
                                &od.cannotEnter, &od.cannotEnterEnd, &od.exitTop, &od.exitTopEnd})
                *v -= 0x1020;
        ref::ToBuild(od);
        std::vector<h3::game::ObjectTypeTraits> ot;
        CHECK(h3::game::LoadObjectTypeTable(c.exe, od, names ? &names->text : nullptr, ot));
        if (names) c.cache.Release(names);
        // The #12 pointers stay valid: the resource is in the cache with ref = 1 (checked at the end).
        const h3::game::TextFileSlot& on = c.texts.File(TextFileId::AdvObjNames);
        if (on.lines.size() != 232 || U32(uint32_t(ref::Addr{0x6a7a54, 0x6a6a6c})) == 0 || Str(uint32_t(ref::Addr{0x6a7a54, 0x6a6a6c})) != on.lines[0])
            c.Fail("objnames after #25");
    }
    for (TextInit i : {TextInit::VCDescriptions, TextInit::LCDescriptions, TextInit::TurnDuration, TextInit::ExtraInfo}) runFile(i);
    runTable(TextInit::Help);
    for (TextInit i : {TextInit::NeutralBuildings, TextInit::SpecialBuildings, TextInit::Dwellings, TextInit::TownNames}) runTable(i);
    for (TextInit i : {TextInit::HeroBios, TextInit::Castle, TextInit::Tavern, TextInit::Hall, TextInit::Town, TextInit::Overview,
                       TextInit::Hero})
        runFile(i);
    runTable(TextInit::CampaignDialog);
    for (TextInit i : {TextInit::Credits, TextInit::TentColors, TextInit::WinSetup, TextInit::ArrayText}) runFile(i);
    music();
    mapTraits();

    // ref in the cache: the same on both sides for every key.
    int cached = 0;
    for (const char* k : keys) {
        void* theirs = RefCached(k);
        const ResourceItem* ours = c.cache.Find(k);
        if ((theirs != nullptr) != (ours != nullptr) || (theirs && RefRefs(theirs) != ours->Refs()))
            c.Fail(std::string("cache: ") + k + " ref " + (theirs ? std::to_string(RefRefs(theirs)) : "-") + " vs " +
                   (ours ? std::to_string(ours->Refs()) : "-"));
        cached += theirs != nullptr;
    }
    // First letters of the player colors in the resource buffer (toupper only for a..z).
    const TextFileResource* pl = static_cast<const TextFileResource*>(c.cache.Find("plcolors.txt"));
    std::printf("  text resources in cache: %d (advevent ref %d, objnames ref %d), color #0 '%s', "
                "high score #0 '%s' %d points\n",
                cached, RefCached("advevent.txt") ? RefRefs(RefCached("advevent.txt")) : -1,
                RefCached("objnames.txt") ? RefRefs(RefCached("objnames.txt")) : -1, pl ? pl->text.Line(0) : "",
                c.texts.highScores.scenario[0].name, c.texts.highScores.scenario[0].score);

    for (const char* k : keys) RefPurge(k);  // the following tests start with a clean image cache
    difftexts::RestoreImageTexts(c.exe);       // and the text tables point into none of the freed files
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(a::kHighScoreMgr))), &zero, 4);
    CHECK_EQ(c.bad, 0);
}

// The text loaders over damaged files: each file of Diff_Texts in turn missing (not on disk, every LOD hidden: the
// archives' "opened" flags cleared, ours an empty archive set), empty, cut to fewer lines, with rows of fewer cells
// (tabs dropped), with empty rows, or with extra lines, put on disk under g_resourcePath (ResourceManager::SetPath; ours the same
// prefix), which loadText / loadSpreadsheet read before the LODs. Compared: each loader's result and, when it
// succeeds, its pointer arrays (the empty text for the short rows). Every file keeps its last line's CR LF (without
// it the original reads past the buffer, text.h). A file with fewer lines or rows than a loader takes is not run in
// the original (it reads past the vector; ours refuses).
namespace {
// Other stands jump from reportMissingTypedResource's entry to their own recorder and leave the jump (a stand that is
// gone by now: its recorder writes into freed memory). The entry's first bytes come back from the exe file while
// this test runs, then the patch is put back (as Diff_ResourceMissingText does).
class PristineEntry {
public:
    PristineEntry(const ExeImage& exe, uint32_t va) : p_(reinterpret_cast<uint8_t*>(uintptr_t(va))) {
        std::memcpy(saved_, p_, sizeof(saved_));
        if (const uint8_t* orig = exe.At(va, sizeof(saved_))) std::memcpy(p_, orig, sizeof(saved_));
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~PristineEntry() {
        std::memcpy(p_, saved_, sizeof(saved_));
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    PristineEntry(const PristineEntry&) = delete;
    PristineEntry& operator=(const PristineEntry&) = delete;

private:
    uint8_t* p_;
    uint8_t saved_[8];
};
int g_missingBoxes = 0;
int __stdcall NoBox(void*, const char*, const char*, unsigned) {  // reportMissingTypedResource's message box
    ++g_missingBoxes;
    return 1;
}
}  // namespace

TEST(Diff_Texts_Damaged) {
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&NoBox)));
    Ctx c;
    const std::string dataDir = test::OriginalDir() + "/Data";
    c.set.Open(dataDir);
    if (!c.set.Lod(0).IsOpen()) SKIP("no game data");
    if (!c.exe.Open(ref::ExePath())) SKIP("no exe");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    constexpr ref::Addr kReportTyped = {0x559750, 0x5599e0};  // reportMissingTypedResource
    PristineEntry reporter(c.exe, uint32_t(kReportTyped));
    ref::ToBuild(c.data);
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    c.ctx.cache = &c.cache;
    c.ctx.lods = &c.set;
    c.ctx.mode = 3;
    c.ctx.onMissing = [](const char*, int, const char*) {};
    LodSet none;  // the "missing" runs: no archive
    std::vector<uint8_t> highScores(0x8d4, 0);
    const uint32_t mgr = uint32_t(uintptr_t(highScores.data()));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(a::kHighScoreMgr))), &mgr, 4);
    // g_resourcePath: a temporary directory, put back afterwards. An empty one (no buffer) gets its bytes back (the new
    // buffer leaks); a set one (another test's) through SetPath again: the assignment released its old COW buffer, so
    // its bytes must not come back (a later assignment would free it twice).
    constexpr ref::Addr kSetPath = {0x55a800, 0x55ad60}, kResourcePath = {0x69e528, 0x69d558};
    uint8_t* path = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(kResourcePath)));
    uint8_t savedPath[16];
    std::memcpy(savedPath, path, 16);
    const bool hadPath = U32(uint32_t(kResourcePath) + 4) != 0;
    const std::string oldPath = VcString(uint32_t(kResourcePath));
    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    const std::string dir = std::string(tmp) + "h3_texts_damaged_" + std::to_string(GetCurrentProcessId()) + "\\";
    CreateDirectoryA(dir.c_str(), nullptr);
    ref::CallFast<void>(kSetPath, dir.c_str());
    c.ctx.diskPrefix = VcString(uint32_t(kResourcePath));
    uint8_t* lods = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(ref::addr::kLodArray)));
    auto hideLods = [&](bool hide, uint32_t* saved) {
        for (int i = 0; i < 8; ++i) {
            uint8_t* opened = lods + i * ref::addr::kLodStride + 4 + 0x104;  // LODFile::opened
            if (hide) {
                std::memcpy(&saved[i], opened, 4);
                std::memset(opened, 0, 4);
            } else {
                std::memcpy(opened, &saved[i], 4);
            }
        }
    };
    auto original = [&](const char* key) {
        std::vector<uint8_t> out;
        for (int l = 0; l < LodSet::kLodCount && out.empty(); ++l) {
            const LodArchive& lod = c.set.Lod(l);
            if (!lod.IsOpen()) continue;
            for (size_t e = 0; e < lod.Entries().size(); ++e)
                if (_stricmp(lod.Entries()[e].name, key) == 0) {
                    lod.Read(int(e), out);
                    break;
                }
        }
        return out;
    };
    auto purge = [&](const char* key) {
        RefPurge(key);
        for (int guard = 0; guard < 100; ++guard) {
            ResourceItem* it = c.cache.Find(key);
            if (!it || !c.cache.Erase(it)) break;
        }
    };
    struct Job {
        TextInit init;
        ref::Addr fn;
        const char* key;
        bool table;
        const std::vector<Seg>* segA;
        const std::vector<Seg>* segB;
        TextFileId file;
        TextTableId tab;
    };
    std::vector<Job> jobs;
    for (const FileCheck& f : Files()) jobs.push_back({f.init, f.fn, f.key, false, &f.segs, nullptr, f.id, TextTableId::Count});
    for (const TableCheck& t : Tables()) jobs.push_back({t.init, t.fn, t.key, true, &t.a, &t.b, TextFileId::Count, t.id});
    std::mt19937 rng(606);
    int runs = 0, failures = 0, refused = 0;
    for (const Job& j : jobs) {
        const std::vector<uint8_t> orig = original(j.key);
        if (orig.empty()) continue;
        // The lines (each with its CR LF).
        std::vector<std::string> lines;
        {
            std::string cur;
            for (uint8_t b : orig) {
                cur += char(b);
                // A line is what ends with CR LF (a bare LF stays inside: quoted cells hold them, Credits.txt).
                if (b == '\n' && cur.size() >= 2 && cur[cur.size() - 2] == '\r') { lines.push_back(cur); cur.clear(); }
            }
            if (!cur.empty()) lines.push_back(cur + "\r\n");
        }
        for (int v = 0; v < 7; ++v) {
            std::string text;
            if (v == 1) {
                text.clear();  // empty
            } else if (v == 2 || v == 3) {
                const size_t keep = lines.empty() ? 0 : rng() % lines.size();
                for (size_t i = 0; i < keep; ++i) text += lines[i];
            } else if (v == 4) {
                for (const std::string& l : lines) {
                    std::string m = l;
                    if (rng() % 3 == 0)
                        for (char& ch : m)
                            if (ch == '\t') ch = ' ';
                    text += m;
                }
            } else if (v == 6) {
                for (const std::string& l : lines) text += rng() % 4 == 0 ? std::string("\r\n") : l;  // empty rows
            } else if (v == 5) {
                for (const std::string& l : lines) text += l;
                for (int i = 0, n = 1 + int(rng() % 20); i < n; ++i) text += "extra\tline " + std::to_string(i) + "\r\n";
            }
            purge(j.key);
            const std::string file = dir + j.key;
            uint32_t savedOpened[8];
            if (v == 0) {
                hideLods(true, savedOpened);
                c.ctx.lods = &none;
            } else {
                FILE* fp = std::fopen(file.c_str(), "wb");
                if (!fp) continue;
                std::fwrite(text.data(), 1, text.size(), fp);
                std::fclose(fp);
            }
            // Ours first: with the file there, a refusal is a read past the line or row vector in the original
            // (the loaders do not check the counts: undefined), which is not run.
            const bool ours = h3::game::RunTextInit(j.init, c.ctx, c.exe, c.data, c.texts);
            const bool skip = v != 0 && !ours;
            if (std::getenv("H3_TEXTS_TRACE")) { std::printf("    %s v%d ours %d\n", j.key, v, int(ours)); std::fflush(stdout); }
            const bool theirs = skip ? false : ref::CallFast<uint8_t>(j.fn) != 0;
            refused += skip;
            if (v == 0) {
                hideLods(false, savedOpened);
                c.ctx.lods = &c.set;
            } else {
                std::remove(file.c_str());
            }
            if (skip) {
                purge(j.key);
                continue;
            }
            ++runs;
            failures += !theirs;
            const std::string what = std::string(j.key) + " variant " + std::to_string(v);
            if (theirs != ours) {
                c.Fail(what + ": result " + std::to_string(theirs) + "/" + std::to_string(ours));
            } else if (theirs) {
                if (!j.table) {
                    c.Segs(*j.segA, c.texts.File(j.file).lines, what);
                } else {
                    c.Segs(*j.segA, c.texts.Table(j.tab).a, what + ".a");
                    c.Segs(*j.segB, c.texts.Table(j.tab).b, what + ".b");
                }
            }
            purge(j.key);
        }
    }
    RemoveDirectoryA(dir.c_str());
    difftexts::RestoreImageTexts(c.exe);  // the files were purged: no text table points into them
    if (hadPath)
        ref::CallFast<void>(kSetPath, oldPath.c_str());
    else
        std::memcpy(path, savedPath, 16);
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(a::kHighScoreMgr))), &zero, 4);
    std::printf("  loader runs %d, failed loads %d, missing-resource boxes %d, refused (short) %d\n", runs, failures,
                g_missingBoxes, refused);
    CHECK(runs > 50);
    CHECK_EQ(c.bad, 0);
}

// Integration diff test of the earlySetup data chain (h3/game/database.h): 57 steps in the original's order and
// initializeCampaignMapTraitsTable on both sides; after each step, the result and the resource cache state for all
// involved files (whether the resource exists and its ref). Table contents are checked by Diff_Traits/Diff_Texts.
#include <cstring>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/game/database.h"
#include "test.h"

using namespace h3::res;
using h3::game::EarlySetupStep;

namespace {
bool Eng() { return ref::CurrentBuild() != ref::Build::Rus; }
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

// Original functions for steps 1..57 (fastcall() -> u8; #25 is void).
const ref::Addr kStep[58] = {
    {0, 0},
    {0x5b9460, 0x5b9540}, {0x5b9480, 0x5b9560}, {0x56c6b0, 0x56c3e0}, {0x5b94c0, 0x5b95a0}, {0x49dd50, 0x49de80},
    {0x49dd70, 0x49dea0}, {0x49ddb0, 0x49dee0}, {0x4b8110, 0x4b8220}, {0x5b94f0, 0x5b95d0}, {0x5b9540, 0x5b9620},
    {0x5b9610, 0x5b96f0}, {0x5b9640, 0x5b9720}, {0x5b9680, 0x5b9760}, {0x5b96b0, 0x5b9790}, {0x5b96e0, 0x5b97c0},
    {0x5b9730, 0x5b9810}, {0x5b9760, 0x5b9840}, {0x47a460, 0x47aae0}, {0x405cb0, 0x405cd0}, {0x49dd50, 0x49de80},
    {0x49dd70, 0x49dea0}, {0x49ddb0, 0x49dee0}, {0x4b8110, 0x4b8220}, {0x47abc0, 0x47b240}, {0x41b6b0, 0x41b5c0},
    {0x44ca20, 0x44d2d0}, {0x59e390, 0x59e520}, {0x4e6850, 0x4e6530}, {0x4e69d0, 0x4e66b0}, {0x4d74b0, 0x4d71c0},
    {0x4e6bc0, 0x4e68a0}, {0x5c18c0, 0x5c1ca0}, {0x577dd0, 0x577a70}, {0x577e00, 0x577aa0}, {0x577e30, 0x577ad0},
    {0x405d10, 0x405d30}, {0x462570, 0x462b20}, {0x5b9c20, 0x5b9d00}, {0x50ca00, 0x50c6d0}, {0x5b97c0, 0x5b98a0},
    {0x5b9850, 0x5b9930}, {0x5b98e0, 0x5b99c0}, {0x5b9970, 0x5b9a50}, {0x4d7410, 0x4d7120}, {0x5b99f0, 0x5b9ad0},
    {0x5b9a30, 0x5b9b10}, {0x5b9a60, 0x5b9b40}, {0x5b9a90, 0x5b9b70}, {0x5b9ac0, 0x5b9ba0}, {0x5b9b00, 0x5b9be0},
    {0x5b9b30, 0x5b9c10}, {0x5b9b70, 0x5b9c50}, {0x5b9bb0, 0x5b9c90}, {0x5b9bf0, 0x5b9cd0}, {0x5fff20, 0x600150},
    {0x5ba030, 0x5ba110}, {0x45de30, 0x45e3e0}};
constexpr ref::Addr kMapTraits = {0x45dac0, 0x45e070};
constexpr ref::Addr kArtMasksCtor = {0x44c8d0, 0x44d180}, kArtCombosCtor = {0x44c630, 0x44cee0};
constexpr ref::Addr kHighScoreMgr = {0x69941c, 0x698444};

const char* const kKeys[] = {
    "genrltxt.txt", "campbttn.txt", "seerhut.txt", "mineevnt.txt", "advevent.txt", "artevent.txt", "randsign.txt",
    "randtvrn.txt", "regions.txt", "CampHigh.txt", "terrname.txt", "objnames.txt", "restypes.txt", "minename.txt",
    "plcolors.txt", "priskill.txt", "skilllev.txt", "crbanks.txt", "crgen1.txt", "crgen4.txt", "crtraits.txt",
    "artraits.txt", "artslots.txt", "sptraits.txt", "hotraits.txt", "hctraits.txt", "ballist.txt", "movement.txt",
    "sstraits.txt", "building.txt", "vcdesc.txt", "lcdesc.txt", "turndur.txt", "xtrainfo.txt", "walls.txt", "Help.txt",
    "cranim.txt", "bldgneut.txt", "bldgspec.txt", "dwelling.txt", "townname.txt", "HeroSpec.txt", "HeroBios.txt",
    "CastInfo.txt", "TvrnInfo.txt", "HallInfo.txt", "TCommand.txt", "Overview.txt", "HeroScrn.txt", "CampDiag.txt",
    "Credits.txt", "TentColr.txt", "jktext.txt", "Arraytxt.txt", "CmpMusic.txt", "camptext.txt"};
}  // namespace

TEST(Diff_EarlySetupData) {
    LodSet set;
    const std::string dataDir = test::OriginalDir() + "/Data";
    set.Open(dataDir);
    if (!set.Lod(0).IsOpen()) SKIP("no game data");
    ExeImage exe;
    if (!exe.Open(ref::ExePath())) SKIP("no exe");
    ref::InitRefLods(dataDir);
    ref::InitRefResourceManager();
    ref::SetRefMode(3);
    ResourceCache cache;
    ResourceContext ctx;
    ctx.cache = &cache;
    ctx.lods = &set;
    ctx.mode = 3;
    const h3::game::ExeLayout layout = ref::ExeFor<h3::game::ExeLayout>();
    h3::game::GameDatabase db;

    for (const char* k : kKeys) RefPurge(k);
    // Before earlySetup the game has already run static constructors (_cinit) and initMainClasses (highScoreManager).
    ref::CallCdecl<void>(kArtMasksCtor);
    ref::CallCdecl<void>(kArtCombosCtor);
    std::vector<uint8_t> highScores(0x8d4, 0);
    const uint32_t mgr = uint32_t(uintptr_t(highScores.data()));
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &mgr, 4);

    int bad = 0;
    auto compareCache = [&](const std::string& when) {
        for (const char* k : kKeys) {
            void* theirs = RefCached(k);
            const ResourceItem* ours = cache.Find(k);
            if ((theirs != nullptr) != (ours != nullptr) || (theirs && RefRefs(theirs) != ours->Refs())) {
                if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, when + ": " + k + " ref " + (theirs ? std::to_string(RefRefs(theirs)) : "-") +
                                                       " vs " + (ours ? std::to_string(ours->Refs()) : "-"));
                return;
            }
        }
    };
    for (int s = int(EarlySetupStep::GeneralText); s <= int(EarlySetupStep::Last); ++s) {
        bool theirs = true;
        if (s == int(EarlySetupStep::ObjectTypes)) ref::CallFast<void>(kStep[s]);
        else theirs = ref::CallFast<uint8_t>(kStep[s]) != 0;
        const bool ours = h3::game::RunEarlySetupStep(EarlySetupStep(s), ctx, exe, layout, db);
        if ((theirs != ours || !ours) && bad++ < 8) test::Fail(__FILE__, __LINE__, "step " + std::to_string(s) + ": result");
        compareCache("after step " + std::to_string(s));
    }
    const bool theirs = ref::CallFast<uint8_t>(kMapTraits) != 0;
    const bool ours = h3::game::RunTextInit(h3::game::TextInit::CampaignMapTraits, ctx, exe, layout.texts, db.texts);
    CHECK(theirs && ours);
    compareCache("after MapTraits");

    int held = 0;
    for (const char* k : kKeys) held += cache.Find(k) != nullptr;
    std::printf("  57 steps + MapTraits: %d files cached (walls %s, HeroSpec %s), creatures %zu, artifacts %zu, spells %zu\n",
                held, db.wallsTxt ? "held" : "no", db.heroSpecTxt ? "held" : "no", db.creatures.size(),
                db.artifacts.size(), db.spells.size());

    for (const char* k : kKeys) RefPurge(k);
    const uint32_t zero = 0;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(uint32_t(kHighScoreMgr))), &zero, 4);
    CHECK_EQ(bad, 0);
}

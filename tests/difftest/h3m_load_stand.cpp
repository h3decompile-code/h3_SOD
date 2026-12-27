#include "difftest/h3m_load_stand.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "h3/map/game_setup.h"
#include "h3/map/h3m_objects.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"

namespace h3mtest {

namespace {
constexpr uint32_t kShrines = 0x04;          // game -> disabledShrines
constexpr uint32_t kDisabledSpells = 0x4a;   // game -> disabledSpells
constexpr uint32_t kBannedSkills = 0x4e658;  // game -> bannedSkills
constexpr uint32_t kRumors = 0x4e648;        // game -> vector<TRumour> (0x14)
constexpr uint32_t kGrail = 0x1f690;         // game -> grail {x, y, z, radius}
constexpr uint32_t kCampaignMapIndex = 0x1f45a, kBigCampaignIndex = 0x1f45c, kIsDead = 0x1f636;
}  // namespace

LoadMapStand::LoadMapStand(MapStand& stand) : st(stand) {
    if (!st.Ready()) return;
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    if (ref::CallFast<uint8_t>(a::kInitArtifacts) != 1 || ref::CallFast<uint8_t>(a::kInitSpells) != 1) return;
    traits = std::make_unique<TraitTables>();
    ref::CallFast<void>(t::kInitObjTypes);
    if (ref::CallFast<uint8_t>(t::kInitAdvObjNames) != 1) return;
    if (!InitSeerHutTexts(st, texts)) return;  // empties the image's name list first (see Diff_H3m_Events)
    if (!ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox))) return;
    creatures = ImageCreatures();
    if (!DwellingTablesMatch()) return;
    arts = ArtifactsWithNames(*traits);
    types.resize(h3::game::kObjectTypeCount);
    const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) types[size_t(i)].id = I32At(settings + 0x10 * i + 8);
    objNames.resize(h3::game::kObjectTypeCount);
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) {
        const char* n = reinterpret_cast<const char*>(Ptr(At<const uint8_t>(t::kObjNames) + 4 * i));
        objNames[size_t(i)] = n ? n : "";
    }

    g = NewGame();
    MapStand::Use(g);
    fm = g + o::kFullMap;
    lists = Lists{g, fm};
    uint8_t* resError = At<uint8_t>(o::kResError);
    std::memcpy(savedResError, resError, 5);
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecordResError) - (uint32_t(o::kResError) + 5));
    resError[0] = 0xE9;
    std::memcpy(resError + 1, &rel, 4);
    // loadMap closes the pathfinder: a zeroed object.
    pathfinder.assign(0x100, 0);
    std::memcpy(&savedPathfinder, At<void>(a::kPathfinder), 4);
    const uint32_t pf = uint32_t(uintptr_t(pathfinder.data()));
    std::memcpy(At<void>(a::kPathfinder), &pf, 4);
    ready = LoadLibraries(st, fm, registry, library);
}

LoadMapStand::~LoadMapStand() {
    if (!g) return;
    ResetDefs();
    PurgeRefCache("objnames.txt");
    PurgeRefCache("seerhut.txt");
    std::memcpy(At<uint8_t>(o::kResError), savedResError, 5);
    std::memcpy(At<void>(a::kPathfinder), &savedPathfinder, 4);
    for (int k = 0; k < kPlayerCount; ++k) At<int32_t>(o::kLobbyHeroes)[k] = -1;
    MapStand::Use(st.gameObj.data());
    // The image's game object goes with the stand (game::~game, GOG 0x4ce5b0: its map, lists, strings), as at the
    // program's end: the last map of each test stayed in the image's heap before (megabytes per test; the one-process
    // full run ran out of address space). A destructor that faults over a state a case left leaves the object as is.
    constexpr ref::Addr kGameDtor = {0x4ce270, 0};
    const uint32_t fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(kGameDtor, static_cast<void*>(g)); });
    if (fault == 0)
        ref::CallCdecl<void>(ref::Addr{0x619bb0, 0x6195e0}, static_cast<void*>(g));  // free
    else if (std::getenv("H3_LEAK_TRACE"))
        std::printf("[leak] the stand's game::~game faulted (%08x at %08x)\n", fault, throwcatch::g_faultAt);
    g = fm = nullptr;
}

void LoadMapStand::ResetDefs() {
    for (h3::res::Def* d : ours.map.objects.templateDefs)
        if (d) st.rc.cache->Release(d);
    ours.map.objects.templateDefs.clear();
    const ImageVec dv = Vec(fm + 0x20, 4);
    for (size_t i = 0; i < dv.count; ++i)
        if (uint8_t* r = const_cast<uint8_t*>(Ptr(dv.At(i, 4))))
            ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], static_cast<void*>(r));
    std::memcpy(fm + 0x28, fm + 0x24, 4);
}

LoadMapStand::Result LoadMapStand::Load(const std::vector<uint8_t>& bytes, size_t variant, uint32_t seed, std::string* diff) {
    using namespace h3::map;
    diff->clear();
    // A NULL template DEF from the previous map would be released by readMapObjects (a crash in the original): start
    // without DEFs on both sides then.
    bool nullDef = false;
    for (h3::res::Def* def : ours.map.objects.templateDefs) nullDef = nullDef || def == nullptr;
    if (nullDef) ResetDefs();
    // The same state on both sides.
    ours.header = MapHeader{};
    ours.scenario = ScenarioState{};
    ours.scenario.heroMayBeHiredBy.fill(0xFF);
    if (resetHeroSetups)
        for (int i = 0; i < h3::game::kHeroCount; ++i) ResetHeroSetup(ours.scenario, i);
    ours.map.objects.grail = Grail{};  // not cleared by loadMap; compared only when a grail object sets it
    std::memset(g + kGrail, 0, 6);
    start = GameStart{};
    TableHeroClasses(start);
    for (int k = 0; k < kPlayerCount; ++k) {
        start.townType[size_t(k)] = int32_t((variant + 3 * size_t(k)) % 9);
        if (variant % 3 == 0 && k < 4) start.lobbyHeroes[size_t(k)] = int32_t((variant * 7 + size_t(k) * 13) % 156);
    }
    start.rus = ref::CurrentBuild() == ref::Build::Rus;
    mapKind = int32_t(variant % 3);
    uint8_t* hdr = g + a::kMapInfo;
    // The previous map's header and visibility records destroyed first (~NewSMapHeader GOG 0x45ad00,
    // game::clearEventRecords GOG 0x49d630; guarded): zeroing them leaked their strings, hero lists and records with
    // every map (tens of MB per test with H3_FULL). The game's constructor built the first header.
    throwcatch::CallGuarded([&] { ref::CallThis<void>(ref::Addr{0x45a9e0, 0}, static_cast<void*>(hdr)); });
    throwcatch::CallGuarded([&] { ref::CallThis<void>(ref::Addr{0x49d2a0, 0}, static_cast<void*>(g)); });
    std::memset(hdr, 0, kHeaderSize);
    ref::CallThis<void>(a::kHeaderCtor, static_cast<void*>(hdr));
    PutHeroState(g, ours.scenario, start);
    const ScenarioState& sc = ours.scenario;
    std::memcpy(g + kShrines, sc.disabledShrines.data(), sc.disabledShrines.size());
    std::memcpy(g + kDisabledSpells, sc.disabledSpells.data(), sc.disabledSpells.size());
    std::memcpy(g + o::kArtifactBanned, sc.artifactBanned.data(), sc.artifactBanned.size());
    std::memcpy(g + kBannedSkills, sc.bannedSkills.data(), sc.bannedSkills.size());
    std::memcpy(g + kRumors + 8, g + kRumors + 4, 4);
    std::memcpy(g + a::kMapKind, &mapKind, 4);
    g[kCampaignMapIndex] = uint8_t(st.ctx.campaignMapIndex);
    std::memcpy(g + kBigCampaignIndex, &st.ctx.bigCampaignIndex, 4);
    std::memcpy(g + kIsDead, st.ctx.isDead.data(), st.ctx.isDead.size());
    ref::SetRefMode(3);
    ClearLists(g, fm);
    lists.Mark();

    readsites::LogFile theirsFile(bytes, readLog);
    MemoryMapFile oursFile(bytes);
    const uint32_t filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
    LoadMapContext ctx;
    ctx.scenario.header = st.ctx;
    ctx.scenario.header.filePointer = filePointer;
    ctx.scenario.mapKind = mapKind;
    ctx.scenario.artifacts = &traits->arts;
    ctx.scenario.spells = &traits->spells;
    MapObjectsReadContext& mo = ctx.map.objects;
    mo.templates.lods = &st.set;
    mo.templates.types = &types;
    mo.templates.objectNames = &objNames;
    mo.templates.messages = &ourMessages;
    mo.resources = &st.rc;
    ObjectReadContext& oc = mo.objects;
    oc.spells = &traits->spells;
    oc.rng = &rng;
    oc.creatures = &creatures;
    oc.townTypes = start.townType;
    oc.resourceMode = 3;
    oc.mapKind = mapKind;
    oc.seerHut = &texts.seerHut;
    oc.artifacts = &arts;
    oc.start = &start;
    oc.filePointer = filePointer;
    ctx.map.library = &library;
    ourMessages.clear();
    ourResErrors.clear();
    g_messages.clear();
    g_resErrors.clear();
    st.rc.onMissing = [&](const char* func, int type, const char* n) {
        if (type == 0x40)
            ourMessages.push_back(std::string("\x01ResourceManager|ResourceManager::") + (func ? func : "") +
                                  " could not find the \"sprite\" resource \"" + (n ? n : "") + "\".");
        else
            ourResErrors.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (n ? n : ""));
    };
    ref::CallCdecl<void>(o::kSrand, seed);
    rng.Seed(seed);

    // Ours first: what we do not reproduce (a seer hut without a name divides by zero in the original) is not run on
    // the image.
    const int r = LoadMap(oursFile, ours, ctx);
    st.rc.onMissing = nullptr;
    if (r == kNotReproduced) {
        ResetDefs();
        return Result::NotReproduced;
    }
    const bool theirs = ref::CallThis<uint8_t>(a::kLoadMap, static_cast<void*>(g), static_cast<MapFile*>(&theirsFile)) != 0;
    std::string& d = *diff;
    if (theirs != (r == 0)) d = std::string("result ") + (theirs ? "true" : "false");
    else if (theirsFile.Position() != oursFile.Position()) d = "position";
    // The RNG: one draw on each side, then both reseeded alike so the states stay equal for what follows.
    else if (!rngtrace::SameRng(o::kRand, rng)) d = "RNG state";
    ref::CallCdecl<void>(o::kSrand, seed ^ 0x5bd1e995u);
    rng.Seed(seed ^ 0x5bd1e995u);
    const MapObjects& s = ours.map.objects;
    if (d.empty() && theirs) {
        d = CompareHeader(ours.header, hdr);
        if (d.empty()) d = CompareScenario(ours.scenario, g, false);
        if (d.empty()) {  // the hero state, without the stack bits of the hero objects' position words
            std::array<bool, h3::game::kHeroCount> maskPos{};
            for (const MapObject& ob : s.objects)
                if (ob.templateIndex < s.templates.size() && IsHero(s.templates[ob.templateIndex].type) &&
                    ob.setup < uint32_t(h3::game::kHeroCount))
                    maskPos[ob.setup] = true;
            d = CompareHeroState(g, ours.scenario, start, maskPos);
        }
        if (d.empty()) d = ComparePlacedCells(ours.map.body, fm);
        if (d.empty()) {  // templates (+42 of the file's templates is stack garbage), DEFs, objects, the library
            const ImageVec tv = Vec(fm, 0x44);
            if (tv.count != s.templates.size()) d = "template count";
            for (size_t i = 0; i < tv.count && d.empty(); ++i) {
                ObjectTemplate tp = s.templates[i];
                const uint8_t* e = tv.At(i, 0x44);
                if (int16_t(tp.index) == 0) tp.index = uint16_t(e[0x42] | e[0x43] << 8);
                if (!CompareTemplateFields(tp, e).empty()) d = "template " + std::to_string(i);
            }
            const ImageVec dv = Vec(fm + 0x20, 4);
            if (d.empty() && dv.count != s.templateDefs.size()) d = "DEF count";
            for (size_t i = 0; i < dv.count && d.empty(); ++i) {
                const uint8_t* rr = Ptr(dv.At(i, 4));
                const h3::res::Def* m = s.templateDefs[i];
                if ((rr == nullptr) != (m == nullptr) ||
                    (rr && (std::string(reinterpret_cast<const char*>(rr + 4), strnlen(reinterpret_cast<const char*>(rr + 4), 12)) !=
                                std::string(m->Name(), strnlen(m->Name(), 12)) ||
                            I32At(rr + 0x18) != m->Refs())))
                    d = "DEF " + std::to_string(i);
            }
            const ImageVec ov = Vec(fm + 0x10, 12);
            if (d.empty() && ov.count != s.objects.size()) d = "object count";
            for (size_t i = 0; i < ov.count && d.empty(); ++i) {
                const uint8_t* co = ov.At(i, 12);
                const MapObject& ob = s.objects[i];
                if (U32At(co) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                    uint16_t(co[8] | co[9] << 8) != ob.templateIndex || co[10] != ob.random)
                    d = "object " + std::to_string(i);
            }
            if (d.empty()) d = CompareLibraryIndex(library, fm);
            const ImageVec nm = Vec(At<const uint8_t>(o::kNoMaskList), 4);
            if (d.empty() && nm.count != s.noMaskTemplates.size()) d = "no-mask list";
            for (size_t i = 0; i < nm.count && d.empty(); ++i)
                if (I32At(nm.At(i, 4)) != s.noMaskTemplates[i]) d = "no-mask list";
            if (d.empty()) d = CompareLists(s, lists, ov.begin);
        }
        if (d.empty()) d = CompareEvents(ours.map.events, fm);
        if (d.empty()) {
            std::vector<std::string> mine;
            for (const std::string& m : ourMessages) mine.push_back(m[0] == '\x01' ? m.substr(1) : "Error!|" + m);
            if (mine != g_messages) d = "messages";
            else if (ourResErrors != g_resErrors) d = "resource errors";
        }
    }
    if (!d.empty()) {
        ResetDefs();
        return Result::Different;
    }
    return theirs ? Result::Same : Result::Failed;
}

}  // namespace h3mtest

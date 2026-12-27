// Diff test of the .h3m object readers (h3/map/h3m_objects.*, h3m_towns.*, h3m_quests.*, h3m_heroes.*, spec
// re/notes/h3m.md §5.4, §6): object by object on the test maps. The image reads with its own NewfullMap::readObject
// inside a game object made by the game's constructor; both sides start each object from the same RNG state and must
// end it in the same state. A type without a port would be read by the image only, our file following its position.
// readMapObjects as a whole runs with the library templates (objects.txt) on both sides and is followed by
// resolveRandomDwellings (h3/map/h3m_resolve.*).
#include <array>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/rng_trace.h"
#include "difftest/throw_catch.h"
#include "h3/game/hero_level.h"
#include "h3/game/town_data.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_library.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/mod/options.h"
#include "h3/map/h3m_resolve.h"
#include "h3/map/h3m_scenario.h"
#include "h3/map/h3m_towns.h"
#include "h3/res/exe_image.h"
#include "h3/res/gzip.h"
#ifdef H3_HD_STAND
#include "difftest/hd_options.h"
#endif
#include "test.h"

using namespace h3::map;
using namespace h3mtest;

namespace {

// readMapObjects as a whole on a stream of the map's templates and its objects of ported types (byte spans found by
// the per-object pass): templates, DEFs (names and cache refs), objects incl. the random byte, the no-mask list,
// messages, resource errors, every list, the cells and the RNG state afterwards.
struct WholeRun {
    MapObjects ours;  // templateDefs carry over between maps, as NewfullMap+0x20 does
    ObjectLibrary* library = nullptr;  // ours; the image's is at NewfullMap+0xDC
    std::vector<std::string> ourMessages, ourResErrors;
    size_t messages = 0, resErrors = 0, defs = 0;  // totals over the compared maps
    size_t resolved = 0, appended = 0;             // random dwellings resolved, library templates added to maps
    int resolveSkipped = 0;                        // maps whose resolve is not reproduced
    bool resetDefs = false;                        // the DEF lists went apart: the caller releases both
};

std::string CompareWhole(WholeRun& w, const std::vector<uint8_t>& stream, const Parsed& p, const std::vector<uint8_t>& bytes,
                         uint8_t* g, uint8_t* fm, Lists& lists, const ObjectReadContext& base, TemplateContext tctx,
                         h3::res::ResourceContext& rc, uint32_t seed) {
#ifdef H3_HD_STAND
    hdopt::ForgetDefaultDef();
#endif
    // The image: lists, templates and objects cleared as NewfullMap::read does; fresh cells.
    ClearLists(g, fm);
    for (uint32_t off : {0x00u, 0x10u}) std::memcpy(fm + off + 8, fm + off + 4, 4);
    lists.Mark();
    MemoryMapFile cellsFile(std::vector<uint8_t>(bytes.begin() + ptrdiff_t(p.bodyAt), bytes.end()));
    ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm), p.h.Size(), uint32_t(p.h.U8(0x1C)));
    for (int level = 0; level < (p.body.underground ? 2 : 1); ++level)
        ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm), static_cast<MapFile*>(&cellsFile), p.h.Size(), level);
    // Ours: fresh cells and lists, the DEFs of the previous map kept.
    MapBody body;
    {
        MemoryMapFile cf(std::vector<uint8_t>(bytes.begin() + ptrdiff_t(p.bodyAt), bytes.end()));
        InitMapBody(body, p.h.Size(), p.h.U8(0x1C));
        ReadMapLayer(cf, body, 0);
        if (body.underground) ReadMapLayer(cf, body, 1);
    }
    std::vector<h3::res::Def*> defs = std::move(w.ours.templateDefs);
    w.ours = MapObjects{};
    w.ours.templateDefs = std::move(defs);
    w.ourMessages.clear();
    g_messages.clear();
    g_resErrors.clear();
    w.ourResErrors.clear();
    // GetSprite reports a missing DEF through its own message box (0x559c20), not the common one (0x559750): our
    // onMissing renders the same text into the message list (a leading 0x01 byte marks a full "caption|text" entry).
    rc.onMissing = [&](const char* func, int type, const char* name) {
        if (type == 0x40)
            w.ourMessages.push_back(std::string("\x01ResourceManager|ResourceManager::") + (func ? func : "") +
                                    " could not find the \"sprite\" resource \"" + (name ? name : "") + "\".");
        else
            w.ourResErrors.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (name ? name : ""));
    };
    h3::Random rng;
    MapObjectsReadContext ctx;
    tctx.messages = &w.ourMessages;
    ctx.templates = tctx;
    ctx.resources = &rc;
    ctx.objects = base;
    ctx.objects.rng = &rng;
    ctx.objects.body = &body;
    if (w.library) ctx.rebuildIndex = [&] { return RebuildObjectTypeIndex(w.ours.templates, *w.library); };

    MemoryMapFile theirsFile(stream), oursFile(stream);
    ref::CallCdecl<void>(o::kSrand, seed);
    rng.Seed(seed);
    const int ours = ReadMapObjects(oursFile, w.ours, ctx);
    if (ours == kNotReproduced || ours == kObjectNotPorted) return "ours: not comparable (" + std::to_string(ours) + ")";
    const int theirs = ref::CallThis<int>(o::kReadMapObjects, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile), p.h.Version());
    rc.onMissing = nullptr;
    if (theirs != ours) return "result " + std::to_string(theirs) + " vs " + std::to_string(ours);
    if (theirsFile.Position() != oursFile.Position()) return "position";
    if (!rngtrace::SameRng(o::kRand, rng))
        return "RNG state";
    // Templates (the first n0 without +42: the original leaves stack garbage there for map templates; the library
    // templates appended by setObjectType carry their index), DEFs (names and cache refs), objects.
    size_t n0 = w.ours.templates.size();
    auto compareTemplates = [&]() -> std::string {
        const ImageVec tv = Vec(fm, 0x44);
        if (tv.count != w.ours.templates.size()) return "template count";
        for (size_t i = 0; i < tv.count; ++i) {
            ObjectTemplate t = w.ours.templates[i];
            const uint8_t* e = tv.At(i, 0x44);
            if (i < n0) t.index = uint16_t(e[0x42] | e[0x43] << 8);
            const std::string d = CompareTemplateFields(t, e);
            if (!d.empty()) return "template " + std::to_string(i) + ": " + d;
        }
        const ImageVec dv = Vec(fm + 0x20, 4);
        if (dv.count != w.ours.templateDefs.size()) return "DEF count";
        for (size_t i = 0; i < dv.count; ++i) {
            const uint8_t* r = Ptr(dv.At(i, 4));
            const h3::res::Def* m = w.ours.templateDefs[i];
            if ((r == nullptr) != (m == nullptr)) return "DEF " + std::to_string(i) + " presence";
            if (r && (std::string(reinterpret_cast<const char*>(r + 4), strnlen(reinterpret_cast<const char*>(r + 4), 12)) !=
                          std::string(m->Name(), strnlen(m->Name(), 12)) ||
                      I32At(r + 0x18) != m->Refs()))
                return "DEF " + std::to_string(i) + " name/ref: " +
                       std::string(reinterpret_cast<const char*>(r + 4), strnlen(reinterpret_cast<const char*>(r + 4), 12)) +
                       " " + std::to_string(I32At(r + 0x18)) + " vs " + m->Name() + " " + std::to_string(m->Refs()) +
                       " (template " + (i < w.ours.templates.size() ? w.ours.templates[i].defName : std::string("?")) + ")";
        }
        const ImageVec ov = Vec(fm + 0x10, 12);
        if (ov.count != w.ours.objects.size()) return "object count";
        for (size_t i = 0; i < ov.count; ++i) {
            const uint8_t* co = ov.At(i, 12);
            const MapObject& ob = w.ours.objects[i];
            if (U32At(co) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                uint16_t(co[8] | co[9] << 8) != ob.templateIndex || co[10] != ob.random)
                return "object " + std::to_string(i);
        }
        if (w.library) return CompareLibraryIndex(*w.library, fm);
        return {};
    };
    auto compareMessages = [&]() -> std::string {
        std::vector<std::string> mine;
        for (const std::string& m : w.ourMessages) mine.push_back(m[0] == '\x01' ? m.substr(1) : "Error!|" + m);
        if (mine != g_messages) {
            std::string d = "messages (" + std::to_string(g_messages.size()) + " vs " + std::to_string(mine.size()) + ")";
            for (size_t k = 0; k < mine.size() || k < g_messages.size(); ++k) {
                const std::string a = k < g_messages.size() ? g_messages[k] : "-", b = k < mine.size() ? mine[k] : "-";
                if (a != b) return d + ": [" + a + "] vs [" + b + "]";
            }
            return d;
        }
        if (w.ourResErrors != g_resErrors) return "resource errors";
        return {};
    };
    std::string d = compareTemplates();
    if (!d.empty()) return d;
    const ImageVec nm = Vec(At<const uint8_t>(o::kNoMaskList), 4);
    if (nm.count != w.ours.noMaskTemplates.size()) return "no-mask list";
    for (size_t i = 0; i < nm.count; ++i)
        if (I32At(nm.At(i, 4)) != w.ours.noMaskTemplates[i]) return "no-mask list";
    d = compareMessages();
    if (!d.empty()) return d;
    w.messages += g_messages.size();
    w.resErrors += g_resErrors.size();
    w.defs += Vec(fm + 0x20, 4).count;
    const uint8_t* cobj = Vec(fm + 0x10, 12).begin;
    d = CompareLists(w.ours, lists, cobj);
    if (d.empty()) d = CompareCellObjects(body, fm);
    if (!d.empty() || !w.library) return d;

    // resolveRandomDwellings on both sides (after the timed events in NewfullMap::read; they do not touch this state).
    n0 = w.ours.templates.size();
    const size_t defs0 = w.ours.templateDefs.size();
    rc.onMissing = [&](const char* func, int type, const char* name) {
        if (type == 0x40)
            w.ourMessages.push_back(std::string("\x01ResourceManager|ResourceManager::") + (func ? func : "") +
                                    " could not find the \"sprite\" resource \"" + (name ? name : "") + "\".");
        else
            w.ourResErrors.push_back(std::string(func ? func : "") + "|" + std::to_string(type) + "|" + (name ? name : ""));
    };
    ctx.objects.templates = &w.ours.templates;
    const int r = ResolveRandomDwellings(w.ours, *w.library, rc, ctx.objects);
    rc.onMissing = nullptr;
    if (r == kNotReproduced) {
        ++w.resolveSkipped;
        w.resetDefs = w.ours.templateDefs.size() != defs0;
        return {};
    }
    ref::CallThis<void>(o::kResolveDwellings, static_cast<void*>(fm));
    if (!rngtrace::SameRng(o::kRand, rng)) return "resolve: RNG state";
    d = compareTemplates();
    if (d.empty()) d = compareMessages();
    if (d.empty()) d = CompareLists(w.ours, lists, cobj);
    if (!d.empty()) return "resolve: " + d;
    w.resolved += w.ours.randomDwellings.size();
    w.appended += w.ours.templates.size() - n0;
    return {};
}

}  // namespace

TEST(Diff_H3m_Objects) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitArtifacts)), 1);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitSpells)), 1);
    ref::CallFast<void>(t::kInitObjTypes);
    CHECK_EQ(int(ref::CallFast<uint8_t>(t::kInitAdvObjNames)), 1);
    h3::game::GameTexts texts;
    CHECK(InitSeerHutTexts(st, texts));  // seer names and texts (seerhut.txt) for TSeerHut::read
    const size_t seerNames = texts.seerHut.names.size();
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    TraitTables traits;
    const std::vector<h3::game::CreatureInfo> creatures = ImageCreatures();
    CHECK(DwellingTablesMatch());
    const std::vector<h3::game::ArtifactInfo> arts = ArtifactsWithNames(traits);

    // Our template context from the image's tables (as in Diff_H3m_Templates).
    std::vector<h3::game::ObjectTypeTraits> types(h3::game::kObjectTypeCount);
    const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) types[size_t(i)].id = I32At(settings + 0x10 * i + 8);
    TemplateContext tctx;
    tctx.lods = &st.set;
    tctx.types = &types;

    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    Lists lists{g, fm};
    uint8_t* resError = At<uint8_t>(o::kResError);
    uint8_t savedResError[5];
    std::memcpy(savedResError, resError, 5);
    {
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecordResError) - (uint32_t(o::kResError) + 5));
        resError[0] = 0xE9;
        std::memcpy(resError + 1, &rel, 4);
    }
    std::vector<std::string> objNames(h3::game::kObjectTypeCount);
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) {
        const char* n = reinterpret_cast<const char*>(Ptr(At<const uint8_t>(t::kObjNames) + 4 * i));
        objNames[size_t(i)] = n ? n : "";
    }
    tctx.objectNames = &objNames;
    WholeRun whole;
    int wholeMaps = 0, wholeObjects = 0;
    std::array<int, 2> hackedCounts{};  // GF-IO13-B6: compared, refused
    int hackedNoMemory = 0;             // GF-IO13-B6: no block of the vector's size in the image's heap
    std::array<int, 2> zeroCounts{};    // ADV-F24: compared, refused
    int nullTemplateInserts = 0;        // ADV-F26: setObjectType on a never-allocated template list
    ObjectImageRegistry registry;
    ObjectLibrary library;
    CHECK(LoadLibraries(st, fm, registry, library));  // the library templates (objects.txt) on both sides
    whole.library = &library;
    {  // our town creature table equals the exe's
        bool same = true;
        for (int i = 0; i < h3::game::kTownTypeCount * 14; ++i)
            same = same && I32At(At<const uint8_t>(o::kTownCreatures) + 4 * i) == h3::game::kTownCreatures[i / 14][i % 14];
        CHECK(same);
    }

    const bool trace = std::getenv("H3_TRACE") != nullptr;  // print each object before the image reads it
    int bad = 0, read = 0, objects = 0, stopped = 0, roeQuests = 0;
    size_t towns = 0, customTowns = 0, townEvents = 0;
    std::vector<std::string> stops;
    std::map<int32_t, int> notPorted, compared, hutQuests, guardQuests, rewards;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        Parsed p;
        if (!ParseToObjects(bytes, traits, tctx, p)) continue;
        ++read;
        const std::string name = maps[mi].filename().string();
        const int32_t version = p.h.Version();

        // Image state for this map (the town state is set from ctx below).
        std::memcpy(g + o::kVersion, &version, 4);
        int32_t* size = At<int32_t>(a::kMapSize);
        size[0] = size[1] = p.h.Size();
        std::memcpy(g + 0x4a, p.scenario.disabledSpells.data(), p.scenario.disabledSpells.size());
        std::memcpy(g + 0x4e658, p.scenario.bannedSkills.data(), p.scenario.bannedSkills.size());
        // Players as after the lobby: town types varied per map, a lobby hero for players 0..3 on every third map, no
        // first heroes yet; hero classes from the hero table; setups and hero availability as loadMap left them.
        GameStart start;
        TableHeroClasses(start);
        for (int k = 0; k < kPlayerCount; ++k) {
            start.townType[size_t(k)] = int32_t((mi + size_t(k)) % 9);
            if (mi % 3 == 0 && k < 4) start.lobbyHeroes[size_t(k)] = int32_t((mi * 7 + size_t(k) * 13) % 156);
        }
        start.rus = ref::CurrentBuild() == ref::Build::Rus;
        PutHeroState(g, p.scenario, start);
        std::array<bool, h3::game::kHeroCount> maskPos{};
        std::memcpy(g + o::kArtifactBanned, p.scenario.artifactBanned.data(), p.scenario.artifactBanned.size());
        const size_t nt = p.templates.size();
        SetTemplates(fm, p.templates);
        ClearLists(g, fm);
        lists.Mark();
        {  // the image's cells (boats are placed into them)
            MemoryMapFile cells(std::vector<uint8_t>(bytes.begin() + ptrdiff_t(p.bodyAt), bytes.end()));
            ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm), p.h.Size(), uint32_t(p.h.U8(0x1C)));
            for (int level = 0; level < (p.body.underground ? 2 : 1); ++level)
                ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm), static_cast<MapFile*>(&cells), p.h.Size(), level);
        }

        MapObjects ours;
        h3::Random rng;
        ObjectReadContext ctx;
        ctx.templates = &p.templates;
        ctx.version = version;
        ctx.mapWidth = ctx.mapHeight = p.h.Size();
        ctx.spells = &traits.spells;
        ctx.scenario = &p.scenario;
        ctx.rng = &rng;
        ctx.body = &p.body;
        ctx.creatures = &creatures;
        // Random towns: the map's player slots, a town type per player and mapKind varying from map to map (mapKind 0
        // leaves Conflux out of the random choice).
        ctx.header = &p.h;
        for (size_t k = 0; k < 8; ++k) ctx.townTypes[k] = int32_t((mi + 3 * k) % 9);
        ctx.mapKind = int32_t(mi % 3);
        ctx.resourceMode = 3;
        SetTownState(g, ctx);
        start.townType = ctx.townTypes;  // playersInfo.townType: one game field for towns and heroes
        ctx.seerHut = &texts.seerHut;
        ctx.artifacts = &arts;
        ctx.artifactBanned = &p.scenario.artifactBanned;
        ctx.start = &start;
        const std::vector<uint8_t> rest(bytes.begin() + ptrdiff_t(p.objectsAt), bytes.end());
        MemoryMapFile theirsFile(rest), oursFile(rest);
        ctx.filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
        std::vector<uint8_t> cobj(12 * size_t(p.objectCount) + 12, 0);
        ours.objects.resize(p.objectCount);
        std::string diff;
        std::vector<std::pair<size_t, size_t>> spans;  // byte spans of the compared objects in rest
        auto type83 = [&](const MapObject& ob) { return ob.templateIndex < nt && p.templates[ob.templateIndex].type == 83; };
        for (uint32_t i = 0; i < p.objectCount && diff.empty(); ++i) {
            uint8_t* co = cobj.data() + 12 * i;
            std::memset(co, 0xFF, 7);
            co[8] = co[9] = 0xFF;
            MapObject& ob = ours.objects[i];
            const uint32_t seed = uint32_t(mi * 1000003u + i);
            ref::CallCdecl<void>(o::kSrand, seed);
            rng.Seed(seed);
            const size_t spanStart = oursFile.Position();
            const auto banned = p.scenario.artifactBanned;
            const int r = ReadMapObject(oursFile, ob, i, ours, ctx);
            if (r == kNotReproduced) {
                p.scenario.artifactBanned = banned;  // the image does not read this object
                ++stopped;
                // More seer huts than names: rand() % 0 in TSeerHut::read, the original crashes.
                const bool outOfNames = type83(ob) && ours.seerHuts.size() >= seerNames;
                const std::string type = ob.templateIndex < nt
                                             ? std::to_string(p.templates[ob.templateIndex].type) + "/" +
                                                   std::to_string(p.templates[ob.templateIndex].subtype)
                                             : "?";
                stops.push_back(name + " object " + std::to_string(i) + " type " + type +
                                (outOfNames ? " (more seer huts than names)" : " (not reproduced)"));
                break;
            }
            if (trace) {
                std::printf("  [trace] %s object %u type %d data", name.c_str(), i,
                            ob.templateIndex < nt ? p.templates[ob.templateIndex].type : -1);
                for (size_t k = oursFile.Position(); k < oursFile.Position() + 12 && k < rest.size(); ++k)
                    std::printf(" %02x", rest[k]);
                std::printf("\n");
                std::fflush(stdout);
            }
            const int theirs = ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                                  static_cast<void*>(co), version);
            const int32_t type = ob.templateIndex < nt ? p.templates[ob.templateIndex].type : -1;
            ++objects;
            if (r == kObjectNotPorted) {
                ++notPorted[type];
                oursFile.Seek(theirsFile.Position());
                if (theirs < 0) break;
                continue;
            }
            ++compared[type];
            if (theirs == 1) spans.push_back({spanStart, theirsFile.Position()});
            if (theirs != r) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(r);
            else if (theirsFile.Position() != oursFile.Position()) diff = "position";
            else if (theirs > 0 && (U32At(co) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                                    uint16_t(co[8] | co[9] << 8) != ob.templateIndex))
                diff = "object fields";
            else if (!rngtrace::SameRng(o::kRand, rng))
                diff = "random number state";
            if (diff.empty() && IsHero(type)) {  // the whole hero state after every hero, and the RNG
                if (ob.setup < uint32_t(h3::game::kHeroCount)) maskPos[ob.setup] = true;
                diff = CompareHeroState(g, p.scenario, start, maskPos);
                if (diff.empty() && !rngtrace::SameRng(o::kRand, rng)) diff = "random state";
            }
            if (!diff.empty()) diff = "object " + std::to_string(i) + " type " + std::to_string(type) + ": " + diff;
            if (theirs < 0) break;
        }
        if (diff.empty()) diff = CompareLists(ours, lists, cobj.data());
        if (diff.empty()) diff = CompareCellObjects(p.body, fm);
        if (diff.empty() && std::memcmp(g + o::kArtifactBanned, p.scenario.artifactBanned.data(), 144) != 0)
            diff = "artifactBanned";
        if (diff.empty()) diff = CompareHeroState(g, p.scenario, start, maskPos);
        if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + diff);
        for (const SeerHut& h : ours.seerHuts) {
            ++hutQuests[h.quest < 0 ? 0 : ours.quests[size_t(h.quest)].type];
            ++rewards[h.rewardType];
            roeQuests += version == kVersionRoE && h.quest >= 0;
        }
        for (const QuestGuard& q : ours.questGuards) ++guardQuests[q.quest < 0 ? 0 : ours.quests[size_t(q.quest)].type];
        if (diff.empty() && mi % 3 != 2) {  // readMapObjects as a whole on the templates and the ported objects
            // Every third map also gets a template with an unknown DEF (no .msk: default.msk and its message; no DEF: the
            // resource error and the fallback) and three artifacts that use it ("Invalid Object Referenced!").
            const bool extra = mi % 3 == 1;
            const uint32_t nt0 = U32At(bytes.data() + p.templatesAt);
            std::vector<uint8_t> stream;
            auto u32 = [&](uint32_t v) {
                for (int k = 0; k < 4; ++k) stream.push_back(uint8_t(v >> (8 * k)));
            };
            u32(nt0 + (extra ? 1 : 0));
            stream.insert(stream.end(), bytes.begin() + ptrdiff_t(p.templatesAt + 4), bytes.begin() + ptrdiff_t(p.objectsAt - 4));
            if (extra) {
                const char kName[] = "nosuchob.def";
                u32(12);
                stream.insert(stream.end(), kName, kName + 12);
                stream.insert(stream.end(), 12, 0xFF);    // passability, entrances
                stream.insert(stream.end(), 4, 0x01);     // terrains, group
                u32(5);                                   // artifact
                u32(0);
                stream.insert(stream.end(), {0x00, 0x00});
                stream.insert(stream.end(), 16, 0x00);
            }
            u32(uint32_t(spans.size()) + (extra ? 3 : 0));
            for (const auto& sp : spans) stream.insert(stream.end(), rest.begin() + ptrdiff_t(sp.first), rest.begin() + ptrdiff_t(sp.second));
            if (extra)
                for (uint8_t k = 0; k < 3; ++k) {
                    stream.insert(stream.end(), {uint8_t(3 + k), uint8_t(4 + k), 0});
                    u32(nt0);
                    stream.insert(stream.end(), 5, 0);
                    stream.push_back(0);  // no message and guards
                }
            const uint32_t m = uint32_t(spans.size()) + (extra ? 3 : 0);
            ObjectReadContext base = ctx;
            const std::string d = CompareWhole(whole, stream, p, bytes, g, fm, lists, base, tctx, st.rc, uint32_t(mi * 31 + 7));
            // A missing DEF leaves a NULL in the list, which the next readMapObjects would release (a crash in the
            // original): start the next map without DEFs on both sides then.
            bool nullDef = whole.resetDefs;
            whole.resetDefs = false;
            for (h3::res::Def* def : whole.ours.templateDefs) nullDef = nullDef || def == nullptr;
            if (nullDef) {
                for (h3::res::Def* def : whole.ours.templateDefs)
                    if (def) st.rc.cache->Release(def);
                whole.ours.templateDefs.clear();
                const ImageVec dv = Vec(fm + 0x20, 4);
                for (size_t i = 0; i < dv.count; ++i)
                    if (uint8_t* r = const_cast<uint8_t*>(Ptr(dv.At(i, 4))))
                        ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], static_cast<void*>(r));
                std::memcpy(fm + 0x28, fm + 0x24, 4);
            }
            if (d.rfind("ours: not comparable", 0) != 0) {
                ++wholeMaps;
                wholeObjects += int(m);
                if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + " (readMapObjects): " + d);
            }
            // ADV-F24: a map with no object templates and no objects, and one with its templates but no objects, read
            // right after a non-empty map (the vectors' buffers non-NULL but emptied by read's clear()): resize(0) takes
            // the "list at least n long" arm and erases nothing.
            if (mi % 6 == 0 && !extra && !nullDef && d.empty()) {
                const std::vector<uint8_t> templates(bytes.begin() + ptrdiff_t(p.templatesAt + 4),
                                                     bytes.begin() + ptrdiff_t(p.objectsAt - 4));
                for (const bool keepTemplates : {false, true}) {
                    stream.clear();
                    u32(keepTemplates ? nt0 : 0);
                    if (keepTemplates) stream.insert(stream.end(), templates.begin(), templates.end());
                    u32(0);
                    const std::string z = CompareWhole(whole, stream, p, bytes, g, fm, lists, base, tctx, st.rc,
                                                       uint32_t(mi * 31 + 9));
                    ++zeroCounts[z.rfind("ours: not comparable", 0) == 0 ? 1 : 0];
                    if (!z.empty() && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, name + " (ADV-F24 zero " +
                                                           (keepTemplates ? "objects" : "templates and objects") + "): " + z);
                    // ADV-F26: setObjectType on a map whose template list was never allocated (a fresh process loading
                    // a save with no templates and no objects: loadMapObjects leaves the buffer NULL). The image's
                    // m_objectTypes gets begin = end = capacity = NULL (the emptied buffer leaks); size() takes its
                    // NULL arm (GOG 0x505ffd): index 0, push_back. Ours: an empty std::vector. A dig's hole (type
                    // 124, subtype 0, any terrain) and a random monster's placement type (54) are inserted.
                    if (!keepTemplates && z.empty() && ref::CurrentBuild() == ref::Build::Gog) {
                        constexpr ref::Addr kSetObjectType = {0x506570, 0};  // thiscall (CObject*, type, subtype, terrain)
                        std::memset(fm + 4, 0, 12);
                        std::string f26;
                        for (const auto& [type, subtype] : {std::pair{124, 0}, std::pair{54, int32_t(mi % 118)}}) {
                            std::vector<uint8_t> co(12, 0xFF);
                            MapObject ob;
                            const int r26 = SetObjectType(ob, type, subtype, -1, whole.ours, library, st.rc);
                            if (r26 == kNotReproduced) {  // no library record: the image would take entry -1
                                if (type == 54) continue;
                                f26 = "ours refused type " + std::to_string(type);
                                break;
                            }
                            ref::CallThis<void>(kSetObjectType, static_cast<void*>(fm), static_cast<void*>(co.data()),
                                                type, subtype, -1);
                            const ImageVec tv = Vec(fm, 0x44);
                            if (uint16_t(co[8] | co[9] << 8) != ob.templateIndex) f26 = "the object's template index";
                            else if (tv.count != whole.ours.templates.size()) f26 = "template count";
                            else if (Vec(fm + 0x20, 4).count != whole.ours.templateDefs.size()) f26 = "DEF count";
                            else f26 = CompareTemplateFields(whole.ours.templates.back(), tv.At(tv.count - 1, 0x44));
                            if (f26.empty()) f26 = CompareLibraryIndex(library, fm);
                            if (!f26.empty()) break;
                            ++nullTemplateInserts;
                        }
                        if (!f26.empty() && bad++ < 8)
                            test::Fail(__FILE__, __LINE__, name + " (ADV-F26 setObjectType, no template buffer): " + f26);
                    }
                }
            }
            // GF-IO13-B6: a hacked template count on the map's templates with nothing after them, and a hacked object
            // count after them with no objects: up to the 64 MB block both sides resize and fail at the short read
            // (-1, the vectors resized, compared); past it, and at counts whose size wraps, ours refuses
            // (kNotReproduced: the image is not run).
            if (mi % 6 == 0 && !extra && !nullDef) {
                const std::vector<uint8_t> templates(bytes.begin() + ptrdiff_t(p.templatesAt + 4),
                                                     bytes.begin() + ptrdiff_t(p.objectsAt - 4));
                for (const bool objectsCount : {false, true})
                    for (const uint32_t count : {0x10000u, objectsCount ? 0x555555u : 0xF0F0Fu,
                                                 objectsCount ? 0x555556u : 0xF0F10u, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
                        stream.clear();
                        u32(objectsCount ? nt0 : count);
                        stream.insert(stream.end(), templates.begin(), templates.end());
                        if (objectsCount) u32(count);
                        // Ours starts from no templates (CompareWhole's fresh MapObjects); the image's vector still
                        // holds the previous map's, which the failed template past the stream's end would show (resize
                        // keeps existing entries): emptied (end = begin, the old strings leaked).
                        if (!objectsCount) std::memcpy(fm + 8, fm + 4, 4);
                        // The image's resize allocates the whole vector at once (0x44 a template, 12 an object; the
                        // compared counts take just under 64 MB) and keeps it as the vector's capacity: those blocks
                        // are released after each case (below). Should the image's heap still have no such block,
                        // operator new returns NULL and the copy constructor writes to NULL + 0x44 (GOG 0x4d3ba9),
                        // which is the process's address space, not the map: a probe of the same size first; without
                        // the block the case is not run (counted apart).
                        constexpr ref::Addr kDelete = {0x60b0f0, 0x60a190};  // cdecl operator delete
                        if (count <= (objectsCount ? 0x555555u : 0xF0F0Fu)) {
                            void* probe = ref::CallCdecl<void*>(o::kNew, unsigned(count * (objectsCount ? 12u : 0x44u)));
                            if (!probe) {
                                ++hackedNoMemory;
                                continue;
                            }
                            ref::CallCdecl<void>(kDelete, probe);
                        }
                        std::string h = CompareWhole(whole, stream, p, bytes, g, fm, lists, base, tctx, st.rc,
                                                           uint32_t(mi * 31 + 11));
                        // The resized vectors' blocks given back on both sides (in an H3_FULL run they starved the
                        // image's heap for the cases and the tests after): the image's template and object vectors
                        // (NewfullMap+0x00 / +0x10: begin, end, capacity at +4, +8, +0xc) when their capacity passed
                        // 1 MB - the entries past the map's own are empty strings and plain records, the map's
                        // templates' strings leak - and ours emptied (CompareWhole starts from fresh lists).
                        for (const uint32_t off : {0x00u, 0x10u}) {
                            uint8_t* v = fm + off;
                            const uint32_t begin = U32At(v + 4), capacity = U32At(v + 12);
                            if (begin && capacity - begin > 0x100000u) {
                                ref::CallCdecl<void>(kDelete, reinterpret_cast<void*>(uintptr_t(begin)));
                                std::memset(v + 4, 0, 12);
                            }
                        }
                        std::vector<ObjectTemplate>().swap(whole.ours.templates);
                        std::vector<MapObject>().swap(whole.ours.objects);
                        // The entries resize adds copy a default-constructed CObjectType (an empty constructor:
                        // homm3-decomp include/mapcell.h:733), a stack temporary: past its name string the first
                        // template not read (index nt0, where the stream ends) holds stack garbage in the image.
                        const std::string garbage = "template " + std::to_string(nt0) + ": ";
                        if (!objectsCount && h.rfind(garbage, 0) == 0 && h != garbage + "name") h.clear();
                        const bool refused = h.rfind("ours: not comparable", 0) == 0;
                        const bool expectRefused = count > (objectsCount ? 0x555555u : 0xF0F0Fu);
                        ++hackedCounts[refused ? 1 : 0];
                        if ((refused != expectRefused || (!refused && !h.empty())) && bad++ < 8)
                            test::Fail(__FILE__, __LINE__, name + " (GF-IO13-B6 " +
                                                               (objectsCount ? "object" : "template") + " count " +
                                                               std::to_string(count) + "): " + (h.empty() ? "compared" : h));
                    }
            }
        }
        towns += ours.townSetups.size();
        townEvents += ours.townEvents.size();
        for (const TownSetup& t : ours.townSetups) customTowns += t.customBuildings != 0;
    }
    PurgeRefCache("objnames.txt");
    PurgeRefCache("seerhut.txt");
    std::memcpy(resError, savedResError, 5);
    {  // release the template DEFs the image holds, so later tests start with its cache as before
        const ImageVec dv = Vec(fm + 0x20, 4);
        for (size_t i = 0; i < dv.count; ++i)
            if (uint8_t* r = const_cast<uint8_t*>(Ptr(dv.At(i, 4))))
                ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], static_cast<void*>(r));
        std::memcpy(fm + 0x28, fm + 0x24, 4);
    }
    for (int k = 0; k < kPlayerCount; ++k) At<int32_t>(o::kLobbyHeroes)[k] = -1;
    MapStand::Use(st.gameObj.data());
    std::printf("  readMapObjects as a whole: %d maps, %d objects, %zu DEFs, %zu messages, %zu resource errors\n"
                "  resolveRandomDwellings: %zu random dwellings, %zu library templates added, %d maps not reproduced\n",
                wholeMaps, wholeObjects, whole.defs, whole.messages, whole.resErrors, whole.resolved, whole.appended,
                whole.resolveSkipped);
    std::printf("  GF-IO13-B6 hacked counts: %d compared, %d refused, %d without the image's memory\n", hackedCounts[0],
                hackedCounts[1], hackedNoMemory);
    std::printf("  ADV-F24 zero templates/objects: %d compared, %d refused; ADV-F26: %d inserts without a template buffer\n",
                zeroCounts[0], zeroCounts[1], nullTemplateInserts);
    CHECK(zeroCounts[0] > 0);
    if (ref::CurrentBuild() == ref::Build::Gog) CHECK(nullTemplateInserts > 0);
    std::string types1, types2;
    for (const auto& kv : compared) types1 += " " + std::to_string(kv.first) + ":" + std::to_string(kv.second);
    for (const auto& kv : notPorted) types2 += " " + std::to_string(kv.first) + ":" + std::to_string(kv.second);
    std::printf("  %d maps, %d objects, %d maps stopped at a case not reproduced\n  compared by type:%s\n  not ported:%s\n",
                read, objects, stopped, types1.c_str(), types2.c_str());
    std::printf("  town setups %zu (%zu with custom buildings), town events %zu\n", towns, customTowns, townEvents);
    auto join = [](const std::map<int32_t, int>& m) {
        std::string s;
        for (const auto& kv : m) s += " " + std::to_string(kv.first) + ":" + std::to_string(kv.second);
        return s;
    };
    std::printf("  seer hut quests by type (0: none):%s (RoE artifact quests with default texts: %d)\n"
                "  seer hut rewards by type:%s\n  quest guard quests by type:%s\n",
                join(hutQuests).c_str(), roeQuests, join(rewards).c_str(), join(guardQuests).c_str());
    for (const std::string& s : stops) std::printf("  stopped: %s\n", s.c_str());
    CHECK_EQ(bad, 0);
}

// resolveRandomDwellings on synthetic state: random dwellings with faction masks of every bit pattern (also the sign
// bit), levels in and out of 0..13 (also min > max and negative), links to present, repeated and missing towns with
// town types in and out of 0..8, owners, objects across the map; the library entries of dwellings 17 and 20 unused or
// already pointing at map templates of random sizes and masks (also wider than the 8×6 mask).
TEST(Diff_H3m_ResolveSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    const std::vector<h3::game::CreatureInfo> creatures = ImageCreatures();
    CHECK(DwellingTablesMatch());
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    Lists lists{g, fm};
    ObjectImageRegistry registry;
    ObjectLibrary library;
    CHECK(LoadLibraries(st, fm, registry, library));
    for (size_t t = 0; t < library.size(); ++t) {  // no map templates yet: every index 0xFFFF, as after a rebuild
        const ImageVec v = Vec(fm + o::kLibrary + 0x10 * t, 0x44);
        for (size_t j = 0; j < v.count; ++j) {
            library[t][j].index = 0xFFFF;
            std::memset(const_cast<uint8_t*>(v.At(j, 0x44)) + 0x42, 0xFF, 2);
        }
    }
    g_messages.clear();
    auto releaseDefs = [&](std::vector<h3::res::Def*>& ours) {
        for (h3::res::Def* d : ours)
            if (d) st.rc.cache->Release(d);
        ours.clear();
        const ImageVec dv = Vec(fm + 0x20, 4);
        for (size_t i = 0; i < dv.count; ++i)
            if (uint8_t* r = const_cast<uint8_t*>(Ptr(dv.At(i, 4))))
                ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(r))[1], static_cast<void*>(r));
        std::memcpy(fm + 0x28, fm + 0x24, 4);
    };
    std::vector<h3::res::Def*> none;
    releaseDefs(none);
    auto setVec = [](uint8_t* v, const uint8_t* b, size_t bytes) {
        const uint32_t pb = uint32_t(uintptr_t(b)), pe = uint32_t(uintptr_t(b + bytes));
        std::memcpy(v + 4, &pb, 4);
        std::memcpy(v + 8, &pe, 4);
        std::memcpy(v + 12, &pe, 4);
    };
    auto alloc = [](size_t bytes) {
        uint8_t* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(o::kNew, unsigned(bytes + 4)));
        std::memset(p, 0, bytes + 4);
        return p;
    };

    std::mt19937 rng(216);
    auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
    int bad = 0, runs = 0, compared = 0, skipped = 0;
    size_t dwellings = 0, appended = 0, untouched = 0;
    for (int iter = 0; iter < 6000 && bad < 8; ++iter) {
        const int32_t size = int32_t(36 + pick(110));
        int32_t* sz = At<int32_t>(a::kMapSize);
        sz[0] = sz[1] = size;
        ClearLists(g, fm);
        lists.Mark();

        // Map templates of random sizes and masks; the library entries of 17 and 20 unused or pointing at them.
        MapObjects s;
        const size_t nt = 1 + pick(12);
        for (size_t i = 0; i < nt; ++i) {
            ObjectTemplate t;
            t.type = pick(3) == 0 ? int32_t(pick(232)) : (pick(2) ? 17 : 20);
            t.subtype = int32_t(pick(8));
            t.width = uint8_t(pick(40) == 0 ? 9 + pick(50) : 1 + pick(8));
            t.height = uint8_t(pick(40) == 0 ? 7 : 1 + pick(6));
            const uint32_t m = pick(4);
            t.passability = m == 0 ? 0xFFFFFFFFFFFFull : m == 1 ? 0 : (uint64_t(rng()) << 32 | rng()) & 0xFFFFFFFFFFFFull;
            if (m == 3) t.passability |= 0xFF0000000000ull;
            const uint32_t e = pick(4);
            t.entrances = e == 0 ? 0 : e == 1 ? 1ull << (40 + pick(8)) : (uint64_t(rng()) << 32 | rng()) & 0xFFFFFFFFFFFFull;
            s.templates.push_back(t);
        }
        SetTemplates(fm, s.templates);
        for (int32_t type : {17, 20}) {
            const ImageVec v = Vec(fm + o::kLibrary + 0x10 * size_t(type), 0x44);
            for (size_t j = 0; j < v.count; ++j) {
                const uint16_t index = pick(4) == 0 ? uint16_t(pick(uint32_t(nt))) : 0xFFFF;
                library[size_t(type)][j].index = index;
                uint8_t* e = const_cast<uint8_t*>(v.At(j, 0x44));
                e[0x42] = uint8_t(index);
                e[0x43] = uint8_t(index >> 8);
            }
        }

        // Objects, town setups, random dwellings.
        const size_t no = 1 + pick(6);
        uint8_t* objs = alloc(12 * no);
        for (size_t i = 0; i < no; ++i) {
            MapObject ob;
            ob.setup = rng();
            ob.x = uint8_t(pick(uint32_t(size)));
            ob.y = uint8_t(pick(uint32_t(size)));
            ob.z = uint8_t(pick(2));
            ob.templateIndex = uint16_t(pick(uint32_t(nt)));
            ob.random = uint8_t(rng());
            s.objects.push_back(ob);
            uint8_t* co = objs + 12 * i;
            std::memcpy(co, &ob.setup, 4);
            co[4] = ob.x;
            co[5] = ob.y;
            co[6] = ob.z;
            std::memcpy(co + 8, &ob.templateIndex, 2);
            co[10] = ob.random;
        }
        setVec(fm + 0x10, objs, 12 * no);
        const size_t ns = pick(4);
        uint8_t* setups = alloc(0x88 * ns);
        for (size_t i = 0; i < ns; ++i) {
            TownSetup t;
            t.id = 1 + pick(4);
            t.type = pick(8) == 0 ? int32_t(rng() % 20) - 5 : int32_t(pick(9));
            std::memcpy(setups + 0x88 * i, &t.id, 4);
            std::memcpy(setups + 0x88 * i + 0x68, &t.type, 4);
            s.townSetups.push_back(t);
        }
        setVec(g + 0x94, setups, 0x88 * ns);
        const size_t nd = 1 + pick(5);
        uint8_t* rds = alloc(0x10 * nd);
        for (size_t i = 0; i < nd; ++i) {
            RandomDwelling d;
            d.town = pick(3) ? 0 : ns && pick(4) ? int32_t(s.townSetups[pick(uint32_t(ns))].id) : int32_t(pick(6));
            const uint32_t fmode = pick(5);
            d.factions = uint16_t(fmode == 0 ? 0x1FF : fmode == 1 ? 1u << pick(16) : fmode == 2 ? 0 : rng());
            d.owner = uint8_t(pick(4) ? 0xFF : pick(12) ? pick(8) : rng());
            const uint32_t lmode = pick(6);
            if (lmode < 3) {
                d.minLevel = uint8_t(pick(7));
                d.maxLevel = uint8_t(d.minLevel + pick(uint32_t(7 - d.minLevel)));
            } else if (lmode == 3) {  // upgrades and past the row
                d.minLevel = uint8_t(pick(20));
                d.maxLevel = uint8_t(d.minLevel + pick(4));
            } else if (lmode == 4) {  // min > max
                d.minLevel = uint8_t(1 + pick(6));
                d.maxLevel = uint8_t(pick(d.minLevel));
            } else {
                d.minLevel = uint8_t(rng());
                d.maxLevel = uint8_t(rng());
            }
            d.object = pick(uint32_t(no));
            s.randomDwellings.push_back(d);
            uint8_t* e = rds + 0x10 * i;
            std::memcpy(e, &d.town, 4);
            std::memcpy(e + 4, &d.factions, 2);
            e[6] = d.owner;
            e[7] = d.minLevel;
            e[8] = d.maxLevel;
            const uint32_t op = uint32_t(uintptr_t(objs + 12 * d.object));
            std::memcpy(e + 0xC, &op, 4);
        }
        setVec(fm + 0xC0, rds, 0x10 * nd);

        h3::Random r;
        ObjectReadContext ctx;
        ctx.mapWidth = ctx.mapHeight = size;
        ctx.rng = &r;
        ctx.creatures = &creatures;
        const uint32_t seed = uint32_t(iter * 7919 + 3);
        ref::CallCdecl<void>(o::kSrand, seed);
        r.Seed(seed);
        ++runs;
        std::vector<std::string> ourMessages;
        st.rc.onMissing = [&](const char* func, int type, const char* name) {
            ourMessages.push_back(std::string("ResourceManager|ResourceManager::") + (func ? func : "") + "|" +
                                  std::to_string(type) + "|" + (name ? name : ""));
        };
        const int res = ResolveRandomDwellings(s, library, st.rc, ctx);
        st.rc.onMissing = nullptr;
        if (res == kNotReproduced) {
            ++skipped;
            releaseDefs(s.templateDefs);
            continue;
        }
        g_messages.clear();
        ref::CallThis<void>(o::kResolveDwellings, static_cast<void*>(fm));
        ++compared;
        std::string diff;
        if (!rngtrace::SameRng(o::kRand, r)) diff = "RNG state";
        const ImageVec tv = Vec(fm, 0x44);
        if (diff.empty() && tv.count != s.templates.size()) diff = "template count";
        for (size_t i = nt; i < tv.count && diff.empty(); ++i)
            if (!CompareTemplateFields(s.templates[i], tv.At(i, 0x44)).empty()) diff = "template " + std::to_string(i);
        const ImageVec dv = Vec(fm + 0x20, 4);
        if (diff.empty() && dv.count != s.templateDefs.size()) diff = "DEF count";
        for (size_t i = 0; i < dv.count && diff.empty(); ++i) {
            const uint8_t* rr = Ptr(dv.At(i, 4));
            const h3::res::Def* m = s.templateDefs[i];
            if ((rr == nullptr) != (m == nullptr) ||
                (rr && (std::string(reinterpret_cast<const char*>(rr + 4), strnlen(reinterpret_cast<const char*>(rr + 4), 12)) !=
                            std::string(m->Name(), strnlen(m->Name(), 12)) ||
                        I32At(rr + 0x18) != m->Refs())))
                diff = "DEF " + std::to_string(i);
        }
        for (size_t i = 0; i < no && diff.empty(); ++i) {
            const uint8_t* co = objs + 12 * i;
            const MapObject& ob = s.objects[i];
            if (U32At(co) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                uint16_t(co[8] | co[9] << 8) != ob.templateIndex || co[10] != ob.random)
                diff = "object " + std::to_string(i);
        }
        if (diff.empty()) diff = CompareLibraryIndex(library, fm);
        if (diff.empty()) {  // the new generators
            const ImageVec v = lists.Game(lists.dwellings);
            if (v.count - lists.dwellings.before != s.dwellings.size()) diff = "dwelling count";
            for (size_t i = 0; i < s.dwellings.size() && diff.empty(); ++i) {
                const uint8_t* e = v.At(lists.dwellings.before + i, 0x5C);
                const Dwelling& d = s.dwellings[i];
                bool same = e[0] == d.type && e[1] == d.subtype && SameArmy(d.guards, e + 0x1C) && e[0x54] == d.x &&
                            e[0x55] == d.y && e[0x56] == d.z && e[0x57] == d.owner && e[0x58] == d.unknown58;
                for (int k = 0; k < 4; ++k)
                    same = same && I32At(e + 4 + 4 * k) == d.creatures[k] &&
                           int16_t(e[0x14 + 2 * k] | e[0x15 + 2 * k] << 8) == d.counts[k];
                if (!same) diff = "dwelling " + std::to_string(i);
            }
        }
        if (diff.empty() && ourMessages.size() != g_messages.size()) diff = "messages";
        if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + ": " + diff);
        dwellings += s.dwellings.size();
        appended += s.templates.size() - nt;
        untouched += nd - s.dwellings.size();
        releaseDefs(s.templateDefs);
    }
    for (int32_t type : {17, 20})
        for (ObjectTemplate& e : library[size_t(type)]) e.index = 0xFFFF;
    MapStand::Use(st.gameObj.data());
    std::printf("  %d runs: %d compared (%zu generators, %zu random dwellings left as they are, %zu library templates "
                "added), %d not reproduced\n", runs, compared, dwellings, untouched, appended, skipped);
    CHECK_EQ(bad, 0);
}

// The image's custom-treasure (NewfullMap+0x30, 0x4C bytes) and monster-message (+0x40, 0x30 bytes) vectors made to
// hold n / m zeroed elements for one object (no reader appends past 4000 treasures or monster messages - 4096 messages
// with SoD_SP's direct write -, so the image never grows or frees them); the destructor puts the vectors' own pointers
// back.
namespace {
struct FullLists {
    uint8_t* fm;
    size_t n, m;
    uint8_t saved[2][12] = {};
    std::vector<uint8_t> elems[2];
    FullLists(uint8_t* f, size_t count, size_t messages) : fm(f), n(count), m(messages) {
        if (!n) return;
        const uint32_t offs[2] = {0x30, 0x40}, sizes[2] = {0x4C, 0x30};
        for (int k = 0; k < 2; ++k) {
            const size_t c = k ? m : n;
            std::memcpy(saved[k], fm + offs[k] + 4, 12);
            elems[k].assign(c * sizes[k], 0);
            const uint32_t b = uint32_t(uintptr_t(elems[k].data())), e = b + uint32_t(c * sizes[k]);
            std::memcpy(fm + offs[k] + 4, &b, 4);
            std::memcpy(fm + offs[k] + 8, &e, 4);
            std::memcpy(fm + offs[k] + 12, &e, 4);
        }
    }
    ~FullLists() {
        if (n)
            for (int k = 0; k < 2; ++k) std::memcpy(fm + (k ? 0x40 : 0x30) + 4, saved[k], 12);
    }
    FullLists(const FullLists&) = delete;
    FullLists& operator=(const FullLists&) = delete;
};
}  // namespace

// Synthetic objects of every ported type (several subtypes, template sizes and entrance masks), all three versions,
// random data with mostly small bytes (so strings and counts stay short), random scenario bans, cut data.
TEST(Diff_H3m_ObjectsSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitArtifacts)), 1);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitSpells)), 1);
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    TraitTables traits;
    const std::vector<h3::game::CreatureInfo> creatures = ImageCreatures();
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    Lists lists{g, fm};

    std::mt19937 rng(77);
    const int32_t kTypes[] = {5,  65, 66, 67, 68, 69, 93, 76, 79,  54,  71,  72,  73,  74, 75, 162, 163, 164, 59, 91, 81, 33,
                              42, 53, 36, 87, 88, 89, 90, 113, 214, 216, 217, 218, 6,  26, 17, 20,  8,   77,  98, 1,  2,
                              100, 0, 230};
    std::vector<ObjectTemplate> templates;
    for (int32_t type : kTypes)
        for (int32_t subtype : {0, 1, 3, 7, 9}) {
            ObjectTemplate t;
            t.type = type;
            t.subtype = subtype;
            t.width = uint8_t(1 + rng() % 8);
            t.height = uint8_t(1 + rng() % 6);
            const uint32_t k = rng() % 4;  // no entrance, one, several, random
            if (k == 1) t.entrances = 1ull << (rng() % 48);
            else if (k == 2) t.entrances = (uint64_t(rng()) << 16 | rng()) & 0x0000F0F0F0F0F0F0ull;
            else if (k == 3) t.entrances = (uint64_t(rng()) << 32 | rng()) & 0xFFFFFFFFFFFFull;
            templates.push_back(t);
        }
    {  // larger than the 8×6 mask: findTrigger's bitset access throws in the original
        ObjectTemplate t;
        t.type = 33;
        t.width = 9;
        t.height = 7;
        templates.push_back(t);
    }
    // ADV-F33: first dwellings past g_creatureGenerator1Types' 80 entries (the signed byte reads .rdata around it: real
    // creatures for 86..95, 113..127, -128..-99; other words are pointers, refused unless a creature row model has them).
    // Placed after the others with their own random stream and taken on fixed iterations (below), so the cases the
    // other templates draw stay as they were.
    const size_t baseTemplates = templates.size();
    std::mt19937 dwellingRng(0x6e1);
    for (int32_t subtype : {80, 86, 91, 96, 97, 113, 120, 127, 128, 130, 160, 250, 251, 255}) {
        ObjectTemplate t;
        t.type = 17;
        t.subtype = subtype;
        t.width = uint8_t(1 + dwellingRng() % 8);
        t.height = uint8_t(1 + dwellingRng() % 6);
        t.entrances = 1ull << (dwellingRng() % 48);
        templates.push_back(t);
    }
    // ADV-F33: four-creature dwellings past g_creatureGenerator4Types' 2 rows (the signed byte reads the .data around
    // it: game::Generator4CreaturesPast; 65, 123, -102 (154) and -8 (248) are refused rows, 4 reads g_mineProduction:
    // real creatures). The same stream, after the first dwellings.
    for (int32_t subtype : {2, 4, 5, 8, 40, 64, 65, 66, 100, 122, 123, 127, 128, 154, 200, 248, 254, 255}) {
        ObjectTemplate t;
        t.type = 20;
        t.subtype = subtype;
        t.width = uint8_t(1 + dwellingRng() % 8);
        t.height = uint8_t(1 + dwellingRng() % 6);
        t.entrances = 1ull << (dwellingRng() % 48);
        templates.push_back(t);
    }
    SetTemplates(fm, templates);

    auto dataByte = [&]() -> uint8_t {
        const uint32_t k = rng() % 10;
        if (k < 5) return uint8_t(rng() % 3);
        if (k < 7) return 0xFF;
        return uint8_t(rng());
    };
    // The exe-row models (ADV-F33): the first-dwelling table and the creature rows past their tables.
    h3::res::ExeImage exe;
    h3::game::HeroTables exeTables;
    std::vector<uint8_t> creatureWindow, creatureWindowBelow;
    if (exe.Open(ref::ExePath())) {
        using h3::game::CreatureWindowExeData;
        const CreatureWindowExeData cw = ref::ExeFor<CreatureWindowExeData>();
        exeTables.creatures = &creatures;
        if (h3::game::LoadCreatureWindow(exe, cw, creatureWindow)) exeTables.creatureWindow = &creatureWindow;
        if (h3::game::LoadCreatureWindowBelow(exe, cw, creatureWindowBelow))
            exeTables.creatureWindowBelow = &creatureWindowBelow;
        exeTables.exe = &exe;
        exeTables.creatureTraits = cw.traits;
        exeTables.creatureStatic = cw.pointerSprites;
        exeTables.creatureAdvNames = cw.advNameTables;
        exeTables.generator1Types = cw.generator1Types;
    }
    int bad = 0, runs = 0, compared = 0, cuts = 0, skipped = 0, fullObjects = 0, emptyScholars = 0, bigBoxes = 0,
        pastGenerator4 = 0;
    // GF-IO13-B4: the Pandora's boxes and events among the base templates, read on fixed iterations with 8..13
    // creature stacks (the stack loop's writes past the army into the reader's frame).
    std::vector<uint32_t> boxTemplates;
    for (size_t i = 0; i < baseTemplates; ++i)
        if (templates[i].type == 6 || templates[i].type == 26) boxTemplates.push_back(uint32_t(i));
    for (int iter = 0; iter < test::Cases(20000); ++iter) {
        const int32_t version = std::array<int32_t, 3>{kVersionRoE, kVersionAB, kVersionSoD}[rng() % 3];
        const int32_t size = int32_t(36 + rng() % 110);
        std::memcpy(g + o::kVersion, &version, 4);
        int32_t* sz = At<int32_t>(a::kMapSize);
        sz[0] = sz[1] = size;
        ScenarioState scenario;
        const uint32_t banMode = rng() % 8;  // 0: everything banned (a random scholar has nothing to pick)
        for (auto& b : scenario.disabledSpells) b = uint8_t(banMode == 0 || rng() % 4 == 0);
        for (auto& b : scenario.bannedSkills) b = uint8_t(banMode == 0 || rng() % 4 == 0);
        std::memcpy(g + 0x4a, scenario.disabledSpells.data(), scenario.disabledSpells.size());
        std::memcpy(g + 0x4e658, scenario.bannedSkills.data(), scenario.bannedSkills.size());
        ClearLists(g, fm);
        lists.Mark();
        uint32_t templ = rng() % 50 == 0 ? uint32_t(templates.size() + rng() % 4) : uint32_t(rng() % baseTemplates);
        if (iter % 32 == 11)  // the ADV-F33 dwellings in turn
            templ = uint32_t(baseTemplates + size_t(iter / 32) % (templates.size() - baseTemplates));
        const bool bigBox = iter % 32 == 27;
        if (bigBox) templ = boxTemplates[size_t(iter / 32) % boxTemplates.size()];
        const bool boat = templ < templates.size() && templates[templ].type == 8;
        MapBody body;  // fresh cells on both sides for boats (both levels, zeroed as after init)
        if (boat) {
            InitMapBody(body, size, 1);
            ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm), size, 1u);
        }

        // x, y, z, template index, 5 padding bytes, then the data.
        std::vector<uint8_t> bytes;
        const bool inside = rng() % 4 != 0;
        bytes.push_back(uint8_t(inside ? rng() % uint32_t(size) : rng()));
        bytes.push_back(uint8_t(inside ? rng() % uint32_t(size) : rng()));
        bytes.push_back(uint8_t(rng() % 3));
        for (int k = 0; k < 4; ++k) bytes.push_back(uint8_t(templ >> (8 * k)));
        for (int k = 0; k < 5; ++k) bytes.push_back(uint8_t(rng()));
        for (int k = 0; k < 220; ++k) bytes.push_back(dataByte());
        if (iter % 16 == 5 && iter % 32 != 5) {
            // Over full lists (below): a treasure record with a short message (the flag, the length 1..5, the text),
            // so the dropped record's message is freed (the readers' arms after the cap test).
            bytes[12] = 1;
            bytes[13] = uint8_t(1 + iter / 16 % 5);
            bytes[14] = bytes[15] = bytes[16] = 0;
        }
        if (bigBox) {
            // No message; experience, mana, morale, luck, 7 resources and 4 primary skills as drawn; no skills,
            // artifacts or spells; then 8 + (iter / 32) % 6 stacks (the stacks' bytes and the rest as drawn).
            bytes[12] = 0;
            bytes[55] = bytes[56] = bytes[57] = 0;
            bytes[58] = uint8_t(8 + size_t(iter / 32) % 6);
        }
        const bool cut = rng() % 8 == 0;
        if (cut) {
            bytes.resize(rng() % 60);
            ++cuts;
        }

        MemoryMapFile theirsFile(bytes), oursFile(bytes);
        MapObjects ours;
        // Every 16th object reads into full lists (UI round 10): 4000 or more custom treasures and monster messages
        // before it, as a map with that many objects carrying a message or guards has - the readers' cap arms
        // (readArtifactData / readSpellScrollData / readResourceData GOG 0x4ff120 / 0x4ff2f0 / 0x4ff4d0: the record
        // read and dropped, its message freed). The image's vectors point at zeroed elements of the test for the
        // object (restored after it); ours get the same count, taken off again before the comparison.
        const size_t fullCount = iter % 16 == 5 ? size_t(4000 + iter % 3) : 0;
        FullLists full(fm, fullCount, fullCount ? fullCount + (h3::mod::SodSpLoaded() ? 96 : 0) : 0);
        if (full.n) {
            lists.Mark();
            ours.treasures.resize(full.n);
            ours.monsterMessages.resize(full.m);
        }
        h3::Random r;
        ObjectReadContext ctx;
        ctx.templates = &templates;
        ctx.version = version;
        ctx.mapWidth = ctx.mapHeight = size;
        ctx.spells = &traits.spells;
        ctx.scenario = &scenario;
        ctx.rng = &r;
        ctx.body = &body;
        ctx.creatures = &creatures;
        ctx.tables = exeTables.exe ? &exeTables : nullptr;
        MapHeader header;
        RandomTownState(rng, header, ctx);
        SetTownState(g, ctx);
        // A random town's owner past 0..7 reads its town type from mapInfo (game+0x1f6b0 + 4 * owner: owner 111 is the
        // version): ours reads mapInfo's bytes as the image holds them (its containers excluded: ours refuses those).
        for (size_t k = 0; k < kHeaderSize; ++k) {
            const bool container = (k >= 0x20 && k < 0x30) || (k >= 0x2C0 && k < 0x2F0) ||
                                   (k >= kSlotOffset && k < kSlotOffset + 8 * kSlotSize &&
                                    (k - kSlotOffset) % kSlotSize >= 0x34);
            if (!container) header.SetU8(k, g[a::kMapInfo + k]);
        }
        const uint32_t seed = uint32_t(iter * 7919 + 3);
        ref::CallCdecl<void>(o::kSrand, seed);
        r.Seed(seed);
        MapObject ob;
        const int res = ReadMapObject(oursFile, ob, 0, ours, ctx);
        ++runs;
        if (res == kNotReproduced) {
            ++skipped;
            // GF-IO-02: a random scholar (value byte 0xFF) whose secondary skill or spell list is empty (everything
            // banned): random(0, -1) returns 0 without a draw (GOG 0x50b23f) and candidates[0] reads the empty vector's
            // NULL begin (0x500c86 for spells): the image faults there, ours refuses.
            if (templ < templates.size() && templates[templ].type == 81 && banMode == 0 && !cut && bytes[12] == 0xFF &&
                full.n == 0) {
                std::vector<uint8_t> co(12, 0);
                std::memset(co.data(), 0xFF, 7);
                co[8] = co[9] = 0xFF;
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                       static_cast<void*>(co.data()), version);
                });
                if (fault == EXCEPTION_ACCESS_VIOLATION) ++emptyScholars;
                else if (bad++ < 8)
                    test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) +
                                                       ": a scholar with nothing to pick, image fault " + std::to_string(fault));
            }
            continue;
        }
        if (full.n) {
            ours.treasures.erase(ours.treasures.begin(), ours.treasures.begin() + ptrdiff_t(full.n));
            ours.monsterMessages.erase(ours.monsterMessages.begin(), ours.monsterMessages.begin() + ptrdiff_t(full.m));
            ++fullObjects;
        }
        std::vector<uint8_t> co(12, 0);
        std::memset(co.data(), 0xFF, 7);
        co[8] = co[9] = 0xFF;
        const int theirs = ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                              static_cast<void*>(co.data()), version);
        ++compared;
        if (bigBox && !cut) ++bigBoxes;
        if (templ < templates.size() && templates[templ].type == 20 && (templates[templ].subtype & 0xff) >= 2 && !cut)
            ++pastGenerator4;
        std::string diff;
        if (theirs != res) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(res);
        else if (theirsFile.Position() != oursFile.Position()) diff = "position";
        else if (!cut && theirs > 0) {
            if (U32At(co.data()) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                uint16_t(co[8] | co[9] << 8) != ob.templateIndex)
                diff = "object fields";
            else diff = CompareLists(ours, lists, co.data());
            if (diff.empty() && boat) diff = CompareCellObjects(body, fm);
        }
        if (!diff.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + " type " +
                                               std::to_string(templ < templates.size() ? templates[templ].type : -1) +
                                               " version " + std::to_string(version) + ": " + diff);
    }
    MapStand::Use(st.gameObj.data());
    ref::SetRefMode(3);
    std::printf("  %d synthetic objects: %d compared (%d cut, %d over full lists), %d not reproduced (%d random scholars "
                "with nothing to pick: the image faults), %d boxes and events with 8+ stacks compared; ADV-F33: %d "
                "four-creature dwellings past the table compared\n",
                runs, compared, cuts, fullObjects, skipped, emptyScholars, bigBoxes, pastGenerator4);
    CHECK_EQ(bad, 0);
    CHECK(pastGenerator4 > 0);
    CHECK(emptyScholars > 0);
    CHECK(bigBoxes > 0);
}

// Structured towns (types 77 and 98) in all three versions, several per file on the same lists: names (also with
// zeros, lengths -1 and 0xFFFF), garrisons, custom buildings or fort, spell sets, event lists (sometimes longer than
// the data: the events after the end repeat the stale fields of the reader's stack temporary), sample players and
// owners in and out of range; random player slots, town types, mapKind and resource modes; cut files.
TEST(Diff_H3m_TownsSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    Lists lists{g, fm};

    std::mt19937 rng(98);
    std::vector<ObjectTemplate> templates;
    for (int32_t type : {77, 98})
        for (int32_t subtype : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, -1}) {
            ObjectTemplate t;
            t.type = type;
            t.subtype = subtype;
            templates.push_back(t);
        }
    SetTemplates(fm, templates);

    std::vector<uint8_t> b;
    auto u8 = [&](uint32_t v) { b.push_back(uint8_t(v)); };
    auto u16 = [&](uint32_t v) { u8(v); u8(v >> 8); };
    auto u32 = [&](uint32_t v) { u16(v); u16(v >> 16); };
    auto bytes = [&](int n) {
        for (int k = 0; k < n; ++k) u8(rng() % 3 == 0 ? 0 : rng());
    };
    auto flag = [&]() -> uint32_t {
        const uint32_t k = rng() % 8;
        return k < 3 ? 0 : k < 7 ? 1 : rng() % 256;
    };
    auto str = [&]() {
        const uint32_t k = rng() % 16;
        const uint32_t len = k < 12 ? k : k == 12 ? 0xFFFFFFFFu : k == 13 ? 0xFFFFu : k == 14 ? 0xFFFEu : 0;
        u32(len);
        if (int32_t(len) > 0 && int32_t(len) < 0xFFFF)
            for (uint32_t i = 0; i < len; ++i) u8(rng() % 6 == 0 ? 0 : 'a' + rng() % 26);
    };

    int bad = 0, runs = 0, compared = 0, cuts = 0, skipped = 0, oorCompared = 0, oorSkipped = 0, longCompared = 0;
    int humansCompared = 0;
    size_t towns = 0, events = 0;
    // GF-IO-01: a random town's sample player and owner outside 0..7 (the signed byte indexes the slot bytes at
    // game+0x1f90c + 0x44*p and the town types at game+0x1f6b0 + 4*p): the priority values and their neighbours.
    // GF-IO-01c: sample players -18..-128 (0xEE..0x80) read their slot bytes from the hero setups (game+0xa4), -17
    // (0xEF) the campaign record (not held: refused).
    const uint8_t kOutOfRange[] = {8,    9,    10,   0x40, 0x6E, 0x6F, 0x7F, 0x80, 0xF7, 0xF8, 0xFB, 0xFC,
                                   0xFD, 0xFE, 0x81, 0xA0, 0xC0, 0xD7, 0xEE, 0xEF, 0xEE, 0xC0};
    std::array<uint8_t, 0x1cc> setup{};
    h3::map::ScenarioState heroSetups;  // the image's m_heroSetup bytes, as ours holds them (ctx.scenario)
    for (int iter = 0; iter < test::Cases(6000); ++iter) {
        const int32_t version = std::array<int32_t, 3>{kVersionRoE, kVersionAB, kVersionSoD}[rng() % 3];
        std::memcpy(g + o::kVersion, &version, 4);
        int32_t* sz = At<int32_t>(a::kMapSize);
        sz[0] = sz[1] = 72;
        MapHeader header;
        ObjectReadContext ctx;
        RandomTownState(rng, header, ctx);
        size_t humansAt = 0;  // where a town's second event's "for humans" byte is written (SoD), 0: none
        // The setup record (SGameSetupOptions, game+0x1f6a0) gets random bytes; SetTownState then writes the town types
        // over it. Ours reads the record and mapInfo's bytes as the image holds them (mapInfo's containers excluded:
        // ours refuses those reads).
        for (uint32_t k = 0; k < 0x1cc; ++k) g[o::kTownType - 0x10 + k] = uint8_t(rng() % 3 ? rng() : 0);
        SetTownState(g, ctx);
        std::memcpy(setup.data(), g + o::kTownType - 0x10, setup.size());
        ctx.setup = &setup;
        // The slot bytes of the sample players -18..-128 in the image's hero setups: zero or not, at random (never the
        // biography strings, the image's heap); ours reads the same bytes.
        for (int al = -128; al <= -18; ++al)
            for (int k = 0; k < 2; ++k) {
                const int64_t at = 0x1f90c + 0x44 * al + k;
                const size_t in = size_t(at - 0xa4) % h3::map::kHeroSetupSize;
                if (in >= h3::map::kBiographyOffset && in < h3::map::kBiographyOffset + 16) continue;
                g[at] = uint8_t(rng() % 2 ? 0 : rng());
            }
        for (size_t k = 0; k < heroSetups.heroSetups.size(); ++k) heroSetups.heroSetups[k] = g[0xa4 + k];
        ctx.scenario = &heroSetups;
        for (size_t k = 0; k < kHeaderSize; ++k) {
            const bool container = (k >= 0x20 && k < 0x30) || (k >= 0x2C0 && k < 0x2F0) ||
                                   (k >= kSlotOffset && k < kSlotOffset + 8 * kSlotSize &&
                                    (k - kSlotOffset) % kSlotSize >= 0x34);
            if (!container) header.SetU8(k, g[a::kMapInfo + k]);
        }
        bool oor = false, longEvents = false;
        ClearLists(g, fm);
        lists.Mark();

        // 1..6 towns; a town with more events than written ends the file.
        b.clear();
        const uint32_t n = 1 + rng() % 6;
        for (uint32_t i = 0; i < n; ++i) {
            u8(rng() % 72);
            u8(rng() % 72);
            u8(rng() % 2);
            u32(rng() % uint32_t(templates.size()));
            bytes(5);
            if (version != kVersionRoE) u32(rng());
            const uint32_t owner = rng() % 30;
            const uint8_t ownerByte = uint8_t(owner < 16 ? rng() % 8 : owner < 25 ? 0xFF
                                              : owner < 29 ? kOutOfRange[rng() % sizeof kOutOfRange] : rng());
            oor |= ownerByte > 7 && ownerByte != 0xFF;
            u8(ownerByte);
            const uint32_t named = flag();
            u8(named);
            if (named) str();
            const uint32_t garrison = flag();
            u8(garrison);
            if (garrison)
                for (int k = 0; k < 7; ++k) {
                    if (version == kVersionRoE) u8(rng());
                    else u16(rng() % 4 == 0 ? 0xFFFF : rng() % 160);
                    u16(rng() % 3 == 0 ? rng() : rng() % 50);
                }
            u8(rng() % 4 == 0 ? rng() : rng() % 2);  // formation
            const uint32_t custom = flag();
            u8(custom);
            if (custom) bytes(12);
            else u8(flag());
            if (version != kVersionRoE) bytes(9);
            bytes(9);
            const uint32_t k = rng() % 40;
            uint32_t count = 0, written = 0;
            bool last = false;
            if (k < 12) count = written = 0;
            else if (k < 32) count = written = 1 + rng() % 4;
            else if (k < 34) count = 0xFFFFFFFFu;
            else if (k == 34) count = 0x80000000u | rng();
            else if (k < 38) count = 2 + rng() % 300, written = rng() % 4, last = true;  // the file ends in the events
            else if (k == 38) count = written = 5 + rng() % 20;
            else if (rng() % 4) count = kMaxTownEvents + 1 + rng() % 4, last = true;
            else count = rng() % 2 ? 0x10001 : 0x20000, written = 1, last = true, longEvents = true;  // past 0x10000
            u32(count);
            for (uint32_t e = 0; e < written; ++e) {
                str();
                str();
                for (int r = 0; r < 7; ++r) u32(rng() % 3 == 0 ? rng() : rng() % 5000);
                u8(rng());
                if (version >= kVersionSoD) {
                    if (!humansAt && e == 1) humansAt = b.size();
                    u8(flag());
                }
                u8(flag());
                u16(rng() % 8 == 0 ? 0xFFFF : rng() % 120);
                u16(rng() % 30);
                bytes(16);
                bytes(6);
                for (int c = 0; c < 7; ++c) u16(rng() % 4 == 0 ? rng() : rng() % 20);
                bytes(4);
            }
            if (last) break;
            if (version >= kVersionSoD) {
                const uint32_t al = rng() % 30;
                const uint8_t alByte = uint8_t(al < 13 ? 0xFF : al < 24 ? rng() % 8
                                               : al < 29 ? kOutOfRange[rng() % sizeof kOutOfRange] : rng());
                oor |= alByte > 7 && alByte != 0xFF;
                u8(alByte);
            }
            bytes(3);
        }
        const bool cut = rng() % 4 == 0;
        // GF-IO-21, a stream of its own: one file in five with two town events ends right before the second event's
        // "for humans" byte (unchecked: the flag is the file argument's top byte, then the next read fails; the
        // event's other fields keep the first one's - in the first event they would be stack bytes, refused).
        static std::mt19937 humansStream(0x4fc25f);
        const bool humansCut = !cut && humansAt && humansStream() % 5 == 0;
        if (cut) {
            b.resize(rng() % (b.size() + 1));
            ++cuts;
        }
        if (humansCut) b.resize(humansAt);

        MemoryMapFile theirsFile(b), oursFile(b);
        MapObjects ours;
        h3::Random r;
        ctx.templates = &templates;
        ctx.version = version;
        ctx.mapWidth = ctx.mapHeight = 72;
        ctx.rng = &r;
        ctx.filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
        const uint32_t seed = uint32_t(iter * 104729 + 11);
        ref::CallCdecl<void>(o::kSrand, seed);
        r.Seed(seed);
        std::vector<uint8_t> cobj(12 * size_t(n), 0);
        ours.objects.resize(n);
        std::string diff;
        bool reproduced = true;
        ++runs;
        for (uint32_t i = 0; i < n && diff.empty(); ++i) {
            uint8_t* co = cobj.data() + 12 * i;
            std::memset(co, 0xFF, 7);
            co[8] = co[9] = 0xFF;
            MapObject& ob = ours.objects[i];
            const int res = ReadMapObject(oursFile, ob, i, ours, ctx);
            if (res == kNotReproduced) {
                reproduced = false;
                break;
            }
            const int theirs = ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                                  static_cast<void*>(co), version);
            if (theirs != res) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(res);
            else if (theirsFile.Position() != oursFile.Position()) diff = "position";
            else if (theirs > 0 && (U32At(co) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                                    uint16_t(co[8] | co[9] << 8) != ob.templateIndex))
                diff = "object fields";
            if (!diff.empty()) diff = "object " + std::to_string(i) + ": " + diff;
            if (theirs < 0) break;
        }
        if (!reproduced) {
            ++skipped;
            oorSkipped += oor;
            continue;
        }
        ++compared;
        oorCompared += oor;
        longCompared += longEvents;
        humansCompared += humansCut;
        if (diff.empty()) diff = CompareLists(ours, lists, cobj.data());
        towns += ours.townSetups.size();
        events += ours.townEvents.size();
        if (!diff.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + " version " + std::to_string(version) +
                                               (cut ? " (cut)" : "") + ": " + diff);
    }
    MapStand::Use(st.gameObj.data());
    ref::SetRefMode(3);
    std::printf("  %d synthetic town files: %d compared (%d cut; %zu town setups, %zu town events), %d not reproduced; "
                "with an owner or sample player outside 0..7 / -1: %d compared, %d not reproduced; %d with 0x10001 or "
                "0x20000 events compared; %d cut at an event's humans byte compared\n",
                runs, compared, cuts, towns, events, skipped, oorCompared, oorSkipped, longCompared, humansCompared);
    CHECK_EQ(bad, 0);
    CHECK(oorCompared > 0);
    CHECK(humansCompared > 0);
}

// Synthetic seer huts and quest guards: well-formed data of every quest type and reward type (plus odd type bytes) in
// all three versions, runs of up to 60 objects per "map" (the seer name choice, up to the hut that runs out of names),
// random artifact bans, artifacts outside 0..143, odd string lengths, cut data and stream errors.
TEST(Diff_H3m_QuestsSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitArtifacts)), 1);
    h3::game::GameTexts texts;
    CHECK(InitSeerHutTexts(st, texts));
    TraitTables traits;
    const std::vector<h3::game::ArtifactInfo> arts = ArtifactsWithNames(traits);
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    Lists lists{g, fm};
    std::vector<ObjectTemplate> templates(2);
    templates[0].type = 83;
    templates[1].type = 215;
    SetTemplates(fm, templates);

    std::mt19937 rng(83215);
    bool clean = false;  // a "map" without data the image cannot read (long runs of huts until the names run out)
    auto put = [](std::vector<uint8_t>& b, uint32_t v, int n) {
        for (int k = 0; k < n; ++k) b.push_back(uint8_t(v >> (8 * k)));
    };
    auto anyU32 = [&]() -> uint32_t {
        switch (rng() % 4) {
        case 0: return rng() % 10;
        case 1: return 0xFFFFFFFFu;
        case 2: return uint32_t(rng());
        default: return rng() % 100000;
        }
    };
    auto typeByte = [&](uint32_t valid) -> uint8_t {  // 0..valid, 0xFF or anything
        const uint32_t k = rng() % (valid + 6);
        if (k <= valid) return uint8_t(k);
        return k == valid + 1 ? uint8_t(0xFF) : uint8_t(rng());
    };
    auto text = [&](std::vector<uint8_t>& b) {
        const uint32_t k = rng() % 200;
        const uint32_t len = k < 150 ? rng() % 24 : k < 170 ? 0 : k < 190 ? 0x1F0 + rng() % 0x420 : clean ? 5
                             : k < 195 ? 0xFFFFFFFFu : 0x10000001u;
        put(b, len, 4);
        if (len < 0x1000)
            for (uint32_t j = 0; j < len; ++j) b.push_back(rng() % 8 == 0 ? uint8_t(0) : uint8_t(0x20 + rng() % 0xC0));
    };
    auto quest = [&](std::vector<uint8_t>& b) {
        const uint8_t type = typeByte(10);
        b.push_back(type);
        switch (type) {
        case 1: case 3: case 4: put(b, anyU32(), 4); break;
        case 2: put(b, uint32_t(rng()), 4); break;
        case 5: {
            const uint8_t n = uint8_t(rng() % 6);
            b.push_back(n);
            for (int k = 0; k < n; ++k) {
                const uint32_t w = clean ? 3 : rng() % 40;
                put(b, w == 0 ? 0xFFFFu : w == 1 ? 144 + rng() % 0x200 : w == 2 ? uint32_t(rng()) : rng() % 144, 2);
            }
            break;
        }
        case 6: {
            const uint8_t n = uint8_t(rng() % 6);
            b.push_back(n);
            for (int k = 0; k < n; ++k) {
                put(b, rng() % 8 == 0 ? uint32_t(rng()) : rng() % 150, 2);
                put(b, rng() % 8 == 0 ? uint32_t(rng()) : rng() % 300, 2);
            }
            break;
        }
        case 7:
            for (int k = 0; k < 7; ++k) put(b, anyU32(), 4);
            break;
        case 8: case 9: b.push_back(rng() % 4 == 0 ? uint8_t(0xFF) : uint8_t(rng() % 156)); break;
        default: break;
        }
        if (type >= 1 && type <= 9) {
            put(b, rng() % 3 == 0 ? 0xFFFFFFFFu : anyU32(), 4);
            for (int k = 0; k < 3; ++k) text(b);
        }
    };
    auto seerHut = [&](std::vector<uint8_t>& b, int32_t version) {
        if (version == kVersionRoE) {
            const uint32_t k = rng() % 20;
            b.push_back(k < 5 ? uint8_t(0xFF) : k == 5 && !clean ? uint8_t(0x80 + rng() % 0x7F) : uint8_t(rng() % 128));
        } else {
            quest(b);
        }
        const uint8_t reward = typeByte(11);
        b.push_back(reward);
        const bool roe = version == kVersionRoE;
        switch (reward) {
        case 1: case 2: put(b, anyU32(), 4); break;
        case 3: case 4: case 9: b.push_back(uint8_t(rng())); break;
        case 5: b.push_back(uint8_t(rng() % 8)); put(b, anyU32(), 4); break;
        case 6: case 7: b.push_back(uint8_t(rng() % 8)); b.push_back(uint8_t(rng())); break;
        case 8: put(b, uint32_t(rng()), roe ? 1 : 2); break;
        case 10: put(b, uint32_t(rng()), roe ? 1 : 2); put(b, uint32_t(rng()), 2); break;
        default: break;
        }
        put(b, uint32_t(rng()), 2);
    };

    int bad = 0, maps = 0, objects = 0, compared = 0, cuts = 0, errors = 0, skipped = 0, exhausted = 0, divFaults = 0;
    int hackedArtifacts = 0;  // GF-IO13-B2: quest artifacts outside 0..143 written through the unchecked index
    // The game's bytes GameTailByte gives (m_heroAvailability .. the sign vector's padding).
    constexpr int64_t kGameTailFrom = 0x4df18, kGameTailEnd = 0x4e37c;
    std::map<int, int> questTypes, rewardTypes;
    for (int m = 0; m < 1500 && bad < 8; ++m) {
        const int32_t version = std::array<int32_t, 3>{kVersionRoE, kVersionAB, kVersionSoD}[rng() % 3];
        std::memcpy(g + o::kVersion, &version, 4);
        ClearLists(g, fm);
        lists.Mark();
        // GF-IO13-B2: the game's fields around artifactBanned (hero owners .. the keymaster bytes) taken from the
        // image's bytes, so a quest artifact outside 0..143 (its unchecked write) is compared there too.
        ScenarioState scen;
        std::array<uint8_t, h3::game::kArtifactCount> randomArts{};
        h3::adv::VisitState visits;
        const ScenarioTail tail{&randomArts, &visits};
        std::array<uint8_t, h3::game::kArtifactCount>& banned = scen.artifactBanned;
        for (auto& b : banned) b = uint8_t(rng() % 4 == 0);
        std::memcpy(g + o::kArtifactBanned, banned.data(), banned.size());
        for (int64_t off = kGameTailFrom; off < kGameTailEnd; ++off)
            if (uint8_t* p = GameTailByte(scen, tail, off)) *p = g[off];
        MapObjects ours;
        ++maps;
        clean = rng() % 4 == 0;
        const int count = clean ? 45 + int(rng() % 16) : 1 + int(rng() % 60);
        const uint32_t huts = clean ? 3 : rng() % 4;  // share of seer huts: none, 1/3, 2/3, all
        for (int i = 0; i < count; ++i) {
            const bool hut = rng() % 3 < huts;
            std::vector<uint8_t> bytes;
            for (int k = 0; k < 3; ++k) bytes.push_back(uint8_t(rng()));
            put(bytes, hut ? 0 : 1, 4);
            put(bytes, uint32_t(rng()), 4);
            bytes.push_back(uint8_t(rng()));
            if (hut) seerHut(bytes, version);
            else quest(bytes);
            for (int k = int(rng() % 3); k > 0; --k) bytes.push_back(uint8_t(rng()));  // the next object's bytes
            // Cut data, or a stream error (the read that reaches it is short; −1 only for later reads).
            const uint32_t k = clean ? 40 : rng() % 40;
            size_t failAt = SIZE_MAX;
            if (k < 3) bytes.resize(12 + rng() % (bytes.size() - 11));
            else if (k == 3) failAt = 12 + rng() % (bytes.size() - 11);
            const bool cut = k <= 3;
            cuts += k < 3;
            errors += k == 3;

            MemoryMapFile theirsFile(bytes, failAt), oursFile(bytes, failAt);
            h3::Random r;
            ObjectReadContext ctx;
            ctx.templates = &templates;
            ctx.version = version;
            ctx.mapWidth = ctx.mapHeight = 144;
            ctx.rng = &r;
            ctx.seerHut = &texts.seerHut;
            ctx.artifacts = &arts;
            ctx.artifactBanned = &banned;
            ctx.scenario = &scen;
            ctx.tail = tail;
            ctx.filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
            const uint32_t seed = uint32_t(m * 7919 + i * 31 + 5);
            ref::CallCdecl<void>(o::kSrand, seed);
            r.Seed(seed);
            MapObject ob;
            const size_t hutsBefore = ours.seerHuts.size(), questsBefore = ours.quests.size();
            const int res = ReadMapObject(oursFile, ob, uint32_t(i), ours, ctx);
            ++objects;
            if (res == kNotReproduced) {  // the image does not read it; the map ends here
                ++skipped;
                const bool outOfNames = hut && hutsBefore >= texts.seerHut.names.size();
                exhausted += outOfNames;
                // GF-IO-02: the hut after the last name: rand() % (names - huts) is DIV by 0 (GOG 0x574a29), a fault for
                // every such hut (the next count cannot be reached).
                if (outOfNames) {
                    std::vector<uint8_t> co(12, 0);
                    std::memset(co.data(), 0xFF, 7);
                    co[8] = co[9] = 0xFF;
                    const uint32_t fault = throwcatch::CallGuarded([&] {
                        ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                           static_cast<void*>(co.data()), version);
                    });
                    if (fault == EXCEPTION_INT_DIVIDE_BY_ZERO) ++divFaults;
                    else if (bad++ < 8)
                        test::Fail(__FILE__, __LINE__, "map " + std::to_string(m) + ": the hut past the names, image fault " +
                                                           std::to_string(fault));
                }
                break;
            }
            std::vector<uint8_t> co(12, 0);
            std::memset(co.data(), 0xFF, 7);
            co[8] = co[9] = 0xFF;
            const int theirs = ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                                  static_cast<void*>(co.data()), version);
            ++compared;
            if (!cut) {
                if (hut) ++rewardTypes[std::min(ours.seerHuts.back().rewardType, 12)];  // 12: 12..255
                if (ours.quests.size() > questsBefore) ++questTypes[ours.quests.back().type];
            }
            std::string diff;
            if (theirs != res) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(res);
            else if (theirsFile.Position() != oursFile.Position()) diff = "position";
            else if (!rngtrace::SameRng(o::kRand, r)) diff = "random number state";
            else if (!cut && theirs > 0) {
                if (U32At(co.data()) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                    uint16_t(co[8] | co[9] << 8) != ob.templateIndex)
                    diff = "object fields";
                else diff = CompareLists(ours, lists, co.data());
                if (diff.empty() && std::memcmp(g + o::kArtifactBanned, banned.data(), banned.size()) != 0)
                    diff = "artifactBanned";
                for (int64_t off = kGameTailFrom; off < kGameTailEnd && diff.empty(); ++off)
                    if (const uint8_t* p = GameTailByte(scen, tail, off); p && *p != g[off])
                        diff = "game byte +0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%llx", (long long)off); return std::string(b); }();
                if (diff.empty())
                    for (const int32_t a : ours.quests.size() > questsBefore ? ours.quests.back().artifacts : std::vector<int32_t>{})
                        hackedArtifacts += a < 0 || a >= h3::game::kArtifactCount;
            }
            if (!diff.empty() && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "map " + std::to_string(m) + " object " + std::to_string(i) +
                                                   (hut ? " seer hut" : " quest guard") + " version " +
                                                   std::to_string(version) + ": " + diff);
            if (cut || !diff.empty()) break;  // after a short read the values differ (stale stack bytes)
        }
    }
    // SP-F64: a seerhut.txt whose name rows are all empty (a modded LOD): g_seerHutNames stays without a buffer, so
    // TSeerHut::read takes size()'s NULL arm (GOG 0x574940: `mov ecx,[0x69fab8]; test [ecx+4]`) and then divides by
    // zero (rand() % 0, 0x574a29). No catch(...) up the map-load chain (homm3-decomp: the only game ones are
    // TAdventureMapWindow::open's and the artifact tables'), so the original crashes; ours refuses at the first hut.
    int emptyNameHuts = 0;
    for (int k = 0; k < 4 && bad < 8; ++k) {
        const int32_t version = k % 2 ? kVersionSoD : kVersionAB;
        std::memcpy(g + o::kVersion, &version, 4);
        ClearLists(g, fm);
        lists.Mark();
        std::vector<uint8_t> bytes;
        for (int j = 0; j < 3; ++j) bytes.push_back(uint8_t(rng()));
        put(bytes, 0, 4);  // template 0: the seer hut
        put(bytes, uint32_t(rng()), 4);
        bytes.push_back(uint8_t(rng()));
        clean = true;
        seerHut(bytes, version);
        MemoryMapFile theirsFile(bytes), oursFile(bytes);
        h3::Random r;
        h3::game::SeerHutTexts noNames = texts.seerHut;
        noNames.names.clear();
        ScenarioState scen;
        std::array<uint8_t, h3::game::kArtifactCount> randomArts{};
        h3::adv::VisitState visits;
        ObjectReadContext ctx;
        ctx.templates = &templates;
        ctx.version = version;
        ctx.mapWidth = ctx.mapHeight = 144;
        ctx.rng = &r;
        ctx.seerHut = &noNames;
        ctx.artifacts = &arts;
        ctx.artifactBanned = &scen.artifactBanned;
        ctx.scenario = &scen;
        ctx.tail = ScenarioTail{&randomArts, &visits};
        ctx.filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
        ref::CallCdecl<void>(o::kSrand, uint32_t(k + 77));
        r.Seed(uint32_t(k + 77));
        MapObjects ours;
        MapObject ob;
        const int res = ReadMapObject(oursFile, ob, 0, ours, ctx);
        // The image's name vector emptied to no buffer (begin and end NULL) for the read, put back after it.
        uint8_t* names = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(o::kSeerNamesPtr)));
        uint32_t saved[3];
        std::memcpy(saved, names + 4, 12);
        std::memset(names + 4, 0, 12);
        std::vector<uint8_t> co(12, 0);
        std::memset(co.data(), 0xFF, 7);
        co[8] = co[9] = 0xFF;
        const uint32_t fault = throwcatch::CallGuarded([&] {
            ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                               static_cast<void*>(co.data()), version);
        });
        std::memcpy(names + 4, saved, 12);
        ++emptyNameHuts;
        if ((res != kNotReproduced || fault != EXCEPTION_INT_DIVIDE_BY_ZERO) && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "SP-F64 empty seer names: ours " + std::to_string(res) + ", image fault " +
                                               std::to_string(fault));
    }
    std::printf("  SP-F64: %d seer huts read with an empty name table (ours refuses, the image's DIV by 0)\n", emptyNameHuts);
    MapStand::Use(st.gameObj.data());
    PurgeRefCache("seerhut.txt");
    std::string q, rw;
    for (const auto& kv : questTypes) q += " " + std::to_string(kv.first) + ":" + std::to_string(kv.second);
    for (const auto& kv : rewardTypes) rw += " " + std::to_string(kv.first) + ":" + std::to_string(kv.second);
    std::printf("  %d maps, %d objects: %d compared (%d cut), %d not reproduced (%d out of seer names, the image's DIV by 0: %d), %d stream errors\n"
                "  quest types:%s\n  reward types (12: 12..255):%s\n",
                maps, objects, compared, cuts, skipped, exhausted, divFaults, errors, q.c_str(), rw.c_str());
    std::printf("  GF-IO13-B2: %d quest artifacts outside 0..143 compared\n", hackedArtifacts);
    CHECK_EQ(bad, 0);
    CHECK_EQ(divFaults, exhausted);
}

// Synthetic heroes, prisons and random heroes: structured records of all three versions through every branch (names up
// to and past 159 bytes, zeros inside names, experience below 40 in a campaign, skill lists and backpacks running over
// the following fields, AB spell bytes, biographies), random owners, hero numbers, lobby heroes, town types, hero
// classes, heroOwner and heroMayBeHiredBy, random setup contents, odd templates, cut data.
TEST(Diff_H3m_HeroesSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    MapStand st(game);
    CHECK(st.Ready());
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    uint8_t* g = NewGame();
    MapStand::Use(g);
    uint8_t* fm = g + o::kFullMap;
    const bool rus = ref::CurrentBuild() == ref::Build::Rus;
    const bool trace = std::getenv("H3_TRACE") != nullptr;

    std::mt19937 rng(1934);
    auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
    std::vector<ObjectTemplate> templates;
    for (int32_t type : {34, 62, 70})
        for (int k = 0; k < 6; ++k) {
            ObjectTemplate t;
            t.type = type;
            t.width = uint8_t(1 + pick(8));
            t.height = uint8_t(1 + pick(6));
            const uint32_t m = pick(4);  // no entrance, one, several, random
            if (m == 1) t.entrances = 1ull << pick(48);
            else if (m == 2) t.entrances = (uint64_t(rng()) << 16 | rng()) & 0x0000F0F0F0F0F0F0ull;
            else if (m == 3) t.entrances = (uint64_t(rng()) << 32 | rng()) & 0xFFFFFFFFFFFFull;
            templates.push_back(t);
        }
    {  // larger than the 8×6 mask: findTrigger throws
        ObjectTemplate t;
        t.type = 34;
        t.width = 9;
        t.height = 7;
        templates.push_back(t);
    }
    SetTemplates(fm, templates);

    // Every run starts from this state on both sides: random setup bytes, some biographies.
    ScenarioState base;
    for (uint8_t& b : base.heroSetups) b = uint8_t(rng());
    for (int i = 0; i < h3::game::kHeroCount; i += 7) base.biographies[size_t(i)] = "biography " + std::to_string(i);
    GameStart baseStart;
    TableHeroClasses(baseStart);

    int bad = 0, runs = 0, compared = 0, cuts = 0, skipped = 0, exact = 0, oorCompared = 0, oorSkipped = 0;
    int firstWrites = 0, pastRecords = 0, beforeSetupRecords = 0, heroRecordWrites = 0;
    int perVersion[3] = {};
    // GF-IO-03c / BT-Q7-4: ids 167+ write their setup record into the hero records (game+0x21620), 156 into the game
    // fields before SGameSetupOptions (game+0x1f454..+0x1f6a0). The image's hero records get random bytes once (their
    // biographies' strings left alone); ours reads them back before each case, and both blocks are compared after it.
    constexpr size_t kHeroRecords = h3::game::kGameHeroes, kRecord = h3::game::kHeroStateSize;
    auto bioByte = [](size_t k) {
        return k >= h3::game::kHeroBiographyOffset && k < h3::game::kHeroBiographyOffset + h3::game::kHeroBiographySize;
    };
    for (size_t i = 0; i < size_t(h3::game::kHeroCount); ++i)
        for (size_t k = 0; k < kRecord; ++k)
            if (!bioByte(k)) g[kHeroRecords + i * kRecord + k] = uint8_t(rng());
    std::vector<h3::game::HeroState> heroes(static_cast<size_t>(h3::game::kHeroCount));
    std::array<uint8_t, kGameBeforeSetupSize> beforeSetup{};
    // GF-IO-03: owners outside -1..7 (m_startingHero[owner] at game+0x1f844 + 4*owner reads the setup record and
    // mapInfo), name lengths around the 100-byte buffer and the saved `this` at [EBP-0x30], hero ids past the 156.
    const uint8_t kOwners[] = {8, 9, 10, 15, 0x40, 0x7F, 0x80, 0x97, 0x98, 0xC0, 0xFE};
    const uint32_t kNameLengths[] = {99, 100, 101, 159, 160, 161};
    // 157 writes its record into the setup record's tail and mapInfo (GF-IO-03c); the others are refused.
    const uint8_t kHeroIds[] = {156, 157, 157, 158, 166, 167, 168, 200, 254};
    std::array<uint8_t, 0x1cc> setup{};
    MapHeader header;
    // GF-IO-03a writes into the image's mapInfo: restored before each case and at the end.
    const std::vector<uint8_t> mapInfo0(g + a::kMapInfo, g + a::kMapInfo + kHeaderSize);
    for (int iter = 0; iter < test::Cases(30000); ++iter) {
        std::memcpy(g + a::kMapInfo, mapInfo0.data(), mapInfo0.size());
        const int vi = int(pick(3));
        const int32_t version = std::array<int32_t, 3>{kVersionRoE, kVersionAB, kVersionSoD}[size_t(vi)];
        const int32_t size = int32_t(36 + pick(110));
        std::memcpy(g + o::kVersion, &version, 4);
        int32_t* sz = At<int32_t>(a::kMapSize);
        sz[0] = sz[1] = size;

        // Hero availability, players and hero classes.
        ScenarioState s = base;
        // Owner modes: no hero free, all free, a single free hero, random.
        const uint32_t ownerMode = pick(12), hireMode = pick(12), classMode = pick(8), single = pick(156);
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            const uint32_t k = pick(10);
            s.heroOwner[size_t(i)] = ownerMode == 0 ? 0x40
                                     : ownerMode == 1 ? 0xFF
                                     : ownerMode == 2 ? (uint32_t(i) == single ? 0xFF : 0x40)
                                     : k < 6 ? 0xFF : k < 8 ? 0x40 : uint8_t(pick(8));
            s.heroMayBeHiredBy[size_t(i)] = hireMode == 0 ? 0 : hireMode == 1 || pick(5) < 3 ? 0xFF : int32_t(pick(256));
        }
        GameStart gs = baseStart;
        gs.rus = rus;
        gs.campaign = pick(4) == 0;
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            if (classMode == 0) gs.heroClasses[size_t(i)] = int32_t(pick(18));
            else if (classMode == 1) gs.heroClasses[size_t(i)] = 5;
            else if (classMode == 2) gs.heroClasses[size_t(i)] = std::array<int32_t, 4>{-1, 18, 100, 3}[pick(4)];
        }
        for (int k = 0; k < kPlayerCount; ++k) {
            gs.townType[size_t(k)] = pick(10) < 8 ? int32_t(pick(9)) : std::array<int32_t, 4>{-1, 9, 0x7FFFFFFF, -100}[pick(4)];
            gs.heroMaybe[size_t(k)] = pick(4) == 0 ? int32_t(pick(156)) : -1;
            const uint32_t l = pick(10);
            gs.lobbyHeroes[size_t(k)] = l < 7 ? -1 : l < 9 ? int32_t(pick(156)) : std::array<int32_t, 3>{-2, 156, 400}[pick(3)];
        }
        gs.heroMaybeBefore = std::array<int32_t, 4>{0, -1, 0x05000000, int32_t(rng())}[pick(4)];

        bool oor = false;
        uint8_t ownerByte = 0;
        // The record: x, y, z, template index, 5 padding bytes, then the hero data.
        std::vector<uint8_t> b;
        auto u8 = [&](uint32_t v) { b.push_back(uint8_t(v)); };
        auto u16 = [&](uint32_t v) {
            u8(v);
            u8(v >> 8);
        };
        auto u32 = [&](uint32_t v) {
            u16(v);
            u16(v >> 16);
        };
        auto flag = [&](bool on) { u8(on ? (pick(4) == 0 ? (rng() | 1) : 1) : 0); };
        auto art = [&](uint32_t v) {
            if (version == kVersionRoE) u8(v);
            else u16(v);
        };
        const bool inside = pick(4) != 0;
        u8(inside ? pick(uint32_t(size)) : rng());
        u8(inside ? pick(uint32_t(size)) : rng());
        u8(pick(3));
        const uint32_t templ = pick(40) == 0 ? uint32_t(templates.size() - 1) : pick(uint32_t(templates.size() - 1));
        u32(templ);
        for (int k = 0; k < 5; ++k) u8(rng());
        if (version != kVersionRoE) u32(rng());  // identifier
        {
            const uint32_t k = pick(10);
            const uint8_t owner = uint8_t(k < 6 ? pick(8) : k < 8 ? 0xFF : k < 9 ? kOwners[pick(sizeof kOwners)] : rng());
            oor = owner > 7 && owner != 0xFF;
            ownerByte = owner;
            u8(owner);
        }
        {
            const uint32_t k = pick(20);
            u8(k < 9 ? pick(156) : k < 16 ? 0xFF : k < 17 ? 0x80 + pick(2) : k < 18 ? kHeroIds[pick(sizeof kHeroIds)] : rng());  // hero
        }
        const bool hasName = pick(2) != 0;
        flag(hasName);
        if (hasName) {
            const uint32_t k = pick(40);
            const uint32_t len = k < 20 ? pick(13) : k < 33 ? 13 + pick(28) : k < 35 ? 41 + pick(59) : k < 36 ? kNameLengths[pick(6)]
                                 : k < 38 ? 100 + pick(60) : k < 39 ? 160 + pick(100) : rng();
            u32(len);
            for (uint32_t i = 0; i < len && i < 300; ++i) u8(pick(len < 100 ? 30 : 600) == 0 ? 0 : 'A' + pick(26));
        }
        auto expValue = [&]() {
            const uint32_t k = pick(4);
            return k == 0 ? 0 : k == 1 ? pick(40) : k == 2 ? 40 + pick(100) : rng();
        };
        if (version == kVersionRoE || version == kVersionAB) {
            u32(expValue());
        } else {
            const bool has = pick(2) != 0;
            flag(has);
            if (has) u32(expValue());
        }
        const bool hasPortrait = pick(2) != 0;  // portrait
        flag(hasPortrait);
        if (hasPortrait) u8(rng());
        const bool hasSkills = pick(2) != 0;  // secondary skills
        flag(hasSkills);
        if (hasSkills) {
            const uint32_t k = pick(20);
            const int32_t n = k < 14 ? int32_t(pick(9)) : k < 17 ? int32_t(9 + pick(30)) : k < 18 ? int32_t(0x2D0 + pick(16))
                              : k < 19 ? -int32_t(pick(5)) : int32_t(rng());
            u32(uint32_t(n));
            for (int32_t i = 0; i < n && i < 0x2E0; ++i) {
                u8(pick(4) == 0 ? rng() : pick(28));
                u8(pick(4));
            }
        }
        const bool hasArmy = pick(2) != 0;  // army
        flag(hasArmy);
        if (hasArmy)
            for (int k = 0; k < 7; ++k) {
                art(pick(3) == 0 ? 0xFFFF : pick(150));
                u16(rng());
            }
        u8(pick(3));  // formation
        const bool hasArts = pick(2) != 0;
        flag(hasArts);
        if (hasArts) {
            for (int k = 0; k < (version == kVersionSoD ? 19 : 18); ++k) art(pick(4) == 0 ? 0xFFFF : pick(144));
            const uint32_t k = pick(10);
            const uint32_t n = k < 6 ? pick(5) : k < 8 ? 60 + pick(10) : k < 9 ? 0x100 + pick(5) : rng();
            u16(n);
            for (uint32_t i = 0; i < (n & 0xFF) && i < 70; ++i) art(i == 64 && pick(2) ? pick(66) : pick(144));
        }
        u8(rng());  // patrol radius
        bool positionKnown = false;  // the stack bits of the position words (SoD spells, any AB spell)
        if (version != kVersionRoE) {
            const bool hasBio = pick(3) == 0;
            flag(hasBio);
            if (hasBio) {
                const uint32_t len = pick(10) < 8 ? pick(40) : pick(2) ? 0xFFFFFFFFu : 0x200 + pick(0x300);
                u32(len);
                for (uint32_t i = 0; i < len && i < 0x1000; ++i) u8(pick(20) == 0 ? 0 : 'a' + pick(26));
            }
            u8(pick(3) == 0 ? 0xFF : pick(4) == 0 ? rng() : pick(2));  // gender
            if (version == kVersionAB) {
                const uint32_t k = pick(10);
                const uint32_t spell = k < 4 ? 0xFE : k < 7 ? pick(70) : k < 8 ? 0xFF : k < 9 ? 70 + pick(130) : rng() & 0xFF;
                u8(spell);
                positionKnown = spell != 0xFE;
            } else {
                const bool hasSpells = pick(2) != 0;
                flag(hasSpells);
                if (hasSpells)
                    for (int k = 0; k < 9; ++k) u8(rng());
                positionKnown = hasSpells;
                const bool hasPrimary = pick(2) != 0;
                flag(hasPrimary);
                if (hasPrimary)
                    for (int k = 0; k < 4; ++k) u8(rng());
            }
        }
        for (int k = 0; k < 16; ++k) u8(rng());
        const bool cut = pick(8) == 0;
        if (cut) b.resize(pick(uint32_t(b.size())));

        // The setup record gets random bytes (now and then a dword of -1 at an out-of-range owner's first hero), then
        // PutHeroState writes the fields ours keeps; ours reads the record and mapInfo as the image holds them.
        for (uint32_t k = 0; k < 0x1cc; ++k) g[o::kTownType - 0x10 + k] = uint8_t(pick(3) ? rng() : pick(2) ? 0 : 0xFF);
        PutHeroState(g, s, gs);
        // GF-IO-03a: half of the out-of-range owners find -1 in their first-hero dword (game+0x1f844 + 4*owner) and
        // write the hero id there: in the setup record (a town type for -101..-94: the live field too) or in mapInfo
        // outside its containers.
        auto headerContainer = [](size_t k) {  // mapInfo's VC6 containers (as Diff_H3m_TownsSynthetic)
            return (k >= 0x20 && k < 0x30) || (k >= 0x2C0 && k < 0x2F0) ||
                   (k >= kSlotOffset && k < kSlotOffset + 8 * kSlotSize && (k - kSlotOffset) % kSlotSize >= 0x34);
        };
        const int64_t firstAt = 0x1f844 + 4 * int64_t(int8_t(ownerByte));
        bool firstMinusOne = false;
        if (oor && pick(2)) {
            const int64_t headerOff = firstAt - a::kMapInfo;
            const bool inSetup = firstAt >= o::kTownType - 0x10 && firstAt + 4 <= a::kMapInfo;
            const bool inHeader = headerOff >= 0 && headerOff + 4 <= int64_t(kHeaderSize) &&
                                  !headerContainer(size_t(headerOff)) && !headerContainer(size_t(headerOff + 3));
            if (inSetup || inHeader) {
                std::memset(g + firstAt, 0xFF, 4);
                firstMinusOne = true;
                const int64_t t = firstAt - o::kTownType;
                if (t >= 0 && t < 4 * kPlayerCount) gs.townType[size_t(t / 4)] = -1;
            }
        }
        std::memcpy(setup.data(), g + o::kTownType - 0x10, setup.size());
        for (size_t k = 0; k < kHeaderSize; ++k) header.SetU8(k, g[a::kMapInfo + k]);
        MemoryMapFile theirsFile(b), oursFile(b);
        MapObjects ours;
        h3::Random r;
        ObjectReadContext ctx;
        ctx.templates = &templates;
        ctx.version = version;
        ctx.mapWidth = ctx.mapHeight = size;
        ctx.scenario = &s;
        ctx.rng = &r;
        ctx.start = &gs;
        ctx.townTypes = gs.townType;
        ctx.setup = &setup;
        ctx.header = &header;
        ctx.writableHeader = &header;
        for (size_t i = 0; i < heroes.size(); ++i) h3::game::HeroFromBytes(g + kHeroRecords + i * kRecord, heroes[i]);
        std::memcpy(beforeSetup.data(), g + kGameBeforeSetup, beforeSetup.size());
        ctx.heroes = &heroes;
        ctx.beforeSetup = &beforeSetup;
        ctx.filePointer = uint32_t(uintptr_t(static_cast<MapFile*>(&theirsFile)));
        const uint32_t seed = uint32_t(iter * 7919 + 5);
        r.Seed(seed);
        MapObject ob;
        const int res = ReadMapObject(oursFile, ob, 0, ours, ctx);
        ++runs;
        if (res == kNotReproduced) {
            ++skipped;
            oorSkipped += oor;
            continue;
        }
        oorCompared += oor;
        firstWrites += firstMinusOne;
        pastRecords += ob.setup == uint32_t(h3::game::kHeroCount + 1);
        beforeSetupRecords += ob.setup == uint32_t(h3::game::kHeroCount);
        heroRecordWrites += ob.setup >= uint32_t(h3::game::kHeroCount + 11) && ob.setup < 0x100;
        std::vector<uint8_t> co(12, 0);
        std::memset(co.data(), 0xFF, 7);
        co[8] = co[9] = 0xFF;
        if (trace) {
            std::printf("  [trace] iteration %d version %d cut %d data", iter, version, int(cut));
            for (size_t k = 12; k < b.size() && k < 40; ++k) std::printf(" %02x", b[k]);
            std::printf("\n");
            std::fflush(stdout);
        }
        ref::CallCdecl<void>(o::kSrand, seed);
        const int theirs = ref::CallThis<int>(o::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile),
                                              static_cast<void*>(co.data()), version);
        ++compared;
        ++perVersion[vi];
        if (cut) ++cuts;
        std::string diff;
        if (theirs != res) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(res);
        else if (theirsFile.Position() != oursFile.Position()) diff = "position";
        else if (!cut && theirs > 0) {
            if (U32At(co.data()) != ob.setup || co[4] != ob.x || co[5] != ob.y || co[6] != ob.z ||
                uint16_t(co[8] | co[9] << 8) != ob.templateIndex)
                diff = "object fields";
            std::array<bool, h3::game::kHeroCount> maskPos{};
            if (!positionKnown && ob.setup < uint32_t(h3::game::kHeroCount)) maskPos[ob.setup] = true;
            if (positionKnown) ++exact;
            if (diff.empty()) diff = CompareHeroState(g, s, gs, maskPos);
            if (diff.empty() && !rngtrace::SameRng(o::kRand, r)) diff = "random state";
        }
        // The setup record and mapInfo after the read (GF-IO-03a's write of the id; the rest unchanged).
        for (int64_t k = 0; k < int64_t(setup.size()) + int64_t(kHeaderSize) && diff.empty(); ++k) {
            const int64_t at = o::kTownType - 0x10 + k;
            int v = 0;
            if (!h3::map::GameSetupOrHeaderByte(ctx, at, v)) continue;
            if (uint8_t(v) != g[at])
                diff = "game byte +" + std::to_string(at) + " (setup / mapInfo): image " + std::to_string(g[at]) +
                       " ours " + std::to_string(uint8_t(v)) + (cut ? ", cut at " + std::to_string(b.size()) : "");
        }
        // The game fields before the setup record and the hero records (GF-IO-03c, BT-Q7-4).
        for (size_t k = 0; k < beforeSetup.size() && diff.empty(); ++k)
            if (beforeSetup[k] != g[kGameBeforeSetup + k])
                diff = "game byte +" + std::to_string(kGameBeforeSetup + int64_t(k)) + " (before the setup): image " +
                       std::to_string(g[kGameBeforeSetup + k]) + " ours " + std::to_string(beforeSetup[k]);
        if (diff.empty() && ob.setup > uint32_t(h3::game::kHeroCount + 1)) {
            uint8_t raw[kRecord];
            for (size_t i = 0; i < heroes.size() && diff.empty(); ++i) {
                h3::game::HeroToBytes(heroes[i], raw);
                for (size_t k = 0; k < kRecord && diff.empty(); ++k)
                    if (!bioByte(k) && raw[k] != g[kHeroRecords + i * kRecord + k])
                        diff = "hero record " + std::to_string(i) + " +" + std::to_string(k) + ": image " +
                               std::to_string(g[kHeroRecords + i * kRecord + k]) + " ours " + std::to_string(raw[k]);
            }
        }
        if (!diff.empty() && trace) {
            std::printf("  [trace] iteration %d record (%zu bytes):", iter, b.size());
            for (uint8_t x : b) std::printf(" %02x", x);
            std::printf("\n");
        }
        if (!diff.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "iteration " + std::to_string(iter) + " type " +
                                               std::to_string(templates[templ].type) + " version " +
                                               std::to_string(version) + ": " + diff);
    }
    std::memcpy(g + a::kMapInfo, mapInfo0.data(), mapInfo0.size());
    *At<uint8_t>(a::kCampaignFlag) = 0;
    for (int k = 0; k < kPlayerCount; ++k) At<int32_t>(o::kLobbyHeroes)[k] = -1;
    MapStand::Use(st.gameObj.data());
    std::printf("  %d synthetic heroes: %d compared (RoE %d, AB %d, SoD %d; %d cut; %d with the position's stack bits "
                "defined), %d not reproduced; owners outside -1..7: %d compared (%d writing the id over a -1), %d not "
                "reproduced; hero 157's record over the setup and mapInfo: %d compared (GF-IO-03c); hero 156's over the "
                "game fields before the setup: %d compared, ids 167+ over the hero records: %d compared (BT-Q7-4)\n",
                runs, compared, perVersion[0], perVersion[1], perVersion[2], cuts, exact, skipped, oorCompared,
                firstWrites, oorSkipped, pastRecords, beforeSetupRecords, heroRecordWrites);
    CHECK_EQ(bad, 0);
    CHECK(oorCompared > 0);
    CHECK(firstWrites > 0);
    CHECK(pastRecords > 0);
    CHECK(beforeSetupRecords > 0);
    CHECK(heroRecordWrites > 0);
}

// Diff test of the .h3m global events (h3/map/h3m_events.*, spec re/notes/h3m.md §7): NewfullMap::readTimedEventList
// on the test maps and on synthetic lists. The events follow the objects, and not every object type is ported yet, so
// the image reads each map's objects with its own readObject (set up as in Diff_H3m_Objects) to find where they start.
#include <array>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "h3/map/h3m_events.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_scenario.h"
#include "h3/res/gzip.h"
#include "test.h"
#include "difftest/leak_trace.h"

using namespace h3::map;
using namespace h3mtest;

namespace {
namespace ev {
constexpr ref::Addr kReadEvents = {0x4fc690, 0x4fc3b0};   // thiscall NewfullMap::readTimedEventList(file, int version)
constexpr ref::Addr kReadObject = {0x503450, 0x503140};   // thiscall NewfullMap::readObject(file, CObject*, int version)
constexpr ref::Addr kGameCtor = {0x4cdbe0, 0x4cdce0};     // thiscall game::game()
constexpr ref::Addr kNew = {0x617492, 0x616532};          // cdecl operator new(size)
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};        // cdecl srand(seed)
constexpr ref::Addr kInitSeerHut = {0x56c6b0, 0x56c3e0};  // fastcall() -> u8: seerhut.txt
constexpr ref::Addr kSeerNamesPtr = {0x69e780, 0x69eb30}; // vector<string>* of seer names
constexpr ref::Addr kSeerNames = {0x69fb08, 0x69eb20};    // the vector itself
constexpr ref::Addr kLobbyHeroes = {0x69fb80, 0x69eb9c};  // i32[8]: heroes chosen in the lobby
constexpr uint32_t kTownType = 0x1f6b0;                   // game -> playersInfo.townType[8]
constexpr uint32_t kHeroMaybe = 0x1f844;                  // game -> playersInfo.heroMaybe[8]
constexpr uint32_t kFullMap = 0x1fb70;                    // game -> NewfullMap
constexpr uint32_t kVersion = 0x1f86c;                    // game -> mapInfo.version
constexpr uint32_t kEvents = 0x80;                        // NewfullMap -> vector<TTimedEvent> (0x34)
}  // namespace ev

size_t VecCount(const uint8_t* v, size_t elem) {
    const uint8_t* b = Ptr(v + 4);
    return b ? size_t(Ptr(v + 8) - b) / elem : 0;
}

// initializeSeerHutText appends the names to the global vector on every call (other tests call it too). While this
// object lives the vector starts empty; afterwards the previous one is back (ours leaks). So the number of names — it
// decides where maps with many seer huts stop — neither depends on the tests before nor changes for those after.
struct OwnSeerNames {
    OwnSeerNames() : vec(At<uint8_t>(ev::kSeerNames)) {
        std::memcpy(saved, vec + 4, 12);
        std::memset(vec + 4, 0, 12);
    }
    ~OwnSeerNames() { std::memcpy(vec + 4, saved, 12); }
    uint8_t* vec;
    uint8_t saved[12];
};

// What NewfullMap::read clears before reading objects (as Diff_H3m_Objects): end := begin, the elements are leaked.
void ClearMapLists(uint8_t* game, uint8_t* fm) {
    auto clear = [](uint8_t* v) { std::memcpy(v + 8, v + 4, 4); };
    for (uint32_t off : {0x30u, 0x40u, 0x50u, 0x60u, 0x70u, 0x80u, 0x90u, 0xA0u, 0xB0u, 0xC0u}) clear(fm + off);
    for (uint32_t off : {0x21610u, 0x94u, 0x4e378u, 0x4e388u, 0x4e398u, 0x4e3a8u, 0x4e3b8u, 0x1f680u, 0x4e3c8u, 0x4e3d8u,
                         0x4e7bcu})
        clear(game + off);
}

// The image's NewfullMap template list (+0x00) from ours: the fields readObject uses.
void SetImageTemplates(uint8_t* fm, const std::vector<ObjectTemplate>& templates) {
    const size_t nt = templates.size();
    uint8_t* templ = static_cast<uint8_t*>(ref::CallCdecl<void*>(ev::kNew, unsigned(nt * 0x44 + 4)));
    leaktrace::Track(templ);
    std::memset(templ, 0, nt * 0x44);
    for (size_t i = 0; i < nt; ++i) {
        uint8_t* e = templ + i * 0x44;
        const ObjectTemplate& tp = templates[i];
        e[0x10] = tp.width;
        e[0x11] = tp.height;
        std::memcpy(e + 0x14, &tp.colors, 8);
        std::memcpy(e + 0x1C, &tp.passability, 8);
        std::memcpy(e + 0x24, &tp.shadow, 8);
        std::memcpy(e + 0x2C, &tp.entrances, 8);
        std::memcpy(e + 0x38, &tp.type, 4);
        std::memcpy(e + 0x3C, &tp.subtype, 4);
        e[0x40] = tp.flat;
    }
    const uint32_t tb = uint32_t(uintptr_t(templ)), te = uint32_t(uintptr_t(templ + nt * 0x44));
    std::memcpy(fm + 4, &tb, 4);
    std::memcpy(fm + 8, &te, 4);
    std::memcpy(fm + 12, &te, 4);
}

// Our reading up to the first object: header and loadMap data, cells, templates, object count.
struct ParsedMap {
    MapHeader h;
    ScenarioState scenario;
    MapBody body;
    std::vector<ObjectTemplate> templates;
    uint32_t objectCount = 0;
    size_t bodyAt = 0, objectsAt = 0;
};
// Empty, or why the map is not read that far.
std::string ParseMapToObjects(const std::vector<uint8_t>& bytes, const TraitTables& t, const TemplateContext& tctx,
                              ParsedMap& p) {
    MemoryMapFile f(bytes);
    ScenarioReadContext c;
    c.artifacts = &t.arts;
    c.spells = &t.spells;
    p.scenario.heroMayBeHiredBy.fill(0xFF);
    const ScenarioResult sr = ReadScenario(f, p.h, p.scenario, c);
    if (sr != ScenarioResult::Ok)
        return sr == ScenarioResult::Failed ? "header/loadMap data: version " + std::to_string(p.h.Version())
                                            : "header/loadMap data not reproduced";
    p.bodyAt = f.Position();
    if (!InitMapBody(p.body, p.h.Size(), p.h.U8(0x1C))) return "map size";
    if (ReadMapLayer(f, p.body, 0) < 0) return "cells";
    if (p.body.underground && ReadMapLayer(f, p.body, 1) < 0) return "cells";
    uint32_t n = 0;
    if (f.Read(&n, 4) != 4) return "template count";
    p.templates.resize(n);
    for (uint32_t i = 0; i < n; ++i) {
        const int r = ReadObjectTemplate(f, p.templates[i], tctx);
        if (r != 1 && r != kTemplateNoMask) return "template " + std::to_string(i) + ": " + std::to_string(r);
    }
    if (f.Read(&p.objectCount, 4) != 4) return "object count";
    p.objectsAt = f.Position();
    return {};
}

// One readTimedEventList on both sides from the same bytes; the image's list and ours as they are (carried over).
struct EventRun {
    int theirs = 0, ours = 0;
    std::string diff;
};
EventRun RunEvents(uint8_t* fm, std::vector<TimedEvent>& events, const std::vector<uint8_t>& bytes, size_t failAt,
                   int32_t version) {
    EventRun run;
    MemoryMapFile theirsFile(bytes, failAt), oursFile(bytes, failAt);
    run.ours = ReadTimedEvents(oursFile, events, version, uint32_t(uintptr_t(&theirsFile)));
    if (run.ours == kNotReproduced) return run;
    run.theirs = ref::CallThis<int>(ev::kReadEvents, static_cast<void*>(fm), static_cast<MapFile*>(&theirsFile), version);
    if (run.theirs != run.ours) run.diff = "result " + std::to_string(run.theirs) + " vs " + std::to_string(run.ours);
    else if (theirsFile.Position() != oursFile.Position()) run.diff = "position";
    else if (run.ours == 0) run.diff = CompareEvents(events, fm);
    return run;
}

// The image's vector<TTimedEvent> the reads left in the stand's NewfullMap (+0x84 begin, +0x88 end): its events
// destroyed (their strings) and its buffer freed, so the test leaves the image's heap as it found it (0x100000 events
// are 53 MB, kept until the process ends otherwise).
void FreeImageEvents(uint8_t* fm) {
    using Destroy = void(__stdcall*)(void* first, void* last);  // VECTOR_DESTROY TTimedEvent, GOG 0x508220
    void* const first = reinterpret_cast<void*>(uintptr_t(U32At(fm + ev::kEvents + 4)));
    void* const last = reinterpret_cast<void*>(uintptr_t(U32At(fm + ev::kEvents + 8)));
    if (!first || ref::CurrentBuild() != ref::Build::Gog) return;
    reinterpret_cast<Destroy>(uintptr_t(0x508220))(first, last);
    ref::CallCdecl<void>(ref::Addr{0x619bb0, 0x6195e0}, first);  // free
    std::memset(fm + ev::kEvents + 4, 0, 12);
}
}  // namespace

TEST(Diff_H3m_Events) {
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
    const OwnSeerNames seer;
    CHECK_EQ(int(ref::CallFast<uint8_t>(ev::kInitSeerHut)), 1);
    *At<uint32_t>(ev::kSeerNamesPtr) = uint32_t(ev::kSeerNames);
    const size_t seerNames = VecCount(seer.vec, 0x10);
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    TraitTables traits;
    std::vector<h3::game::ObjectTypeTraits> types(h3::game::kObjectTypeCount);
    const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) types[size_t(i)].id = int32_t(U32At(settings + 0x10 * i + 8));
    TemplateContext tctx;
    tctx.lods = &st.set;
    tctx.types = &types;

    uint8_t* g = static_cast<uint8_t*>(ref::CallCdecl<void*>(ev::kNew, unsigned(a::kGameSize)));
    std::memset(g, 0, a::kGameSize);
    ref::CallThis<void*>(ev::kGameCtor, static_cast<void*>(g));
    leaktrace::TrackObject(g, leaktrace::kGameDtor);  // destroyed after the test (leak_trace.h)
    MapStand::Use(g);
    uint8_t* fm = g + ev::kFullMap;

    int bad = 0, read = 0, compared = 0, events = 0, cuts = 0, errors = 0;
    int withText = 0, sodHumansOff = 0, repeating = 0;
    std::vector<std::string> skipped, notRead;
    std::map<size_t, int> tails;  // bytes after the events -> maps
    int zeroTails = 0;
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        ParsedMap p;
        const std::string name = maps[mi].filename().string();
        const std::string why = ParseMapToObjects(bytes, traits, tctx, p);
        if (!why.empty()) {
            notRead.push_back(name + " (" + why + ")");
            continue;
        }
        ++read;
        const int32_t version = p.h.Version();

        // Image state for this map (as Diff_H3m_Objects).
        std::memcpy(g + ev::kVersion, &version, 4);
        const int32_t mapKind = 2;
        std::memcpy(g + a::kMapKind, &mapKind, 4);
        int32_t* size = At<int32_t>(a::kMapSize);
        size[0] = size[1] = p.h.Size();
        std::memcpy(g + 0x4a, p.scenario.disabledSpells.data(), p.scenario.disabledSpells.size());
        std::memcpy(g + 0x4e658, p.scenario.bannedSkills.data(), p.scenario.bannedSkills.size());
        for (int k = 0; k < 8; ++k) {
            At<int32_t>(ev::kLobbyHeroes)[k] = -1;
            const int32_t town = 0, none = -1;
            std::memcpy(g + ev::kTownType + 4 * k, &town, 4);
            std::memcpy(g + ev::kHeroMaybe + 4 * k, &none, 4);
        }
        std::memcpy(g + 0x4df18, p.scenario.heroOwner.data(), p.scenario.heroOwner.size());
        std::memcpy(g + 0x4dfb4, p.scenario.heroMayBeHiredBy.data(), 4 * p.scenario.heroMayBeHiredBy.size());
        const size_t nt = p.templates.size();
        SetImageTemplates(fm, p.templates);
        ClearMapLists(g, fm);
        {
            MemoryMapFile cells(std::vector<uint8_t>(bytes.begin() + ptrdiff_t(p.bodyAt), bytes.end()));
            ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm), p.h.Size(), uint32_t(p.h.U8(0x1C)));
            for (int level = 0; level < (p.body.underground ? 2 : 1); ++level)
                ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm), static_cast<MapFile*>(&cells), p.h.Size(), level);
        }

        // The image reads every object; we only need where they end.
        const std::vector<uint8_t> rest(bytes.begin() + ptrdiff_t(p.objectsAt), bytes.end());
        MemoryMapFile objFile(rest);
        std::vector<uint8_t> cobj(12 * size_t(p.objectCount) + 12, 0);
        std::string stop;
        for (uint32_t i = 0; i < p.objectCount && stop.empty(); ++i) {
            const size_t pos = objFile.Position();
            if (pos + 7 > rest.size()) {
                stop = "cut in the objects";
                break;
            }
            const uint32_t ti = U32At(rest.data() + pos + 3) & 0xFFFF;
            if (ti >= nt) stop = "object " + std::to_string(i) + ": template index past the list";
            else if (p.templates[ti].type == 83 && VecCount(fm + 0x60, 0x13) >= seerNames)
                stop = "object " + std::to_string(i) + ": more seer huts than names";  // rand() % 0 in TSeerHut::read
            if (!stop.empty()) break;
            uint8_t* co = cobj.data() + 12 * i;
            std::memset(co, 0xFF, 7);
            co[8] = co[9] = 0xFF;
            ref::CallCdecl<void>(ev::kSrand, uint32_t(mi * 1000003u + i));
            if (ref::CallThis<int>(ev::kReadObject, static_cast<void*>(fm), static_cast<MapFile*>(&objFile),
                                   static_cast<void*>(co), version) < 0)
                stop = "object " + std::to_string(i) + ": read failed";
        }
        if (!stop.empty()) {
            skipped.push_back(name + " (" + stop + ")");
            continue;
        }
        const std::vector<uint8_t> evBytes(rest.begin() + ptrdiff_t(objFile.Position()), rest.end());

        std::vector<TimedEvent> ours;
        const EventRun run = RunEvents(fm, ours, evBytes, SIZE_MAX, version);
        ++compared;
        std::string diff = run.ours == kNotReproduced ? "not reproduced" : run.diff;
        if (diff.empty() && run.ours != 0) diff = "result " + std::to_string(run.ours);
        if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, name + ": " + diff);
        if (!diff.empty()) continue;
        events += int(ours.size());
        for (const TimedEvent& e : ours) {
            withText += !e.text.empty();
            sodHumansOff += version == kVersionSoD && !e.humans;
            repeating += e.period != 0;
        }
        // What follows the events: never read.
        MemoryMapFile probe(evBytes);
        std::vector<TimedEvent> scratch;
        ReadTimedEvents(probe, scratch, version, 0);
        const size_t tail = evBytes.size() - probe.Position();
        ++tails[tail];
        bool zeros = true;
        for (size_t k = probe.Position(); k < evBytes.size(); ++k) zeros = zeros && evBytes[k] == 0;
        zeroTails += zeros;

        // Cuts at every byte of a short event list (or of its first 400 bytes) and stream errors at the same places, on
        // every 7th map; the image's list and ours are carried over between the runs (resized each time).
        if (mi % 7 == 0) {
            const size_t len = std::min<size_t>(probe.Position(), 400);
            for (size_t cut = 0; cut <= len; ++cut)
                for (int kind = 0; kind < 2; ++kind) {
                    const std::vector<uint8_t> head(evBytes.begin(), evBytes.begin() + ptrdiff_t(cut));
                    const EventRun r = kind == 0 ? RunEvents(fm, ours, head, SIZE_MAX, version)  // cut
                                                 : RunEvents(fm, ours, evBytes, cut, version);   // stream error
                    (kind == 0 ? cuts : errors)++;
                    if (!r.diff.empty() && bad++ < 8)
                        test::Fail(__FILE__, __LINE__,
                                   name + (kind == 0 ? " cut " : " error at ") + std::to_string(cut) + ": " + r.diff);
                    if (r.ours == kNotReproduced) {  // the lists may differ from here on: start both again
                        ours.clear();
                        std::memcpy(fm + ev::kEvents + 8, fm + ev::kEvents + 4, 4);
                    }
                }
        }
    }
    PurgeRefCache("objnames.txt");
    PurgeRefCache("seerhut.txt");
    MapStand::Use(st.gameObj.data());
    std::printf("  %d maps, %d event lists compared (%d events: %d with text, %d SoD not for humans, %d repeating), "
                "%d cuts, %d stream errors; %zu seer names\n", read, compared, events, withText, sodHumansOff, repeating,
                cuts, errors, seerNames);
    std::string tailText;
    for (const auto& kv : tails) tailText += " " + std::to_string(kv.first) + ":" + std::to_string(kv.second);
    std::printf("  bytes after the events (never read) -> maps:%s; all zero in %d maps\n", tailText.c_str(), zeroTails);
    for (const std::string& s : skipped) std::printf("  skipped: %s\n", s.c_str());
    for (const std::string& s : notRead) std::printf("  not read up to the objects: %s\n", s.c_str());
    CHECK_EQ(bad, 0);
}

// Synthetic event lists in all three versions: strings of every length class (<= 0 and >= 0xFFFF are not read),
// counts up to 40 (and past the limit), cuts and stream errors anywhere; the image's list and ours carry over between
// runs, so lists also shrink and grow.
TEST(Diff_H3m_EventsSynthetic) {
    const std::string game = test::OriginalDir();
    if (game.empty() || !std::filesystem::exists(game + "/Data")) SKIP("no game data");
    std::vector<uint8_t> fm(a::kFullMapSize, 0);  // only +0x80 is used
    std::vector<TimedEvent> ours;
    std::mt19937 rng(91);
    auto u8 = [&](std::vector<uint8_t>& b, uint32_t v) { b.push_back(uint8_t(v)); };
    auto u16 = [&](std::vector<uint8_t>& b, uint32_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); };
    auto u32 = [&](std::vector<uint8_t>& b, uint32_t v) { for (int k = 0; k < 4; ++k) b.push_back(uint8_t(v >> (8 * k))); };
    auto str = [&](std::vector<uint8_t>& b) {
        const uint32_t k = rng() % 20;
        if (k == 0) return u32(b, 0);
        if (k == 1) return u32(b, uint32_t(-int32_t(1 + rng() % 3)));  // negative: cleared, nothing read
        if (k == 2) return u32(b, 0xFFFF + rng() % 3);                 // too long: cleared, nothing read
        const uint32_t len = k < 15 ? 1 + rng() % 12 : 1 + rng() % 300;
        u32(b, len);
        for (uint32_t i = 0; i < len; ++i) b.push_back(rng() % 9 == 0 ? 0 : uint8_t('a' + rng() % 26));  // '\0' cuts it
    };
    auto small = [&]() -> uint32_t { return rng() % 3 == 0 ? rng() : rng() % 4; };
    int bad = 0, runs = 0, compared = 0, ok = 0, failed = 0, skipped = 0, cuts = 0, errors = 0;
    for (int iter = 0; iter < test::Cases(30000); ++iter) {
        const int32_t version = std::array<int32_t, 3>{kVersionRoE, kVersionAB, kVersionSoD}[rng() % 3];
        std::vector<uint8_t> b;
        const uint32_t kind = rng() % 50;
        uint32_t count = kind == 0 ? 0x100001u + rng() % 0x10000 : kind < 5 ? 0 : kind < 10 ? rng() % 40 : rng() % 6;
        if (iter == 1) count = 0x100000;  // the largest count resized on our side (0x100000 events on both sides)
        if (iter == 2) count = 0x13b13b;  // the largest within kHostBlockLimit (0x13b13b * 0x34 <= 64 MB)
        if (iter == 3) count = 0x13b13c;  // past it: refused
        u32(b, count);
        for (uint32_t e = 0; e < std::min<uint32_t>(count, 40); ++e) {
            str(b);  // name
            str(b);  // text
            for (int k = 0; k < 7; ++k) u32(b, small());
            u8(b, rng());
            if (version == kVersionSoD) u8(b, rng() % 3 == 0 ? rng() : rng() % 2);
            u8(b, rng());
            u16(b, small());
            u16(b, small());
            for (int k = 0; k < 16; ++k) u8(b, rng());
        }
        size_t failAt = SIZE_MAX;
        const uint32_t damage = rng() % 6;
        if (damage == 0) {
            b.resize(rng() % (b.size() + 1));
            ++cuts;
        } else if (damage == 1) {
            failAt = rng() % (b.size() + 1);
            ++errors;
        }
        // GF-IO-26: a count past 0x100000 is run on both sides now (the image resizes within kHostBlockLimit, the
        // read fails at the data's end). The list starts empty, as NewfullMap::read clears it before (the image's
        // allocation is then count * 0x34 bytes, not the growth of a list carried over from the last case).
        if (count > 0x100000) {
            ours.clear();
            std::memcpy(fm.data() + ev::kEvents + 8, fm.data() + ev::kEvents + 4, 4);
        }
        const EventRun r = RunEvents(fm.data(), ours, b, failAt, version);
        ++runs;
        if (r.ours == kNotReproduced) {
            ++skipped;
            ours.clear();
            std::memcpy(fm.data() + ev::kEvents + 8, fm.data() + ev::kEvents + 4, 4);
            continue;
        }
        ++compared;
        (r.ours == 0 ? ok : failed)++;
        if (!r.diff.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__,
                       "iteration " + std::to_string(iter) + " version " + std::to_string(version) + ": " + r.diff);
    }
    FreeImageEvents(fm.data());
    std::printf("  %d synthetic lists: %d compared (%d read, %d failed; %d cut, %d stream errors), %d not reproduced\n", runs,
                compared, ok, failed, cuts, errors, skipped);
    CHECK_EQ(bad, 0);
}

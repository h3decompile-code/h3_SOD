#include "difftest/e2e_stand.h"

#include <windows.h>

#include <cstring>

#include "difftest/h3m_stand.h"
#include "difftest/ref_image.h"
#include "h3/play/game_state.h"
#include <vector>

namespace e2etest {

using namespace h3::save;
using namespace h3::map;

namespace {

class Bytes : public SaveFile {
public:
    std::vector<uint8_t> data;
    int32_t Write(const void* p, int32_t len) override {
        if (p && len > 0) data.insert(data.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + len);
        return len;
    }
};

template <class F>
std::vector<uint8_t> Written(F f) {
    Bytes b;
    f(b);
    return b.data;
}

std::string At(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
    if (i == a.size() && i == b.size()) return {};
    char tmp[96];
    if (i < a.size() && i < b.size())
        std::snprintf(tmp, sizeof tmp, " (byte %zu of %zu: image %02x ours %02x)", i, a.size(), a[i], b[i]);
    else
        std::snprintf(tmp, sizeof tmp, " (length %zu / %zu)", a.size(), b.size());
    return tmp;
}

}  // namespace


namespace {

// What the original leaves as stack garbage in the game newMap builds (the newMap tests mask the same bits): ours
// takes the image's. The heroes' position words outside x:10, y:10 (bit 16), z:4 (bit 26); the boats' (SaveExtras);
// the seer huts' reward bytes TSeerHut::read does not write for the reward type.
constexpr uint32_t kPositionBits = 0x3fff03ffu;

}  // namespace

void AdoptHeroBits(const h3::save::SaveGameState& img, h3::play::GameState& st) {
    for (size_t i = 0; i < st.game.heroes.size() && i < img.heroes.size(); ++i) {
        uint32_t& w = st.game.heroes[i].mixedPosition;
        w = (w & kPositionBits) | (img.heroes[i].mixedPosition & ~kPositionBits);
    }
}
void AdoptGarbage(uint8_t* g, h3::play::GameState& st) {
    AdoptGarbage(g, st.game, &st.rest.extras.boatPositionBits);
}

void AdoptGarbage(uint8_t* g, NewMapGame& game, std::vector<uint32_t>* boatBits) {
    h3::save::SaveGameState img;
    savetest::ReadImageGame(g, img);
    for (size_t i = 0; i < game.heroes.size() && i < img.heroes.size(); ++i) {
        uint32_t& w = game.heroes[i].mixedPosition;
        w = (w & kPositionBits) | (img.heroes[i].mixedPosition & ~kPositionBits);
    }
    if (boatBits) *boatBits = img.extras.boatPositionBits;
    // The lists' packed points: bits 10..15 and 30..31 are the reused stack slots' (h3m_randomize.h).
    auto points = [](std::vector<uint32_t>& ours, const std::vector<uint32_t>& theirs) {
        for (size_t i = 0; i < ours.size() && i < theirs.size(); ++i)
            ours[i] = (ours[i] & kPointMask) | (theirs[i] & ~kPointMask);
    };
    for (size_t i = 0; i < 8; ++i) {
        points(game.lists.monolithsTwoWay[i], img.monolithsTwoWay[i]);
        points(game.lists.monolithsOneWay[i], img.monolithsOneWay[i]);
    }
    points(game.lists.whirlpools, img.whirlpools);
    points(game.lists.gates.positions, img.gates.positions);
    // The gate exits: -1 for a gate, a packed point (with the same stack bits) for a monolith of subtype 10.
    for (size_t i = 0; i < game.lists.gates.exits.size() && i < img.gates.exits.size(); ++i) {
        int32_t& e = game.lists.gates.exits[i];
        if (e != -1) e = int32_t((uint32_t(e) & kPointMask) | (uint32_t(img.gates.exits[i]) & ~kPointMask));
    }
    // A monster quest's position word keeps the heap bits of its constructor.
    // (The image's state lists the quests by the huts and guards that hold them; ours in reading order.)
    MapObjects& o = game.map.map.objects;
    auto quest = [&](int32_t ours, int32_t theirs) {
        if (ours < 0 || theirs < 0 || size_t(ours) >= o.quests.size() || size_t(theirs) >= img.extras.questTails.size())
            return;
        Quest& q = o.quests[size_t(ours)];
        if (q.type == 4) q.target = (q.target & kPointMask) | (img.extras.questTails[size_t(theirs)].f44 & ~kPointMask);
    };
    for (size_t i = 0; i < o.seerHuts.size() && i < img.map.objects.seerHuts.size(); ++i)
        quest(o.seerHuts[i].quest, img.map.objects.seerHuts[i].quest);
    for (size_t i = 0; i < o.questGuards.size() && i < img.map.objects.questGuards.size(); ++i)
        quest(o.questGuards[i].quest, img.map.objects.questGuards[i].quest);
    // The show-hero records' positions (after the shroud records).
    const size_t shrouds = game.shroudRecords.size();
    for (size_t k = 0; k < game.showHeroRecords.size() && shrouds + k < img.records.size(); ++k) {
        const h3::save::EventRecord& e = img.records[shrouds + k];
        if (e.type != h3::save::kRecordShowHero) continue;
        ShowHeroRecord& r = game.showHeroRecords[k];
        uint32_t pos, old;
        std::memcpy(&pos, e.raw.data() + 0x10, 4);
        std::memcpy(&old, e.raw.data() + 0x14, 4);
        r.position = (r.position & kPointMask) | (pos & ~kPointMask);
        r.oldPosition = (r.oldPosition & kPointMask) | (old & ~kPointMask);
    }
    // playerData's AI block (+0x108 the production row, +0x128 the resource values, +0x160 their average, +0x164 the
    // average artifact's value):
    // newMap does not set it, so a player keeps the previous game's values until its first turn calculates them
    // (the image's game object is reused from map to map, as the original's is from game to game).
    for (size_t p = 0; p < 8; ++p) {
        PlayerState& ps = game.players[p];
        const std::array<uint8_t, 0x168>& raw = img.players[p].raw;
        std::memcpy(ps.income.data(), raw.data() + 0x108, sizeof ps.income);  // the block's production row
        std::memcpy(ps.aiResourceValue.data(), raw.data() + 0x128, 56);
        std::memcpy(&ps.aiAverageResourceValue, raw.data() + 0x160, 4);
        std::memcpy(&ps.aiTurnValueOfAvgArtifact, raw.data() + 0x164, 4);
    }
    auto& huts = game.map.map.objects.seerHuts;
    for (size_t i = 0; i < huts.size() && i < img.map.objects.seerHuts.size(); ++i) {
        SeerHut& h = huts[i];
        const SeerHut& t = img.map.objects.seerHuts[i];
        const int32_t type = h.rewardType;
        const uint32_t m1 = type == 3 || type == 4 ? 0xffu : (type >= 1 && type <= 10 ? 0xffffffffu : 0);
        const uint32_t m2 = type == 5 || type == 7 ? 0xffffffffu : type == 6 ? 0xffu : type == 10 ? 0xffffu : 0;
        h.reward = int32_t((uint32_t(h.reward) & m1) | (uint32_t(t.reward) & ~m1));
        h.reward2 = int32_t((uint32_t(h.reward2) & m2) | (uint32_t(t.reward2) & ~m2));
    }
}


void AdoptRecordBits(const SaveGameState& img, h3::play::GameState& st) { AdoptRecordBits(img, st.game); }

void AdoptRecordBits(const SaveGameState& img, NewMapGame& g) {
    auto bits = [](uint32_t& ours, const EventRecord& e, size_t at) {
        uint32_t theirs;
        std::memcpy(&theirs, e.raw.data() + at, 4);
        ours = (ours & kPointMask) | (theirs & ~kPointMask);
    };
    const size_t shrouds = g.shroudRecords.size(), shows = g.showHeroRecords.size();
    for (size_t k = 0; k < shows && shrouds + k < img.records.size(); ++k) {
        const EventRecord& e = img.records[shrouds + k];
        if (e.type != kRecordShowHero) continue;
        bits(g.showHeroRecords[k].position, e, 0x10);
        bits(g.showHeroRecords[k].oldPosition, e, 0x14);
    }
    for (size_t k = 0; k < g.playRecords.size() && shrouds + shows + k < img.records.size(); ++k) {
        const EventRecord& e = img.records[shrouds + shows + k];
        PlayRecord& r = g.playRecords[k];
        switch (r.kind) {
        case PlayRecord::kShowHero:
            if (e.type != kRecordShowHero) break;
            bits(r.show.position, e, 0x10);
            bits(r.show.oldPosition, e, 0x14);
            break;
        case PlayRecord::kMove:
        case PlayRecord::kTeleport:
            if (e.type != kRecordMoveHero && e.type != kRecordTeleport) break;
            bits(r.move.source, e, 0x0c);
            bits(r.move.destination, e, 0x12);
            break;
        case PlayRecord::kShowBoat:
        case PlayRecord::kHideBoat:
            if (e.type != kRecordShowBoat && e.type != kRecordHideBoat) break;
            bits(r.boat.location, e, 0x18);
            bits(r.boat.previousLocation, e, 0x1c);
            // A boat getNewBoatId appended (now or earlier, never placed since: x still -1): the "before" fields are
            // the stack bytes of the caller that appended it.
            if (r.boat.fresh || (r.boat.previousLocation & 0x3ff) == 0x3ff) {
                r.boat.previousOccupied = e.raw[0x0d];
                std::memcpy(&r.boat.occupyingHero, e.raw.data() + 0x10, 4);
                std::memcpy(&r.boat.previousHero, e.raw.data() + 0x14, 4);
            }
            break;
        case PlayRecord::kErase:
            if (e.type == kRecordErase) bits(r.erase.point, e, 0x08);
            break;
        default: break;
        }
    }
}

bool UndefinedHeaderByte(size_t off) {
    if (off == 0x0b || (off >= 0x15 && off <= 0x17) || (off >= 0x1d && off <= 0x1f)) return true;
    if ((off >= 0x31 && off <= 0x77) || off == 0x7a || off == 0x7b || (off >= 0x7d && off <= 0x9d)) return true;
    if (off >= 0xa0 && off < 0xa0 + 8 * 0x44) {
        const size_t in = (off - 0xa0) % 0x44;
        return in == 2 || in == 3 || (in >= 0x0c && in <= 0x17) || (in >= 0x19 && in <= 0x1b) || (in >= 0x25 && in <= 0x2f);
    }
    return false;
}

void AdoptUnsaved(const uint8_t* g, NewMapGame& game) {
    ScenarioState& sc = game.map.scenario;
    std::memcpy(sc.disabledShrines.data(), g + 0x04, sc.disabledShrines.size());
    std::memcpy(sc.disabledSpells.data(), g + 0x4a, sc.disabledSpells.size());
    game.flag90 = g[0x90];
    std::memcpy(sc.heroSetups.data(), g + 0xa4, sc.heroSetups.size());
    for (size_t i = 0; i < sc.biographies.size(); ++i)
        sc.biographies[i] = h3mtest::VcStr(g + 0xa4 + i * kHeroSetupSize + kBiographyOffset);
    game.tutorial = g[0x1f69d] != 0;
    std::memcpy(game.visits.padding4e375.data(), g + 0x4e375, 3);
    std::memcpy(game.visits.paddingSigns.data(), g + 0x4e379, 3);
    game.lastSeed = *reinterpret_cast<const uint32_t*>(uintptr_t(uint32_t(ref::Addr{0x67fbe4, 0x67ebec})));
    auto global = [](ref::Addr a) { return reinterpret_cast<const void*>(uintptr_t(uint32_t(a))); };
    std::memcpy(game.start.lobbyHeroes.data(), global(ref::Addr{0x69fb80, 0x69eb9c}), 32);
    std::memcpy(game.lobbyBonus.data(), global(ref::Addr{0x69fc54, 0x69ec70}), 32);
}

void AdoptLoadGarbage(const uint8_t* g, NewMapGame& game) {
    auto ptr = [](const uint8_t* p) {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return reinterpret_cast<const uint8_t*>(uintptr_t(v));
    };
    for (size_t off = 0; off < 0x2d0; ++off)
        if (UndefinedHeaderByte(off)) game.map.header.raw[off] = g[0x1f86c + off];
    const uint8_t* fm = g + 0x1fb70;
    MapObjects& o = game.map.map.objects;
    if (const uint8_t* b = ptr(fm + 0x14))
        for (size_t i = 0; i < o.objects.size() && b + 0xc * i < ptr(fm + 0x18); ++i) o.objects[i].random = b[0xc * i + 0xa];
    // The quests through the huts and guards that hold them (ours: by index; the image's: the objects).
    auto quest = [&](int32_t index, const uint8_t* q) {
        if (index < 0 || size_t(index) >= o.quests.size() || !q) return;
        Quest& v = o.quests[size_t(index)];
        uint32_t theirs;
        std::memcpy(&theirs, q + 0x40, 4);
        const uint32_t keep = v.type == 1 || v.type == 8 ? 0xffffu : v.type == 9 ? 0xffu : v.type == 3 || v.type == 4 ? 0u
                                                                                                                     : ~0u;
        if (v.type == 2 || v.type == 5 || v.type == 6 || v.type == 7) return;
        v.value = (v.value & keep) | (theirs & ~keep);
    };
    const uint8_t* huts = ptr(fm + 0x64);
    for (size_t i = 0; huts && i < o.seerHuts.size() && huts + 0x13 * i < ptr(fm + 0x68); ++i)
        quest(o.seerHuts[i].quest, ptr(huts + 0x13 * i));
    const uint8_t* guards = ptr(fm + 0x74);
    for (size_t i = 0; guards && i < o.questGuards.size() && guards + 5 * i < ptr(fm + 0x78); ++i)
        quest(o.questGuards[i].quest, ptr(guards + 5 * i));
    const uint8_t* rb = ptr(g + 0x4e7b0);
    const size_t first = game.shroudRecords.size() + game.showHeroRecords.size();
    for (size_t k = 0; rb && k < game.playRecords.size() && rb + 4 * (first + k) < ptr(g + 0x4e7b4); ++k) {
        PlayRecord& r = game.playRecords[k];
        const uint8_t* e = ptr(rb + 4 * (first + k));
        if (e && (r.kind == PlayRecord::kMove || r.kind == PlayRecord::kTeleport)) r.move.restoreFacing = e[0x10];
    }
}

void AdoptVisits(const SaveGameState& before, h3::map::NewMapGame& game) {
    h3::adv::VisitState& v = game.visits;
    for (size_t p = 0; p < 8; ++p) {
        h3::map::PlayerState ps;
        h3::map::PlayerTowns pt;
        h3::play::GetPlayerRecord(before.players[p].raw, ps, pt, v.players[p]);
    }
    v.infoFlags = before.visited;
    v.keymasters = before.keymasters;
    std::memcpy(v.cartographerMasks.data(), before.cartographers.data(), 6);
    v.cartographers = before.f4e372;
    v.obelisks = before.obeliskVisited;
}

SaveDiff CompareSaves(uint8_t* g, const h3::play::GameState& st) {
    SaveDiff d;
    savetest::Recording image, ours;
    d.image = savetest::ImageSave(g, image);
    savetest::OurFile f(ours);
    d.ours = h3::play::SaveFromState(st, f);
    d.bytes = savetest::CompareRecordings(image, ours);
    if (d.bytes.empty() && d.image != d.ours) d.bytes = "result " + std::to_string(d.image) + " / " + std::to_string(d.ours);
    if (!d.bytes.empty()) {
        SaveGameState theirs, mine;
        savetest::ReadImageGame(g, theirs);
        if (h3::play::ToSaveState(st, mine))
            d.field = FirstDifference(theirs, mine);
        else
            d.field = "our state does not convert";
    }
    return d;
}

std::string FirstDifference(const SaveGameState& a, const SaveGameState& b) {
    std::string d;
    auto part = [&d](const std::string& what, const std::vector<uint8_t>& x, const std::vector<uint8_t>& y) {
        if (d.empty() && x != y) d = what + At(x, y);
    };
    auto same = [&d](const std::string& what, bool equal) {
        if (d.empty() && !equal) d = what;
    };
    part("map header", Written([&](SaveFile& f) { SaveMapHeader(f, a.mapInfo); }),
         Written([&](SaveFile& f) { SaveMapHeader(f, b.mapInfo); }));
    part("setup options", Written([&](SaveFile& f) { SaveSetupOptions(f, a.setupOptions); }),
         Written([&](SaveFile& f) { SaveSetupOptions(f, b.setupOptions); }));
    if (a.campaign || b.campaign)
        part("campaign", Written([&](SaveFile& f) { SaveCampaign(f, a.campaignInfo); }),
             Written([&](SaveFile& f) { SaveCampaign(f, b.campaignInfo); }));
    same("campaign flag", a.campaign == b.campaign);
    same("map kind", a.mapKind == b.mapKind);
    same("save name", a.saveName == b.saveName);
    same("game+0x1f454", a.f1f454 == b.f1f454);
    same("game+0x1f635", a.f1f635 == b.f1f635);
    same("isDead", a.isDead == b.isDead);
    same("current player", a.currentPlayer == b.currentPlayer);
    same("[0x69955c]", a.g69955c == b.g69955c);
    same("banned artifacts", a.scenario.artifactBanned == b.scenario.artifactBanned);
    same("banned skills", a.scenario.bannedSkills == b.scenario.bannedSkills);
    same("hero owners", a.scenario.heroOwner == b.scenario.heroOwner);
    same("heroes may be hired by", a.scenario.heroMayBeHiredBy == b.scenario.heroMayBeHiredBy);
    same("map size", a.scenario.mapWidth == b.scenario.mapWidth && a.scenario.mapHeight == b.scenario.mapHeight);
    same("rumors", a.scenario.rumors.size() == b.scenario.rumors.size());
    for (size_t i = 0; d.empty() && i < a.scenario.rumors.size(); ++i)
        same("rumor " + std::to_string(i), a.scenario.rumors[i].text == b.scenario.rumors[i].text &&
                                               a.scenario.rumors[i].used == b.scenario.rumors[i].used);
    same("random artifacts", a.randomArtifacts == b.randomArtifacts);
    same("rumour", a.rumour.text == b.rumour.text);
    same("canned rumours used", a.rumour.cannedUsed == b.rumour.cannedUsed);
    same("black markets", a.blackMarkets == b.blackMarkets);
    // The map: cells, then the object lists.
    same("map size/levels", a.map.body.size == b.map.body.size && a.map.body.underground == b.map.body.underground);
    same("cells", a.map.body.cells.size() == b.map.body.cells.size());
    for (size_t i = 0; d.empty() && i < a.map.body.cells.size(); ++i) {
        const h3::map::MapCell &x = a.map.body.cells[i], &y = b.map.body.cells[i];
        if (x.setup != y.setup || x.terrain != y.terrain || x.terrainSprite != y.terrainSprite || x.river != y.river ||
            x.riverSprite != y.riverSprite || x.road != y.road || x.roadSprite != y.roadSprite || x.flags != y.flags ||
            x.objectType != y.objectType || x.objectSubtype != y.objectSubtype || x.drawnObject != y.drawnObject ||
            x.draws.size() != y.draws.size())
        {
            d = "cell " + std::to_string(i);
            char tmp[160];
            std::snprintf(tmp, sizeof tmp, " (flags %04x/%04x type %d/%d draws %zu/%zu)", x.flags, y.flags, x.objectType,
                          y.objectType, x.draws.size(), y.draws.size());
            d += tmp;
            for (const auto& dr : y.draws) {
                const auto& o = b.map.objects.objects[dr.object];
                d += " [" + b.map.objects.templates[o.templateIndex].defName + "]";
            }
        }
    }
    same("tile vision", a.map.body.tileVision == b.map.body.tileVision);
    // The quests' tails by the huts and guards that hold them (the image's state lists the quests in that order).
    auto tail = [&](const char* what, size_t i, int32_t qa, int32_t qb) {
        if (!d.empty() || qa < 0 || qb < 0 || size_t(qa) >= a.extras.questTails.size() ||
            size_t(qb) >= b.extras.questTails.size())
            return;
        const QuestTail &x = a.extras.questTails[size_t(qa)], &y = b.extras.questTails[size_t(qb)];
        if (x.f44 != y.f44 || x.f48 != y.f48 || x.f4c != y.f4c) {
            char tmp[128];
            std::snprintf(tmp, sizeof tmp, "%s %zu's quest tail: %08x %04x %02x / %08x %04x %02x", what, i, x.f44, x.f48,
                          x.f4c, y.f44, y.f48, y.f4c);
            d = tmp;
        }
    };
    for (size_t i = 0; i < a.map.objects.seerHuts.size() && i < b.map.objects.seerHuts.size(); ++i)
        tail("seer hut", i, a.map.objects.seerHuts[i].quest, b.map.objects.seerHuts[i].quest);
    for (size_t i = 0; i < a.map.objects.questGuards.size() && i < b.map.objects.questGuards.size(); ++i)
        tail("quest guard", i, a.map.objects.questGuards[i].quest, b.map.objects.questGuards[i].quest);
    part("the map's objects and events",
         Written([&](SaveFile& f) { SaveFullMap(f, a.map, a.extras, a.map.body.size, a.map.body.underground); }),
         Written([&](SaveFile& f) { SaveFullMap(f, b.map, b.extras, b.map.body.size, b.map.body.underground); }));
    same("obelisks", a.obeliskCount == b.obeliskCount && a.obeliskVisited == b.obeliskVisited);
    same("boat count", a.map.objects.boats.size() == b.map.objects.boats.size());
    for (size_t i = 0; d.empty() && i < a.map.objects.boats.size(); ++i) {
        const h3::map::Boat &x = a.map.objects.boats[i], &y = b.map.objects.boats[i];
        const uint32_t xb = i < a.extras.boatPositionBits.size() ? a.extras.boatPositionBits[i] : 0;
        const uint32_t yb = i < b.extras.boatPositionBits.size() ? b.extras.boatPositionBits[i] : 0;
        same("boat " + std::to_string(i),
             x.x == y.x && x.y == y.y && x.z == y.z && x.obscuring == y.obscuring && x.px == y.px && x.py == y.py &&
                 x.pz == y.pz && x.cellObjectType == y.cellObjectType && x.cellEntrance == y.cellEntrance &&
                 x.cellSetup == y.cellSetup && x.active == y.active && x.index == y.index && x.subtype == y.subtype &&
                 x.unknown1b == y.unknown1b && x.owner == y.owner && x.hero == y.hero && x.unknown24 == y.unknown24);
        same("boat " + std::to_string(i) + "'s position bits", xb == yb);
        if (d == "boat " + std::to_string(i))
            for (const h3::map::Boat* v : {&x, &y}) {
                char fields[160];
                std::snprintf(fields, sizeof fields, "%s at %d %d %d (%d %d %d) over %d: type %d entrance %d data %08x; active %d index %d type %d owner %d hero %d",
                              v == &x ? "," : " /", v->x, v->y, v->z, v->px, v->py, v->pz, v->obscuring, v->cellObjectType, v->cellEntrance,
                              v->cellSetup, v->active, v->index, v->subtype, v->owner, v->hero);
                d += fields;
            }
    }
    for (size_t p = 0; p < 8; ++p)
        part("player " + std::to_string(p), Written([&](SaveFile& f) { SavePlayer(f, a.players[p]); }),
             Written([&](SaveFile& f) { SavePlayer(f, b.players[p]); }));
    same("town count", a.towns.size() == b.towns.size());
    for (size_t i = 0; d.empty() && i < a.towns.size(); ++i)
        part("town " + std::to_string(i), Written([&](SaveFile& f) { SaveTown(f, a.towns[i]); }),
             Written([&](SaveFile& f) { SaveTown(f, b.towns[i]); }));
    same("hero count", a.heroes.size() == b.heroes.size());
    for (size_t i = 0; d.empty() && i < a.heroes.size(); ++i)
        part("hero " + std::to_string(i), Written([&](SaveFile& f) { SaveHero(f, a.heroes[i]); }),
             Written([&](SaveFile& f) { SaveHero(f, b.heroes[i]); }));
    same("game+0x1f4d4", a.f1f4d4 == b.f1f4d4);
    same("game+0x1f634", a.f1f634 == b.f1f634);
    same("grail", a.grail.x == b.grail.x && a.grail.y == b.grail.y && a.grail.z == b.grail.z &&
                      a.grail.radius == b.grail.radius && a.grail.present == b.grail.present);
    same("cheater", a.cheater == b.cheater);
    same("date", a.date.day == b.date.day && a.date.week == b.date.week && a.date.month == b.date.month);
    same("game+0x1f644", a.f1f644 == b.f1f644);
    same("artifact merchant", a.artifactMerchant == b.artifactMerchant);
    same("visited objects", a.visited == b.visited);
    same("keymasters", a.keymasters == b.keymasters);
    same("cartographers", a.cartographers == b.cartographers && a.f4e372 == b.f4e372);
    same("monoliths", a.monolithsTwoWay == b.monolithsTwoWay && a.monolithsOneWay == b.monolithsOneWay);
    same("whirlpools", a.whirlpools == b.whirlpools);
    same("gates", a.gates.positions == b.gates.positions && a.gates.exits == b.gates.exits);
    same("universities", a.universities == b.universities);
    same("creature bank count", a.creatureBanks.size() == b.creatureBanks.size());
    for (size_t i = 0; d.empty() && i < a.creatureBanks.size(); ++i)
        same("creature bank " + std::to_string(i),
             a.creatureBanks[i].raw == b.creatureBanks[i].raw && a.creatureBanks[i].list == b.creatureBanks[i].list);
    same("record count", a.records.size() == b.records.size());
    for (size_t i = 0; d.empty() && i < a.records.size(); ++i) {
        same("record " + std::to_string(i) + " type", a.records[i].type == b.records[i].type);
        part("record " + std::to_string(i) + " (type " + std::to_string(a.records[i].type) + ")",
             Written([&](SaveFile& f) { SaveEventRecord(f, a.records[i]); }),
             Written([&](SaveFile& f) { SaveEventRecord(f, b.records[i]); }));
    }
    same("HD Mod / SoD_SP blocks", a.sodSpCounts == b.sodSpCounts && a.hdTail == b.hdTail);
    // The empty vectors' buffers (the NULL writes and the CRC of the file).
    same("buffer flags", a.extras.blackMarketsBuffer == b.extras.blackMarketsBuffer &&
                             a.extras.monolithsTwoWayBuffer == b.extras.monolithsTwoWayBuffer &&
                             a.extras.monolithsOneWayBuffer == b.extras.monolithsOneWayBuffer &&
                             a.extras.whirlpoolsBuffer == b.extras.whirlpoolsBuffer &&
                             a.extras.gatePositionsBuffer == b.extras.gatePositionsBuffer &&
                             a.extras.gateExitsBuffer == b.extras.gateExitsBuffer &&
                             a.extras.universitiesBuffer == b.extras.universitiesBuffer);
    for (size_t i = 0; d.empty() && i < a.creatureBanks.size(); ++i)
        same("creature bank " + std::to_string(i) + " buffer", a.creatureBanks[i].hasBuffer == b.creatureBanks[i].hasBuffer);
    return d;
}

namespace {

constexpr ref::Addr kGetCategoryStats = {0x5df270, 0};  // fastcall getCategoryStats(cat, long* value, char* index)
uint8_t* g_entry = nullptr;
uint8_t g_saved[5];
bool g_seen = false;
int32_t g_category = 0;
std::array<int32_t, 8> g_values{};
int32_t* g_last = nullptr;

void __fastcall Thunk(int cat, long* value, signed char* index);

void Patch(bool on) {
    DWORD old;
    VirtualProtect(g_entry, 5, PAGE_EXECUTE_READWRITE, &old);
    if (on) {
        g_entry[0] = 0xE9;
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&Thunk) - (reinterpret_cast<uintptr_t>(g_entry) + 5));
        std::memcpy(g_entry + 1, &rel, 4);
    } else {
        std::memcpy(g_entry, g_saved, 5);
    }
    VirtualProtect(g_entry, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}

void __fastcall Thunk(int cat, long* value, signed char* index) {
    g_last = reinterpret_cast<int32_t*>(value);
    if (!g_seen) {
        g_seen = true;
        g_category = cat;
        std::memcpy(g_values.data(), value, sizeof g_values);
    }
    Patch(false);
    reinterpret_cast<void(__fastcall*)(int, long*, signed char*)>(g_entry)(cat, value, index);
    Patch(true);
}

}  // namespace

RumourFrame::RumourFrame() {
    g_entry = reinterpret_cast<uint8_t*>(uintptr_t(uint32_t(kGetCategoryStats)));
    if (!g_entry) return;
    std::memcpy(g_saved, g_entry, 5);
    Patch(true);
}

RumourFrame::~RumourFrame() {
    if (g_entry) Patch(false);
    g_entry = nullptr;
    g_last = nullptr;
}

void RumourFrame::Reset() { g_seen = false; }

bool RumourFrame::Called() const { return g_seen; }

int32_t* RumourFrame::LastArray() const { return g_last; }

std::optional<std::array<int32_t, 8>> RumourFrame::Values() const {
    if (!g_entry || !g_seen || g_category != 9) return std::nullopt;
    return g_values;
}

}  // namespace e2etest

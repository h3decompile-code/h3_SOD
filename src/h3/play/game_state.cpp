#include "h3/play/game_state.h"

#include <cstring>

#include "h3/map/h3m_library.h"

namespace h3::play {

namespace {

template <class T>
void Put(std::array<uint8_t, 0x168>& raw, size_t at, const T& v) {
    std::memcpy(raw.data() + at, &v, sizeof(T));
}
template <class T>
void Get(const std::array<uint8_t, 0x168>& raw, size_t at, T& v) {
    std::memcpy(&v, raw.data() + at, sizeof(T));
}
template <size_t N>
void Put32(std::array<uint8_t, N>& raw, size_t at, uint32_t v) {
    std::memcpy(raw.data() + at, &v, 4);
}
template <size_t N>
uint32_t Get32(const std::array<uint8_t, N>& raw, size_t at) {
    uint32_t v;
    std::memcpy(&v, raw.data() + at, 4);
    return v;
}

// SGameSetupOptions (game+0x1f6a0): the fields NewMapGame holds.
constexpr size_t kSetupHandicap = 0x1f6a8 - 0x1f6a0, kSetupTownType = 0x1f6b0 - 0x1f6a0,
                 kSetupDifficulty = 0x1f6d8 - 0x1f6a0, kSetupHeroMaybeBefore = 0x1f840 - 0x1f6a0,
                 kSetupHeroMaybe = 0x1f844 - 0x1f6a0, kSetupBonus = 0x1f864 - 0x1f6a0;

// The hero identifier (+0x1a) a record's hero pointer leads to; the hero whose identifier it is. The index -1 is a
// NULL pointer (EventRecord::heroNull: a hacked save's id -1, kept as the original keeps it).
bool HeroId(const map::NewMapGame& g, int32_t index, save::EventRecord& e) {
    e.heroNull = index == -1;
    if (e.heroNull) {
        e.hero = -1;
        return true;
    }
    if (index < 0 || size_t(index) >= g.heroes.size()) return false;
    e.hero = g.heroes[size_t(index)].id;
    return true;
}
bool HeroIndex(const map::NewMapGame& g, const save::EventRecord& e, int32_t& index) {
    if (e.heroNull) {
        index = -1;
        return true;
    }
    const int32_t id = e.hero;
    for (size_t i = 0; i < g.heroes.size(); ++i)
        if (g.heroes[i].id == id) {
            index = int32_t(i);
            return true;
        }
    return false;
}

bool ToRecord(const map::NewMapGame& g, const map::PlayRecord& p, save::EventRecord& e) {
    using map::PlayRecord;
    auto& r = e.raw;
    r = {};
    r[4] = p.player;
    switch (p.kind) {
    case PlayRecord::kShroud:
        e.type = save::kRecordShroud;
        e.shroud = p.shroud;
        return true;
    case PlayRecord::kHideHero:
        e.type = save::kRecordHideHero;
        r[0x0c] = p.owner;
        r[0x0d] = uint8_t(p.oldOwner);
        r[0x0e] = p.garrison;
        return HeroId(g, p.target, e);
    case PlayRecord::kShowHero:
        e.type = save::kRecordShowHero;
        r[4] = p.show.currentPlayer;
        r[0x0c] = p.show.player;
        r[0x0d] = uint8_t(p.show.oldOwner);
        Put32(r, 0x10, p.show.position);
        Put32(r, 0x14, p.show.oldPosition);
        r[0x18] = p.show.unk18;
        r[0x19] = p.show.inBoat;
        return HeroId(g, p.show.hero, e);
    case PlayRecord::kClaimTown:
    case PlayRecord::kClaimMine:
        e.type = p.kind == PlayRecord::kClaimTown ? save::kRecordClaimTown : save::kRecordClaimMine;
        Put32(r, 0x08, uint32_t(p.target));
        r[0x0c] = p.owner;
        r[0x0d] = uint8_t(p.oldOwner);
        return true;
    case PlayRecord::kShowBoat:
    case PlayRecord::kHideBoat: {
        e.type = p.kind == PlayRecord::kShowBoat ? save::kRecordShowBoat : save::kRecordHideBoat;
        const map::ShowBoatRecord& b = p.boat;
        if (b.boat < 0 || size_t(b.boat) >= g.map.map.objects.boats.size()) return false;
        e.boat = g.map.map.objects.boats[size_t(b.boat)].index;
        r[0x0c] = b.occupied;
        r[0x0d] = b.previousOccupied;
        Put32(r, 0x10, uint32_t(b.occupyingHero));
        Put32(r, 0x14, uint32_t(b.previousHero));
        Put32(r, 0x18, b.location);
        Put32(r, 0x1c, b.previousLocation);
        return true;
    }
    case PlayRecord::kMove:
    case PlayRecord::kTeleport:
        e.type = p.kind == PlayRecord::kMove ? save::kRecordMoveHero : save::kRecordTeleport;
        Put32(r, 0x0c, p.move.source);
        r[0x10] = p.move.restoreFacing;
        r[0x11] = p.move.direction;
        std::memcpy(r.data() + 0x12, &p.move.destination, 4);
        return HeroId(g, p.move.hero, e);
    case PlayRecord::kErase:
        e.type = save::kRecordErase;
        Put32(r, 0x08, p.erase.point);
        Put32(r, 0x0c, uint32_t(p.erase.object));
        Put32(r, 0x10, p.erase.setup);
        Put32(r, 0x14, uint32_t(p.erase.subtype));
        return true;
    case PlayRecord::kPlayerDeath:
        e.type = save::kRecordPlayerDeath;
        r[0x08] = uint8_t(p.target);
        return true;
    }
    return false;
}

bool FromRecord(const map::NewMapGame& g, const save::EventRecord& e, map::PlayRecord& p) {
    using map::PlayRecord;
    const auto& r = e.raw;
    p = PlayRecord{};
    p.player = r[4];
    switch (e.type) {
    case save::kRecordShroud:
        p.kind = PlayRecord::kShroud;
        p.player = e.shroud.player;  // the saved record keeps the base's byte there, raw[4] stays 0
        p.shroud = e.shroud;
        return true;
    case save::kRecordHideHero:
        p.kind = PlayRecord::kHideHero;
        p.owner = r[0x0c];
        p.oldOwner = int8_t(r[0x0d]);
        p.garrison = r[0x0e];
        return HeroIndex(g, e, p.target);
    case save::kRecordShowHero:
        p.kind = PlayRecord::kShowHero;
        p.show.currentPlayer = r[4];
        p.show.player = r[0x0c];
        p.show.oldOwner = int8_t(r[0x0d]);
        p.show.position = Get32(r, 0x10);
        p.show.oldPosition = Get32(r, 0x14);
        p.show.unk18 = r[0x18];
        p.show.inBoat = r[0x19];
        return HeroIndex(g, e, p.show.hero);
    case save::kRecordClaimTown:
    case save::kRecordClaimMine:
        p.kind = e.type == save::kRecordClaimTown ? PlayRecord::kClaimTown : PlayRecord::kClaimMine;
        p.target = int32_t(Get32(r, 0x08));
        p.owner = r[0x0c];
        p.oldOwner = int8_t(r[0x0d]);
        return true;
    case save::kRecordShowBoat:
    case save::kRecordHideBoat: {
        p.kind = e.type == save::kRecordShowBoat ? PlayRecord::kShowBoat : PlayRecord::kHideBoat;
        map::ShowBoatRecord& b = p.boat;
        const auto& boats = g.map.map.objects.boats;
        b.boat = -1;
        for (size_t i = 0; i < boats.size() && b.boat < 0; ++i)
            if (boats[i].index == e.boat) b.boat = int32_t(i);
        b.occupied = r[0x0c];
        b.previousOccupied = r[0x0d];
        b.occupyingHero = int32_t(Get32(r, 0x10));
        b.previousHero = int32_t(Get32(r, 0x14));
        b.location = Get32(r, 0x18);
        b.previousLocation = Get32(r, 0x1c);
        return b.boat >= 0;
    }
    case save::kRecordMoveHero:
    case save::kRecordTeleport:
        p.kind = e.type == save::kRecordMoveHero ? PlayRecord::kMove : PlayRecord::kTeleport;
        p.move.source = Get32(r, 0x0c);
        p.move.restoreFacing = r[0x10];
        p.move.direction = r[0x11];
        std::memcpy(&p.move.destination, r.data() + 0x12, 4);
        return HeroIndex(g, e, p.move.hero);
    case save::kRecordErase:
        p.kind = PlayRecord::kErase;
        p.erase.point = Get32(r, 0x08);
        p.erase.object = int32_t(Get32(r, 0x0c));
        p.erase.setup = Get32(r, 0x10);
        p.erase.subtype = int32_t(Get32(r, 0x14));
        return true;
    case save::kRecordPlayerDeath:
        p.kind = PlayRecord::kPlayerDeath;
        p.target = int8_t(r[0x08]);
        return true;
    default: return false;
    }
}

}  // namespace

int NewMapRecords(GameState& st) {
    map::NewMapGame& g = st.game;
    const save::RecordStorage& b = st.rest.recordStorage;
    g.playRecords.before = g.shroudRecords.size() + g.showHeroRecords.size();
    g.playRecords.poisonRoom = b.Poisoned() ? b.room : -1;
    g.playRecords.overrun = false;
    // newMap's pushes ran at indices 0 .. before - 1: one at index >= room wrote past the block.
    if (b.Poisoned() && g.playRecords.before > size_t(b.room)) return save::kNotReproduced;
    return 0;
}

void ResetObjectExtras(GameState& st) {
    const map::MapObjects& o = st.game.map.map.objects;
    save::SaveExtras& x = st.rest.extras;
    x.seerHutByte12.assign(o.seerHuts.size(), 0);
    x.boatPositionBits.assign(o.boats.size(), 0);
    // randomizeEvents copies each creature bank into the list: VC6's vector copy allocates a buffer even for no
    // artifacts.
    save::CreatureBank bank;
    bank.hasBuffer = true;
    st.rest.creatureBanks.assign(st.game.lists.creatureBanks.size(), bank);
}

void PutPlayerRecord(const map::PlayerState& p, const map::PlayerTowns& t, const adv::VisitState::Player& v,
                     std::array<uint8_t, 0x168>& raw) {
    Put(raw, 0x00, p.owner);
    Put(raw, 0x01, p.heroCount);
    Put(raw, 0x04, p.currentHero);
    Put(raw, 0x08, p.heroes);
    Put(raw, 0x28, p.tavernHeroes);
    Put(raw, 0x34, p.aiType);
    Put(raw, 0x38, v.extraPieces);
    Put(raw, 0x39, v.puzzleGuess);
    Put(raw, 0x3e, t.count);
    Put(raw, 0x3f, p.currentTown);
    Put(raw, 0x40, t.towns);
    Put(raw, 0x9c, p.resources);
    Put(raw, 0xb8, v.gardens);
    Put(raw, 0xbc, v.springs);
    Put(raw, 0xc0, v.corpses);
    Put(raw, 0xc4, v.leanTos);
    Put(raw, 0xcc, p.name);
    Put(raw, 0xe2, p.human);
    Put(raw, 0xe8, p.combinations);
    Put(raw, 0x108, p.income);
    Put(raw, 0x128, p.aiResourceValue);
    Put(raw, 0x160, p.aiAverageResourceValue);
    Put(raw, 0x164, p.aiTurnValueOfAvgArtifact);
}

void GetPlayerRecord(const std::array<uint8_t, 0x168>& raw, map::PlayerState& p, map::PlayerTowns& t,
                     adv::VisitState::Player& v) {
    Get(raw, 0x00, p.owner);
    Get(raw, 0x01, p.heroCount);
    Get(raw, 0x04, p.currentHero);
    Get(raw, 0x08, p.heroes);
    Get(raw, 0x28, p.tavernHeroes);
    Get(raw, 0x34, p.aiType);
    Get(raw, 0x38, v.extraPieces);
    Get(raw, 0x39, v.puzzleGuess);
    Get(raw, 0x3e, t.count);
    p.townCount = t.count;
    Get(raw, 0x3f, p.currentTown);
    Get(raw, 0x40, t.towns);
    Get(raw, 0x9c, p.resources);
    Get(raw, 0xb8, v.gardens);
    Get(raw, 0xbc, v.springs);
    Get(raw, 0xc0, v.corpses);
    Get(raw, 0xc4, v.leanTos);
    Get(raw, 0xcc, p.name);
    Get(raw, 0xe2, p.human);
    Get(raw, 0xe8, p.combinations);
    Get(raw, 0x108, p.income);
    Get(raw, 0x128, p.aiResourceValue);
    Get(raw, 0x160, p.aiAverageResourceValue);
    Get(raw, 0x164, p.aiTurnValueOfAvgArtifact);
}

ScopedStateRecords::ScopedStateRecords(GameState& st)
    : savedSource_(map::CurrentPlayerRecordSource()), savedSink_(map::CurrentPlayerRecordSink()) {
    map::SetPlayerRecordSource([&st](int p, map::PlayerRecordBytes& record) {
        if (p < 0 || p >= map::kPlayerCount) return false;
        record = st.rest.players[size_t(p)].raw;
        PutPlayerRecord(st.game.players[size_t(p)], st.game.playerTowns[size_t(p)], st.game.visits.players[size_t(p)],
                        record);
        return true;
    });
    map::SetPlayerRecordSink([&st](int p, const map::PlayerRecordBytes& record) {
        if (p < 0 || p >= map::kPlayerCount) return false;
        st.rest.players[size_t(p)].raw = record;
        GetPlayerRecord(record, st.game.players[size_t(p)], st.game.playerTowns[size_t(p)],
                        st.game.visits.players[size_t(p)]);
        return true;
    });
}

ScopedStateRecords::~ScopedStateRecords() {
    map::SetPlayerRecordSource(std::move(savedSource_));
    map::SetPlayerRecordSink(std::move(savedSink_));
}

bool ToSaveState(const GameState& st, save::SaveGameState& s) {
    const map::NewMapGame& g = st.game;
    s = st.rest;
    s.campaign = uint8_t(g.campaign);
    s.mapKind = g.mapKind;
    s.mapInfo = g.map.header;
    std::memcpy(s.setupOptions.data() + kSetupHandicap, g.handicap.data(), 8);
    std::memcpy(s.setupOptions.data() + kSetupTownType, g.start.townType.data(), 0x20);
    std::memcpy(s.setupOptions.data() + kSetupHeroMaybeBefore, &g.start.heroMaybeBefore, 4);
    std::memcpy(s.setupOptions.data() + kSetupHeroMaybe, g.start.heroMaybe.data(), 0x20);
    std::memcpy(s.setupOptions.data() + kSetupDifficulty, &g.difficulty, 1);
    std::memcpy(s.setupOptions.data() + kSetupBonus, g.bonus.data(), 8);
    s.campaignInfo.mapIndex = uint8_t(g.campaignMapIndex);
    s.campaignInfo.bigCampaignIndex = g.bigCampaignIndex;
    s.f1f635 = int8_t(g.unk1f635);
    s.isDead = g.isDead;
    s.currentPlayer = st.currentPlayer;
    s.g69955c = st.g69955c;
    s.scenario = g.map.scenario;
    s.randomArtifacts = g.randomArtifacts;
    s.rumour = g.rumour;
    s.blackMarkets.resize(g.lists.blackMarkets.size());
    for (size_t i = 0; i < s.blackMarkets.size(); ++i)
        std::memcpy(s.blackMarkets[i].data(), g.lists.blackMarkets[i].artifacts.data(), 0x1c);
    s.map = g.map.map;
    // The quests' run-time fields (Quest::target, monster, defeatedBy, killer) are the save's quest tails.
    s.extras.questTails.clear();
    for (const map::Quest& q : s.map.objects.quests) {
        save::QuestTail t = save::DefaultQuestTail(q.type);
        if (q.type == 3) {
            t.f44 = q.target;
            t.f48 = uint16_t(uint8_t(q.defeatedBy));
        } else if (q.type == 4) {
            t.f44 = q.target;
            t.f48 = uint16_t(q.monster);
            t.f4c = uint8_t(q.killer);
        }
        s.extras.questTails.push_back(t);
    }
    // The seer huts' and boats' extra bits are kept per object (new entries: 0).
    s.extras.seerHutByte12.resize(s.map.objects.seerHuts.size(), 0);
    s.extras.boatPositionBits.resize(s.map.objects.boats.size(), 0);
    // A VC6 vector keeps its buffer once it had one (clear and erase keep it).
    save::SaveExtras& x = s.extras;
    x.blackMarketsBuffer |= !g.lists.blackMarkets.empty();
    for (size_t i = 0; i < 8; ++i) {
        x.monolithsTwoWayBuffer[i] = x.monolithsTwoWayBuffer[i] || !g.lists.monolithsTwoWay[i].empty();
        x.monolithsOneWayBuffer[i] = x.monolithsOneWayBuffer[i] || !g.lists.monolithsOneWay[i].empty();
    }
    x.whirlpoolsBuffer |= !g.lists.whirlpools.empty();
    x.gatePositionsBuffer |= !g.lists.gates.positions.empty();
    x.gateExitsBuffer |= !g.lists.gates.exits.empty();
    x.universitiesBuffer |= !g.lists.universities.empty();
    s.obeliskCount = uint8_t(g.lists.obeliskCount);
    s.obeliskVisited = g.visits.obelisks;
    for (size_t p = 0; p < 8; ++p)
        PutPlayerRecord(g.players[p], g.playerTowns[p], g.visits.players[p], s.players[p].raw);
    s.towns = g.towns;
    s.heroes = g.heroes;
    s.f1f634 = g.playerCount;
    s.grail = g.grail;
    s.date = g.date;
    s.artifactMerchant = g.merchant;
    s.visited = g.visits.infoFlags;
    s.keymasters = g.visits.keymasters;
    std::memcpy(s.cartographers.data(), g.visits.cartographerMasks.data(), 6);
    s.f4e372 = g.visits.cartographers;
    s.monolithsTwoWay = g.lists.monolithsTwoWay;
    s.monolithsOneWay = g.lists.monolithsOneWay;
    s.whirlpools = g.lists.whirlpools;
    s.gates = g.lists.gates;
    s.universities.resize(g.lists.universities.size());
    for (size_t i = 0; i < s.universities.size(); ++i)
        std::memcpy(s.universities[i].data(), g.lists.universities[i].skills.data(), 0x10);
    s.creatureBanks.resize(g.lists.creatureBanks.size());
    for (size_t i = 0; i < s.creatureBanks.size(); ++i) {
        const map::CreatureBank& b = g.lists.creatureBanks[i];
        save::CreatureBank& o = s.creatureBanks[i];
        if (i >= st.rest.creatureBanks.size()) o = save::CreatureBank{};
        std::memcpy(o.raw.data(), b.guards.types, 0x1c);
        std::memcpy(o.raw.data() + 0x1c, b.guards.counts, 0x1c);
        std::memcpy(o.raw.data() + 0x38, b.resources.data(), 0x1c);
        std::memcpy(o.raw.data() + 0x54, &b.rewardType, 4);
        o.raw[0x58] = b.rewardCount;
        o.list = b.artifacts;
        if (!b.artifacts.empty()) o.hasBuffer = true;
    }
    s.records.clear();
    for (const map::ShroudRecord& r : g.shroudRecords) {
        save::EventRecord e;
        e.type = save::kRecordShroud;
        e.raw[4] = r.player;
        e.shroud = r;
        s.records.push_back(e);
    }
    for (const map::ShowHeroRecord& r : g.showHeroRecords) {
        map::PlayRecord p;
        p.kind = map::PlayRecord::kShowHero;
        p.show = r;
        save::EventRecord e;
        if (!ToRecord(g, p, e)) return false;
        s.records.push_back(e);
    }
    for (const map::PlayRecord& r : g.playRecords) {
        save::EventRecord e;
        if (!ToRecord(g, r, e)) return false;
        s.records.push_back(e);
    }
    return true;
}

void ApplyOrigData(const map::OrigData& d, GameState& st) {
    map::ApplyOrigData(d, st.game);
    save::SaveGameState& r = st.rest;
    r.f1f454 = int16_t(d.unk1f454);
    const size_t len = strnlen(d.name1f4d5, sizeof d.name1f4d5);
    r.saveName.assign(d.name1f4d5, len);
    r.nameBuffer.fill(0);
    st.g69955c = uint8_t(d.grailFinder);
    r.cheater = d.isCheater;
    for (size_t k = 0; k < 8; ++k) r.f1f644[k * 4] = d.unk1f644[k];
}

void SetSetupOptions(GameState& st, const std::array<uint8_t, 0x1cc>& setup) {
    map::NewMapGame& g = st.game;
    st.rest.setupOptions = setup;
    g.setupRecord = setup;
    std::memcpy(g.handicap.data(), setup.data() + kSetupHandicap, 8);
    std::memcpy(g.start.townType.data(), setup.data() + kSetupTownType, 0x20);
    std::memcpy(&g.start.heroMaybeBefore, setup.data() + kSetupHeroMaybeBefore, 4);
    std::memcpy(g.start.heroMaybe.data(), setup.data() + kSetupHeroMaybe, 0x20);
    std::memcpy(&g.difficulty, setup.data() + kSetupDifficulty, 1);
    std::memcpy(g.bonus.data(), setup.data() + kSetupBonus, 8);
}

bool FromSaveState(const save::SaveGameState& s, const save::LoadContext* loaded, GameState& st) {
    map::NewMapGame& g = st.game;
    st.rest = s;
    g.campaign = s.campaign != 0;
    g.start.campaign = g.campaign;
    g.mapKind = s.mapKind;
    g.map.header = s.mapInfo;
    std::memcpy(g.handicap.data(), s.setupOptions.data() + kSetupHandicap, 8);
    std::memcpy(g.start.townType.data(), s.setupOptions.data() + kSetupTownType, 0x20);
    std::memcpy(&g.start.heroMaybeBefore, s.setupOptions.data() + kSetupHeroMaybeBefore, 4);
    std::memcpy(g.start.heroMaybe.data(), s.setupOptions.data() + kSetupHeroMaybe, 0x20);
    std::memcpy(&g.difficulty, s.setupOptions.data() + kSetupDifficulty, 1);
    std::memcpy(g.bonus.data(), s.setupOptions.data() + kSetupBonus, 8);
    g.setupRecord = s.setupOptions;
    g.campaignMapIndex = int8_t(s.campaignInfo.mapIndex);
    g.bigCampaignIndex = s.campaignInfo.bigCampaignIndex;
    g.unk1f635 = uint8_t(s.f1f635);
    g.isDead = s.isDead;
    st.currentPlayer = s.currentPlayer;
    st.g69955c = s.g69955c;
    g.map.scenario = s.scenario;
    g.randomArtifacts = s.randomArtifacts;
    g.rumour = s.rumour;
    g.lists.blackMarkets.resize(s.blackMarkets.size());
    for (size_t i = 0; i < s.blackMarkets.size(); ++i)
        std::memcpy(g.lists.blackMarkets[i].artifacts.data(), s.blackMarkets[i].data(), 0x1c);
    g.map.map = s.map;
    for (size_t i = 0; i < g.map.map.objects.quests.size() && i < s.extras.questTails.size(); ++i) {
        map::Quest& q = g.map.map.objects.quests[i];
        const save::QuestTail& t = s.extras.questTails[i];
        if (q.type == 3) {
            q.target = t.f44;
            q.defeatedBy = uint8_t(t.f48);
        } else if (q.type == 4) {
            q.target = t.f44;
            q.monster = int16_t(t.f48);
            q.killer = int8_t(t.f4c);
        }
    }
    g.lists.obeliskCount = int8_t(s.obeliskCount);
    g.visits.obelisks = s.obeliskVisited;
    g.visits.universities.clear();  // HD+ (game::load's HiHook 0x4bca60): then its tail's (App::TakeSaveTail)
    for (size_t p = 0; p < 8; ++p) {
        GetPlayerRecord(s.players[p].raw, g.players[p], g.playerTowns[p], g.visits.players[p]);
        g.players[p].shipyards = loaded ? loaded->shipyards[p] : std::vector<uint32_t>{};
    }
    g.towns = s.towns;
    g.heroes = s.heroes;
    g.playerCount = s.f1f634;
    g.grail = s.grail;
    g.date = s.date;
    g.merchant = s.artifactMerchant;
    g.visits.infoFlags = s.visited;
    g.visits.keymasters = s.keymasters;
    std::memcpy(g.visits.cartographerMasks.data(), s.cartographers.data(), 6);
    g.visits.cartographers = s.f4e372;
    g.lists.monolithsTwoWay = s.monolithsTwoWay;
    g.lists.monolithsOneWay = s.monolithsOneWay;
    g.lists.whirlpools = s.whirlpools;
    g.lists.gates = s.gates;
    g.lists.universities.resize(s.universities.size());
    for (size_t i = 0; i < s.universities.size(); ++i)
        std::memcpy(g.lists.universities[i].skills.data(), s.universities[i].data(), 0x10);
    g.lists.creatureBanks.resize(s.creatureBanks.size());
    for (size_t i = 0; i < s.creatureBanks.size(); ++i) {
        map::CreatureBank& b = g.lists.creatureBanks[i];
        const save::CreatureBank& o = s.creatureBanks[i];
        std::memcpy(b.guards.types, o.raw.data(), 0x1c);
        std::memcpy(b.guards.counts, o.raw.data() + 0x1c, 0x1c);
        std::memcpy(b.resources.data(), o.raw.data() + 0x38, 0x1c);
        std::memcpy(&b.rewardType, o.raw.data() + 0x54, 4);
        b.rewardCount = o.raw[0x58];
        b.artifacts = o.list;
    }
    if (loaded) g.terrain = loaded->terrain;
    g.shroudRecords.clear();
    g.showHeroRecords.clear();
    g.playRecords.clear();
    // GF-IO-26: the loaded records were checked against the block by the load; the play records go on after them.
    g.playRecords.before = 0;
    g.playRecords.poisonRoom = s.recordStorage.Poisoned() ? s.recordStorage.room : -1;
    g.playRecords.overrun = false;
    for (const save::EventRecord& e : s.records) {
        map::PlayRecord p;
        if (!FromRecord(g, e, p)) return false;
        g.playRecords.push_back(p);
    }
    return true;
}

// The loading bar gets one tick after each of the three parts of the template list.
constexpr size_t kSpriteTickParts = 3;

int LoadTemplateSprites(map::MapObjects& o, const std::vector<res::Def*>& old, res::ResourceContext& rc,
                        const std::function<void()>& progress) {
    o.templateDefs.resize(o.templates.size(), nullptr);
    const size_t n = o.templates.size();
    for (size_t i = 0; i < n; ++i) {
        o.templateDefs[i] = res::LoadDef(rc, o.templates[i].defName.c_str());
        if (progress && i == n / kSpriteTickParts) progress();
        if (progress && i == n / kSpriteTickParts * (kSpriteTickParts - 1)) progress();
    }
    for (res::Def* d : old) {
        if (!d) return save::kNotReproduced;
        rc.cache->Release(d);
    }
    if (progress) progress();
    return 0;
}

namespace {

int AfterLoad(const save::SaveGameState& s, save::LoadContext& ctx, GameState& st, const MapResources& mr) {
    const std::vector<res::Def*> old = st.game.map.map.objects.templateDefs;
    if (!FromSaveState(s, &ctx, st)) return save::kNotReproduced;
    map::MapObjects& o = st.game.map.map.objects;
    o.templateDefs = old;
    // A template type outside the library: rebuildObjectTypeIndex (GOG 0x5042c0) indexes m_objectTypeIndex unchecked.
    if (mr.library && !map::RebuildObjectTypeIndex(o.templates, *mr.library)) return save::kNotReproduced;
    if (!mr.sprites) return 0;
    return LoadTemplateSprites(o, old, *mr.sprites, ctx.read.progress);
}

}  // namespace

int LoadIntoState(const uint8_t* file, size_t size, GameState& st, save::LoadContext& ctx, const MapResources& mr,
                  save::SaveGameState* partial) {
    save::SaveGameState s;
    if (!ToSaveState(st, s)) s = st.rest;  // the previous game as game::load finds it
    const int r = save::LoadGameFile(file, size, s, ctx);
    // GF-IO-26: m_eventRecords' block is the game object's: a failed load leaves it as the read left it.
    st.rest.recordStorage = s.recordStorage;
    if (r == -1 && partial) *partial = std::move(s);
    if (r != 0) return r;
    return AfterLoad(s, ctx, st, mr);
}

int LoadSaveData(const uint8_t* data, size_t size, GameState& st, save::LoadContext& ctx, const MapResources& mr,
                 save::SaveGameState* partial) {
    save::SaveGameState s;
    if (!ToSaveState(st, s)) s = st.rest;
    const int r = save::LoadGame(data, size, s, ctx);
    // GF-IO-26: m_eventRecords' block is the game object's: a failed load leaves it as the read left it.
    st.rest.recordStorage = s.recordStorage;
    if (r == -1 && partial) *partial = std::move(s);
    if (r != 0) return r;
    return AfterLoad(s, ctx, st, mr);
}

int GoOnAfterFailedLoad(const save::SaveGameState& partial, const save::LoadContext& ctx, GameState& st,
                        const MapResources& mr) {
    // An applied header that failed before the world map: setMapSize took the new header's size, the cells are the
    // previous game's; another size or level count has the game index the old cells with the new one (past them).
    const map::MapBody& body = partial.map.body;
    if (ctx.headerApplied &&
        (partial.mapInfo.Size() != body.size || (partial.mapInfo.U8(0x1c) != 0) != (body.underground != 0)))
        return save::kNotReproduced;
    // game::load's tail did not run: the shipyards and aiExamineMap's statistics are the previous game's.
    save::LoadContext tail = ctx;
    for (size_t p = 0; p < game::kPlayerCount; ++p) tail.shipyards[p] = st.game.players[p].shipyards;
    tail.terrain = st.game.terrain;
    return AfterLoad(partial, tail, st, mr);
}

int SaveFromState(const GameState& st, save::SaveFile& f) {
    save::SaveGameState s;
    if (!ToSaveState(st, s)) return save::kNotReproduced;
    return save::SaveGame(s, f);
}

// The port's bookkeeping (no original function): the countdowns back into the saved game's records.
void KeepDeathCountdowns(GameState& st, const game::EndGameState& es) {
    for (size_t q = 0; q < es.deathCountDown.size() && q < st.rest.players.size(); ++q)
        st.rest.players[q].raw[0x3d] = uint8_t(es.deathCountDown[q]);
}

}  // namespace h3::play

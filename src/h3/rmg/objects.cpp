// The generator's construction (prototypes, placement rules, treasure definitions), its objects, type_random_map's
// placement operations and the decoration pass. Reference: GOG HEROES3.EXE (homm3-decomp src/rmg.cpp).
#include <algorithm>
#include <cstdlib>

#include "h3/core/crt.h"
#include "h3/rmg/generator.h"
#include "h3/rmg/rmg_ids.h"

namespace h3::rmg {

namespace {

using O = content::ObjectType;
constexpr int32_t kTerrainWater = kRmgTerrainWater, kTerrainRock = kRmgTerrainRock;
constexpr int32_t kObjBorderTent = content::Raw(O::Keymaster), kObjMonster = content::Raw(O::Monster),
                  kObjSeer = content::Raw(O::SeerHut);
// The object types InitializeObjectGenerators defines treasures for (besides its tables).
constexpr int32_t kObjAltarOfSacrifice = content::Raw(O::AltarOfSacrifice), kObjArena = content::Raw(O::Arena),
                  kObjPandorasBox = content::Raw(O::PandorasBox),
                  kObjCreatureGenerator1 = content::Raw(O::CreatureGenerator1), kObjPrison = content::Raw(O::Prison),
                  kObjPyramid = content::Raw(O::Pyramid), kObjRallyFlag = content::Raw(O::RallyFlag),
                  kObjRandomTreasureArt = content::Raw(O::RandomTreasureArt),
                  kObjRandomMinorArt = content::Raw(O::RandomMinorArt),
                  kObjRandomMajorArt = content::Raw(O::RandomMajorArt),
                  kObjRandomRelicArt = content::Raw(O::RandomRelicArt),
                  kObjRandomResource = content::Raw(O::RandomResource), kObjRefugeeCamp = content::Raw(O::RefugeeCamp),
                  kObjResource = content::Raw(O::Resource), kObjSanctuary = content::Raw(O::Sanctuary),
                  kObjScholar = content::Raw(O::Scholar), kObjSeaChest = content::Raw(O::SeaChest),
                  kObjCrypt = content::Raw(O::Crypt), kObjShipwreck = content::Raw(O::Shipwreck),
                  kObjShipwreckSurvivor = content::Raw(O::ShipwreckSurvivor),
                  kObjShrineOfMagicIncantation = content::Raw(O::ShrineOfMagicIncantation),
                  kObjShrineOfMagicGesture = content::Raw(O::ShrineOfMagicGesture),
                  kObjShrineOfMagicThought = content::Raw(O::ShrineOfMagicThought), kObjSirens = content::Raw(O::Sirens),
                  kObjSpellScroll = content::Raw(O::SpellScroll), kObjWitchHut = content::Raw(O::WitchHut),
                  kObjMonolithOneWayEntrance = content::Raw(O::MonolithOneWayEntrance),
                  kObjMonolithOneWayExit = content::Raw(O::MonolithOneWayExit),
                  kObjMonolithTwoWay = content::Raw(O::MonolithTwoWay);
constexpr int kMapObjectLimitCount = 30, kZoneObjectLimitCount = 24, kDecorationTypeCount = 45;
constexpr int32_t kTreasureGroupMapSize = 16;      // the scratch map treasure groups are assembled on
constexpr int32_t kPrototypeLoadProgress = 15300;  // RMG_PROTOTYPE_LOAD_PROGRESS
// rand_trn.txt columns (ERmgPlacementRuleColumn).
constexpr int kRuleColumnObjectType = 3, kRuleColumnSubtype = 4, kRuleColumnTerrain = 6, kRuleColumnTerrainScores = 7,
              kRuleColumnNeighbourScores = 16;
constexpr int32_t kFirstRuleRow = int32_t(kRmgFirstDataRow);

// g_rmgCreatureValueByLevel 0x6824e0.
const int32_t kCreatureValueByLevel[game::kDwellingLevelCount] = {5000, 7000, 9000, 12000, 16000, 21000, 27000};

// g_rmgMapObjectLimitOverrides 0x640718 and g_rmgZoneObjectLimitOverrides 0x640808 {object type, limit}.
const int32_t kMapObjectLimits[kMapObjectLimitCount][2] = {{26, 200}, {6, 200},  {57, 48},  {8, 64},   {100, 32}, {23, 32},
                                         {32, 32},  {51, 32},  {61, 32},  {102, 32}, {41, 32},  {4, 32},
                                         {47, 32},  {107, 32}, {104, 32}, {113, 32}, {88, 32},  {89, 32},
                                         {90, 32},  {92, 32},  {55, 32},  {109, 32}, {112, 32}, {48, 32},
                                         {22, 32},  {39, 32},  {108, 32}, {105, 32}, {83, 48},  {7, 32}};
const int32_t kZoneObjectLimits[kZoneObjectLimitCount][2] = {{2, 1},  {13, 1}, {14, 1}, {15, 1}, {27, 1}, {28, 1}, {30, 1}, {31, 1},
                                          {35, 1}, {38, 1}, {42, 1}, {48, 1}, {49, 1}, {56, 1}, {58, 1}, {60, 1},
                                          {64, 1}, {80, 1}, {94, 1}, {96, 1}, {99, 1}, {106, 1}, {110, 1}, {113, 3}};

// g_rmgDecorationTypes 0x6408ec.
const int32_t kDecorationTypes[kDecorationTypeCount] = {114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 125, 126, 127, 128, 129,
                                      130, 131, 132, 133, 134, 135, 136, 137, 138, 147, 148, 149, 150, 151, 152,
                                      153, 154, 155, 156, 157, 158, 159, 160, 161, 206, 207, 208, 209, 210, 211};

Point Direction(int32_t d) { return {kRmgDirections[d][0], kRmgDirections[d][1]}; }

// A spreadsheet cell; the original reads past the row's vector (UB) where the row is shorter.
const char* SheetCell(const res::TextTable& sheet, size_t row, size_t col) {
    if (row >= sheet.Rows() || col >= sheet.Columns(row)) throw NotReproduced{"spreadsheet cell"};
    return sheet.Cell(row, col);
}

// The descending binary search the floods share (insertRmgWorkItem).
size_t WorkIndex(const std::vector<int32_t>& costs, int32_t cost) {
    size_t first = 0, last = costs.size(), middle;
    while (true) {
        middle = (first + last) >> 1;
        if (first >= last) break;
        if (cost < costs[middle]) first = middle + 1;
        else last = middle;
    }
    return middle;
}

}  // namespace

void InsertWorkItem(std::vector<MapPosition>& positions, std::vector<int32_t>& costs, MapPosition p, int32_t cost) {
    const size_t i = WorkIndex(costs, cost);
    positions.insert(positions.begin() + ptrdiff_t(i), p);
    costs.insert(costs.begin() + ptrdiff_t(i), cost);
}

// The constructor (inlined, 0x547360): a 16x16 map (type_random_map's constructor), then reset 0x535040: the lists
// emptied, every cell cleared, then dirt with frame 0 (getMapItem(0, 0) and setTerrain over the first level).
TreasureGroup::TreasureGroup() {
    // Inlined here: TRmgTreasureGroup::reset GOG 0x535040 (the lists, hasGuard and ready start empty / false)
    map.Allocate(kTreasureGroupMapSize, kTreasureGroupMapSize, 1);
    map.ClearMap();
    MapCell* item = &map.Item(0, 0);
    for (int32_t count = map.width * map.height; count--; ++item) item->SetTerrain(0, 0, false, false);
}

// --- Prototypes -------------------------------------------------------------------------------------------------

void Prototype::BuildOutline() {
    if (!outline.empty()) return;
    const map::ObjectTypeRecord& t = *type;
    Point p{0, 0};
    while (uint32_t(-p.x) < uint32_t(t.width)) {
        if (!IsPassableCell(t, uint32_t(-p.x), 0) || IsTriggerCell(t, uint32_t(-p.x), 0)) break;
        --p.x;
    }
    if (p.x == -t.width) return;
    p.y = 1;
    const Point start = p;
    int32_t direction = kRmgDirectionNorth;
    do {
        outline.push_back(p);
        int32_t attempts = 0;
        do {
            direction = (direction - kRmgCardinalStep) & kRmgDirectionMask;
            const Point n{p.x + kRmgDirections[direction][0], p.y + kRmgDirections[direction][1]};
            if (n.x > 0 || uint32_t(-n.x) >= uint32_t(t.width) || n.y > 0 || uint32_t(-n.y) >= uint32_t(t.height)) break;
            if (IsPassableCell(t, uint32_t(-n.x), uint32_t(-n.y)) && !IsTriggerCell(t, uint32_t(-n.x), uint32_t(-n.y)))
                break;
        } while (++attempts < kRmgDirectionCount / kRmgCardinalStep);
        p.x += kRmgDirections[direction][0], p.y += kRmgDirections[direction][1];
        direction = (direction - kRmgHalfTurn) & kRmgDirectionMask;
    } while (start != p);
}

void Prototype::BuildOverlapPriorities() {
    if (prioritiesInitialized) return;
    prioritiesInitialized = true;
    const map::ObjectTypeRecord& t = *type;
    if (t.width > kRmgFootprintWidth || t.height > kRmgFootprintHeight) throw NotReproduced{"footprint over 8x6"};
    for (uint32_t x = 0; x < uint32_t(t.width); ++x) {
        int32_t priority = !t.flat;
        uint32_t y = 0;
        for (;;) {
            if (IsPlacedCell(t, x, y)) overlapPriorities[x][y] = priority;
            if (++y >= uint32_t(t.height)) break;
            if (!t.flat) {
                if (IsPassableCell(t, x, y)) {
                    if (x > 0 && !IsPassableCell(t, x - 1, y)) priority = overlapPriorities[x - 1][y];
                    else ++priority;
                } else {
                    if (IsPassableCell(t, x, y - 1)) priority = 1;
                    else ++priority;
                }
            }
        }
    }
}

// --- Construction -------------------------------------------------------------------------------------------------

const game::ObjectTypeTraits& Generator::Traits(int32_t type) const {
    if (uint32_t(type) >= data.objectTypes->size()) throw NotReproduced{"object type traits"};
    return (*data.objectTypes)[size_t(type)];
}

const game::CreatureInfo& Generator::Creature(int32_t c) const {
    if (uint32_t(c) >= data.creatures->size()) throw NotReproduced{"creature traits"};
    return (*data.creatures)[size_t(c)];
}

Zone& Generator::ZoneAt(int32_t index) {
    if (uint32_t(index) >= zones.size()) throw NotReproduced{"zone index"};
    return *zones[size_t(index)];
}

// type_object::type_object GOG 0x5330e0 (the derived classes' constructors expand it): the properties referenced
// (their count raised), no position, the placement marks cleared.
Object* Generator::NewObject(Prototype* p, ObjectKind kind) {
    if (!p) throw NotReproduced{"null prototype"};
    objectStore_.emplace_back();
    Object* o = &objectStore_.back();
    o->kind = kind;
    o->properties = p;
    ++p->refCount;
    o->position = {-1, -1, -1};
    o->ClearMarks();
    return o;
}

// type_object::~type_object GOG 0x5338d0: the properties' reference released.
void Generator::ReleaseObject(Object* o) {
    --o->properties->refCount;
    o->deleted = true;
}

// t_quest_artifact::~t_quest_artifact GOG 0x5339f0: the pending seer hut deleted, then the base's release.
void Generator::DestroyQuestArtifact(Object* o) {
    if (o->seerHut) DeleteObject(o->seerHut);
    ReleaseObject(o);
}

// The object's virtual destructor (delete object): the quest artifact's, else the base's.
void Generator::DeleteObject(Object* o) {
    if (!o || o->deleted) return;
    if (o->kind == ObjectKind::QuestArtifact) DestroyQuestArtifact(o);
    else ReleaseObject(o);
}

Definition* Generator::NewDefinition(DefinitionKind kind, int32_t type, int32_t subtype, int32_t value,
                                     int32_t density) {
    definitionStore_.push_back({kind, type, subtype, value, density});
    objectGenerators.push_back(&definitionStore_.back());
    return objectGenerators.back();
}

// TRandomMapRequest::TRandomMapRequest GOG 0x54bf00 (width, height, levels; the lobby passes 72, 72, 1): two human
// players in two teams, no computers in eight teams, the SoD version, strength 0, random water, no fixed human seat,
// every town choice random (-1).
GeneratorRequest::GeneratorRequest() {}

// type_random_map_generator::~type_random_map_generator GOG 0x537df0 (the zones, the templates and the treasure
// definitions deleted) and the base t_abstract_random_generator::~t_abstract_random_generator GOG 0x5363b0 (the
// objects and the prototypes deleted): the generator's stores own them.
Generator::~Generator() {
    // TRmgZone::~TRmgZone GOG 0x532b50 for each zone and TRmgTemplate::~TRmgTemplate GOG 0x532fe0 for each template
    // (owned by unique_ptr), the definitions; the base's objects and prototypes with their placement rules
    // (TRmgObjectPlacementRule::~TRmgObjectPlacementRule GOG 0x536b60, the vectors' FUN_0046a650 GOG 0x46a650 and
    // FUN_00404140 GOG 0x404140): the stores release them.
    zones.clear();
    templates.clear();
}

// type_random_map_generator::type_random_map_generator GOG 0x537b10: the generator's state, the templates and the
// object generators.
// t_abstract_random_generator::t_abstract_random_generator GOG 0x536070: the base, written out first.
Generator::Generator(const GeneratorData& d, const GeneratorRequest& request, int32_t strength, int32_t seed,
                     Random& r, ProgressBar* progressBar)
    : data(d), rng(r) {
    // The base t_abstract_random_generator GOG 0x536070: the map, the progress bar's total raised by
    // width * height + 326900 (the derived constructor's share) and 0x3bc4, time() and srand, the prototypes.
    Allocate(request.width, request.height, request.levels);
    progress = progressBar;
    mapVersion = request.mapVersion;
    if (progress) progress->SetTotal(progress->steps + request.width * request.height + 326900 + 0x3bc4);
    randomSeed = seed;
    // rng: GOG 0x536148 (t_abstract_random_generator's srand)
    rng.Seed(uint32_t(seed));
    LoadObjectPrototypes();
    nextObjectId = 1;
    questArtifactPoolLow = false;
    waterContent = request.waterContent;
    monsterStrength = strength;
    humanPlayerCount = request.humanPlayers, humanTeamCount = request.humanTeams;
    computerPlayerCount = request.computerPlayers, computerTeamCount = request.computerTeams;
    // rng: GOG 0x537c89
    if (waterContent == kWaterRandom) waterContent = rng.Next() % 3;
    TemplateRequest tr;
    tr.width = width, tr.height = height, tr.levels = levels, tr.waterContent = waterContent;
    tr.humanPlayers = humanPlayerCount, tr.computerPlayers = computerPlayerCount, tr.mapVersion = mapVersion;
    templates = LoadTemplates(*data.rmgTxt, tr);
    if (templates.empty()) return;
    nextSeerHutPrototypeIndex = 0;
    std::fill(std::begin(usedQuestArtifacts), std::end(usedQuestArtifacts), uint8_t(0));
    std::fill(std::begin(disabledHeroes), std::end(disabledHeroes), uint8_t(0));
    std::fill(std::begin(objectCountByType), std::end(objectCountByType), 0);
    InitializeObjectGenerators();
    for (int32_t hero = 0; hero < kRmgHeroCount; ++hero) {
        const game::HeroInfo& h = (*data.heroes)[size_t(hero)];
        if (h.campaign) disabledHeroes[hero] = 1;
        else if (mapVersion >= kMapAb) {
            if (!h.expansion) disabledHeroes[hero] = 1;
        } else if (!h.roe) disabledHeroes[hero] = 1;
    }
    std::fill(std::begin(zoneObjectLimits), std::end(zoneObjectLimits), 32000);
    std::fill(std::begin(mapObjectLimits), std::end(mapObjectLimits), 32000);
    for (int i = kMapObjectLimitCount; i--;) mapObjectLimits[kMapObjectLimits[i][0]] = kMapObjectLimits[i][1];
    for (int i = kZoneObjectLimitCount; i--;) zoneObjectLimits[kZoneObjectLimits[i][0]] = kZoneObjectLimits[i][1];
    std::fill(std::begin(fixedHumanPlayers), std::end(fixedHumanPlayers), uint8_t(0));
}

void Generator::LoadObjectPrototypes() {
    // not needed: TObjectTypeTable::load GOG 0x514d80 — data.objectsTxt is the same table, parsed from objects.txt
    // by the host (App::Objects: ParseObjectTypeTable) and only read here (the monster sort swaps the refs' pointers).
    for (const map::ObjectTypeRecord& rec : *data.objectsTxt) {
        const int32_t type = rec.type;
        if (mapVersion < kMapSod && type >= kRmgFirstSodObjectType) continue;
        if (mapVersion < kMapAb && type >= kRmgFirstAbObjectType) continue;
        if (mapVersion < kMapSod &&
            (type == kObjMonolithTwoWay || type == kObjMonolithOneWayEntrance || type == kObjMonolithOneWayExit) &&
            rec.subtype >= kRmgPreSodMonolithSubtypes)
            continue;
        if (type < 0 || type >= kRmgObjectTypeCount) continue;
        prototypeStore_.emplace_back();
        Prototype* p = &prototypeStore_.back();
        p->type = &rec;
        const int32_t mapped = Traits(type).id;
        if (uint32_t(mapped) >= uint32_t(kRmgObjectTypeCount)) throw NotReproduced{"object name row"};
        prototypes[size_t(mapped)].push_back(p);
    }
    std::vector<Prototype*>& monsters = prototypes[kObjMonster];
    if (monsters.empty()) throw NotReproduced{"no monsters"};
    for (size_t i = 0; i < monsters.size() - 1; ++i)
        for (size_t j = i + 1; j < monsters.size(); ++j)
            if (monsters[i]->type->subtype > monsters[j]->type->subtype) std::swap(monsters[i]->type, monsters[j]->type);
    ReadObjectPlacementRules();
    Advance(kPrototypeLoadProgress);
}

void Generator::ReadObjectPlacementRules() {
    // Inlined here: ResourceManager::GetSpreadsheet GOG 0x55c0a0 (RandTrn.txt, loaded once: data.randTrnTxt)
    const res::TextTable& sheet = *data.randTrnTxt;
    std::vector<int32_t> objectTypes, terrains, subtypes;
    for (size_t row = kRmgFirstDataRow; row < sheet.Rows(); ++row) {
        const char* first = SheetCell(sheet, row, 0);
        if (first[0] == ' ' || first[0] == 0) break;
        PlacementRule rule;
        rule.index = int32_t(row) - int32_t(kRmgFirstDataRow);
        const int32_t objectType = Atoi(SheetCell(sheet, row, kRuleColumnObjectType));
        const int32_t subtype = Atoi(SheetCell(sheet, row, kRuleColumnSubtype));
        const int32_t terrain = Atoi(SheetCell(sheet, row, kRuleColumnTerrain));
        objectTypes.push_back(objectType);
        terrains.push_back(terrain);
        subtypes.push_back(subtype);
        for (int t = 0; t <= kTerrainWater; ++t) rule.terrainScores[t] = Atoi(SheetCell(sheet, row, size_t(t) + kRuleColumnTerrainScores));
        rule.terrainScores[kTerrainRock] = -5000;
        placementRules.push_back(rule);
    }
    const int32_t ruleCount = int32_t(placementRules.size());
    for (int32_t row = kFirstRuleRow; row < ruleCount + kFirstRuleRow; ++row) {
        PlacementRule& rule = placementRules[size_t(row - kFirstRuleRow)];
        rule.adjacentScores.assign(size_t(ruleCount), 0);
        for (int32_t i = 0; i < ruleCount; ++i) rule.adjacentScores[size_t(i)] =
            Atoi(SheetCell(sheet, size_t(row), size_t(i) + kRuleColumnNeighbourScores));
        rule.blockedScores.assign(size_t(ruleCount), 0);
        for (int32_t i = 0; i < ruleCount; ++i)
            rule.blockedScores[size_t(i)] =
                Atoi(SheetCell(sheet, size_t(row), size_t(i + ruleCount) + kRuleColumnNeighbourScores));
    }
    std::vector<std::vector<PlacementRule*>> rulesByType(kRmgObjectTypeCount * kRmgTerrainCount);
    std::vector<std::vector<int32_t>> subtypesByType(kRmgObjectTypeCount * kRmgTerrainCount);
    for (int32_t i = 0; i < ruleCount; ++i) {
        const int32_t t = objectTypes[size_t(i)], terrain = terrains[size_t(i)];
        if (uint32_t(t) >= uint32_t(kRmgObjectTypeCount) || uint32_t(terrain) >= uint32_t(kRmgTerrainCount))
            throw NotReproduced{"placement rule type"};
        rulesByType[size_t(t * kRmgTerrainCount + terrain)].push_back(&placementRules[size_t(i)]);
        subtypesByType[size_t(t * kRmgTerrainCount + terrain)].push_back(subtypes[size_t(i)]);
    }
    for (int32_t objectType = 0; objectType < kRmgObjectTypeCount; ++objectType) {
        for (Prototype* p : prototypes[size_t(objectType)]) {
            const map::ObjectTypeRecord& t = *p->type;
            p->placementRule = nullptr;
            int32_t terrain = 0;
            for (; terrain < kTerrainRock; ++terrain)
                if ((t.editorTerrains >> terrain) & 1) break;
            p->preferredTerrain = terrain;
            if (terrain == kTerrainRock) continue;
            const int32_t mapped = Traits(objectType).id;
            if (uint32_t(mapped) >= uint32_t(kRmgObjectTypeCount)) throw NotReproduced{"object name row"};
            const auto& rules = rulesByType[size_t(mapped * kRmgTerrainCount + terrain)];
            const auto& subs = subtypesByType[size_t(mapped * kRmgTerrainCount + terrain)];
            int32_t match = int32_t(rules.size());
            while (match-- && subs[size_t(match)] != t.subtype) {}
            if (match >= 0) p->placementRule = rules[size_t(match)];
        }
    }
}

// type_black_box_creature_def::type_black_box_creature_def GOG 0x534250 (creature): a (6, 0, -1, 3) definition whose
// count is g_rmgCreatureValueByLevel[level] / AI value, rounded (above 50 to tens, above 12 to fives, above 5 to
// twos). The quest creature definition (seer huts, its own subtype) derives from it.
Definition* Generator::NewBlackBoxCreatureDefinition(DefinitionKind kind, int32_t creature) {
    Definition* d = NewDefinition(kind, kObjPandorasBox, 0, -1, 3);
    const game::CreatureInfo& c = Creature(creature);
    if (uint32_t(c.level) >= uint32_t(game::kDwellingLevelCount)) throw NotReproduced{"creature level"};
    int32_t count = kCreatureValueByLevel[c.level] / c.aiValue;
    if (count > 50) count = (count + 5) / 10 * 10;
    else if (count > 12) count = (count + 2) / 5 * 5;
    else if (count > 5) count = (count + 1) / 2 * 2;
    d->a = creature, d->b = count;
    return d;
}

// type_shrine_def::type_shrine_def GOG 0x5349d0 (type, value): density 100.
Definition* Generator::NewShrineDefinition(int32_t type, int32_t value) {
    return NewDefinition(DefinitionKind::Shrine, type, 0, value, 100);
}

// type_witch_hut_def::type_witch_hut_def GOG 0x534a60: the witch hut (113) worth 1500, density 80.
Definition* Generator::NewWitchHutDefinition() {
    return NewDefinition(DefinitionKind::WitchHut, kObjWitchHut, 0, 1500, 80);
}

// type_spell_scroll_def::type_spell_scroll_def GOG 0x534ea0 (level, value): the spell scroll (93), density 30.
Definition* Generator::NewSpellScrollDefinition(int32_t level, int32_t value) {
    Definition* d = NewDefinition(DefinitionKind::SpellScroll, kObjSpellScroll, 0, value, 30);
    d->a = level;
    return d;
}

void Generator::InitializeObjectGenerators() {
    // Inlined here: type_treasure_def::type_treasure_def GOG 0x534160 (the four fields: NewDefinition)
    using K = DefinitionKind;
    auto creatureDef = [&](K kind, int32_t creature, int32_t questIndex) {
        Definition* d = NewBlackBoxCreatureDefinition(kind, creature);
        if (kind == K::QuestCreature) d->objectType = kObjSeer, d->subtype = questIndex;
    };
    NewDefinition(K::Treasure, kObjAltarOfSacrifice, 0, 100, 20);
    NewDefinition(K::Treasure, kObjArena, 0, 3000, 50);
    for (int32_t c = mapVersion >= kMapAb ? kRmgCreatureCount : kRmgRoeCreatureCount; c--;)
        if (Creature(c).level >= 0) creatureDef(K::BlackBoxCreature, c, 0);
    const int32_t experience[4][2] = {{6000, 5000}, {12000, 10000}, {18000, 15000}, {24000, 20000}};
    for (const auto& e : experience) NewDefinition(K::BlackBoxExperience, kObjPandorasBox, 0, e[0], 20)->a = e[1];
    for (int32_t gold : {5000, 10000, 15000, 20000}) NewDefinition(K::BlackBoxGold, kObjPandorasBox, 0, gold, 5)->a = gold;
    const int32_t spells[10][4] = {{5000, 1, 1, 15},  {7500, 2, 2, 15},  {10000, 3, 3, 15}, {12500, 4, 4, 15},
                                   {15000, 5, 5, 15}, {15000, 1, 5, 1},  {15000, 1, 5, 2},  {15000, 1, 5, 4},
                                   {15000, 1, 5, 8},  {30000, 1, 5, 15}};
    for (const auto& s : spells) {
        Definition* d = NewDefinition(K::BlackBoxSpells, kObjPandorasBox, 0, s[0], 2);
        d->a = s[1], d->b = s[2], d->c = s[3];
    }
    {
        size_t color = prototypes[kObjBorderTent].size();
        disabledKeyTents.assign(color, 0);
        while (color--) {
            for (int32_t value : {5000, 7500, 10000, 15000, 20000})
                NewDefinition(K::KeyTent, kObjBorderTent, int32_t(color), value, 10);
        }
    }
    const int32_t plain1[14][4] = {{7, 0, 8000, 20},   {11, 0, 100, 100},   {12, 0, 2000, 500},  {13, 0, 5000, 20},
                                   {13, 1, 10000, 20}, {13, 2, 7500, 20},   {14, 0, 100, 100},   {16, 0, 3000, 100},
                                   {16, 1, 2000, 100}, {16, 2, 2000, 100},  {16, 3, 5000, 100},  {16, 4, 1500, 100},
                                   {16, 5, 3000, 100}, {16, 6, 9000, 100}};
    for (const auto& p : plain1) NewDefinition(K::Treasure, p[0], p[1], p[2], p[3]);
    for (int32_t dwelling = mapVersion < kMapAb ? kRmgRoeDwellingSubtypeCount : kRmgDwellingSubtypeCount; dwelling--;)
        NewDefinition(K::MapDwelling, kObjCreatureGenerator1, dwelling, -1, 40);
    const int32_t plain2[24][3] = {{22, 500, 100},   {23, 1500, 100}, {24, 4000, 20},  {25, 10000, 100},
                                   {28, 100, 100},   {29, 500, 1000}, {30, 100, 100},  {31, 100, 50},
                                   {32, 1500, 100},  {35, 7000, 20},  {38, 100, 100},  {39, 500, 100},
                                   {41, 12000, 20},  {47, 1000, 50},  {48, 500, 50},   {49, 250, 100},
                                   {51, 1500, 100},  {52, 100, 100},  {55, 500, 50},   {56, 100, 50},
                                   {57, 3500, 200},  {58, 750, 100},  {60, 750, 100},  {61, 1500, 100}};
    for (const auto& p : plain2) NewDefinition(K::Treasure, p[0], 0, p[1], p[2]);
    const int32_t prisons[5][2] = {{2500, 0}, {5000, 5000}, {10000, 15000}, {20000, 90000}, {30000, 500000}};
    for (const auto& p : prisons) NewDefinition(K::Prison, kObjPrison, 0, p[0], 30)->a = p[1];
    NewDefinition(K::Treasure, kObjPyramid, 0, 5000, 20);
    NewDefinition(K::Treasure, kObjRallyFlag, 0, 100, 100);
    NewDefinition(K::Artifact, kObjRandomTreasureArt, 0, 2000, 150);
    NewDefinition(K::Artifact, kObjRandomMinorArt, 0, 5000, 150);
    NewDefinition(K::Artifact, kObjRandomMajorArt, 0, 10000, 150);
    NewDefinition(K::Artifact, kObjRandomRelicArt, 0, 20000, 150);
    NewDefinition(K::ResourceLump, kObjRandomResource, 0, 1500, 2000);
    NewDefinition(K::Treasure, kObjRefugeeCamp, 0, 5000, 20);
    const int32_t lumps[7][2] = {{0, 1400}, {2, 1400}, {1, 2000}, {3, 2000}, {4, 2000}, {5, 2000}, {6, 750}};
    for (const auto& l : lumps) NewDefinition(K::ResourceLump, kObjResource, l[0], l[1], 300);
    NewDefinition(K::Treasure, kObjSanctuary, 0, 100, 50);
    NewDefinition(K::Scholar, kObjScholar, 0, 1500, 100);
    NewDefinition(K::Treasure, kObjSeaChest, 0, 1500, 500);
    for (int32_t seer = 0; seer < int32_t(prototypes[kObjSeer].size()); ++seer) {
        for (int32_t c = mapVersion >= kMapAb ? kRmgCreatureCount : kRmgRoeCreatureCount; c--;)
            if (Creature(c).level >= 0) creatureDef(K::QuestCreature, c, seer);
        const int32_t rewards[4][2] = {{2000, 5000}, {5333, 10000}, {8666, 15000}, {12000, 20000}};
        for (const auto& r : rewards) NewDefinition(K::QuestExperience, kObjSeer, seer, r[0], 10)->a = r[1];
        for (const auto& r : rewards) NewDefinition(K::QuestGold, kObjSeer, seer, r[0], 10)->a = r[1];
    }
    NewDefinition(K::Treasure, kObjCrypt, 0, 1000, 100);
    NewDefinition(K::Treasure, kObjShipwreck, 0, 2000, 100);
    NewDefinition(K::Treasure, kObjShipwreckSurvivor, 0, 1500, 50);
    NewShrineDefinition(kObjShrineOfMagicIncantation, 500);
    NewShrineDefinition(kObjShrineOfMagicGesture, 2000);
    NewShrineDefinition(kObjShrineOfMagicThought, 3000);
    NewDefinition(K::Treasure, kObjSirens, 0, 100, 20);
    const int32_t scrolls[5] = {500, 2000, 3000, 4000, 5000};
    for (int32_t level = 1; level <= 5; ++level) NewSpellScrollDefinition(level, scrolls[level - 1]);
    const int32_t plain3[16][3] = {{94, 200, 40},    {95, 100, 20},   {96, 100, 100},  {97, 100, 100},
                                   {99, 100, 100},   {100, 1500, 200}, {101, 1500, 1000}, {102, 2500, 50},
                                   {104, 2500, 20},  {105, 500, 50},  {106, 1500, 50},  {107, 1000, 50},
                                   {108, 6000, 20},  {109, 750, 50},  {110, 500, 50},   {112, 2500, 150}};
    for (const auto& p : plain3) NewDefinition(K::Treasure, p[0], 0, p[1], p[2]);
    NewWitchHutDefinition();
}

// --- Definitions --------------------------------------------------------------------------------------------------

namespace {
constexpr int32_t kObjArtifactOfAnyClass = content::Raw(O::RandomArt);  // the quest artifacts' prototypes (65)
}  // namespace

// type_treasure_def::getValue GOG 0x534190: the definition's value.
int32_t Generator::TreasureValue(const Definition& d) { return d.value; }

// type_black_box_creature_def::getValue GOG 0x534310: -1 unless the creature's town is the zone's creature town;
// else AI value * count, raised by the share of primary-town zones of that alignment.
int32_t Generator::BlackBoxCreatureValue(const Definition& d, const Zone& zone) {
    const game::CreatureInfo& c = Creature(d.a);
    const int32_t alignment = c.town;
    if (alignment != zone.creatureTownType) return -1;
    int32_t value = c.aiValue * d.b;
    int32_t alignmentCount = 0;
    if (alignment != -1) {
        if (uint32_t(alignment) >= uint32_t(kRmgTownTypeCount)) throw NotReproduced{"creature town"};
        alignmentCount = primaryTownZoneCountsByAlignment[alignment];
    }
    if (primaryTownZoneCount > 0) value += alignmentCount * value / primaryTownZoneCount;
    return value;
}

// type_map_dwelling_def::getValue GOG 0x5347f0: the dwelling's creature (g_creatureGenerator1Types): -1 unless of the
// zone's creature town; else growth * AI value, raised like the creatures', plus AI value * zones / 2.
int32_t Generator::MapDwellingValue(const Definition& d, const Zone& zone) {
    if (uint32_t(d.subtype) >= uint32_t(game::kDwellingSubtypeCount)) throw NotReproduced{"dwelling subtype"};
    const game::CreatureInfo& c = Creature(game::kDwellingCreatures[d.subtype]);
    if (c.town != zone.creatureTownType) return -1;
    int32_t value = c.grow * c.aiValue;
    int32_t zoneCount = 0;
    if (c.town != -1) {
        if (uint32_t(c.town) >= uint32_t(kRmgTownTypeCount)) throw NotReproduced{"creature town"};
        zoneCount = primaryTownZoneCountsByAlignment[c.town];
    }
    if (primaryTownZoneCount > 0) value += zoneCount * value / primaryTownZoneCount;
    return value + c.aiValue * zoneCount / 2;
}

// type_quest_creature_def::getValue GOG 0x534af0: -1 unless the seer hut prototype in turn is the definition's and
// the quest artifacts last; else (2 * the creatures' value - 4000) / 3 (the creatures' -1 gives -1334).
int32_t Generator::QuestCreatureValue(const Definition& d, const Zone& zone) {
    if (nextSeerHutPrototypeIndex != d.subtype) return -1;
    if (questArtifactPoolLow) return -1;
    const int32_t value = BlackBoxCreatureValue(d, zone);
    return (2 * value - 4000) / 3;
}

// type_quest_experience_def::getValue GOG 0x534c80 (the gold definition's is folded onto it): the value when the seer
// hut prototype in turn is the definition's and the quest artifacts last, else -1.
int32_t Generator::QuestRewardValue(const Definition& d) {
    if (nextSeerHutPrototypeIndex != d.subtype) return -1;
    if (questArtifactPoolLow) return -1;
    return d.value;
}

// type_key_tent_def::getValue GOG 0x534fa0: the value for the key colour in turn, else -1.
int32_t Generator::KeyTentValue(const Definition& d) { return nextKeyTentColor != d.subtype ? -1 : d.value; }

// The definition's getValue (a virtual call).
int32_t Generator::DefinitionValue(Definition& d, Zone& zone) {
    using K = DefinitionKind;
    switch (d.kind) {
    case K::BlackBoxCreature: return BlackBoxCreatureValue(d, zone);
    case K::KeyTent: return KeyTentValue(d);
    case K::MapDwelling: return MapDwellingValue(d, zone);
    case K::QuestCreature: return QuestCreatureValue(d, zone);
    case K::QuestExperience:
    case K::QuestGold: return QuestRewardValue(d);
    default: return TreasureValue(d);
    }
}

bool Generator::RequiresLinkedPlacement(const Definition& d) const {
    using K = DefinitionKind;
    return d.kind == K::QuestCreature || d.kind == K::QuestExperience || d.kind == K::QuestGold || d.kind == K::KeyTent;
}

// type_treasure_def::generate GOG 0x5341a0: a plain type_object.
Object* Generator::GenerateTreasure(Prototype* p) { return NewObject(p, ObjectKind::Plain); }

// type_artifact_def::generate GOG 0x5341f0: a type_random_artifact.
Object* Generator::GenerateArtifact(Prototype* p) { return NewObject(p, ObjectKind::Artifact); }

// type_black_box_creature_def::generate GOG 0x534380: a black box (pandora's box) with the creatures.
Object* Generator::GenerateBlackBoxCreatures(const Definition& d, Prototype* p) {
    Object* o = NewObject(p, ObjectKind::BlackBox);
    o->creatureType = d.a, o->creatureCount = d.b;
    return o;
}

// type_black_box_experience_def::generate GOG 0x534410: a black box with the experience.
Object* Generator::GenerateBlackBoxExperience(const Definition& d, Prototype* p) {
    Object* o = NewObject(p, ObjectKind::BlackBox);
    o->experience = d.a;
    return o;
}

// type_black_box_gold_def::generate GOG 0x534490: a black box with the gold (added to resource 6).
Object* Generator::GenerateBlackBoxGold(const Definition& d, Prototype* p) {
    Object* o = NewObject(p, ObjectKind::BlackBox);
    o->resources[kRmgGold] += d.a;
    return o;
}

// type_black_box_spells_def::generate GOG 0x534520: a black box with every spell of the first 70 that is not
// flagged 0x2000, of a level from the maximum down to the minimum and of a school in the mask.
Object* Generator::GenerateBlackBoxSpells(const Definition& d, Prototype* p) {
    Object* o = NewObject(p, ObjectKind::BlackBox);
    // Inlined here: the spell vector's push_back (FUN_00404140 GOG 0x404140, FUN_0048d940 GOG 0x48d940).
    for (int32_t level = d.b; level >= d.a; --level)
        for (int32_t s = 0; s < kRmgHeroSpellCount; ++s) {
            const game::SpellInfo& sp = (*data.spells)[size_t(s)];
            if (!(sp.flags & kRmgSpellDisabledByDefault) && sp.level == level && (int32_t(sp.school) & d.c)) o->spells.push_back(s);
        }
    return o;
}

// type_flaggable_def::generate GOG 0x534790 (both dwelling tables): a type_flaggable.
Object* Generator::GenerateFlaggable(Prototype* p) { return NewObject(p, ObjectKind::Flaggable); }

// type_resource_lump_def::generate GOG 0x534870.
Object* Generator::GenerateResourceLump(Prototype* p) { return NewObject(p, ObjectKind::ResourceLump); }

// type_prison_def::generate GOG 0x5348d0: a hero reserved for the prison (none left: no object), the next object id
// and the definition's experience.
Object* Generator::GeneratePrison(const Definition& d, Prototype* p) {
    const int32_t hero = SelectPrisonHero();
    if (hero == -1) return nullptr;
    Object* o = NewObject(p, ObjectKind::Hero);
    o->objectId = nextObjectId++;
    o->heroIndex = hero;
    o->experience = d.a;
    return o;
}

// type_scholar_def::generate GOG 0x534970.
Object* Generator::GenerateScholar(Prototype* p) { return NewObject(p, ObjectKind::Scholar); }

// type_shrine_def::generate GOG 0x534a00.
Object* Generator::GenerateShrine(Prototype* p) { return NewObject(p, ObjectKind::Shrine); }

// type_witch_hut_def::generate GOG 0x534a90.
Object* Generator::GenerateWitchHut(Prototype* p) { return NewObject(p, ObjectKind::WitchHut); }

// The seer hut and its quest artifact the three quest definitions make: the hut on the definition's prototype, an
// artifact prototype (selectObjectPrototype(dirt, 65, 0)) for the t_quest_artifact that carries it.
Object* Generator::NewQuestArtifact(Definition& d, Prototype* p, Object*& hut) {
    hut = NewObject(p, ObjectKind::SeerHut);
    Prototype* artifact = SelectObjectPrototype(0, kObjArtifactOfAnyClass, 0);
    Object* o = NewObject(artifact, ObjectKind::QuestArtifact);
    o->seerHut = hut;
    o->definition = &d;
    return o;
}

// type_quest_creature_def::generate GOG 0x534b90: the hut rewards the creatures.
Object* Generator::GenerateQuestCreatures(Definition& d, Prototype* p) {
    Object* hut = nullptr;
    Object* o = NewQuestArtifact(d, p, hut);
    hut->creatureType = d.a, hut->creatureCount = d.b;
    return o;
}

// type_quest_experience_def::generate GOG 0x534cc0: the hut rewards the experience.
Object* Generator::GenerateQuestExperience(Definition& d, Prototype* p) {
    Object* hut = nullptr;
    Object* o = NewQuestArtifact(d, p, hut);
    hut->experience = d.a;
    return o;
}

// type_quest_gold_def::generate GOG 0x534db0: the hut rewards gold (resource 6).
Object* Generator::GenerateQuestGold(Definition& d, Prototype* p) {
    Object* hut = nullptr;
    Object* o = NewQuestArtifact(d, p, hut);
    hut->resourceType = kRmgGold, hut->resourceCount = d.a;
    return o;
}

// type_spell_scroll_def::generate GOG 0x534ed0: a random spell of the level among the first 70 (not flagged 0x2000,
// with a school); rand() % 0 when there is none (a division fault in the original too).
Object* Generator::GenerateSpellScroll(const Definition& d, Prototype* p) {
    auto eligible = [&](int32_t s) {
        const game::SpellInfo& sp = (*data.spells)[size_t(s)];
        return !(sp.flags & kRmgSpellDisabledByDefault) && sp.school && sp.level == d.a;
    };
    int32_t count = 0, s;
    for (s = 0; s < kRmgHeroSpellCount; ++s)
        if (eligible(s)) ++count;
    int32_t selected = rng.Next() % count;
    for (s = 0; s < kRmgHeroSpellCount; ++s)
        if (eligible(s) && selected-- <= 0) break;
    Object* o = NewObject(p, ObjectKind::SpellScroll);
    o->spell = s;
    return o;
}

// The key tent definition's generate: a key tent worth the definition's value.
Object* Generator::GenerateKeyTent(const Definition& d, Prototype* p) {
    Object* o = NewObject(p, ObjectKind::KeyTent);
    o->value = d.value;
    return o;
}

// The definition's generate (a virtual call).
Object* Generator::GenerateObject(Definition& d, Prototype* p, Zone&) {
    using K = DefinitionKind;
    switch (d.kind) {
    case K::Artifact: return GenerateArtifact(p);
    case K::BlackBoxCreature: return GenerateBlackBoxCreatures(d, p);
    case K::BlackBoxExperience: return GenerateBlackBoxExperience(d, p);
    case K::BlackBoxGold: return GenerateBlackBoxGold(d, p);
    case K::BlackBoxSpells: return GenerateBlackBoxSpells(d, p);
    case K::MapDwelling: return GenerateFlaggable(p);
    case K::ResourceLump: return GenerateResourceLump(p);
    case K::Prison: return GeneratePrison(d, p);
    case K::Scholar: return GenerateScholar(p);
    case K::Shrine: return GenerateShrine(p);
    case K::WitchHut: return GenerateWitchHut(p);
    case K::QuestCreature: return GenerateQuestCreatures(d, p);
    case K::QuestExperience: return GenerateQuestExperience(d, p);
    case K::QuestGold: return GenerateQuestGold(d, p);
    case K::SpellScroll: return GenerateSpellScroll(d, p);
    case K::KeyTent: return GenerateKeyTent(d, p);
    default: return GenerateTreasure(p);
    }
}

// type_hero::releaseReservation GOG 0x533c70 (the other objects' slot does nothing): the prison's hero free again.
void Generator::ReleaseReservation(Object* o) {
    if (o->kind == ObjectKind::Hero) disabledHeroes[o->heroIndex] = 0;
}

// type_key_tent::completePlacement GOG 0x5338e0: the tent's guard (worth 1.5 times its value), else the tent replaced
// by treasure worth its value.
bool Generator::CompleteKeyTentPlacement(Object* o) {
    const bool placed = PlaceKeyTentGuard(o, o->value * 3 / 2);
    Note(Stage::PlaceKeyTentGuard, placed);
    if (placed) return true;
    ReplaceObjectWithTreasure(o, o->value);
    return false;
}

// t_quest_artifact::completePlacement GOG 0x533a50: the seer hut placed for the artifact (the generator owns it
// then), else the pending hut deleted.
bool Generator::CompleteQuestArtifactPlacement(Object* o) {
    const bool placed = PlaceSeerHutForArtifact(o);
    Note(Stage::PlaceSeerHutForArtifact, placed);
    if (placed) {
        o->seerHut = nullptr;
        return true;
    }
    DeleteObject(o->seerHut);
    o->seerHut = nullptr;
    return false;
}

// The object's completePlacement (a virtual call; the base's returns true).
bool Generator::CompletePlacement(Object* o) {
    if (o->kind == ObjectKind::KeyTent) return CompleteKeyTentPlacement(o);
    if (o->kind == ObjectKind::QuestArtifact) return CompleteQuestArtifactPlacement(o);
    return true;
}

// --- type_random_map ----------------------------------------------------------------------------------------------

bool Generator::HasConnectedOutline(const std::vector<Point>& outline, MapPosition position, bool allowEntrances,
                                    const Zone& zone, bool requirePathClearance) {
    bool blocked = true, foundBoundary = false;
    const bool waterZone = zone.terrain == kTerrainWater;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    for (size_t i = 0; i < outline.size() + 1; ++i) {
        const bool previouslyBlocked = blocked;
        const Point o = outline[i % outline.size()];
        const int32_t x = position.x + o.x, y = position.y + o.y;
        if (x < 0 || x >= width || y < 0 || y >= height) {
            blocked = true;
        } else {
            const MapCell& c = Item(x, y, position.z);
            if (!allowEntrances && c.objectEntrance) return false;
            blocked = !c.IsPassable() || c.objectEntrance;
            if (requirePathClearance && !c.pathClearance) blocked = true;
            if ((c.terrain == kTerrainWater) != waterZone) blocked = true;
            if (c.zone != zoneIndex) blocked = true;
        }
        if (blocked && !previouslyBlocked) {
            if (foundBoundary) return false;
            foundBoundary = true;
        }
    }
    if (blocked && !foundBoundary) return false;
    return true;
}

void Generator::MarkCoastalTiles() {
    for (int32_t z = 0; z < levels; ++z)
        for (int32_t y = 0; y < height; ++y)
            for (int32_t x = 0; x < width; ++x) {
                if (Item(x, y, z).terrain != kTerrainWater) continue;
                const int32_t minX = std::max(x - 1, 0), minY = std::max(y - 1, 0);
                const int32_t maxX = std::min(x + 2, width), maxY = std::min(y + 2, height);
                for (int32_t ny = minY; ny < maxY; ++ny)
                    for (int32_t nx = minX; nx < maxX; ++nx) {
                        MapCell& n = Item(nx, ny, z);
                        if (n.terrain != kTerrainWater && n.terrain != kTerrainRock) n.coastal = true;
                    }
            }
}

void Generator::FloodConnectionCosts(MapPosition position, bool waterZone) {
    std::vector<int32_t> costs;
    std::vector<MapPosition> positions;
    MapCell& seed = Item(position);
    const int32_t zone = seed.zone;
    positions.push_back(position);
    costs.push_back(0);
    seed.SetMovement(0, -1, -1, -1);
    while (!positions.empty()) {
        const MapPosition current = positions.back();
        MapCell& c = Item(current);
        positions.pop_back();
        costs.pop_back();
        const int32_t currentZone = c.zone;
        const int32_t currentCost = currentZone == zone ? c.cost : c.zonePathCost;
        int32_t direction = kRmgDirectionCount;
        if (c.objectEntrance) {
            if (c.objects.empty()) throw NotReproduced{"entrance without object"};
            if (!Traits(Type(c.objects[0]).type).exitTop) direction = kRmgDirectionNorthWest;  // no northern step
        }
        while (direction--) {
            int32_t nextCost = currentCost + 1;
            const MapPosition np{current.x + kRmgDirections[direction][0], current.y + kRmgDirections[direction][1],
                                 current.z};
            if (np.x < 0 || np.x >= width || np.y < 0 || np.y >= height) continue;
            MapCell& n = Item(np);
            if (n.zone < 0 || !n.IsPassable()) continue;
            if (n.objectEntrance) {
                if (n.objects.empty()) throw NotReproduced{"entrance without object"};
                const game::ObjectTypeTraits& t = Traits(Type(n.objects[0]).type);
                if (t.cannotEnter && !t.canBeRemoved) continue;
                if (!t.exitTop && direction > 0 && direction < 4) continue;
            }
            if (n.zone != zone) {
                nextCost = currentCost + 10;
                if (currentZone != zone && currentZone != n.zone) continue;
                if (n.zonePathCost <= nextCost) continue;
                n.zonePathCost = uint16_t(nextCost);
                n.connectionDirection = uint8_t((direction - kRmgHalfTurn) & kRmgDirectionMask);
                n.connectionZone = int8_t(zone);
            } else {
                if (currentZone != zone) continue;
                if (n.terrain == kTerrainWater) nextCost = currentCost + 10;
                if (n.cost <= nextCost) continue;
                if (!currentCost && n.pathClearance && (n.terrain != kTerrainWater || waterZone)) nextCost = 0;
                n.SetMovement(nextCost, current.x, current.y, current.z);
            }
            const size_t i = WorkIndex(costs, nextCost);
            costs.insert(costs.begin() + ptrdiff_t(i), nextCost);
            positions.insert(positions.begin() + ptrdiff_t(i), np);
        }
    }
}

bool Generator::IsPlacementBlocked(CellGrid& g, Prototype* p, MapPosition position, int32_t zoneIndex,
                                   bool rejectObstacleFill) {
    const map::ObjectTypeRecord& t = *p->type;
    if (position.x < t.width - 1 || position.x >= g.width || position.y < t.height - 1 || position.y >= g.height)
        return true;
    for (uint32_t y = 0; y < uint32_t(t.height); ++y)
        for (uint32_t x = 0; x < uint32_t(t.width); ++x) {
            MapCell& c = g.Item(position.x - int32_t(x), position.y - int32_t(y), position.z);
            if (IsTriggerCell(t, x, y)) {
                if (!c.IsPassable() || c.objectEntrance || c.zone != zoneIndex) return true;
                if (rejectObstacleFill && c.obstacleFill) return true;
            }
            if (!IsPassableCell(t, x, y)) {
                if (!c.IsPassable() || c.objectEntrance || c.zone != zoneIndex) return true;
                const bool waterObject = t.group == 0 && ((t.editorTerrains >> kTerrainWater) & 1);
                if (c.terrain == kTerrainWater) {
                    if (!waterObject) return true;
                } else if (waterObject) {
                    return true;
                }
            }
        }
    return false;
}

void Generator::OpenPathPatch(int32_t x, int32_t y, int32_t level) {
    Item(x, y, level).SetPathClearance(true);
    const int32_t minX = std::max(x - 1, 0), minY = std::max(y - 1, 0);
    const int32_t maxX = std::min(x + 2, width), maxY = std::min(y + 2, height);
    for (int32_t row = minY; row < maxY; ++row)
        for (int32_t column = minX; column < maxX; ++column) Item(column, row, level).SetPathClearance(true);
}

void Generator::MarkObstacleFillPatch(MapPosition position) {
    Item(position).SetObstacleFill(true);
    const int32_t minX = std::max(position.x - 1, 0), minY = std::max(position.y - 1, 0);
    const int32_t maxX = std::min(position.x + 2, width), maxY = std::min(position.y + 2, height);
    for (int32_t row = minY; row < maxY; ++row)
        for (int32_t column = minX; column < maxX; ++column) {
            MapCell& n = Item(column, row, position.z);
            if (!n.objectEntrance && n.IsPassable() && n.terrain != kTerrainWater) n.SetPathClearance(false);
        }
}

bool Generator::CanPlaceObject(Prototype* p, MapPosition position, const Zone& zone) {
    const map::ObjectTypeRecord& t = *p->type;
    const int32_t zoneIndex = zone.templateZone->zoneIndex;
    if (IsPlacementBlocked(*this, p, position, zoneIndex, false)) return false;
    const game::ObjectTypeTraits& traits = Traits(t.type);
    p->BuildOutline();
    if (!HasConnectedOutline(p->outline, position, traits.canBeRemoved && traits.exitTop, zone, false)) return false;
    if (!t.hasEntrance) return true;
    MapPosition entrance{position.x - t.entranceX, position.y - t.entranceY + 1, position.z};
    if (entrance.y >= height) return false;
    MapCell& c = Item(entrance);
    if (!c.IsPassable()) return false;
    if (c.zone < 0) return false;
    if (c.zone != zoneIndex) return false;
    if (c.objectEntrance) {
        if (c.objects.empty()) throw NotReproduced{"entrance without object"};
        if (!Traits(Type(c.objects[0]).type).canBeRemoved) return false;
    }
    return (c.terrain == kTerrainWater) == (zone.terrain == kTerrainWater);
}

void Generator::MapAddObject(CellGrid& g, Object& object, MapPosition position) {
    const map::ObjectTypeRecord& t = *object.properties->type;
    object.position = position;
    for (uint32_t y = 0; y < uint32_t(t.height); ++y) {
        const int32_t ny = position.y - int32_t(y);
        if (ny < 0 || ny >= g.height) continue;
        for (uint32_t x = 0; x < uint32_t(t.width); ++x) {
            const int32_t nx = position.x - int32_t(x);
            if (nx < 0 || nx >= g.width) continue;
            MapCell& c = g.Item(nx, ny, position.z);
            if (IsTriggerCell(t, x, y)) {
                c.objectEntrance = true;
                c.SetPathClearance(true);
                c.objects.push_back(&object);
            } else if (!IsPassableCell(t, x, y)) {
                c.passable = false;
                c.objects.push_back(&object);
            }
        }
    }
}

Point Generator::TraceBranchEnd(Point from, Point toward, int32_t level) {
    const int32_t dx = toward.x - from.x, dy = toward.y - from.y;
    int32_t major, minor;
    Point axial, diagonal;
    if (std::abs(dx) > std::abs(dy)) {
        major = std::abs(dx), minor = std::abs(dy);
        axial = {dx > 0 ? 1 : -1, 0};
        diagonal = {axial.x, dy > 0 ? 1 : -1};
    } else {
        major = std::abs(dy), minor = std::abs(dx);
        axial = {0, dy > 0 ? 1 : -1};
        diagonal = {dx > 0 ? 1 : -1, axial.y};
    }
    int32_t error = major / 2, steps = 0;
    for (;;) {
        toward = from;
        error += minor;
        ++steps;
        if (error < major) {
            from.x += axial.x, from.y += axial.y;
        } else {
            error -= major;
            from.x += diagonal.x, from.y += diagonal.y;
        }
        if (from.x < 1 || from.x >= width - 1 || from.y < 1 || from.y >= height - 1) return toward;
        if (steps > 2)
            for (int32_t nx = from.x - 1; nx <= from.x + 1; ++nx)
                for (int32_t ny = from.y - 1; ny <= from.y + 1; ++ny)
                    if (Item(nx, ny, level).pathClearance) return toward;
    }
}

// --- The generator base -------------------------------------------------------------------------------------------

void Generator::AddObject(Object* object, MapPosition position) {
    MapAddObject(*this, *object, position);
    objects.push_back(object);
    const map::ObjectTypeRecord& t = Type(object);
    const int32_t objectType = t.type;
    ++objectCountByType[objectType];
    if (!t.hasEntrance) return;
    std::vector<MapPosition> positions;
    std::vector<int32_t> costs;
    MapPosition current{position.x - t.entranceX, position.y - t.entranceY, position.z};
    MapCell& seed = Item(current);
    const int32_t zoneIndex = seed.zone;
    if (zoneIndex >= 0) ++ZoneAt(zoneIndex).objectCountByType[objectType];
    seed.objectDistance = 0;
    positions.push_back(current);
    costs.push_back(0);
    while (!positions.empty()) {
        current = positions.back();
        positions.pop_back();
        costs.pop_back();
        const int32_t cost = Item(current).objectDistance + 2;
        for (int32_t d = 0; d < kRmgDirectionCount; ++d) {
            int32_t nextCost = cost;
            if (d & 1) ++nextCost;
            const MapPosition np{current.x + kRmgDirections[d][0], current.y + kRmgDirections[d][1], current.z};
            if (np.x < 0 || np.x >= width || np.y < 0 || np.y >= height) continue;
            MapCell& n = Item(np);
            if (nextCost >= n.objectDistance) continue;
            n.objectDistance = uint16_t(nextCost);
            InsertWorkItem(positions, costs, np, nextCost);
        }
    }
}

int32_t Generator::ScoreObjectPlacement(Prototype* p, MapPosition position) {
    const map::ObjectTypeRecord& t = *p->type;
    if (t.width > kRmgFootprintWidth || t.height > kRmgFootprintHeight) throw NotReproduced{"footprint over 8x6"};
    std::vector<Object*> affected;
    uint8_t terrainSeen[kRmgTerrainCount]{};
    // Per cell of the footprint and its one-cell rim: 1 next to a blocked cell, 2 placed, 4 blocked.
    constexpr uint32_t kMarkAdjacent = 1, kMarkPlaced = 2, kMarkBlocked = 4;
    constexpr int32_t kMarkColumns = kRmgFootprintWidth + 2, kMarkRows = kRmgFootprintHeight + 2;
    uint32_t marks[kMarkColumns][kMarkRows]{};
    for (uint32_t row = 0; row < uint32_t(t.height); ++row) {
        const int32_t y = position.y - int32_t(row);
        if (y < 0 || y >= height) continue;
        for (uint32_t column = 0; column < uint32_t(t.width); ++column) {
            const int32_t x = position.x - int32_t(column);
            if (x < 0 || x >= width) continue;
            if (!IsPlacedCell(t, column, row)) continue;
            marks[column + 1][row + 1] |= kMarkPlaced;
            if (!IsPassableCell(t, column, row)) {
                marks[column + 1][row + 1] |= kMarkBlocked;
                const MapCell& c = Item(x, y, position.z);
                if (uint32_t(c.terrain) >= uint32_t(kRmgTerrainCount)) throw NotReproduced{"terrain"};
                if (!((t.terrains >> c.terrain) & 1)) return -5000;
                if (c.pathClearance) return -5000;
                marks[column + 1][row + 1] = kMarkAdjacent;
                terrainSeen[c.terrain] = 1;
                const int32_t firstRow = position.y - std::min(y + 1, height) + 1;
                const int32_t lastRow = position.y - std::max(y - 2, 0) + 1;
                const int32_t firstColumn = position.x - std::min(x + 1, width) + 1;
                const int32_t lastColumn = position.x - std::max(x - 2, 0) + 1;
                for (int32_t nc = firstColumn; nc < lastColumn; ++nc)
                    for (int32_t nr = firstRow; nr < lastRow; ++nr) {
                        if (uint32_t(nc) >= uint32_t(kMarkColumns) || uint32_t(nr) >= uint32_t(kMarkRows))
                            throw NotReproduced{"marks"};
                        marks[nc][nr] |= kMarkAdjacent;
                    }
            }
        }
    }
    const PlacementRule* rule = p->placementRule;
    if (!rule) throw NotReproduced{"no placement rule"};
    int32_t score = 0;
    bool hasPositiveTerrain = false;
    for (int terrain = 0; terrain < kRmgTerrainCount; ++terrain)
        if (terrainSeen[terrain]) {
            score += rule->terrainScores[terrain];
            if (rule->terrainScores[terrain] > 0) hasPositiveTerrain = true;
        }
    if (score < -1000) return score;
    if (!hasPositiveTerrain) return -1;
    p->BuildOverlapPriorities();
    for (uint32_t row = 0; row < uint32_t(t.height) + 2; ++row) {
        const int32_t y = position.y + 1 - int32_t(row);
        if (y < 0 || y >= height) continue;
        for (uint32_t column = 0; column < uint32_t(t.width) + 2; ++column) {
            const int32_t x = position.x + 1 - int32_t(column);
            if (x < 0 || x >= width) continue;
            const uint32_t mark = marks[column][row];
            if (!mark) continue;
            MapCell& c = Item(x, y, position.z);
            if (c.IsPassable()) continue;
            int32_t priority = 0;
            if (mark & kMarkPlaced) priority = p->overlapPriorities[column - 1][row - 1];
            for (size_t i = 0; i < c.objects.size(); ++i) {
                Object* o = c.objects[i];
                const bool wasTouched = o->PlacementTouched();
                if (mark & kMarkPlaced) {
                    o->properties->BuildOverlapPriorities();
                    const int32_t ox = o->position.x - x, oy = o->position.y - y;
                    if (uint32_t(ox) >= uint32_t(kRmgFootprintWidth) || uint32_t(oy) >= uint32_t(kRmgFootprintHeight))
                        throw NotReproduced{"overlap priority"};
                    if (o->properties->overlapPriorities[ox][oy] <= priority) o->candidateCovers = true;
                    else o->candidateBehind = true;
                    o->overlapsCandidate = true;
                }
                if (mark & kMarkAdjacent) o->adjacentToCandidate = true;
                if (mark & kMarkBlocked) o->blockedByCandidate = true;
                if (!wasTouched && o->PlacementTouched()) affected.push_back(o);
                if (o->candidateBehind && o->candidateCovers) break;
            }
        }
    }
    for (Object* o : affected) {
        if (o->blockedByCandidate) {
            if (!o->properties->placementRule) score = -5000;
            else score += rule->blockedScores[size_t(o->properties->placementRule->index)];
        } else if (o->adjacentToCandidate) {
            if (o->properties->placementRule) score += rule->adjacentScores[size_t(o->properties->placementRule->index)];
        }
        if (o->candidateBehind && o->candidateCovers) score = -5000;
        o->ClearMarks();
    }
    return score;
}

void Generator::DecorateMapCell(MapPosition position, int32_t progressSteps) {
    std::vector<MapPosition> pending{position};
    while (!pending.empty()) {
        position = pending.back();
        pending.pop_back();
        Advance(progressSteps);
        MapCell& item = Item(position);
        if (!item.IsPassable()) continue;
        const int32_t terrain = item.terrain;
        std::vector<Prototype*> candidates;
        std::vector<MapPosition> positions;
        std::vector<int32_t> weights;
        int32_t totalWeight = 0;
        for (int32_t type : kDecorationTypes) {
            for (Prototype* p : prototypes[size_t(type)]) {
                const map::ObjectTypeRecord& t = *p->type;
                if (!p->placementRule || p->placementRule->terrainScores[terrain] <= -5000) continue;
                if (mapVersion < kMapSod && t.type >= kRmgFirstSodObjectType) continue;
                if (mapVersion < kMapAb && t.type >= kRmgFirstAbObjectType) continue;
                MapPosition c;
                c.z = position.z;
                for (c.y = position.y; c.y < position.y + t.height; ++c.y)
                    for (c.x = position.x; c.x < position.x + t.width; ++c.x) {
                        if (IsPassableCell(t, uint32_t(c.x - position.x), uint32_t(c.y - position.y))) continue;
                        const int32_t score = ScoreObjectPlacement(p, c);
                        if (score > 0) {
                            totalWeight += score;
                            candidates.push_back(p);
                            positions.push_back(c);
                            weights.push_back(score);
                        }
                    }
            }
        }
        if (candidates.empty()) continue;
        int32_t selected = rng.Next() % totalWeight;
        size_t index;
        for (index = 0; index < candidates.size(); ++index) {
            selected -= weights[index];
            if (selected < 0) break;
        }
        Prototype* p = candidates[index];
        MapPosition c = positions[index];
        const map::ObjectTypeRecord& t = *p->type;
        AddObject(NewObject(p), c);
        const int32_t minX = std::max(c.x - t.width, 0), minY = std::max(c.y - t.height, 0);
        const int32_t maxX = std::min(c.x + 2, width), maxY = std::min(c.y + 2, height);
        c.z = position.z;
        for (c.y = minY; c.y < maxY; ++c.y)
            for (c.x = minX; c.x < maxX; ++c.x) {
                MapCell& n = Item(c);
                if (n.obstacleFill && n.IsPassable()) {
                    n.SetObstacleFill(false);
                    pending.push_back(c);
                }
            }
    }
}

void Generator::DecorateMap() {
    int32_t count = 0;
    for (const MapCell& c : cells)
        if (c.obstacleFill) ++count;
    if (!count) return;
    const int32_t progressSteps = 276300 / count;
    MapPosition p;
    for (p.z = 0; p.z < levels; ++p.z)
        for (p.y = 0; p.y < height; ++p.y)
            for (p.x = 0; p.x < width; ++p.x) {
                MapCell& c = Item(p);
                if (!c.obstacleFill) continue;
                if (!c.IsPassable()) {
                    Advance(progressSteps);
                    continue;
                }
                DecorateMapCell(p, progressSteps);
            }
    for (MapCell& c : cells)
        if (!c.pathClearance && c.IsPassable()) c.SetPathClearance(true);
}

}  // namespace h3::rmg

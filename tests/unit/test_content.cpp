// The content ids (h3/content/ids.h, generated) and the ContentDb facade (h3/content/content_db.h): the values equal
// the original's numbers, out-of-range ids stay representable, and the facade's lookups defer to the tables.
#include "h3/content/content_db.h"
#include "h3/content/ids.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/game/town_data.h"
#include "h3/game/town_state.h"
#include "test.h"

using namespace h3::content;

// Values that the code and the formats rely on (crtraits / sptraits / artraits / hotraits rows, object types).
static_assert(Raw(CreatureId::Pikeman) == 0 && Raw(CreatureId::Archangel) == 13 && Raw(CreatureId::ArrowTower) == 149);
static_assert(Raw(SpellId::SummonBoat) == 0 && Raw(SpellId::TitansLightningBolt) == 57 && Raw(SpellId::AcidBreath) == 80);
static_assert(Raw(ArtifactId::Spellbook) == 0 && Raw(ArtifactId::ArmageddonsBlade) == 128 &&
              Raw(ArtifactId::MonstersPower) == 143);
static_assert(Raw(HeroId::Oris) == 110 && Raw(HeroId::Xeron) == 155 && Raw(HeroId::CampaignYog) == 162);
static_assert(Raw(ObjectType::Boat) == 8 && Raw(ObjectType::Hero) == 34 && Raw(ObjectType::Town) == 98 &&
              Raw(ObjectType::Nothing) == 0 && Raw(ObjectType::Rocklands) == 231);
static_assert(Raw(BuildingId::Capitol) == 13 && Raw(BuildingId::Ship) == 20 && Raw(BuildingId::Dwelling7Upgraded) == 43 &&
              Raw(BuildingId::StrongholdFreelancersGuild) == 21);
static_assert(Raw(TownType::Neutral) == -1 && Raw(TownType::Conflux) == 8);
static_assert(Raw(SecondarySkill::FirstAid) == 27 && Raw(PrimarySkill::Knowledge) == 3);
static_assert(Raw(Terrain::Rock) == 9 && Raw(Resource::Gold) == 6 && Raw(PlayerColor::Pink) == 7);
static_assert(Raw(HeroClass::Elementalist) == 17);
// The combat enums (H3CstCombat / H3CstHeroes): the spell table's animation, the command type, the specialty kind.
static_assert(Raw(MagicAnimation::Prayer) == 0 && Raw(MagicAnimation::Regenerate) == 79 &&
              Raw(MagicAnimation::Poof) == 82 && IdTraits<MagicAnimation>::kOriginalCount == 83);
static_assert(Raw(BattleAction::Cancel) == 0 && Raw(BattleAction::MonsterSpell) == 10 && Raw(BattleAction::Nothing) == 12);
static_assert(Raw(SpecialtyType::Skill) == 0 && Raw(SpecialtyType::Spell) == 3 && Raw(SpecialtyType::Dragon) == 7);
static_assert(IdTraits<CreatureId>::kOriginalCount == h3::game::kCreatureCount);
static_assert(IdTraits<SpellId>::kOriginalCount == h3::game::kSpellCount);
static_assert(IdTraits<HeroId>::kOriginalCount == h3::game::kHeroCount);
static_assert(IdTraits<HeroClass>::kOriginalCount == h3::game::kHeroClassCount);
static_assert(IdTraits<SecondarySkill>::kOriginalCount == h3::game::kSecondarySkillCount);
static_assert(IdTraits<TownType>::kOriginalCount == h3::game::kTownTypeCount);
static_assert(IdTraits<BuildingId>::kOriginalCount == h3::game::kBuildingCount);
static_assert(sizeof(CreatureId) == 4);

TEST(ContentIds_OpenRange) {
    // A hacked map's ids survive the round trip and are not in the original range.
    for (int32_t v : {-596, -1, 150, 255, 0x7fffffff, int32_t(0x80000000)}) {
        CHECK_EQ(Raw(FromRaw<CreatureId>(v)), v);
        CHECK(InOriginalRange(FromRaw<CreatureId>(v)) == (v >= 0 && v < 150));
    }
    CHECK(InOriginalRange(CreatureId::ArrowTower));
    CHECK(!InOriginalRange(CreatureId::None));
    CHECK(!InOriginalRange(FromRaw<BuildingId>(44)));
}

TEST(ContentIds_Names) {
    CHECK(IdName(CreatureId::Archangel) == "Archangel");
    CHECK(IdName(BuildingId::Special17) == "Special17");  // the generic name wins over the town aliases
    CHECK(IdName(ObjectType::Town) == "Town");
    CHECK(IdName(FromRaw<ObjectType>(1)).empty());  // unnamed in every source
    CHECK(IdName(FromRaw<CreatureId>(-596)).empty());
    CHECK(IdName(HeroId::Oris) == "Oris");
}

TEST(ContentDb_Lookups) {
    ContentDb none;
    CHECK(!none.Loaded());
    CHECK(none.Creature(CreatureId::Pikeman) == nullptr);
    CHECK(!none.SpellWord(SpellId::Bless, 0).has_value());

    h3::game::GameDatabase db;
    db.creatures.resize(150);
    db.creatures[13].hitPoints = 250;
    db.spells.resize(81);
    db.spells[41].cost[2] = 4;
    db.heroSpecialties.resize(156);
    db.heroSpecialties[155].bonusId = 7;
    db.heroSpecialtiesPast.resize(100);
    db.heroSpecialtiesPast[0].pastTable = true;
    ContentDb c(db);
    CHECK(c.Loaded());
    CHECK(c.Creature(CreatureId::Archangel) && c.Creature(CreatureId::Archangel)->hitPoints == 250);
    CHECK(c.Creature(FromRaw<CreatureId>(150)) == nullptr);   // out of range: no row, the caller's own path
    CHECK(c.Creature(CreatureId::None) == nullptr);
    CHECK(c.Artifact(ArtifactId::Spellbook) == nullptr);      // table not loaded
    // Without HeroTables the out-of-range creature read is refused, as game::CreatureInfoAt without its windows.
    CHECK(c.CreatureAsRead(CreatureId::Archangel).has_value());
    CHECK(!c.CreatureAsRead(FromRaw<CreatureId>(150)).has_value());
    CHECK_EQ(c.SpellCost(SpellId::Bless, SecondarySkillLevel::Advanced).value_or(-1), 4);
    CHECK(c.Specialty(HeroId::Xeron) && c.Specialty(HeroId::Xeron)->bonusId == 7);
    CHECK(c.Specialty(FromRaw<HeroId>(156)) && c.Specialty(FromRaw<HeroId>(156))->pastTable);
    CHECK(c.Specialty(FromRaw<HeroId>(256)) == nullptr);
    CHECK(c.Specialty(FromRaw<HeroId>(-1)) == nullptr);
}

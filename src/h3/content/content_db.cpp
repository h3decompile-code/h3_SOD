#include "h3/content/content_db.h"

#include "h3/game/town_build.h"

namespace h3::content {

std::optional<game::ResourceCost> ContentDb::BuildingCost(const game::TownState& town, BuildingId id,
                                                          const game::TownConstants* constants) const {
    if (!db_) return std::nullopt;
    return game::BuildCost(town, Raw(id), db_->buildingCosts, constants);
}

std::optional<game::CreatureInfo> ContentDb::CreatureAsRead(CreatureId id) const {
    if (heroTables_ && heroTables_->creatures) return game::CreatureInfoAt(*heroTables_, Raw(id));
    if (const game::CreatureInfo* row = Creature(id)) return *row;
    return std::nullopt;
}

std::optional<int32_t> ContentDb::SpellWord(SpellId id, int64_t offset) const {
    if (!db_) return std::nullopt;
    return game::SpellWord(db_->spells, Raw(id), offset);
}

std::optional<int32_t> ContentDb::SpellCost(SpellId id, SecondarySkillLevel level) const {
    if (!db_) return std::nullopt;
    return game::SpellCostAt(db_->spells, Raw(id), Raw(level));
}

const game::HeroSpecialty* ContentDb::Specialty(HeroId id) const {
    if (!db_) return nullptr;
    if (const game::HeroSpecialty* row = Row(&db_->heroSpecialties, id)) return row;
    // Loaded without the rows appended (ExtendSpecialtiesPastTable into heroSpecialtiesPast instead).
    const int64_t past = int64_t(Raw(id)) - game::kHeroCount;
    if (db_->heroSpecialties.size() == size_t(game::kHeroCount) && past >= 0 &&
        uint64_t(past) < db_->heroSpecialtiesPast.size())
        return &db_->heroSpecialtiesPast[size_t(past)];
    return nullptr;
}

const char* ContentDb::HeroPortrait(HeroId picture, bool large) const {
    if (!db_) return nullptr;
    return game::HeroPortraitName(*db_, Raw(picture), large);
}

}  // namespace h3::content

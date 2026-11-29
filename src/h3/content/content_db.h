#pragma once
// ContentDb: one typed facade over the game's static tables (docs/architecture-plan.md 3.2, phase 2). The tables
// themselves stay where they are (game::GameDatabase, game::HeroTables, loaded from the installed exe + LOD TXT); this
// class only gives typed lookups by the content ids (h3/content/ids.h) so modules can move to it one by one, and later
// phases can swap the storage (data cache, mod overlays) behind it.
//
// Every lookup has two paths, and the facade never changes behaviour:
//  - in the loaded table: the row (a pointer into the table; nullptr when the table is not loaded or the id is not in
//    it);
//  - out of range (an id from a hacked map or save): the *AsRead / *Word functions defer to today's out-of-range code
//    (game::CreatureInfoAt, game::SpellWord, game::HeroPortraitName, the specialty rows past the table) - what the
//    original reads there, or nullopt / nullptr where that memory is unknown (callers refuse, as today). Nothing is
//    clamped. Phase 3 moves these paths into the one compat layer; their callers keep this interface.
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/content/ids.h"
#include "h3/game/database.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"

namespace h3::content {

class ContentDb {
public:
    ContentDb() = default;
    // db: the loaded tables. heroTables (optional): the game's table pointers with the exe windows the out-of-range
    // creature reads need (game::CreatureRowAt); without them those reads are refused (nullopt), as today.
    explicit ContentDb(const game::GameDatabase& db, const game::HeroTables* heroTables = nullptr)
        : db_(&db), heroTables_(heroTables) {}

    const game::GameDatabase* Database() const { return db_; }
    const game::HeroTables* HeroTables() const { return heroTables_; }
    bool Loaded() const { return db_ != nullptr; }

    // --- In-table rows (nullptr: not loaded, or the id is outside the loaded table) ---
    const game::CreatureInfo* Creature(CreatureId id) const { return Row(db_ ? &db_->creatures : nullptr, id); }
    const game::SpellInfo* Spell(SpellId id) const { return Row(db_ ? &db_->spells : nullptr, id); }
    const game::ArtifactInfo* Artifact(ArtifactId id) const { return Row(db_ ? &db_->artifacts : nullptr, id); }
    const game::HeroInfo* Hero(HeroId id) const { return Row(db_ ? &db_->heroes : nullptr, id); }
    const game::HeroClassInfo* Class(HeroClass id) const { return Row(db_ ? &db_->heroClasses : nullptr, id); }
    const game::SecondarySkillText* Skill(SecondarySkill id) const {
        return Row(db_ ? &db_->secondarySkills : nullptr, id);
    }
    const game::ObjectTypeTraits* Object(ObjectType id) const { return Row(db_ ? &db_->objectTypes : nullptr, id); }
    // A building's cost (town::getBuildCost: general 0..16, the town type's special 17..29, its dwellings 30..).
    // Defers to game::BuildCost, including its reads past the tables with `constants`; nullopt as there.
    std::optional<game::ResourceCost> BuildingCost(const game::TownState& town, BuildingId id,
                                                   const game::TownConstants* constants = nullptr) const;

    // --- Out-of-range paths (today's behaviour) ---
    // akCreatureTypeTraits[id] as the original reads it unchecked (game::CreatureInfoAt): the table's row, else the
    // exe's bytes past / before the table; nullopt: unknown memory or no HeroTables.
    std::optional<game::CreatureInfo> CreatureAsRead(CreatureId id) const;
    // pH3Spell[id] read at a byte offset (game::SpellWord): the record, the next records, or the exe data around the
    // table; nullopt where the original holds a heap pointer or past the edges.
    std::optional<int32_t> SpellWord(SpellId id, int64_t offset) const;
    // m_manaCost[level] of a spell, with a level / spell past the table read as the original does (game::SpellCostAt).
    std::optional<int32_t> SpellCost(SpellId id, SecondarySkillLevel level) const;
    // g_heroSpecificAbilities[id]: the table for 0..155, then the rows 156..255 past it (ExtendSpecialtiesPastTable,
    // when loaded); nullptr past those or when not loaded.
    const game::HeroSpecialty* Specialty(HeroId id) const;
    // akHeroTraits[picture]'s portrait name (game::HeroPortraitName: 163 rows); nullptr past them.
    const char* HeroPortrait(HeroId picture, bool large) const;

private:
    template <class T, class E>
    static const T* Row(const std::vector<T>* table, E id) {
        const int32_t i = Raw(id);
        if (!table || i < 0 || size_t(i) >= table->size()) return nullptr;
        return &(*table)[size_t(i)];
    }

    const game::GameDatabase* db_ = nullptr;
    const game::HeroTables* heroTables_ = nullptr;
};

}  // namespace h3::content

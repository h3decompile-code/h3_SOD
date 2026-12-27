#include "h3/game/database.h"

namespace h3::game {

using res::TextTableResource;

ExeLayout ExeLayout::Rus() {
    ExeLayout l;
    l.creatureTable = 0x66f3d8;
    l.heroTable = 0x678df0;
    l.heroClassTable = 0x67c888;
    l.heroSpecialtyTable = 0x677440;
    l.spellTable = 0x6844c0;
    l.wallTable = 0x66c868;
    l.artifacts = {0x63a920, 0x63a96c, 0x63a978};
    l.banks = {0x66f2c0, 0x66f39c};
    for (uint32_t* v : {&l.objectTypes.idPairs, &l.objectTypes.idPairsEnd, &l.objectTypes.decor, &l.objectTypes.decorEnd,
                        &l.objectTypes.canBeRemoved, &l.objectTypes.canBeRemovedEnd, &l.objectTypes.cannotEnter,
                        &l.objectTypes.cannotEnterEnd, &l.objectTypes.exitTop, &l.objectTypes.exitTopEnd})
        *v -= 0x1020;
    l.texts.campaignTable = 0x662558;
    return l;
}

namespace {

// Trait table: GetSpreadsheet -> loader -> vEraseFromResourceManager (both on success and on a size rejection).
template <class F>
bool Traits(res::ResourceContext& ctx, const char* name, F&& load) {
    TextTableResource* t = res::LoadTextTable(ctx, name);
    if (!t) return false;
    const bool ok = load(t->table);
    ctx.cache->Release(t);
    return ok;
}

// Tables that stay in the cache on success (walls.txt, HeroSpec.txt); freed on rejection.
template <class F>
bool HeldTraits(res::ResourceContext& ctx, const char* name, TextTableResource*& held, F&& load) {
    TextTableResource* t = res::LoadTextTable(ctx, name);
    if (!t) return false;
    if (!load(t->table)) {
        ctx.cache->Release(t);
        return false;
    }
    held = t;
    return true;
}

bool Text(TextInit f, res::ResourceContext& ctx, const res::ExeImage& exe, const ExeLayout& l, GameDatabase& db) {
    return RunTextInit(f, ctx, exe, l.texts, db.texts);
}

}  // namespace

bool RunEarlySetupStep(EarlySetupStep step, res::ResourceContext& ctx, const res::ExeImage& exe, const ExeLayout& l,
                       GameDatabase& db, bool* threw) {
    using S = EarlySetupStep;
    if (threw) *threw = false;
    switch (step) {
    case S::GeneralText: return Text(TextInit::General, ctx, exe, l, db);
    case S::CustomCampaignText: return Text(TextInit::CustomCampaign, ctx, exe, l, db);
    case S::SeerHutText: return Text(TextInit::SeerHut, ctx, exe, l, db);
    case S::MineEventText: return Text(TextInit::MineEvent, ctx, exe, l, db);
    case S::AdventureEventText:
    case S::AdventureEventText2: return Text(TextInit::AdventureEvent, ctx, exe, l, db);
    case S::ArtifactEventText:
    case S::ArtifactEventText2: return Text(TextInit::ArtifactEvent, ctx, exe, l, db);
    case S::RandomSignText:
    case S::RandomSignText2: return Text(TextInit::RandomSign, ctx, exe, l, db);
    case S::RandomTavernText:
    case S::RandomTavernText2: return Text(TextInit::RandomTavern, ctx, exe, l, db);
    case S::CampaignRegionNames: return Text(TextInit::CampaignRegionNames, ctx, exe, l, db);
    case S::HighScoreDefaults: return Text(TextInit::HighScoreDefaults, ctx, exe, l, db);
    case S::TerrainNames: return Text(TextInit::TerrainNames, ctx, exe, l, db);
    case S::AdvObjNames: return Text(TextInit::AdvObjNames, ctx, exe, l, db);
    case S::ResourceNames: return Text(TextInit::ResourceNames, ctx, exe, l, db);
    case S::MineNames: return Text(TextInit::MineNames, ctx, exe, l, db);
    case S::PlayerColors: return Text(TextInit::PlayerColors, ctx, exe, l, db);
    case S::PrimaryStatNames: return Text(TextInit::PrimaryStatNames, ctx, exe, l, db);
    case S::SecondarySkillLevelNames: return Text(TextInit::SecondarySkillLevelNames, ctx, exe, l, db);
    case S::CreatureBanks:
        return Traits(ctx, "crbanks.txt", [&](const res::TextTable& t) { return LoadCreatureBankTable(exe, l.banks, t, db.creatureBanks); });
    case S::CreatureGeneratorNames: return Text(TextInit::CreatureGeneratorNames, ctx, exe, l, db);
    case S::Creatures:
        return Traits(ctx, "crtraits.txt", [&](const res::TextTable& t) { return LoadCreatureTable(exe, l.creatureTable, t, db.creatures); });
    case S::ObjectTypes: {
        // InitializeAdvObjectTypeTraitsTable: GetText (ref++), read, release; the original does not check the result
        // (without the file it throws TRuntimeError).
        res::TextFileResource* names = res::LoadTextFileCached(ctx, "objnames.txt");
        if (!names) {  // InitializeAdvObjectTypeTraitsTable GOG 0x41b500 throws TRuntimeError (nothing catches it)
            if (threw) *threw = true;
            return false;
        }
        LoadObjectTypeTable(exe, l.objectTypes, &names->text, db.objectTypes);
        ctx.cache->Release(names);
        return true;
    }
    case S::Artifacts:
        // Inlined here: InitializeArtifactTraitsTable GOG 0x44cd50 (artraits.txt, then artslots.txt).
        if (!Traits(ctx, "artraits.txt", [&](const res::TextTable& t) { return LoadArtifactTraits(exe, l.artifacts, t, db.artifacts); }))
            return false;
        return Traits(ctx, "artslots.txt", [&](const res::TextTable& t) { return LoadArtifactSlots(t, db.artifactSlots); });
    case S::Spells:
        // Inlined here: InitializeSpellTraitsTable GOG 0x59e090.
        return Traits(ctx, "sptraits.txt", [&](const res::TextTable& t) {
            if (!LoadSpellTable(exe, l.spellTable, t, db.spells)) return false;
            // Not part of the original's step: the name pointers a spell 81..255 reads past akSpellTraits (QR1-T2).
            constexpr uint32_t kSpellRowSize = 0x88, kSpellNameField = 0x10;
            constexpr int kSacrificeLastIndexRow = 88;  // the row's name dword is g_sacrificeLastIndex (run time)
            db.spellNamesPast.clear();
            for (int i = int(db.spells.size()); i < kSpellRowsWithPast; ++i)
                db.spellNamesPast.push_back(i == kSacrificeLastIndexRow
                                                ? PortraitRef{}
                                                : StaticNameAt(exe, l.spellTable + uint32_t(i) * kSpellRowSize +
                                                                        kSpellNameField));
            return true;
        });
    case S::Heroes:
        // Inlined here: InitializeHeroTraitsTable GOG 0x4e67a0.
        if (!LoadHeroPortraits(exe, l.heroTable, db.heroPortraits)) return false;
        return Traits(ctx, "hotraits.txt", [&](const res::TextTable& t) { return LoadHeroTable(exe, l.heroTable, t, db.heroes); });
    case S::HeroClasses:
        // Inlined here: InitializeHeroClassTraitsTable GOG 0x4e6920.
        return Traits(ctx, "hctraits.txt", [&](const res::TextTable& t) {
            if (!LoadHeroClassTable(exe, l.heroClassTable, t, db.heroClasses)) return false;
            // Not part of the original's step: the portrait rows a picture 163..255 reads past akHeroTraits.
            ExtendPortraitsPastTable(exe, l.heroTable, l.heroClassTable, db.heroClasses, db.heroPortraitsPast);
            return true;
        });
    case S::Ballistics:
        // Inlined here: initializeBallisticsTable GOG 0x4d7240 (ballist.txt, then movement.txt).
        if (!Traits(ctx, "ballist.txt", [&](const res::TextTable& t) { return LoadBallisticsTable(t, db.ballistics); })) return false;
        return Traits(ctx, "movement.txt", [&](const res::TextTable& t) { return LoadMovementTable(t, db.movement); });
    case S::SecondarySkills:
        // Inlined here: InitializeSSkillTraitsTable GOG 0x4e6b10.
        return Traits(ctx, "sstraits.txt", [&](const res::TextTable& t) { return LoadSecondarySkillTable(t, db.secondarySkills); });
    case S::BuildingCosts:
        // Inlined here: town::initializeBuildingCostsTables GOG 0x5c14c0.
        return Traits(ctx, "building.txt", [&](const res::TextTable& t) { return LoadBuildingCosts(t, db.buildingCosts); });
    case S::VCDescriptions: return Text(TextInit::VCDescriptions, ctx, exe, l, db);
    case S::LCDescriptions: return Text(TextInit::LCDescriptions, ctx, exe, l, db);
    case S::TurnDuration: return Text(TextInit::TurnDuration, ctx, exe, l, db);
    case S::ExtraInfo: return Text(TextInit::ExtraInfo, ctx, exe, l, db);
    case S::Walls:
        // Inlined here: combatManager::loadWallTraitsTable GOG 0x462990.
        return HeldTraits(ctx, "walls.txt", db.wallsTxt, [&](const res::TextTable& t) { return LoadWallTable(exe, l.wallTable, t, db.walls); });
    case S::HelpText: return Text(TextInit::Help, ctx, exe, l, db);
    case S::CreatureAnimations:
        // Inlined here: initializeCreatureAnimationTraitsTable GOG 0x50c810.
        return Traits(ctx, "cranim.txt", [&](const res::TextTable& t) { return LoadCreatureAnimationTable(t, db.creatureAnimations); });
    case S::NeutralBuildingText: return Text(TextInit::NeutralBuildings, ctx, exe, l, db);
    case S::SpecialBuildingText: return Text(TextInit::SpecialBuildings, ctx, exe, l, db);
    case S::DwellingText: return Text(TextInit::Dwellings, ctx, exe, l, db);
    case S::TownNameText: return Text(TextInit::TownNames, ctx, exe, l, db);
    case S::HeroSpecialties:
        // Inlined here: initializeHeroSpecificAbilitiesTable GOG 0x4d71a0.
        return HeldTraits(ctx, "HeroSpec.txt", db.heroSpecTxt,
                          [&](const res::TextTable& t) {
                              if (!LoadHeroSpecialtyTable(exe, l.heroSpecialtyTable, t, db.heroSpecialties)) return false;
                              // Not part of the original's step: the rows a hero id 156..255 reads past the table.
                              ExtendSpecialtiesPastTable(exe, l.heroSpecialtyTable, l.heroTable, db.heroes, db.heroSpecialties);
                              return true;
                          });
    case S::HeroBioText: return Text(TextInit::HeroBios, ctx, exe, l, db);
    case S::CastleText: return Text(TextInit::Castle, ctx, exe, l, db);
    case S::TavernText: return Text(TextInit::Tavern, ctx, exe, l, db);
    case S::HallText: return Text(TextInit::Hall, ctx, exe, l, db);
    case S::TownText: return Text(TextInit::Town, ctx, exe, l, db);
    case S::OverviewText: return Text(TextInit::Overview, ctx, exe, l, db);
    case S::HeroText: return Text(TextInit::Hero, ctx, exe, l, db);
    case S::CampaignDialogText: return Text(TextInit::CampaignDialog, ctx, exe, l, db);
    case S::CreditsText: return Text(TextInit::Credits, ctx, exe, l, db);
    case S::TentColorText: return Text(TextInit::TentColors, ctx, exe, l, db);
    case S::WinSetupText: return Text(TextInit::WinSetup, ctx, exe, l, db);
    case S::ArrayText: return Text(TextInit::ArrayText, ctx, exe, l, db);
    case S::CampaignMusic: return Text(TextInit::CampaignMusic, ctx, exe, l, db);
    }
    return false;
}

bool LoadEarlySetupData(res::ResourceContext& ctx, const res::ExeImage& exe, const ExeLayout& layout, GameDatabase& db,
                        bool mapTraits, EarlySetupStep* failed, bool* threw) {
    if (threw) *threw = false;
    for (int s = int(EarlySetupStep::GeneralText); s <= int(EarlySetupStep::Last); ++s)
        if (!RunEarlySetupStep(EarlySetupStep(s), ctx, exe, layout, db, threw)) {
            if (failed) *failed = EarlySetupStep(s);
            return false;
        }
    if (mapTraits) RunTextInit(TextInit::CampaignMapTraits, ctx, exe, layout.texts, db.texts);  // result is not checked
    return true;
}

const char* HeroPortraitName(const GameDatabase& db, int32_t picture, bool large) {
    if (picture < 0 || size_t(picture) >= db.heroPortraits.size()) return nullptr;
    const HeroPortrait& p = db.heroPortraits[size_t(picture)];
    return large ? p.large.c_str() : p.small.c_str();
}

PortraitRef SpellNameAt(const GameDatabase& db, int32_t spell) {
    if (spell >= 0 && size_t(spell) < db.spells.size()) return {PortraitKind::Name, db.spells[size_t(spell)].name};
    const int64_t past = int64_t(spell) - int64_t(db.spells.size());
    if (past < 0 || uint64_t(past) >= db.spellNamesPast.size()) return {};
    return db.spellNamesPast[size_t(past)];
}

PortraitRef HeroPortraitAt(const GameDatabase& db, int32_t picture, bool large) {
    if (picture >= 0 && size_t(picture) < db.heroPortraits.size()) {
        const HeroPortrait& p = db.heroPortraits[size_t(picture)];
        return {PortraitKind::Name, large ? p.large : p.small};
    }
    const int32_t past = picture - kHeroPortraitCount;
    if (past < 0 || size_t(past) >= db.heroPortraitsPast.size()) return {};
    const HeroPortraitPast& p = db.heroPortraitsPast[size_t(past)];
    return large ? p.large : p.small;
}

}  // namespace h3::game

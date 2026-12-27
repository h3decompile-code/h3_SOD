#include "h3/town/transformer.h"

#include <cstring>

#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/res/exe_image.h"

namespace h3::town {

namespace {

using C = content::CreatureId;
constexpr int32_t kSkeleton = content::Raw(C::Skeleton), kBoneDragon = content::Raw(C::BoneDragon);
constexpr int kGreenDragon = content::Raw(C::GreenDragon), kGoldDragon = content::Raw(C::GoldDragon),
              kRedDragon = content::Raw(C::RedDragon), kBlackDragon = content::Raw(C::BlackDragon),
              kHydra = content::Raw(C::Hydra), kChaosHydra = content::Raw(C::ChaosHydra),
              kAzureDragon = content::Raw(C::AzureDragon), kCrystalDragon = content::Raw(C::CrystalDragon),
              kFaerieDragon = content::Raw(C::FaerieDragon), kRustDragon = content::Raw(C::RustDragon);

constexpr std::array<int32_t, kDeathCreatureRows> MakeDeathCreature() {
    std::array<int32_t, kDeathCreatureRows> t{};
    for (int32_t& v : t) v = kSkeleton;
    for (const int dragon : {kGreenDragon, kGoldDragon, kRedDragon, kBlackDragon, kHydra, kChaosHydra, kAzureDragon,
                             kCrystalDragon, kFaerieDragon, kRustDragon})
        t[size_t(dragon)] = kBoneDragon;
    return t;
}

// moveAllArmies(source, dest).
void MoveAll(ArmyRef source, ArmyRef dest) {
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        if (source.types[i] == -1) continue;
        const int destIndex = dest.types[i] != -1 ? -1 : i;
        game::AddStack(dest.types, dest.counts, source.types[i], source.counts[i], destIndex);
        // Inlined here: armyGroup::dismiss GOG 0x44ab60 (the source slot: type -1, count 0).
        source.types[i] = -1;
        source.counts[i] = 0;
    }
}

}  // namespace

const std::array<int32_t, kDeathCreatureRows> kDeathCreature = MakeDeathCreature();

std::optional<ArmyRef> TransformerArmy(map::NewMapGame& g, game::TownState& t, bool garrisonSelected) {
    std::optional<ArmyRef> a;
    if (t.visitingHero >= 0) {
        if (size_t(t.visitingHero) >= g.heroes.size()) return std::nullopt;
        game::HeroState& h = g.heroes[size_t(t.visitingHero)];
        a = ArmyRef{h.armyTypes, h.armyCounts};
    } else {
        a = TownArmy(g, t);
    }
    if (garrisonSelected) a = TownArmy(g, t);
    return a;
}

void TransformerClick(Transformer& t, int32_t side, int32_t slot, bool rightClick) {
    // ui only: TQuickTownWindow::quickWindowWait GOG 0x530d30 - the right click's creature window, the skeleton
    // window's (ui::screens::SkeletonWindow) after this returns.
    // ui only: the inlined updateButtons' armyGroup::hasCreatures GOG 0x4496a0 (the all-creatures button) is
    // ui::screens::SkeletonWindow::UpdateButtons, called by the window after this.
    const int32_t type = t.Side(side).types[slot];
    if (rightClick || (slot == t.selectedIndex && side == t.selectedGroup)) return;  // the creature's window
    if (t.selectedGroup < 0) {
        t.selectedIndex = slot;
        t.selectedGroup = side;
        return;
    }
    ArmyRef s = t.Side(side), sel = t.Side(t.selectedGroup);
    if (type == sel.types[t.selectedIndex]) {
        game::AddStack(s.types, s.counts, type, sel.counts[t.selectedIndex], slot);
        // Inlined here: armyGroup::dismiss GOG 0x44ab60 (the selected slot: type -1, count 0).
        sel.types[t.selectedIndex] = -1;
        sel.counts[t.selectedIndex] = 0;
    } else {
        const int32_t troops = s.counts[slot];
        s.types[slot] = sel.types[t.selectedIndex];
        s.counts[slot] = sel.counts[t.selectedIndex];
        sel.types[t.selectedIndex] = type;
        sel.counts[t.selectedIndex] = troops;
    }
    t.selectedGroup = -1;
    t.selectedIndex = -1;
}

void TransformerAll(Transformer& t) {
    // ui only: the inlined updateButtons' armyGroup::hasCreatures GOG 0x4496a0 is SkeletonWindow::UpdateButtons.
    MoveAll(t.Side(0), t.Side(1));
}

void TransformerExit(Transformer& t) { MoveAll(t.Side(1), t.Side(0)); }

std::optional<int32_t> DeathCreatureAt(const game::HeroTables* tables, int32_t type) {
    if (type >= 0 && type < int32_t(kDeathCreature.size())) return kDeathCreature[size_t(type)];
    if (!tables || !tables->exe || !tables->deathCreature) return std::nullopt;
    // g_deathCreature + type * 4 with the pointer arithmetic's 32-bit wrap.
    const uint8_t* at = tables->exe->AtConstant(tables->deathCreature + uint32_t(type) * 4u, 4);
    if (!at) return std::nullopt;
    int32_t v;
    std::memcpy(&v, at, 4);
    return v;
}

bool TransformerSacrifice(Transformer& t, const game::HeroTables* tables) {
    // ui only: the inlined updateButtons' armyGroup::hasCreatures GOG 0x4496a0 is SkeletonWindow::UpdateButtons.
    std::array<int32_t, game::kArmySlotCount> death{};
    for (size_t i = 0; i < t.types.size(); ++i) {
        if (t.types[i] == -1) continue;
        const std::optional<int32_t> d = DeathCreatureAt(tables, t.types[i]);
        if (!d) return false;
        death[i] = *d;
    }
    for (size_t i = 0; i < t.types.size(); ++i)
        if (t.types[i] != -1 && t.types[i] != death[i]) t.types[i] = death[i];
    return true;
}

}  // namespace h3::town

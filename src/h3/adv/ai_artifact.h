#pragma once
// The adventure AI's value of an artifact. Reference is the original English GOG exe (the ENG HD addresses are the
// same in this range; RUS not checked); ported from homm3-decomp's source (src/ai_player.cpp), confirmed by the asm
// and Diff_AiArtifactValue:
//  - initializeArtifactEffects 0x434100: the effect table g_constArtifactEffects (0x692e18, ENG 0x692e68; one
//    vector<type_artifact_effect*> per artifact) built from the stream g_aiArtifactEffectDefinitions 0x63ac7c;
//  - the effects' getValue (vtable slot 1): scouting 0x432510, combat 0x432560, might 0x4325a0, power 0x4325e0,
//    knowledge 0x432610, necromancy 0x432640, movement 0x4326e0, spellcaster 0x432720, morale 0x432780, luck
//    0x4327f0, duration 0x432860, school 0x432890, antimagic 0x432a50, antimorale 0x432b20, antiluck 0x432ba0, tome
//    0x432c20, income 0x432d20, creature growth 0x432d70, spell 0x432f90, shooter bonus 0x4330b0, Angelic Alliance
//    0x433130, Cloak of the Undead King 0x4333a0, Elixir of Life 0x433520, Statue of Legion 0x433580;
//  - aiGetValueOfArtifact(artifact, hero, equipped, exact) 0x4336c0 (fastcall: hero, equipped; the artifact by value,
//    exact), aiGetEquipValue 0x4339e0, aiGetValueOfArtifact(artifact, player) 0x433aa0, aiGetSpellValue 0x527640;
//  - hero::canReplaceArtifactInSlot 0x4e2840 (ENG 0x4e2ab0), game::getTownId 0x4bb870 (ENG 0x4bb530),
//    town::getArmy 0x5c1460, town::getCastleGrowthBonus 0x5bf570, hero::getPrimarySkillTotal 0x4e5960.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/battle_stack.h"
#include "h3/combat/morale_luck.h"
#include "h3/game/hero_state.h"
#include "h3/res/exe_image.h"

namespace h3::adv {

// The effect kinds of the definition stream (the numeric order of initializeArtifactEffects' switch).
enum ArtifactEffectKind : int32_t {
    kEffectMight, kEffectPower, kEffectKnowledge, kEffectMorale, kEffectLuck, kEffectScouting, kEffectNecromancy,
    kEffectCombat, kEffectMovement, kEffectSpellcaster, kEffectDuration, kEffectSchool, kEffectTome, kEffectAntimagic,
    kEffectAntimorale, kEffectAntiluck, kEffectIncome, kEffectCreatureGrowth, kEffectSpell, kEffectShooterBonus,
    kEffectAngelicAlliance, kEffectUndeadKingCloak, kEffectElixirOfLife, kEffectStatueOfLegion, kEffectKindCount
};

// One type_artifact_effect: its kind and the two words after the vtable (+4, +8). The bonus is `a` for most kinds;
// school (a bonus, b school), tome (a 0, b school), antimagic (a the level), income (a amount, b resource), creature
// growth (a the dwelling level, b the growth), spell (a the spell); the Cloak of the Undead King has a = 30 and the
// Angelic Alliance a = 8 (their constructors).
struct ArtifactEffect {
    int32_t kind = 0;
    int32_t a = 0, b = 0;
};
using ArtifactEffects = std::array<std::vector<ArtifactEffect>, game::kArtifactCount>;

// The refusal note (h3::refusal::NoteWhat) of a dwelling creature past the creature table: a hacked town type's row
// names it and the original reads the heap past its traits array (AI-22: a policy refusal when the image returns).
inline constexpr char kAiCreaturePastTable[] = "adv/ai_artifact: a dwelling creature past the creature table (heap)";

constexpr uint32_t kArtifactEffectDefinitionsEng = 0x63ac7c, kArtifactEffectDefinitionsRus = 0x639c5c;
constexpr size_t kArtifactEffectDefinitionCount = 637;
// initializeArtifactEffects: while the stream's word is not negative it is an artifact whose vector is cleared, then
// effects (a kind and its arguments) up to a negative word. nullopt: an artifact past the table, a kind outside the
// switch (the original pushes an uninitialized pointer), or a stream that runs out.
std::optional<ArtifactEffects> BuildArtifactEffects(const int32_t* stream, size_t count);
bool LoadArtifactEffects(const res::ExeImage& exe, uint32_t va, ArtifactEffects& out);
// type_combat_artifact::type_combat_artifact GOG 0x432540 (bonus): an effect with its bonus word (+4) set; the other
// effects' constructors run it first (the builder makes every effect through it).
ArtifactEffect CombatArtifactEffect(int32_t kind, int32_t bonus);
// aiShutDown GOG 0x434590: every artifact's effects deleted (type_artifact_effect::~type_artifact_effect GOG
// 0x432500, the empty virtual destructor) and its vector cleared.
void AiShutDown(ArtifactEffects& effects);

// The parts of a town (0x168) the valuations read besides LuckMoraleWorld's buildings.
struct AiTownPlace {
    uint8_t x = 0, y = 0, z = 0;   // +0x05..+0x07 (game::getTownId compares them with the hero's position)
    int32_t garrisonHero = -1;     // +0x0c: town::getArmy takes this hero's army when it is 0 or more
    std::array<int32_t, 7> types{-1, -1, -1, -1, -1, -1, -1};  // +0xe0: the town's own army group
    std::array<int32_t, 7> counts{};
};

// The game state the valuations read.
struct AiArtifactWorld {
    combat::CombatContext c;                       // creatures, spells, artifacts, specialties, constants
    const combat::LuckMoraleWorld* towns = nullptr;  // the players' towns and the towns' types and buildings
    std::vector<AiTownPlace> places;              // parallel to towns->towns
    const game::HeroWorld* heroWorld = nullptr;   // canEquipArtifactInEmptySlot
    std::vector<game::HeroState>* heroes = nullptr;  // game +0x21620: the heroes by id (canReplace changes them)
    struct Player {                               // game +0x20ad0 + p * 0x168
        int8_t heroCount = 0;                     // +0x01
        std::array<int32_t, 8> heroes{-1, -1, -1, -1, -1, -1, -1, -1};  // +0x08
    };
    std::array<Player, 8> players{};
    std::array<std::array<double, 7>, 8> resourceValue{};  // g_aiPlayers (0x6929b0, ENG 0x692a00; 0x98 each)
    int8_t victoryType = -1;                      // game +0x1f89c (0: acquire, 10: transport an artifact)
    int32_t victoryArtifact = -1;                 // game +0x1f8a0
    const ArtifactEffects* effects = nullptr;
    // The magic ground under a hero (hero::getSpecialTerrain, read by type_spellvalue). Empty: -1 for a hero at
    // (-1, -1, -1), not reproduced for any other position.
    std::function<std::optional<int32_t>(const game::HeroState&)> magicTerrain;
    // The whole dword aiGetValueOfArtifact got as `equipped` (EDX: DL the flag, the upper bytes the caller's stale
    // register), which the Cloak of the Undead King takes as its creature for a Necromancy byte past 0..3 (0x433455).
    // Known only for aiGetEquipValue's first call after a slot loop that left EDX small (AiEquipValue sets it for that
    // call); nullopt: unknown (refused there). BT-Q8-6, QR-Q8-2.
    mutable std::optional<int32_t> equippedDword;
    // OORR-Q7-10: a byte of playerData p for a player outside 0..7 (an ownerless hero of a hacked save: m_players[owner]
    // unchecked), as map::OverlaidPlayer reads it over the game object. Unset or nullopt: refused.
    std::function<std::optional<uint8_t>(int32_t player, uint32_t off)> overlaidPlayerByte;
};

// armyGroup::getAIValue of a hero's army: the sum of AI value * count of the slots with a creature (wrapping).
// nullopt: a type past the creatures.
std::optional<int32_t> HeroArmyAiValue(const game::HeroState& h, const combat::CombatContext& c);

// aiGetSpellValue GOG 0x527640 (hero, spell): 0 without power to cast; the raw spell value, and for a damage spell (flags 0x38000)
// what it adds over the best damage spell of those classes (1 when that is at least as good). nullopt: not
// reproduced.
std::optional<int32_t> AiSpellValue(const game::HeroState& h, int32_t spell, const AiArtifactWorld& w);

// One effect's getValue(hero, equipped, exact). nullopt: not reproduced (an owner or town outside the tables, a
// missing town or hero, a creature town past the alignments' bitset, the Cloak with Necromancy past expert).
std::optional<int32_t> ArtifactEffectValue(const ArtifactEffect& e, const game::HeroState& h, bool equipped,
                                           bool exact, const AiArtifactWorld& w);

// aiGetValueOfArtifact GOG 0x4336c0 (artifact, hero, equipped, exact): none 0; a spell scroll the spell's value (0 when
// known, or available and not equipped); the Grail and the catapult only the generic part; the ballista, ammo cart and
// first aid tent by the army; otherwise 5000000 when the map's victory needs this artifact, plus every effect of it and
// of its parts if it is a combination. nullopt: an artifact or scroll spell past the tables, a division by zero, or the
// effects' refusals.
std::optional<int32_t> AiValueOfArtifact(const game::HeroArtifact& a, const game::HeroState& h, bool equipped,
                                         bool exact, const AiArtifactWorld& w);

// hero::canReplaceArtifactInSlot(artifact, slot): the slot allowed by the artifact's position; an empty slot as
// canEquipArtifactInEmptySlot; else the worn artifact is taken off (removeArtifact), the test made, and it is put back
// (equipArtifact: the hero's spells and blocked slots are rebuilt as those functions do). nullopt: an artifact id past
// the table in the slot.
std::optional<bool> CanReplaceArtifactInSlot(game::HeroState& h, int32_t artifact, int32_t slot,
                                             const game::HeroTables& t, const game::HeroWorld& hw);

// aiGetEquipValue GOG 0x4339e0 (artifact, hero, exact): the artifact's value (at least 0); when no slot takes it, less
// the value of the artifact worn in the last slot it could replace (equipped), at least 0.
std::optional<int32_t> AiEquipValue(const game::HeroArtifact& a, game::HeroState& h, bool exact, const AiArtifactWorld& w);

// aiGetValueOfArtifact GOG 0x433aa0 (artifact, player): none 0; else the best equip value among the player's heroes, at
// least 10. nullopt: a player outside 0..7, a hero id -1 (a null hero) or past the heroes, or the values' refusals.
std::optional<int32_t> AiValueOfArtifactForPlayer(const game::HeroArtifact& a, int32_t player, AiArtifactWorld& w);

}  // namespace h3::adv

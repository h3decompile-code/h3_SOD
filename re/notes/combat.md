# Combat: the battle stack and the damage of an attack

Port: `src/h3/combat/battle_stack.*` (the stack record and its setup), `src/h3/combat/damage.*` (damage); tests:
`tests/difftest/diff_combat_damage.cpp`. Addresses are ENG (RUS in parentheses); the code of both builds is identical
for every function here. Original names are homm3-decomp's (`army` = H3API `H3CombatCreature`, `combatManager` =
`H3CombatManager`).

## The stack record (army, 0x548)

The combat manager (`[0x699420]` (`[0x698448]`), 0x140ec bytes) holds `army[2][21]` at +0x54cc. Fields the ported
functions touch (the full table with every offset is `StackFields()`):

| Offset | Field |
|---|---|
| +0x08 | state: 4 after `initialize`, 6 in `doAttack` |
| +0x10, +0x14 | target side/index (`rangeAttack`), -1 |
| +0x34, +0x38, +0x44 | type, hex 0..186, orientation (1 - side; the second hex of a double-wide stack is pos ± 1) |
| +0x4c..+0x60 | count, previous count, forever dead, health lost of the top creature, slot, count at start |
| +0x64, +0x6c | speed and hit points after the bonuses (kept for the spells that undo themselves) |
| +0x70 | isLucky: set by the luck roll of the current strike, cleared after it |
| +0x74 | the creature record (`H3CreatureInformation`, 0x74) with the hero's and native terrain bonuses |
| +0xe8..+0xea | apply fire shield, has losses, dead (count reached 0) |
| +0xf4, +0xf8 | real side (0 attacker), index in the side |
| +0xfc | `GameTime::get` (timeGetTime) at `initClean` |
| +0x164..+0x18f | resource handles (def, shooting def, 8 sounds) |
| +0x194, +0x198, +0x2dc | active spell count, duration[81], level[81] |
| +0x420 | VC6 `deque<int>`: the active spells in casting order (blocks of 1024 ints; iterators {first, last, next, map}) |
| +0x454 | retaliations left |
| +0x458..+0x4d4 | spell effect values: bless/curse damage, bloodlust, precision, weakness, stone skin, prayer, mirth, sorrow, fortune, misfortune, slayer type, hexes traveled (jousting), counterstrike, floats frenzy, blind, fire shield, hit point factor (1.0), protections air/fire/water/earth, shield, air shield, ... |
| +0x4c0, +0x4c1 | blinded / paralyzed: set by `doAttack(int)` only while the stack retaliates |
| +0x4d8 | on native terrain |
| +0x4e8, +0x4ec | morale, luck |
| +0x4f4..+0x533 | four `vector<army*>`: aura and binding links (`StackLinks` in battle.h) |

Spell durations the damage code tests: 27 shield, 28 air shield, 29 fire shield, 30..33 protection from
air/fire/water/earth, 41 bless, 42 curse, 43 bloodlust, 44 precision, 49 mirth, 50 sorrow, 51 fortune, 52 misfortune,
55 slayer, 56 frenzy, 58 counterstrike, 60 hypnotize (the controlling side flips: `getControllingSide`, the hero used
for every bonus is the controlling side's), 61 forgetfulness, 62 blind, 70 stone gaze (petrified), 74 paralyze.

## Setup

- `army::army` 0x43cf70 (0x43d7f0): position 0, target -1/-1, +0x0c = 1, retaliations 1, empty containers; nothing
  else (a new stack keeps what the memory held).
- `army::initialize(type, count, hero, side, index, pos)` 0x43d450 (0x43dcd0) after `initClean` 0x43d2e0: spells and
  links cleared, the creature record copied (town -1 for the four Conflux elementals 0x70..0x73 on RoE maps), the hero's
  bonuses (`hero::applyCreatureStatBonuses` 0x4e6390 (0x4e6070)), native terrain (`[0x6436a8 + 4·town]`, town -1 reads
  -1; not with special terrain 2): +1 attack, defense, speed (not siege weapons).
- `hero::applyCreatureStatBonuses`: attack/defense + primary skills clamped 0..99; Vial of Dragon Blood (127) +5/+5 to
  dragons; the creature specialties: type 1 (by level) attack and defense + ceil(table value · 0.05 · (hero level /
  (creature level + 1))), +1 speed; type 4 (static) attack/defense/damage bonuses, Gelu (hero 155) +1 speed; both for
  the creature or its upgrade (not the ballista's 146; Conflux elementals have no upgrade on RoE maps); type 7 dragon
  bonuses; speed (not siege weapons): Necklace of Swiftness 97 +1, Ring of the Wayfarer 69 +1, Cape of Velocity 99 +2,
  the speed specialty (type 5) +2; hit points: Ring of Vitality 94 +1, Ring of Life 95 +1, Vial of Lifeblood 96 +2,
  Elixir of Life 131 + a quarter of the table's hit points for living creatures.
- `army::init(..., slot)` 0x43d5d0 (0x43de50): the grid cells (+0x18 side, +0x19 index, +0x1a second-hex flag of
  `squares[i]`, 0x70 each from +0x1c4; the second hex is written without a range check), `addAura` (unicorns; not
  ported), slot, retaliations 1 (Griffin 2, Royal Griffin 5000, + counterstrike, siege weapons 0).
- `army::setLuck` 0x43dc40: special terrain 2 or the Hourglass of the Evil Hour (85) on either hero: 0; else the army
  group's luck + fortune - misfortune, +2 for Stronghold/Fortress/Conflux creatures on clover fields (5; neutral
  creatures get nothing), Halflings (138) at least 1. `army::setMorale` 0x43dd20: 0 with special terrain 2 or no-morale
  creatures; else the group's morale + mirth - sorrow, holy ground (3) / evil fog (4) +1 / -1 by town alignment
  (0..2 good, 3..5 evil), Minotaurs (78, 79) at least 1, Spirit of Oppression (84) on either hero caps it at 0.

## One strike

`army::doAttack(army*, dir)` 0x441330 and `army::rangeAttack(army*)` 0x43f620 (also `doMultiHeadAttack` 0x440030, the
Lich cloud and Magog fireball loops in `rangeAttack`):

1. Luck: isLucky = 0; with a hero on the controlling side and luck > 0: `random(1, 24) <= min(luck, 3)` sets it (hint
   `genrltxt` 0xb8/4, sound `goodluck.82m`, animation 0x12 unless hidden). There is no bad luck.
2. `computeBaseDamage(false)` 0x442e80: n = count (forgetfulness: shooters use max(count/2, 1)); the ballista (146)
   multiplies min by min(max(attack, 0), 99) + 1 and max by attack + 1 (100 above 99). Bless: (bonus + max) · n; curse:
   max(min - malus, 1) · n; else n ≤ 10: the sum of n rolls `random(min, max)`, n > 10: 10 rolls, sum · n / 10.
   With `true` (the hint): (min + max) · n / 2.
3. `adjustDamage(target, base, shooting, simulate, hexesTraveled, &fireShield)` 0x443c60:
   - `computeAttackerDamageBonuses` 0x443560 = `computeAttackerBonus` 0x443040 (hint unless simulating), then not
     simulating: Dread Knight (67) 20% (`random(1, 100) <= 20`) and the ballista with `random(1, 100) <=
     [0x63b810 + 4·Artillery]` (0, 50, 75, 100) add base once more (death blow hint, sound `Deathblo.wav`, animation 0x49).
   - `computeAttackerBonus`: jousting (Cavaliers/Champions 10, 11 except against Pikemen/Halberdiers 0, 1): base ·
     hexes · 0.05; lucky: + base; attack ≥ defense: ftol(base · min((atk - def) · 0.05, 3.0) + bonus); elementals
     against their opposites (air/storm vs earth/magma, earth/magma vs air/storm, fire/energy vs water/ice, water/ice vs
     fire/energy): + base; hate (angels/devils, genies/efreet, titans/black dragons, both ways): + base / 2 (hint).
     With a hero: ftol(Offense or Archery factor · base + bonus) + the bless specialty (all as floats).
   - Fire shield (target with spell 29 or an Efreet Sultan 53, attacker not fire immune): min(damage, target health) ·
     strength (the spell's value, the sultan 0.2) as spell 29 damage through `modifySpellDamage` 0x5a7bf0 (the
     target's controller casts: Sorcery and the fire orb; the attacker's spell vulnerabilities, protection from fire).
   - `computeAttackerDamageReduction` 0x4438b0 (a double): defense > attack: max(1 - (def - atk) · 0.025, 0.3);
     Psychic Elemental (120) against mind-immune · 0.5; Magic Elemental (121) against Magic Elementals and Black
     Dragons (83) · 0.5; shooting: the wall (`shotIsThroughWall`) · 0.5, the range (`shotIsNotOptimal`) · 0.5; a
     shooter in melee without the no-melee-penalty flag · 0.5; the retaliating stack's blind (blind value) and
     paralyze (spell 62's expert value / 100) factors, the smaller of both when both are set (unordered: the paralyze).
   - `computeDefenderDamageReduction` 0x443ab0 (inline in `adjustDamage`): shooting: air shield value, melee: shield
     value; petrified · 0.5; the controller's Armorer factor (1 - min(f, 1)).
   - damage = ftol(ftol((base + bonuses) · attacker reduction) · defender reduction), at least 1.
4. `army::damage(amount)` 0x443db0: (amount + health lost) / hit points killed (all for clones, at most the count),
   the remainder the new health lost; cancels blind, stone gaze and paralyze (`cancelIndividualSpell`: duration < 1
   nothing; else count - 1, duration 0, the first occurrence leaves the deque).

Penalties:
- `shotIsThroughWall(shooter, from, to)` 0x4670f0: not for Mages/Arch Mages (34, 35), Enchanters (136), Sharpshooters
  (137), arrow towers (149); from left of the wall column of its row (`[0x63bd00]`: 12, 29, 45, 62, 78, 96, 112, 130,
  147, 165, 182), to at or right of it; no Golden Bow (91) / Bow of the Sharpshooter (137) on the controller; then
  not `inLineOfSight`.
- `inLineOfSight(from, to)` 0x467420: true outside a siege (+0x132f4); otherwise 17·n steps of (±1, d/n)/17 in floats
  from the start's column/row; a step onto hex 96 blocks only with siegeKind 3, onto a wall column hex whose cell has
  obstacle bit 2 blocks.
- `shotIsNotOptimal(shooter, target)` 0x4671e0: no artifacts above, not a Sharpshooter or tower; the hex distance from
  the shooter's front hex to the target (to both hexes of a double-wide one) above 10. Distance: a = (y1+1)/2 -
  (y2+1)/2 - x1 + x2, b = y2/2 - y1/2 - x1 + x2: max(|a|, |b|) with equal signs, |a| + |b| otherwise.
- `getAdjustedAttack(enemy, shooting)` 0x442130: + bloodlust (melee) / precision (shooting); slayer against a king it
  can slay (KING_1 with any slayer level ≥ 0, KING_2 with ≥ 2, KING_3 with ≥ 3): + 8 + the slayer specialty
  (`[0x63eac4 + 4·level]`: 4, 3, 2, 1, 0, 0, 0); frenzy: ftol(float(defense) · multiplier + float(attack)).
- `getAdjustedDefense(attacker, defending)` 0x4422b0: 0 when defending in frenzy; Behemoth (96) / Ancient Behemoth
  (97) attackers: ftol(d - d · 0.4f / 0.8f); in the moat (`isInMoat` 0x4699a0: hexes `[0x63bce8]` 11, 28, 44, 61, 77,
  95, 111, 129, 146, 164, 181, hex 95 only with siegeKind 3; the Fortress also `[0x63bcf4]` 10, 27, ..., 180, hex 94
  only with siegeKind 3) - 3.

Hero factors: Archery `[0x63e9e8]` 0, 0.1, 0.25, 0.5 (+0.05 Bow of Elven Cherrywood 60, +0.1 Bowstring 61, +0.15
Angel Feather Arrows 62 only with Archery > 0), Offense `[0x63e9f8]` 0, 0.1, 0.2, 0.3, Armorer `[0x63ea08]` 0, 0.05,
0.1, 0.15, Sorcery `[0x63ea78]` 0, 0.05, 0.1, 0.15; the skill specialty multiplies by 1 + 0.05 · level. Every table is
indexed by the signed level byte without a check.

`hero::getHeroSpellBonus(spell, creatureLevel, base)` 0x4e6260: 0 unless the hero's specialty is the spell; Fire Wall
(13) base, Magic Arrow (15) base >> 1, Bloodlust/Precision/Weakness/Stone Skin/Prayer/Haste (43..46, 48, 53)
`[0x63eaa8 + 4·level]` (3, 3, 2, 2, 1, 1, 0), Disrupting Ray (47) 2, Fortune (51) 3 - base, Slayer (55) as above;
others ftol(ceil((hero level / (creature level + 1)) · base · 0.03)).

The damage hint (`getEstimatedDamage` 0x492f50, fastcall, the string by the hidden pointer in ECX): low/high =
min/max damage · count (bless/curse: `computeBaseDamage(true)` for both; the ballista times attack + 1), each through
`adjustDamage(simulate)`; `formatRounded` 0x4931d0: below 1000 "%d", below 10000 "%d.%dk" of (v + 50) / 100 (or
"%dk" when the tenth is 0), else "%dk" of (v + 500) / 1000 — each end relative to high; "low-high" if they differ.

`army::getAverageDamage(target, shooting, count, cap, hexes)` 0x4424a0 (the AI): adjustDamage(simulated) of
ftol(count · average), at least 1, doubled for double attackers when shooting, capped at the target's health.

## The attack procedures (hidden battles)

Port: `src/h3/combat/battle.*` (the battle state, grid queries, aura links), `spell_effects.*` (spells on stacks,
resistance), `attack.*` (the procedures), `morale_luck.*`; tests `tests/difftest/diff_combat_attack.cpp`. The model
(`Battle`): the stacks and their four `vector<army*>` as `StackLinks` (+0x4f4 binds, +0x504 bound by, +0x514 aura
targets, +0x524 aura sources), stack counts +0x54bc, the grid cells (+0x18 side, +0x19 index, +0x1a second half, +0x1c
dead list of 14: side/index/second half), the cells' screen x (rangeAttack turns by it), the adjacency table +0x13468
(6 shorts per hex: upper right, right, lower right, lower left, left, upper left; edge columns 0 and 16 only get their
inner side), mass-spell marks +0x547c [2][20], hero reactions +0x53dc..+0x53df, redraw/hero/turret flags
+0x14000..+0x1402e (one array: stack 20 of a side spills into the next), vanish marks +0x13438, +0x13460,
currentMon +0x132b8/+0x132bc, currentActiveSide +0x132c0, the selector +0x132c8, the highlighter +0x132cc/+0x132d0,
the towers' orientation/group/frame.

Grid: `getAdjacentHex(hex, dir)` moves a double-wide stack's hex to its other half first (orientation 0: dirs 3+,
1: dirs 0..2 and 6+); dir 6 = 5 or 0, 7 = 3 or 2 by orientation (1). `validAttack` maps 6/7 differently for double-wide
stacks (6 → 0 with orientation ≠ 0, else 5; 7 → 2 or 3) and starts dirs 0..5 from the left (orientation 0, dirs 3+) or
right (1, dirs 0..2) neighbour; modes 0 (the stack's target), 1 (an enemy), 2 (any stack). `getAttackMask`: bits of
invalid directions (single-hex stacks also 6, 7). `isEnemy`: berserk on either side, else controlling side vs the
other's real side. `canShoot(except)`: ballista/towers always; shooters with shots unless an enemy other than `except`
is adjacent to either half (ignored with the Bow of the Sharpshooter 137 on the controller) and not Forgetfulness
level ≥ 2.

One strike, `army::doAttack(target, dir)` 0x441330: the hit-this-attack flags (+0xf0) of stacks 0..19 cleared;
multi-headed attackers (flag 19) take `getAttackMask(pos, berserk ? 2 : 1, -1)` (the Cerberus 47 — double-wide in
the table — keeps only dir and its two circle neighbours: tables 0x660878/0x660898); others mark the target and, with
flag 3 (dragon breath), the stack two cells away in dir (any side, once). The luck roll; the hits (`computeBaseDamage`
→ `adjustDamage` → `army::damage`, isLucky cleared after each); +0x00 = 1, +0x02 = 12 (the animation, always 12 when
hidden); `checkSpecialAttack`; `powEffect`; `doPostAttack`; `doFireShield` with the first target's fire shield (the
multi-head sum). Returns "no retaliation": the special attack disabled the target (blind, stone, paralyze) or the
target is blind with a blind effect of 0 (an unordered compare counts as 0).

`army::doAttack(dir)` 0x4419d0: state 6; the stack on the cell turns to face the attacker when `getAttackDirection`
says it must (`army::turn`: a double-wide stack moves to its other half, the cells' +0x1a follow); blind/paralyze
flags set for the strike; the strike; hexes traveled 0; retaliation (alive, attacker without flag 16, not petrified,
retaliations > 0, not disabled; currentActiveSide flipped around it; one retaliation less); the flags cleared; the
second strike (flag 15, alive, not a shooter, not blind/stone/paralyzed, count > 0); the target turns back (unless
gone); berserk cancelled, +0x10 = -1.

`checkSpecialAttack` 0x440220 (`Range(1, 100)` ≤ chance, alive target, then `spellCastWorks(spell, controlling
side, target)` and the spell stored at the target's +0xec): dendroids 22/23 bind (links, spell 72, no roll); unicorns
24/25 blind 20% (returns 1); zombies 59 disease 20% (living); black/dread knights 66/67 and mummies 141 curse 25%;
ghost dragons 69 aging 20% (living); medusas 76/77 and basilisks 106/107 stone 20% (1); scorpicores 81 paralyze 20% (1);
wyvern monarchs 109 poison 30% (living); rust dragons 135 acid 80 (count and defense > 0, no roll).

`doPostAttack` 0x4408e0: vampire lords 63 drain min(damage, target health, own losses) (count back by whole creatures);
mighty gorgons 103 roll 10% per creature, min(rolls, target count, (count + 9) / 10) killed outright (hp · k - top
health lost); thunderbirds 93 20% + resistance: count · 10 as lightning 17 through `modifySpellDamage`; dragon flies
104/105 dispel beneficial spells (78) and serpent flies weakness (45, advanced) unless weakened, each with the
resistance check; rust dragons 135 20%: `Range(min, max)` · count / 2 acid damage.

`powEffect` 0x468570 in a hidden battle: every stack with a spell to apply and count > 0 casts it
(`castSpell(spell, position, creature, -1, basic, 3)`), +0xec = -1; vanish marks cleared; dead stacks (+0xea)
`processDeath` (siege weapons also lose their artifact: `destroySiegeWeaponArtifact`); `makeCreaturesVanish`; then
every stack's +0x20, +0xe9, state 4, +0x00, previous count -1.

`processDeath` 0x443e40: aura and binding links dropped (a stack no longer bound loses 72), hero reaction
(`Range(1, 100)` < 60 → +0x53dc + side, else < 80 → +0x53df - side; not when hypnotized), all spells cancelled, flag
21, +0xea = 0; summoned (flags 22, 28) → vanish marks; others → the cells' dead lists (at most 14) and off the grid,
the highlighter off; clones: the original forgets it, its own clone dies (count 0) the same way.

`castSpell` as creatures cast (type 1): selector and highlighter off, magic plains → expert, the single target on the
hex (`SingleTarget`: flag 0x10, 0x40 below expert, 0x20 below advanced; otherwise the mass path, not ported), no
resistance roll; `setSpellInfluence` without a hero, Dispel beneficial cancels spells 10..80 with type > 0, acid -3
defense (≥ 0); then every stack's +0xe9, state 4, +0x00, previous count -1.

`setSpellInfluence` 0x444610: duration 255 for 47, 59, 72, frenzy 1 on the acting stack else 2; an active spell keeps
max duration/level; else count + 1, `effect[level]` with the hero's specialty (bloodlust, precision, weakness,
stone skin, prayer, fortune, haste); percents as float(v / 100.0); poison: factor - 0.1f, at least 0.5; hit points =
ftol(float(base) · factor (· 0.5 while aging) + 0.95f), top health lost ≤ hp - 1; haste/slow walk time =
ftol(+0x68 · 0.65 / 1.5). `cancelIndividualSpell` 0x444230 undoes weakness, stone skin, prayer, haste, slow, hypnotize
(aura links rebuilt), binding, disease, aging.

Resistance: `spellCastWorks` = `Range(1, 100)` ≤ ftol(`spellCastWorkChance` · 100); the chance: cursed ground (levels
2+), the Orb of Inhibition (83, levels 3+), anti-magic, gone/dead targets, then `getSpellWorkChance` (immunities by
spell and creature, protection artifacts, dwarves 0.8/0.6, minus the owner's resistance) × 0.8 with a unicorn aura.

Shots, `rangeAttack(target)` 0x43f620: the luck roll, one shot used (not with an ammo cart (5) on the real side's
hero); Magog 45: every stack on the destination and its 6 neighbours once (marks +0x547c); liches 64/65: the
destination and its living neighbours; otherwise the target; `powEffect` (splash: only with damage). `rangeAttack()`
0x43fe80: +0x10c = 0; towers → `keepAttack`; others turn by the cells' x, shoot, again with flag 15, the ballista a third
time with Artillery ≥ 2, turn back, lose berserk. `keepAttack` 0x4656b0: the acting tower (251/254/255) hits
army[0][index] for ftol(Σ `Range(2, 4)` per creature **/** the shooting defender reduction), at least 1; blind, stone,
paralyze cancelled; `powEffect`; tower orientation 0, group 2, frame 0.

Luck and morale: `armyGroup::getLuck` (hero luck bonus; devils 54/55 in the enemy group -1; a Rampart with building 21
+2; Hourglass 85 → 0), `armyGroup::getMorale` (hero morale bonus + 2 - alignments, the towns 0, 1, 2, 6, 7 count as
one when asked; undead -1, angels +1, enemy bone/ghost dragons -1, building 5 +1, a Castle with building 22 +2), the
hero bonuses (skill tables 0x63e998/0x63e9a8 with the specialty, artifacts 108 +3 and 45..51 +1, an owned Rampart /
Castle with building 26 +2, +500 with hero flags 22/23), clamped -3..3 on request.

UI-only parts (not ported, no effect on the state in a hidden battle): hints, sounds, animations, `animateMissile`,
`setupAnimation`, `damageMessage`, `RefreshCreatures` (clamps the update rectangle), `Refresh`, `GameTime::delay`,
the update rectangle `resetLimitCreature` copies from the screen globals. HD Mod hooks `castSpell`'s entry (HD.TE,
SoD_SP) and the visible paths of `powEffect`/`makeCreaturesVanish`; not ported.

## The battle loop's bookkeeping

Port: `src/h3/combat/turn.*`; test `Diff_CombatAttack_Turn` (8000 random battles with random loop flags, both
builds). Stack flags (army +0x84): 24 good morale (moves again), 25 waiting, 26 done this round, 27 defending.

`GetStackSpeed` 0x4489f0: the speed (+0xc4); slowed (spell 54): a siege weapon 0, else ftol(float(speed) · slow
effect +0x4c8), at least 1. `actsBefore(a, c)` 0x464b30: bit 24 decides first (the stack with it); then the arrow tower
(149), then the catapult (145) first; then the faster stack (the slower one while +0x13de4, the wait phase, is set);
equal speeds on different sides: a unless its side is currentMonSide; on one side the lower index.

`isWinner(side)` 0x465490: none of the side's stacks 0..19 present (type −1, flags 22, 6, 21) → false; the enemy's
+0x132b2 or +0x132b0 set → true; else true when none of the enemy's stacks is present (type −1, flags 21, 6 — summoned
stacks count for the enemy).

Morale (`checkApplyGoodMorale` 0x464500, `checkApplyBadMorale` 0x464720) with the morale +0x4e8 clamped to −3..3:
good — not in the tactics phase (+0x13d68), not defending, not already moved again, count ≠ 0, `Range(1, 24)` ≤ morale:
bit 24 set, 26 cleared; bad — `Range(1, 12)` ≤ −morale, then a computer side (+0x54a4 clear) is spared when
`Range(1, 4)` is 1, else bit 26. `applyAzureDragonFear` 0x464920: not for flag 17 or azure dragons (132); the counts of
the enemy's (of the controlling side) azure dragons over stackCount; `rand() % 10` of 0 → bit 26.

`army::newTurn` 0x446b50 (once, +0x4f0): defending ends (defense −= +0x4dc, bit 27 cleared); outside the tactics phase
wights, wraiths (60, 61), trolls (144) and living creatures (the creature table's flag 4) whose real side's hero
wears the Elixir of Life (131) regain min(lost health, 50); frenzy (56) runs down, its last round cancels it.
`army::resetRound` 0x446e40 (count > 0): bits 24..26 and +0x4f0 cleared; retaliations 1 (griffins 2, royal griffins
5000) + counterstrike (+0x494 while spell 58), 0 for siege weapons; outside the tactics phase every spell but frenzy
runs down (1 → cancelled), the clone lifetime +0x2c (> 0) too, poison takes a step (as setSpellInfluence: factor
−0.1 down to 0.5, hit points recomputed) — lost hit points set +0x20 and +0xe9 and run powEffect(0x43, 1) — and a
lifetime of 0 means processDeath. UI-only: sounds, hints, animations; updateGrid returns at once in a hidden battle.

## The battlefield pathfinder

Port: `src/h3/combat/combat_path.*`; test `Diff_CombatAttack_Path` (6000 searches, both builds; an open-list order
mutation is caught). The search runs on the adventure pathfinder's object (`pH3Pathfinder`): the first 187 records
(0x1e bytes) of its cell array, its open list (+0x38) and path (+0x48), and the "moat" bytes (+0x68).

`findCombatPath(stack, side, dest, tactics, maxCost, speed)` 0x4b3160: with a town (and in a hidden battle every
stack counts as the computer's) the stack avoids moat cells when the defender acts or siegeKind ≠ 3, or when its total
hit points are at most 4 × the town's table value (0x63bd18 by type) — but never above 40 ×. The squares' +0x4a/+0x4b
are cleared. Tactics: maxCost = speed = 1000; else speed −1 → GetStackSpeed, and no speed or binding (72) makes
maxCost 0. `setMoat`: zero; flyers and devils (54, 55) stop nowhere; the moat rows 0x63bce8 (+0x63bcf4 with
+0x53a9), their gate entry [5] open unless siegeKind 3 and the attacker; quicksand/landmine cells (+0x10 bit 2) whose
obstacle (+0x14 into +0x13d58, 0x18 each) is the stack's side's (+0x09) or triggered (+0x0a); the stack's hexes clear.
Cheapest first: `pushCombatPoint(hex, dir, cost, steps, maxCost)` drops costs above maxCost and records not cheaper
than the cell's, keeps at most 500 open records, inserts by binary search (cost descending, before equal costs —
the last is taken next, first-in first-out among equals) and copies the record (built on the stack: the bits outside
hex, reached, direction, steps and cost are garbage) into the cell. A popped record above maxCost is skipped; one
with 0 steps updates the closest hex to dest (`getDistance`), distance 0 ends the search. Neighbours by
`HexRelativePosition`: entering a moat cell (a double-wide stack: either half, not the cells it already holds) costs
speed − cost % speed instead of 1; `canFit` (not the edge columns, `hexIsBlocked`, empty or itself; the tail of a
double-wide stack too) and not (avoiding and moat) → pushed with 0 steps. Otherwise: unless cost (+ speed when the
current cell is moat) exceeds maxCost or (maxCost ≤ speed and the current cell or its tail is moat), an enemy (real
side ≠ side) on the hex — or on the tail's hex — gets +0x4a and its cell's cost (both halves, keeping the cheapest);
the enemy at dest ends the search with dest's record (parent = the current pos) as the path's first entry. Flyers and
devils also push the cell with steps + 1 while below their speed. The end: dest outside the field → false; a stack
without a target (+0x10 −1) needs the closest hex to be dest, one with a target needs the found enemy; the path is
built back from that hex by the opposite directions; true when not empty. `hexIsBlocked`: in a siege the gate hexes 95
and 96 are blocked only with siegeKind 3, unless the defender acts and 94 and 95 are empty (no stack, no dead); other
hexes by +0x10 bit 1. `army::findPath(dest, _, anySpeed, _)` and `army::validPath(dest, _)` (on success +0x1c = dest):
speed 99 in the tactics phase (findPath also with anySpeed), 0 when bound, the controlling side.

## Moving: the grid, the gate, obstacles

Port: `src/h3/combat/movement.*`; tests `Diff_CombatAttack_Movement` and `Diff_CombatAttack_Obstacles` (6000 cases
each, both builds).

Grid: `placeArmyInGrid(stack, hex)` 0x4683a0 writes side, index and second-hex flag −1; a double-wide stack also takes
hex + (orientation ? 1 : −1), the head flagged (orientation == 0), the tail (orientation != 0). `removeArmyFromGrid`
0x468310 sets its cells to −1. `army::walk(dir, last, animate)` 0x43edd0, hidden: turns when facing away (dir < 6 and
(orientation == 0) != (dir > 2)), +0x48 = dir, leaves its cells, takes the neighbour, state 4 (the animation globals
0x660868..0x660874 are set and reset to −1). `army::removeAura` 0x43e970: out of its sources' targets and its targets'
sources (the last entry naming it), both lists emptied.

Gate (siegeKind: 3 closed, 1 open): `shouldLowerDoor(stack, hex)` 0x466d10: the controlling defender in a siege with
the gate closed on 94, 95, 96 (or the tail there). `lowerDoor` 0x466da0, hidden: siegeKind 1 (the visible path also
clears the pathfinder's gate moat: searchArray::lowerDoor, 94 and 95). `testRaiseDoor` 0x466ec0, hidden: with a town
and the gate open, nothing alive or dead on 96 and 95 (and 94 in a Fortress) → siegeKind 3.

Obstacles: `beginObstacleTraversal` 0x46a100 clears the traversed marks (+0x14031, 187 bytes) and marks the stack's
hexes. `checkObstacleAttacks(stack, _)` 0x46a150: for its hex and (double-wide) its other hex not yet traversed: mark,
then `checkFireWall` 0x59ffe0 (bit 4: spell 13), `checkLandmine` 0x59fe50 (bit 3, not the owner's side, not triggered:
spell 11, then `removeObstacle`), `applyMoatDamage` 0x469a30 (SoD maps; `isInMoat`; the town's value of the 0x63bd18
table — the same table the pathfinder's AI moat rule reads; the second hex only when the first was not hurt by the
moat). The spells: `spellCastWorkChance(spell, ownerSide, stack, p5 = 0, p6 = 1)` (p5 = 0: a harmful spell fails on the
caster's own side except 0x3b, a beneficial one on the other side), damage `CalculateSpellDamageOnTarget(+0x0c,
spell, heroes[owner], owner of the stack)`, `ApplyPhysicalDamage`, powEffect, `checkRebirth`. Returns whether something
hit. A moat without a town reads the town's type through NULL (not reproduced). `removeObstacle(i)` 0x466710: for
each template offset (+0x04 → +0x06 count, +0x08 int8 offsets) from the anchor (+0x08; an odd anchor row shifts cells
of even rows left) the cell's +0x10 bits 0..5 and +0x14 cleared; the anchor's bit 0 and +0x14; the DEF released
(vtable slot 1) and NULL.

`checkRebirth` 0x469020: a gone phoenix (131, not a clone, charges > 0): count and lost health 0, a charge less,
startCount / 5 plus one per remaining creature with `rand() % 5 == 0`; with any, bit 26 and `ResurrectTarget(hp · n)`.
`ResurrectTarget(stack, hp, temporary)` 0x5a7870, hidden: count = (hp − 1 + living + amount) / hp, lost health the rest
(at most the starting count, then 0); a dead stack gets its aura, the grid and its corpses removed (`removeCorpse`);
it turns to orientation 1 − side; bit 21 and +0x20 cleared. `removeCorpse(square, side, index)` 0x5a7630: the entry
found moves the later ones down (side, index and second-hex arrays are one 42-byte block followed by +0x4a/+0x4b:
reading past an array reads the next), position i gets side and index 0xFF, the count drops by one — also when the
entry is missing.

Whole moves (`Diff_CombatAttack_Walk`, 6000 moves and 3000 validFlight checks, both builds). `army::walkTo(dest,
turnBack)` 0x441cc0: target cleared; `findPath(dest, speed, 0, 0)`; the aura (eraseItem 0x43e720 removes the last
entry, as removeAura) and binding dropped; steps from path[last] down to path[length − speed] (0 in the tactics
phase), +0x490 = their number, +0x30 = 1 while moving; per step: a gate hex lowers the door (after the first step
+0x3c = 2, +0x40 = 0); a moat hex or a quicksand cell (bit 2; its obstacle +0x0a = 1) for the next hex or the tail
makes that step the last and the result false; `walk`; `checkObstacleAttacks` (the army wrapper 0x441c90 skips arrow
towers); a dead stack stops (false). A living stack turns back (turnBack and a changed orientation), regains the aura,
+0x3c = 2, +0x40 = 0; +0x30 = 0; `testRaiseDoor`. (homm3-decomp's source of the GOG function ends with
`cancelSpellType`; the binaries — identical in GOG and ENG — do not.) `army::fly(hex)` 0x4b47a0, hidden: turns when the
destination column is on the other side of its facing (a double-wide stack shifts the hex by its tail offset first);
lowers the gate (+0x3c = 2, +0x40 = 0); **does not take the stack off its old cells** (removeArmyFromGrid is on the
visible path only), places it, `cancelSpellType(0)`. `army::teleport` 0x4b4c70: the same without the gate, leaving the
old cells. `flyTo`/`teleportTo` 0x4b4720/0x4b4bf0: aura and binding dropped, the move, aura back, turn back,
`checkObstacleAttacks` (not for towers), `testRaiseDoor`; return 0. `validFlight(hex, literal)` 0x4b4420: literal or no
target (+0x10/+0x14 −1): distance ≤ speed (or the tactics phase) and canFit; with a target the cells next to it
(the AI's attack cell search; not ported). `simpleMove(hex, turnBack)` 0x445670: target cleared, canFit, the selector
off and the highlighter off, beginObstacleTraversal; walkers walkTo, devils teleportTo and flyers flyTo after
validFlight (+0x1c = hex); the selector back on the stack.

## Bombarding the walls

Port: `src/h3/combat/siege.*` (read from homm3-decomp's source, confirmed by `Diff_CombatAttack_Siege` on GOG: every
hex for getTargetWallIndex, 6000 random sieges in the full run). `combatManager::s_wallTargets` (GOG 0x63be60, 8 rows of
0xc: target hex, castle wall row whose column opens, impact x/y, wall section): 255 keep tower, 29, 62, 96 (the gate),
130, 182, 183, 254. `validWallTarget(wall)`: towers 0 and 6 need fortification (+0x132f4) 3, the keep 7 needs 2, then
the section's strength (+0x13f60[section]) > 0. `damageWall(wall, damage)`: strength − damage (≥ 0); at 0 walls 1, 2, 4,
5 clear the blocked bit (2) of their row's wall column, the gate drops the drawbridge (+0x53a4 = 0), towers 0/6 and the
keep silence their archer (sections 17/16/15 level and frame 0, `armies[1][archer.armySlot]` flag 21; archers at
+0x13d78, 0x24 each, slot +0x20: 0 keep, 1 lower, 2 upper); the frame (+0x13fa8) is 0 when down, else 1.
`army::attackWall(hex)`: selector and highlighter off; the ballistics row (the catapult: its controlling hero's
Ballistics; cyclops 94: 1; cyclops kings 95: 2); its shots, re-aiming after each fall at the nearest standing target of
all eight (best distance from 50, ties kept by Range(1, 100) > 50), stopping when none stands; selector on the stack.
One shot: Range(1, 100) less the 0- and 1-level chances gives 0..2 levels; Range(1, 100) above the target's hit chance
(towers +1, keep +0, gate +2, walls +3) re-aims at the nearest standing wall of 1, 2, 5, 4; hidden: damageWall.

## Casting spells (part 1)

Port: `src/h3/combat/cast_spell.*` (from homm3-decomp's source; `Diff_CombatAttack_CastSpell` on GOG, 8000 random casts
in the full run). `combatManager::castSpell(spell, hex, caster, secondHex, level, power)` GOG 0x59fe30 by the current
side (+0x132c0); caster 0 hero, 1 creature, 2 artifact. Mastery: a hero's `getSpellLevel` (Armageddon's Blade makes
Armageddon expert; else the school level with the magic terrain); creatures and artifacts the level argument, expert
on magic plains (+0x53c0 1). A hero cast: `canCastSpells(side, 1)` (no anti-magic garrison +0x53c4; the side's hero
with the spellbook, artifact 0; no Orb of Inhibition 126 on either hero; otherwise a message dialog and nothing),
Eagle Eye (the opponent's skill, spell not in its book, skill + 1 ≥ the spell level: Range(1, 100) ≤ ftol(chance ·
100) adds the spell to the other side's `set<SpellID>` +0x545c, 0x10 each; the chance: factors 0, 0.4, 0.5, 0.6, the
Eagle Eye specialty (level · 0.05 + 1) times, Bird of Perception 63 +0.05, Stoic Watchman 64 +0.1, Emblem of
Cognizance 65 +0.15, at most 1; "in the book" is the byte at hero +0x3ea + spell), the mana cost (`getManaCost` with the opponent's army
group +0x54c4) paid (`useSpell`: max(mana − cost, 0); its hero locator update reads `g_advManager->m_status`),
+0x54b4[side] = 1. Selector and highlighter off. The target: a single-target spell at its mastery on a valid hex →
`findSpellTarget` (the stack on the hex; the resurrection spells look for corpses). A hero's power is +0x53d4[side]
(+ `getSpellDurationBonus` — Collar 76 +1, Ring 77 +2, Cape of Conjuring 78 +3, Ring of the Magi 139 +50 — for spells
with flag 4). The cast animation reads the hero's class and sex tables (even in a quick combat) and the side 1 hero
sprite +0x5408. Magic Mirror (`secondHex` ≠ −1, not Teleport or Sacrifice): the target becomes the stack at the second
hex of the other side, "redirected". Resistance (not for creatures or without a target): Range(1, 100) ≤
ftol(spellCastWorkChance(spell, side, target, redirected, 1, caster) · 100). The single-target arms: damage
(`computeSpellDamage`: effect[mastery] + power-factor · power, then modifySpellDamage; `army::damage`; +0x20 = 1 except
Ice Bolt in a quick combat; powEffect; checkRebirth), the influence spells (`setSpellInfluence` with the casting hero),
Stone, Poison/Bind/Age (no hero), Dispel (every spell but poison cancelled), Dispel helpful (spells 10..69 with
positive karma), the acid breath (defense −3, ≥ 0), Cure (`army::cure`: poison undone — factor 1, hit points
recomputed —, curse, weakness, sorrow, misfortune, slow, berserk, hypnotize, forgetfulness, blind, stone, poison,
disease, paralyze and age cancelled, the top creature healed by effect[mastery] + power · factor + the hero's spell
bonus). Mass casts (no single target): `setMassSpellInfluence` (clearEffects; every stack not hypnotized, both sides,
that its own resistance roll with redirected 0 lets through gets the spell and its +0x547c mark), mass Dispel (stacks
with a positive chance, every spell but poison; then the obstacles whose anchor cell has a magic bit — quicksand 4,
land mine 8, fire wall 0x10, force field 0x20 — are removed), mass Cure (the caster's side, not hypnotized, positive
chance). Each is followed by `showMassSpell`, whose quick-combat part clears the dead marks +0x13438 and the vanish
flag +0x13460, kills the marked stacks left with no creatures (siege weapons lose their artifact), runs
makeCreaturesVanish and checkRebirth — except mass Bloodlust, which has its own animation instead. The area spells
(`areaEffect`: Frost Ring, Fireball, Inferno, Meteor Shower) collect the cells within the radius in skewed hex
coordinates (`hexToPoint`: x = col − (row + 1)/2, y = col + row/2; distance max(|dx|,|dy|) when the signs agree, else
|dx| + |dy|; Inferno radius 2, else 1; Frost Ring spares the centre), then from the last cell back every distinct stack
that has not left the field is marked; the targets are rolled from the last back (a failure unmarks), damaged with the
side's hero as the caster whoever casts, and powEffect + checkRebirth follow when one was hit. Berserk uses radius 0, 0,
1, 2 by mastery, rolls in the collected order and ends with showMassSpell. Armageddon rolls and damages every stack,
clears +0x20 and ends like showMassSpell. Death Ripple and Destroy Undead: the casting hero (none for a creature),
showMassSpell when anything was hit, then checkRebirth again. Chain Lightning (4, 4, 5, 5 strikes, the damage halved
each time, modifySpellDamage with the side's hero): the next target is the nearest unmarked stack by the truncated
distance of `army::midX/midY` (the cell's screen point +0x00/+0x02, ±22 for a double-wide stack by its facing, minus half
the image height +0x16c), rolled with the side opposite to the candidate (its hero is the "caster"); the stacks' +0x20
become their marks; powEffect; checkRebirth in castSpell. It hides and shows the mouse pointer even in a quick combat.
Disrupting Ray: defense − effect[mastery] − the hero's spell bonus, at least 0, then setSpellInfluence. Teleport: the
aura, binding and Bind dropped, off the grid, a double-wide stack goes through `canFit(hex, 1, &hex)` (a tail cell on
the field but taken shifts the stack to the cell on the other side of the head, which must be free or the acting
stack's +0x132b8/+0x132bc), placed, position set, the aura back (the fizzle draws only with g_completeDrawEnabled).
Remove Obstacle: the cell's obstacle index; an obstacle whose dispel effect (+0x14) is −1 computes its drawing extent
(+0x13d38, drawing state outside the model) from the sprite even in a quick combat; either way it is removed.

`spellCastWorkChance`'s expertise rules (the side's hero's `getSpellLevel`): Dispel (Sphere of Permanence 92 on the
target's controller: 0; below advanced an enemy target fails; below expert it needs any spell 10..80 on the target),
Hypnotize (power · factor + effect[mastery] + the hero's bonus against hit points · count; a stack with spell 36 on it
fails), Clone (not a clone, +0x28 = −1, level + 1 ≤ effect[mastery]), Resurrection / Animate Dead (below the starting
count +0x60 and one creature's hit points ≤ the value: a creature caster — creatureSpell 1 — uses the acting stack's
count · 50, archangels · 100), Sacrifice (alive, not summoned; the first target below its starting count, the second
not undead, not empty and on the caster's controlling side). Gone stacks fail except for the three resurrection spells.

`addArmy(side, type, count, hex, attributes, fizzle)`: the first slot of 0..19 with type −1, or one holding a gone
summoned stack with no creatures (replaced: the count of stacks stays); no slot or a taken cell: null. `army::init`
(initClean clears the aura vectors, GameTime::get into +0xfc; the cells; addAura; retaliations), then the attributes.
`summonElemental`: a prototype facing the enemy tries the outer column of the side (1 / 15) and then inwards, the rows
in TPickANumber(0, 10) order (Range(0, left − 1) picks among the rows left); the side's +0x132a8 gets the type, the gate
is lowered for it, addArmy of effect[mastery] · power creatures with bit 22. `mirrorImage` (Clone): distance 1..10,
from the head and then a double-wide stack's tail, the six directions (mirrored when facing left; the cells beside the
stack along its row skipped), the first cell the stack fits gets the clone (bit 23, then bit 22), lasting the hero's
duration bonus + spell power rounds, the two linked by +0x28 / +0x24; resetLimitCreature, the redraw marks of both,
computeMaxExtent (only the extent, but it asks the obstacles' sprites); no cell: a dialog.

Resurrection targets (`findSpellTarget` → `findResurrectionTarget` for Resurrection and Sacrifice's first target,
`findAnimateDeadTarget` for Animate Dead): the stack on the hex (the side's, alive / undead, below its starting count,
`validSpellTargetArmy` positive), else on a cell without obstacle bit 1 the corpses from the last back (the side's,
alive / undead, a double-wide corpse's other cell — second 0: right, 1: left — free and not blocked, a positive
chance). The cast searches again at the target's cell with creatureSpell 0; the hit points are effect[mastery] +
power · factor + the hero's spell bonus (a creature caster has no hero: a null read), and `resurrect` is temporary
(+0x54 counts the raised creatures, capped by the starting count) for Resurrection below advanced. Sacrifice: the
stack on the second hex gives (base hit points + effect[mastery] + power) · count, takes hit points · count damage,
gets +0x20 and bit 28, powEffect, then the first target is resurrected with it.

Earthquake: effect[mastery] hits; each round counts the wall targets whose strength (+0x13f60 by the target's section)
exceeds the hits they took, rolls Range(1, count) and walks the targets with any strength — the two tests differ, so
a target already worn down can still be chosen; then damageWall of every target by its hits (0 included); the pointer
is shown even in a quick combat. Quicksand / Land Mine: 4, 4, 6, 8 cells drawn by TPickANumber(0, 186) among cells
off the edge columns with no obstacle bits 0..5, no stack and no corpse; each gets an obstacle (the shape's DEF from
the resource manager even in a quick combat; owner the caster's side; +0xa visible = the enemy's native terrain
+0x1329c; a mine's damage effect + power · factor; dispel effect 58 / 59) placed with bit 2 / 3. Force Field: the
two-hex shape (0, −16) or from advanced the three-hex one (0, −16, −34) at the target hex, visible, 2 rounds, dispel
60 / 61, bits 5 and 1. Fire Wall: 2 or from advanced 3 one-hex walls at getSpellWallHex(hex, row, side) — row 1 is
the row above shifted towards the enemy by the stagger, row 2 two rows up — stored as a byte (a negative hex wraps),
the damage, visible, 2 rounds, dispel 66, bit 4. `placeObstacle` sets the attributes and index on the shape's cells
(odd anchor rows shift even-row cells left) and bit 0 and the index on the anchor.

`canCastSpells(side, heroSpell)` also refuses creature spells on cursed ground (magic terrain 2).

## setNextArmy (`next_army.*`)

`setNextArmy(side, index)`: the acting stack (+0x132b8/+0x132bc) and the current side (its controlling side). Outside
tactics: the side's pending artifact casts (+0x54b0; Angelic Alliance 129: Prayer, expert, power 10; Armor of the
Damned 132: Slow, Curse, Weakness, Misfortune, expert, power 50; each only when `hasValidSpellTarget(spell, expert,
side, first, creatureSpell 2)` — any hex off the edge columns where `validSpellTarget` holds), then the flag cleared;
a Wraith (0x3d) drains 2 mana from the enemy hero (not in the waiting phase, mana > 0, at least 0); a Faerie Dragon
(0x86) with spell charges picks rand() % 100 over Ice Bolt 22, Lightning Bolt 22, Fireball 21, Magic Arrow 10, Frost
Ring 10, Chain Lightning 5, Meteor Shower 5, Inferno 5 (+0x4e0); Enchanters (0x88) cast when +0x132a0 of the side
exceeds 2 (and reset it): `castEnchanterSpell` weighs Haste 15, Air Shield 10, Slow 10, Stone Skin 15, Bloodlust 5,
Bless 15, Cure 10, Weakness 4 by `isCreatureSpellUsefulOnTarget` on the first stack of the side the spell aims at —
the original's loop never advances the pointer, so only that stack counts —, rand() % total, then castSpell(spell, −1,
creature, −1, expert, 3). The selector (+0x132c8) is cleared; `getControl` in a quick combat: last cell −1, last
command −99, the net control 1, next action 0, then `doSpellAI` (exits when the side cast this round, in tactics, for
a siege weapon, or when the side cannot cast — `SpellAiSkips`; otherwise the AI's spell choice, `DoSpellAi`).
The model splits it: `BeginStackTurn` is everything up to doSpellAI (`Diff_CombatAttack_SetNextArmy` compares it
with the image's setNextArmy when doSpellAI exits early), `SetNextArmy` adds `DoSpellAi` with its inputs (search,
`RetreatWorld`, path constants); the whole call is op 4 of `Diff_CombatAi_Retreat` (that test's game setup: the
pathfinder's search array, players, towns, victory condition, aiGetValueOfArtifact of the image).
`isCreatureSpellUsefulOnTarget(spell, target)`: not on it already; `validSpellTargetArmy` with creatureSpell 1; the
protections, Anti-Magic and Magic Mirror only when the enemy hero has a spellbook; Cure on lost health; Prayer on a
stack not done; Slayer against a king-1 enemy; Shield / Fire Shield against an enemy that can attack in melee; Air
Shield against one that can shoot; Precision on a shooter; Bloodlust on a non-shooter.

`combatManager::nextArmy(checkBadMorale)` GOG 0x465080 (ENG 0x464c60, RUS 0x465210), `NextArmy`: when the current
stack is the attacker's catapult the current stack becomes (1, 0) (the slot alone indexes side 0's array). Two passes
(the first skipped in the wait phase +0x13de4): the best stack by `actsBefore` among each side's stackCount stacks not
done (26), gone (21) or waiting (25), not incapacitated (spells 62, 70, 74) once started this round (+0x4f0), in
tactics with speed (+0xc4, not the slowed speed) of the placing side (depth +0x13d70 > 0 the attacker, < 0 the
defender, 0 both) and not a siege weapon, never an ammo cart. Outside the wait phase it gets newTurn; an incapacitated
stack is skipped (the search repeats; in the wait phase without +0x4f0 the original would loop forever — refused);
with checkBadMorale outside tactics and the wait phase checkApplyBadMorale(+0xf4, +0xf8) and then applyAzureDragonFear
can take its turn; otherwise setNextArmy(+0xf4, +0xf8) and true. After the first pass: wait phase 1, checkBadMorale
off, every stack's waiting bit cleared. false: no stack left (the caller runs resetRound and tries again). Tested as
op 5 of `Diff_CombatAi_Retreat` (both heroes share the owner so the retreat inputs fit either side).

## The battle loop (`battle_loop.*`, test `Diff_CombatLoop`)

`combatManager::main(msg)` GOG 0x4740d0 in a hidden battle (isQuickCombat makes isComputerAction true for every
stack): outside tactics with no action and the net control, automateFirstAidTent (the most hurt stack of the tent's
controlling side, `>=` so the later one on a tie, flags 21/6 and no lost health skipped; none: defend 3), the inlined
automateTower (fortification +0x132f4 ≥ 2; the tower at hex 0xfb, 0xfe, 0xff reads wall 13, 14, 5 — any other hex
reads an uninitialised index; a fallen wall makes the tower gone and its action 12; otherwise
chooseArrowTowerAction → chooseBallistaTarget, not ported) and automateCatapult (no fortification or no standing
target: 12; with Ballistics the drawbridge 3; walls 1, 2, 4, 5 — the weakest by random(1, count), a __fastcall —, else
the towers 3, 7, 0, 6, else the first valid target; action 9 at s_wallTargets[t].targetHex, extra −1); checkWin;
a berserk stack (spell 59) runs goBerserk (getBerserkTargets as in the AI's valuation; random(0, n − 1); a stack that
can shoot gets action 7 at the target, hitting its own side (+0xf4) sets +0x53dc[side]; otherwise berserkAttack);
with no action checkGetAIMove (isHuman of the side's player — +0xe2 of the player record — leads to dialogs; for the
computer: outside tactics aiCheckRetreat; retreating with both heroes computes g_surrenderCost GOG 0x695030 (ENG
0x695080) as getSurrenderCost does, inlined; the computer never surrenders — the prompt is the human's — so the
action is 4; else doCompAI); then processNextAction.

`processNextAction(msg, automaticTurn)` GOG 0x478d80: checkWin first; the actions: 1 the hero's spell (castSpell(extra,
grid, hero, grid2, level 0, power 3); ends the turn only when the current stack has no creatures left), 2 move
(army::moveTo = simpleMove with turnBack 1, +0x490 = 0, done, checkWin, good morale), 3 defend (not done or defending:
done; outside tactics and not a siege weapon defending with max(defence · 20 / 100, 1) in +0x4dc — the message text is
formatted even in a quick combat —, else 0; defence += +0x4dc), 4 retreat (+0x132b0[side]), 5 surrender (the gold
changes hands between the players; never chosen by the computer), 6 move then attack (processMoveThenAttack: move to
extra unless −1 or the same hex, attackHex(grid, 0); a harpy (0x48, 0x49) that moved flies back unless gone or
incapacitated; a changed facing turns back; checkWin; good morale), 7 shoot (attackHex(grid, 1), done, checkWin, good
morale and the obstacle check unless an arrow tower), 8 wait (bit 25), 9 attack the wall, 10 the creature's spell, 11
first aid (random(1, ftol(getFirstAidFactor · 25)) healed, at most the top creature's lost health), 12 nothing (done).
Defend, wait and the move-then-attack without a move clear the traversed marks +0x14031 and run
army::checkObstacleAttacks (nothing for an arrow tower). The ones that act also set +0x14030 and run
resetCyclingCreatures (a fidgeting stack — animation 1 — is redrawn; refused) and, at the end, resetCycleTimers
(inlined): the heroes' +0x53fc/+0x5400 = timeGetTime and each stack whose fidget frequency (+0x154) exceeds 51 gets
now + 2 · random(50, frequency) − frequency at +0xfc — **the RNG runs even in a quick combat**. Then nextAction 0,
checkWin, testRaiseDoor, `while (!nextArmy(true)) resetRound()` for the actions that end the turn,
updateArmyLuckAndMorale (setLuck / setMorale of every stack from its controlling side's hero; the town only for side
1).

`army::castSpell(hex)` GOG 0x448260: a charge (+0xdc) used; the archangel resurrects (the side's stack or corpse at
the hex with a positive spell-38 chance) count · 100 hit points; the master genie (castCaliphSpell) picks
random(1, count) among spells 10..69 with flag 0x800 that isCreatureSpellUsefulOnTarget holds for, cast at
advanced with power 6; the pit lord's demonic resurrection (findDemonicTarget, addArmy of demons) is not ported; the
ogre mage Bloodlust, the ice, magma, storm and energy elementals Protection from Water, Earth, Air, Fire (advanced,
power 6), the faerie dragon its chosen spell with power count · 5. `army::attackHex(hex, restoreFacing)`: the target
from the cell, the selector and highlighter off, canShoot → rangeAttack, else the direction from getAttackDirection,
a turn when needed (restoreFacing then turns back unless the stack is gone), doAttack(dir); the selector on the stack;
checkRebirth.

`combatManager::resetRound` GOG 0x475ed0: the round count +0x13d6c up; in tactics, unless a stack acted this round
before the third round, the placement ends (+0x13d68 0, current stack (1, 0), count 0) and resetRound runs again;
otherwise the highlighter off (with the redraw), +0x14030, the wait phase, the vanish marks +0x13438, +0x13460 and
+0x132e4 cleared, per side +0x53dc/+0x53de/+0x53e0/+0x53e2 and the side's spell flag +0x54b4 cleared, +0x132a0 up,
army::resetRound of slots 0..19 with a type; makeCreaturesVanish when marked; the obstacles' durations run down
(removeObstacle at 0; the dispel effect is UI); the selector +0x132c8 cleared. `checkWin` runs autoResolveCombat
(aiAutoCombat) after round 30 in a quick combat; `combatIsOver`: a side surrendered (+0x132b2) or retreated
(+0x132b0), or none of its slots 0..19 holds a stack that is not empty, gone or a siege weapon. Then doVictory.

The arrow towers (chooseArrowTowerAction GOG 0x465f20): calcNumLevelArchers (4 + the town's legal and built
buildings), halved and rounded up for the two small towers, chooseBallistaTarget(0, 10, archers * 6 / 2) GOG 0x41e190:
the estimate (type_AI_combat_parameters for side 1), findAITargets of side 0, then the stack not gone with the best
getLossCombatValue(.., ranged, ftol(damage * the defender's damage reduction), killsOnly) / its AI target time at its
speed (5 when it cannot attack, has no target (+0x538) or needs more than 5), the later on a tie; with killsOnly and
nothing positive the scan repeats without killsOnly (the best kept). The pit lord (findDemonicResurrectionTarget GOG
0x5a3e40, demonicResurrection 0x5a7390): a corpse of its side on a free unblocked cell (a double-wide corpse's other
cell free too) gives min(hit points * starting count, count * 50) / the demon's hit points demons (0x30, at most the
starting count) through addArmy, taking the corpse's army slot. With army groups updateArmyLuckAndMorale passes the
group's getLuck(hero, town, enemy, enemy group, 0, 0) and getMorale(.., 0, +0x54b2, 0) (the town only for side 1).
TowerShot (keepAttack) leaves the tower record's army slot (+0x20) alone (the model had cleared it).

Not reproduced (the model refuses): human sides, timed obstacles expiring (the test keeps one
obstacle without a duration). A step that ends the battle continues with FinishBattle (battle_end) in the test. The test copies
the image's timeGetTime values into the model after each step and initialises the image's ballistics table itself
(it was set only by the attack-wall test before).

## The end of the battle (`battle_end.*`, test `Diff_CombatVictory`)

`checkWin`'s battle-over branch: +0x132f8 = 1, winner +0x13d48 = −1, then the current side if isWinner, the other
side if isWinner (both: −1 again); g_combatRetreated (GOG 0x6985a3, ENG 0x6985f3) / g_combatSurrendered (0x697744,
ENG 0x697794) set from +0x132b0 / +0x132b2; doVictory; the message becomes 0x4000 / 1 (end the loop), result 1.

`doVictory(winner)` GOG 0x477470: the loser's Grail (artifact 2, by id: backpack first, up to the last used entry,
then the body) is removed — both heroes' with no winner; per side slots 0..19 with a type and creatures: the battle's
resurrected creatures (+0x54) taken back, at least 0, and a side left with no creature keeps 1 in its last such
stack. Necromancy (winner's hero, factor > 0): the type (skeletons; with the Cloak of the Undead King 130 walking
dead / wights / liches by the skill), per loser stack (type set, startCount − count > 0) ftol(float(min(hp, raised
hp) · killed) · factor / float(raised hp)), at most the killed, summed into +0x13d4c (at least 1 when anything died);
the factor: table GOG/ENG 0x63e9b8 by Necromancy, with the skill the specialty (level · 0.05f + 1) ·, +0.05f / 0.1f /
0.15f for artifacts 54, 55, 56, and each of the owner's Necropolis towns +0.1f (building 21, built2) and +0.2f (the
Grail, 26) — a town entry −1 is a null read —, without the skill the Cloak +0.3f; at most 1. updateArmyGroup of both
sides (the group emptied — types −1, counts 0 —, then each of stackCount stacks with creatures, not gone, not
summoned when the side has a player +0x54a8, not a clone or siege weapon, slot +0x5c 0..6). The defender's attack,
defense, power from +0x13de8/ec/f0 and, in a town, mana = min(+0x13df4, mana). With a winner and its hero:
calculateGainedExperience (the loser's slots 0..19 not summoned or siege: (startCount − count) · hit points; +500 for a
loser hero, −500 after a retreat or surrender, +500 for the attacker against a town; ftol(float(total) ·
(learning factor + 1)) — table 0x63ea58, specialty 21), giveExperience(exp, 1, 1) unless the side is the local human
(+0x54a6), raiseSkeletons (armyGroup::add; a full group: the upgrade — none for the Conflux elementals on RoE — with
(count · 2 + 2) / 3), learnSpellFromEagleEye (+0x545c set; spellbook and level ≤ Wisdom + 2), lootDeadHero (not after a
retreat or surrender; body slots 0..18 then the backpack from 63 down; not −1, the Grail, the spellbook, war machines
3..6; giveArtifact(art, 1, 0) — a failure stops the loot); then applyBattleWinTemps on the winner's hero and
applyBattleLossTemps (the same function) on the loser's: morale and luck bonus 0, hero flags & ~0x3e31fffc. Then the
UI: freeArmies (stopAllSamples), the cursor, and the results window unless g_goSolo — the test sets g_goSolo and a
mouse stand-in whose hide count never reaches 0 (showPointer would draw).

Refused: a local human winner with a hero, giveArtifact's combination branches for owned heroes, missing army groups.
A level-up of an owned hero (checkLevel outside newMap: g_inSetup ENG 0x698450 clear) weighs its army:
aiChooseSecondarySkill(.., complexChoice) with getSkillValue's army value (1000 + AI value * count of each stack,
shooters also on 500), the hero's values of power and knowledge (+0x47e, +0x486), the owner's AI gold value (double
at g_aiPlayers ENG 0x692a30 + 0x98 * owner) for Estates, getSchoolValue (GOG 0x524d20: type_spellvalue's best value of
every class with the school one level up, from none expert, less the current), and Artillery / First Aid only with the
ballista / tent. A local human's level-up opens the window (refused).
The test also loads the image's hero and class tables (hotraits.txt, hctraits.txt) and builds the Eagle Eye sets with
the image's std::set insert (ENG 0x5a9760).

## The combat AI's measures (`ai_values.*`)

`valueOfLuckAndMorale(value, change, good, bad)` is __fastcall (value in ECX, change in EDX, the doubles on the
stack); aiValueOfMorale passes 0.0173 / −0.0833, aiValueOfLuck the floats 0.0173f / −0.0122f. `army::getUnitCombatValue`
= sqrt(attack · defense) · the creature table's fight value (see the header for the factors); the long results of
getTotalCombatValue / getLossCombatValue go through VC6's `__ftol` (a 64-bit FISTP, the low 32 bits), so a value past
2^31 wraps instead of saturating. `type_AI_combat_parameters` (0x28 bytes): the lowest attack and defense modifiers
over every stack with creatures but arrow towers, the four side values, killsOnly when the enemy is worth more than
twice as much (difficulty game +0x1f6d8 above 0, or a human side: combatManager +0x54a4 — homm3-decomp calls it
m_sideIsAi but it is filled from isHuman), roundsLeft from the odds ladder 2.6, 1.9, 1.5, 1.31, 1.2, 1.13 (1 when one
side's awake value is five times the other's). simulateAttack: the strike (shooting only when it can), the fire shield
back in melee, the retaliation (canRetaliate: not a free attack, not stoned, retaliations left; only at difficulty
above 0 or for a human side), a double attack.

`findMoveOrder`: getMoveOrder keys (first aid tent / ammo cart −100000; blind or stoned for more than a round −10000;
done or incapacitated speed − 1000; waiting or the waiting phase −speed; else speed), VC6's std::sort (median-of-three
partitions while more than 16, then insertion sort; equal elements keep the original's order, reproduced by
`Vc6Sort`) with func_moves_before (higher key, then lower slot +0xf8), then the side alternation from the acting side,
and +0x190 = count − rank. `findAITargets(side, current, meleeOnly, params, search)` clears every stack's AI values
(+0x538..+0x547), skips the ones that cannot act, seeds a walker's search (`seedCombatPosition`: findCombatPath, the
reached cells within the speed and not over flight steps become valid moves +0x4a / +0x4b), and `considerAttack`s each
reachable enemy with the simple attack effect; the target is kept as army* (+0x538) — the model stores the flat index
+ 1. With a moat flag but no town the image's defense modifier dereferences the null town (the tests keep it off).

The rest of the creature AI (`ai_melee.*`, `ai_spell_value.*`): the attack hex chooser (shooters next to the cell lose
their shot; multi-head and breath bonuses; the threat there; cavaliers and champions prefer the longer run), the threat
map (`markEnemyAttacks`, `markMultiheadedEnemy`, `markFriendlyArmies` with `getAreaEffect`, `markFirewalls` — the
original passes the lowest attack as the lowest defense —, `markMoat` from Shadow of Death on), `getAttackChange`,
`hasRangedAdvantage` (the shooters, the hero's best damage spell by `type_spellvalue`, the town's archers:
calcNumLevelArchers = 4 + legal and built buildings), `shouldStayInCastle` (its gate targets 6, 8, 9, 10, 12 index the
8-row wall table past its end), `chooseMeleeTarget` (Range(75, 100) per considered enemy), `moveToward`,
`attemptShooterDefense` (tests the last cell examined, not the best), `chooseToRun`, the attacker's wall walk,
`chooseMeleeAction`, `chooseShooterTarget` / `getAreaAttackValue` (liches and magogs; markAreaEffect clears the mass
marks), `chooseCyclopsAction`, `chooseShooterAction`, and `simulateCombat` (each stack's simulated choice adds its
average damage to the target's +0x534). `type_spellvalue`: getSpellLevel(spell) reads the magic ground under the hero
on the adventure map (a hero at (−1, −1, −1) has none); `inCastle` and `valueOfLuckAndMorale` are __fastcall.
The tail: every stack's +0xe9, state 4, +0x00, previous count −1;
a hero or artifact cast leaves the side's hero frame type and index 0; familiars (43) of both sides — counted over the
OTHER side's stack count, controlled by the other side — give the opponent hero a fifth of a mana cost of 5 or more.

## Not ported here

Only human sides (their dialogs and choices) and the visible battle remain. The last leftovers were closed on
2026-10-24 (round `combat-refusals`):
- Creature spells go through castSpell with a creature caster (`CastCreatureSpell` calls `CastSpell`): with no single
  target at the level (magic plains: expert) they take the mass path, setMassSpellInfluence and showMassSpell.
- Remove Obstacle with dispel effect −1 (the fizzle): only the drawing extent +0x13d38 differs, outside the model.
- shouldStayInCastle: gate target 6 has no blocked row (−1), and hexIsBlocked(−1) reads the attributes of "cell −1",
  the dword at +0x164 inside m_curDrawGridShade (+0x107, `Battle::gridShade`; 0 in a hidden battle): blocked bit 2.
- processNextAction's surrender (action 5): the cost (nextActionExtra) moves between the sides' players' gold
  (`LoopInputs::gold`), +0x132b2 set.
- validFlight with a target (+0x10 / +0x14): findFlyerAttackCell around the target's cells (only the tests reach it:
  simpleMove clears the target first).
- The spellCastWorkChance rules that read the hero's expertise (35, 38, 39, 40, 60, 65) were already in
  `CastWorkChance`; a target whose creature type is outside the table is refused (the table read at −1).

What the hidden-battle tests still refuse is undefined behaviour of the original on their random data: stacks off the
squares but not gone (setMoat writes past its 187-byte array, the cells are read outside the squares), creature types
−1 with creatures, random army-group slots past 6, heroes without a spellbook or of a class past 17, null targets of
single-target spells, spell obstacles whose cells fall outside the squares, message dialogs (Shackles of War, a hero
who cannot cast).

## type_AI_spellcaster: done and remaining (handoff, 2026-10-18)

Done (`ai_spellcaster.*`, tests `Diff_CombatAi_Spellcaster`, `Diff_CombatAi_SpellDamageValues`, last commit 8756263):
the constructor with findEnemyAttacks (setMeleeEnemies only reads the side's first stack), isLastAction,
shouldAttackNow, spellsNotRequired, getDamageValue, getDamageSpellValue, getMassDamageEffect, getGroupDamageValue,
getAreaEffectValue, considerAreaEffect, getChainLightningValue, considerChainLightning, considerMassDamage.

**Block 3 (done, `ai_enchant.cpp`, test `Diff_CombatAi_EnchantValues`): the enchantment valuations.** Each takes (army*, type_enchant_data by value: spell, mastery, power,
duration, checkResistance — 0x14 bytes pushed) and returns long; source in homm3-decomp `src/ai_tactical.cpp` lines
1056..2530. ENG addresses (RUS in parentheses):

| Function | ENG | RUS |
|---|---|---|
| getAgeValue | 0x437040 | 0x4378f0 |
| getBlessValue | 0x437080 | 0x437930 |
| getFrenzyValue | 0x437220 | 0x437ad0 |
| getAttackSkillValue (ourArmy, enemy, duration, bonus) | 0x437450 | 0x437d00 |
| getBloodLustValue | 0x437d50 | 0x438600 |
| getMirthValue | 0x437dc0 | 0x438670 |
| getSorrowValue | 0x437f10 | 0x4387c0 |
| getFortuneValue | 0x4380e0 | 0x438990 |
| getDefenseBoostValue (ourArmy, enemy, duration, double increase) | 0x438410 | 0x438cc0 |
| getDefenseSkillValue (ourArmy, duration, bonus) | 0x438560 | 0x438e10 |
| getDiseaseValue | 0x438660 | 0x438f10 |
| getPrayerValue | 0x438710 | 0x438fc0 |
| getPrecisionValue | 0x4387a0 | 0x439050 |
| getAirShieldValue | 0x438810 | 0x4390c0 |
| getShieldValue | 0x4388b0 | 0x439160 |
| getSlayerValue | 0x438950 | 0x439200 |
| getToughSkinValue | 0x4389e0 | 0x439290 |
| getDisruptiveRayValue | 0x438a10 | 0x4392c0 |
| getWeaknessValue | 0x438b20 | 0x4393d0 |
| getMisfortuneValue | 0x438bb0 | 0x439460 |
| getBlindValue (also Paralyze) | 0x438d50 | 0x439600 |
| getMuckAndMireValue (Slow) | 0x438ec0 | 0x439770 |
| getPoisonValue | 0x439150 | 0x439a00 |
| getSpeedValue (ourArmy, increase, duration) | 0x4391a0 | 0x439a50 |
| getHasteValue | 0x439300 | 0x439bb0 |
| getProtectionValue (ourArmy, school, level, duration, amount) | 0x439330 | 0x439be0 |
| getAir/Fire/Earth/WaterProtectionValue | 0x4395f0 / 0x439620 / 0x439650 / 0x439690 | 0x439ea0 / 0x439ed0 / 0x439f00 / 0x439f40 |
| getCounterstrokeValue | 0x439ad0 | 0x43a380 |
| getFireShieldValue | 0x439d60 | 0x43a610 |
| getCloneValue | 0x43af30 | 0x43b7e0 |
| getCurseValue | 0x43afc0 | 0x43b870 |
| getForgetfulnessValue | 0x43b150 | 0x43ba00 |
| getEnchantmentFunction (GOG 0x43b690; returns a 4-byte member pointer) | map via gog_eng_map.csv | |

Block 4 addresses: getCancelValue 0x4396d0 (0x439f80), getDispelValue 0x439810, getCureValue 0x439880,
getAntimagicValue 0x439990, getBacklashValue 0x439a30, getTraitorValue 0x439f90, getBerserkValue 0x43a050,
getHypnotizeValue 0x43a150, considerSingleEnchantment 0x43a2c0, considerEnchantment 0x43a560, considerTeleport
0x43a6b0, considerResurrect 0x43a8f0, considerSacrifice 0x43aba0 / 0x43ae30, considerEarthquake 0x43b540,
considerSpell 0x43b770, getOgreMageValue 0x43bf80, getCaliphValue 0x43c0f0, getFaerieDragonSpellValue 0x43c270
(RUS in the order above: 0x43a0c0, 0x43a130, 0x43a240, 0x43a2e0, 0x43a840, 0x43a900, 0x43aa00, 0x43ab70, 0x43ae10,
0x43af60, 0x43b1a0, 0x43b450 / 0x43b6e0, 0x43bdf0, 0x43c020, 0x43c830, 0x43c9a0, 0x43cb20).

Porting notes gathered for block 3:
- Inlined helpers with no address: getDuration(turns, moved) = turns ≥ roundsLeft ? 1 : turns / roundsLeft, minus
  1 / roundsLeft when moved (creatureDone, flag 1 << 26), not below 0 (getDefenseBoostValue passes moved = 0);
  getAttackBoostValue(ours, enemy, oldDamage, duration, increase) (newDamage capped at the enemy's hit points, then
  `(sqrt(increase) − 1) * total * scale`) and its 4-argument form (oldDamage = getAverageDamage(enemy, canShoot,
  count, cap 1, 0)); getMoveOrderChangeValue = exchangeEffect(us, target, 0) + exchangeEffect(target, us, 0).
- getAttackSkillValue / getDefenseSkillValue copy the army and add the bonus to info.attack / info.defence, then
  compare EstimatedDamage(…, base 100, ranged, 0) of the copy and the original.
- The model needs: `AiSpellcaster` to keep the difficulty (not in the object) for SimulateAttack / ExchangeEffect;
  getAITargetTime(speed) (army 0x448bd0 GOG) as a speed overload of AiTargetTime; getMorale(1) / getLuck(0) are
  `morale` / `luck` (+0x4e8 / +0x4ec) clamped to −3..3 or not; m_baseSpeed is `startSpeed` (+0x64); m_bitIndex is
  `sideIndex` (+0xf8); m_topCreatureDamage is `healthLost`.
- getProtectionValue: canCastSpells(enemySide, hero), spells 0..69 of the school with flags 0x200 and 1 and level ≤
  level, the enemy hero's availableSpells, castWorkChance(enemySide) > 0, expertise on `field.specialTerrain`, the
  cost with the CASTER's own army group (armyGroups[enemySide]) against the hero's spellPoints, damage
  SpellDamageOnTarget with OUR hero as the caster (as in the original); the work chance multiplies a float of the
  value (`fild / fstp dword / fmul dword`, also in getMuckAndMireValue).
- getDiseaseValue uses SPELL_WEAKNESS (45) for the chance; getMuckAndMireValue reads the Slow row (54); the
  Efreet Sultan (0x35) takes 20 off Fire Shield; the griffin (4) counts double, the royal griffin (5) refuses
  Counterstrike.
- Found while testing: every `checkResistance` product (Disease, Disrupting Ray, Blind, Slow, protections, Curse,
  Forgetfulness) multiplies the chance by a float of the value (`fstp float / fmul float`), visible on values past
  2^24; Sorrow and Mirth multiply the double effect. The test calls the image's getEnchantmentFunction and the
  member pointer it returns, so the dispatch table is checked too; the heroes get a spellbook (slot 17) and modest
  spell points in half the cases so the protections are exercised.

**Block 4a (done, `ai_enchant.cpp`):** getCancelValue with Dispel, Cure and Anti-Magic, getTraitorValue,
getBerserkTargets with Berserk, Hypnotize, getMagicMirrorChance, considerSingleEnchantment, considerEnchantment;
the same test checks the two consider functions through the image (2700 calls in the full run).
- The original values a cancellation on a local copy of the army (copy constructor and destructor): no stack points
  at it, and every pointer comparison with it fails (Disrupting Ray's and Slow's loops over our stacks, Hypnotize's
  and Berserk's "not itself"). The model puts the copy in slot 20 of a scratch battle copy, which keeps those
  comparisons false, and copies back the squares' valid-move marks (the only battle state a valuation writes, through
  seedCombatPosition).
- Cancelling Hypnotize on the copy runs removeAura / addAura on it: next to a friendly unicorn the copy's address is
  added to the real unicorn's aura list and left dangling after the copy dies. Not reproduced (nullopt).
- getBerserkValue divides the long sum by `targets.size()` (unsigned): a negative sum gives a huge quotient.

**Block 4b (done, `ai_consider.cpp`, test `Diff_CombatAi_ConsiderSpell`):** considerTeleport, considerResurrect,
both considerSacrifice, considerEarthquake, the inlined considerSummon and considerSpell; for Teleport also
chooseMeleeTarget's teleport path with searchArray::markTeleport (GOG 0x4b2ff0) and combatManager::isValidTeleport
(0x5a3700) in `ai_melee.cpp`; `ResurrectionTarget` (the header selector) in `cast_spell`.
- considerSpell's Dispel case ends with `break`, so Dispel then goes through the generic enchantment part too.
- markTeleport marks a double-wide enemy's first hex twice (never its second hex); it clears the flight steps of
  every valid hex (flags & 0x3fffffe).
- Earthquake is spell 14 (0x0e); 62 is Blind.

**Block 4c (done, `ai_consider.cpp`, same test):** getOgreMageValue, getCaliphValue, getFaerieDragonSpellValue and
type_AI_spellcaster::castSpell (GOG 0x43c800, ENG 0x43c450, RUS 0x43cd00).
- The faerie dragon is creature 0x86 (getMagicMirrorChance's innate chance; an earlier 0x84 was wrong).
- castSpell divides the mana by the cost (integers) before the square root when the mana is below 7 casts.

## aiCheckRetreat and doSpellAI (done, `ai_retreat.*`, test `Diff_CombatAi_Retreat`)

failedSiege GOG 0x41e440 (ENG 0x41e5c0, RUS 0x41e4f0), aiCheckRetreat 0x41e570 (0x41e6f0, 0x41e620), getSurrenderCost
0x477a00 (0x477330, 0x477990) with hero::getSurrenderCostFactor 0x4e4580 (0x4e47f0, 0x4e44d0), doSpellAI 0x422da0
(0x422f20, 0x422e50). aiGetValueOfArtifact (adventure AI, GOG 0x433aa0) is an input (`RetreatWorld::artifactValue`);
the test passes the image's own function with the players' hero lists empty (every artifact then values 10).
- The owner's towns are read through game +0x21614 (0x168 each); hasBuilding reads the full building mask +0x158,
  not +0x150 (the combat model's townBuilt). The defending town is compared by pointer with the owner's towns.
- The drawbridge state is combatManager +0x53a4 (our siegeKind), up = 3; the victory condition game +0x1f89c (type,
  5 defeat a hero) and +0x1f8d0 (hero id); the owner's gold player +0xb4.
- getSurrenderCostFactor leaves 1 − factor on the x87 stack (not rounded to a float), and level * 0.05f is not
  rounded either; getSurrenderCost multiplies a float of (cost / 2) by it.
- The retreat threshold for small artifact values is 0.16f + 0.04f = 0x3e4ccccc (not 0.2f); the experience bonus is
  an integer division by 200000.

aiGetValueOfArtifact is ported (`src/h3/adv/ai_artifact.*`, see the section on the adventure AI's battles below);
the tests give RetreatWorld::artifactValue our port on the image's state.

## placeShooter and the placement search (done)

combatManager::placeShooter GOG 0x422060 in `ai_melee.cpp`, called from doCompAI in tactics; seedCombatPosition now
takes the placement flag as the original does (findAITargets, chooseMeleeTarget and placeShooter pass
m_creaturePlacement; markEnemyAttacks, Hypnotize and getBerserkTargets pass 0): 1000 for the limit and speed, valid
moves only inside the side's area (isOutsidePlacementBoundry: the attacker's columns up to depth * 2 + 1, the
defender's from depth * 2 + 15, depth combatManager +0x13d70), no shooter marks. Diff_CombatAi_CompAi runs a fifth of
its cases in tactics.

The melee placement (done): in the placement phase moveToward finds a placement path, walks the whole of it
(moveLeft = the path's length), never waits and keeps the cells inside the side's area; chooseMeleeTarget skips
chooseSpellAction and the direct attack (it always moves toward the best hex); chooseDefenseHex and
attemptShooterDefense count a travel time of 1; berserkAttack's path is a placement path. Diff_CombatAi_CompAi,
Diff_CombatLoop (main steps and battles in tactics) and Diff_CombatStart (half the battles run to the end may have a
tactics phase) check it.

## The melee AI's creature spells (`ai_creature_spell.cpp`, test `Diff_CombatAi_MeleeAction`)

chooseSpellAction GOG 0x421280 (not in tactics, creature spells allowed, charges): archangels and pit lords
chooseResurrectAction 0x421000 — the side's stacks from the last, the target (findResurrectionTarget(side, hex, 1),
for a pit lord findDemonicResurrectionTarget and the stack gone) on its hex or its second hex, getResurrectionSize,
valued by the target's unit combat value (shooting when it can) or, for the pit lord, a scratch army of one demon
(army::initialize(DEMON, 1, hero, side, 0, 0); the model uses the side's unused slot 20) times the size, doubled when
ahead with roundsLeft <= 1, better than the melee value; master genies and ogre magi chooseCreatureSpell 0x420d20 —
type_AI_spellcaster(side, creature) first, then with a value already Range(1, 100) <= 30 gives up; our stacks the
caster can cast on (army::canCastSpell 0x4476c0) and, with a value, not worth less than the caster; getCaliphValue /
getOgreMageValue above the best; faerie dragons chooseFaerieDragonSpellTarget 0x420f00 — every visible hex by
getFaerieDragonSpellValue(hex, count * 5, its spell), the first positive one taken even below the melee value. The
choice is next action 10 at the hex. The test turns a third of its acting stacks into these casters (and kills a
friendly stack for the resurrections); all five types choose spells.

The ballista in getUnitCombatValue reads its factor from the exe's double table 0x63b7f0 by the signed Artillery
level (a 256-entry window), and getTotalCombatValue's double division by 0 hit points is _ftol's 0.

## The battle's start (`battle_start.*`, test `Diff_CombatStart`)

`setupCombat` GOG 0x4639f0: g_combatSeed (0x66d840) = seed; sRand(x * 0x1aed3 + y * 0x28f79 + 0x13ea1) (the seed also
in GOG 0x67fb94 / ENG 0x67fbe4); the map point +0x13ff0 (type_point: 10-bit x, y in the high word, 4-bit z above it)
and its cell +0x53bc (advManager::getCell: a point off the map x/y reads cell 0); auto-retreat +0x1402f = 1; the
players (+0x54a8: the left hero's owner, the right player), heroes, army groups; per side with a player isHuman
(+0x54a4, player +0xe2), isLocalHuman (+0x54a6, +0xe2 and +0xe1), hasGivenArtifact(Angelic Alliance) (+0x54b2: the
player's heroes, then its towns' garrison heroes; an empty town entry is a null read); +0x54b0 = 1, +0x54b4 = 0,
+0x132a0 = 30000. The town's fort (built bit 7), citadel (8), castle (9), tested in that order: siege 1 (no moat), 2 or
3 (a moat unless Tower or an RoE/AB Stronghold; +0x53a9 the Fortress); the drawbridge 3. `determineCombatTerrain`
GOG 0x4643b0: +0x53c0 = -1; the land: the town's native terrain (GOG 0x643698 by type), water and +0x53c6 when either
hero is in a boat (+0x105 bit 18) or at a shipwreck (0x55) / derelict ship (0x18) entrance, subterranean (6) below
ground or at a mine (0x35) entrance whose mine (game +0x4e388, 0x40 each: +1 type, +2 abandoned) is of type 4 or 6 or
abandoned, sand with +0x53c0 = 0 on a beach (cell flag 0x200), else the cell's terrain; then the cell's special
terrain: cursed ground 2, magic plains 1, clover 5, evil fog 4, fiery fields 7, holy ground 3, lucid pools 6, magic
clouds 9, rocklands 8; a garrison (0x21) sets the anti-magic flag +0x53c4 when the cell's +0x22 is 1. Surrounded
+0x53c5; getBackgroundName GOG 0x4646d0 (siege: the town's; a magic terrain other than 0 / -1: its own; both heroes in
boats; on boats the deck; the beach; else the terrain's by advManager::moreTreesNear GOG 0x41adb0: dead vegetation
0x77 / mountains / trees within 3 cells; type_point::isValid checks x and y only), +0x539c = 1, +0x5398 = -1.

`combatManager::open` GOG 0x462a20 in a quick combat: the bitmaps, loadIcons (the heroes' frames +0x53e4/+0x53ec 0,
sprites), `initializeArchers` (the three archer records +0x13d78 cleared; citadel: the keep, castle: also the lower
and upper towers: kind, DEFs, screen position from s_archerTraits 0x63cf88, group 2), `initNonVisualVars` (the
flags; the defender's attack, defense (0..99), power (1..99) and mana kept in +0x13de8.., the town's bonuses as byte
adds: Tower Grail (built) +150 mana, Inferno 21 (built2) +2 power, Dungeon Grail +12 power, Stronghold Grail +20
attack, Fortress 21 / 22 (built2) +2 attack / defense and Grail (built2) +10 both; the spell powers; the reactions,
Eagle Eye sets cleared, the turn state, winner 3; setupAdjacencyArray; `generateMap`: per cell refX/refY
(col * 44 + 58, or 36 in odd rows; row * 42 + 128), the rectangle +0x04..+0x0c, attributes 0, obstacle -1, no stack,
no corpses, +0x4c 0, +0x4d -1; `loadArmies`: slots 0..19 emptied (count 0, type -1, initClean: the aura vectors only,
not the binding ones), the group's stacks at g_combatDeployHexes[side][ordinal] by the spread (0x63d118) or (a hero
with formation bit 0 whose side isHuman) tight (0x63d1dc) layout of the group's size, or the surrounded hexes; then
with a hero (not surrounded) the catapult (siege, attacker: hex 0x77), ballista (0x33 / 0x43; not the defender of a
fortified town), tent (0x99 / 0xa9), ammo cart (0x12 / 0x20) it wears; the defender's arrow towers (citadel: 0xfe
with calcNumLevelArchers; castle: 0xff and 0xfb with half rounded up; their slots into the archer records); the
native terrain flags), `setupAndLoadObstacles` (+0x13ffc 0, +0x53a0 -1; nothing when surrounded; walls from
s_wallTraits (walls.txt), the archers' sections 1, castle walls 6/8/10/12 +1, frames, the wall column blocked; a
Tower's moat mines in every row but 5 (owner 1, invisible, dispel 0x3b, attribute 8), damage: before SoD the
defender's Land Mine (or power 3, basic) through computeSpellDamage, on SoD the greater of 150 and it; then (not a
siege but an RoE/AB fortified Stronghold) two boats block 32 hexes and stop; budget Range(5, 12) (a fortified RoE/AB
Stronghold: Range(10, 16)); 40% (Range(1, 100) <= 40, not for that Stronghold) a large overlay (TPickANumber(0, 33)
until the terrain mask fits; its hexes blocked; the budget less half its hex count); random obstacles by
TPickANumber(0, 90) of the terrain (or magic terrain) mask, each placed by placeObstacle(id) GOG 0x466010
(TPickANumber(18, 168) anchors: row >= the shape's first row, not column 0, column + width <= 15, no obstacle bits
there or on its cells, which must be in columns 3..13; an RoE/AB fortified Stronghold keeps two hexes from the
wall), counting the shape's cells), the tactics phase (+0x13d70 = left - right Tactics, +0x13d68 when non-zero and
not surrounded; a visible battle also drops it for a computer side without formation bit 1), round 0, current side and
stack (1, 0), updateArmyLuckAndMorale, the wait phase off, resetCycleTimers, nextArmy(false). The test runs the
image's setupCombat, initializeArchers, initNonVisualVars and setupAndLoadObstacles, writes open's inline lines
itself, then the image's updateArmyLuckAndMorale, resetCycleTimers and nextArmy; a third of the battles (without a
tactics phase) then run to the end through main and doVictory.

## The adventure AI's estimate and the auto-resolved battle (`auto_combat.*`, test `Diff_CombatAutoResolve`)

type_AI_combat_data (GOG = ENG addresses, 0x423c80..0x427330): the constructor reads the enemy town's fort / citadel
/ castle (wall penalty, speed limit 4 / 5 / 6, lifted by Earthquake (+0x43e), lowered by Ballistics to at least 2,
at most 4), the mana, casting (a spellbook, no Orb of Inhibition on either hero; anti-magic garrisons and pre-SoD
cursed ground forbid it) and the magic terrain of the cell's special terrain. initializeCreatures: the Tactics edge
(at least 0), force = sqrt(attack' * 0.05 + 1) * sqrt(defense' * 0.05 + 1) * base (each skill less min(it, the
enemy's opposite skill)), archery = getArcheryFactor / 5 (0.2 without a hero), per stack value = ftol(sqrt(hp' / hp)
* fight value * force) (hp' with the hit point artifacts), the speed category (shooters 0, else (speed + 2 * (7 -
tactics)) / speed capped 4, raised to the wall limit for walkers), the modifiers (melee 0.2 / final 1.0; shooters
without the no-melee-penalty flag 0.1 / 0.7, ranged archery, doubled with flag 0x8000, halved by the wall penalty but
for Arch Mages), VC6's sort by value. getSpellDamage multiplies the x87 chance by a float of the damage; the
enchantment value is ftol(float(AI value * turns (<= 5) * total) * float(chance) / 500); castEnchantment's per-creature
change is a 64-bit division by the old total. doGeneralMelee compares floats and forms the ratio as float(t / a +
0.05). castSpell's resurrection updates the monster but not the side's total. aiAutoCombat GOG 0x427210 is
__fastcall: the modifiers float(Range(75, 125) / 100f) for each side, the defender without the town, simulateCombat,
adjustArmy(0) of both, the heroes' mana back (the attacker's unconditionally). autoResolveCombat GOG 0x476200: copies
of the two army groups, then each stack (count > 0, not a siege weapon, slot >= 0; the slot indexes the two copies as
one array) takes its slot's count, flag 21 at 0. checkWin runs it at every call after round 30 in a quick combat.

## The adventure AI's battles (`auto_combat.*`, test `Diff_CombatAiValueOfCombat`)

aiValueOfCombat GOG = ENG 0x427330 (fastcall: attacking hero, defending hero; the defending army, town, cell): copies
of both armies; the attacker's modifier is its aggression (+0x47a, a float), halved when the map's victory (game
+0x1f89c type 5) is to defeat this hero (+0x1f8d0); the defender's 1.25, or g_defenseEstimates[difficulty] (0x6604d0:
0.5, 0.5, 1.0, 1.25, 1.25) when either hero belongs to a human or the town's owner (+0x01) is human. The estimate and
simulateCombat; a lost battle is -1000000000. Then adjustArmy(1) of the attacker, the experience (experienceValueOfStack
of the original defending army, no hero) times getExperienceBonusFactor, valued by valueOfExperience 0x527710
((g_heroGoldCost 0x67814c + the army's AI value) / (40 * the experience of the next level), the unrounded x87
quotient) times float(experience); createSkeletons 0x426df0 into the local army (necromancy factor limited, +0.02f;
per slot min(hit points, the raised creature's) * count * factor / the raised hit points, at most the count; at least
1 in all — also with nothing dead — added with armyGroup::add); less the army's loss (0 when negative and the loss
under a quarter of the army); with a defending hero or town the defender's AI value times getAttackBonus 0x428710
(0.5f for a human or a computer, 0 for no player; the town's owner wins over the hero's) plus float(value); a
defending hero who is the victory's (for the local player g_netLocalGamePos's team: appliesToPlayer 0x5f15a0 —
appliesToComputer +0x1f89e, or any human of the team +0x1f879) or the loss condition's (+0x1f8e8 type 1, +0x1f904)
adds 5000000 each.

aiQuickCombat 0x4270c0: the two Range(75, 125) / 100f modifiers, the estimate on the hero's own army and the defending
army; the winner's type_AI_combat_data::doAftermath 0x426ee0: its hero's mana, the experience (with a defeated hero
Range(0, 100) < 60 means it retreated: no +500, no loot) through giveExperience(.., 1, 1) (the level-ups weigh the
army before the battle; the level cap's message for a local human is refused), the defeated hero's Grail removed and —
when it did not retreat — hero::transferArtifacts called on the defeated hero with the winner as the source (the
winner's artifacts go to the loser's backpack: an original bug), game::claimTown for a won town, adjustArmy(1) of both
(an army with nothing left with a hero: advManager::heroLoses), the skeletons from the already dismissed defeated army
(so exactly 1 when the factor is positive), the AI's Eagle Eye (the first spell of the defeated hero's not known, combat
flag 1, level <= Eagle Eye + 1 and <= Wisdom + 2; no chance roll), the battle-long bonuses of both heroes. The model
reproduces the battles against a guard without a hero that the attacker wins; a defending hero, a town or a lost
attacker are refused (heroLoses, claimTown).

## The human side (`human.*`, 2026-10-29)

Tests: `Diff_CombatHuman_Commands`, `Diff_CombatHuman_Spells`, the human battles in `Diff_CombatLoop`,
checkGetAIMove in `Diff_CombatAi_Retreat`, the local human winners in `Diff_CombatVictory`.

Who acts: `isComputerAction(army)` GOG 0x474bf0 — a quick combat always; the ballista and arrow towers (outside the
placement) with auto combat and the ballista option, without a controlling hero or without Artillery (20); the
catapult with Ballistics (10) and the tent with First Aid (27) the same (their null hero is a crash: refused); any
stack with auto combat and the auto creatures option (config +0x3c); the solo seat with the net control; else the
controlling side's player is none or a computer. The options are `configStruct` (GOG 0x698758, ENG 0x6987a8): +0x3c
auto creatures, +0x40 auto spells, +0x44 catapult, +0x48 ballista, +0x4c tent (`CombatOptions`, not in the combat
manager). findCombatPath's moat rule (walkers keep out of the moat unless strong or attacking an open gate) applies
only to stacks the computer controls, so a human's walker in a visible siege may step into the moat.

Quick combat with a human side (the option on, or auto combat): the computer plays the human's stacks, but
checkGetAIMove asks the human — with auto retreat on (+0x1402f), "retreat?" (text 414; a refusal turns auto retreat
off and the stack fights), and before retreating, when not defending a town, "buy the army free for N gold?" (text
130) when the player's gold covers the cost plus 2500 and the army's gold value exceeds it (5 with the cost). doSpellAI
casts for a human's hero only in a quick combat or with auto combat (or the solo seat) and the auto spells option.

The visible battle's input (processCombatMsg GOG 0x474d80): a mouse move onto a cell stores it (+0x132d4), the command
there (getCommand: +0x132e0), the cursor 6 (+0x1342c), and for an attack setCombatDirections (+0x133cc [2][12]: per
attack angle the cursor frame and the cell to attack from; the fill-in of angles without a cell uses the original's
wrap-around distance `6 - d`, negative: ported) and checkSetMouseDirection (the angle from the mouse's offset to the
hex centre, slope against 0.58 / 1.73; the move-to cell +0x132d8); a left click (select) runs doCommand (2 move — a
double-wide stack clicked on its tail cell moves its head —, 7 shoot, 10 the creature's spell, 6 attack from
+0x132d8, 9 bombard, 11 first aid; the views reset the mouse). getGridIndex maps a point to the heroes (252, 253), the
keep (254), the upper tower (255) — `SLimitData` rectangles set by static initialisers (GOG 0x694ea8.., ENG
+0x50; the test stand writes them) — or the hex. Buttons (WIDGET_DESELECT): surrender 0x7d1 (doSurrender: the cost
into g_surrenderCost, text 33; accepted with the gold: 5, else text 30), retreat 0x7d2 (text 29: 4), options 0x7d3 (a
window), auto combat 0x7d4 (the flag; on: getControl), spell 0x7d8 (no hero: text 128; else viewSpells and
initiateSpell), wait 0x7d9 / placement wait 0x8fc (8), defend 0x7da (3), the end of the placement 0x7802
(finishCreaturePlacement: the acting stack (1, 0), round 0, resetRound, nextArmy). getControl in a visible battle:
checkChangeSelector (+0x132c8 the acting stack, which stands still: animation 2 unless gone), the net control,
resetMouse (+0x132d4 = -1 for a human), next action 0, doSpellAI.

The hero spell: viewSpells' checks (a hero, no spell this round unless +0x13d74, the anti-magic garrison 685, the Orb
of Inhibition 684, the book; level above 1 on cursed ground 748, above 2 against the Recanter's Cloak (0x53) 537) and
initiateSpell: Quicksand, Land Mine (not on the enemy's native terrain: 186), Earthquake (a castle: 183), the summons
(fewer than 20 stacks, none summoned or the same elemental: 539) order at once; the spells aimed at a stack need
hasValidSpellTarget (186) and, single-target at the mastery, a click on a valid cell (updateSpellTarget: off the edge
columns, validSpellTarget with the creature flag of order 10, Chain Lightning not on the caster's own stack); an
enemy target not gone may bounce off its Magic Mirror (its chance >= Range(1, 100): TPickANumber over the caster's
stacks until one not gone nor an arrow tower; none left reads army[side][-1]: refused) into +0x48; the area spells
and Remove Obstacle / Clone (20 stacks: 184; no target: 713 / 186) take a valid cell; the wall spells a free cell;
Teleport a stack and a destination (isValidTeleport); Sacrifice the raised stack and a different victim. Each target
loop holds the cell of the last mouse move (checked when it changes) and takes it on a left click; a right click
cancels (next action 0). handleCastSpell's accept and cancel run clearAreaHighlights (army +0x4f1 cleared, the stack
marked for a redraw). Not modelled: the hover highlighting of the area spells (markAreaHighlights: +0x4f1 set on the
targets under the cursor, their animation, the mouse-grid shading — drawing, and the stand has no sprites to run it),
and handleCastWallSpell's held cell, which the original does not reset after a cast (a next wall spell clicked first
on that same cell skips the validity check).

doVictory for the local human winner: the results window (TCombatResultsWindow; g_combatResult for its music), then
the hero's experience without a level-up check (giveExperience(exp, 0, 1): the adventure map checks the level later;
the cap's message), Eagle Eye's spells and the looted artifacts in pages of 8, each page a pickup sound picked by
sRandom(1, 7) — the game's RNG.

Not ported: the drawing, the hint line and the combat log's texts (morale, luck, spell and damage messages are
formatted into the window, not into the game state); a visible battle's animations. **A visible battle's RNG
depends on the screen's timing**: drawFrame's fidget animations call sRandom (the game's RNG) per frame
(`drawing.cpp` cyclingCreatures: Range(0, 100) and the fidget delay), so the original's random rolls in a visible
battle depend on how many frames were drawn between the clicks. The model executes the actions as the hidden battle
does; a 1:1 visible battle needs the renderer's frame count (a later block with the combat screen).

The tests run the image in a visible battle (the quick combat option 0) for the human's decisions — getCommand,
setCombatDirections, checkSetMouseDirection, doCommand, processCombatMsg's buttons, getControl, initiateSpell with
its handlers fed through a stand-in heroWindowManager::doDialog — with the cursor, drawing, view windows, input
(flush, peekEvent, forceMouseMove), hint and highlighter calls stubbed (`tests/difftest/human_stand.*`), and execute
the chosen actions in a quick combat (main, processNextAction) on both sides.

## The combat screen (`src/h3/ui/combat/`, 2026-10-30)

Tests: `Diff_CombatScreen`, `Diff_CombatScreen_Idle`, `Diff_CombatScreen_Animation` (`tests/difftest/diff_combat_screen.cpp`,
the UI stand plus the combat stand: random visible battles drawn by the image's combatManager and by ours, pixel for
pixel on the screen and the three saved battlefields), `Diff_CombatWindow` (`diff_combat_window.cpp`, the screens'
stand over a combat manager holding the window's inputs).

`combat_screen.*` — the battlefield's picture. `CombatScreen` keeps what only the screen has (the loaded pictures,
the saved screens +0x53ac/+0x53b0/+0x53b4, the last drawn grid shades +0x4c, the extent band +0x13d2c..+0x13d44, the
heroes' limits, the globals g_combatGridPosted, g_processingCombatAction, g_walkingYMod and updateMouseGrid's statics);
the logic state stays in `Battle` (the stacks' drawing fields are the army record's bytes, `stackfield::` names
them: +0x08 draw priority, +0x20 show the spell effect, +0x30 moving, +0x31 "pretend I am not here", +0x3c/+0x40
sequence and frame, +0x48 walk direction, +0x50 count override, +0x100/+0x104 the mirror-image slide, +0x16c image
height, +0x450 palette effect, +0x4f1 area highlight). Obstacles now keep their shape (`Battle::Obstacle::shape`: 0..90
s_obstacleInfo, 91 quicksand, 92 land mine, 93..97 s_wallObstacleInfo; the exe tables are not contiguous: quicksand
0x63cee8, land mine +0x18, walls +0x30 at 0x14 each).
- drawFrame: the underlay obstacles (columns 1..15), the back wall, the heroes and flags, the keep's archer (wall 255),
  per row the gate (not when the drawbridge (+0x53a4) is up, 3), eight priorities over the columns (right to left from
  row 6 in a siege): walls at 0, corpses at 1, obstacles at 2, the occupants whose draw priority matches; the rope when
  the bridge is down (1); then walls 200 and 251; the chat text; the info panels with the army info level; the frame
  delay (speed table 1.0 / 0.63 / 0.4); the update of the whole combat area or of the extent.
- A hidden obstacle (mine, quicksand) shows when visible, to its owner when the current side is a local human, and
  to the other side when the current side is not.
- army::drawToBuffer: the walk offset (44 / 42 pixels per cycle, halved on diagonals; g_walkingYMod), the highlight
  (the hovered stack 0x70, the selector 0x60, an area target 0x70 — palette colours), the tints on the shared sprite
  palette (red: AdjustHSV(0, e, e + 1, e + 1); grey: AdjustSaturation(e); stone gaze: Gray; clone: AdjustHSV(0.67, 1, 2,
  2)), the count box (left of a stack facing left, 0x25 closer when the neighbour cell holds a still stack or is
  blocked, else the creature's extra offset), coloured 0.75 or by the spells' karma ((karma + 1) · 0.1667), the count
  in tiny.fnt; the spell effect placed over the stack by the effect's flags (0 overhead, 1 centred, 2 above, 3 flank).
- loadIcons skips the moat pictures of an RoE/AB Stronghold (town 6); army::loadResources copies g_monFrameInfo (+0x110)
  and the walk time (+0x68), the image height is 267 − the wait frame's top; the missiles by creature (monks 8/9).
- cycleCombatScreen (doAnimations when g_timers[8] is past): the flags wave; a stack waiting longer than its fidget
  frequency starts fidgeting; each fidget frame advances with `random(0, 100) >= 8` (the game's RNG) and ends with
  lastFidget = now + random(0, f) · 0.5 − f · 0.25; the heroes fidget after 4.5 s or play doh/yeah (+0x53dc/+0x53de)
  once a round when the current side's player is a local human; obstacles animate; the palette's 96..103 and 112..119
  cycle; drawn limited to the marked creatures. **This is where a visible battle's RNG depends on the frames drawn.**
- doAnimations' frame interval is `(long)(speedMod · 100.0f)` computed in x87 precision (0.63 gives 62, not 63).
- playAnimation: the extent of the stack widened by 17 pixels each side, accumulated frame by frame; the walk
  sequence's delay is walk time · speed / walk frames (in double precision), others 100 · speed.
- Not reproduced (refused, counted): a frame of a sprite that lacks it, a null picture the original dereferences (a
  town without a gate or back wall picture, a spell effect shown without its sprite), a count box neighbour outside
  the cells, an effect placement the code leaves uninitialised.

`combat_window.*` — TCombatWindow: the border, the chat line (CCombatChatEdit) and text, the bar (control: seven
buttons, the rollover line as the combat log with its two scroll buttons; placement: wait and done), the hero panels
(1/721, 135) and creature panels (full at 267, spells only at 429). The bars' and panels' widgets are not in the
window's m_widgets (only the border, the chat line and the chat text are): they are reached by the linked list only.
combatMessage: a passing line shows unless kept lines are younger than 3 s (urgent ones always); a kept line with a
'\n' stays one line when it fits the rollover in one row, else becomes two; at most two kept lines show.
CreaturePanelValuesOf reads the stack as the panel does (canShoot, the better attack of a shooter, defense with
defending set, morale and luck clamped, the count override, the spell deque's last three).

Left for the next block: the animation sequencing inside the logic (the visible branches of moveTo/walk, doAttack's
attack/wince/death sequences, rangeAttack's missiles — animateMissile, shootMissile family —, castSpell's effects,
processDeath's fades, the heroes' casting animation), the combat log's texts (damageMessage, the spell and morale
messages), the cursor and the stack info / spell popups, the hero panel's values from the logic (HeroPanelValues:
the hero luck/morale bonus and max mana ports exist), the options and results windows, the tactics phase's view
(placement shading through updateGrid's setupGrid branch: ported, not yet diff-tested with the image's search array).


## The visible battle (`battle_view.h`, `src/h3/ui/combat/combat_view|sequences|missiles|manager`, 2026-10-30)

Tests: `Diff_CombatSequence_Move` (green, H3_FULL 370/370), `Diff_CombatSequence_Attack` (in progress, opt-in with
`H3_ATTACK_SEQUENCE=1`: logs 54/55, state 44/55 on the sample). Both are modes of `ScreenTest` in
`tests/difftest/diff_combat_screen.cpp`: the image's function runs in a visible battle on the UI stand, ours with a
`CombatView` over the same battle; the battle's bytes (DiffWorld, the screen's own fields skipped), the combat log's
lines (TCombatWindow::combatMessage hooked), the RNG, the clock reads, the blits and the screen are compared.

The logic draws through `combat::BattleView` (Battle::view; `Shown(b)` a view and not hidden, `Runs(b)` hidden or a
view). The calls are the original's at its points: army::setupAnimation / playAnimation, drawFrame, the extent, the
stacks' samples, the waits, the texts (damageMessage and the formats of GENRLTXT.TXT), and one call per drawing-only
sequence (powEffect's frames and settle, the flap loop, the drawbridge, the resurrection, a missile). Where a visible
branch is not ported the logic runs as in a hidden battle; with `BattleView::strict` (the tests) it refuses instead.

Ported with their visible branches: army::walk / endWalk / walkTo / turn(animate) / fly / flyTo / teleport /
teleportTo, combatManager::lowerDoor (the search array's gate too, which the hidden path skips) / raiseDoor in
testRaiseDoor, checkObstacleAttacks with checkFireWall / checkLandmine / applyMoatDamage (the walk sample stopped and
restarted, modifySpellDamage's printResult message), powEffect 0x468990 (all of it), resurrect's frames,
checkRebirth's sample, resetCyclingCreatures 0x479de0, checkChangeSelector (updateGrid with the setup), getControl's
visible part in setNextArmy, resetMouse, open's visible steps (battle%02d.wav = Range(1, 8) - 1 before the setup,
the tactics side's hero flag, the placing side, combat%02d = Range(1, 4) before resetCycleTimers), army::doAttack
(the attack sequence by direction, the damage messages, doMultiHeadAttack's message, computeAttackerBonus' hatred and
death blow messages with the effect), checkLuck's sample, message and effect, doFireShield, rangeAttack (the turns),
animateMissile / getMissileStartingPosition / shootMissile / shootAnimatedMissile (the enchanter's magic arrow).

Found on the way:
- The hidden army::fly never calls removeArmyFromGrid (it is inside the visible branch): the flyer's old cells keep
  it in a hidden battle; the visible one clears them.
- The image's loadPlaySample is __fastcall (ECX the name), waitEndSample __fastcall with `ret 8`, launchSample
  `ret 4`: stubbing them with a plain `ret` unbalances the stack and the callers come back with ebx/edi changed.
- The stand's image sprites: a sequence index read past the valid range or a stale attack sequence (army +0x02 with
  +0x00 set) crashes powEffect; the tests clear the pending hits and keep stacks whose sprites have the sequences.

Ported later (2026-11-01, the next section): castSpell's visible branches, the rays, the clouds, doPostAttack's
messages, makeCreaturesVanish's fizzle, the info panels' values, the results and options windows, the spell book in a
battle. The melee clock reads that differed were the stand's stub of GameTime::delay (lifted around the image's calls).

The combat manager (`combat_manager.*`, used by h3_game): combatManager::main (doAnimations, the auto-combat
interruption, CombatMain with the human's processCombatMsg as LoopInputs::human), processCombatMsg's field click,
buttons (auto, defend, wait, retreat and surrender with their dialogs, the spell book through the host with the
target clicks collected and replayed into InitiateSpell, the end of the placement), mouse moves (updateMouseGrid,
checkChangeHighlighter, getCommand, the attack directions and pointer, the hint line) and keys (F5..F8, the log's
scroll, F for the faerie dragon, T to view the stack); combatMessage(command) without the estimates.

## The rest of the combat screen (`combat_spells|combat_bolts|combat_results|combat_options`, 2026-11-01)

Tests: `Diff_CombatSequence_Spell` (mode 5 of `ScreenTest`: the image's castSpell in a visible battle and ours with the
view; H3_FULL state 257/257, logs 257/257, screens 400/400, every spell run incl. Earthquake and Clone), `Diff_CombatSequence_Attack` (no longer opt-in: H3_FULL
215/215), `Diff_CombatResultsWindow`, `Diff_CombatOptionsWindow` (`diff_combat_results.cpp`, the screens' stand).

castSpell's visible branches (`h3/combat/cast_spell.cpp` through `BattleView`, the drawing in
`h3/ui/combat/combat_spells.cpp`):
- The hero's cast frames: the cast point from g_combatHeroSprites (+4 x, +8 y, +0xc the spell frame; x - 43 on the
  left, the right hero's picture width - x + 693; y - 19), the cast sequence (4) up to the spell frame before the spell
  and from it to the end after, each frame 100 ms; a creature casts from its middle. The cast sample
  (launchSample(traits->m_sample)), the Magic Mirror's effect over the first target when redirected.
- showSpellMessage (a creature's curses name the target: Age with the hit points lost, `float(origHP) *
  poisonPenalty + 0.95f` truncated less the hit points; its other spells name the acting stack; an artifact's cast
  names the Angelic Alliance or the Armor of the Damned, another spell reads the artifact table by the spell's number;
  a hero's names the hero), the resistance (MagicRes.wav, text 190, effect 78), modifySpellDamage's message.
- The missiles (Magic Arrow, Ice Bolt with IceRayEx.wav, Disrupting Ray: shootAnimatedMissile from the cast point),
  lightning (effect 1, 10 ms), showMassSpell's frames (the marked stacks' winces or deaths as long as the longest),
  Stone's grey and Bloodlust's red tints (the palette effect by tenths, 100 ms), Armageddon's sheet tiled over the
  field, the area spells (the effect at the hex, the damage message of one victim or the spell's damage without a
  target and every death), Death Ripple's and Destroy Undead's messages (before / after showMassSpell), Teleport's
  fizzle over 800 x 556, Remove Obstacle's (the obstacle's drawing extent) or its replacement effect, the walls' and
  mines' effects at the cell (the mines with their samples), the familiars' channel (texts 112/113, MagChDrn/MagChFil,
  effects 76 and 75 at hexes 0 and 16), checkChangeSelector at the end.
- addArmy's loadResources and fizzle (75 ms) for the summoned elementals (with their message, text 676) and the
  clone's 16-frame slide out of its source; army::initClean reads the clock (addArmy, the elemental's prototype).
- Earthquake: the shake (the screen grabbed into the saved battlefield, drawn back by g_earthquakeShakeOffsets, 3 x 15
  steps of speed * 15 ms) and SGEXPL.DEF over each wall hit, the walls damaged at the blast's frame 5 (a blast with
  fewer frames damages nothing: the original's).
- doBolt (`combat_bolts.cpp`): the original computes on the x87; the port calls fsin, fcos and fpatan by inline asm
  and stores floats where the original does, so the pixels and the RNG's rolls (the wander, the forks, drawBolt's
  unused `random(7, 12)`) match. Chain Lightning: the first strike's flash (effect 37), then a bolt per strike (9 to 2
  pixels, segments of a tenth of the way within 8..30), the hero's "doh" when one of the first three hits its own
  side, the damage message of the base damage through the caster's hero. The shooters' rays: green (Arch Magi), white
  (Beholders, Evil Eyes, Psychic and Magic Elementals), else raw colour 0 (black).
- army::rangeAttack's clouds (the Magog's Fireball, the Lich's Death Cloud: the effect over the target's middle, 50 /
  100 ms a frame), doPostAttack's messages and effects (life drain 362..365 with effect 74, death stare 119/120 with
  effect 80, the thunderbirds' lightning 368 with the damage message and effect 1, the rust dragons' acid with effect
  81), makeCreaturesVanish's fizzle (speed * 150 ms).

The test stand's notes: the image's GameTime::delay is stubbed by AttackStand (the hidden tests' pause between Chain
Lightning's strikes); the visible tests lift it around the image's call. A probe of our hidden port on a copy keeps the
image from the casts it would fault on (a missing target, a creature's resurrection without a hero); the summons and
the mass damage spells need the side's hero (their messages read its name). H3_CLOCK_TRACE prints the image's clock
reads by caller; H3_CLOCK_LIMIT stops a run past 2 million clock reads, H3_HANG_WATCH prints where the image's
cast hangs after 20 s.

The windows: TCombatResultsWindow (`combat_results.*`; doVictory opens it for the local human winner with the
experience, else, unless playing solo, for the loser: `BattleResult::windowSide`, 2 when nobody won) with
g_combatResult and its music; TCombatOptionsWindow (`combat_options.*`) over g_config with combatSystemOptions' redraw
(writePrefs is the host's: h3_game does not write the registry). The spell book in a battle is the hero screen's
TSpellbookWindow in the combat context (the host's); viewSpells' checks run before it (SpellBookOpens) and its
artifact messages are formatted. The info panels show under the pointer with the creature info level
(HeroPanelValuesOf: getPrimarySkill's clamps, getMorale / getLuck clamped, the mana and getMaxMana). The Shackles of
War's refusal of a retreat or surrender is a message (341 / 342 with the side's hero) and the stack acts again.

Left: combatMessage(command)'s damage estimates (getEstimatedDamage 0x4933d0 and formatRounded 0x493650 have no
decompiled body; the plain attack line is shown), extendedDialog for Eagle Eye's and the loot's pages (h3_game shows
a message with the first three icons), the Magic Mirror's redirection in the visible test (a mass cast with a second
hex reads a null stack in the original), Berserk past expert in the visible test (g_berserkRadius read past its
table gives a radius the original walks for hours), keepAttack's
archer, the tactics view's shading.

## The combat screen's input (`combat_manager.cpp`, test `Diff_CombatInput`, 2026-11-13)

`Diff_CombatInput` (mode 8 of `diff_combat_screen.cpp`'s ScreenTest, the steps in `diff_combat_input.cpp`): on the
random visible battles of the screen tests, the image's TCombatWindow (at +0x132fc) and ours, then random messages
through the image's combatManager::processCombatMsg GOG 0x474d80 and ours (`CombatManager::ProcessMessage`): mouse
moves over the cells, the heroes' and towers' rectangles and the bar, the keys, right clicks on the field and on the
window's widgets, the lit buttons (getControl's rules), the field's select. Compared after each message: the whole
combat manager (`DiffWorld`, with the mouse hexes' background lanes and the grid's last shades), the heroes, the
dialogs' texts, the pointers (the manager's and the windows' in one list), the windows the manager opens, the log's
state, the panels' shown flags, the RNG and the clock; the screen and the blits at the end. Ours runs first: where it
refuses (a state the original faults on) the image is not run. The image's modal parts are trapped at their call
sites: viewSpells' TSpellbookWindow (constructor, doModal, destructor), combatSystemOptions' doModal (its window is
built on both sides), viewArmy; writePrefs returns (the registry). The stand needs initializeHelpText (GOG 0x5b98b0)
and the four fonts.

Found and fixed (each by the test):
- the info panels were never drawn by our drawFrame (no CombatWindowHost): `CombatWindowLink`;
- getControl's buttons were h3_game's code: `CombatControlButtons` (h3_game calls it), the retreat's escape tunnel
  read through town::hasBuilding(17, second) with the masks (h3_game read `built`);
- the log's scroll up is keypad 8 (0x48) in the exe's key table, not 0x4a (homm3-decomp's KEYCODE_KP_MINUS);
- the F key looked for creature 0x84 (Azure Dragon) instead of the Faerie Dragon 0x86, and needed charges > 0
  where the original takes any non-zero m_hasSpell;
- checkSetMouseDirection's pointer is set only when the direction changes (ours set it on every move);
- setCombatGrid runs setupGridForArmy(current stack) (not updateGrid), the field's select on the spell book follows
  doCommand's COMBAT_COMMAND_SPELL_BOOK arm (the placement, the "spell already cast" message, the panels hidden, the
  pointer), the view-army select sets the pointer and needs a cell of the field;
- combatMessage(command)'s BOMBARD_WALL and CREATURE_SPELL arms (getCreatureSpellMessage: the casters' cursor lines)
  were missing; a bombard target that matches no wall leaves g_text as it was (ours: the last line formatted there);
- a stale highlighter on a cell without a stack: the original marks the redraw at a negative index (a write into
  +0x13feb); ours refuses instead of going on;
- the visible branches of the logic the end of the placement runs: resetRound's "round" line (413) and the
  obstacles' dispel effect, army::resetRound's poison (Poison.wav, showSpellMessage, powEffect 0x43 - the port passed
  -1), army::newTurn's regeneration (Regener.wav, 371/372, effect 79), chooseFaerieDragonSpell's "press F" line (the
  exe's English formats 0x660ad0 / 0x660aac).

Stand notes: the dead stacks past stackCount get no troops (a poisoned corpse with troops shows the pow effect
without its sprite: the original faults); a catapult needs its side's hero (isComputerArmy reads the hero's
Ballistics); the hero panel's portrait must be in akHeroTraits (past it the original copies a garbage name and
faults); the end of the placement only when every stack's sprite has the sequences powEffect reads.


## The combat screen's UI test rows (2026-11-14, round `uitest2-combat`)

- doBolt: both callers pass splitFrequency 0 (asm 0x43f5be rays, 0x5a64ef Chain Lightning); the forks and the
  spectrum colours are tested directly (Diff_CombatScreen_Primitives). A bolt whose ends meet after the clamps divides
  0 by 0 in resetBoltAngle and never arrives (both sides loop); so does a wander above ~0.25 rad with distortAlways.
- The arrow towers (type 149 on 0xfe / 0xff / 0xfb) get army::init without army::loadResources (loadArmies GOG
  0x463600): OpenCombatScreen skips them now. They shoot through keepAttack only: animateMissile never sees a tower.
- The stand's g_pixelFormat (GOG 0x68c850) must hold the screen's RGB masks for rgBto16 (combat_ui2::Arm).
- combatManager::setCombatGrid GOG 0x479fc0 is called only by initiateSpell's area and wall spells in the exe (the
  keys' copies are inlined); Diff_CombatInput calls it directly.

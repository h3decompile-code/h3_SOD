# Paragon Ultimate Edition 3.3: notes of the AI player

How to play: [docs/skills/heroes3-play/SKILL.md](../../docs/skills/heroes3-play/SKILL.md); the plan and its rules:
[docs/paragon-plan.md](../../docs/paragon-plan.md).

## The map
- Version 31 (SoD), 144 x 144 with an underground level, difficulty 200 %, 48 towns. The player is player 1 (blue):
  no town, no resources, four heroes.
- The author's rules: only 200 %; AI Magic Mirror on, except while the army has faerie dragons; no fight needs more
  than 500 rounds, a longer one is a cheat in this map; no lucky starting save should be needed.
- Day 1 takes 40 of each resource and 35000 gold: the starting bonus is worthless.
- Story of the first days: the capital Sordwind falls in the first night. The day 3 text takes Imrich and Naelik for
  dead: their loss is the story's. Mograine and Ilriana go on.
- Most pick-ups are one unit of wood with a text: they tell where the author leads the player.

## The player's own play of day 1 (saves `111`..`111_6`, `112`)
| Save | What had happened |
|---|---|
| 111 | the start; only Imrich's and Ilriana's experience differ from `start` |
| 111_1 | Naelik has Sordwind (135,58) with 70 sharpshooters and 5 single cavaliers; Ilriana took the mirror and beat 2 death knights at (71,87) losing nothing (8 spell points), then the swan lake |
| 111_2 | Mograine (126,76): 20 peasants and 6 more |
| 111_3 | Mograine (121,76): 12 peasants, 1 champion |
| 111_4 | Mograine (117,71): champion, 11 peasants |
| 111_5 | the box's 6 dendroid guards beaten: first aid tent, no loss |
| 111_6 | Mograine (125,66): the champion alone is left |
| 112 | day 2: Naelik, Imrich and the town are gone |

## What our play of day 1 showed (2026-12-25)
The table is the recorded line, the second play of the day from `111` in one go.
Saves of the main line are kept outside the repository (`keep/` of the play folder); the beacons are the player's.

| Step | Ours | The player's beacon |
|---|---|---|
| Ilriana, 2 death knights at (71,87,1) | won, no loss, 8 spell points | the same |
| Naelik into Sordwind (135,58) | movement 1436 of 2100, the same split of the army | the same |
| Imrich, wood at (127,61) | taken | - |
| Mograine, 7 peasants at the hut (126,76) | won with the one peasant, no loss; 26 peasants | the same |
| Mograine, the swordsman at (122,76) | won, 16 peasants left; the freed cavalier joins | won, 17 left |
| Stables (121,76): the cavalier becomes a champion, movement 1377 | the same | 1377 |
| Fountain (117,71), +400 movement; the box (118,72), 2 x 3 dendroid guards | won, champion and 12 peasants left, first aid tent | 11 peasants |
| Fountain again after the fight (it works again), movement 1172 | the same | 1172 |
| Mograine, 7 crusaders at (124,65), then (125,66) | won by hand twice, the champion alone, 617 experience, movement 0; **the tent lost** | the same, the tent kept |
| Ilriana to the swan lake (72,87,1) | movement 0, 939 spell points | movement 0, 952 spell points |

Automatic combat was tried on the crusaders first: 4 wins in 7 (six openings from one save after the first run), one of
them keeping the tent. Taking that one would be picking among finished fights by their result, more than the plan's rule
on reloads allows, so the main line is the fight won by hand. The rule since: no automatic combat at all.

### The night siege (Gevrosh against Sordwind)
- The attackers: 2720 lizard warriors, 2000 gnoll marauders, 480 mighty gorgons, 1440 greater basilisks, 180 chaos
  hydras, 980 wyvern monarchs, a catapult.
- Naelik's experience in the later save, 258100, is the hit points of that whole army plus 500 for its hero: the
  player killed **everything**, the wyverns too.
- **Won in our game too** (2026-12-25, a hint): everything killed in round 232, the same 258100 experience, the
  sharpshooters whole; the five cavaliers and the crusader lost. How: `docs/skills/heroes3-play/battles.md`, "A siege
  as the defender"; `tools/play/paragon_siege.py` plays it.
- What Fordragon then gained, 2595, is 70 x 15 for the sharpshooters, 35 for a crusader, 10 for the pikeman and three
  times 500 for Naelik, Imrich and the town. So the player lost the five cavaliers as well and kept the crusader. (An
  earlier note took one of the 500 for five cavaliers and said that nobody was lost; our own run, 2560, corrects it.)
- The siege engine is aimed at by its second hex (120); aimed at 119 the order is refused.
- Before the hint: 250 rounds held without a loss with the wyverns blinded again and again, 72 of them killed at best.
- Gevrosh does not retreat with one hydra and the blind wyverns left.

### The second battle (Fordragon against Sordwind) and the morning
- Fordragon: 120 zealots in three stacks, 240 crusaders, 800 marksmen, 240 royal griffins, 92 champions, a siege engine.
- One volley is all there is: the sharpshooters in the far corner (184) are out of the griffins' reach in round 1 and
  shoot once; the zealots and the marksmen then kill all 70 in the same round.
- **Day 2 of ours against the player's `112`**: all 3376 map objects, 156 heroes (place, owner, army, experience, movement,
  spell points, artifacts) and 48 towns (garrison, buildings, recruits) were compared. Every computer player did
  the same. The differences: Fordragon's marksmen (112: 707 left of 800, 726 in the recorded line, 718 and 725 in
  plays before it) and his experience (he met no crusader); Mograine without the first aid tent and with the
  champion in another slot. Players' incomes read 0 in a loaded save.

### The first night, the words given (2026-12-25)
- The siege (Gevrosh): blind the wyverns, Forgetfulness on the shooters, clones of the single cavaliers, "the army and
  the clones placed so that a wyvern cannot fly in", the snipers cloned and blessed shoot the wyverns, the towers finish
  them. The siege engine is shot down at once. The cavaliers may be lost, the snipers are worth keeping.
- The second battle (Fordragon) is a losing one: no careless loss, do as much damage as possible, a few tries, no long
  search. It is the exception to "heroes do not die".

### Bugs met
- **Fixed**: the human's arrow tower (Artillery or Ballistics), the mouse over an empty hex: `SetMoat` refused a stack
  that stands off the field, and the battle was thrown away. The original writes past its array there and goes on.
  Steps: beacon `111_6`, end the turn, move the mouse over the field on a tower's turn. Test: the tower cases of
  `Diff_CombatHuman_Commands`.
- The champions at (119,76) are 40 and not to be fought. Unexplored land hides ways: `look path` answers `reached:
  false` until the hero has come near.
- **Open, ours only (the API)**: `look.objects maxCost=` answered an empty list for Naelik right after loading.

### How the computer walks (seen, 78 positions, no exception but the ties)
One-hex walkers of speed 3 against one stack of ours:
- Each goes its full speed to the cell with the shortest rest of the way, the stacks that stand now being walls.
  Among equal cells it is the one with the highest number in 6 cases of 7.
- While our stack has not acted this round (it waited), a walker whose step would end within our reach (a way of
  speed + 1 or less) does not move at all.

## Day 2 as played (2026-12-26, `tools/play/paragon_day2.py`)
All of the plan below, played twice. The second play counts: the first aid tent lived through the 520 peasants
(`tools/play/champion_battle.py`, a search some rounds ahead; the third load of the recording). The morning of day 3 against
`113` differs only in Fordragon's army (since day 1), two of Mograine's slots and the worn Spirit of Oppression. The replay
run in the original exe gives the same state. Turn to the stone from (128,72), not (129,72): 1669, else 59 more.

## The plan of day 3 (from the player's saves `113` .. `113_7`; `tools/play/paragon_day3.py` plays it)
| Save | What had happened since the one before |
|---|---|
| 113_1 | Mograine: the quest guard (133,63), the 28 boar riders (135,64), wood (136,66); he stands on (135,66), 1755 left; the champion lost, the marauder lives |
| 113_2 | the 28 peasants (140,66) and their ballista; on (137,68), 1332 left, level 4, experience 3585 (28 of it the peasants: look for the 1000) |
| 113_3 | the 12 dwarves (137,70), wood (140,72) and (140,73), the gate (138,73), the prison (137,73): Vael joins with a master genie; Mograine on (138,73), 327 left |
| 113_4 | Mograine gives Vael the ballista, the tent and the Spirit of Oppression's place (his artifacts: the catapult alone); Vael beats the 13 venomous serpents (140,78) from (139,78), 1137 left |
| 113_5 | Vael: 2 master genies (137,85) join, 30 gold; the gnoll (143,83); on (138,84), 1245 left (more than before: he visited something) |
| 113_6 | Vael splits the genies 1 1 1, takes the town (140,87) from an ancient behemoth, loses ballista and tent there; level 3; gold (138,89), (139,89); on (139,88), 240 left |
| 113_7 | Mograine buys 3 lizardmen one by one at (139,72), 330 gold; Vael on the swan lake (140,89), movement 0 |

- **The boar riders**: `paragon_peasants.py HERO=B TENT=A HURT=999 UNIT=10 HIT=0.16 CHARGE=25 LATE=25 GUARD=60 TEMPT=0.5 LOSS=1 LURE=5 FAR=9`
  (TENT is then the marauder to be kept): 8 wins of 8 on copies with this and a like set, both alive in 3. The player
  lost the champion there. Play it again until the marauder lives.
- The champion, when he lives, is dismissed right there: with him Mograine loses movement in the swamp; without him the
  1755 left are the player's.
- The tent has to live until the town: each battle on the way is won with it alive or played again. After the town
  nobody needs it (the player, 2026-12-26); the machines are used up there.
- The serpents: ballista and tent may fall. The catapult alone, with the Fire Shield on it, is enough for the town (won on
  a copy at the second try).
- We end Mograine's day with 227 instead of 327 and leave the wood (140,73) for day 4; 141 are needed for the lizardmen.
- The gold beside the town is taken from (139,88) without a step: do not walk onto its cell.
- **The end of the day**: Fordragon attacks Mograine at (139,72), three lizardmen take the zealots' volleys, the marauder
  gets a turn and Mograine retreats: he waits in the tavern on day 4. Played on a copy from `113_6`, the morning of
  day 4 equals the player's `114` in everything compared (objects, heroes, towns, players).

## Days 3 to 6 as played (recorded; days 3 to 5 equal to the original, 2026-12-26)

The morning of day 7 equals the player's `117` except for one wood (left on day 3), army slots, and Fordragon, whose losses
come from the first night. The parts of each day are in `tools/play/paragon_day3.py` .. `paragon_day6.py`.
- Day 3: the boars, the stone, the peasants, the dwarves, Vael out of prison, the serpents (ballista and tent may fall), the
  town by the catapult and Fire Shield with three genies alive. New level: Earth Magic.
- Day 4: Vael hires Mograine in the tavern (142,89). Four genies, an angel and 5200 gold join him; he is shut in, attacks
  Roosha at (140,95), surrenders for 2700 and is hired again. Vael goes over the lake to the town and pays the boatmen.
- Day 5: genie out of the town, wood by the water, the lighthouse (134,78) for 500 steps more at sea, two ships.
- Day 6: Mograine splits the genies into six single ones, takes the garrison (131,81) from (132,80) (780 experience, Water
  Magic, 1859 steps left), joins them again and sails to (133,90) with 877 left. The 32 silver pegasi (133,94) give 960
  experience, 577 left. Evening: Mograine (131,98), Vael (132,97), both with no steps.
- Day 7 (recorded, saves 621 to 971; `paragon_day7.py`; the behemoths won at the 62nd recorded try, 60 lost with the
  search alone, then the way with the angel at the far edge won twice running, the first not kept: the script's check was wrong): Mograine visits the mermaids (136,102), one order only,
  each visit costs 141; Vael does not, he needs 141 steps to land. Mograine begins the exchange at (138,103)-(139,103), 213
  left: angel, six single genies, axe and Spirit of Oppression to Vael. Vael lands at (140,104) and beats two ancient
  behemoths (600 experience); evening as `117_2`, the morning of day 8 as `121` (the names are month, week, day).
- **Played again from day 3 (2026-12-26: all differences but Fordragon's matter: skills, mana, resources, units).**
  The main line: work folder `run5`, recording `rec/day1tent/day1.h3r` (outside the repository; `env6.sh` sets it up). Days 3 to 7
  now equal the player's `114`, `115`, `116`, `117`, `121` in skills, mana, wood and armies; only army slots and Fordragon differ.
  - Day 3: the learning stone (138,65) gives Mograine Water Magic. The wood (140,73): after the dwarves step back to the Fountain
    of Youth (137,68), it gives its 400 steps again after a battle; then 327 steps are left on (138,73), as the player's.
  - Day 6: the garrison's level gives Earth Magic (won at the 3rd try, the pegasi at the 52nd).
  - The old line (Wisdom, two zealots lost, five walls) is kept in `days/line_a_day8.h3r`.
- **The red dragons, nobody lost** (`tools/play/hold_lab.py`, first try on a copy, 1080 experience, losses "none" as the player's):
  the five stacks angel, 3 genies, 12 zealots, angel, 3 genies; tactics phase: angels 121 and 172, genies 137 and 155, zealots
  stay at 86. Nobody walks: a wide dragon finds room only beside the angels (`tools/play/shelter.py` lists such forms), the genies
  bless, the zealots shoot, the angels strike what stands beside them. Each order is the best of about 200 to 2000 plays on
  copies (`look.battle_search`, `hold`).
- **The battle search** (`look.battle_search`, `src/app/control/battle_lab.cpp`): copies of the battle on the screen played on by
  the ported rules, the enemy by the original's computer, dice of its own (the game's are not read: no peeking). Its next states
  agree with the real battle step by step (checked over four battles). Modes: a tree over our orders; `hold`; `plan` (the burning tactic by rounds); `place`
  (other places in the tactics phase); `next` (the states and how often). One trap met: a stack that has waited cannot wait again
  (`Battle::waitPhase`); while the search allowed it, it promised 70 % where the battle was lost each time.
- Day 8 as the player's saves tell it (both heroes also visit the star axis (142,107) and the garden (140,108)): `121_1` seven genies back to Mograine, Vael with the angel alone;
  `121_2` breastplate (142,111), shrine (142,112) teaches Fire Wall; `121_3` Vael alone beats 120 silver pegasi at (143,115)
  for 24 spell points, 3600 experience; his steps leave no room for a meeting with Mograine. `121_4` angel and artifacts to
  Mograine, who takes 11 and 1 zealots and an angel (all join; by way of the fountain (138,112), then
  (137,107), (136,107), (135,108), (135,107): 595 left as the player's); `121_5` 6 red dragons (133,108); `122` the morning of day 9.
- The 120 silver pegasi (143,115), seven stacks: the burning tactic, told by the player (also
  https://heroes3wog.net/power-of-luna-fire-wall/). The ground is magic plains, every spell is expert there: the wall takes three
  cells (the aimed one, up and to the right, two rows up; all must be free), burns 110 a cell for two rounds, 8 mana
  against pegasi. The wall right beside the angel holds all wide stacks: `chooseMeleeTarget` gives a target up when the
  front half's cell is worse than the back half's. The wall one cell further alone lets them in; both together leave 3 of 17.
  `tools/play/battle_burn.py`. The player used three walls (45 -> 21 mana).
  With three walls (`burn_three.py`): far wall at the corner nest 18, then the wall beside nest 120 or 154, then the far wall there:
  about 1 win in 200 on copies, a poor first round (over 98 health lost) is given up at once. `burn_beam.py` looked through every
  cell and wall for three rounds and found nothing better: the angel lacks some 100 health.
  **Won with 21 mana left** (2026-12-26) after some 350 real tries. The first 300 failed in the last rounds, not in the
  walls: the tree search offered "the computer plays for us" as an order and its wins came from there. What was missing: after
  the third wall the angel *waits*, strikes at the round's end and strikes first in the next round, two stacks of three gone
  before they answer. With that the orders win 2 % on copies; the start that won had 15 of 90 after the first wall.
- The 6 red dragons with nobody lost (`hold_lab.py`, five stacks, angels 121 and 172, genies 137, zealots 155): won after some 55
  tries in the recorded line; 6645 experience as the player.
- Splits in the recording of days 1 to 8: 33 through the split window, some 170 clicks and keys more than with HD's quick army keys
  (of 2840). The days stay as they are; from the next day on Ctrl / Ctrl+Shift / Shift and one click (2026-12-26).
- **The morning of day 9 equals the player's `122`**: skills, mana (Vael 22), wood 15, steps, all armies. What differs: the hero
  selected when the turn ended and Fordragon (726 marksmen for 707, 35 experience less).
- The guard's ring (Still Eye of the Dragon), the axe and the shield go to Mograine before the red dragons: without the ring
  over 45 tries of them lost too much.
- The recording of days 1 to 7 was made anew once (`--replay-remake`, needs 2dd39984): older builds had the turns' event
  records in the sums. The new file plays from the start to step 2647 with no difference. One thing the day's comparison
  with the player's saves did not look at until day 8: the secondary skills. Ours: Mograine has advanced Wisdom where the
  player has basic Earth Magic; all else is the same.
- Tries: the garrison was won without a loss at the 13th try of the recorded line, the pegasi at the first; the ways were
  found before on copies (about 20 and 60 tries).
- The same orders from one save did not give the same battle (the recorder moves the generator, see "Replaying a won fight"
  in the skill's `battles.md`). A win found on a copy shows the way, it can not be carried over.

## The plan of day 2 (prepared 2026-12-26)
From the player's saves `112`, `112_1` .. `112_3`, `113`, compared object by object, and from looks at our `day2rec`.

| Save | What had happened since the one before |
|---|---|
| 112_1 | Mograine: the 520 peasants at (129,67) beaten, he stands on (130,67), 1011 movement left; experience 617 -> 2137, level 3 |
| 112_2 | Ilriana: the quest guard (72,86,1) passed, now on the gold (75,85,1), 100 gold, 2097 movement left; she sleeps |
| 112_3 | Mograine: wood (129,64), the lone marauder (129,63) joins, wood (131,63); he stands on (132,64), movement 0 |
| 113 | the night: nobody attacks the player. Fordragon comes to (134,61), beside Mograine, behind the garrison |

Read from these:
- **The learning stone (129,70) comes before the peasants.** The experience says so: 1520 = 520 peasants + 1000. The way over
  the stone to (130,67) costs 1669 (looked up piece by piece), and 2680 - 1669 is exactly the player's 1011. He is then
  level 2 in the battle. That the stone came first and not after is the reading that fits the movement.
- **Ilriana opens Mograine's gate.** The border gate (129,66) is of the colour of the tent (72,85,1). In `112_1` the way to
  the wood is closed, in `112_2` it is open (341). The guard (72,86,1) asks for Gevrosh dead, which the siege did. So she
  goes before Mograine's second walk.
- The level-ups the player took: Advanced Archery and Expert Logistics; the primary skills came out +1 defense, +1 power.
- Left alone: the 40 champions (129,68), the 40 cavaliers (123,73), Ilriana's boots (72,83,1; liches guard them).
- `113` -> `113_1` for the end of day 2: from (132,64) he goes to the quest guard (133,63) and the 28 boar riders (135,64),
  where the champion is lost and the marauder lives. So the marauder must be had by then.

The order:
1. Save. Mograine to the stone (129,70), then to (130,67); level 2.
2. The peasants by hand. Save before it.
3. Ilriana: the quest guard, the tent (72,85,1), the gold (75,85,1), then sleep.
4. Mograine: wood (129,64), the marauder (129,63), wood (131,63), to (132,64).
5. Compare with `112_3`, end the turn, compare the morning with `113`.

**The open risk: the peasants without the tent.** Our Mograine lost the first aid tent on day 1, the player's has it. A
calculation outside the game (hit and run, one retaliation a hit, no peasant ever attacking first, jousting added as in
`AttackerBonus`; 4000 tries a case): with 7 stacks and long charges the champion wins about 3 times of 4 at defense 19 and
half the time at 18, with 5 or 6 stacks never. How many stacks they form is not known before the battle. The model has no
terrain, morale or luck and has not been checked in the game. The tent heals between the hits, which the model says
nothing of. The player on keeping the tent against the seven crusaders (2026-12-26): no exact advice, it was tries and
fighting.

**Day 1 is played and recorded anew as a whole** (the player, 2026-12-26): the replays are being worked on and the
recording's format will likely change. It starts when the format stands. What the new play does better:
- The first aid tent lives through the seven crusaders; it is then there for the peasants. The way is found (2026-12-26,
  28 wins of 42 on copies): `tools/play/paragon_crusaders.py`, `docs/skills/heroes3-play/battles.md`. Peasants that
  live are dismissed: with one in the army day 2 begins with 2200 movement instead of 2680. `tools/play/paragon_day1_end.py`
  plays all of it, to the morning of day 2.
- The crusader lives through the siege, if a place is found for him (the player kept him; not a condition).
- The wishes on the recording (`docs/skills/heroes3-play/SKILL.md`, "The recording"): the size, Shift, the keys, few comments.
Later the same day the coordinating session wrote that day 1 need not be played anew: the recording was converted to the
new format and plays to the same end. What it does not settle is the tent, which that recording loses and the peasants of
day 2 may need. Open: play anew from the crusaders on (`r12`), or go into day 2 without the tent. To be asked.
The present recording stays as it is until then, for the viewer's and the comparison's tests.

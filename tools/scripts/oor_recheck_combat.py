"""oor-recheck-combat: append the out-of-range recheck's verdict to the combat group's rows of re/audit/branch_gaps.csv.

The worklist is re/audit/oor_recheck.csv (group `combat`). Each row's proof (its note) is read for whether it depends
on a value a hex-edited map or save, or an edited .txt in a LOD, can change; the verdict is appended to the note as
`oor: structural - <why>` (the proof does not depend on such data) or `oor: checked - <evidence>` (it does, and the
hacked state was built or the data shown not to reach the block). Rows reached by the new tests leave the gap list
through the coverage report; the verdicts here are for the rows that stay. See re/notes/oor-recheck-combat.md.

  python -I tools/scripts/oor_recheck_combat.py          # rewrite branch_gaps.csv's notes (idempotent)
  python -I tools/scripts/oor_recheck_combat.py --list   # print the verdict per row, change nothing
"""
import csv
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
AUDIT = os.path.join(ROOT, 're', 'audit')

STL = ("oor: structural - compiler / STL / VC6 string code over the function's own temporaries and vectors; no value "
       "from a map, a save or a text file decides it")
SEARCH = ("oor: structural - the search array or the result vector is allocated by the code before the read (a "
          "process-wide object), whatever the battle holds")
AIVEC = ("oor: structural - the AI simulation's own creature lists and its loop guards: a list is empty or unallocated "
         "only for an army empty at construction, whose total is 0 for any counts and types; the min / sum arguments "
         "hold for any values (negative counts included)")
CONSTTYPE = ("oor: structural - the type tested is the switch arm's or the caller's constant (or the same field just "
             "tested), so a hacked creature type never enters the arm")
CONSTARG = "oor: structural - the callers' constant arguments or the function's own invariant, no file value"
GEOM = ("oor: structural - the battlefield's fixed geometry (generateMap) and the exe's static tables, no file value")
DEFS = ("oor: structural - the game's DEF / PCX files and the exe's name tables (not a map, save or .txt value); the "
        "one stack of a type outside the table a visible battle holds (-596, re/notes/uitest22-battle.md) draws "
        "ah03_.def, whose sequences 0..9 all have 1 or 8 frames, and is no shooter")
STATIC = ("oor: structural - static exe data (the creature attributes, the spell flags, the combination parts are "
          "the exe's tables; CRTRAITS.TXT / SPTRAITS.TXT / ARTRAITS.TXT do not fill them)")
HERO = ("oor: structural - every caller passes the attacking hero it has already dereferenced (the visits' "
        "currentHero, the banks' `who`, doNetCombat's leftHero); no map or save value makes the left side hero-less")
TOWER = ("oor: checked - a type-149 stack on a cell needs a hex-edited army slot of 149: combatManager::loadArmies runs "
         "army::loadResources for every group slot and row 149 names no DEF, so the original faults there "
         "(Diff_OorCombat_TowerSlot; ours refuses): no visible battle holds one, and the real towers stand on the "
         "pseudo-hexes 0xfb / 0xfe / 0xff")
SLOW = ("oor: checked - Slow (54) has the flag 0x1000 in the exe's spell table (not read from SPTRAITS.TXT) and "
        "getSpellWorkChance GOG 0x44a4d0 returns 0 for such a spell on a stack whose row has the siege weapon bit (any "
        "type, the rows outside the table too: the test reads the same row the stack's flags were copied from), so no "
        "slowed stack carries the siege bit")
NEWTURN = ("oor: checked - the arm needs a type outside 0..150 in a visible battle (!isQuickCombat); the only such "
           "stack a visible battle holds is -596 (re/notes/uitest22-battle.md: the positive rows fault in "
           "loadResources), which is immobilized by its row (flags 0x65ff58, nothing clears the bit on cursed ground), "
           "and setNextArmy (homm3-decomp cmbtmgr.cpp:1690) skips immobilized stacks before it calls newTurn")
WALLTYPE = ("oor: checked - a siege of a town whose type byte is outside 0..8 (a hex-edited map or save): "
            "combatManager::loadIcons GOG 0x463370 reads s_wallTraits[type] unchecked and passes the row's name "
            "pointers to GetBitmap816; Diff_OorCombat_SiegeTownTypes runs it for all 247 such types (see the note "
            "for the result), and ours refuses every such siege at the screen's open (WallTraits)")
OOR22 = "oor: checked - already proven against the types outside the table (re/notes/uitest22-battle.md)"
UITEST18 = "oor: checked - already proven against a hacked type-149 stack (re/notes/uitest18.md, getSpellWorkChance 0)"
FLY = "oor: checked - already scanned over every row of the GOG image (types -23000..2000, cov27)"
HEROCLASS = ("oor: structural for the shipped classes - the hero's class is a save field (hero::m_heroClass); a class "
             "whose row names a town outside 0..8 reads g_combatHeroSprites past its 9 x 2 names - ours refuses such a "
             "hero at the screen's open; the original's read is left as a follow-up (re/notes/oor-recheck-combat.md)")

# Verdicts per function (GOG address), then per block where a function's rows differ.
BY_FUNC = {
    0x0041f580: SEARCH, 0x0041fd60: SEARCH, 0x00420260: SEARCH, 0x004205d0: SEARCH, 0x00421680: SEARCH,
    0x004222c0: SEARCH, 0x004224e0: SEARCH, 0x00422b20: SEARCH, 0x004b3400: SEARCH, 0x004b3bb0: STL,
    0x00421000: ("oor: checked - CRTRAITS.TXT's spell column is atoi'd into m_hasSpell unchecked; an edited LOD's "
                 "negative count reaches the arm (Diff_CombatAi_MeleeAction's rsOor stream)"),
    0x00424120: ("oor: structural - std::sort's introsort loop for more than 16 elements: the list is built from an "
                 "army group's 7 slots (a fixed array), whatever they hold"),
    0x00526d40: ("oor: structural - std::sort's introsort loop for more than 16 elements: the list is built from an "
                 "army group's 7 slots (a fixed array), whatever they hold"),
    0x00424880: AIVEC, 0x00424960: AIVEC, 0x00424d20: AIVEC, 0x00424fb0: AIVEC, 0x00425100: AIVEC,
    0x00425260: AIVEC, 0x004253e0: AIVEC, 0x00425510: AIVEC, 0x004258a0: AIVEC, 0x00425bd0: AIVEC,
    0x004262b0: AIVEC, 0x00426300: AIVEC, 0x00426390: AIVEC, 0x00426450: AIVEC, 0x004264d0: AIVEC,
    0x004267c0: AIVEC,
    0x004369c0: "oor: structural - operator new returns NULL only on an exhausted heap",
    0x00439270: CONSTARG, 0x00439e80: CONSTARG, 0x0043a400: CONSTARG,
    0x0043d5c0: STL, 0x0043ec50: STL, 0x0043ee10: STL,
    0x0043d8b0: CONSTARG,
    0x0043d9f0: ("oor: structural - initClean zeroes the handles before every load (army::init), whatever the type"),
    0x0043e140: DEFS,
    0x0043f2c0: ("oor: structural - rangeAttack() sends every type-149 stack, a hacked one too, to keepAttack before "
                 "rangeAttack(army*) and its animateMissile"),
    0x0043f900: CONSTTYPE,
    0x00441610: CONSTARG,
    0x00441fa0: SEARCH,
    0x00442780: CONSTARG, 0x00442a50: CONSTARG,
    0x00443130: CONSTTYPE, 0x00443320: CONSTTYPE, 0x00443840: CONSTTYPE,
    0x00444510: CONSTARG,
    0x00445490: STL,
    0x00445950: "oor: structural - the callers pass validHex-tested board hexes (getCommand, the AI), no file value",
    0x00445cd0: CONSTARG,
    0x00445fd0: DEFS,
    0x00446e30: STL,
    0x00447510: STL,
    0x00447ee0: CONSTARG,
    0x00448260: ("oor: structural - only canCastSpell's / chooseSpellAction's type switches make a creature caster and "
                 "neither names the arrow tower: a hacked type-149 stack never casts, whatever CRTRAITS.TXT gives it"),
    0x00448840: CONSTARG, 0x00448ab0: CONSTARG,
    0x0044abb0: CONSTARG, 0x0044ace0: CONSTARG,
    0x0044b100: CONSTARG, 0x0044b3c0: CONSTARG,
    0x0044b960: STL, 0x0044c1c0: STL,
    0x00462a20: HERO, 0x004639f0: HERO, 0x00463c60: HERO, 0x004ad470: HERO,
    0x00463500: STL,
    0x00465330: STL,
    0x00465990: STATIC,
    0x00466010: STL, 0x00466290: STL,
    0x00467a00: DEFS, 0x00467db0: DEFS, 0x00468220: DEFS, 0x00469880: DEFS,
    0x00469a90: STL,
    0x00469dc0: CONSTARG,
    0x00469f20: ("oor: structural - the raised type is hero::getNecromancyCreature's, one of four constants (skeleton, "
                 "walking dead, wight, lich) for any Necromancy level a save holds"),
    0x0046a350: CONSTARG,
    0x0046bbb0: "oor: structural - no constructor builds the base class alone (vtable use), no file value",
    0x004702d0: STL,
    0x00472900: STL, 0x00472c30: STL, 0x00472e90: STL,
    0x00473290: CONSTARG,
    0x00473c00: CONSTARG,
    0x004740d0: ("oor: structural - setupCombat places the three arrow towers on 0xfb / 0xfe / 0xff and nothing moves "
                 "them; battle state is in no save"),
    0x00474d80: CONSTARG,
    0x00475ed0: CONSTARG,
    0x004762f0: CONSTARG,
    0x00476490: CONSTARG,
    0x00476fe0: STL, 0x004772b0: STL,
    0x00477c20: TOWER,
    0x00477ee0: STL,
    0x004782d0: CONSTARG,
    0x00478b90: CONSTTYPE,
    0x00478d80: STL,
    0x00479de0: TOWER,
    0x0047a100: ("oor: structural - addArmy adds a Clone of a cell's stack (Clone's getSpellWorkChance is 0 for type "
                 "149, a hacked one too) and summoned elementals / demons (constant types)"),
    0x0047a380: STL,
    0x004922f0: CONSTTYPE,
    0x00492840: STL,
    0x00493930: GEOM, 0x00493ea0: GEOM, 0x00494440: GEOM, 0x00495bf0: GEOM,
    0x004952b0: CONSTARG, 0x00495500: GEOM, 0x00495730: DEFS,
    0x004957b0: CONSTARG, 0x00495a10: CONSTARG,
    0x004960d0: CONSTTYPE,
    0x00496840: DEFS, 0x00496a10: DEFS,
    0x004ac580: CONSTARG,
    0x004acd70: STL,
    0x004b4a40: FLY,
    0x004e5aa0: STATIC,
    0x00523b20: CONSTARG, 0x00523bb0: CONSTARG,
    0x005270e0: STATIC,
    0x00534520: STL,
    0x0055fda0: CONSTARG,
    0x0059e900: STL,
    0x0059ec50: CONSTTYPE,
    0x0059fe30: STL,
    0x005a4970: CONSTARG,
    0x005a4bc0: DEFS,
    0x005a5c20: CONSTARG,
    0x005a67c0: DEFS,
    0x005a8950: STL,
    0x005a93a0: ("oor: structural - initiateSpell's summon arm and the AI's considerSummon (dispatched by the spell's "
                 "class in the exe's tables) pass only the spells 66..69"),
}

BY_BLOCK = {
    # moveToward: the vector was tested a few instructions before.
    0x0041f60e: CONSTARG,
    # doPostAttack: the life drain's target name (a type outside 0..150).
    0x00440d1a: ("oor: structural - the bytes show it is the attacker's own getName (`mov eax,[esi+34h]` at "
                 "0x440cf8, esi = this; `test eax,eax; jl` / `cmp eax,96h; jg` then `mov ecx,0x691210` at 0x440d1a) in "
                 "the one-vampire format, the twin of 0x440d7e: inside the CREATURE_VAMPIRE_LORD arm the type is the "
                 "constant. The target's name (a hacked type) is read before it; Diff_CombatSequence_Attack's uitest22 "
                 "stream strikes the -596 stack with Vampire Lords, Mighty Gorgons and Thunderbirds too"),
    0x00440d7e: CONSTTYPE, 0x00440fa6: CONSTTYPE, 0x00441055: CONSTTYPE,
    0x0044103f: ("oor: structural - dead = min(stares, the target's count, (m_numTroops + 9) / 10) needs 11 or more "
                 "attackers for 2 dead, also for a hacked or negative count"),
    0x00440e4e: STL, 0x00441100: STL,
    # rangeAttack's NULL targets: getArmy after hasArmy.
    0x0043fc4c: CONSTARG, 0x0043fd4f: CONSTARG,
    # walkTo: the siege weapon's speed under Slow.
    0x004420f5: SLOW,
    # attackWall: the edited CRANIM.TXT rows and the rest.
    0x0044609f: ("oor: checked - the launch point straight above the impact point needs a missile x offset an edited "
                 "CRANIM.TXT gives (army::loadResources copies the row into +0x110): Diff_CombatSequence_Wall's rcr "
                 "stream sets it"),
    0x00446232: ("oor: checked - an edited CRANIM.TXT row with no attack frames: Diff_CombatSequence_Wall's rcr stream"),
    0x00446240: ("oor: checked - an edited CRANIM.TXT row with no attack frames: Diff_CombatSequence_Wall's rcr stream"),
    0x00446249: ("oor: checked - an edited CRANIM.TXT row with no attack frames: Diff_CombatSequence_Wall's rcr stream"),
    0x004461ed: ("oor: structural - ATTACK_WALL is given by type (the catapult, the Cyclopes: getCommand, the AI); a "
                 "hacked type-149 stack never reaches a visible battle (Diff_OorCombat_TowerSlot)"),
    0x004461f8: ("oor: structural - ATTACK_WALL is given by type (the catapult, the Cyclopes: getCommand, the AI); a "
                 "hacked type-149 stack never reaches a visible battle (Diff_OorCombat_TowerSlot)"),
    0x0044635c: GEOM,
    # newTurn: the regeneration line of a type outside 0..150.
    0x00446ff3: NEWTURN, 0x00446f85: NEWTURN,
    # chooseFaerieDragonSpell.
    0x00447584: CONSTARG,
    0x00447623: ("oor: structural - setNextArmy calls chooseFaerieDragonSpell only in its CREATURE_FAERIE_DRAGON arm "
                 "(homm3-decomp cmbtmgr.cpp:1843): the type is the constant, whatever m_hasSpell an edited CRTRAITS.TXT "
                 "gives other creatures"),
    # getMoraleDescription / getLuckDescription: the static's guard and the constant creatures.
    0x0044bbb4: CONSTARG, 0x0044be6a: CONSTTYPE, 0x0044bfa9: CONSTTYPE, 0x0044c3b7: CONSTTYPE,
    # setNextArmy: the wraith's arm.
    0x00465681: CONSTTYPE, 0x00465723: CONSTTYPE,
    # processCombatMsg.
    0x0047546e: TOWER, 0x0047547b: TOWER,
    0x00475cf2: ("oor: structural - the F key acts only for CREATURE_FAERIE_DRAGON (command.cpp:1097), whose spell "
                 "setNextArmy draws from chooseFaerieDragonSpell's lottery (it returns only for m_hasSpell 0, which "
                 "the F key refuses), whatever CRTRAITS.TXT holds"),
    # resetRound.
    0x00476056: TOWER, 0x00476063: TOWER,
    # processFirstAid: the string arms.
    0x00478cfa: STL, 0x00478d3b: STL, 0x00478d40: STL,
    # showCreatureSpellError: the Ogre Mage's target.
    0x0049257c: OOR22,
    # combatMessage (combatManager): the command-dependent rows.
    0x00492e20: CONSTARG, 0x00492e48: CONSTARG, 0x00492ea5: CONSTARG, 0x00492fd3: CONSTARG, 0x00493000: CONSTARG,
    # drawFrame's obstacle frames.
    0x00494670: DEFS, 0x00494995: DEFS,
    # drawWall / drawMoatOverlay: the town type's pictures.
    0x004957df: WALLTYPE, 0x004957eb: WALLTYPE, 0x004957f9: WALLTYPE,
    0x00495a91: WALLTYPE, 0x00495ad6: WALLTYPE, 0x00495ae3: WALLTYPE, 0x00495aea: WALLTYPE, 0x00495af4: WALLTYPE,
    0x00495bae: WALLTYPE,
    0x00495a6a: GEOM, 0x00495a77: GEOM, 0x00495a84: GEOM,
    # cycleCombatScreen.
    0x004963fd: TOWER, 0x0049640a: TOWER,
    0x0049669a: HEROCLASS, 0x0049679b: DEFS,
    # castSpell (combatManager).
    0x005a1175: UITEST18, 0x005a1182: UITEST18, 0x005a127f: UITEST18, 0x005a128c: UITEST18,
    0x005a13c1: ("oor: structural - setMassSpellInfluence marks a stack only when its getSpellWorkChance roll passes; "
                 "the chance is 0 for type 0x95 (a hacked one too) for every spell of this case"),
    0x005a13ce: ("oor: structural - setMassSpellInfluence marks a stack only when its getSpellWorkChance roll passes; "
                 "the chance is 0 for type 0x95 (a hacked one too) for every spell of this case"),
    0x005a200b: OOR22,
    0x005a4d37: DEFS, 0x005a4d69: DEFS,
    0x0059f5a4: CONSTTYPE,
    # combatMonsterEvent: the elementals' flag read twice.
    0x004ac7aa: CONSTARG,
    # doCombat: the remote defender's strings and the globals.
    0x004ad9aa: STL, 0x004ad9b0: STL,
    0x004ad574: "oor: structural - g_goSoloTest is 0 in .data and nothing stores to it",
    0x004ae2dc: "oor: structural - g_highMemBuffer is 5 or oldmain's 8000, never 900..2900",
    # The arrow tower's tint in castSpell's single-target arms, the doPostAttack strings.
    0x004410d8: STL, 0x004410de: STL, 0x004412c6: STL, 0x004412cc: STL, 0x004412df: STL,
}

MARK = ' [oor-recheck-combat] '
# Rows whose reason changes with the recheck.
RECLASS = {0x00440d1a: 'dead', 0x00446f85: 'unreachable'}


def verdict(func, block):
    if block in BY_BLOCK:
        return BY_BLOCK[block]
    return BY_FUNC.get(func)


def main():
    work = [r for r in csv.DictReader(open(os.path.join(AUDIT, 'oor_recheck.csv'), encoding='utf-8'))
            if r['group'] == 'combat']
    keys = {(int(r['func'], 16), int(r['block'], 16)) for r in work}
    # newTurn's visible sibling (0x446f85: the one-troop line) gets the same proof.
    keys.add((0x00446e30, 0x00446f85))
    missing = [k for k in keys if verdict(*k) is None]
    if missing:
        for f, b in sorted(missing):
            print('no verdict: %08x %08x' % (f, b))
        return 1
    if '--list' in sys.argv:
        for f, b in sorted(keys):
            print('%08x %08x %s' % (f, b, verdict(f, b)[:100]))
        return 0
    path = os.path.join(AUDIT, 'branch_gaps.csv')
    with open(path, encoding='utf-8', newline='') as fh:
        rows = list(csv.DictReader(fh))
        fields = list(rows[0].keys())
    done = 0
    for r in rows:
        k = (int(r['func'], 16), int(r['block'], 16))
        if k not in keys:
            continue
        v = verdict(*k)
        note = r['note'].split(MARK)[0].rstrip()
        r['note'] = note + MARK + v
        if k[1] in RECLASS:
            r['reason'] = RECLASS[k[1]]
        done += 1
    with open(path, 'w', encoding='utf-8', newline='') as fh:
        w = csv.DictWriter(fh, fields, lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    print('oor-recheck-combat: %d of %d rows annotated' % (done, len(keys)))
    return 0


if __name__ == '__main__':
    sys.exit(main())

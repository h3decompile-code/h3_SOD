# spells8: Sacrifice's corpse slot outside 0..20 (CMB-F04)

## The original
combatManager::findResurrectionTarget GOG 0x5a3cc0 (homm3-decomp src/spells.cpp:2436). The corpse loop
(0x5a3d7c..0x5a3da8):

    movsx edx, byte [esi+edi+20h]     ; m_deadArmySide[i]
    movsx eax, byte [esi+edi+2Eh]     ; m_deadArmySlot[i]
    eax = edx*21 + eax                ; flat index, signed
    ebx = this + 0x54cc + eax*0x548   ; &m_armies[0][0] + flat
    cmp edx, side / jne next          ; the record is read (flags +0x84) only for the caller's side

No range check on the slot and no check of m_bodiesInHex against 14. So a side-1 corpse with slot -21..-1 is side 0's
stack 21+slot (and a side-0 slot 21..41 is side 1's); validSpellTargetArmy and the caller then work on that stack.

## The port
src/h3/combat/cast_spell.cpp FindResurrectionTarget refused any slot below 0. Now the corpse is
StackRef{flat / 21, flat % 21} for flat in 0..41, as CellStack / FlatRef already do for cells.

Kept as refusals (verdict: memory the port does not hold): flat outside 0..41. The record then lies at
combatManager+0x54cc+flat*0x548: flat -15..-1 inside m_cells (+0x1c4..0x5394) and the fields up to m_armies, below -15
before the object, 42..148 past m_armies (towers and beyond). The port keeps none of that as an army record.
Also kept: the double-wide corpse's other half at hex 187 / -1 (m_cells[187] is m_moatOn and the gap after it,
m_cells[-1] the fields before the cells) - not seen in these stands.

## Same pattern elsewhere (not changed here, follow-up candidates)
- DemonicTarget src/h3/combat/battle_loop.cpp:376 (findDemonicResurrectionTarget GOG 0x5a3e40, same m_armies[side][slot]
  arithmetic) refuses slot < 0 or >= 21 instead of mapping the flat index.
- spell_hints.cpp:187 (getFailureReason's corpse) and combat_screen.cpp:1309 (corpse drawing) refuse the same way.

## Tests (2026-12-14)
- Branch H3_FULL: Diff_CombatHuman_Spells (Sacrifice pairs 15), AreaSpells, SpellHints, CreatureSpellError,
  CombatAttack_CastSpell, CombatAttack_ValidSpellTarget, CombatSequence_Spell: pass. 1141 refusals left: 30 / 23 / 1,
  each a flat index outside 0..41.
- Freeze H3_FULL, the same 7: 7 passed.
- Diff_E2E_HumanSpells H3_FULL: shards 2, 3 pass (refusal only ai_hire.cpp:288); shards 0, 1, 4 gave no result in
  45 min and again in 120 min (no output at all). Real dead lists hold slots 0..20, for which the new code returns
  the same stack, so the change cannot alter a game: a pre-existing H3_FULL length/hang, left for later.
- h3_unit x86 125 passed, x64 115 passed (8 skipped).
- Sampled suite, branch (-Workers 2 -HangMinutes 45): 651 passed, 0 failed, 7 skipped, 2 order-dependent; h3_unit 125.

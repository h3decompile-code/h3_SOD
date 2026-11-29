# The town as the human player uses it (h3/town/*)

Reference: the original English GOG exe; ENG HD addresses (what the tests use) in parentheses. Source read first:
homm3-decomp's `src/town.cpp`, `castle.cpp`, `townmgr.cpp`, `recruit.cpp`, `hillfortwindow.cpp`, `tradpost.cpp`,
`game.cpp` (viewArmy), `armygrp.cpp`; every function was checked against the asm (`dumpbin /disasm` of the GOG exe).

## Modules
| File | What |
|---|---|
| `town_rules.*` | hasCapitol, canEverBuild, getBuildCost(types, amounts), upgradedDwellingID, destroyExtraCapitol, updateShipyard, the hall page (townManager::setupCastle) |
| `recruit.*` | the recruit dialog of a town's dwelling (recruitUnit: constructor, update, main's select / maximum / accept), armyGroup::canJoin / getNumArmies, town::getArmy |
| `upgrade.*` | isBaseCreature / upgradedCreatureType with Complete's RoE check, getUpgradeCost, game::viewArmy's upgrade and dismiss, the Hill Fort |
| `market.*` | the marketplace family: the entries, doMarket's window opening, the five windows' handlers |
| `town_services.*` | the blacksmith, the mage guild's spellbook, the tavern, the shipyard, buyBuild / buildObj, the hall's Grail |
| `strips.*` | setArmyCommand and doCommand: merge, swap, split, the hero into / out of the garrison, the heroes swapped |
| `transformer.*` | the Necropolis skeleton transformer (doSkeletonTransformer, creatureClick, allCreatures, sacrifice, exitClick) |

## How the windows are tested
The human actions live in window handlers. The tests call the image's handler (or the function that opens the
window) on fake objects: a `FakeWidget` (a buffer whose vtable is all no-op `ret 4` thunks, slots replaced where the
argument count differs: drawWindow +0x14 `ret 0xc`, doModal +0x18 sets g_windowManager's dialogReturn), with the
non-virtual screen calls entry-patched (heroWindow::broadcastMessage, normalDialog, the windows' update functions,
CAdvPopup::windowHandler returning 0, the mouse manager, updateScreen, pollSound). Constructors of `new`ed windows are
entry-patched to give the memory the fake vtable (their scalar deleting destructor then does nothing). g_windowManager,
g_townManager, g_mouseManager, g_systemPalette and g_recruitWindow get fake objects for the test's duration.

## Findings (ported as the original has them)
- armyGroup::swap moves the source's count through a `short`: a stack above 32767 swapped into another slot is
  truncated (sign-extended).
- doBlacksmith subtracts all seven cost entries of the war machine from the GOLD (`m_resources[6] -= cost[i]`).
- The blacksmith window's buy button checks the LOCAL player's gold and the viewed town's visitor (not the hero passed
  in; with no visitor and enough gold it reads through NULL).
- recruitUnit::main's accept with nothing to buy and a second creature offered (an upgraded dwelling) still calls
  armyGroup::add with 0: an empty slot gets the creature type with count 0.
- A war machine bought through recruitUnit: the catapult gives no artifact but is paid for.
- The recruit dialog's stock for an upgraded dwelling is the upgraded level's (recruits[7..13]); both creatures share
  it.
- THillFortWindow::recalculate keeps an empty slot's old state; its cost uses `float(cost) * factor[level]` truncated
  (level 0: free). Creature type -1 reads the record before the creature table: town -1, level 0 (static data).
- Complete's isBaseCreature / upgradedCreatureType: no upgrade for the elementals 112..115 on an RoE map; creatures
  122..128 have town 8 and level -1, so g_dwellingType is read flat (town * 14 + index).
- game::viewArmy offers the town's upgrade only when the creature's town type is the town's and an upgraded dwelling
  of that creature is built or included; a hero's creature-upgrade specialty (type 6) overrides it. The window greys
  the button when the current player lacks a resource; viewArmy itself pays without checking.
- setupCastle's canBuy uses g_netLocalGamePos's resources, not the owner's (as canBuy everywhere).
- The marketplace's rates: each value rounded to a float, the integer by _ftol (low dword of the 64-bit truncation:
  infinity gives 0 and the original then divides by it: count 0 trades, a creature or artifact costing 0, are refused
  by the port). The sell-artifact rate of a backpack slot reads backpack[slot - 18] WITHOUT the window's start, but the
  sale removes backpack[(start + slot - 18) % count]: with the backpack scrolled the price is another item's. The
  backpack arrows recompute the rate whatever is selected.
- handleMageGuildClick: a declined spellbook prompt leaves without opening the guild.
- doCommand's merge into another strip moves the destination to the first slot of the same creature (if any).
- moveHeroFromGarrison refuses with 8 heroes or a garrison hero without troops (town::getArmy is the hero's army).
- The skeleton transformer's g_deathCreature maps every creature 0..144 to the skeleton except the eight dragons
  (26, 27, 82, 83, 110, 111, 132..135: the bone dragon); a bone dragon put in becomes a skeleton. moveAllArmies
  dismisses the source stack even when armyGroup::add found no room (the stack is lost).
- The Portal of Summoning's recruit dialog is the army constructor (source -1) over the town's army and portalCount.
- town::destroyExtraCapitol clears the capitol from +0x158 without rebuilding the included mask.

## Not reproduced (refused)
- Market trades whose rate is 0 (the original divides by zero), selling or buying an empty slot (the record before the
  table), a give with nothing selected but a slider amount (the original writes resources[-1]).
- destroyExtraCapitol with a hero standing on the town (RefreshMapItemAppearance's refusal).

## Not diff-tested on their own
The tavern (doTavern's window: the hire button's rule is ported; the hire is town::hire and the special building
effects, both tested elsewhere), the shipyard purchase (townManager::main's arm: createBoat, buildObj(20) and a fixed
1000 gold / 10 wood of the local player), buyBuild's payment and buildObj, the hall's Grail, TBlacksmithWindow's buy
button and TViewArmyWindow's upgrade button (the widget constructors).

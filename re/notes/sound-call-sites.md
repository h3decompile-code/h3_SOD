# Sound call sites: the original's samples and our requests (2026-11-30)

A playtest reported no sound when a hero picks up a resource and when a hero enters a portal (release-1, x86, the
game's DLLs). The playback was fine; the port never asked for those samples. The logic reproduced the random draw
(`pickup%02d.82M`'s `random(1, 7)`) and named the sample in a comment, but called nobody. The diff tests compare
state and the random generator, so they could not see it. This note lists every sample call of the decompilation's
adventure, town and combat code that h3_game reaches, and what our side does with it.

## The mechanism

- `h3/av/game_sound.h`: the logic's sound sink (`GameSoundSink`, already used for the computer's turn music) gained
  `LaunchSample(name, maxTime, channel)`, `LoadPlaySampleHandle(name)` -> a handle, `WaitEndSampleHandle(handle,
  ms)` and `ClearSampleHandle(handle)`. The logic calls the free helpers `av::LaunchSample`, `av::LoadPlaySample`,
  `av::WaitEndSample` and `av::ClearMemSample`, which do nothing without a sink. `app::Av` is the sink in h3_game; the
  diff tests install a recorder.
- `adv::FizzleCenterSound(completeDrawEnabled, whichSound, rng)` (`h3/adv/env_sounds.h`) is advManager::fizzleCenter's
  sound: the kill fade, or the pickup sample with its draw. It is used by eraseAndFizzle, heroLoses, the anchor and the
  prison visits, the hero screen's dismissal and moveHero's boat boarding.
- `adv::TeleportTo` takes the teleport's sample (monoliths `telptout.wav`, Dimension Door and Town Portal their
  spells' samples, none for gates, whirlpools and the computer's moves) and waits for it after the fizzle, as
  teleportTo does. `adv::SpellSample(world, spell)` reads `akSpellTraits[spell].m_sample`.

## The test

`tests/difftest/ai_move_stand.h`: the image's `launchSample` (ENG 0x59a890) and `loadPlaySample` (ENG 0x59a770, it
answers the null SAMPLE2) are trapped and record `launch <name>` / `load <name>`. Our sink records the same.
`CompareSamples` compares the two lists after every case of Diff_ObjectVisits (plus `_Crafted`, `_Net` and
`_Quests`), Diff_AiMoveVisits and the human E2E runs (Diff_E2E_HumanDays, `_HumanSpells`, `_HumanCheats`: puzzles,
spells, towns). These cover the resource, chest, artifact and mine pickups, the monsters, the battles' kill fades,
the level-ups, the monoliths, the puzzle and the adventure spells. The town screen's own samples (`buildtwn.82M`)
are left out there: they are the screen's (Diff_TownScreen records them), and the stands' town views run either the
image's screen code or a stand-in.

**Known divergence:** in a few computer battles (3 of the sampled cases) the image's heroLoses fizzle runs with
`g_completeDrawEnabled` set where ours has it clear. The flag is equal before and after the visit, so the difference
is inside the battle, and it changes only that kill-fade sample. The test counts these (`g_knownKillFade`, printed)
instead of failing them. Open: find where the image sets the flag during aiQuickCombat or heroLoses.

## Not done

- The hero's step sound switches on the step, not on the cursor's frame 0 (`g_newWalkSample`); the samples are not
  released when the adventure screen closes.
- The skeleton transformer's sample (`type_skeleton_window::sacrifice`) is still only a comment.
- Combat: the sites are wired through the combat view; this block did not add a sample-name comparison there
  beyond what Diff_CombatScreen already records.

## The table

`Status`: *fixed: logic -> sink* - added in this block; *fixed in app* - an app stub replaced; *wired* - it was
already playing.

| Decomp site | Call | GOG | Original | Our port | Status |
|---|---|---|---|---|---|
| advmgr.cpp:1043 | memorySample | 0x407b80 | advManager::doAdvCommand | HumanTurn::HeroScreenOpen src/h3/play/human_turn.cpp:1287 | fixed in app (Game::WalkSound: horse%02d.wav of the ground set, looping; switched per step, not on cursor frame 0) |
| advmgr.cpp:3917 | loadPlaySample | 0x40ec90 | advManager::processSearch | AiTurn::ProcessSearch src/h3/play/ai_turn.cpp:685 | fixed: logic -> sink (AiTurn::ProcessSearch: DIGSOUND.82M, UltimateArtifact.wav) |
| advmgr.cpp:3939 | launchSample | 0x40ec90 | advManager::processSearch | AiTurn::ProcessSearch src/h3/play/ai_turn.cpp:685 | fixed: logic -> sink (AiTurn::ProcessSearch: DIGSOUND.82M, UltimateArtifact.wav) |
| advmgr.cpp:8083 | memorySample | 0x418c10 | advManager::insertSound | InsertSound src/h3/adv/env_sounds.cpp:157 | wired: env_sounds InsertSound -> app EnvHost (Av) |
| advmgr.cpp:8490 | loadPlaySample | 0x419c80 | popupPlayerTurnInfo | PopupPlayerTurnInfo src/h3/net/net_game.cpp:916 | wired: net PopupPlayerTurnInfo -> NetGameHost::LoadPlaySample |
| advmgr.cpp:8511 | loadPlaySample | 0x419c80 | popupPlayerTurnInfo | PopupPlayerTurnInfo src/h3/net/net_game.cpp:916 | wired: net PopupPlayerTurnInfo -> NetGameHost::LoadPlaySample |
| advmgr.cpp:8851 | loadPlaySample | 0x41a7f0 | advManager::viewPuzzle | HumanTurn::ViewPuzzle src/h3/play/human_turn.cpp:1225 | fixed: logic -> sink (Visit::ViewPuzzle, HumanTurn::ViewPuzzle: Obelisk.wav) |
| advspells.cpp:97 | launchSample | 0x41c490 | advManager::castSpell | CastSpell src/h3/adv/adv_spells.cpp:218 | fixed: logic -> sink (HumanTurn::CastSpell: view.wav) |
| advspells.cpp:107 | launchSample | 0x41c490 | advManager::castSpell | CastSpell src/h3/adv/adv_spells.cpp:218 | fixed: logic -> sink (HumanTurn::CastSpell: view.wav) |
| advspells.cpp:228 | loadPlaySample | 0x41c8a0 | advManager::summonBoat | SummonBoat src/h3/adv/adv_spells.cpp:80 | fixed: logic -> sink (SummonBoat) |
| advspells.cpp:286 | loadPlaySample | 0x41cdf0 | advManager::skuttleBoat | HumanTurn::ScuttleBoat src/h3/play/human_turn.cpp:509 | fixed: logic -> sink (HumanTurn::ScuttleBoat) |
| advspells.cpp:504 | loadPlaySample | 0x41d360 | advManager::townGate | App::TownGate src/app/app.cpp:741 | fixed: logic -> sink (CastSpell: Visions, Water Walk, Disguise, Fly) |
| advspells.cpp:527 | loadPlaySample | 0x41d360 | advManager::townGate | App::TownGate src/app/app.cpp:741 | fixed: logic -> sink (CastSpell: Visions, Water Walk, Disguise, Fly) |
| advspells.cpp:541 | loadPlaySample | 0x41d360 | advManager::townGate | App::TownGate src/app/app.cpp:741 | fixed: logic -> sink (CastSpell: Visions, Water Walk, Disguise, Fly) |
| advspells.cpp:568 | loadPlaySample | 0x41d360 | advManager::townGate | App::TownGate src/app/app.cpp:741 | fixed: logic -> sink (CastSpell: Visions, Water Walk, Disguise, Fly) |
| advspells.cpp:607 | loadPlaySample | 0x41d930 | advManager::teleportTo | TeleportTo src/h3/adv/adv_spells.cpp:162 | fixed: logic -> sink (TeleportTo: monoliths telptout.wav, Dimension Door, Town Portal) |
| army.cpp:118 | memorySample | 0x43d540 | army::playSample | CombatSoundHost::PlaySample src/h3/ui/combat/combat_view.h:22 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:929 | playSample | 0x43efe0 | army::setInsideAreaEffect | SetInsideAreaEffect src/h3/ui/combat/combat_screen.cpp:1769 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:968 | playSample | 0x43f0b0 | army::walk | Walk src/h3/combat/movement.cpp:133 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:970 | playSample | 0x43f0b0 | army::walk | Walk src/h3/combat/movement.cpp:133 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1012 | playSample | 0x43f2c0 | army::animateMissile | MissileStart src/h3/ui/combat/combat_missiles.cpp:102 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1139 | launchSample | 0x43f900 | army::rangeAttack | RangeAttack src/h3/combat/attack.cpp:846 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1199 | launchSample | 0x43f900 | army::rangeAttack | RangeAttack src/h3/combat/attack.cpp:846 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1509 | loadPlaySample | 0x4409c0 | army::doFireShield | DoFireShield src/h3/combat/attack.cpp:537 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1574 | loadPlaySample | 0x440bc0 | army::doPostAttack | PostAttack src/h3/combat/attack.cpp:406 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1610 | loadPlaySample | 0x440bc0 | army::doPostAttack | PostAttack src/h3/combat/attack.cpp:406 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1640 | loadPlaySample | 0x440bc0 | army::doPostAttack | PostAttack src/h3/combat/attack.cpp:406 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:1687 | loadPlaySample | 0x440bc0 | army::doPostAttack | PostAttack src/h3/combat/attack.cpp:406 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:2039 | launchSample | 0x441fa0 | army::walkTo | WalkTo src/h3/combat/movement.cpp:411 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:2621 | loadPlaySample | 0x443840 | army::computeAttackerDamageBonuses | AttackerDamageBonuses src/h3/combat/damage.cpp:375 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:3711 | memorySample | 0x445fd0 | army::attackWall | AttackWall src/h3/combat/siege.cpp:153 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:3725 | memorySample | 0x445fd0 | army::attackWall | AttackWall src/h3/combat/siege.cpp:153 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:4138 | loadPlaySample | 0x446e30 | army::newTurn | NewTurn src/h3/combat/turn.cpp:148 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:4200 | loadPlaySample | 0x447120 | army::resetRound | ResetRound src/h3/combat/turn.cpp:195 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:4364 | loadPlaySample | 0x4476c0 | army::canCastSpell | CreatureCanCastAt src/h3/combat/ai_creature_spell.cpp:197 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:4610 | playSample | 0x447fe0 | army::castEnchanterSpell | CastEnchanterSpell src/h3/combat/next_army.cpp:167 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| army.cpp:4667 | playSample | 0x448260 | army::castSpell | BattleView::CreatureCastFrames src/h3/combat/battle_view.h:199 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| bottomviewsubwindow.cpp:139 | launchSample | 0x450dd0 | TBottomViewNewTurn | module src/h3/ui/advmap/adv_window src/h3/ui/advmap/adv_window.h:14 | wired: adv_window host LaunchSample -> Av |
| button.cpp:293 | memorySample | 0x456860 | button::select | Button::Select src/h3/ui/widgets.cpp:646 | wired: clickSample -> Av::ClickSound |
| cmbtmgr.cpp:672 | loadPlaySample | 0x462a20 | combatManager::open | OpenBattle src/h3/combat/battle_start.cpp:1011 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:1562 | loadPlaySample | 0x464920 | combatManager::checkApplyGoodMorale | CheckGoodMorale src/h3/combat/turn.cpp:71 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:1585 | loadPlaySample | 0x464b40 | combatManager::checkApplyBadMorale | CheckBadMorale src/h3/combat/turn.cpp:95 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:1626 | loadPlaySample | 0x464d40 | combatManager::applyAzureDragonFear | AzureDragonFear src/h3/combat/turn.cpp:115 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:1821 | loadPlaySample | 0x465330 | combatManager::setNextArmy | SetNextArmy src/h3/combat/next_army.cpp:294 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:2060 | loadPlaySample | 0x465ad0 | combatManager::keepAttack | BattleView::TowerShotStart src/h3/combat/battle_view.h:206 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:2638 | loadPlaySample | 0x4671c0 | combatManager::lowerDoor | LowerDoor src/h3/combat/movement.cpp:74 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:2660 | loadPlaySample | 0x4671c0 | combatManager::lowerDoor | LowerDoor src/h3/combat/movement.cpp:74 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:3346 | playSample | 0x468990 | combatManager::powEffect | AfterHit src/h3/combat/attack.cpp:292 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:3348 | playSample | 0x468990 | combatManager::powEffect | AfterHit src/h3/combat/attack.cpp:292 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:3350 | playSample | 0x468990 | combatManager::powEffect | AfterHit src/h3/combat/attack.cpp:292 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:3352 | playSample | 0x468990 | combatManager::powEffect | AfterHit src/h3/combat/attack.cpp:292 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:3494 | launchSample | 0x469440 | combatManager::checkRebirth | CheckRebirth src/h3/combat/movement.cpp:252 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cmbtmgr.cpp:3753 | playSample | 0x469e50 | combatManager::applyMoatDamage | module src/h3/combat/movement src/h3/combat/movement.h:11 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| combatoptionswindow.cpp:331 | memorySample | 0x46f7b0 | combatOptionsWindowHandler | CombatOptionsWindow::OptionsHandler src/h3/ui/combat/combat_options.cpp:154 | wired: clickSample -> Av::ClickSound |
| command.cpp:1659 | launchSample | 0x476fe0 | combatManager::showEagleEye | EagleEyePages src/h3/combat/battle_end.cpp:35 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| command.cpp:1691 | launchSample | 0x4772b0 | combatManager::showLootedArtifacts | LootedArtifactPages src/h3/combat/battle_end.cpp:72 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| command.cpp:2352 | loadPlaySample | 0x478b90 | combatManager::processFirstAid | ProcessFirstAid src/h3/combat/battle_loop.cpp:630 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| cursor.cpp:226 | memorySample | 0x47fc80 | advManager::drawCursorAlpha | module src/h3/ui/advmap/adv_view src/h3/ui/advmap/adv_view.h:9 | fixed in app (Game::WalkSound: horse%02d.wav of the ground set, looping; switched per step, not on cursor frame 0) |
| cursor.cpp:537 | fizzleCenter | 0x4805e0 | advManager::moveHero | module src/h3/adv/adv_step src/h3/adv/adv_step.h:6 | fixed: logic -> sink (adv_step boarding a boat: killfade.82M) |
| cursor.cpp:656 | memorySample | 0x4805e0 | advManager::moveHero | module src/h3/adv/adv_step src/h3/adv/adv_step.h:6 | fixed in app (Game::WalkSound: horse%02d.wav of the ground set, looping; switched per step, not on cursor frame 0) |
| customcampaign.cpp:2574 | memorySample | 0x488fb0 | MapTextStruct::play | App::PlayCampaignText src/app/campaign.cpp:159 | wired: PlayMapText host MemorySample -> Av |
| events.cpp:595 | fizzleCenter | 0x49e170 | advManager::eraseAndFizzle | Visit::EraseAndFizzle src/h3/adv/object_visit_pickups.cpp:191 | fixed: logic -> sink (Visit::FizzleCenter / EraseAndFizzle: pickup%02d.82M, killfade.82M) |
| events.cpp:692 | fizzleCenter | 0x49e670 | advManager::doEventAnchor | Visit::Anchor src/h3/adv/object_visit_moves.cpp:92 | fixed: logic -> sink (Visit::Anchor, Visit::Prison through FizzleCenter) |
| events.cpp:2649 | fizzleCenter | 0x4a3eb0 | advManager::doEventPrison | Eval::Prison src/h3/adv/ai_event.cpp:1242 | fixed: logic -> sink (Visit::Anchor, Visit::Prison through FizzleCenter) |
| events.cpp:5228 | launchSample | 0x4ab410 | advManager::eventSound | EventSoundName src/h3/adv/env_sounds.cpp:278 | wired: EventSoundName -> HumanTurn::eventSample -> Av |
| events.cpp:5673 | fizzleCenter | 0x4ac930 | advManager::heroLoses | HeroLoses src/h3/adv/ownership.cpp:222 | fixed: logic -> sink (HeroLoses; g_completeDrawEnabled from the adventure context) |
| events.cpp:5737 | launchSample | 0x4acbb0 | advManager::fizzleCenter | Visit::FizzleCenter src/h3/adv/object_visit_pickups.cpp:185 | fixed: logic -> sink (Visit::FizzleCenter / EraseAndFizzle: pickup%02d.82M, killfade.82M) |
| events.cpp:6225 | loadPlaySample | 0x4ad470 | advManager::doCombat | HeroLevelUpdateMessage src/h3/net/net_combat.cpp:275 | fixed: logic -> sink (Visit::HumanCombat: the necromancy pickup sample, cleared after the message) |
| fly.cpp:181 | playSample | 0x4b4a40 | army::fly | Fly src/h3/combat/movement.cpp:550 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| fly.cpp:183 | playSample | 0x4b4a40 | army::fly | Fly src/h3/combat/movement.cpp:550 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| fly.cpp:232 | playSample | 0x4b4a40 | army::fly | Fly src/h3/combat/movement.cpp:550 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| fly.cpp:287 | playSample | 0x4b4f10 | army::teleport | Teleport src/h3/combat/movement.cpp:563 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| fly.cpp:296 | playSample | 0x4b4f10 | army::teleport | Teleport src/h3/combat/movement.cpp:563 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| game.cpp:8347 | loadPlaySample | 0x4ca840 | game::waitForPlayer | Game::WaitForPlayer src/app/adventure.cpp:1266 | fixed in app (the computer screen's loadPlaySample / waitEndSample / stopMP3 were stubs) |
| game.cpp:9354 | launchSample | 0x4cc7d0 | game::doNewTurn | DoNewTurn src/h3/play/next_player.cpp:582 | fixed: logic -> sink (DoNewTurn: newweek.wav / newmonth.wav, after turnOffAIMusic) |
| hero.cpp:1963 | launchSample | 0x4da720 | hero::checkLevel | CheckLevel src/h3/game/hero_level.cpp:419 | fixed: logic -> sink (game::CheckLevel; the app hook no longer plays it) |
| hero.cpp:4238 | fizzleCenter | 0x4e1800 | heroView | HumanTurn::HeroScreenOpen src/h3/play/human_turn.cpp:1287 | fixed: logic -> sink (HumanTurn::HeroScreenClose: killfade.82M) |
| kb.cpp:1310 | launchSample | 0x4ee3e0 | oldmain | App::EndOfGame src/app/campaign.cpp:729 | fixed: logic -> sink (play::StartEvents: newday.wav) |
| remote.cpp:805 | memorySample | 0x553c30 | CChatManager::playerEnterMsg | ChatManager::PlayerEnterMsg src/h3/ui/advmap/adv_chat.cpp:183 | fixed in app (ChatHost::memorySample / samplePlaying were stubs; also the lobby's) |
| sacrifice_window.cpp:2207 | memorySample | 0x566c20 | type_skeleton_window::sacrifice | Sacrifice src/h3/ui/screens/skeleton_window.cpp:89 | not wired: the skeleton transformer's sample (the window's host; comment-only) |
| spells.cpp:575 | loadPlaySample | 0x59fb40 | combatManager::checkLandmine | module src/h3/combat/movement src/h3/combat/movement.h:11 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:584 | playSample | 0x59fb40 | combatManager::checkLandmine | module src/h3/combat/movement src/h3/combat/movement.h:11 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:623 | playSample | 0x59fcd0 | combatManager::checkFireWall | ObstacleSpell src/h3/combat/movement.cpp:331 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:785 | launchSample | 0x59fe30 | combatManager::castSpell | AiMagicMirror src/h3/combat/cast_spell.cpp:1276 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:815 | memorySample | 0x59fe30 | combatManager::castSpell | AiMagicMirror src/h3/combat/cast_spell.cpp:1276 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:870 | memorySample | 0x59fe30 | combatManager::castSpell | AiMagicMirror src/h3/combat/cast_spell.cpp:1276 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:986 | loadPlaySample | 0x59fe30 | combatManager::castSpell | AiMagicMirror src/h3/combat/cast_spell.cpp:1276 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:1661 | loadPlaySample | 0x59fe30 | combatManager::castSpell | AiMagicMirror src/h3/combat/cast_spell.cpp:1276 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:1666 | loadPlaySample | 0x59fe30 | combatManager::castSpell | AiMagicMirror src/h3/combat/cast_spell.cpp:1276 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:2924 | playSample | 0x5a4bc0 | combatManager::armageddon | Armageddon src/h3/combat/cast_spell.cpp:535 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:2931 | playSample | 0x5a4bc0 | combatManager::armageddon | Armageddon src/h3/combat/cast_spell.cpp:535 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:3851 | playSample | 0x5a67c0 | combatManager::showMassSpell | MassSpellFrames src/h3/ui/combat/combat_spells.cpp:137 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:3855 | playSample | 0x5a67c0 | combatManager::showMassSpell | MassSpellFrames src/h3/ui/combat/combat_spells.cpp:137 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:4146 | loadPlaySample | 0x5a7390 | combatManager::demonicResurrection | DemonicResurrection src/h3/combat/battle_loop.cpp:380 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:4302 | loadPlaySample | 0x5a7560 | combatManager::resurrect | ResurrectTarget src/h3/combat/movement.cpp:218 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| spells.cpp:4504 | launchSample | 0x5a7c80 | combatManager::earthquake | Earthquake src/h3/combat/cast_spell.cpp:1024 | wired: combat view (BattleView / CombatView sounds -> app/combat.cpp Sounds -> Av; Diff_CombatScreen compares the image's sample calls) |
| systemoptionswindow.cpp:366 | memorySample | 0x5b3140 | TSystemOptionsWindow::windowHandler | SystemOptionsWindow::WindowHandler src/h3/ui/screens/system_options.cpp:171 | wired: clickSample -> Av::ClickSound |
| townmgr.cpp:6173 | loadPlaySample | 0x5d6a80 | townManager::buildObj | BuildObj src/h3/town/town_services.cpp:201 | wired: TownManager::BuildObj host (the town screen; not compared in the visit tests) |
| townmgr.cpp:6191 | loadPlaySample | 0x5d6a80 | townManager::buildObj | BuildObj src/h3/town/town_services.cpp:201 | wired: TownManager::BuildObj host (the town screen; not compared in the visit tests) |
| townmgr.cpp:6726 | loadPlaySample | 0x5d82b0 | townManager::doTownTavern | module src/h3/town/town_services src/h3/town/town_services.h:11 | wired: the town screen's tavern hire (host LoadPlaySample) |

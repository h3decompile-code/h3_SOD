"""Maps every HD Mod / SoD_SP injection to our code and to the variation point it needs (architecture plan 3.5).

For each injection: the original function (homm3-decomp name), our port of it, the subsystem, the option(s) that drive
it, and its kind for our design:

  option_branch   a compiled-in branch of an option inside our function (`if (opts.sodsp.x)`)
  modifier        a change of a computed value (movement, resources, primary skills, growth, AI value, ...): the
                  original computation, then the option's modifier (column `point`: the value's pipeline)
  event           a before / after / instead handler on a game action (column `point`: the event)
  ui_extension    a behaviour change of a screen (new controls, keys, texts, panels)
  render          the picture: resolution layouts, 32-bit colour, scaling, sprites, cursors (our renderer)
  system          platform services: resources VFS, settings storage, sound backend, threads
  localization    the Russian pack's text and layout fixes (our Russian build)
  data_table      a patch of a table in .rdata/.data (our content tables)
  not_needed      HD's own plumbing or guards our port does not need (column `note` says why)
  unknown         no rule decided it (listed in the note)

The mechanical part comes from rules on the inputs below; manual decisions live in
re/patchmap/injection_overrides.csv (match by address, function, module or option; later rows win, an address
match beats the others).

Inputs:
  re/patchmap/hd_injections.csv           injections with their function, homm3-decomp name, option (hd_patch_functions.py)
  re/patchmap/sodsp_handler_options.csv   SoD_SP handler -> options it reads
  re/patchmap/stand_installs.csv          the settings under which the HD stand does not install each injection
                                          (hd_stand_installs.py): ties the injections with no static install site
  re/patchmap/injection_overrides.csv     manual decisions (optional columns: `basis` where the option comes from,
                                          `our_file` and `handler` replace the looked-up ones)
  re/audit/ports.csv, re/audit/not_planned.csv   our ports of the original functions (GOG / ENG addresses)
  tests/difftest/hd_options.h             the injections our mod already reproduces (h3::mod options)

Outputs: re/patchmap/injection_map.csv (one row per injection), re/patchmap/injection_points.csv (one row per
variation point: our function x kind x point, with the options and modules that hook it), a summary on stdout.

Usage: python -I tools/scripts/hd_injection_map.py <repo root>
"""
import collections
import csv
import os
import re
import sys

KINDS = ['option_branch', 'modifier', 'event', 'ui_extension', 'render', 'system', 'localization', 'data_table',
         'not_needed', 'unknown']

# --- value pipelines: function name -> the computed value it produces (modifier sites) ---
VALUE_FUNCS = [
    (r'^hero::getMobility$', 'movement.points'),
    (r'^hero::deallocate$', 'movement.points'),
    (r'^searchArray::testPossibleDirections$', 'movement.cost'),
    (r'^advManager::validMove$', 'movement.cost'),
    (r'^army::fly$', 'movement.cost'),
    (r'^hero::giveResource$', 'resources.gain'),
    (r'^game::perDay$', 'resources.income'),
    (r'^game::giveTimeEventReward$', 'resources.gain'),
    (r'^TTradeResourceWindow::windowHandler$', 'resources.trade'),
    (r'^TSellArtifactWindow::(windowHandler|computeTradeRatios)$', 'resources.trade'),
    (r'^game::perWeek$', 'growth.week'),
    (r'^game::perMonth$', 'growth.month'),
    (r'^hero::getNecromancyFactor$', 'necromancy.factor'),
    (r'^hero::getNecromancyCreature$', 'necromancy.creature'),
    (r'^hero::giveExperience$', 'hero.experience'),
    (r'^hero::getSpellLevel$', 'spell.level'),
    (r'^hero::luckIncreaseValue$', 'ai.value'),
    (r'^(armyGroup::getAIValue|aiValueOfCombat|aiValueOfEvent)$', 'ai.value'),
    (r'^type_AI_combat_data::(getAttack|initializeCreatures|castEnchantment|doGeneralMelee)$', 'ai.quick_combat'),
    (r'^type_AI_creature_swapper::(valueOfAddingArmy|chooseWeakestArmy)$', 'ai.value'),
    (r'^getEstimatedDamage$', 'combat.damage_estimate'),
    (r'^combatManager::damageWall$', 'combat.wall_damage'),
    (r'^TSeerReward::getValue$', 'ai.value'),
    (r'^(rand|random)$', 'rng'),
    (r'^initializeCreatureBankTraits$', 'content.creature_banks'),
]

# options whose change is a clamp of a value: the pipeline per option (wins over VALUE_FUNCS)
OPTION_VALUES = {
    'SoD_SP.FixPrimaryOverflow': 'hero.primary_skill',
    'SoD_SP.FixResourcesOverflow': 'resources.gain',
    'SoD_SP.DisablePlague': 'growth.month',
    'SoD_SP.DisableDoubleGrowth': 'growth.month',
    'SoD_SP.DisableWeeklyGrowth': 'growth.week',
    'SoD_SP.QCoverflow': 'ai.value',
    'SoD_SP.OriginalRNG': 'rng',
}

# --- events: function name -> game action ---
EVENT_FUNCS = [
    (r'^advManager::doEvent\w*$|^advManager::(dispatchEvent|doWhirlpool|townEvent|handleMapEvent|doCustom\w+)$'
     r'|^TSeerHut::doSeerEvent$|^advManager::(creatureBankEvent|combatMonsterEvent|monsters\w+|doWanderingMonsterResult)$',
     'adventure.visit_object'),
    (r'^advManager::(dimensionDoor|townGate|summonBoat|skuttleBoat|teleportTo)$', 'adventure.cast_spell'),
    (r'^advManager::(doCombat)$|^combatManager::(setupCombat|loadArmies|initNonVisualVars|determineCombatTerrain)$',
     'combat.battle_start'),
    (r'^combatManager::(doVictory|checkWin)$|^type_AI_combat_data::doAftermath$', 'combat.battle_end'),
    (r'^combatManager::(castSpell|mirrorImage|demonicResurrection)$|^handleCast\w+$', 'combat.cast_spell'),
    (r'^combatManager::(nextArmy|resetRound|processNextAction|getCommand|getControl|processCombatMsg|main)$'
     r'|^army::newTurn$', 'combat.turn'),
    (r'^army::(goBerserk|getBerserkTargets|chooseFaerieDragonSpell|castEnchanterSpell)$'
     r'|^searchArray::findCombatPath$|^combatManager::(berserkAttack|doSpellAI|removeObstacle|setupAndLoadObstacles)$'
     r'|^type_AI_spellcaster::\w+$', 'combat.action'),
    (r'^game::(perDay|nextPlayer|doNewTurn|checkForTimeEvent|checkForTownEvent)$', 'game.new_day'),
    (r'^game::perWeek$|^game::setWeeklyRecruits$', 'game.new_week'),
    (r'^game::perMonth$', 'game.new_month'),
    (r'^hero::checkLevel$', 'hero.level_up'),
    (r'^hero::(placeInMap|initialize)$|^game::(replaceRecruit|getNewHeroId|getStartingHeroId|createTownHeroes|'
     r'setRandomHeroArmies)$', 'hero.hire'),
    (r'^hero::(equipArtifact|removeArtifact)$', 'hero.artifact'),
    (r'^advManager::(moveHero)$|^searchArray::\w+$', 'adventure.move'),
    (r'^townManager::(buildObj|buyBuild)$|^town::createBuilding$|^initializeBuildings$', 'town.build'),
    (r'^recruitUnit::\w+$|^doTavern$', 'town.recruit'),
    (r'^game::(newMap|initNewGame|processRandomObjects|randomizeEvents|setupFirstPlayer|setupOrigData|claimTown|'
     r'convertObject|giveTroopsToNeutralTown|setupShipyards|loadMap)$|^NewfullMap::(readObject|readHeroData|calcCellExtra)$',
     'game.map_start'),
    (r'^game::(save|saveGame|saveBoatPool|save\w+Pool)$|^NewfullMap::save$|^NewSMapHeader::save$|^saveGame$'
     r'|^SavedGameHeader::save$|^saveObjectVector$', 'game.save'),
    (r'^game::(load|loadGame|load\w+Pool|receiveSaveGame)$|^NewfullMap::(load|readResourceData)$'
     r'|^NewSMapHeader::(load|read)$|^SavedGameHeader::load$|^HeroExtra::reset$', 'game.load'),
    (r'^advManager::startLocalPlayerTurn$|^popupPlayerTurnInfo$', 'game.turn_start'),
    (r'^game::playRecordedEvents$|^type_record_\w+::\w+$|^game::clearEventRecords$', 'game.replay'),
    (r'^advManager::heroSwap$|^armyGroup::(swap|splitArmy)$|^splitArray$|^splitArmy$', 'army.transfer'),
    (r'^aiArrangeArmy$|^aiAttemptMove$|^type_AI_player::\w+$', 'ai.adventure_turn'),
    (r'^type_random_map_generator::\w+$|^TRandomMapRequest::\w+$|^t_abstract_random_generator::\w+$'
     r'|^type_\w+::write$|^type_prison_def::generate$', 'rmg.generate'),
    (r'^town::(applySpecialBuildingEffect|view)$|^townManager::(setupCastle|setupExtraStuff|doPortalOfSummoning)$',
     'town.visit'),
]

# --- subsystem refinement by function name (first match wins) ---
RENDER_NAME = re.compile(
    r'^(advManager::(draw\w*|vwDraw\w*|completeDraw|redrawAdvScreen|updateScreen|updateRadar|screenScroll|'
    r'checkScreenScroll|eraseAndFizzle|fizzleCenter|hideRoute)|vwClipScaleToScreenBuffer|vwDrawSprite|'
    r'combatManager::(draw\w*|shoot\w*|spellEffect|cycleCombatScreen|updateMouseGrid|doBolt|earthquake|powEffect|'
    r'makeCreaturesVanish)|army::(drawToBuffer|animateMissile|playAnimation|setupAnimation)|heroWindowManager::(fade\w*|'
    r'fizzle\w*|updateScreen|doQuickView)|dd\w+|robAppBlit|getDesktopInfo|setPlayerPaletteColors|'
    r'type_obscuring_object::\w+|font::\w+|Bitmap\w*::\w+|TPalette16::\w+|CSprite\w*::\w+|mouseManager::\w+|'
    r'videoDrawRects|videoRealignBuffers|BinkManager::\w+|SmackManager::\w+)$')
SOUND_NAME = re.compile(r'^(soundManager::\w+|loadPlaySample|clearMemSample|waitEndSample|loadSoundHeaders|'
                        r'BinkManager::\w+|SmackManager::\w+|videoDrawRects|videoRealignBuffers)$')
SYSTEM_NAME = re.compile(r'^(WinMain|WinMainCRTStartup|appWndProc|appCommand|earlySetup|oldmain|shutDown|'
                         r'handleAppSpecificMenuCommands|getAvailableDiskSpace|_beginthread\w*|_endthread\w*|fopen|'
                         r'_chdir|Catch@\w+|inputManager::\w+|setGameDefaults|ResourceManager::\w+|TGzFile::\w+|'
                         r'__h3cg\$resourcemanager\$\w+)$')
NETWORK_NAME = re.compile(r'^(C\w*NetMsgHandler::\w+|CNetPlayerHandler::\w+|CNewPlayerUpdateProc::\w+|CTurnDuration::\w+|'
                          r'CDPlayHeroes::\w+|CHotSeat\w*::\w+|CWaitForReadyPlayersDlg::\w+|CAnimatedDlg::\w+|'
                          r'TMultiPlayerWindow::\w+|handlePlayerDrop|onPlayerDropUpdateMsg|sendChat|transmitRemote\w*|'
                          r'updateCurrentPlayers|combatManager::handleCombatPlayerDrop|CSingleSelectionChatEdit::\w+|'
                          r'advManager::loadRemote)$')

# UI windows: class or handler -> window name
UI_WINDOWS = [
    (r'^TAdventureMapWindow::|^advManager::(process\w+|quickInfo|setRolloverText|heroQuickView|townQuickView|'
     r'monsterQuickView|setHeroContext|setTownContext|setInitialMapOrigin|demobilizeCurrHero|doAdvCommand|'
     r'doSystemOptions|viewPuzzle|open|main|checkAdvCheatCode)$|^checkAdvCheatCode$|^CAdvPopup::|^TBottomView\w+::'
     r'|^set\w+HelpText$|^type_cell_adjuster::|^advManager::processMapChangeNew$', 'adventure-map'),
    (r'^TViewWorldWindow::', 'view-world'), (r'^TSpellbookWindow::', 'spellbook'),
    (r'^THeroScreenWindow::|^heroView$|^hero::(view\w+|show\w+Dialog)$|^updateBackpack$', 'hero-screen'),
    (r'^TSwapWindow::|^swapManager::', 'hero-meeting'),
    (r'^TCombat\w+::|^type_combat_sub_window::|^combatManager::(combatMessage|combatSystemOptions|rightClick|viewSpells|'
     r'spellTargetMessage|viewArmy|initiateSpell|checkSetMouseDirection|addArmy|open)$|^checkCombatCheatCode$'
     r'|^combatOptionsWindowHandler$|^updateSpellTarget$|^handleGetTeleportDestination$|^handleSacrificeBeneficiary$',
     'combat-screen'),
    (r'^TCastleWindow::|^THallWindow::|^TMageGuildWindow::|^TTownScreenWindow::|^townManager::|^TQuickTownWindow::'
     r'|^type_garrison_base_window::|^TThievesGuildWindow::', 'town-screen'),
    (r'^TTavernWindow::|^TRecruitWindow::', 'town-tavern-recruit'),
    (r'^TSellArtifactWindow::|^TBuyArtifactWindow::|^TTradeResourceWindow::|^TSellCreatureWindow::|^TGiveResourceWindow::'
     r'|^type_sacrifice_window::', 'market'),
    (r'^THillFortWindow::|^type_university_window::|^TBuyBuildWindow::|^TSplitWindow::', 'town-dialogs'),
    (r'^TSingleSelectionWindow::|^CScenarioInfoDlg::', 'scenario-selection'),
    (r'^TCampaign\w+::|^TCustomCampaignWindow::|^campaign\w*Handler$', 'campaign'),
    (r'^TGameTypeWindow::|^gameTypeWindowHandler$|^mainMenuHandler$|^highScoreWindowHandler$|^lostGame$', 'main-menu'),
    (r'^TSystemOptionsWindow::|^TAdventureOptionsWindow::', 'options'),
    (r'^TLevelUpWindow::', 'level-up'), (r'^TOverviewWindow::', 'kingdom-overview'),
    (r'^TQuestLogWindow::|^doQuestLog$', 'quest-log'),
    (r'^TViewArmyWindow::|^TQuickCreatureWindow::|^TQuickHeroWindow::|^game::viewArmy$', 'view-army'),
    (r'^normalDialog$|^calculateNormalDialogSize$|^type_dialog_icon::|^CTextDialog::', 'message-box'),
    (r'^showProgressBar$|^incProgressBar$|^drawProgressCount$', 'progress-bar'),
    (r'^heroWindow::|^heroWindowManager::|^slider::|^iconWidget::|^textWidget::|^textEntryWidget::|^type_text_scroller::'
     r'|^TResourceDisplay::|^game::setupDynamicStuff$|^widget::', 'widgets'),
]

LOGIC_BY_NAME = [
    (r'^hero::|^HeroExtra::', 'hero'),
    (r'^town::|^townManager::(buildObj|buyBuild|setupCastle|setupExtraStuff|doPortalOfSummoning)$|^initializeBuildings$'
     r'|^recruitUnit::|^doTavern$', 'town'),
    (r'^type_AI_\w+::|^ai\w+$|^type_AI_creature_swapper::|^splitArmy$|^aiValueOf\w+$', 'ai'),
    (r'^combatManager::(berserkAttack|doSpellAI)$', 'ai'),
    (r'^type_random_map_generator::|^TRandomMapRequest::|^t_abstract_random_generator::|^type_\w+::write$'
     r'|^type_prison_def::', 'rmg'),
    (r'^combatManager::|^army::|^handleCast\w+$|^armyGroup::getAIValue$', 'combat'),
    (r'^game::|^NewfullMap::|^NewSMapHeader::|^SavedGameHeader::|^saveGame$|^saveObjectVector$|^playerData::'
     r'|^type_record_\w+::|^checkEndGame$|^random$|^rand$', 'game'),
    (r'^advManager::|^searchArray::|^TSeerHut::|^TSeerReward::|^type_\w+_quest::|^initialize\w+Traits\w*$'
     r'|^InitializeAdvObjectTypeTraitsTable$|^armyGroup::|^army::fly$', 'adventure'),
]

RENDER_OPTIONS = re.compile(r'^(HD\.UI\.HiRezCore(\.DlgExtraFlags)?|HD\.Rez\.[XY]|HD\.Misc\.Misc|HD\.MCR|'
                            r'HD\.Fix\.Font\.\w+|HD\.Fix\.DefFrame\.Draw\.ExceptionHandlerOn|Graphics\.\w+|'
                            r'UI\.DarkTransitions|UI\.ClipCursor)$')
UI_OPTIONS = re.compile(r'^((?!HD\.UI\.HiRezCore)HD\.UI\.\w+(\.\w+)*|HD\.Town\.ShowAvailableCreatures|HD\.Fix\.Cosmetic|'
                        r'HD\.Fix\.KingdomOverview\.MultiDwelling|HD\.Fix\.Crit\.ArtMerchantDlg\.Backpack|'
                        r'HD\.Fix\.Crit\.ScenarioMgr\.MapTime|HD\.Fix\.Crit\.MapsOver5000|HD\.Fix\.Crit\.MpNotMeTownQV|'
                        r'UI\.QuickArmyManagementMode|'
                        r'SoD_SP\.(QuickSpellPanel|BattleQueuePanel|BattleQueueText|SpellDetails|ResourcesFormat|'
                        r'CombatRMBTextbox|CombatCoordinates|AdventureCoordinates|ShowHitPoints|ShowMoveSequence|'
                        r'RealKills|TurboAnimation|AIMinimap))$')
SYSTEM_OPTIONS = {
    'HD.Option.NoCD': 'not_needed', 'HD.Fix.DiskFreeSpaceCheckOff': 'not_needed',
    'HD.Sys.WriteToIniInsteadRegistry': 'system', 'HD.Option.AsyncSounds': 'system', 'HD.Option.MusicPatch': 'system',
    'HD.Option.NewSoundLibs': 'system', 'HD.Sys.WriteToIniInsteadRegistry': 'system', 'HD.Fix.LodNotFoundExeptionOff': 'system', 'HD.Fix.Crit.TextFilesBugs': 'system',
    'HD.Fix.Crit.FirstStart': 'not_needed', 'HD.Fix.Crit.DoubleDeleteNetMsg': 'option_branch',
}
EVENT_OPTIONS = {'HD.Misc.BattleSaver': 'combat.battle_start', 'HD.Misc.TournamentSaver': 'combat.battle_start'}

MODULE_DLL = {
    'HD.SoD': 'HD_SOD.dll', 'SoD_SP': 'SoD_SP.dll', 'HD+': 'HD+ (HD_TC2.dll / HD_SOD.dll)', 'HD.TE': 'HD_SOD.dll',
    'wzx_HW': 'HW_SOD.dll', 'HD.Pack.SuperRus': 'SUPER_RUS.DLL', 'HD.True32': 'HD True32', 'H3.LodTable': 'H3.LodTable.dll',
    'HD': '_HD3_.dll',
}


def first(table, name):
    for pat, val in table:
        if re.search(pat, name):
            return val
    return ''


def hexnorm(s):
    s = s.strip().lower()
    if not s:
        return ''
    return '0x%08x' % int(s, 16)


def load_ports(root):
    by_eng = collections.defaultdict(list)
    by_gog = collections.defaultdict(list)
    with open(os.path.join(root, 're/audit/ports.csv'), encoding='utf-8') as f:
        for r in csv.DictReader(f):
            by_eng[hexnorm(r['original_eng'])].append(r)
            by_gog[hexnorm(r['original'])].append(r)
    np = {}
    with open(os.path.join(root, 're/audit/not_planned.csv'), encoding='utf-8') as f:
        for r in csv.DictReader(f):
            np[hexnorm(r['gog'])] = r
    return by_eng, by_gog, np


def pick_port(rows):
    def key(r):
        return (r['level'] != 'function', r['claims'] != '1', r['file'].startswith('src/app'), r['file'])
    rows = sorted(rows, key=key)
    return rows[0]


def load_mod_done(root):
    """Injection address -> 'Option' for what tests/difftest/hd_options.h lists as reproduced by h3::mod."""
    done = {}
    text = open(os.path.join(root, 'tests/difftest/hd_options.h'), encoding='utf-8').read()
    for m in re.finditer(r'\{"([^"]+)",[^{}]*\{([^{}]*)\}\}', text, re.S):
        for a in re.findall(r'0x[0-9a-fA-F]+', m.group(2)):
            done.setdefault(hexnorm(a), []).append(m.group(1))
    m = re.search(r'LoadedInjections\(\)\s*\{.*?=\s*\{([^}]*)\}', text, re.S)
    if m:
        for a in re.findall(r'0x[0-9a-fA-F]+', m.group(1)):
            done.setdefault(hexnorm(a), []).append('SoD_SP.loaded')
    return {k: ' '.join(sorted(set(v))) for k, v in done.items()}


def load_overrides(root):
    path = os.path.join(root, 're/patchmap/injection_overrides.csv')
    rows = []
    with open(path, encoding='utf-8') as f:
        for r in csv.DictReader(f):
            if r['match'].startswith('#') or not r['match'].strip():
                continue
            rows.append(r)
    return rows


def load_stand(root):
    """patch_id -> the settings under which the HD stand does not install the injection (stand_installs.csv)."""
    path = os.path.join(root, 're/patchmap/stand_installs.csv')
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8') as f:
        return {r['patch_id']: r for r in csv.DictReader(f)}


# The stand's setting variants -> the option they reveal (hd_stand_installs.py VARIANTS).
STAND_OPTIONS = [
    (r'<HD\+> = 0', 'HD+.On', '<HD+> = 1'),
    (r'<UI\.HiRezCore> = 0', 'HD.UI.HiRezCore', '<UI.HiRezCore> = 1'),
    (r'<Misc\.BattleSaver> = 0', 'HD.Misc.BattleSaver', '<Misc.BattleSaver> = 1'),
]


def stand_options(st):
    """-> [(option, condition text)] from a stand_installs.csv row."""
    gone = st['not_installed_with']
    res = [(o, t) for rx, o, t in STAND_OPTIONS if re.search(rx, gone)]
    modes = sorted(int(m) for m in re.findall(r'<Graphics\.Mode> = (\d)', gone))
    if modes:
        left = [m for m in range(6) if m not in modes]
        res.append(('HD.Option.ColorMode', '<Graphics.Mode> %s (%s)' % (
            ' or '.join(map(str, left)), '32-bit colour' if left == [4, 5] else 'the OpenGL/scaling mode')))
    return res


def apply_stand(opts, basis, st):
    """The stand's run-time install conditions on top of the static ones."""
    if not st or not st['not_installed_with']:
        return opts, basis
    found = [(o, t) for o, t in stand_options(st) if o not in opts]  # skip what the static condition already says
    if not found:
        return opts, basis
    opts = list(opts)
    for o, _ in found:
        if o not in opts:
            opts.append(o)
    text = 'stand: installed only with ' + ' and '.join(t for _, t in found)
    if basis.startswith('install condition on the setting') or basis.startswith('SoD_SP handler'):
        return opts, basis + '; ' + text
    if basis.startswith('unknown'):
        return opts, text
    return opts, text + ' (static: ' + basis + ')'


def override_matches(o, inj, opts):
    m = o['match'].strip()
    mod = o.get('module', '').strip()
    if mod and mod != inj['module']:
        return 0
    if m.startswith('0x'):
        return 3 if hexnorm(m) == hexnorm(inj['eng']) else 0
    if m.startswith('fn:'):
        return 2 if re.fullmatch(m[3:], inj['name'] or '') else 0
    if m.startswith('opt:'):
        return 1 if any(re.fullmatch(m[4:], x) for x in opts) else 0
    if m.startswith('module:'):
        return 1 if m[7:] == inj['module'] else 0
    return 0


def describe_options(inj, sodsp_handler):
    """The options driving the injection, and where that knowledge comes from."""
    opt = inj['option']
    mod = inj['module']
    if opt == 'always':
        return [], 'always on with the pack (%s)' % mod
    if opt == '?':
        return [], 'unknown: no install site in the static code (%s)' % mod
    if opt == 'other':
        if mod == 'SoD_SP':
            h = sodsp_handler.get(inj['handler'].lower(), '')
            if h:
                return ['SoD_SP.' + x for x in h.split()], 'SoD_SP handler reads the option'
            return [], 'SoD_SP loaded (install gate; the handler reads no option directly)'
        if mod in ('HD.Pack.SuperRus',):
            return [], 'pack loaded (MegaPack_Rus)'
        if mod == 'HD':
            return [], 'HD start-up: exe version / module gate'
        return [], 'non-setting condition: ' + inj['condition'][:80]
    opts = opt.split()
    return opts, 'install condition on the setting'


def classify(inj, opts, name, sub0):
    """-> (subsystem, kind, point, note, rule)"""
    mod = inj['module']
    sect = inj['section']
    # subsystem
    window = first(UI_WINDOWS, name) if name else ''
    if sect in ('rdata', 'data'):
        sub = 'data'
    elif sect == 'dll':
        sub = 'system'
    elif mod in ('HD.True32', 'HD.MCR', 'HD.scx2') or RENDER_NAME.search(name or '-'):
        sub = 'render'
    elif SOUND_NAME.search(name or '-') or sub0 == 'sound-video':
        sub = 'sound'
    elif NETWORK_NAME.search(name or '-') or sub0 == 'network':
        sub = 'network'
    elif SYSTEM_NAME.search(name or '-') or sub0 in ('crt', 'resources'):
        sub = 'system'
    elif window:
        sub = 'ui:' + window
    else:
        sub = first(LOGIC_BY_NAME, name or '') or {
            'adventure-ai': 'ai', 'combat-ai': 'ai', 'startup': 'system', 'graphics': 'render', 'ui-core': 'ui:widgets',
            'ui-screens': 'ui:other', 'campaign': 'ui:campaign', 'town': 'town', 'combat': 'combat', 'rmg': 'rmg',
            'game': 'game', 'adventure': 'adventure'}.get(sub0, 'unknown')
    logic = sub in ('adventure', 'hero', 'town', 'combat', 'ai', 'rmg', 'game')

    # kind
    if sect in ('rdata', 'data'):
        for o in opts:
            if SYSTEM_OPTIONS.get(o) == 'system':
                return sub, 'system', 'system.' + o.split('.')[-1], 'a data patch of a platform setting', 'data-system'
        if any(RENDER_OPTIONS.match(o) for o in opts) or mod in ('HD.True32', 'HD.MCR'):
            return sub, 'render', 'render.tables', 'a drawing/layout table in the data sections', 'data-render'
        if mod == 'HD.Pack.SuperRus':
            return sub, 'localization', 'text.tables', 'the Russian pack\'s table patch', 'data-rus'
        if mod == 'HD':
            return sub, 'not_needed', '', ('_HD3_.dll start-up patch of the exe\'s data by exe version: HD\'s own '
                                           'compatibility plumbing; settings that matter are read through sod.ini'), 'data-hd'
        return sub, 'data_table', 'content.tables', '', 'data'
    if sect == 'dll':
        return sub, 'not_needed', '', 'a hook inside another DLL\'s code (system or plugin DLL), not the exe', 'dll'
    if mod in ('HD.True32',):
        return sub, 'render', 'render.surface32', '32-bit colour pipeline: our Surface (32-bit mode)', 'true32'
    if mod in ('HD.MCR', 'HD.scx2'):
        return sub, 'render', 'render.output', 'scaling filters / system cursors: our output backend', mod
    if mod == 'HD.Pack.SuperRus':
        return sub, 'localization', 'text.layout', 'MegaPack_Rus text and layout fix: our Russian build', 'rus'
    if mod == 'H3.LodTable':
        return sub, 'system', 'vfs.archives', ('SoD_SP\'s LOD table beyond the 8 slots: our VFS has no fixed table; '
                                              'what matters is the archive list and order'), 'lodtable'
    for o in opts:
        if o in SYSTEM_OPTIONS:
            k = SYSTEM_OPTIONS[o]
            note = {'HD.Option.NoCD': 'the CD check is not in our port', 'HD.Fix.DiskFreeSpaceCheckOff':
                    'our save has no disk space check of the original kind',
                    'HD.Fix.Crit.FirstStart': 'first-start registry set-up: our settings come from the options registry'
                    }.get(o, '')
            return sub, k, {'system': 'system.' + o.split('.')[-1]}.get(k, ''), note, 'opt-system'
    if any(RENDER_OPTIONS.match(o) for o in opts) and not any(UI_OPTIONS.match(o) for o in opts) \
            and not any(o.startswith('SoD_SP.') or o.startswith('HD.Fix.Crit') for o in opts):
        return sub, 'render', 'layout.' + (sub[3:] if sub.startswith('ui:') else sub), \
            'resolution layout (positions, sizes, hit areas) / drawing', 'opt-render'
    for o in opts:
        if o in EVENT_OPTIONS:
            return sub, 'event', EVENT_OPTIONS[o], '', 'opt-event'
    if opts and all(UI_OPTIONS.match(o) or RENDER_OPTIONS.match(o) for o in opts):
        return sub, 'ui_extension', 'ui.' + (sub[3:] if sub.startswith('ui:') else sub), '', 'opt-ui'
    if sub == 'render':
        return sub, 'render', 'render.' + (name or 'other').split('::')[0], '', 'sub-render'
    if sub == 'sound':
        return sub, 'system', 'sound', 'sound/video playback: our AV layer (not cloned)', 'sub-sound'
    if sub == 'system':
        if re.match(r'^(_beginthread|_endthread|WinMainCRTStartup|Catch@)', name or ''):
            return sub, 'not_needed', '', 'HD\'s start-up / thread bookkeeping (its own plumbing)', 'sys-plumbing'
        if (name or '').startswith(('ResourceManager::', 'TGzFile::', '__h3cg$resourcemanager', 'fopen', '_chdir')):
            return sub, 'system', 'vfs', 'resource lookup (HD packs, folders)', 'sys-vfs'
        return sub, 'system', 'app', '', 'sys'
    # gameplay
    value = ''
    for o in opts:
        if o in OPTION_VALUES:
            value = OPTION_VALUES[o]
    if not value:
        value = first(VALUE_FUNCS, name or '')
    event = first(EVENT_FUNCS, name or '')
    if sub == 'network':
        return sub, 'event' if inj['kind'] != 'Patch' else 'option_branch', \
            'network.' + ((name or 'x').split('::')[0]), 'multiplayer flow (group E)', 'net'
    if sub.startswith('ui:'):
        if logic or opts and any(o.startswith('SoD_SP.') and not UI_OPTIONS.match(o) for o in opts):
            pass
        else:
            return sub, 'ui_extension', 'ui.' + sub[3:], '', 'sub-ui'
    if value and inj['kind'] != 'Patch' or value and opts:
        return sub, 'modifier', value, '', 'value'
    if event and inj['kind'] == 'HiHook' and inj['offset'] == 'entry':
        return sub, 'event', event + ':instead', '', 'event-entry'
    if event and inj['kind'] in ('HiHook', 'LoHook') and not opts:
        return sub, 'event', event, 'hook inside the action, no option: pack behaviour', 'event-inner'
    if opts or inj['kind'] == 'Patch' or event or logic:
        return sub, 'option_branch', event or value or sub, '', 'branch'
    return sub, 'unknown', '', '', 'none'


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else '.'
    pm = os.path.join(root, 're/patchmap')
    with open(os.path.join(pm, 'hd_injections.csv'), encoding='utf-8') as f:
        injs = list(csv.DictReader(f))
    sodsp_handler = {}
    with open(os.path.join(pm, 'sodsp_handler_options.csv'), encoding='utf-8') as f:
        for r in csv.DictReader(f):
            sodsp_handler[r['handler'].lower()] = r['options']
    by_eng, by_gog, not_planned = load_ports(root)
    done = load_mod_done(root)
    overrides = load_overrides(root)
    stand = load_stand(root)

    out = []
    for inj in injs:
        name = inj['name']
        opts, basis = describe_options(inj, sodsp_handler)
        sub, kind, point, note, rule = classify(inj, opts, name, inj['subsystem'])
        # the stand's run-time install conditions (after the kind: an install gate does not change it)
        opts, basis = apply_stand(opts, basis, stand.get(inj['patch_id']))
        # our port
        rows = by_eng.get(hexnorm(inj['eng_function'])) or by_gog.get(hexnorm(inj['gog_function'])) \
            if inj['eng_function'] else None
        if rows:
            p = pick_port(rows)
            our = p['our_function']
            our_file = p['file']
            status = 'host' if our_file.startswith('src/app') else (
                'ported' if p['level'] == 'function' else 'ported (module)')
        else:
            np = not_planned.get(hexnorm(inj['gog_function'])) if inj['gog_function'] else None
            if np:
                our, our_file = '', ''
                status = 'host' if re.search(r'platform|DirectDraw|renderer|Win32', np['reason']) else np['status']
                note = (note + '; ' if note else '') + np['reason'][:100]
            elif inj['section'] != 'text':
                our, our_file, status = '', '', 'data'
            elif not inj['eng_function']:
                our, our_file, status = '', '', 'outside the exe code'
            else:
                our, our_file = '', ''
                status = {'yes': 'ported (address comment)', 'maybe': 'maybe'}.get(inj['ported'], 'not ported')
        # overrides
        handler = inj['handler']
        best = []
        for o in overrides:
            s = override_matches(o, inj, opts)
            if s:
                best.append((s, o))
        best.sort(key=lambda t: t[0])
        for _, o in best:
            if o.get('subsystem'):
                sub = o['subsystem']
            if o.get('options'):
                opts = o['options'].split()
                basis = 'manual'
            if o.get('basis'):
                basis = o['basis']
            if o.get('kind'):
                kind = o['kind']
                rule = 'override'
            if o.get('point'):
                point = o['point']
            if o.get('note'):
                note = o['note']
            if o.get('our_port'):
                our = o['our_port']
                status = o.get('port_status') or 'ported'
            if o.get('our_file'):
                our_file = o['our_file']
            if o.get('handler'):
                handler = o['handler']
        assert kind in KINDS, (kind, inj['eng'])
        out.append({
            'eng': inj['eng'], 'size': inj['size'], 'hook': inj['kind'], 'patch_id': inj['patch_id'],
            'module': inj['module'], 'section': inj['section'], 'eng_function': inj['eng_function'],
            'offset': inj['offset'], 'gog_function': inj['gog_function'], 'original': name, 'unit': inj['unit'],
            'our_port': our, 'our_file': our_file, 'port_status': status, 'subsystem': sub,
            'options': ' '.join(opts) if opts else '-', 'option_basis': basis, 'kind': kind, 'point': point,
            'mod_done': done.get(hexnorm(inj['eng']), ''), 'rule': rule, 'handler': handler, 'note': note,
        })

    cols = list(out[0].keys())
    with open(os.path.join(pm, 'injection_map.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, cols, lineterminator='\n')
        w.writeheader()
        w.writerows(out)
    # variation points: one per (our function, kind, point)
    pts = collections.OrderedDict()
    for r in out:
        if r['section'] in ('rdata', 'data'):
            fn = 'data tables (%s)' % r['module']
        else:
            fn = r['our_port'] or (r['original'] and 'orig:' + r['original']) or r['eng']
        k = (r['subsystem'], fn, r['kind'], r['point'])
        p = pts.setdefault(k, {'subsystem': k[0], 'our_function': fn, 'our_file': r['our_file'], 'kind': k[2],
                               'point': k[3], 'originals': set(), 'port_status': r['port_status'],
                               'injections': 0, 'modules': collections.Counter(), 'options': collections.Counter(),
                               'mod_done': 0})
        p['originals'].add(r['original'] or r['eng'])
        p['injections'] += 1
        p['modules'][r['module']] += 1
        for o in (r['options'].split() if r['options'] != '-' else [r['option_basis'].split(' (')[0]]):
            p['options'][o] += 1
        p['mod_done'] += bool(r['mod_done'])
    with open(os.path.join(pm, 'injection_points.csv'), 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(['subsystem', 'kind', 'point', 'our_function', 'our_file', 'port_status', 'originals', 'injections',
                    'mod_done', 'modules', 'options'])
        for p in sorted(pts.values(), key=lambda p: (KINDS.index(p['kind']), p['subsystem'], p['point'],
                                                      p['our_function'])):
            w.writerow([p['subsystem'], p['kind'], p['point'], p['our_function'], p['our_file'], p['port_status'],
                        ' '.join(sorted(p['originals'])), p['injections'], p['mod_done'],
                        '; '.join('%s:%d' % kv for kv in sorted(p['modules'].items())),
                        '; '.join('%s:%d' % kv for kv in sorted(p['options'].items()))])
    print('points', len(pts), collections.Counter(p['kind'] for p in pts.values()).most_common())
    print('rows', len(out))
    for c in ('kind', 'subsystem', 'port_status', 'rule'):
        print(c, collections.Counter(r[c] for r in out).most_common())
    print('unknown kind', sum(r['kind'] == 'unknown' for r in out),
          'unknown option', sum(r['option_basis'].startswith('unknown') for r in out))


if __name__ == '__main__':
    main()

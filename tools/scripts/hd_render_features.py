"""HD research block R-GFX: the render, system and localization injections -> feature -> option -> logic relevance ->
our target (re/patchmap/hd_render_features.csv, re/notes/hd-render-system.md).

    python -I tools/scripts/hd_render_features.py <repo> <handlers.csv> <hooks dump> <stand log> <out.csv>

<hooks dump> is the HD stand's H3_HD_HOOKS file and <stand log> its stdout with H3_HD_JUMPS=1, both from one run on a
scratch copy of Reference/HD_Stand/game (the reference install: <Graphics.Mode> = 5, <UI.HiRezCore> = 1, <HD+> = 1,
1707x1067), at Idle priority; <handlers.csv> is hd_hook_handlers.py's output for that dump. From the dump: each patch
object's old and new bytes (patch object +0x08 = the original bytes, +0x0c = the written ones, +0x18 low word = the
size). Rows: every injection of injection_map.csv whose kind is render, system or localization, plus HD.Af's six and
the 57 menu places HD writes from Compability/#sod_ru/Pack.ini (map kind not_needed / ui). The feature rules are the block's
reading of the handlers (decompiled on copies of the HD DLL project; see the note).
"""
import collections
import csv
import re
import sys

# The reference install's resolution: the HiRezCore constants are 800/600 plus these.
RES_W, RES_H = 1707, 1067

# point -> block of docs/hd-options-plan.md group C
LAYOUT_BLOCK = {
    'layout.adventure-map': 'C1', 'layout.adventure': 'C1', 'layout.render': 'C1', 'layout.widgets': 'C1',
    'layout.message-box': 'C1', 'layout.view-world': 'C1', 'layout.system': 'C1', 'layout.game': 'C1',
    'layout.unknown': 'C1',
    'layout.town-screen': 'C2', 'layout.town': 'C2', 'layout.town-dialogs': 'C2', 'layout.town-tavern-recruit': 'C2',
    'layout.scenario-selection': 'C3', 'layout.campaign': 'C3', 'layout.main-menu': 'C3', 'layout.network': 'C3',
    'layout.progress-bar': 'C3', 'network.save_transfer': 'C3',
}
OUR_LAYOUT_FILES = {
    'C1': 'ui/advmap/*, ui/window.cpp, ui/normal_dialog.cpp, ui/widgets.cpp (layout data, LY)',
    'C2': 'ui/screens/town_screen.*, hall.*, castle_window.*, mage_guild.cpp, thieves_guild.cpp (layout data, LY)',
    'C3': 'ui/menu/* (lobby, campaign, main menu, network windows; layout data, LY)',
    'C4': 'ui/combat/*, ui/screens/* (hero, meeting, kingdom, view army, spellbook...; layout data, LY)',
}

TRUE32 = [
    (r'^Bitmap16Bit::|^Bitmap24Bit::|^Bitmap816::', 't32.bitmap', 'ui/bitmap16.* -> the 16/32-bit surface (S32)'),
    (r'^CSpriteFrame::|^army::drawToBuffer|^font::DrawCharacter', 't32.sprite',
     'ui/sprite.*, res/def.cpp, res/font.cpp (S32)'),
    (r'^TPalette16::|^setPlayerPaletteColors|^ResourceManager::SetPixelFormat', 't32.palette',
     'res/palette (16-bit + 32-bit tables), ui/sprite.cpp player colours (S32)'),
    (r'^advManager::vw|^vwClipScaleToScreenBuffer', 't32.view_world', 'ui/advmap/view_world.cpp blitters (S32)'),
    (r'^dd|^getDesktopInfo|^$', 't32.output', 'app/ output backend (OUT): the front buffer format'),
    (r'^BinkManager::|^video', 't32.video', 'av/ video playback into the 32-bit surface (OUT)'),
    (r'^heroWindowManager::', 't32.transition', 'ui/ window manager fades and fizzles (S32)'),
    (r'^combatManager::drawBolt', 't32.bolt', 'ui/combat/combat_bolts.cpp: 565 colour masks only'),
]


def value_class(old, new):
    """What a HiRezCore patch writes, from its old and new bytes."""
    try:
        o = bytes.fromhex(old.replace(' ', ''))
        n = bytes.fromhex(new.replace(' ', ''))
    except ValueError:
        return 'code'
    if len(o) == 4 and len(n) == 4:
        ov, nv = int.from_bytes(o, 'little', signed=True), int.from_bytes(n, 'little', signed=True)
        d = nv - ov
        if d == RES_W - 800:
            return 'screen width (800 -> W)'
        if d == RES_H - 600:
            return 'screen height (600 -> H)'
        if d in ((RES_W - 800) // 2, (RES_W - 800 + 1) // 2, (RES_W - 800 + 1) // 2 + 14):
            return 'centre x ((W - 800) / 2)'
        if d in ((RES_H - 600) // 2, (RES_H - 600 + 1) // 2):
            return 'centre y ((H - 600) / 2)'
        if d in (448, 896, 224, -896):
            return 'adventure view width in whole tiles'
        if d in (240, 480, 120, -480):
            return 'adventure view height in whole tiles'
        if d == 0:
            return 'same value (mode-dependent)'
        if abs(d) > 0x10000:
            return 'pointer (HD table or string)'
        return 'other constant (%+d)' % d
    if len(o) == 2 and len(n) == 2:
        return 'word constant'
    return 'code'


def classify(r):
    """-> feature, detail, option, logic (yes/no/check), block, target, proposed kind, proposed option, basis"""
    mod, opt, fn, kind, point, hook = r['module'], r['options'], r['original'], r['kind'], r['point'], r['hook']
    h = r['handler']
    basis = 'R-GFX: handler %s' % h if h else 'R-GFX: patch bytes'
    if mod == 'HD.True32':
        for pat, feat, target in TRUE32:
            if re.search(pat, fn):
                detail = 'HD_TC2.dll replacement of the 16-bit routine' if hook != 'Patch' else \
                    'pixel size 2 -> 4 / 16 -> 32 bpp in the original code'
                return feat, detail, 'graphics.colorDepth', 'no', 'C0', target, '', '', basis
        return 't32.other', fn, 'graphics.colorDepth', 'no', 'C0', 'S32', '', '', basis
    if mod == 'HD.MCR':
        feat = 'mcr.window'
        if fn == 'appWndProc':
            feat = 'mcr.input_scaling'
        elif fn.startswith('heroWindowManager::doQuickView'):
            feat = 'mcr.threads'
        elif fn.startswith('ddInitGraphics') or fn.startswith('+0x') or not fn:
            feat = 'mcr.output'
        return (feat, 'scaled output, window / full-screen toggle, filter hotkeys (12 filters), render threads',
                'graphics.output, graphics.filter, graphics.windowMode', 'no', 'C0', 'app/ output backend (OUT)',
                '', '', basis)
    if mod == 'HD.scx2':
        return ('cursor.system', 'the game cursor DEF frames as Windows hardware cursors; software cursor skipped',
                'graphics.systemCursors', 'no', 'C5', 'app/ cursor (OUT), ui/ mouse manager', '', '', basis)
    if mod == 'H3.LodTable':
        return ('vfs.lod_table', 'slot table and per-type search lists relocated; *.lod / *.pac of every active pack '
                'opened at start-up', 'packs (system)', 'yes', 'D1', 'res/lodset.cpp -> VFS', '', '',
                'R-GFX: installer H3.LodTable.dll FUN_10001770, loader FUN_100015a0 (LoHook 0x4eea79); a pack '
                'archive can carry data tables (TXT) the rules read')
    if mod == 'HD.Pack.SuperRus' or (mod == 'HD' and r['dll'] == 'SUPER_RUS.DLL'):
        feat = 'rus.layout'
        if 'CampaignHeaderStruct' in fn:
            feat = 'rus.campaign_files'
        if fn == 'oldmain':
            feat = 'rus.fonts'
        pk, po = ('localization', 'HD.Pack.SuperRus') if mod == 'HD' else ('', '')
        return (feat, 'MegaPack_Rus: wider text fields and moved controls for the Russian texts (ENG exe only, '
                'HD.ExeVersion = 1)', 'lang.ru (pack)', 'no', 'D3', 'lang/ru layout overrides (LY) + C4 windows',
                pk, po, 'installer SUPER_RUS.DLL 0x100013db; the 57 of HD\'s own: _HD3_.dll 0x10072080 from '
                'Compability/<exe>/Pack.ini (hd_mod.md, Block D3)')
    if mod == 'H3.TextColor':
        return ('font.text_color', 'coloured text codes in DrawStringExecute / DrawBoundedString',
                'interface.textColors', 'no', 'B6', 'res/font.cpp, ui/text drawing', '', '', basis)
    if mod == 'H3.CombatAnimation':
        return ('combat.idle_animation', 'its own idle-animation step per stack every 94 ms with a MultiplayerRandom '
                '(0x50b3c0) draw, then the original cycleCombatScreen', 'SoD_SP pack (TurboAnimation)', 'yes', 'B1',
                'ui/combat/combat_screen.cpp CycleCombatScreen', 'option_branch', 'SoD_SP gate',
                'R-GFX: handler H3.CombatAnimation.dll+0x1000: the draw takes the game RNG in single player, so a '
                'visible battle consumes more of the shared random sequence than the original')
    if mod == 'HD.Af':
        if 'HiRezCore' in opt:
            return ('hirez.layout', 'hero window frame at HD size', 'graphics.hdInterface', 'no', 'C1',
                    OUR_LAYOUT_FILES['C1'], '', '', basis)
        return ('hd.af', 'HD.Af hooks (network / anti-freeze)', 'rules.hdPlus (network)', 'check', 'E1',
                'net/, ui/advmap/adv_window', '', '', basis)
    if mod == 'HD+':
        if fn == 'ResourceManager::GetSpreadsheet':
            return ('data.crbanks_naga', 'CrBanks.txt: the Naga Bank reward column read as sulfur ("8") is swapped '
                    'to gems', 'rules.hdPlus', 'yes', 'A (H3)', 'content tables (content.creature_banks)',
                    'data_table', 'HD+.On', 'R-GFX: handler HD_SOD.dll+0x96c10 (log text "got sulfur in nagabank")')
        if fn == 'ResourceManager::GetPalette':
            return ('hdplus.palette', 'game.pal colours replaced (16-bit and 32-bit entries)',
                    'rules.hdPlus', 'no', 'C5', 'res/palette', '', '', basis)
        if fn == 'ResourceManager::GetSprite':
            return ('vfs.common_defs', 'DEFs with HD+\'s name prefix read from _HD3_Data\\Common', 'rules.hdPlus',
                    'no', 'D1', 'VFS', '', '', basis)
        if fn.startswith('TGzFile'):
            return ('vfs.memory_gz', 'in-memory gz files (battle saver, save transfer)', 'rules.hdPlus',
                    'check', 'E1', 'net/save_transfer.*', '', '', basis)
        if fn == 'combatManager::main':
            return ('hdplus.combat_main', 'HD+ combat main hook', 'rules.hdPlus', 'check', 'H2',
                    'ui/combat/combat_manager.cpp', 'event', 'HD+.On', basis)
        return ('hdplus.app', 'HD+ start-up, shutdown, window messages (network sockets, timers)', 'rules.hdPlus',
                'check', 'E1', 'app/, net/', '', '', basis)
    if mod == 'HD.TE':
        if fn.startswith('textEntryWidget'):
            return ('widget.text_entry', 'text entry caret / colour bytes', 'rules.hdPlus', 'no', 'B6',
                    'ui/widgets.cpp', '', '', basis)
        return ('hdte.startup', 'HD.TE start-up hooks (timers, lobby)', 'rules.hdPlus', 'check', 'E1', 'app/, net/',
                '', '', basis)
    if mod == 'wzx_HW':
        return ('hw.startup', 'HeroesWorld start-up', 'rules.hwRules', 'check', 'E2', 'app/', '', '', basis)
    if mod == 'SoD_SP':
        if 'GetSoundFile' in fn or 'loadSoundHeaders' in fn:
            return ('sound.headers', 'sound headers sorted and searched by binary search (speed)', 'rules.sodsp',
                    'no', 'D2', 'av/sound_manager.cpp', '', '', 'A0a: loaded only; ' + basis)
        if fn == 'handleAppSpecificMenuCommands':
            return ('sodsp.menu_lock', 'menu commands refused by a map maker\'s feature', 'rules.sodsp', 'yes', 'A2',
                    'app/ menu commands', '', '', 'A0a: map maker\'s feature; ' + basis)
        if fn == 'oldmain':
            return ('sodsp.startup', 'SoD_SP start-up: its DEFs, per-game state reset', 'rules.sodsp', 'check', 'A2',
                    'app/', '', '', 'A0a; ' + basis)
        if 'drawAdvObj' in fn:
            return ('sodsp.hidden_events', 'hidden events drawn (FindMe state)', 'rules.sodsp', 'no', 'B3',
                    'ui/advmap/adv_cells.cpp', '', '', 'A0a; ' + basis)
        return ('sodsp.ui_draw', fn, 'rules.sodsp', 'no', 'B1/B3', 'ui/', '', '', 'A0a: loaded only (UI); ' + basis)
    if mod == 'HD':
        if fn == 'soundManager::open':
            return ('sound.new_libs', 'the Miles redist check removed (newer MSS)', 'sound.newerLibraries', 'no',
                    'D2', 'av/sound_manager.cpp', '', '', basis)
        return ('hd.startup', 'HD start-up (WinMain hook, IAT binding)', '-', 'no', 'D-not-needed', 'app/', '', '',
                basis)
    # HD.SoD
    if opt.startswith('HD.Option.AsyncSounds'):
        return ('sound.async', 'combat sample waits removed (quicksand, land mine, wall attack, battle start) - '
                'timing only', 'sound.asyncSounds', 'no', 'D2', 'av/ (the logic keeps its calls; the host does not '
                'wait)', '', '', basis)
    if opt.startswith('HD.Option.MusicPatch'):
        return ('sound.music_rate', 'MP3 wave format 22050 -> 44100 Hz', 'sound.musicPatch', 'no', 'D2',
                'av/ music', '', '', basis)
    if opt.startswith('HD.Sys.WriteToIniInsteadRegistry'):
        return ('settings.ini', 'registry API (advapi32 IAT) redirected to the ini', '-', 'no', 'D-not-needed',
                'game/prefs.cpp PrefsHost (ours: ini)', '', '', basis)
    if opt.startswith('HD.Fix.LodNotFoundExeptionOff'):
        return ('vfs.lod_not_found', 'a missing LOD raises no error (the call is a no-op)', 'advanced.lodNotFound',
                'no', 'D1', 'res/lodset.cpp', '', '', basis)
    if opt.startswith('HD.Fix.Crit.TextFilesBugs'):
        return ('data.text_fixes', 'GENRLTXT.TXT lines whose %s/%d pattern differs from the reference are replaced; '
                'CRTRAITS.TXT\'s extra Plural2 column moved to the end; HCTRAITS.TXT aggression "0,8" -> "0.8"',
                'advanced.textFileFixes', 'yes', 'D1', 'res/ text tables (ST) + content parsers', 'data_table',
                'HD.Fix.Crit.TextFilesBugs', 'R-GFX: handlers HD_SOD.dll+0x349f0, +0x353b0: CRTRAITS / HCTRAITS '
                'values the rules and the AI read change with the fix on localized tables')
    if opt.startswith('HD.Fix.Font.NegativeShift'):
        return ('font.unsigned_widths', 'character width bytes read unsigned (movsx -> movzx): Cyrillic kerning',
                'graphics.fontFixes', 'no', 'B6', 'res/font.cpp', '', '', basis)
    if opt.startswith('HD.Fix.Font.HighlightedText'):
        return ('font.highlighted', 'highlighted {} text drawing fixes', 'graphics.fontFixes', 'no', 'B6',
                'res/font.cpp', '', '', basis)
    if opt.startswith('HD.Misc.Misc'):
        if fn.startswith('CSprite::'):
            return ('sprite.frame_guard', 'a sprite frame outside its DEF is not drawn', 'advanced.defFrameGuard',
                    'no', 'C5', 'ui/sprite.cpp (ours: checked access)', '', '', basis)
        if fn.startswith('ResourceManager::GetSprite'):
            return ('vfs.def_fallback', 'a missing DEF -> default.def (logged); frame order fixes in spells.def, '
                    'CPRSMALL.def, FlagPort.def', 'advanced.defFixes', 'no', 'D1', 'res/def.cpp, VFS', '', '', basis)
        if fn == 'setGameDefaults':
            return ('prefs.defaults', 'first-run preferences: full screen from the ini and six display fields '
                    '(the original runs first)', '-', 'check', 'D1', 'game/prefs.cpp', '', '', basis)
        if fn == 'slider::main':
            return ('widget.slider_wheel', 'mouse wheel on sliders', 'interface.mouseWheel', 'no', 'B6',
                    'ui/widgets.cpp', 'ui_extension', 'HD.Misc.Misc', basis)
        if fn.startswith('TSystemOptionsWindow'):
            return ('options.restart_check', 'Restart refused when the map file is gone', 'interface.misc', 'no',
                    'B6', 'ui/screens/system_options', 'ui_extension', 'HD.Misc.Misc', basis)
        if fn == 'appWndProc':
            return ('app.close', 'window close -> shutDown', '-', 'no', 'C0', 'app/', '', '', basis)
        return ('misc.layout', fn, 'graphics.hdInterface', 'no', 'C5', 'ui/', '', '', basis)
    if 'HD.Rez.' in opt:
        return ('hirez.town_scale', value_class(r['old'], r['new']), 'graphics.resolution', 'no', 'C2',
                OUR_LAYOUT_FILES['C2'], '', '', basis)
    if 'HD.UI.HiRezCore' in opt:
        block = LAYOUT_BLOCK.get(point, 'C4')
        if point == 'layout.render' and re.search(r'combatManager|army::', fn):
            block = 'C4'
        detail = 'hook (HD_SOD handler re-places or clips)' if hook != 'Patch' else value_class(r['old'], r['new'])
        return ('hirez.layout', detail, 'graphics.hdInterface', 'no', block, OUR_LAYOUT_FILES[block], '', '', basis)
    if fn.startswith('type_obscuring_object'):
        return ('guard.map_cell', 'moving-object cell writes outside the map are skipped (logged) instead of '
                'writing out of bounds', 'always (HD.SoD)', 'yes', 'A (out-of-range)', 'adv/ obscuring objects '
                '(out-of-range rule: the original\'s write is reproduced when off)', 'option_branch',
                '[always] HD.SoD', basis)
    if fn.startswith('ResourceManager::') or fn == 'fopen':
        if fn == 'fopen':
            return ('vfs.redirect', 'every fopen name through the packs table; rmg.txt -> HD.File.RMG', 'packs',
                    'yes', 'D1', 'VFS (phase 2); rmg/rmg_template.cpp reads through it', '', '',
                    'R-GFX: handler HD_SOD.dll+0x14420: a pack file replaces the original (data tables, RMG '
                    'templates)')
        return ('vfs.replace_images', 'PCX -> loose .bmp of the packs (24/32-bit); loose DEFs of the packs',
                'packs', 'no', 'D1', 'VFS + res/pcx.cpp, res/def.cpp', '', '', basis)
    if fn.startswith('font::'):
        return ('font.color_override', 'HD\'s text colour override', '-', 'no', 'B6', 'res/font.cpp', '', '', basis)
    if fn.startswith('heroWindowManager::fade'):
        if hook == 'Patch':
            return ('hirez.transition', value_class(r['old'], r['new']), 'graphics.hdInterface', 'no', 'C1',
                    'ui/ window manager fades', '', '', basis)
        return ('transition.dark', 'fades skipped below 808x608 with UI.DarkTransitions', 'graphics.darkTransitions',
                'no', 'C5', 'ui/ window manager fades', '', '', basis)
    if fn.startswith('ddSetFullScreenStatus'):
        return ('out.ddraw_lock', 'a critical section around the DirectDraw calls (HD\'s threads)', '-', 'no',
                'D-not-needed', 'app/ output backend', '', '', basis)
    if fn.startswith('advManager::vw') or fn.startswith('vwClip'):
        return ('t32.view_world', 'mode-dependent bytes', 'graphics.colorDepth', 'no', 'C0',
                'ui/advmap/view_world.cpp', '', '', basis)
    if fn.startswith('advManager::draw') or fn.startswith('advManager::updateRadar'):
        return ('adv.draw_flags', 'hero / cursor / radar drawing tweaks (colour flag when 0x4ce5c0 refuses)', '-',
                'no', 'C5', 'ui/advmap/adv_cells.cpp, adv_radar.cpp', '', '', basis)
    if fn.startswith('soundManager') or (kind == 'system' and 'sound' in point):
        return ('sound.misc', fn, '-', 'no', 'D2', 'av/', '', '', basis)
    if fn in ('oldmain', 'appWndProc', 'WinMain', 'earlySetup'):
        return ('hd.app', 'HD start-up / window procedure', '-', 'no', 'D-not-needed', 'app/', '', '', basis)
    return ('other', fn, '-', 'check', '?', '?', '', '', basis)


def main(repo, handlers_csv, hooks, standlog, out_csv):
    rows = list(csv.DictReader(open(repo + '/re/patchmap/injection_map.csv', encoding='utf-8')))
    dll = {(x['eng'], x['patch_id']): x['dll'] for x in
           csv.DictReader(open(repo + '/re/patchmap/hd_injections.csv', encoding='utf-8'))}
    cand = collections.defaultdict(set)
    for x in csv.DictReader(open(handlers_csv, encoding='utf-8')):
        if x['handler_module']:
            cand[(int(x['eng'], 16), x['owner'])].add('%s+0x%s' % (x['handler_module'], x['handler_offset']))
    objs, mem = collections.defaultdict(list), {}
    for line in open(hooks):
        if line.startswith('patch '):
            f = line.split()
            objs[int(f[1], 16)].append((f[2], [int(v, 16) for v in f[3:]]))
        elif line.startswith('  mem '):
            f = line.split()
            o, off = f[2].split('+')
            mem[(o, int(off, 16))] = [int(v, 16) for v in f[4:]]
    jumps = {}
    for line in open(standlog, errors='replace'):
        m = re.match(r'\[hd\] jump (\w+) -> \w+ (\S+)\+(\w+)', line)
        if m and m.group(2) not in ('?', 'patcher_x86.dll'):
            jumps[int(m.group(1), 16)] = '%s+0x%s' % (m.group(2), m.group(3))

    def patch_bytes(a, size):
        best = None
        for o, d in objs.get(a, []):
            sz = d[6] & 0xffff if len(d) > 6 else 0

            def b(off):
                v = mem.get((o, off))
                if not v:
                    return ''
                return ' '.join('%02x' % x for x in b''.join(w.to_bytes(4, 'little') for w in v)[:min(sz, 24)])
            cur = (b(8), b(0xc))
            if sz == size:
                return cur
            best = best or cur
        return best or ('', '')

    out = []
    for r in rows:
        r['dll'] = dll.get((r['eng'], r['patch_id']), '')
        keep = r['kind'] in ('render', 'system', 'localization') or r['module'] == 'HD.Af' or \
            (r['module'] == 'HD' and r['dll'] == 'SUPER_RUS.DLL')
        if not keep:
            continue
        a = int(r['eng'], 16)
        r['handler'] = ';'.join(sorted(cand.get((a, r['module']), ()))) or jumps.get(a, '')
        r['old'], r['new'] = patch_bytes(a, int(r['size'])) if r['hook'] == 'Patch' else ('', '')
        f = classify(r)
        out.append([r['eng'], r['size'], r['hook'], r['patch_id'], r['module'], r['dll'], r['original'],
                    r['our_port'], r['our_file'], r['kind'], r['options'], r['point']] + list(f[:6]) +
                   [r['handler'], r['old'], r['new'], f[6], f[7], f[8]])
    with open(out_csv, 'w', newline='', encoding='utf-8') as fh:
        w = csv.writer(fh, lineterminator='\n')
        w.writerow(['eng', 'size', 'hook', 'patch_id', 'module', 'installer_dll', 'original', 'our_port', 'our_file',
                    'map_kind', 'map_options', 'map_point', 'feature', 'detail', 'option', 'logic_relevant', 'block',
                    'our_target', 'handler', 'old_bytes', 'new_bytes', 'proposed_kind', 'proposed_option', 'basis'])
        w.writerows(out)
    c = collections.Counter((x[12], x[15], x[16]) for x in out)
    for k, v in sorted(c.items(), key=lambda z: (z[0][2], -z[1])):
        print(v, *k)
    print(len(out), 'rows')


if __name__ == '__main__':
    main(*sys.argv[1:6])

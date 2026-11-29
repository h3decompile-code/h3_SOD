"""Maps every HD Mod / SoD_SP injection to the original function it lands in, its subsystem and its candidate option.

Inputs (all in the repository):
  re/patchmap/hd_sodsp_patches.csv         the patcher_x86 dump as CSV (ENG HD addresses; made by patchmap.py)
  re/patchmap/hd_option_map.csv            install sites and their setting conditions (made by hd_dll_options.py)
  re/patchmap/sodsp_handler_options.csv    SoD_SP's runtime options per handler (made by hd_sodsp_options.py)
  re/match/features_eng.jsonl              ENG HD function starts and sizes (Ghidra export)
  re/match/homm3decomp_functions_eng.csv   homm3-decomp names and source units by ENG address
  re/match/gog_eng_map.csv (+ _extra)      ENG HD -> GOG function pairs (columns: `eng` is GOG, `rus` is ENG HD)
  re/match/eng_rus_map.csv (+ _extra)      ENG HD -> RUS function pairs
  re/h3api/h3api_symbols.csv               H3API names (functions and globals)
  src/h3, tests                            address comments: a function counts as ported when its ENG, RUS or GOG
                                           entry appears in src/h3 (and as diff-tested when it appears in tests/)

Outputs:
  re/patchmap/hd_injections.csv            one row per injection
  re/patchmap/hd_functions.csv             one row per hooked function (all modules and options that touch it)
  re/patchmap/hd_options.csv               one row per setting (option): injections, functions, subsystems, ported

Usage: python -I tools/scripts/hd_patch_functions.py <repo root>
"""
import bisect
import collections
import csv
import json
import os
import re
import sys

TEXT = (0x401000, 0x401000 + 0x238bf2)
RDATA = (0x63a000, 0x63a000 + 0x23969)
DATA = (0x65e000, 0x65e000 + 0x4eec0)

# homm3-decomp source units -> coarse subsystems (first matching prefix wins).
SUBSYSTEMS = [
    ('LIBC', 'crt'), ('LIBCMT', 'crt'), ('LIBCPMT', 'crt'),
    ('rmg', 'rmg'),
    ('ai_combat', 'combat-ai'), ('ai_tactical', 'combat-ai'),
    ('kbwin', 'startup'), ('kb', 'startup'),  # kb.cpp: the application (WinMain, earlySetup, the main loop)
    ('ai', 'adventure-ai'), ('philai', 'adventure-ai'),
    ('cmbtmgr', 'combat'), ('combat', 'combat'), ('army', 'combat'), ('hexcell', 'combat'), ('spells', 'combat'),
    ('spelldefs', 'combat'), ('csequence', 'combat'), ('monframeinfo', 'combat'),
    ('remote', 'network'), ('dxplay', 'network'), ('netmsg', 'network'), ('multiplayerwindow', 'network'),
    ('customcampaign', 'campaign'), ('campaign', 'campaign'),
    ('soundmgr', 'sound-video'), ('sample', 'sound-video'), ('smackmgr', 'sound-video'),
    ('binkmanager', 'sound-video'), ('forcefeedback', 'sound-video'),
    ('drawing', 'graphics'), ('bitmap', 'graphics'), ('palette', 'graphics'), ('csprite', 'graphics'),
    ('font', 'graphics'), ('wingraph', 'graphics'), ('victor', 'graphics'), ('border', 'graphics'),
    ('resourcemanager', 'resources'), ('lodfile', 'resources'), ('textresource', 'resources'), ('text', 'resources'),
    ('gz', 'resources'), ('inflate', 'resources'), ('deflate', 'resources'), ('inf', 'resources'),
    ('zutil', 'resources'), ('winfile', 'resources'), ('resource', 'resources'),
    ('townmgr', 'town'), ('town', 'town'), ('castle', 'town'), ('recruit', 'town'), ('tradpost', 'town'),
    ('hillfort', 'town'), ('university', 'town'),
    ('advmgr', 'adventure'), ('adventuremapwindow', 'adventure'), ('mapcell', 'adventure'), ('hero', 'adventure'),
    ('events', 'adventure'), ('event_record', 'adventure'), ('seerhut', 'adventure'), ('objecttype', 'adventure'),
    ('objnames', 'adventure'), ('path', 'adventure'), ('findpath', 'adventure'), ('fly', 'adventure'),
    ('advspells', 'adventure'), ('creature_bank', 'adventure'), ('armygrp', 'adventure'), ('artifact', 'adventure'),
    ('creaturetype', 'adventure'), ('swapmgr', 'adventure'), ('search', 'adventure'), ('trees', 'adventure'),
    ('victorylossconditions', 'adventure'), ('game', 'game'), ('gamecontext', 'game'), ('misc', 'game'),
    ('initialize', 'startup'), ('exec', 'startup'), ('mainmenu', 'startup'), ('newgame', 'startup'),
    ('gametypewindow', 'startup'), ('scenarioinfo', 'startup'), ('u2dvers', 'startup'), ('hiscore', 'startup'),
    ('mousemgr', 'ui-core'), ('inputmgr', 'ui-core'), ('cursor', 'ui-core'), ('winmgr', 'ui-core'),
    ('window', 'ui-core'), ('subwindow', 'ui-core'), ('widget', 'ui-core'), ('button', 'ui-core'),
    ('slider', 'ui-core'), ('textntry', 'ui-core'), ('dialogbox', 'ui-core'), ('iconwdgt', 'ui-core'),
    ('textwdgt', 'ui-core'), ('textscroller', 'ui-core'), ('strip', 'ui-core'), ('resourcedisplay', 'ui-core'),
    ('singleselection', 'ui-screens'), ('bottomviewsubwindow', 'ui-screens'), ('viewwrld', 'ui-screens'),
    ('overview', 'ui-screens'), ('kbwin', 'ui-screens'), ('viewarmywindow', 'ui-screens'),
    ('sacrifice_window', 'ui-screens'), ('int', 'ui-core'), ('university_window', 'town'), ('hillfortwindow', 'town'),
    ('towngatewindow', 'town'), ('quicktownwindow', 'town'), ('combatresultswindow', 'combat'),
    ('combatoptionswindow', 'combat'), ('spellbookwindow', 'ui-screens'), ('levelupwindow', 'ui-screens'),
    ('quickherowindow', 'ui-screens'), ('quickinfowindow', 'ui-screens'), ('puzzlewindow', 'ui-screens'),
    ('questlogwindow', 'ui-screens'), ('dimensiondoorwindow', 'ui-screens'), ('adventureoptionswindow', 'ui-screens'),
    ('systemoptionswindow', 'ui-screens'), ('campaignbrief', 'campaign'),
]
SUBSYS_BY_NAME = [  # fallback by function name when homm3-decomp has no unit
    (r'^(type)?Combat|^combat|^army::|^CombatMan|^battle', 'combat'),
    (r'^rmg|^RMG|^Rmg', 'rmg'), (r'^ai|^AI|^philai', 'adventure-ai'),
    (r'^town|^Town|^H3Town', 'town'), (r'^hero::|^H3Hero', 'adventure'), (r'^advManager|^AdvMgr|^H3Adventure', 'adventure'),
    (r'^soundMgr|^sample|^Bink|^Smack', 'sound-video'), (r'^Font|^font|^bitmap|^Bitmap|^H3Load|^H3Def|^H3Pcx', 'graphics'),
    (r'^resource|^Resource|^lod|^Lod|^H3Lod', 'resources'),
]


def subsystem(unit, name):
    if unit:
        for prefix, s in SUBSYSTEMS:
            if unit.startswith(prefix):
                return s
    for rx, s in SUBSYS_BY_NAME:
        if re.search(rx, name or ''):
            return s
    return ''


def hexint(s):
    return int(s, 16)


def load_functions(root):
    starts, sizes, names = [], [], {}
    for line in open(root + '/re/match/features_eng.jsonl', encoding='utf-8'):
        f = json.loads(line)
        a = int(f['entry'], 16)
        starts.append(a)
        sizes.append(int(f['size']))
        names[a] = f['name']
    order = sorted(range(len(starts)), key=lambda i: starts[i])
    return [starts[i] for i in order], [sizes[i] for i in order], names


def load_pairs(path, eng_col, other_col):
    out = {}
    if os.path.exists(path):
        for r in csv.DictReader(open(path, encoding='utf-8')):
            out[hexint(r[eng_col])] = hexint(r[other_col])
    return out


def address_tokens(root, sub):
    """All hex numbers of five or more digits in the sources of one tree, as ints."""
    rx = re.compile(r'0x([0-9a-fA-F]{5,8})\b')
    found = set()
    for dirpath, _, files in os.walk(os.path.join(root, sub)):
        for fn in files:
            if fn.endswith(('.cpp', '.h', '.inc', '.hpp')) and not fn.startswith('gog_map'):
                for m in rx.finditer(open(os.path.join(dirpath, fn), encoding='utf-8', errors='replace').read()):
                    found.add(int(m.group(1), 16))
    return found


KEY = re.compile(r'\[([^\]]+)\]')


def load_options(root):
    """(address, patcher instance) -> (options, condition, dll, handler) from the install-site maps."""
    sodsp = {}
    p = root + '/re/patchmap/sodsp_handler_options.csv'
    if os.path.exists(p):
        for r in csv.DictReader(open(p, encoding='utf-8')):
            sodsp[r['handler']] = ['SoD_SP.' + o for o in r['options'].split()]
    sites = collections.defaultdict(list)
    p = root + '/re/patchmap/hd_option_map.csv'
    if os.path.exists(p):
        for r in csv.DictReader(open(p, encoding='utf-8')):
            sites[(hexint(r['address']), r['module'])].append(r)

    def resolve(a, module):
        rs = sites.get((a, module)) or sites.get((a, ''))
        if not rs:
            return '?', '', '', ''
        keys, conds = set(), set()
        for r in rs:
            keys |= set(KEY.findall(r['effective_condition']))
            if r['effective_condition'] != '1':
                conds.add(r['effective_condition'])
            if r['dll'] == 'SoD_SP.dll':
                keys |= set(sodsp.get(r['handler'], []))
        opt = ' '.join(sorted(keys)) if keys else ('always' if not conds else 'other')
        return opt, ' | '.join(sorted(conds))[:400], rs[0]['dll'], ' '.join(sorted({r['handler'] for r in rs}))
    return resolve


def main(root):
    starts, sizes, fnames = load_functions(root)
    decomp = {}
    dstarts, dsizes = [], []
    for r in csv.DictReader(open(root + '/re/match/homm3decomp_functions_eng.csv', encoding='utf-8')):
        a = hexint(r['address'])
        decomp[a] = (r['name'], r['unit'])
        size = r['target_size'] or r['gog_size']
        if size:
            dstarts.append(a)
            dsizes.append(int(size))
    order = sorted(range(len(dstarts)), key=lambda i: dstarts[i])
    dstarts, dsizes = [dstarts[i] for i in order], [dsizes[i] for i in order]
    h3api_f, h3api_d = {}, {}
    for r in csv.DictReader(open(root + '/re/h3api/h3api_symbols.csv', encoding='utf-8')):
        (h3api_f if r['kind'] == 'func' else h3api_d)[hexint(r['address'])] = r['name']
    gog = load_pairs(root + '/re/match/gog_eng_map.csv', 'rus', 'eng')
    gog.update(load_pairs(root + '/re/match/gog_eng_map_extra.csv', 'eng', 'gog'))
    rus = load_pairs(root + '/re/match/eng_rus_map.csv', 'eng', 'rus')
    src_tokens = address_tokens(root, 'src/h3')
    test_tokens = address_tokens(root, 'tests')
    true32 = set()
    p = root + '/re/patchmap/hd_true32_functions.csv'
    for r in csv.DictReader(open(p, encoding='utf-8')):
        if r['eng_function']:
            true32.add(hexint(r['eng_function']))
    resolve = load_options(root)
    data_names = sorted(h3api_d.items())
    data_keys = [a for a, _ in data_names]

    eng_entries = set(starts)
    gog_to_eng = {v: k for k, v in gog.items()}
    rus_to_eng = {v: k for k, v in rus.items()}

    def mentioned(fe, g, ru, tokens):
        # 'yes' when one of the function's addresses is in the sources and cannot be another function's address in
        # one of the other builds (comments mix ENG, RUS and GOG addresses); 'maybe' when every match is ambiguous.
        hits = []
        if fe in tokens:
            hits.append(gog_to_eng.get(fe, fe) == fe and rus_to_eng.get(fe, fe) == fe)
        if g and g in tokens:
            hits.append((g not in eng_entries or g == fe) and rus_to_eng.get(g, fe) == fe)
        if ru and ru in tokens:
            hits.append((ru not in eng_entries or ru == fe) and gog_to_eng.get(ru, fe) == fe)
        return '' if not hits else ('yes' if any(hits) else 'maybe')

    def find_function(a):
        # homm3-decomp's boundaries first (Ghidra left some functions undefined or split), then Ghidra's.
        for st, sz in ((dstarts, dsizes), (starts, sizes)):
            i = bisect.bisect_right(st, a) - 1
            if i >= 0 and st[i] <= a < st[i] + max(sz[i], 1):
                return st[i], sz[i]
        return None, None

    rows = []
    funcs = collections.OrderedDict()
    for r in csv.DictReader(open(root + '/re/patchmap/hd_sodsp_patches.csv', encoding='utf-8')):
        a = hexint(r['address'])
        module = r['module']
        if TEXT[0] <= a < TEXT[1]:
            section = 'text'
        elif RDATA[0] <= a < RDATA[1]:
            section = 'rdata'
        elif DATA[0] <= a < DATA[1]:
            section = 'data'
        else:
            section = 'dll'  # code of another loaded module (a system or plugin DLL), not the exe
        fe, fs = find_function(a) if section == 'text' else (None, None)
        name, unit = ('', '')
        if fe is not None:
            name, unit = decomp.get(fe, ('', ''))
            if not name or name.startswith('FUN_'):
                name = h3api_f.get(fe) or fnames.get(fe, '')
        elif section in ('rdata', 'data'):
            i = bisect.bisect_right(data_keys, a) - 1
            if i >= 0 and a - data_keys[i] < 0x100:
                name = data_names[i][1] + ('' if a == data_keys[i] else '+0x%x' % (a - data_keys[i]))
        sub = subsystem(unit, name) if fe is not None else ('data' if section in ('rdata', 'data') else '')
        if fe is not None and fe in true32 and module == 'HD.True32':
            sub = sub or 'graphics'
        g = gog.get(fe) if fe is not None else None
        ru = rus.get(fe) if fe is not None else None
        ported = ''
        tested = ''
        if fe is not None:
            ported = mentioned(fe, g, ru, src_tokens)
            tested = mentioned(fe, g, ru, test_tokens)
        where = '' if fe is None else ('entry' if a == fe else '+0x%x' % (a - fe))
        opt, cond, dll, handler = resolve(a, module)
        row = {
            'eng': '0x%08x' % a, 'size': r['size'], 'kind': r['kind'], 'patch_id': r['patch_id'], 'module': module,
            'section': section, 'eng_function': '' if fe is None else '0x%08x' % fe, 'offset': where,
            'gog_function': '' if not g else '0x%08x' % g, 'rus_function': '' if not ru else '0x%08x' % ru,
            'name': name, 'unit': unit, 'subsystem': sub, 'option': opt, 'ported': ported, 'tested': tested,
            'dll': dll, 'handler': handler, 'condition': cond,
        }
        rows.append(row)
        if fe is not None:
            f = funcs.setdefault(fe, {'eng_function': row['eng_function'], 'gog_function': row['gog_function'],
                                      'rus_function': row['rus_function'], 'size': fs, 'name': name, 'unit': unit,
                                      'subsystem': sub, 'ported': ported, 'tested': tested,
                                      'modules': collections.Counter(), 'kinds': collections.Counter(),
                                      'options': collections.Counter(), 'at_entry': False})
            f['modules'][module] += 1
            f['kinds'][r['kind']] += 1
            for o in opt.split():
                f['options'][o] += 1
            f['at_entry'] |= (a == fe and r['kind'] == 'HiHook')

    cols = list(rows[0].keys())
    with open(root + '/re/patchmap/hd_injections.csv', 'w', newline='', encoding='utf-8') as fo:
        w = csv.DictWriter(fo, cols)
        w.writeheader()
        w.writerows(rows)
    with open(root + '/re/patchmap/hd_functions.csv', 'w', newline='', encoding='utf-8') as fo:
        w = csv.writer(fo)
        w.writerow(['eng_function', 'gog_function', 'rus_function', 'size', 'name', 'unit', 'subsystem', 'ported',
                    'tested', 'hihook_at_entry', 'injections', 'modules', 'kinds', 'options'])
        for fe in sorted(funcs):
            f = funcs[fe]
            fmt = lambda c: ' '.join('%s:%d' % kv for kv in sorted(c.items()))
            w.writerow([f['eng_function'], f['gog_function'], f['rus_function'], f['size'], f['name'], f['unit'],
                        f['subsystem'], f['ported'], f['tested'], 'yes' if f['at_entry'] else '',
                        sum(f['modules'].values()), fmt(f['modules']), fmt(f['kinds']), fmt(f['options'])])

    opts = collections.OrderedDict()
    for r in rows:
        for o in r['option'].split() or ['?']:
            key = o if o not in ('always', 'other', '?') else r['module'] + ' (' + o + ')'
            e = opts.setdefault(key, {'injections': 0, 'modules': collections.Counter(), 'funcs': {},
                                      'subsystems': collections.Counter()})
            e['injections'] += 1
            e['modules'][r['module']] += 1
            e['subsystems'][r['subsystem'] or '-'] += 1
            if r['eng_function']:
                e['funcs'][r['eng_function']] = (r['name'], r['ported'])
    with open(root + '/re/patchmap/hd_options.csv', 'w', newline='', encoding='utf-8') as fo:
        w = csv.writer(fo)
        w.writerow(['option', 'injections', 'functions', 'ported_functions', 'modules', 'subsystems', 'functions_named'])
        for k in sorted(opts, key=lambda k: -opts[k]['injections']):
            e = opts[k]
            fmt = lambda c: ' '.join('%s:%d' % kv for kv in c.most_common())
            named = ' '.join(sorted({n for n, _ in e['funcs'].values() if n and not n.startswith(('FUN_', 'Catch'))}))
            w.writerow([k, e['injections'], len(e['funcs']), sum(1 for _, p in e['funcs'].values() if p == 'yes'),
                        fmt(e['modules']), fmt(e['subsystems']), named[:600]])
    print('options:', len(opts), '; injections tied to a setting:',
          sum(1 for r in rows if r['option'] not in ('?', 'always', 'other')), ' always:',
          sum(1 for r in rows if r['option'] == 'always'), ' other condition:',
          sum(1 for r in rows if r['option'] == 'other'), ' install site not found:',
          sum(1 for r in rows if r['option'] == '?'))

    # Summary to stdout.
    print(len(rows), 'injections,', len(funcs), 'functions')
    bysec = collections.Counter(r['section'] for r in rows)
    print('sections:', dict(bysec), ' outside any function in .text:',
          sum(1 for r in rows if r['section'] == 'text' and not r['eng_function']))
    for k in ('ported', 'tested'):
        print(k, 'functions: yes', sum(1 for f in funcs.values() if f[k] == 'yes'), ' maybe',
              sum(1 for f in funcs.values() if f[k] == 'maybe'))
    print('\nby subsystem (injections / functions / ported functions):')
    sub_i = collections.Counter(r['subsystem'] for r in rows)
    sub_f = collections.Counter(f['subsystem'] for f in funcs.values())
    sub_p = collections.Counter(f['subsystem'] for f in funcs.values() if f['ported'] == 'yes')
    for s, n in sub_i.most_common():
        print('  %-14s %5d %5d %5d' % (s or '-', n, sub_f[s], sub_p[s]))
    print('\nby module x subsystem:')
    ms = collections.Counter((r['module'], r['subsystem']) for r in rows)
    for m in sorted({r['module'] for r in rows}):
        print('  %-34s' % m, ', '.join('%s %d' % (s or '-', n) for (mm, s), n in ms.most_common() if mm == m))


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else '.')

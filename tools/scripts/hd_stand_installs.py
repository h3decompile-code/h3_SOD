"""Which HD Mod / SoD_SP injections the HD stand installs under which settings (re-verifies the option map).

HD.True32's and most of HD+'s install code is table-driven: no install site in the static code (hd_mod.md). This
script ties them at run time instead: it runs the HD stand (h3_hdstand, which starts HD in its own process exactly as
the game does and writes patcher_x86's dump with H3_HD_DUMP) once with the copy's sod.ini as it is and once per
variant with one setting changed, then compares the dumps: an injection missing under a variant is installed only
under the setting's other value.

  run      python -I tools/scripts/hd_stand_installs.py run <repo> <HD copy dir> <out dir> [variant ...]
           (default: every variant below; the copy's sod.ini is restored afterwards; each run at Idle priority under
           a 4-minute watchdog that kills only its own PID)
  compare  python -I tools/scripts/hd_stand_installs.py compare <repo> <out dir>
           -> re/patchmap/stand_installs.csv: one row per injection of hd_sodsp_patches.csv: in the stand's dump with
           the reference install's settings, and the variants under which it is not installed
  list     python -I tools/scripts/hd_stand_installs.py list <repo> <dump.txt>
           the injections of hd_sodsp_patches.csv one dump holds (any ini: run the stand by hand with H3_HD_DUMP)

The HD copy is a copy of the game folder outside Original\ (hd_mod.md "The HD stand"); its _HD3_Data\Settings\sod.ini
is the base (the reference install's settings). Needs build\Release\tests\h3_hdstand.exe (or --exe <path> after the command).
Matching is by (address, size, hook kind, instance) with multiplicity: patch ids shift by one in the stand (its own
instance comes first). Hooks inside other DLLs (section dll) cannot be matched: their address differs per process.
"""
import collections
import csv
import os
import re
import shutil
import subprocess
import sys

# name -> (ini key, value, the option it reveals, what "not installed" means)
VARIANTS = collections.OrderedDict([
    ('hdplus0', ('HD+', '0', 'HD+.On', '<HD+> = 0')),
    ('mode0', ('Graphics.Mode', '0', 'HD.Option.ColorMode', '<Graphics.Mode> = 0')),
    ('mode1', ('Graphics.Mode', '1', 'HD.Option.ColorMode', '<Graphics.Mode> = 1')),
    ('mode2', ('Graphics.Mode', '2', 'HD.Option.ColorMode', '<Graphics.Mode> = 2')),
    ('mode3', ('Graphics.Mode', '3', 'HD.Option.ColorMode', '<Graphics.Mode> = 3')),
    ('mode4', ('Graphics.Mode', '4', 'HD.Option.ColorMode', '<Graphics.Mode> = 4')),
    ('hirez0', ('UI.HiRezCore', '0', 'HD.UI.HiRezCore', '<UI.HiRezCore> = 0')),
    ('battlesaver0', ('Misc.BattleSaver', '0', 'HD.Misc.BattleSaver', '<Misc.BattleSaver> = 0')),
    ('tsaver1', ('Misc.TournamentSaver', '1', 'HD.Misc.TournamentSaver', '<Misc.TournamentSaver> = 1')),
    ('quickcombat0', ('HD.QuickCombat', '0', 'HD.QuickCombat', '<HD.QuickCombat> = 0')),
    ('syscur0', ('Graphics.SystemCursors', '0', 'HD.Option.SysCursors', '<Graphics.SystemCursors> = 0')),
    ('darktr0', ('UI.DarkTransitions', '0', 'HD.UI.DarkTransitions', '<UI.DarkTransitions> = 0')),
    ('clip0', ('UI.ClipCursor', '0', 'HD.Option.ClipCursor', '<UI.ClipCursor> = 0')),
    ('qarmy1', ('UI.QuickArmyManagementMode', '1', 'HD.Option.ArmyMngMode', '<UI.QuickArmyManagementMode> = 1')),
    ('threads0', ('Graphics.Threads', '0', 'HD.Graphics.Nx.Threads', '<Graphics.Threads> = 0')),
    ('cpu1', ('Sys.CPU.ReduceUsage', '1', 'HD.Option.CpuPatch', '<Sys.CPU.ReduceUsage> = 1')),
    ('showhero0', ('UI.Battle.ShowAlwaysHeroInfo', '0', 'UI.Battle.ShowAlwaysHeroInfo',
                   '<UI.Battle.ShowAlwaysHeroInfo> = 0')),
])
# HD+.Settings: 14 run-time fields; each flipped alone (none changes what is installed: the handlers read them).
_HDPS = ['0', '0', '0', '0', '0', '1', '0', '60000', '60000', '0', '0', '0', '1', '0']
for _i, _v in enumerate(_HDPS):
    _nv = list(_HDPS)
    _nv[_i] = '1' if _v == '0' else '0'
    VARIANTS['hdps%02d' % _i] = ('HD+.Settings', ', '.join(_nv), 'HD+.Settings[%d]' % _i,
                                 '<HD+.Settings> field %d = %s' % (_i, _nv[_i]))

DUMP_RX = re.compile(r'\(([0-9A-F]{8}) ([0-9A-F]{2}) (\w+)\s+(\d+) - ([^)]+)\)')


def set_key(text, key, value):
    pat = re.compile(r'^<' + re.escape(key) + r'>.*$', re.M)
    line = '<%s> = %s' % (key, value)
    if pat.search(text):
        return pat.sub(lambda m: line, text, count=1)
    return text.rstrip('\n') + '\n' + line + '\n'


def run_stand(exe, hd_dir, dump, log):
    env = dict(os.environ, H3_HD_DIR=hd_dir, H3_HD_DUMP=dump, H3_AV_MUTE='1')
    env.setdefault('H3_ORIGINAL_DIR', 'Original')
    with open(log, 'w') as out:
        p = subprocess.Popen([exe, 'NoSuchTest_DumpOnly'], env=env, stdout=out, stderr=subprocess.STDOUT,
                             creationflags=0x40)  # IDLE_PRIORITY_CLASS
        try:
            return p.wait(timeout=240)
        except subprocess.TimeoutExpired:
            subprocess.call(['taskkill', '/T', '/F', '/PID', str(p.pid)])
            return 'timeout'


def cmd_run(args):
    exe = None
    if '--exe' in args:
        i = args.index('--exe')
        exe = args[i + 1]
        del args[i:i + 2]
    repo, hd_dir, out_dir = args[:3]
    names = args[3:] or list(VARIANTS)
    exe = exe or os.path.join(repo, 'build', 'Release', 'tests', 'h3_hdstand.exe')
    ini = os.path.join(hd_dir, '_HD3_Data', 'Settings', 'sod.ini')
    os.makedirs(out_dir, exist_ok=True)
    base_bytes = open(ini, 'rb').read()
    base = base_bytes.decode('latin-1').replace('\r\n', '\n')
    try:
        for name in ['base'] + names:
            text = base
            if name != 'base':
                key, value = VARIANTS[name][:2]
                text = set_key(base, key, value)
            with open(ini, 'w', encoding='latin-1', newline='\r\n') as f:
                f.write(text)
            dump = os.path.join(out_dir, name + '.txt')
            if os.path.exists(dump):
                os.remove(dump)
            code = run_stand(exe, hd_dir, dump, os.path.join(out_dir, name + '.out'))
            print('%-14s exit %s, dump %s' % (name, code, 'written' if os.path.exists(dump) else 'MISSING'))
    finally:
        with open(ini, 'wb') as f:
            f.write(base_bytes)


def load_dump(path):
    c = collections.Counter()
    with open(path, encoding='latin-1') as f:
        for line in f:
            if line.startswith('['):
                for a, size, hook, _pid, mod in DUMP_RX.findall(line):
                    c[(int(a, 16), int(size, 16), hook, mod.strip())] += 1
    return c


def load_patches(repo):
    with open(os.path.join(repo, 're/patchmap/hd_sodsp_patches.csv'), encoding='utf-8') as f:
        rows = list(csv.DictReader(f))
    seen = collections.Counter()
    for r in rows:
        k = (int(r['address'], 16), int(r['size']), r['kind'], r['module'])
        seen[k] += 1
        r['_key'], r['_nth'] = k, seen[k]
    return rows


def cmd_compare(args):
    repo, out_dir = args[:2]
    base = load_dump(os.path.join(out_dir, 'base.txt'))
    dumps = collections.OrderedDict()
    for name in VARIANTS:
        p = os.path.join(out_dir, name + '.txt')
        if os.path.exists(p):
            dumps[name] = load_dump(p)
        else:
            print('no dump for', name)
    rows = load_patches(repo)
    out = []
    for r in rows:
        k, n = r['_key'], r['_nth']
        if k[0] >= 0x700000:
            stand, gone = 'dll (the address differs per process)', []
        elif base[k] >= n:
            stand = 'yes'
            gone = [VARIANTS[v][3] for v, d in dumps.items() if d[k] < n]
        else:
            stand, gone = 'no', []
        out.append({'address': r['address'], 'size': r['size'], 'kind': r['kind'], 'patch_id': r['patch_id'],
                    'module': r['module'], 'in_stand': stand, 'not_installed_with': '; '.join(gone)})
    path = os.path.join(repo, 're/patchmap/stand_installs.csv')
    with open(path, 'w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, list(out[0].keys()), lineterminator='\n')
        w.writeheader()
        w.writerows(out)
    print('rows', len(out), collections.Counter(r['in_stand'] for r in out).most_common())
    c = collections.Counter((r['module'], r['not_installed_with']) for r in out if r['not_installed_with'])
    for (m, g), v in sorted(c.items()):
        print('  %4d %-16s not with: %s' % (v, m, g))


def cmd_list(args):
    repo, dump = args[:2]
    d = load_dump(dump)
    rows = load_patches(repo)
    have = [r for r in rows if d[r['_key']] >= r['_nth']]
    for r in have:
        print(r['address'], r['size'], r['kind'], r['module'])
    print('installed: %d of %d' % (len(have), len(rows)), collections.Counter(r['module'] for r in have).most_common())


if __name__ == '__main__':
    cmds = {'run': cmd_run, 'compare': cmd_compare, 'list': cmd_list}
    if len(sys.argv) < 3 or sys.argv[1] not in cmds:
        print(__doc__)
        sys.exit(2)
    cmds[sys.argv[1]](sys.argv[2:])

"""Whole games on the HD stand with changed options: every option that acts on the game's logic turned once from its shipped
value, and random mixes of them.

  python -I tools/scripts/hd_option_games.py --out build/wg/opt [--days 8] [--mixes 8] [--workers 3] [--only A,B] [--what single,mix]

Each run is hd_set_runs.py on the set the option belongs to (HD Mod's and SoD_SP's together: hdsodsp) with --more NAME=value. The
summary (<out>/summary.csv) gives beside the results what the games compared: a game that ended at once is no agreement. The first
run is the shipped set itself; "acted" is how often a changed option acted in the games: of an option turned off, in the shipped set's
run (0: these games do not reach it, so its run says nothing about it), of one turned on, in its own.
"""
import argparse
import csv
import os
import random
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
# The option's name on the stand (tests/difftest/hd_options.h) and its shipped value (src/h3/mod/builtin_options.cpp).
LOGIC = {
    'DisablePlague': 1, 'DisableDoubleGrowth': 1, 'DisableWeeklyGrowth': 1, 'FixResourcesOverflow': 1, 'FixPrimaryOverflow': 1,
    'FixCreaturesOverflow': 1, 'QCoverflow': 1, 'MovementBugs': 1, 'AdmiralBugFix': 1, 'HeroFusion': 1, 'Hireable': 1, 'EventBug': 1,
    'NagaBank': 0, 'CombatObstacles': 1, 'OriginalRNG': 1, 'CreaturesSplit': 1, 'CloneBug': 0, 'BerserkAI': 0, 'Vanish': 1,
    'Earthquake': 1, 'EnchantersFix': 1, 'AnchorBug': 1, 'FixTurretBug': 1, 'AICheats': 1, 'AINecromancy': 1, 'FastBattleBugs': 1,
    'AIMagicMirror': 1, 'Development': 0,
    'HD+.AiSwapper': 1, 'HD+.MapRules': 1, 'HD+.AiRules': 1, 'HD.Fix.Crit.RandHeroRandCreatures': 1, 'HD.Fix.Crit.Tavern.Rumors': 1,
    'HD.SoD.GetHeroBoat': 1, 'HD.SoD.NewMapClearRecords': 1, 'HD.SoD.ShipyardsOffMap': 1, 'HD.SoD.CellGuards': 1,
    'HD.SoD.TownPortalConfirmation': 1, 'HD.UI.AdvMgr.SkipMapMsgs': 1, 'HD.UI.Ext.CombatMgr': 1, 'HD.UI.Tavern.InviteHero': 0,
}
# Turned together: the naga bank's gems are HD+'s link in the chain of the text files' repair, which the stand keeps whole.
WITH = {'HD+.MapRules': 'HD.Fix.Crit.TextFilesBugs=0'}


def items(names):
    return ','.join([f'{n}={1 - LOGIC[n]}' for n in names] + [WITH[n] for n in names if n in WITH])


def figures(folder):
    """What the games of a run compared, added over its output files."""
    total = {}
    for name in os.listdir(folder):
        if not name.endswith('.txt'):
            continue
        text = open(os.path.join(folder, name), encoding='utf-8', errors='replace').read()
        for key, rx in (('days', r'(\d+) days saved alike'), ('ai turns', r'(\d+) AI turns'), ('human turns', r'(\d+) human turns'),
                        ('ai battles', r'visits of ported types, (\d+) battles'),
                        ('human battles', r'quick combat on both sides: (\d+)')):
            total[key] = total.get(key, 0) + sum(int(x) for x in re.findall(rx, text))
        for option, n in re.findall(r"^\[hd\] the mod's (.+?)(?:: .*)? changed (\d+) results", text, re.M):
            acted = total.setdefault('acted', {})
            acted[option] = acted.get(option, 0) + int(n)
        for line in re.findall(r'^ *skipped: (.*)$', text, re.M):
            if 'newMap differs' in line:  # the game never began: a difference the whole-game tests leave to Diff_NewMap_UserMaps
                total['newmap differs'] = total.get('newmap differs', 0) + int(line.rsplit(':', 1)[1])
            if 'not reproduced' in line:
                total.setdefault('refused', []).append(line)
    return total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--tests', default='Diff_E2E_HumanDays@0/4,Diff_E2E_AiDays@0/4,Diff_E2E_HumanDays@1/4')
    ap.add_argument('--days', type=int, default=8)
    ap.add_argument('--mixes', type=int, default=8)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--workers', type=int, default=3)
    ap.add_argument('--timeout', default='1800')
    ap.add_argument('--only', default='')
    ap.add_argument('--what', default='single,mix')
    ap.add_argument('--exe', default='')
    ap.add_argument('--more', default='', help='items for every run')
    args = ap.parse_args()
    runs = [('shipped', '')]
    shipped = {}
    if 'single' in args.what:
        for name in LOGIC:
            if not args.only or name in args.only.split(','):
                runs.append((name, items([name])))
    if 'mix' in args.what:
        for k in range(args.mixes):
            r = random.Random(args.seed * 1000 + k)
            if args.only and f'mix{args.seed}_{k}' not in args.only.split(','):
                continue
            runs.append((f'mix{args.seed}_{k}', items([n for n in LOGIC if r.random() < 0.4])))
    os.makedirs(args.out, exist_ok=True)
    bad = 0
    with open(os.path.join(args.out, 'summary.csv'), 'a', newline='', encoding='utf-8') as f:
        rows = csv.writer(f)
        for name, more in runs:
            out = os.path.join(args.out, name)
            subprocess.run([sys.executable, '-I', os.path.join(HERE, 'hd_set_runs.py')] + (['--exe', args.exe] if args.exe else []) +
                           ['--out', out, '--sets', 'hdsodsp', '--tests',
                            args.tests, '--group', '1', '--workers', str(args.workers), '--timeout', args.timeout, '--env',
                            f'H3_E2E_DAYS={args.days}', '--more', ','.join(x for x in (more, args.more) if x)],
                           stdout=subprocess.DEVNULL, check=False)
            results = [r[3] for r in csv.reader(open(os.path.join(out, 'results.csv'), encoding='utf-8'))]
            got = figures(out)
            acted = got.pop('acted', {})
            if name == 'shipped':
                shipped = acted
            elif name in LOGIC:
                got['acted'] = (shipped if LOGIC[name] else acted).get(name, 0)
            alike = all(x == 'ok' for x in results) and got.get('days', 0) > 0 and not got.get('newmap differs')
            bad += not alike
            rows.writerow([name, more, ' '.join(results)] + [f'{k} {v}' for k, v in got.items()])
            f.flush()
            print('ok  ' if alike else 'BAD ', name, ' '.join(results), got, flush=True)
    print(f'{len(runs)} runs, {bad} not alike')


if __name__ == '__main__':
    main()

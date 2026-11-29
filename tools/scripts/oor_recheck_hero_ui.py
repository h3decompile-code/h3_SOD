"""The oor-recheck of the hero-ui group (re/audit/oor_recheck.csv, re/notes/oor-recheck-hero-ui.md): every row's
proof checked against the values a hex-edited map or save, or an edited text in a LOD, can give. This script writes
the outcome into re/audit/branch_gaps.csv (reason, note) and re/audit/branch_triage.csv (the rows of the same blocks):

  - structural: the proof rests on code, constant arguments or the exe's own data; the note gets `oor: structural`
    and the reason (one of the categories below);
  - reached: a new or extended diff test now reaches the block (the coverage hits drop the row at `report`);
  - test: the block depends on such a value and needs a case not written yet (named in the note);
  - crash: the original faults right after the block on a hacked save's value; the port refuses there.

Usage: python -I tools/scripts/oor_recheck_hero_ui.py [--dry]
Rerunning is safe: a note that already has an `oor:` tag is left as it is.
"""
import collections
import csv
import gzip
import io
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
AUDIT = os.path.join(ROOT, 're', 'audit')

STRUCTURAL = ('oor: structural (hero-ui recheck: the proof rests on the code, constant arguments or the exe\'s own '
              'data; no value a map, save or LOD text sets reaches the test)')
TAGS = {
    'def': ('oor: structural for map, save and text values (the shipped LOD\'s DEF files decide the frame count; a DEF '
            'without frames in group 0 is an asset edit, outside the recheck)'),
    'combo': ('oor: structural (the combinations are code constants, makeArtifactComponentMask; ARTRAITS.TXT and no '
              'map or save sets partOfCombo, and the artifact id is a constant here)'),
    'net': 'oor: structural (network play only: no map, save or text value)',
    'clamp3': ('oor: structural (getLuck / getMorale / getArmyLuck apply the -3..3 limit in the code; hacked bonus '
               'bytes included, Diff_HeroScreen / Diff_HeroMeeting give -12)'),
    'primary': ('oor: structural (getPrimarySkill clamps each skill to 0..99 in the code, homm3-decomp hero.h:981: a '
                'hacked primary skill included)'),
    'garrison': ('oor: structural (the garrison hero id is tested >= 0 just before; a hacked -1 in the player\'s hero '
                 'or town list faults earlier, crash-proof: 0x4bac5a)'),
    'guarded': 'oor: structural (the id is tested against -1 or >= 0 just before the inlined getter)',
    'moraletext': ('oor: data-dependent text, tested: Diff_MoraleTexts\' blank cases (a third of the ARRAYTXT / GENRLTXT '
                   'lines empty, one case in eight) do not reach it; the arms need a temporary both shared and '
                   'appended (VC6 string, structural)'),
    'recruit': ('oor: tested (uitest21: every out-of-range creature type faults inside recruitUnit::open first, '
                'Diff_Uitest21_PortalTypes)'),
    'spellrc': ('oor: an empty description of an edited SPTRAITS.TXT reaches the c_str arms (Diff_HeroSpellbook\'s '
                'edited books); these decrement arms of the fresh temporary stay structural'),
}
# Rows that now depend on a value the recheck found reachable but not yet tested: reason `test`.
TEST = {
    'towntype-event': ('oor: data (a save\'s town type 9..255 reads g_dwellingType past its 9 rows: a creature outside '
                       '0..150 reaches getArmyName\'s "" arm); needs town::giveEventReward past the town tables, which '
                       'the port refuses (h3/play/next_player.cpp GiveEventReward, the town-ai recheck)'),
    'towntype-siege': ('oor: data (a save\'s town type 9..255: the AI\'s buySiegeEngine reads g_blacksmithArtifacts '
                       'past its 9 entries, the .bss globals from 0x6aaa40, so the engine is any value); needs '
                       'aiEnterTown / buySiegeEngine past the town types, which the port refuses (h3/adv/'
                       'ai_town_visit.cpp, the town-ai recheck)'),
    'text': ('oor: data (an edited LOD text with this line empty opens the arm: %s); a blanked-text case of the window '
             'is the next step (re/notes/oor-recheck-hero-ui.md)'),
}
CRASH = {
    'getplayer': ('oor: crash (a hacked save\'s hero with owner -1 in a player\'s list reaches the NULL return; every '
                  'out-of-line caller dereferences it at once and faults; the port refuses at the owner test: '
                  'h3/adv/pathfinder.cpp, ai_event.cpp, object_visit_monsters.cpp)'),
}
# By the dump's group number (the rows grouped by func, name, reason, note in file order).
GROUP = {}
for g in (34, 39, 40, 41, 192, 217, 293, 296):
    GROUP[g] = ('tag', 'def')
for g in list(range(101, 105)) + list(range(106, 110)) + [121, 122] + list(range(124, 130)) + \
        list(range(131, 143)) + list(range(144, 154)) + [155] + list(range(156, 162)) + list(range(163, 173)) + \
        list(range(174, 182)) + [184, 185, 186]:
    GROUP[g] = ('tag', 'combo')
for g in (62, 63, 64, 95, 96, 97, 98):
    GROUP[g] = ('tag', 'net')
for g in (115, 248, 249, 244, 324, 372):
    GROUP[g] = ('tag', 'clamp3')
GROUP[14] = ('tag', 'primary')
for g in (84, 85):
    GROUP[g] = ('tag', 'garrison')
for g in (82, 94, 371):
    GROUP[g] = ('tag', 'guarded')
for g in (105, 110):
    GROUP[g] = ('tag', 'moraletext')
GROUP[256] = ('tag', 'recruit')
GROUP[319] = ('tag', 'spellrc')
GROUP[347] = ('test', 'towntype-event')
for g in (253, 254):
    GROUP[g] = ('test', 'towntype-siege')
GROUP[173] = ('crash', 'getplayer')
TEXTS = {
    1: 'GENRLTXT line 261, the cheater text',
    3: 'CRBANKS.TXT names, the guarded army\'s GENRLTXT line',
    58: 'the reward\'s alternate GENRLTXT format',
    113: 'SKILLLEV.TXT / SSTRAITS.TXT / PRISKILL.TXT names in the built description; Diff_HeroScreen\'s emptied '
         'SSTRAITS descriptions do not reach it',
    114: 'the GENRLTXT backpack lines',
    189: 'OBJECTS.TXT, a monster template\'s DEF name',
    191: 'OBJECTS.TXT, a monster template\'s DEF name',
    213: 'the GENRLTXT CD-required format',
    214: 'the GENRLTXT wrong-edition format',
    257: 'the GENRLTXT format of the creature\'s line',
    354: 'ARTRAITS.TXT, a war machine\'s description',
    366: 'the GENRLTXT tuition / purchase formats',
}
for g in TEXTS:
    GROUP[g] = ('test', 'text')


def load_hits():
    with gzip.open(os.path.join(ROOT, 're', 'coverage', 'hits.csv.gz'), 'rt', newline='') as f:
        return {int(r['block'], 16) for r in csv.DictReader(f)}


def main(argv):
    dry = '--dry' in argv
    rows = [r for r in csv.DictReader(open(os.path.join(AUDIT, 'oor_recheck.csv'), encoding='utf-8', newline=''))
            if r['group'] == 'hero-ui']
    groups = collections.OrderedDict()
    for r in rows:
        groups.setdefault((r['func'], r['name'], r['reason'], r['note']), []).append(r['block'])
    hits = load_hits()
    decide = {}  # (func, block) -> (reason or None, tag)
    counts = collections.Counter()
    for n, (key, blocks) in enumerate(groups.items(), 1):
        func = key[0]
        kind, what = GROUP.get(n, ('tag', None))
        for b in blocks:
            if int(b, 16) in hits:
                decide[(func, b)] = (None, None)
                counts['reached'] += 1
                continue
            if kind == 'tag':
                decide[(func, b)] = (None, TAGS[what] if what else STRUCTURAL)
                counts['structural' if what not in ('moraletext', 'recruit', 'spellrc') else 'data-tested'] += 1
            elif kind == 'test':
                decide[(func, b)] = ('test', TEST[what] % TEXTS[n] if what == 'text' else TEST[what])
                counts['test'] += 1
            else:
                decide[(func, b)] = ('crash', CRASH[what])
                counts['crash'] += 1

    def norm(v):
        return '0x%08x' % int(v, 16)

    def apply(path, keyf, reason_field):
        with open(path, encoding='utf-8', newline='') as f:
            text = f.read()
        eol = '\r\n' if '\r\n' in text.splitlines(True)[0] else '\n'
        rd = csv.reader(io.StringIO(text))
        fields = next(rd)
        ni, ri = fields.index('note'), fields.index(reason_field)
        out = io.StringIO()
        w = csv.writer(out, lineterminator=eol)
        w.writerow(fields)
        changed = 0
        for row in rd:
            r = dict(zip(fields, row))
            k = keyf(r) if len(row) >= len(fields) else None
            d = decide.get(k) if k else None
            if d and d[1] and 'oor:' not in row[ni]:
                row[ni] = (row[ni] + '; ' if row[ni] else '') + d[1]
                if d[0]:
                    row[ri] = d[0]
                changed += 1
            w.writerow(row)
        if not dry:
            with open(path, 'w', encoding='utf-8', newline='') as f:
                f.write(out.getvalue())
        return changed

    g = apply(os.path.join(AUDIT, 'branch_gaps.csv'), lambda r: (norm(r['func']), norm(r['block'])), 'reason')
    t = apply(os.path.join(AUDIT, 'branch_triage.csv'),
              lambda r: (norm(r['func']), norm(r['from'])) if r['from'] and r['from'] == r['to'] else None, 'reason')
    print('hero-ui rows: %d (%s); branch_gaps rows changed %d, branch_triage rows changed %d%s' % (
        len(rows), ', '.join('%s %d' % kv for kv in sorted(counts.items())), g, t, ' (dry)' if dry else ''))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))

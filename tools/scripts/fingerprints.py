"""Per-function fingerprints: homm3-decomp's C++ against our port (the verification block, layer 3).

For every original function a function of ours claims (re/audit/ports.csv, level `function`), both bodies are read:
homm3-decomp's (the function after its `VA(0x..., size)` marker, Reference/homm3-decomp-src/src/*.cpp) and ours (the
function at the port's file:line). Compared: the integer literals (a constant of the original missing from our
function is the bug class of 0x7803 vs 0x7809 and the campaign defaults 21/-1) and the branch counts (if, case, ?:,
&&, ||, loops). homm3-decomp has its own mistakes and uses named constants where we may use literals and back, so
this is a triage list, not a gate: the asm and the diff tests stay the judge.

Output: re/audit/fingerprints.csv (one row per function, the most suspicious first) and re/audit/fingerprints.md.
Usage: python -I tools/scripts/fingerprints.py [--decomp <homm3-decomp clone>]
"""
import argparse
import collections
import csv
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..')).replace('\\', '/')
sys.path.insert(0, HERE)
import callgraph_audit as ca  # noqa: E402  (strip_source, tiers)
import branch_coverage as bc  # noqa: E402

INT = re.compile(r'(?<![\w.])(0[xX][0-9a-fA-F]+|\d+)([uUlL]*)(?![\w.])')
BRANCH = re.compile(r'\b(if|case|for|while)\b|\?|&&|\|\|')
# Literals too common to mean anything on their own.
TRIVIAL = {0, 1, 2, 3, 4, 8, 16, 32, 0xff, 0xffff, 0xffffffff}


def body_at(code, pos):
    """The text between the first `{` at or after pos and its matching `}` (code already stripped)."""
    i = code.find('{', pos)
    if i < 0:
        return ''
    depth = 0
    for j in range(i, len(code)):
        c = code[j]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return code[i:j + 1]
    return code[i:]


def line_offsets(text):
    off = [0]
    for k, c in enumerate(text):
        if c == '\n':
            off.append(k + 1)
    return off


def ints(body):
    out = collections.Counter()
    for m in INT.finditer(body):
        v = int(m.group(1), 0) if m.group(1).lower().startswith('0x') else int(m.group(1))
        out[v & 0xffffffff] += 1
    # a negated literal: also count its 32-bit two's complement (-1 == 0xffffffff)
    for m in re.finditer(r'-\s*(0[xX][0-9a-fA-F]+|\d+)\b', body):
        v = int(m.group(1), 0) if m.group(1).lower().startswith('0x') else int(m.group(1))
        out[(-v) & 0xffffffff] += 1
    return out


def branches(body):
    return len(BRANCH.findall(body))


def decomp_bodies(decomp):
    va = re.compile(r'^VA\(0x([0-9a-fA-F]+)', re.M)
    out = {}
    src = decomp + '/src'
    for f in sorted(os.listdir(src)):
        if not f.endswith('.cpp'):
            continue
        text = open(os.path.join(src, f), encoding='utf-8', errors='replace').read()
        code, _ = ca.strip_source(text)
        lo = line_offsets(text)
        for m in va.finditer(text):
            a = int(m.group(1), 16)
            ln = text.count('\n', 0, m.start()) + 1
            out[a] = ('src/%s:%d' % (f, ln), body_at(code, m.end()))
    return out


def our_body(cache, fileline):
    path, _, line = fileline.rpartition(':')
    if path not in cache:
        p = ROOT + '/' + path
        if not os.path.exists(p):
            cache[path] = None
        else:
            text = open(p, encoding='utf-8', errors='replace').read()
            cache[path] = (ca.strip_source(text)[0], line_offsets(text))
    if not cache[path]:
        return ''
    code, lo = cache[path]
    k = int(line) - 1
    if k >= len(lo):
        return ''
    b, semi = code.find('{', lo[k]), code.find(';', lo[k])
    if b < 0 or 0 <= semi < b:
        return ''  # a declaration (the claim sits on a header line): no body here
    return body_at(code, lo[k])


def file_ints(cache, fileline):
    path = fileline.rpartition(':')[0]
    key = ('ints', path)
    if key not in cache:
        out = collections.Counter()
        for p in (path, path.rsplit('.', 1)[0] + '.h'):
            if os.path.exists(ROOT + '/' + p):
                out.update(ints(ca.strip_source(open(ROOT + '/' + p, encoding='utf-8', errors='replace').read())[0]))
        cache[key] = out
    return cache[key]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--decomp', default=None)
    a = ap.parse_args()
    decomp = a.decomp
    if not decomp:
        for cand in (ROOT + '/Reference/homm3-decomp-src', ROOT + '/../../../Reference/homm3-decomp-src'):
            if os.path.isdir(cand):
                decomp = cand
                break
    dec = decomp_bodies(decomp)
    cache, rows = {}, []
    for r in csv.DictReader(open(ROOT + '/re/audit/ports.csv', encoding='utf-8')):
        if r['level'] != 'function':
            continue
        g = int(r['original'], 16)
        if g not in dec:
            continue
        where, dbody = dec[g]
        obody = our_body(cache, r['file'])
        if not obody or not dbody:
            continue
        di, oi = ints(dbody), ints(obody)
        # image addresses (data references) are no constants of the logic
        missing = sorted(v for v in di if v not in oi and v not in TRIVIAL and not 0x400000 <= v < 0x700000)
        extra = sorted(v for v in oi if v not in di and v not in TRIVIAL and not 0x400000 <= v < 0x700000)
        fi = file_ints(cache, r['file'])
        nowhere = [v for v in missing if v not in fi]
        db, ob = branches(dbody), branches(obody)
        rows.append({'original': r['original'], 'name': r['original_name'],
                     'tier': bc.tier_of(r['original_name'], r['file']), 'our_function': r['our_function'],
                     'file': r['file'], 'decomp': where, 'decomp_branches': db, 'our_branches': ob,
                     'missing_consts': ' '.join(hex(v) if v > 9 else str(v) for v in missing),
                     'missing_in_file': ' '.join(hex(v) if v > 9 else str(v) for v in nowhere),
                     'extra_consts': ' '.join(hex(v) if v > 9 else str(v) for v in extra),
                     'score': len(nowhere) * 3 + len(missing) + max(0, db - ob) // 2})
    order = {'logic': 0, 'ui': 1, 'sound/video': 2, 'net/debug': 3}
    rows.sort(key=lambda x: (order[x['tier']], -x['score'], x['original']))
    fields = ['original', 'name', 'tier', 'score', 'decomp_branches', 'our_branches', 'missing_in_file',
              'missing_consts', 'extra_consts',
              'our_function', 'file', 'decomp']
    with open(ROOT + '/re/audit/fingerprints.csv', 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fields, lineterminator='\n', extrasaction='ignore')
        w.writeheader()
        w.writerows(rows)
    sus = [x for x in rows if x['score'] > 0]
    fewer = [x for x in rows if x['our_branches'] < x['decomp_branches']]
    with open(ROOT + '/re/audit/fingerprints.md', 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Fingerprints: homm3-decomp vs our ports\n\nGenerated by `tools/scripts/fingerprints.py`. A triage '
                'list, not a gate (see the script). Functions compared: %d; with a constant of the decompilation '
                'missing from ours or fewer branches: %d; fewer branches: %d.\n\n' % (len(rows), len(sus), len(fewer)))
        f.write('Score = 3 x constants missing from our whole file + 1 x missing from our function + half the missing '
                'branches (our port often splits a function into helpers). Read the function in the asm before changing '
                'anything: a missing constant is often a named constant, a table, or code inlined into a callee.\n\n')
        f.write('## Logic, the top 150\n\n| original | name | score | branches decomp / ours | constants missing in '
                'ours | our function |\n|---|---|---:|---|---|---|\n')
        for x in [x for x in rows if x['tier'] == 'logic' and x['score'] > 0][:150]:
            f.write('| %s | %s | %d | %d / %d | %s | %s |\n' % (x['original'], x['name'], x['score'],
                                                              x['decomp_branches'], x['our_branches'],
                                                              x['missing_in_file'][:80], x['file']))
    print('fingerprints: %d functions compared, %d with a score > 0 (%d logic)' %
          (len(rows), len(sus), sum(1 for x in sus if x['tier'] == 'logic')))
    return 0


if __name__ == '__main__':
    sys.exit(main())

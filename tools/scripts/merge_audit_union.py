"""Resolves merge conflicts in the hand-kept audit files by a union of both sides (run during a conflicted merge).

Usage: python -I tools/scripts/merge_audit_union.py
  re/audit/not_planned.csv, re/audit/branch_triage.csv: rows of both sides, deduplicated, sorted by the first column;
    a row of the merge base that either side deleted stays deleted (a ported function leaves not_planned).
  re/audit/branch_gaps.csv: by (func, block); a row with a reason other than `open` wins over an `open` one;
    a reason one side changed from the merge base wins over the unchanged one (ours first otherwise).
  re/coverage/hits.csv.gz: the union of reached blocks (ours' first test kept).
Generated files (ports, missing/marked calls, summary, baseline, branch_coverage.md) are taken from theirs; rerun
`callgraph_audit.py --check` and `branch_coverage.py report` afterwards.
"""
import csv
import gzip
import io
import subprocess

GENERATED = ['re/audit/ports.csv', 're/audit/missing_calls.csv', 're/audit/marked_calls.csv', 're/audit/covered_via.csv',
             're/audit/summary.md', 're/audit/baseline.csv', 're/audit/branch_coverage.md', 're/audit/parity_map.csv',
             're/audit/parity_rows.csv', 're/audit/parity_summary.md']


def side(stage, path):
    r = subprocess.run(['git', 'show', f':{stage}:{path}'], capture_output=True)
    return r.stdout if r.returncode == 0 else None


def conflicted():
    out = subprocess.run(['git', 'diff', '--name-only', '--diff-filter=U'], capture_output=True, text=True).stdout
    return set(out.split())


def rows(data):
    return list(csv.reader(io.StringIO(data.decode('utf-8'))))


def write_csv(path, header, body):
    with open(path, 'w', encoding='utf-8', newline='') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(header)
        w.writerows(body)


def union_rows(path):
    a, b = rows(side(2, path)), rows(side(3, path))
    base = side(1, path)
    base = {tuple(r) for r in rows(base)[1:] if r} if base else set()
    sa, sb = {tuple(r) for r in a[1:] if r}, {tuple(r) for r in b[1:] if r}
    removed = (base - sa) | (base - sb)  # a row either side deleted stays deleted
    seen, body = set(removed), []
    for r in a[1:] + b[1:]:
        if r and tuple(r) not in seen:
            seen.add(tuple(r))
            body.append(r)
    body.sort(key=lambda r: r[0])
    write_csv(path, a[0], body)


def union_gaps(path):
    a, b = rows(side(2, path)), rows(side(3, path))
    h = a[0]
    fi, bi, ri = h.index('func'), h.index('block'), h.index('reason')
    base = side(1, path)
    base = {(r[fi], r[bi]): r[ri] for r in rows(base)[1:] if r} if base else {}
    merged = {}
    for r in a[1:] + b[1:]:
        if not r:
            continue
        k = (r[fi], r[bi])
        # theirs wins over an `open` row and over a row ours left as the merge base had it (a reclassification)
        if k not in merged or (merged[k][ri] != r[ri] and merged[k][ri] in ('open', base.get(k))):
            merged[k] = r
    write_csv(path, h, sorted(merged.values(), key=lambda r: (r[fi], r[bi])))


def union_hits(path):
    seen = {}
    for stage in (2, 3):
        data = side(stage, path)
        if data:
            for r in rows(gzip.decompress(data))[1:]:
                if r and r[0] not in seen:
                    seen[r[0]] = r[1]
    text = 'block,test\n' + ''.join(f'{k},{v}\n' for k, v in sorted(seen.items(), key=lambda x: int(x[0], 16)))
    with gzip.open(path, 'wb') as f:
        f.write(text.encode('utf-8'))


u = conflicted()
for p in ['re/audit/not_planned.csv', 're/audit/branch_triage.csv']:
    if p in u:
        union_rows(p)
if 're/audit/branch_gaps.csv' in u:
    union_gaps('re/audit/branch_gaps.csv')
if 're/coverage/hits.csv.gz' in u:
    union_hits('re/coverage/hits.csv.gz')
gen = [p for p in GENERATED if p in u]
if gen:
    subprocess.run(['git', 'checkout', '--theirs', '--'] + gen, check=True)
print('resolved:', sorted(p for p in u if p.startswith('re/')))

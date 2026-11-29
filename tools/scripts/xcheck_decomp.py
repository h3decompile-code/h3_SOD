"""Cross-check helper: list homm3-decomp functions whose body changed between two upstream revisions.

Usage: python -I tools/scripts/xcheck_decomp.py OLD NEW file1 [file2 ...] [--out report.txt]

For every VA(0x...) function in the given src/<file>.cpp of the read-only clone Reference/homm3-decomp-src, the
body (signature + braces) is extracted at both revisions, comments are stripped and the text is tokenized.
Verdicts:
  same        - token streams identical (comment / whitespace changes only)
  rename      - same token structure; only identifiers differ (a consistent renaming)
  changed     - structure, literals or operators differ: read by hand
  new/gone    - the VA exists in one revision only
Each function is joined with re/audit/ports.csv (ported or not). The repository is only read (git show).
"""
import csv
import difflib
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# In a worktree the (git-ignored) clone lives in the main checkout.
DECOMP = os.path.join(ROOT.split(os.sep + '.claude' + os.sep)[0], 'Reference', 'homm3-decomp-src')

TOKEN = re.compile(r'0[xX][0-9a-fA-F]+[uUlL]*|\d+\.\d*(?:[eE][-+]?\d+)?[fF]?|\d+[uUlL]*|[A-Za-z_]\w*|'
                   r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|::|->|<<=|>>=|<<|>>|<=|>=|==|!=|&&|\|\||\+\+|--|[-+*/%&|^]=|\S')
KEYWORDS = set('''if else for while do switch case default break continue return goto sizeof static_cast
reinterpret_cast const_cast dynamic_cast const volatile unsigned signed int char short long float double void bool
struct class union enum new delete this true false NULL operator static inline virtual'''.split())


def git_show(rev, path):
    r = subprocess.run(['git', '-C', DECOMP, 'show', f'{rev}:{path}'], capture_output=True)
    if r.returncode:
        return ''
    return r.stdout.decode('utf-8', 'replace')


def strip_comments(s):
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if s.startswith('//', i):
            j = s.find('\n', i)
            i = n if j < 0 else j
        elif s.startswith('/*', i):
            j = s.find('*/', i + 2)
            out.append(' ')
            i = n if j < 0 else j + 2
        elif c in '"\'':
            j = i + 1
            while j < n and s[j] != c:
                j += 2 if s[j] == '\\' else 1
            out.append(s[i:j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1
    return ''.join(out)


MARK = re.compile(r'^[ \t]*(VA|VA_COMPGEN)\((0x[0-9A-Fa-f]+)', re.M)
META = re.compile(r'^[ \t]*[A-Z_]+\(.*\)[ \t]*$')


def functions(text):
    """Map GOG VA -> body text (comment-stripped), for VA(...) markers followed by a function definition."""
    s = strip_comments(text)
    res = {}
    for m in MARK.finditer(s):
        va = int(m.group(2), 16)
        if m.group(1) == 'VA_COMPGEN':
            continue
        # Skip the marker line and following metadata macro lines.
        pos = s.find('\n', m.end())
        while True:
            nl = s.find('\n', pos + 1)
            line = s[pos + 1:nl if nl >= 0 else len(s)]
            if META.match(line) or not line.strip():
                pos = nl
                if nl < 0:
                    break
                continue
            break
        start = pos + 1
        # First '{' or ';' at paren depth 0.
        i, depth = start, 0
        while i < len(s):
            c = s[i]
            if c == '(':
                depth += 1
            elif c == ')':
                depth -= 1
            elif depth == 0 and c in '{;':
                break
            i += 1
        if i >= len(s) or s[i] == ';':
            continue
        d, j = 0, i
        while j < len(s):
            if s[j] == '{':
                d += 1
            elif s[j] == '}':
                d -= 1
                if d == 0:
                    break
            j += 1
        res[va] = s[start:j + 1]
    return res


def tokens(body):
    return TOKEN.findall(body)


def rename_only(a, b):
    if len(a) != len(b):
        return False
    fwd, back = {}, {}
    for x, y in zip(a, b):
        if x == y:
            continue
        ix = re.fullmatch(r'[A-Za-z_]\w*', x) and x not in KEYWORDS
        iy = re.fullmatch(r'[A-Za-z_]\w*', y) and y not in KEYWORDS
        if not (ix and iy):
            return False
        if fwd.setdefault(x, y) != y or back.setdefault(y, x) != x:
            return False
    return True


def load_scores(rev):
    """GOG VA -> cur_fuzzy from config/match_baseline.tsv (its rva column is VA - 0x400000)."""
    res = {}
    for line in git_show(rev, 'config/match_baseline.tsv').splitlines():
        if line.startswith('#') or not line.strip():
            continue
        c = line.split('	')
        try:
            res[int(c[5], 16) + 0x400000] = float(c[2])
        except (ValueError, IndexError):
            pass
    return res


def load_ports():
    ported = {}
    with open(os.path.join(ROOT, 're', 'audit', 'ports.csv'), newline='', encoding='utf-8') as f:
        for r in csv.DictReader(f):
            try:
                ported.setdefault(int(r['original'], 16), []).append(r['our_function'] + ' @ ' + r['file'])
            except ValueError:
                pass
    return ported


def main():
    args = sys.argv[1:]
    out = None
    if '--out' in args:
        k = args.index('--out')
        out = args[k + 1]
        del args[k:k + 2]
    old, new, files = args[0], args[1], args[2:]
    ported = load_ports()
    sa, sb = load_scores(old), load_scores(new)
    lines, counts = [], {}
    for f in files:
        path = f'src/{f}.cpp'
        a, b = functions(git_show(old, path)), functions(git_show(new, path))
        for va in sorted(set(a) | set(b)):
            if va not in a:
                v = 'new'
            elif va not in b:
                v = 'gone'
            else:
                ta, tb = tokens(a[va]), tokens(b[va])
                v = 'same' if ta == tb else 'rename' if rename_only(ta, tb) else 'changed'
            counts[v] = counts.get(v, 0) + 1
            score = f'{sa.get(va, "-")} -> {sb.get(va, "-")}'
            if v == 'same' and sa.get(va) == sb.get(va):
                continue
            if v == 'same':
                v = 'score'
                counts['score'] = counts.get('score', 0) + 1
            body = b.get(va) or a.get(va)
            name = re.sub(r'\s+', ' ', body.split('{', 1)[0]).strip()[:150]
            port = '; '.join(ported.get(va, ['NOT PORTED']))
            lines.append(f'=== {f} 0x{va:08x} {v} [{score}]: {name}\n    port: {port}')
            if v == 'rename':
                ta, tb = tokens(a[va]), tokens(b[va])
                pairs = sorted({(x, y) for x, y in zip(ta, tb) if x != y})
                lines.append('    renames: ' + ', '.join(f'{x}->{y}' for x, y in pairs))
            elif v == 'changed':
                d = difflib.unified_diff([t for t in tokens(a[va])], [t for t in tokens(b[va])], lineterm='', n=4)
                lines.append('    token diff: ' + ' '.join(list(d)[2:400]))
    lines.append('counts: ' + ', '.join(f'{k}={v}' for k, v in sorted(counts.items())))
    text = '\n'.join(lines) + '\n'
    if out:
        with open(out, 'w', encoding='utf-8') as fh:
            fh.write(text)
    else:
        sys.stdout.write(text)


if __name__ == '__main__':
    main()

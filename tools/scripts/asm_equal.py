"""No-behaviour-change proof for a rename-only refactoring step (named constants, content enums): compile each
matching source file twice with the build's own command line - once from a reference copy of src/ (a commit before
the step) and once from the working tree - and compare `dumpbin /disasm` of the two objects.

Normalised before comparing: the anonymous-namespace hash (it depends on the path), local label numbers ($LNnn),
the raw-bytes / address columns, and a parameter type that became a content enum (`enum h3::content::X` / `W4X@content@`
-> int: the same int32). Dropped: the out-of-line COMDAT bodies of the id helpers (Raw, FromRaw, IsCreature, IsSpell)
and the section summary. Function blocks are sorted by their normalised header, so a changed signature does not move
its body. Anything else - a different immediate, a reordered condition, another register choice - is a DIFF.

Needs a configured build (build/Release/compile_commands.json) and VS 2019 (vcvars32). Only cl.exe runs (no ninja),
so it is safe next to a running build of the same tree.

Usage:
  git archive <commit> src tests | tar -x -C <refdir>   (tests/ only when proving test TUs)
  python -I tools/scripts/asm_equal.py --ref <refdir> --out <scratch dir> [--show N] <path substring>...
  e.g. ... h3/combat/ h3/ui/combat/
Prints SAME / DIFF / COMPILE-FAIL per file; exit 1 when any file is not SAME. --show N prints the first N diff lines.
"""
import argparse
import difflib
import json
import os
import re
import subprocess
import sys

VC = r'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars32.bat'
HELPERS = re.compile(r'\?\?\$(?:Raw|FromRaw)@|\?IsCreature@|\?IsSpell@')


def run(cmd, cwd, scratch):
    bat = os.path.join(scratch, '_run.cmd')
    with open(bat, 'w', encoding='ascii') as f:
        f.write('@echo off\r\ncall "%s" >nul 2>&1\r\ncd /d "%s"\r\n%s\r\n' % (VC, cwd, cmd))
    return subprocess.run(['cmd', '/c', bat], capture_output=True, text=True, errors='replace')


def normsig(line):
    line = re.sub(r'W4\w+@content@(?:h3@@|\d@)', 'H', line)
    return re.sub(r'enum h3::content::\w+', 'int', line)


def disasm(obj, txt, scratch):
    run('dumpbin /nologo /disasm "%s" > "%s"' % (obj, txt), scratch, scratch)
    keep = []
    for line in open(txt, encoding='mbcs', errors='replace').read().split('\n'):
        if 'Dump of file' in line:
            continue
        line = re.sub(r'A0x[0-9a-f]{8}', 'A0x', line)
        line = re.sub(r'\$LN\d+', '$LN', line)
        m = re.match(r'^\s+[0-9A-F]{8}: (?:[0-9A-F]{2} )+\s+(.*)$', line)
        keep.append(m.group(1).strip() if m else line.strip())
    blocks, cur, name = {}, [], ''
    for line in keep:
        if line.startswith('Summary'):
            break
        if re.match(r'^\?\S+ \(.*\):$', line):
            blocks[name] = cur
            name, cur = normsig(line), []
            continue
        cur.append(normsig(line))
    blocks[name] = cur
    out = []
    for k in sorted(blocks):
        if HELPERS.search(k):
            continue
        out.append(k)
        out.extend(blocks[k])
    return out


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.normpath(os.path.join(here, '..', '..')))
    ap.add_argument('--ref', required=True, help='a copy of src/ from the reference commit (its parent folder)')
    ap.add_argument('--out', required=True, help='scratch folder for objects and listings')
    ap.add_argument('--show', type=int, default=0)
    ap.add_argument('patterns', nargs='+')
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    ref = os.path.abspath(a.ref).replace('/', '\\')
    os.makedirs(a.out, exist_ok=True)
    scratch = os.path.abspath(a.out)
    cc = json.load(open(os.path.join(root, 'build', 'Release', 'compile_commands.json'), encoding='utf-8'))
    bad = 0
    for e in cc:
        f = e['file'].replace('\\', '/')
        top = '/src/' if '/src/' in f else '/tests/' if '/tests/' in f else None
        if top is None or not any(p.replace('\\', '/') in f for p in a.patterns):
            continue
        rel = f[f.index(top) + 1:]
        name = rel.replace('/', '_')
        res = []
        for tag in ('new', 'old'):
            obj = os.path.join(scratch, name + '.' + tag + '.obj')
            cmd = re.sub(r'/Fo\S+', lambda m: '/Fo"%s"' % obj, e['command'])
            cmd = re.sub(r'/Fd\S+', '', cmd)
            if tag == 'old':
                cmd = re.sub(re.escape(root.replace('/', '\\') + '\\src'), lambda m: ref + '\\src', cmd, flags=re.I)
                cmd = re.sub(r'(-I|/I)\.\.\\\.\.\\src', lambda m: m.group(1) + '"' + ref + '\\src"', cmd)
            r = run(cmd, e['directory'], scratch)
            if r.returncode != 0:
                print('COMPILE-FAIL %s %s\n%s' % (tag, rel, (r.stdout + r.stderr)[-1500:]))
                res = None
                break
            res.append(disasm(obj, os.path.join(scratch, name + '.' + tag + '.asm'), scratch))
        if res is None:
            bad += 1
            continue
        same = res[0] == res[1]
        bad += 0 if same else 1
        print(('SAME ' if same else 'DIFF ') + rel)
        if not same and a.show:
            d = list(difflib.unified_diff(res[1], res[0], 'old', 'new', lineterm='', n=4))
            print('\n'.join(d[:a.show]))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())

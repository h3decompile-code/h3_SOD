"""Format only the changed lines of C++ files with clang-format (docs/coding-style.md).

The ported code is not reformatted as a whole: a refactoring step formats the lines it changed and new files in full.
`git clang-format` is not installed here, so this does the same with `git diff -U0` and `clang-format --lines`.

Usage:
  python -I tools/scripts/format_changed.py [<base commit>] [--check]
The base defaults to HEAD (the working tree's uncommitted changes). New (untracked or added) files are formatted
whole. --check only reports the files that would change (exit 1), without writing.
"""
import os
import re
import subprocess
import sys

CLANG_FORMAT = r'C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Tools\Llvm\bin\clang-format.exe'
EXTS = ('.cpp', '.h', '.hpp', '.inc')


def git(root, *args):
    return subprocess.run(['git', '-C', root] + list(args), capture_output=True, text=True, encoding='utf-8',
                          check=True).stdout


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    check = '--check' in sys.argv
    base = args[0] if args else 'HEAD'
    root = git(os.getcwd(), 'rev-parse', '--show-toplevel').strip()
    ranges = {}
    cur = None
    for line in git(root, 'diff', '-U0', '--no-color', base, '--', 'src', 'tests').splitlines():
        if line.startswith('+++ '):
            cur = line[6:] if line.startswith('+++ b/') else None
            if cur and not cur.endswith(EXTS):
                cur = None
            continue
        m = re.match(r'@@ -\S+ \+(\d+)(?:,(\d+))? @@', line)
        if m and cur:
            start, count = int(m.group(1)), int(m.group(2) or '1')
            if count:
                ranges.setdefault(cur, []).append((start, start + count - 1))
    new = [f for f in git(root, 'ls-files', '--others', '--exclude-standard', 'src', 'tests').splitlines()
           if f.endswith(EXTS)]
    for f in new:
        ranges[f] = None
    changed = []
    for f, rs in sorted(ranges.items()):
        path = os.path.join(root, f)
        if not os.path.exists(path):
            continue
        cmd = [CLANG_FORMAT, '--style=file']
        if rs is not None:
            cmd += ['--lines=%d:%d' % r for r in rs]
        if check:
            out = subprocess.run(cmd + [path], capture_output=True).stdout
            if out != open(path, 'rb').read():
                changed.append(f)
        else:
            subprocess.run(cmd + ['-i', path], check=True)
            print('formatted %s (%s)' % (f, 'whole file' if rs is None else '%d ranges' % len(rs)))
    if check and changed:
        print('not formatted:\n  ' + '\n  '.join(changed))
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())

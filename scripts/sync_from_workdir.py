"""Copies finished work from the working project into this repository according to sync_map.csv.

One command per sync, run from the root of this repository on the branch to update:

  python -I scripts/sync_from_workdir.py --workdir <working project> [--rev <rev>] [--dry-run] [--allow-dirty] [--force]

The working project revision comes from scripts/sync_profile.txt of the checked-out branch (`rev=<branch or tag>`),
or from --rev. Files are taken from that commit (git ls-tree / git cat-file), never from the working folder, so
uncommitted work never leaves. Everything is checked before writing; on any error nothing is written (leak check):
  - denied folders of the working project (the game, references, the Ghidra database, decompiler dumps, settings);
  - game and build files by extension, binary files (NUL bytes), symbolic links, files over MAX_SIZE;
  - long runs of byte literals or hex digits (a sign of embedded game bytes);
  - paths to the user's machine (D:\\..., C:\\Users\\..., /d/..., also written with escaped backslashes);
  - e-mail addresses other than the project's public ones;
  - internal wording: references to the project's owner ("the user's maps", "(user, <date>)"), to working sessions
    and their branches (`claude/...`);
  - strings from a local deny-list outside git (.git/sync-deny.txt: one case-insensitive string per line, for
    private names and addresses that must never appear here and must not be written into a tracked file either);
  - files of this repository written by hand: the sync does not overwrite them (--force allows it).
Single known findings that are fine (test inputs, data of the game itself) are listed in scripts/sync_allow.txt.
.csv.gz files are checked on their decompressed text.
A file copied earlier that has disappeared from the source is deleted. The list of copied files is
scripts/synced_files.txt, the last synced revision is scripts/last_sync.txt. The script does not commit.
"""
import argparse, csv, gzip, re, subprocess, sys
from pathlib import Path

MAX_SIZE = 5 * 1024 * 1024
DENY_EXT = {'.exe', '.dll', '.lod', '.snd', '.vid', '.pac', '.h3m', '.h3c', '.mp3', '.wav', '.bik', '.smk', '.pcx',
            '.def', '.msk', '.fnt', '.gpr', '.gzf', '.pdb', '.obj', '.lib', '.exp', '.zip', '.7z', '.rar', '.gm1',
            '.gm2', '.gm3', '.gm4', '.gm5', '.gm6', '.gm7', '.gm8', '.cgm', '.tgm', '.png', '.bmp', '.jpg'}
GZ_TEXT = ('.csv.gz',)  # compressed text tables: published, checked decompressed
DENY_PREFIX = ('Original/', 'Reference/', 're/ghidra', 're/decomp/', 're/exports/functions', 're/exports/sample',
               '.claude/', '.mcp.json', 'CLAUDE.md', 'build/', 'out/', 'docs/handoff.md', 'docs/status.md')
# A path with a drive letter or in Git Bash form (/d/...) at the start of a word; only paths common to all machines pass.
DRIVE_PATH = re.compile(r'(?<![^\s"\'`(=\[<,;{])(?:[A-Za-z]:[\\/]|/[A-Za-z]/(?=[A-Za-z]))[^\s"\'`)\]>,;|*]*')
ALLOWED_PATHS = ('c:\\program files', 'c:/program files', 'c:\\windows', 'c:/windows',
                 # NWC source paths recorded in the game exes themselves (also in VC6 decorated names)
                 'c:\\hero3.prj', 'c:\\dev\\heroes 3 exp 2')
HOME_PATH = re.compile(r'(?i)[\\/](?:users|home|documents and settings)[\\/]+[^\\/\s"\'`]+|appdata[\\/]+(?:local|roaming)')
EMAIL = re.compile(r'(?<![\w.+-])(?!0x[0-9A-Fa-f]+@)[\w.+-]+@[\w-]+(?:\.[\w-]+)*\.[A-Za-z]{2,}')  # not 0x<addr>@<module>
ALLOWED_EMAILS = {'h3.decompile@gmail.com', 'h3decompile-code@github.com', 'noreply@anthropic.com',
                  'noreply@github.com'}
# Internal wording of the working project: references to its owner and to its working sessions and branches.
INTERNAL = re.compile(r"(?i)\bthe user(?:'s)?\b(?! interface)|\buser's\b|\((?:the )?user,\s*(?:\d{4}-|the |2)|\(user\)\s*$|\b(?:worktree|side|worker|decompilation|publishing|"
                      r"coordinator(?:'s)?) sessions?\b|\bcoordinator\b|\bclaude/[a-z0-9-]+|\.claude[\\/]")
BYTE_RUN = re.compile(r'(?:0x[0-9A-Fa-f]{2}\s*,\s*){256,}|(?<![0-9A-Fa-f])[0-9A-Fa-f]{1024,}')
CRLF_EXT = {'.cmd', '.bat'}

REPO = Path(__file__).resolve().parent.parent
MAP_CSV = REPO / 'scripts' / 'sync_map.csv'
PROFILE = REPO / 'scripts' / 'sync_profile.txt'
ALLOW = REPO / 'scripts' / 'sync_allow.txt'
SYNCED = REPO / 'scripts' / 'synced_files.txt'
LAST = REPO / 'scripts' / 'last_sync.txt'


def git(cwd, *args, data=None):
    r = subprocess.run(['git', '-C', str(cwd), *args], input=data, capture_output=True)
    if r.returncode:
        sys.exit(f'git {" ".join(args)}: {r.stderr.decode("utf-8", "replace").strip()}')
    return r.stdout


def glob_re(p):
    out, i = '', 0
    while i < len(p):
        if p.startswith('**/', i): out += '(?:.*/)?'; i += 3
        elif p.startswith('**', i): out += '.*'; i += 2
        elif p[i] == '*': out += '[^/]*'; i += 1
        elif p[i] == '?': out += '[^/]'; i += 1
        else: out += re.escape(p[i]); i += 1
    return re.compile(out + r'\Z')


def fixed_dir(p):
    """The fixed part of a pattern: folders up to the first one with a wildcard. Nesting below it is kept in dst."""
    fixed = []
    for s in p.split('/')[:-1]:
        if '*' in s or '?' in s: break
        fixed.append(s)
    return '/'.join(fixed)


def read_lines(path):
    if not path.exists(): return []
    return [l.strip() for l in path.read_text(encoding='utf-8').splitlines() if l.strip() and not l.lstrip().startswith('#')]


def load_map():
    rules, excludes = [], []
    for r in csv.DictReader(read_lines(MAP_CSV)):
        src, dst = r['src'].strip(), (r['dst'] or '').strip().strip('/')
        if src.startswith('!'): excludes.append(glob_re(src[1:]))
        else: rules.append((glob_re(src), fixed_dir(src), dst))
    return rules, excludes


def load_profile():
    prof = {}
    for l in read_lines(PROFILE):
        k, _, v = l.partition('=')
        prof[k.strip()] = v.strip()
    return prof


def normalize(path, data):
    """Content to write: .cmd/.bat with CRLF (cmd breaks on LF), everything else as stored in git."""
    if Path(path).suffix.lower() in CRLF_EXT:
        return data.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n')
    return data


def same(a, b):
    return a.replace(b'\r\n', b'\n') == b.replace(b'\r\n', b'\n')


def leaks(path, text, deny, allow):
    """Findings in one file: (line number, kind, text). Escaped backslashes (C strings) are read as single ones."""
    found = []
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.replace('\\\\', '\\')
        low = line.lower()
        for m in DRIVE_PATH.finditer(line):
            if not low[m.start():].startswith(ALLOWED_PATHS):
                found.append((n, 'path to the user\'s machine', m.group(0)))
        for m in HOME_PATH.finditer(line):
            found.append((n, 'home folder path', m.group(0)))
        for m in EMAIL.finditer(line):
            if m.group(0).lower() not in ALLOWED_EMAILS:
                found.append((n, 'e-mail address', m.group(0)))
        for m in INTERNAL.finditer(line):
            found.append((n, 'internal wording (owner, working sessions or branches)', m.group(0)))
        for s in deny:
            if s in low:
                found.append((n, 'string from the local deny-list', '(hidden)'))
        m = BYTE_RUN.search(raw)
        if m:
            found.append((n, 'long byte run (embedded binary data?)', m.group(0)[:40] + '...'))
    return [f'{path}:{n}: {kind}: {what}' for n, kind, what in found if (path, what) not in allow]


def main():
    for s in (sys.stdout, sys.stderr):
        if hasattr(s, 'reconfigure'): s.reconfigure(encoding='utf-8', errors='replace')
    ap = argparse.ArgumentParser(description='Copy finished work from the working project according to sync_map.csv')
    ap.add_argument('--workdir', required=True, help='root of the working project (a git repository)')
    ap.add_argument('--rev', help='revision of the working project (default: rev= in scripts/sync_profile.txt)')
    ap.add_argument('--dry-run', action='store_true', help='only check and show the changes')
    ap.add_argument('--allow-dirty', action='store_true', help='do not require a clean working tree in this repository')
    ap.add_argument('--force', action='store_true', help='overwrite files written here by hand')
    a = ap.parse_args()

    prof = load_profile()
    branch = git(REPO, 'rev-parse', '--abbrev-ref', 'HEAD').decode().strip()
    if prof.get('branch') and prof['branch'] != branch:
        sys.exit(f'scripts/sync_profile.txt is for branch {prof["branch"]}, but {branch} is checked out')
    want = a.rev or prof.get('rev')
    if not want: sys.exit('No revision: set rev= in scripts/sync_profile.txt or pass --rev')
    rev = git(a.workdir, 'rev-parse', '--verify', want + '^{commit}').decode().strip()
    if not a.dry_run and not a.allow_dirty and git(REPO, 'status', '--porcelain').strip():
        sys.exit('The repository has uncommitted changes: commit them or run with --allow-dirty')
    rules, excludes = load_map()
    deny_file = Path(git(REPO, 'rev-parse', '--absolute-git-dir').decode().strip()) / 'sync-deny.txt'
    deny = [l.lower() for l in read_lines(deny_file)]
    allow = set()
    for l in read_lines(ALLOW):
        p, _, w = l.partition('|')
        allow.add((p.strip(), w.strip()))

    # What is copied: mode type oid size\tpath
    plan, errors = {}, []
    for rec in git(a.workdir, 'ls-tree', '-r', '-z', '--long', rev).split(b'\0'):
        if not rec: continue
        meta, path = rec.split(b'\t', 1)
        mode, kind, oid, size = meta.split()
        path = path.decode('utf-8')
        if kind != b'blob' or any(x.match(path) for x in excludes): continue
        rule = next((r for r in rules if r[0].match(path)), None)
        if not rule: continue
        _, base, dst_dir = rule
        rel = path[len(base) + 1:] if base else path
        dst = (dst_dir + '/' + rel) if dst_dir else rel
        low = path.lower()
        if mode == b'120000': errors.append(f'{path}: symbolic link')
        elif (Path(low).suffix in DENY_EXT and not low.endswith(GZ_TEXT)) or path.startswith(DENY_PREFIX):
            errors.append(f'{path}: not allowed to be published')
        elif int(size) > MAX_SIZE: errors.append(f'{path}: larger than {MAX_SIZE >> 20} MB ({int(size)} bytes)')
        if dst in plan: errors.append(f'{path}: same dst {dst} as {plan[dst][0]}')
        plan[dst] = (path, oid)

    # Contents via a single git cat-file --batch: <oid> blob <size>\n<data>\n
    out = git(a.workdir, 'cat-file', '--batch', data=b''.join(o + b'\n' for _, o in plan.values())) if plan else b''
    pos, content = 0, {}
    for dst, (path, oid) in plan.items():
        eol = out.index(b'\n', pos)
        size = int(out[pos:eol].split()[2])
        data = out[eol + 1:eol + 1 + size]
        pos = eol + 2 + size
        text = data
        if path.lower().endswith(GZ_TEXT):
            try: text = gzip.decompress(data)
            except OSError: errors.append(f'{path}: not a gzip file'); continue
        if b'\0' in text:
            if (path, 'binary file') not in allow: errors.append(f'{path}: binary file')
        else: errors += leaks(path, text.decode('utf-8', 'replace'), deny, allow)
        content[dst] = data if path.lower().endswith(GZ_TEXT) else normalize(dst, data)

    old = set(SYNCED.read_text(encoding='utf-8').split()) if SYNCED.exists() else set()
    added, changed = [], []
    for dst, data in sorted(content.items()):
        f = REPO / dst
        if not f.exists(): added.append(dst)
        elif not same(f.read_bytes(), data):
            if dst not in old and not a.force: errors.append(f'{dst}: file written here by hand, the sync would overwrite it (--force)')
            changed.append(dst)
    removed = sorted(d for d in old - set(content) if (REPO / d).exists())

    if errors:
        print(f'Sync stopped, nothing written. Errors: {len(errors)}')
        for e in errors: print('  ' + e)
        sys.exit(1)

    print(f'Branch {branch}, working project {want} = {rev}')
    print(f'Files in the map: {len(content)}; new {len(added)}, changed {len(changed)}, to delete {len(removed)}')
    for t, lst in (('+', added), ('~', changed), ('-', removed)):
        for d in lst: print(f'  {t} {d}')
    if a.dry_run: return
    if not (added or changed or removed) and LAST.exists() and LAST.read_text(encoding='utf-8').split()[:1] == [rev]:
        print('No changes.')
        return

    for dst in added + changed:
        f = REPO / dst
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_bytes(content[dst])
    for dst in removed:
        f = REPO / dst
        f.unlink()
        for d in f.parents:  # folders that became empty
            if d == REPO or any(d.iterdir()): break
            d.rmdir()
    SYNCED.write_text(''.join(d + '\n' for d in sorted(content)), encoding='utf-8', newline='\n')
    LAST.write_text(f'{rev} {want}\n', encoding='utf-8', newline='\n')
    print(f'Done. Review git diff and commit: "Sync from workdir {want} {rev[:8]}"')


if __name__ == '__main__':
    main()

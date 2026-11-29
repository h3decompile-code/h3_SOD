"""Out-of-range (oor) site finder: the candidate list behind re/audit/quirks.csv.

The port keeps the original's behaviour for values outside the exe's tables (hacked maps and saves): reads past a table
return the exe's bytes there, records laid over by an index past an array are read as the original reads them, and
where the original reads heap memory no game state decides or faults, ours refuses. That knowledge is spread over
helpers (`combat::OorRead`, `game::CreatureRowAt` / `CreatureRowI32` / `CreatureInfoAt`, `ExtendSpecialtiesPastTable`,
`town::kOriginalFaults`, `world.Crash`) and many per-function refusals. This script finds the candidate sites so the
catalogue (re/audit/quirks.csv, phase 3 of docs/architecture-plan.md) can be rechecked after changes.

A site is one source line of src/ of one of these kinds:
  helper   a call of a known oor helper (reads the exe's bytes past a table, or models a read's outcome)
  model    the definition of such a helper (where the read is modelled: the core of the compat layer)
  fault    a crash marker: `Crash(`, `originalFaults = ...`, `kOriginalFaults`
  guard    a range check (`x < 0 || x >= N`, `size_t(x) >= v.size()`, `>= map::kPlayerCount`, ...) whose branch
           refuses (Refuse / kNotReproduced / nullopt / return false|-1 within the next two lines)
  refusal  a refusal whose comment window (the line and the 6 lines before) speaks of out-of-range values ("past the
           table", "outside 0..", "unchecked", "overlaid", "the heap", "unknown memory", "faults", "hacked", ...)
  note     a comment line with a strong oor phrase ("past the table", "outside the table", "laid over", "overlaid")
           and no code site within 6 lines (documented reads whose port is plain table access, e.g. a wrapped index)

Each site gets: the enclosing function (our name, from a light C++ scan), the original it ports (re/audit/ports.csv,
else the nearest `GOG 0x..` / `0x4.....` in the comments above), the table and index (from the guard / helper and the
comment window), the original's behaviour and ours as keyword classes, the proposed rule for the extended storage
(section 3.4 of the plan), and the diff tests that name the function (tests/difftest, TEST(...) blocks).

Classes:
  original: static (reads the exe's static bytes) | adjacent (the next fields / records of the same table: static
            bytes for an exe table, other game state for a game-object array) | overlaid (reads records laid over:
            other game state) | heap (memory no game state decides) | faults (the original crashes) | constant (a
            fixed result, e.g. a NULL / -1 / 0 return) | ? ; several joined with '+'
  ours:     emulates | refuses | crash-marker | emulates+refuses (static bytes read, unknown memory refused)
  rule:     static-exe-byte | constant | defined-value | refuse-past-limit | refuse | review
            (see re/notes/compat-catalogue.md, section 2)

Usage:
  python -I tools/scripts/oor_sites.py [--root <repo>] [--out <csv>] [--check]
Output: re/audit/quirks.csv, regenerated; rows marked `reviewed` keep their curated columns. --check compares the
keys with re/audit/quirks.csv and lists sites that are new (not catalogued) or gone (catalogued, no longer found);
exit 1 if any.
"""
import argparse
import csv
import os
import re
import sys
from collections import defaultdict

HELPERS = [
    # name regex, table, original behaviour class, what it models
    (r"\bCreatureRowAt\s*\(", "creatures", "static+heap", "akCreatureTypeTraits row past the table from the exe file"),
    (r"\bCreatureRowI32\s*\(", "creatures", "static+heap", "akCreatureTypeTraits int32 past the table from the exe"),
    (r"\bCreatureInfoAt\s*\(", "creatures", "static+heap", "akCreatureTypeTraits row (with strings) past the table"),
    (r"\bCreatureStatsAt\s*\(", "creatures", "static+heap", "combat stats of a type past the table"),
    (r"\bCreatureLevelAt\s*\(", "creatures", "static+heap", "akCreatureTypeTraits.level past the table"),
    (r"\bExtendSpecialtiesPastTable\s*\(", "heroSpecialties", "static+overlaid",
     "specialty rows past the table: exe bytes then the hero table laid over"),
    (r"\bOorRead\b", "townSiege/heroSprites", "static+heap+faults", "a pointer read's outcome (Runs/Unknown/Faults)"),
    (r"\bGogAddress\s*\(", "pointers", "static+heap+faults", "classifies a read pointer: image / heap / unmapped"),
    (r"\bHeroSpriteRead\s*\(", "heroClass sprites", "static+heap+faults", "battle hero sprite name past the table"),
    (r"\b\w*PastTable\w*\s*[\(\[]", "?", "static", "a table read past its end"),
    (r"\bblacksmithPastTable\b", "blacksmith", "static", "blacksmith artifact past the table"),
    (r"\bPastTableVideo\b", "videos", "static", "video table past its end"),
    (r"\bSpell(Word|CostAt|EffectAt|AiValueAt)\s*\(", "spells", "static+adjacent+heap",
     "pH3Spell[spell] word at an offset: the next fields/records or the exe data around the table"),
    (r"\bMasteryAt\s*\(", "mastery windows", "static", "a [mastery + 128] window of an exe table"),
    (r"\[\s*[\w.>\-()]+\s*\+\s*128\s*\]", "level/mastery/type windows", "static",
     "a 256-entry [x + 128] window of an exe table (signed-char index)"),
    (r"\b(hitPointsBefore|experienceBefore)\b", "records before a table", "static", "rows before a table"),
    (r"\bKeymasterByte(Ptr)?\s*\(", "keymaster colours", "overlaid+heap",
     "game+0x4e364 + colour: the next fields of the game object"),
    (r"\bDeathCreatureAt\s*\(", "g_deathCreature", "static+heap", "g_deathCreature[type] past its 145 entries"),
    (r"\bRouteArrayPtr\s*\(", "route array", "heap", "the route array past its end"),
    (r"\bPlayer(Hero|Town)At\s*\(|\b(Hero|Town)SlotInRecord\s*\(|\bPlayer(Heroes|Towns)Readable\s*\(", "player lists",
     "adjacent+heap", "playerData heroes[k] / townIds[k] past the count: the record's next fields, refused at +0x8c"),
    (r"\bExe(Byte|I32|U32|U16|I16|U8|Dword|Word|Read)\w*\s*\(", "exe image", "static", "a read of the exe image"),
]
FAULT_RE = re.compile(r"\bCrash\s*\(|\boriginalFaults\b|\bkOriginalFaults\b|\bOriginalFault\w*")
REFUSE_RE = re.compile(r"\bRefuse\w*\s*\(|\bkNotReproduced\b|return\s+std::nullopt|return\s+nullopt|\brefused\b")
GUARD_RE = re.compile(
    r"(<\s*0\s*\|\||>=\s*\w[\w:.>\-()]*(size\(\)|Count|Size|kMax\w*|\b\d{1,4}\b)|"
    r"size_t\([^)]*\)\s*>=|>\s*\d{2,4}\b|>=\s*map::k\w+|>=\s*k\w+Count)")
REFUSE_RET_RE = re.compile(r"\bRefuse\w*\s*\(|\bkNotReproduced\b|std::nullopt|return\s+-1\b|return\s+false\b|"
                           r"return\s+nullptr\b|Crash\s*\(")
OOR_WORDS = re.compile(
    r"past the table|past the end|past its end|outside the table|outside \-?\d+\.\.\d+|outside 0\.\.|out[- ]of[- ]range|"
    r"unchecked|overlaid|laid over|lies over|the heap|heap memory|unknown memory|faults?\b|hacked|a type past|"
    r"beyond the table|before the table|negative index|reads the exe|exe's bytes|exe's data|exe's row", re.I)
NOTE_WORDS = re.compile(r"past the table|outside the table|laid over|overlaid|past the end of the table", re.I)
ADDR_RE = re.compile(r"(?:(GOG|ENG|RUS)\s+)?0x(00)?([45][0-9a-fA-F]{5})\b")
NAME_ADDR_RE = re.compile(r"([A-Za-z_][\w:~]*)\s+(?:(GOG|ENG|RUS)\s+)?0x(00)?([45][0-9a-fA-F]{5})\b")

TABLE_WORDS = [  # most specific first
    ("heroSpecialties", r"specialt"),
    ("spells", r"spell"),
    ("artifacts", r"artifact|\bart\b"),
    ("townTypes", r"townType|kTownTypeCount|[Tt]own\w*\.type|\bt\.type|dwellingType|nativeTerrain"),
    ("heroClasses", r"heroClass"),
    ("secondarySkills", r"secSkill|skill"),
    ("players", r"player|owner|kPlayerCount|colou?r"),
    ("heroes", r"\bhero(es)?\b|kHeroCount|heroId|\.heroes|h\.id"),
    ("towns", r"\btown|kTownCount|castle"),
    ("buildings", r"building"),
    ("terrain", r"terrain"),
    ("resources", r"resource"),
    ("creatures", r"creature|akCreatureTypeTraits|\bcr\b|\.creatures|monster|\btype\b"),
    ("map cells", r"\bcell|\bhex\b|mapSize|\bx\b.*\by\b"),
    ("objects", r"object"),
    ("text tables", r"\btext|string|name"),
    ("sprites/frames", r"frame|sprite|\.def\b|portrait|icon"),
]
INDEX_RE = re.compile(r"(?:size_t\(|\b)([A-Za-z_][\w.\->\[\]]*?)\)?\s*(?:<\s*0\s*\|\||>=)")
# tables that live in the game object / heap (an index past them reads other game state, not exe bytes)
GAME_STATE = {'players', 'heroes', 'towns', 'keymaster colours', 'route array', 'objects'}
LIMIT_OF = {
    "players": "Limits::players", "heroes": "Limits::heroes", "towns": "Limits::towns", "townTypes": "Limits::townTypes",
    "creatures": "Limits::creatureTypes", "spells": "Limits::spells", "artifacts": "Limits::artifacts",
    "heroSpecialties": "Limits::heroes", "secondarySkills": "Limits::secondarySkills",
    "heroClasses": "Limits::heroClasses",
}

FUNC_START = re.compile(r"^(?!\s)(?!#)(?!//)(?!namespace\b)(?!struct\b)(?!class\b)(?!enum\b)(?!typedef\b)(?!using\b)"
                        r"(?!static_assert)(?!template\b\s*$)[^;=]*?([A-Za-z_~][\w:~<>]*)\s*\(")


def strip_code(line):
    """The line without string/char literals and // comments (for brace counting and code matching)."""
    out, i, n = [], 0, len(line)
    while i < n:
        c = line[i]
        if c == '/' and i + 1 < n and line[i + 1] == '/':
            break
        if c in '"\'':
            q = c
            i += 1
            while i < n and line[i] != q:
                i += 2 if line[i] == '\\' else 1
            i += 1
            out.append(q + q)
            continue
        out.append(c)
        i += 1
    return ''.join(out)


def comment_of(line):
    code = strip_code(line)
    idx = line.find('//', len(code) - 2 if len(code) >= 2 else 0)
    return line[idx + 2:].strip() if idx >= 0 else ''


def scan_functions(lines):
    """Per line: (function name, start line) of the enclosing function (outermost; a member function defined in a
    struct body counts), or ('', 0). Namespace and type bodies are transparent."""
    owner = [('', 0)] * len(lines)
    stack = []  # per open brace: 'ns' | 'type' | 'func' | 'block'
    cur, pending, pending_line, pending_kind = ('', 0), None, 0, None
    for i, raw in enumerate(lines):
        code = strip_code(raw)
        in_func = 'func' in stack
        if not in_func:
            s = code.strip()
            if re.match(r'^(namespace\b|extern\s+"")', s):
                pending, pending_kind = None, 'ns'
            elif re.match(r'^(template\s*<.*>\s*)?(struct|class|union)\s+\w+[^;(]*$', s) or \
                    re.match(r'^(template\s*<.*>\s*)?(struct|class|union)\s+\w+[^;(]*\{', s):
                pending, pending_kind = None, 'type'
            else:
                m = FUNC_START.match(code.lstrip()) if (not stack or stack[-1] in ('ns', 'type')) else None
                if m and not s.endswith(';') and not re.match(r'^(if|for|while|switch|return|else)\b', s):
                    pending, pending_line, pending_kind = m.group(1), i + 1, 'func'
                elif s.endswith(';'):
                    pending, pending_kind = None, None
        if pending_kind == 'func' and pending and not in_func:
            owner[i] = (pending, pending_line)
        else:
            owner[i] = cur if in_func else ('', 0)
        for ch in code:
            if ch == '{':
                if 'func' not in stack and pending_kind:
                    kind = pending_kind
                    if kind == 'func':
                        cur = (pending, pending_line)
                    stack.append(kind)
                    pending, pending_kind = None, None
                else:
                    stack.append('block' if 'func' in stack else 'type')
            elif ch == '}':
                if stack:
                    k = stack.pop()
                    if k == 'func':
                        cur = ('', 0)
        if 'func' in stack:
            owner[i] = cur
    return owner


def short_name(fn):
    return fn.split('::')[-1].split('<')[0]


def load_ports(root):
    ports = defaultdict(list)  # (file, short name) -> [(gog, name)]
    by_line = {}
    path = os.path.join(root, 're', 'audit', 'ports.csv')
    if not os.path.exists(path):
        return ports, by_line
    with open(path, encoding='utf-8', newline='') as f:
        for r in csv.DictReader(f):
            if r['level'] != 'function':
                continue
            file, _, line = r['file'].rpartition(':')
            og = (r['original'], r['original_name'])
            ports[(file, short_name(r['our_function']))].append(og)
            ports[(stem_of(file), short_name(r['our_function']))].append(og)
            by_line[(file, int(line or 0))] = og
    return ports, by_line


def stem_of(rel):
    """src/h3/adv/object_visit_monsters.cpp -> src/h3/adv/object_visit (a module: header + its .cpp files)."""
    d, f = os.path.split(rel)
    f = os.path.splitext(f)[0]
    return d + '/' + f


def load_decl_addrs(root):
    """(module dir, short name) -> (address, original name) from the comment block above a declaration/definition."""
    out = {}
    for dp, _, fns in os.walk(os.path.join(root, 'src')):
        for fn in fns:
            if not fn.endswith(('.h', '.cpp')):
                continue
            rel_dir = os.path.relpath(dp, root).replace('\\', '/')
            lines = open(os.path.join(dp, fn), encoding='utf-8', errors='replace').read().split('\n')
            for i, l in enumerate(lines):
                code = strip_code(l).strip()
                m = FUNC_START.match(code) if code and not code.startswith(('return', 'if', 'for')) else None
                if not m:
                    continue
                j, block = i - 1, []
                while j >= 0 and lines[j].strip().startswith('//') and i - j <= 14:
                    block.insert(0, lines[j].strip()[2:])
                    j -= 1
                mm = NAME_ADDR_RE.search(' '.join(block) + ' ' + l)
                if mm:
                    out.setdefault((rel_dir, short_name(m.group(1))), ('0x00' + mm.group(4).lower(), mm.group(1)))
    return out


def load_tests(root):
    """TEST blocks: (test names, text, file). File-level helpers before the first test credit every test of the
    file. Also: header stem -> test names of the files including it."""
    blocks = []
    includes = defaultdict(list)
    tdir = os.path.join(root, 'tests', 'difftest')
    for fn in sorted(os.listdir(tdir)):
        if not fn.endswith(('.cpp', '.h', '.inc')):
            continue
        text = open(os.path.join(tdir, fn), encoding='utf-8', errors='replace').read()
        parts = re.split(r'^TEST\((\w+)\)', text, flags=re.M)
        names = parts[1::2]
        bodies = parts[2::2]
        head = parts[0]
        for n, b in zip(names, bodies):
            blocks.append((n, b))
        if names and head:
            blocks.append(('|'.join(names), head))
        for inc in re.findall(r'#include\s+"([^"]+)\.h"', text):
            for n in names:
                if n not in includes[inc]:
                    includes[inc].append(n)
    return blocks, includes


def tests_for(blocks, cache, ident):
    if not ident:
        return ''
    if ident in cache:
        return cache[ident]
    rx = re.compile(r'\b' + re.escape(ident) + r'\b')
    found = []
    for n, b in blocks:
        if rx.search(b):
            for t in n.split('|'):
                if t not in found:
                    found.append(t)
    cache[ident] = ';'.join(found[:6]) + (';...' if len(found) > 6 else '')
    return cache[ident]


def classify_original(text, helper_cls):
    t = text.lower()
    cls = []
    if helper_cls:
        cls.extend(helper_cls.split('+'))
    if re.search(r"exe's (bytes|data|row|file)|static|image's bytes|\.rdata|\.data\b|constant data|rowat|reads the exe|"
                 r"past the table|past its end|the file's bytes", t):
        cls.append('static')
    if re.search(r'overlaid|laid over|lies over|over the (hero|game|player|town)|neighbou?ring record', t):
        cls.append('overlaid')
    if re.search(r'the heap|heap memory|unknown memory|whatever the heap|garbage', t):
        cls.append('heap')
    if re.search(r'\bfaults?\b|\bcrash|access violation|divide by|idiv', t):
        cls.append('faults')
    if re.search(r'next fields?|record on\b|records? (before|after)|words before|next records?|fields after|'
                 r'the next (word|byte|entry|entries)|neighbou?ring', t):
        cls.append('adjacent')
    if not cls and re.search(r'outside the table|past our table|past the \d+ entries|outside -?\d+\.\.\d+', t):
        cls.append('static')
    if re.search(r'returns? (null|-1|0|false)|\bnull\b|getplayer: null', t) and not cls:
        cls.append('constant')
    seen = []
    for c in ['static', 'adjacent', 'overlaid', 'heap', 'faults', 'constant']:
        if c in cls:
            seen.append(c)
    return '+'.join(seen) or '?'


def classify_ours(kind, code_window):
    refuses = bool(REFUSE_RE.search(code_window))
    if kind == 'fault':
        return 'crash-marker'
    if kind in ('helper', 'model'):
        return 'emulates+refuses' if refuses else 'emulates'
    if kind in ('guard', 'refusal'):
        return 'refuses'
    return 'emulates'


def propose_rule(orig, table):
    """The rule for the extended storage (plan 3.4), from the original's class."""
    parts = orig.split('+')
    if 'faults' in parts and len(parts) == 1:
        return 'refuse'
    if parts == ['heap'] or parts == ['heap', 'faults'] or parts == ['faults', 'heap']:
        return 'refuse'
    if 'adjacent' in parts and table in GAME_STATE:
        parts = parts + ['overlaid']
    if 'adjacent' in parts and 'overlaid' not in parts:
        return 'static-exe-byte'
    if 'overlaid' in parts:
        return 'defined-value' if table not in LIMIT_OF else 'refuse-past-limit'
    if 'static' in parts:
        return 'static-exe-byte'
    if 'constant' in parts:
        return 'constant'
    return 'review'


def table_of(code, text):
    for name, rx in TABLE_WORDS:
        if re.search(rx, code, re.I):
            return name
    for name, rx in TABLE_WORDS:
        if re.search(rx, text, re.I):
            return name
    return '?'


def index_of(code):
    m = INDEX_RE.search(code)
    if m:
        return m.group(1)
    m = re.search(r'(?:CreatureRow\w*|CreatureInfoAt|CreatureStatsAt|CreatureLevelAt)\s*\([^,]*,\s*([^,)]+)', code)
    return m.group(1).strip() if m else ''


def scan(root):
    ports, by_line = load_ports(root)
    decls = load_decl_addrs(root)
    blocks, includes = load_tests(root)
    tcache = {}
    rows = []
    src = os.path.join(root, 'src')
    for dp, _, fns in os.walk(src):
        for fn in sorted(fns):
            if not fn.endswith(('.cpp', '.h', '.inc')):
                continue
            path = os.path.join(dp, fn)
            rel = os.path.relpath(path, root).replace('\\', '/')
            lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
            owner = scan_functions(lines)
            codes = [strip_code(l) for l in lines]
            comments = [comment_of(l) for l in lines]
            site_lines = set()

            def window(i, before=6, after=0):
                lo, hi = max(0, i - before), min(len(lines), i + after + 1)
                return ' '.join(comments[lo:hi]) + ' ' + ' '.join(codes[lo:hi])

            def emit(i, kind, helper=None):
                fname, fline = owner[i]
                if not fname:
                    # a comment above a declaration (headers): the declared function
                    for j in range(i + 1, min(len(lines), i + 10)):
                        c2 = codes[j].strip()
                        if not c2:
                            continue
                        m = FUNC_START.match(c2)
                        if m:
                            fname, fline = m.group(1), j + 1
                        break
                text = window(i)
                code = codes[i].strip()
                hcls = helper[2] if helper else ''
                orig_cls = classify_original(text, hcls)
                if kind == 'fault':
                    orig_cls = 'faults' if 'faults' not in orig_cls else orig_cls
                table = helper[1] if helper and helper[1] != '?' else table_of(code, text)
                if table in GAME_STATE and not helper and 'static' in orig_cls.split('+'):
                    # an index past a game-object array reads the records laid over it, not exe bytes
                    orig_cls = '+'.join(['overlaid' if c == 'static' else c for c in orig_cls.split('+')
                                         if c != 'adjacent'])
                # the original function: ports.csv by definition line, by name, else an address in the comments
                sn = short_name(fname)
                og = by_line.get((rel, fline)) or (ports.get((rel, sn)) or ports.get((stem_of(rel), sn)) or
                                                   [None])[0] or decls.get((os.path.dirname(rel), sn))
                if not og:
                    hdr = ' '.join(comments[max(0, fline - 12):fline + 1]) if fline else ''
                    m = NAME_ADDR_RE.search(hdr) or NAME_ADDR_RE.search(text)
                    if m:
                        og = ('0x00' + m.group(4).lower(), m.group(1))
                    else:
                        m = ADDR_RE.search(hdr + ' ' + text)
                        og = ('0x00' + m.group(3).lower(), '') if m else ('', '')
                code_win = ' '.join(codes[i:min(len(lines), i + 3)])
                ours = classify_ours(kind, code_win)
                rule = propose_rule(orig_cls, table)
                # the tests: TEST blocks naming our function, else the original's name, else the tests of the
                # difftest files that include the module's header
                tests, tests_by = (tests_for(blocks, tcache, sn) if fname else ''), 'function'
                if not tests and og[1]:
                    tests, tests_by = tests_for(blocks, tcache, short_name(og[1])), 'original'
                if not tests:
                    inc = includes.get(stem_of(rel)[len('src/'):]) or includes.get(
                        stem_of(rel)[len('src/'):].split('/', 1)[-1])
                    if inc:
                        tests = ';'.join(inc[:6]) + (';...' if len(inc) > 6 else '')
                        tests_by = 'include'
                if not tests:
                    tests_by = ''
                why = re.sub(r'\s+', ' ', ' '.join(comments[max(0, i - 3):i + 1])).strip()[:240]
                anchor = code if code else comments[i]
                key = f"{rel}|{sn}|{kind}|{re.sub(r'[^A-Za-z0-9]+', '', anchor)[:60]}"
                rows.append({
                    'key': key, 'file': rel, 'line': i + 1, 'function': fname, 'kind': kind,
                    'original': og[0], 'original_name': og[1], 'table': table, 'index': index_of(code),
                    'original_does': orig_cls, 'ours_does': ours, 'tests': tests, 'tests_by': tests_by, 'rule': rule,
                    'limit': LIMIT_OF.get(table, ''), 'code': code[:160], 'comment': why,
                })
                site_lines.add(i)

            for i, code in enumerate(codes):
                h = next((h for h in HELPERS if re.search(h[0], code)), None)
                # a helper's own definition is a `model` site (the place the read is modelled); its declaration is not
                is_def = h and (re.match(r'^\s*(inline\s+)?(std::optional<[^>]+>|const\s+\w+\*|bool|u?int\w*|'
                                         r'OorRead|HeroSpriteName|\w+\*)\s+(\w+::)?\w+\s*\(', lines[i])
                                or re.match(r'^\s*enum\s+class\s+OorRead', code))
                if h and is_def:
                    end = re.search(r'[;{]', ''.join(codes[i:i + 6]))  # a definition opens a body first
                    if end and end.group(0) == '{':
                        emit(i, 'model', h)
                    continue
                if h:
                    emit(i, 'helper', h)
                    continue
                if FAULT_RE.search(code) and not code.strip().startswith('constexpr'):
                    emit(i, 'fault')
                    continue
                nxt = ' '.join(codes[i:min(len(codes), i + 3)])
                if GUARD_RE.search(code) and re.search(r'\bif\s*\(|\?', code) and REFUSE_RET_RE.search(nxt) \
                        and OOR_WORDS.search(window(i, 4, 2)):
                    emit(i, 'guard')
                    continue
                if REFUSE_RE.search(code) and 'refused' not in code.replace('Refuse', '') \
                        and not code.strip().startswith('constexpr'):
                    # a refusal passing on a callee's (if (!r) return Refuse(""), r < 0 ? kNotReproduced, s.bad)
                    # counts only when the comment right above names the out-of-range value itself
                    propagate = re.search(r'if\s*\(\s*(!\s*[\w.]+|[\w.]+\s*<=?\s*0|[\w.]+\.bad)\s*\)|'
                                          r'^\s*(return\s+)?[\w.]+\s*<=?\s*0\s*\?|\.bad\s*\?|^\s*default:|'
                                          r'^\s*return\s+(std::)?nullopt;|^\s*(return\s+)?(map::)?kNotReproduced;', code)
                    near = ' '.join(comments[max(0, i - 2):i + 1])
                    if (OOR_WORDS.search(near) if propagate else OOR_WORDS.search(window(i))):
                        emit(i, 'refusal')
            for i, c in enumerate(comments):
                if c and NOTE_WORDS.search(c) and not any(abs(i - s) <= 6 for s in site_lines):
                    emit(i, 'note')
                    site_lines.add(i)
    rows.sort(key=lambda r: (r['file'], r['line']))
    seen = defaultdict(int)
    for r in rows:  # the same anchor twice in one function: number them in file order
        seen[r['key']] += 1
        if seen[r['key']] > 1:
            r['key'] += f"#{seen[r['key']]}"
        r['module'] = module_of(r['file'])
    return rows


def module_of(rel):
    p = rel.split('/')
    if p[1] == 'app':
        return 'app'
    return '/'.join(p[2:4]) if p[2] == 'ui' else p[2]


FIELDS = ['key', 'module', 'file', 'line', 'function', 'kind', 'original', 'original_name', 'table', 'index',
          'original_does', 'ours_does', 'tests', 'tests_by', 'rule', 'limit', 'status', 'note', 'code', 'comment']
# columns a review owns: kept for a `reviewed` row when the catalogue is regenerated
CURATED = ['original', 'original_name', 'table', 'index', 'original_does', 'ours_does', 'tests', 'rule', 'limit',
           'note']


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.join(os.path.dirname(__file__), '..', '..'))
    ap.add_argument('--out', default=None, help='default: re/audit/quirks.csv')
    ap.add_argument('--check', action='store_true', help='list new / gone sites against the catalogue, write nothing')
    a = ap.parse_args()
    root = os.path.abspath(a.root)
    rows = scan(root)
    qpath = a.out or os.path.join(root, 're', 'audit', 'quirks.csv')
    old = {}
    if os.path.exists(qpath):
        with open(qpath, encoding='utf-8', newline='') as f:
            old = {r['key']: r for r in csv.DictReader(f)}
    if a.check:
        now = {r['key'] for r in rows}
        new, gone = sorted(now - set(old)), sorted(set(old) - now)
        for k in new:
            print('new  ', k)
        for k in gone:
            print('gone ', k)
        print(f'{len(rows)} sites, {len(new)} new, {len(gone)} gone')
        return 1 if new or gone else 0
    for r in rows:
        o = old.get(r['key'])
        r['status'], r['note'] = 'auto', ''
        if o and o.get('status') == 'reviewed':
            for c in CURATED:
                r[c] = o.get(c, r.get(c, ''))
            r['status'] = 'reviewed'
    gone = [k for k, o in old.items() if o.get('status') == 'reviewed' and k not in {r['key'] for r in rows}]
    with open(qpath, 'w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, fieldnames=FIELDS, lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    by = defaultdict(int)
    for r in rows:
        by[r['kind']] += 1
    print(f'{len(rows)} sites -> {qpath}: ' + ', '.join(f'{k} {v}' for k, v in sorted(by.items())) +
          f"; reviewed {sum(1 for r in rows if r['status'] == 'reviewed')}")
    for k in gone:
        print('reviewed row gone (re-review):', k)
    return 0


if __name__ == '__main__':
    sys.exit(main())

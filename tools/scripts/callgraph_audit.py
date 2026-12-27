"""Call-graph completeness audit: does each port call everything its original calls?

The original's call graph: the direct calls of every GOG function (re/match/features_gog.jsonl, a Ghidra export;
indirect and virtual calls are not in it). Names: homm3-decomp's VA(...) markers, else re/match/homm3decomp_*.csv.

Our side: every C++ function definition in src/h3 and src/app with the original addresses its comments name. An
original function is attributed to our code at one of three levels:
  function  its address is in the comment block right above one of our definitions (or above the declaration in a
            header, or on the signature's lines)
  name      its address is in a file-level comment of a module (a header and its .cpp files) and one function of that
            module has the original's name (`advManager::moveHero` -> `MoveHero`)
  module    only the file-level comment: the whole module is the port

For each attributed original, each of its direct callees is:
  covered   claimed by a function the port reaches, or a callback member standing for it is called, or (module level)
            claimed in the module's file-level comments, or named with the callee's address in an `Inlined here`
            comment of the port (logic only: a sound/video callee cannot be inlined)
  hosted    named with a `host: <callback>` marker: our host performs the effect through that callback, which must exist
            (a function or a callback member) and be called by the port -> marked_calls.csv; otherwise a missing row
            with the status `host`
  covers    named in a `covers: <name> <addr> via A -> B -> C` comment of the port: the chain is checked (A called
            from the port's reach, each link calling the next, C claiming the callee) -> covered_via.csv; a broken
            chain is a missing row with the status `covers`
  marked    named in a comment of the port together with a marker word (`not ported:`, `stub`, `partial`, `skips`,
            `ui only`, ... see re/notes/audit.md): a deliberate gap -> marked_calls.csv
  missing   neither -> missing_calls.csv, with the status `unreached` (ported elsewhere but this port does not reach
            it: the likeliest real omission), `near` (the port reaches the callee's module, not its function),
            `mentioned` (only named in some other comment) or `unported`
A plain comment naming a callee (with no marker) gives no credit (the strict rule, 2026-11-30: a comment never stands
in for a call); such rows carry `rule` = strict.

Reaching follows our call graph (called names resolved by name and by the way they are called: `F(` free functions and
the caller's class, `x.F(` / `x->F(` methods, `Q::F(` Q's class or namespace; a free call prefers the caller's
namespace; same file first for common names) through helpers that claim no original of their own and through functions
claiming the same original, at most MAX_DEPTH (4, env H3_AUDIT_DEPTH) calls deep. A function claiming another original
is a leaf, unless that original is no direct callee and shares callees with this one (GOG inlined it here). A
same-named method is taken as an override of the port only when it claims no other original. A module-level port
reaches from every function of the module. `--explain <GOG>` prints how each callee of one original
is covered, with the call path.

Addresses: `GOG 0x..`, `ENG 0x..`, `RUS 0x..` name the build; in a module whose header says "Reference in Heroes3.exe
(RUS" a bare address is RUS; elsewhere a bare address is GOG when a GOG function starts there,
unless it is the ENG twin of the address before it ("moveHero 0x4805e0 (0x47ff00)") or the name before it fits the
ENG function better; otherwise ENG (translated with re/match/gog_eng_map.csv). Only function starts count.

Outputs (re/audit/): missing_calls.csv (ranked: tier, then status), marked_calls.csv, covered_via.csv, ports.csv (original -> our
function or module), summary.md. Tiers: 1 init/clear/reset, 2 state writes, 3 other logic, 4 UI, 5 sound/video,
6 network/debug (from the callee's name and homm3-decomp unit).

Usage:
  python -I tools/scripts/callgraph_audit.py [--root <repo>] [--decomp <homm3-decomp-src>] [--check]
    [--update-baseline] [--explain <GOG address>]
--check fails when a missing row is not in re/audit/baseline.csv (key: original + callee): a new or changed port skips
a callee without calling or marking it. --update-baseline rewrites the baseline (only after triaging the new rows);
its `rule` column keeps where each accepted row came from (old, strict, reach, host, later).
"""
import argparse
import collections
import csv
import json
import os
import re
import sys

MARKERS = re.compile(r'(not ported|not called|\bstub|\bpartial|\bskip|left out|ui[- ]only|sound[- ]only|'
                     r'video[- ]only|not needed|deliberately|\brefus|kNotReproduced|headless|not reproduced|'
                     r'by design|drawing only|leaves? out|omit)', re.I)
# `host: <callback>` with the callee's address: our host performs the callee's effect (a sample, a redraw, a dialog)
# through the named callback; the audit checks that the callback exists and that the port reaches a call of it.
HOST = re.compile(r'\bhost:\s*(?:[A-Za-z_]\w*\s*(?:::|->|\.)\s*)*([A-Za-z_]\w*)')
# `Inlined here: <name> <addr>` (or "inlined"): the callee's body is written out in the port. Covers logic; a sound or
# video callee (tier 5) cannot be inlined, it needs a call, `host:` or a gap marker.
INLINED = re.compile(r'\binlin(?:ed|es|e)\b', re.I)
# `covers: <name> <addr> via A -> B -> C` (one comment line): the port issues the callee's effect through a chain of our
# functions deeper than the reach walk follows, or through a port the walk treats as a leaf. The audit checks the chain:
# A is called from the port (within the reach), each link calls the next, and the last one claims the callee (or is a
# callback member standing for it). A checked chain covers the callee (covered_via.csv); a broken one is a missing row
# with the status `covers`.
COVERS = re.compile(r'\bcovers:\s.*?\bvia\s+([A-Za-z_~][\w:~]*(?:\s*->\s*[A-Za-z_~][\w:~]*)*)')
ADDR = re.compile(r'(?:\b(GOG|ENG|RUS)\b[ :]*)?\b0x(?:00)?([4-6][0-9a-fA-F]{5})\b')
KEYWORDS = {'if', 'while', 'for', 'switch', 'return', 'sizeof', 'catch', 'static_cast', 'reinterpret_cast',
            'const_cast', 'dynamic_cast', 'decltype', 'alignof', 'alignas', 'noexcept', 'throw', 'new', 'delete',
            'case', 'do', 'else', 'typeid', 'static_assert', 'defined', '__declspec', 'operator', 'template',
            'typename', 'using', 'namespace', 'class', 'struct', 'union', 'enum', 'public', 'private', 'protected',
            'const', 'constexpr', 'auto', 'void', 'int', 'unsigned', 'signed', 'char', 'bool', 'short', 'long',
            'float', 'double', 'static', 'inline', 'virtual', 'explicit', 'override', 'final', 'extern'}
SKIP_FILES = {'src/h3/res/gog_map.inc', 'src/app/mods.cpp'}
# Folders of our own code that port nothing (no original's addresses): left out, so that their common function names
# (Find, Size, Start, Owner, Type, Town, Hero, At, ...) do not crowd the by-name resolution of the ports' calls
# (Sources.callees narrows a name with more than 4 candidates to the caller's file) and cut the walks of unrelated
# ports. src/h3/model: the model facade (re/notes/model-facade-pilot.md); src/app/control: the control API
# (re/notes/mcp-control.md); third-party mods' settings (docs/mod-settings.md section 15): src/h3/mod/mod_*,
# src/h3/mod/h3mod/, src/h3/ui/mods/ and src/app/mods.cpp (SKIP_FILES).
SKIP_DIRS = ('src/h3/model/', 'src/app/control/', 'src/h3/mod/mod_', 'src/h3/mod/h3mod/', 'src/h3/ui/mods/')

# Callees that are never game logic: the C runtime, the compiler's helpers, memory and exception plumbing, STL.
IGNORE_NAME = re.compile(r'^(operator (new|delete)|_?_?(EH|eh)_|__CxxThrowException|_CxxThrow|`|__security|_chkstk|'
                         r'__alloca|_ftol|_purecall|mem(cpy|set|move|cmp|chr)|str[a-z0-9_]*$|_str[a-z0-9_]*$|strstreambuf|wcs|_mbs|sprintf|_snprintf|'
                         r'vsprintf|sscanf|atoi|atol|atof|abs$|labs|rand$|srand|_rand|malloc|free$|realloc|calloc|'
                         r'_heap|_lock|_unlock|_flush|fopen|fclose|fread|fwrite|fseek|ftell|fprintf|fgets|fputs|'
                         r'_open|_close|_read|_write|_lseek|std::|exception::|type_info|_Tidy|_Xlen|_Xran|_Copy|'
                         r'_Grow|_Eos|_Split|_Freeze|_Inside|_Lockit|_Nomemory|_RTC|_CRT|_amsg_exit|exit$|_exit|'
                         r'abort|qsort|bsearch|tolower|toupper|isalpha|isdigit|isspace|_ismbc|_getmbcp|ldexp|frexp|'
                         r'floor|ceil|sqrt|pow$|sin$|cos$|atan|fabs|fmod|_CI|_ld12|_fpmath|_cfltcvt|_isctype|'
                         r'_aulldiv|_alldiv|_allmul|_allrem|_aullrem|_allshl|_allshr|_aullshr|time$|clock$|'
                         r'localtime|mktime|gmtime|_ftime|getenv|_itoa|_ltoa|_ultoa|__h3cg|bitset_iterator|'
                         r'vector_|`vector|_Construct|_Destroy|_Ucopy|_Ufill|allocator)')
UI_UNIT = re.compile(r'(window|dialog|dlg|button|border|bitmap|font|sprite|cursor|mouse|draw|text|scroll|slider|'
                     r'icon|widget|panel|screen|palette|video|bink|smack|sound|music|sample|mss|movie|'
                     r'statusbar|tooltip|keyboard|render|blit|pcx|anim|display|gfx|cmbtwin|subwindow|'
                     r'textentry|chat)', re.I)
UI_NAME = re.compile(r'(draw|redraw|refresh|paint|repaint|blit|render|updatescreen|update_screen|show|hide|'
                     r'display|cursor|mouse|font|textdraw|textout|dialog|dlg|window|button|tooltip|statusbar|'
                     r'palette|animat|flash|blink|fade|scroll|message|msgbox|prompt|popup|caption|gfx|bitmap|'
                     r'sprite|pcx|frame|click|hover|highlight|focus|rollover|resize|invalidate|backbuffer|screen|'
                     r'widget|icon|portrait|helptext|rclick|delay|wait)', re.I)
SOUND_NAME = re.compile(r'(sound|sample|music|mss|bink|smack|video|movie|wav$|playwav|soundmgr)', re.I)
INIT_NAME = re.compile(r'^(_?init|initiali[sz]e|clear|reset|setup|set_?up|prepare|construct|zero|wipe|default|'
                       r'begin|start|new|create|load|alloc|fill)', re.I)
WRITE_NAME = re.compile(r'(set|add|remove|give|take|gain|lose|update|recalc|recompute|apply|place|move|kill|destroy|'
                        r'change|build|recruit|hire|buy|sell|trade|learn|cast|assign|grant|award|transfer|swap|'
                        r'merge|split|insert|erase|delete|push|pop|release|flag|mark|visit|claim|capture|'
                        r'convert|upgrade|level|grow|spend|pay|teleport|dig|end|finish|win|defeat|elimin|store|'
                        r'save|write|put|fill|copy|equip|unequip|transform|summon|raise|resurrect|damage|heal)',
                        re.I)
NET_NAME = re.compile(r'(^net|net[A-Z]|::net|dxplay|directplay|^CNet|^CMP|CChat|log$|debug|trace|assert|cheat)')
NET_UNIT = re.compile(r'(net|dxplay|debug|cheat|chat)', re.I)


def hexa(v):
    return '0x%08x' % v


def norm(s):
    return re.sub(r'[^a-z0-9]', '', s.lower())


# ---------------------------------------------------------------- the original

class Original:
    def __init__(self, root, decomp):
        m = root + '/re/match/'
        self.calls, self.size, self.gname = {}, {}, {}
        for line in open(m + 'features_gog.jsonl', encoding='utf-8'):
            d = json.loads(line)
            a = int(d['entry'], 16)
            self.calls[a] = [int(c, 16) for c in d['calls'] if re.fullmatch(r'[0-9a-fA-F]+', c)]
            self.size[a] = d['size']
            self.gname[a] = d['name']
        self.eng_starts = set()
        for line in open(m + 'features_eng.jsonl', encoding='utf-8'):
            self.eng_starts.add(int(json.loads(line)['entry'], 16))
        self.eng2gog, self.gog2eng = {}, {}
        for r in csv.DictReader(open(m + 'gog_eng_map.csv', encoding='utf-8')):  # columns: eng = GOG, rus = ENG
            g, e = int(r['eng'], 16), int(r['rus'], 16)
            self.eng2gog[e], self.gog2eng[g] = g, e
        for r in csv.DictReader(open(m + 'gog_eng_map_extra.csv', encoding='utf-8')):
            g, e = int(r['gog'], 16), int(r['eng'], 16)
            self.eng2gog[e], self.gog2eng[g] = g, e
        self.rus2gog = {}
        for r in csv.DictReader(open(m + 'gog_rus_map.csv', encoding='utf-8')):  # eng = GOG, rus = RUS
            self.rus2gog[int(r['rus'], 16)] = int(r['eng'], 16)
        self.name, self.unit, self.runtime = {}, {}, set()
        for r in csv.DictReader(open(m + 'homm3decomp_functions_eng.csv', encoding='utf-8')):
            if r['gog_address']:
                g = int(r['gog_address'], 16)
                self.name[g], self.unit[g] = r['name'], r['unit']
        for r in csv.DictReader(open(m + 'homm3decomp_runtime_eng.csv', encoding='utf-8')):
            if r['gog_address']:
                g = int(r['gog_address'], 16)
                self.runtime.add(g)
                self.name.setdefault(g, r['name'])
        if decomp and os.path.isdir(decomp + '/src'):
            self._read_decomp(decomp + '/src')
        # Callees our types do implicitly (member initializers, containers): covered everywhere.
        self.implicit = set()
        imp = root + '/re/audit/implicit.csv'
        if os.path.exists(imp):
            for r in csv.DictReader(open(imp, encoding='utf-8')):
                self.implicit.add(int(r['gog'], 16))

    def _read_decomp(self, src):
        """Names and units from homm3-decomp's VA(...) markers (newer than the CSV)."""
        va = re.compile(r'^VA\(0x([0-9a-fA-F]+)')
        # VA_COMPGEN(addr, size, KIND, ...): compiler- or library-generated code (deleting destructors, vector/map/tree
        # template instances, static initializers, stream plumbing): never game logic, ignored like the runtime.
        compgen = re.compile(r'^\s*VA_COMPGEN\((0x[0-9a-fA-F]+)')
        for f in sorted(os.listdir(src)):  # src/editor and src/campaign_editor are other executables
            if not f.endswith('.cpp'):
                continue
            lines = open(os.path.join(src, f), encoding='utf-8', errors='replace').read().split('\n')
            for i, l in enumerate(lines):
                cg = compgen.match(l)
                if cg:
                    self.runtime.add(int(cg.group(1), 16))
                    continue
                mm = va.match(l)
                if not mm:
                    continue
                a = int(mm.group(1), 16)
                for j in range(i + 1, min(i + 8, len(lines))):
                    s = lines[j]
                    if re.match(r'^(DC_ADDRESS|MAC_ADDRESS|VA|//|\s*$|template)', s):
                        continue
                    nm = re.search(r'([A-Za-z_~][\w:~]*)\s*\(', s)
                    if nm:
                        self.name[a] = nm.group(1)
                        self.unit.setdefault(a, os.path.splitext(f)[0])
                    break

    def label(self, a):
        return self.name.get(a) or self.gname.get(a, '')

    def short(self, a):
        return self.label(a).split('::')[-1]

    def candidates(self, build, v):
        """(GOG reading, ENG reading) of an address in a comment; None where it is no function start."""
        if build == 'ENG':
            return None, (self.eng2gog.get(v) if v in self.eng_starts else None)
        if build == 'RUS':
            return self.rus2gog.get(v), None
        g = v if v in self.calls else None
        if build == 'GOG':
            return g, None
        return g, (self.eng2gog.get(v) if v in self.eng_starts else None)

    def ignored(self, a):
        if a in self.runtime or a not in self.calls:
            return True
        n = self.label(a)
        if not n or n.startswith(('Unwind@', 'thunk_', '__')):
            return True
        return bool(IGNORE_NAME.match(n))


# ---------------------------------------------------------------- our sources

class Func:
    __slots__ = ('qname', 'name', 'file', 'line', 'end', 'claims', 'mentions', 'marks', 'calls', 'stub', 'module',
                 'inlined', 'hosts', 'covers', 'callkinds', 'cls', 'ns')

    def __init__(self, qname, file, line):
        self.qname, self.name, self.file, self.line = qname, qname.split('::')[-1], file, line
        self.end = line
        # mentions: {GOG: (file, line)} of addresses in the body's comments with no marker (no credit any more);
        # inlined: {GOG: text} of `Inlined here` comments; hosts: {GOG: (callback, text)} of `host:` comments.
        self.claims, self.mentions, self.marks, self.calls = set(), {}, {}, set()
        self.inlined, self.hosts = {}, {}
        self.covers = {}  # {GOG: ([chain names], text)} of `covers: ... via A -> B` comments
        # callkinds: {name: {'free' | 'member' | 'q:<qualifier>'}}: how each name is called (`F(`, `x.F(` / `x->F(`,
        # `Q::F(`), so that a free call does not resolve to a same-named method of an unrelated class.
        self.callkinds = collections.defaultdict(set)
        self.cls = qname.rsplit('::', 1)[0].split('::')[-1] if '::' in qname else ''
        self.ns = ''  # the innermost named namespace (`adv` of h3::adv)
        self.stub = False
        self.module = None


def strip_source(text):
    """Comments and literals blanked out: returns (code, [(line, comment text)])."""
    out, comments = [], []
    i, n, line = 0, len(text), 1
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            j = text.find('\n', i)
            j = n if j < 0 else j
            comments.append((line, text[i + 2:j]))
            out.append(' ' * (j - i))
            i = j
        elif c == '/' and i + 1 < n and text[i + 1] == '*':
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
            body = text[i + 2:j - 2]
            for k, part in enumerate(body.split('\n')):
                comments.append((line + k, part))
            out.append(''.join(ch if ch == '\n' else ' ' for ch in text[i:j]))
            line += body.count('\n')
            i = j
        elif c == 'R' and text.startswith('R"', i) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == '_')):
            k = text.find('(', i)
            delim = ')' + text[i + 2:k] + '"'
            j = text.find(delim, k)
            j = n if j < 0 else j + len(delim)
            seg = text[i:j]
            out.append(''.join(ch if ch == '\n' else ' ' for ch in seg))
            line += seg.count('\n')
            i = j
        elif c == '"' or (c == "'" and not (i > 0 and text[i - 1].isalnum())):
            j = i + 1
            while j < n and text[j] != c:
                if text[j] == '\\':
                    j += 1
                elif text[j] == '\n':
                    break
                j += 1
            j = min(j + 1, n)
            out.append(c + ' ' * (j - i - 2) + c if j - i >= 2 else ' ' * (j - i))
            i = j
        else:
            if c == '\n':
                line += 1
            out.append(c)
            i += 1
    return ''.join(out), comments


TOKEN = re.compile(r'\s+|([A-Za-z_]\w*)|(0[xX][0-9a-fA-F]+|\d[\w.]*)|(::|->|[{}()\[\];,<>=&*:~.!?+\-/%^|#])')


def tokenize(code):
    # Preprocessor lines (with their continuations) out.
    lines, cont = code.split('\n'), False
    for k, l in enumerate(lines):
        if cont or l.lstrip().startswith('#'):
            cont = l.rstrip().endswith('\\')
            lines[k] = ''
    code = '\n'.join(lines)
    toks, line = [], 1
    for m in TOKEN.finditer(code):
        s = m.group(0)
        if m.group(1) or m.group(2) or m.group(3):
            toks.append((s, line))
        line += s.count('\n')
    return toks


def matching(toks, i, open_, close):
    depth = 0
    for j in range(i, len(toks)):
        if toks[j][0] == open_:
            depth += 1
        elif toks[j][0] == close:
            depth -= 1
            if depth == 0:
                return j
    return len(toks) - 1


def function_head(head):
    """A statement head (tokens before `{` or `;` at namespace/class scope) -> (qualified name, index of the
    constructor initializer list's `:` or None), or None when it is not a function."""
    toks = [t for t, _ in head]
    if not toks or toks[0] in ('namespace', 'class', 'struct', 'union', 'enum', 'typedef', 'using', 'friend'):
        return None
    depth = 0
    for t in toks:
        depth += t == '('
        depth -= t == ')'
        if t == '=' and depth == 0:
            return None  # `auto f = [](...) {`, aggregates, `= default`, `= 0`
    k = 0
    if toks[0] == 'template':
        depth = 0
        for k in range(1, len(toks)):
            depth += toks[k] == '<'
            depth -= toks[k] == '>'
            if depth == 0:
                k += 1
                break
    angle = 0
    for i in range(k, len(toks)):
        t = toks[i]
        if t == '<':
            angle += 1
        elif t == '>':
            angle = max(0, angle - 1)
        elif t == '(' and angle == 0:
            if i == 0:
                return None
            j = i - 1
            if toks[j] == 'operator' or (j > 0 and toks[j - 1] == 'operator'):
                name = 'operator'
                j = j - 1 if toks[j] != 'operator' else j
            else:
                name = toks[j]
                if not re.match(r'[A-Za-z_]', name) or name in KEYWORDS:
                    return None
            if j > 0 and toks[j - 1] == '~':
                name = '~' + name
                j -= 1
            parts = [name]
            while j >= 2 and toks[j - 1] == '::' and re.match(r'[A-Za-z_]', toks[j - 2]):
                parts.insert(0, toks[j - 2])
                j -= 2
            close = matching(head, i, '(', ')')
            for q, t2 in enumerate(toks[close + 1:]):
                if t2 == ':':
                    return '::'.join(parts), close + 1 + q
                if t2 not in ('const', 'noexcept', 'override', 'final', 'volatile', '&', '->', '(', ')') and \
                        not re.match(r'[\w<>:,*&]', t2):
                    return None
            return '::'.join(parts), None
    return None


class Sources:
    def __init__(self, orig, root, dirs):
        self.orig = orig
        self.funcs = []
        self.decls = []        # (file, name, claims, stub, marks)
        self.file_claims = []  # (file, line, gog, text, marked, name before the address)
        self.file_hosts = []   # (file, gog, callback, text): file-level `host:` markers
        self.all_mentions = collections.defaultdict(list)
        self.hooks = collections.defaultdict(set)  # callback member name -> the originals it stands for
        self.file_hooks = set()
        self.hook_names = set()  # every callback member's name (for `host:` markers)
        self.bases = collections.defaultdict(set)  # class name -> its base classes' names (the last `::` part)
        files = []
        for d in dirs:
            for dirpath, _, fs in os.walk(os.path.join(root, d)):
                for f in sorted(fs):
                    if f.endswith(('.cpp', '.h', '.inc')):
                        p = os.path.join(dirpath, f)
                        rel = os.path.relpath(p, root).replace('\\', '/')
                        if rel not in SKIP_FILES and not rel.startswith(SKIP_DIRS):
                            files.append((p, rel))
        self.module_of = self._modules([rel for _, rel in files])
        # Modules whose header names ENG SoD 3.2 HD as the reference: their bare addresses are ENG.
        self.eng_modules = set()
        # Old modules whose header names the RUS Heroes3.exe as the reference: their bare addresses are RUS.
        self.rus_modules = set()
        for p, rel in files:
            if rel.endswith('.h'):
                head = ''.join(open(p, encoding='utf-8', errors='replace').readlines()[:12])
                if re.search(r'Reference(?: is|:) ENG SoD 3\.2 HD|ENG addresses, RUS in parentheses', head):
                    self.eng_modules.add(self.module_of[rel])
                elif re.search(r'Reference in Heroes3\.exe \(RUS', head):
                    self.rus_modules.add(self.module_of[rel])
        self.default_build = None
        for p, rel in files:
            self._parse(p, rel)
        self.by_name = collections.defaultdict(list)
        self.module_funcs = collections.defaultdict(list)
        for fn in self.funcs:
            self.by_name[fn.name].append(fn)
            fn.module = self.module_of[fn.file]
            self.module_funcs[fn.module].append(fn)
        self._attach_declarations()
        self._attach_file_claims()

    @staticmethod
    def _modules(rels):
        """A module: a header and its .cpp/.inc files; a .cpp without a header joins the longest header stem that is
        its prefix (`object_visit_banks.cpp` -> `object_visit`)."""
        heads = {r[:-2] for r in rels if r.endswith('.h')}
        out = {}
        for r in rels:
            stem = r.rsplit('.', 1)[0]
            if stem in heads:
                out[r] = stem
                continue
            best = stem
            for h in heads:
                if stem.startswith(h + '_') and (best == stem or len(h) > len(best)):
                    best = h
            out[r] = best
        return out

    def comment_addrs(self, text):
        """[(GOG address, name right before it)] of one comment line."""
        out = []
        prev_g = None
        prev_eng = False  # the address before was read as ENG
        for m in ADDR.finditer(text):
            v = int(m.group(2), 16)
            build = m.group(1)
            twin = re.search(r'0x[0-9a-fA-F]+\)?\s*[(,]\s*$', text[:m.start()])
            if not build and self.default_build == 'RUS':
                build = 'RUS'
            elif not build and self.default_build == 'ENG':
                # An old module whose header says "Reference is ENG SoD 3.2 HD (RUS in parentheses)": a bare address
                # is ENG, and one right after another address ("0x44a1a0 (0x44aa30)") is its RUS twin.
                build = 'RUS' if twin else 'ENG'
            elif not build and twin and prev_eng:
                build = 'RUS'  # "save 0x49ae60 (0x49afb0)": after an ENG address its twin is RUS
            g, e = self.orig.candidates(build, v)
            before = re.search(r'([A-Za-z_~][\w:~]*)\s*(?:\([^()]*\))?\s*[:=]?\s*$', text[:m.start()])
            nm = before.group(1) if before else ''
            pick = g if g is not None else e
            if g is not None and e is not None and g != e:
                if e == prev_g:
                    pick = None  # the ENG twin of the address before it
                elif nm and norm(nm.split('::')[-1]) == norm(self.orig.short(e)) and \
                        norm(nm.split('::')[-1]) != norm(self.orig.short(g)):
                    pick = e
            elif g is None and e is not None and e == prev_g:
                pick = None
            if pick is not None:
                out.append((pick, nm))
                prev_g = pick
                prev_eng = pick != g
            else:
                prev_g = None if g is None and e is None else prev_g
        return out

    def _parse(self, path, rel):
        text = open(path, encoding='utf-8', errors='replace').read()
        mod = self.module_of[rel]
        self.default_build = 'ENG' if mod in self.eng_modules else 'RUS' if mod in self.rus_modules else None
        code, comments = strip_source(text)
        cby = collections.defaultdict(list)
        for ln, t in comments:
            cby[ln].append(t)
        lines_with_code = {ln for ln, l in enumerate(code.split('\n'), 1) if l.strip()}
        toks = tokenize(code)
        used = set()  # comment lines that belong to a function or a declaration

        def header_lines(first_line):
            got = []
            ln = first_line - 1
            while ln > 0 and ln in cby and ln not in lines_with_code:
                got.append(ln)
                ln -= 1
            return got

        scope = []  # 'ns' | 'class'
        nss = []  # (scope depth, namespace name)
        self._nss = nss
        classes = []  # (scope depth, class name)
        i, n = 0, len(toks)
        head_start = 0
        while i < n:
            t, ln = toks[i]
            if t in (';', '}'):
                if t == '}' and scope:
                    scope.pop()
                    while nss and nss[-1][0] > len(scope):
                        nss.pop()
                    while classes and classes[-1][0] > len(scope):
                        classes.pop()
                if t == ';' and rel.endswith('.h'):
                    self._declaration(rel, toks[head_start:i], header_lines, cby, used)
                head_start = i + 1
                i += 1
                continue
            if t == '{':
                head = toks[head_start:i]
                words = [x for x, _ in head]
                if words[:1] == ['namespace'] or words[:1] == ['extern']:
                    scope.append('ns')
                    named = [w for w in words[1:] if re.match(r'[A-Za-z_]\w*$', w)]
                    nss.append((len(scope), named[-1] if named and words[0] == 'namespace' else
                                nss[-1][1] if nss else ''))
                elif any(w in ('class', 'struct', 'union') for w in words[:4]) and '(' not in words and \
                        '=' not in words:
                    scope.append('class')
                    k = next(q for q, w in enumerate(words) if w in ('class', 'struct', 'union'))
                    cname = next((w for w in words[k + 1:] if re.match(r'[A-Za-z_]', w) and
                                  w not in ('alignas', '__declspec', 'final')), '')
                    classes.append((len(scope), cname))
                    # The base classes (`class X : public A, protected ns::B<T>`): unqualified calls in X's methods
                    # also find A's and B's methods (2026-12-16, AUD-UI-13).
                    if ':' in words[k + 1:]:
                        depth = 0
                        last = None
                        for w in words[words.index(':', k + 1) + 1:] + [',']:
                            if w == '<':
                                depth += 1
                            elif w == '>':
                                depth -= 1
                            elif depth == 0 and w == ',':
                                if last:
                                    self.bases[cname].add(last)
                                last = None
                            elif depth == 0 and re.match(r'[A-Za-z_]\w*$', w) and \
                                    w not in ('public', 'private', 'protected', 'virtual'):
                                last = w
                else:
                    fh = function_head(head)
                    inits = []
                    if fh:
                        qname, init = fh
                        if init is not None:
                            # Constructor initializer list: a brace right after a name is an initializer.
                            j = i
                            while j < n:
                                if toks[j][0] == '{' and toks[j - 1][0] not in (')', '}'):
                                    j = matching(toks, j, '{', '}') + 1
                                    continue
                                if toks[j][0] == '{':
                                    break
                                j += 1
                            inits = toks[head_start + init + 1:j]
                            i = j
                    end = matching(toks, i, '{', '}')
                    if fh and i < n:
                        qn = fh[0]
                        if classes and scope and scope[-1] == 'class' and '::' not in qn:
                            qn = classes[-1][1] + '::' + qn
                        self._function(rel, qn, head[0][1], toks[i][1], toks[end][1], toks[i + 1:end],
                                       header_lines, cby, used, inits)
                    i = end + 1
                    head_start = i
                    continue
                head_start = i + 1
                i += 1
                continue
            if t == ':' and i > 0 and toks[i - 1][0] in ('public', 'private', 'protected'):
                head_start = i + 1
            i += 1
        # Callback members named after an original anywhere in the file's comments ("placeCrossoverHeroes 0x...").
        if self.file_hooks:
            want = {norm(h): h for h in self.file_hooks}
            for ln in sorted(cby):
                for t in cby[ln]:
                    for g, nm in self.comment_addrs(t):
                        for key in (norm(nm.split('::')[-1]), norm(self.orig.short(g))):
                            if key in want:
                                self.hooks[want[key]].add(g)
            self.file_hooks = set()
        # File-level comments: everything not used by a function or a declaration.
        for ln in sorted(cby):
            for t in cby[ln]:
                host = HOST.search(t)
                cov = COVERS.search(t)
                for g, nm in self.comment_addrs(t):
                    self.all_mentions[g].append((rel, ln))
                    if cov:
                        continue  # `covers:` belongs to a function; at file level it claims nothing
                    if ln not in used and host:
                        self.file_hosts.append((rel, g, host.group(1), t.strip()[:160]))
                    elif ln not in used:
                        self.file_claims.append((rel, ln, g, t.strip(), bool(MARKERS.search(t)), nm))

    def _scan(self, texts, hosts=None, covers=None):
        claims, marks, stub = set(), {}, False
        for t in texts:
            marked = bool(MARKERS.search(t))
            host = HOST.search(t)
            cov = COVERS.search(t)
            for g, _ in self.comment_addrs(t):
                if cov:
                    if covers is not None:
                        covers.setdefault(g, (re.split(r'\s*->\s*', cov.group(1)), t.strip()[:160]))
                    continue  # not a claim
                if host:
                    if hosts is not None:
                        hosts.setdefault(g, (host.group(1), t.strip()[:160]))
                    marks.setdefault(g, t.strip()[:160])  # not a claim
                    continue
                if marked:
                    marks.setdefault(g, t.strip()[:160])
                claims.add(g)
            if re.search(r'\bstub\b', t, re.I) and not re.search(r'\bstubs?\b.*\b0x', t, re.I):
                stub = True
        return claims, marks, stub

    def _function(self, rel, qname, head_line, body_line, end_line, body, header_lines, cby, used, inits=()):
        fn = Func(qname, rel, head_line)
        fn.ns = self._nss[-1][1] if self._nss else ''
        fn.end = end_line
        hl = header_lines(head_line) + list(range(head_line, body_line + 1))
        used.update(hl)
        claims, marks, fn.stub = self._scan([t for ln in hl for t in cby.get(ln, [])], fn.hosts, fn.covers)
        # A header's address with a marker ("not ported: x 0x...") marks a gap rather than claiming x.
        fn.claims = claims - set(marks)
        fn.marks = {g: t for g, t in marks.items() if g not in fn.hosts}
        for ln in range(body_line + 1, end_line + 1):
            used.add(ln)
            for t in cby.get(ln, []):
                marked = bool(MARKERS.search(t))
                host = HOST.search(t)
                inl = bool(INLINED.search(t))
                cov = COVERS.search(t)
                for g, _ in self.comment_addrs(t):
                    if cov:
                        fn.covers.setdefault(g, (re.split(r'\s*->\s*', cov.group(1)), t.strip()[:160]))
                    elif host:
                        fn.hosts.setdefault(g, (host.group(1), t.strip()[:160]))
                    elif marked:
                        fn.marks.setdefault(g, t.strip()[:160])
                    elif inl:
                        fn.inlined.setdefault(g, t.strip()[:160])
                    else:
                        fn.mentions.setdefault(g, (rel, ln))
        # A constructor's initializer list (2026-12-16, AUD-UI-13): a base or member initializer `Name(...)` /
        # `Name{...}` at the list's top level runs Name's constructor only (kind 'ctor': a member `color(c)` resolves
        # to nothing); calls inside the initializers' arguments count as in the body.
        iw = [x for x, _ in inits]
        top = set()
        depth = 0
        for k, w in enumerate(iw):
            if w in ('(', '{'):
                depth += 1
            elif w in (')', '}'):
                depth -= 1
            elif depth == 0 and re.match(r'[A-Za-z_]', w) and k + 1 < len(iw) and iw[k + 1] in ('(', '{') and \
                    (k == 0 or iw[k - 1] in (',', '::')):
                top.add(k)
                fn.calls.add(w)
                fn.callkinds[w].add('ctor')
        words = [w if k not in top else ',' for k, w in enumerate(iw)] + [';'] + [x for x, _ in body]
        local_types = {}  # a local's name -> its declared type (`Type name`, `Type* name`, `Type& name`)
        for k, w in enumerate(words):
            if not re.match(r'[A-Za-z_]', w) or w in KEYWORDS:
                continue
            nxt = words[k + 1] if k + 1 < len(words) else ''
            prev = words[k - 1] if k else ''
            if w[0].isupper() and prev in ('', ';', '{', '}', '::', ')', 'const'):
                j = k + 1
                while j < len(words) and words[j] in ('*', '&'):
                    j += 1
                if j + 1 < len(words) and re.match(r'[a-z_]\w*$', words[j]) and words[j] not in KEYWORDS and \
                        words[j + 1] in ('(', ';', '{', '=', ','):
                    local_types[words[j]] = w
            if w in ('make_unique', 'make_shared') and nxt == '<':
                # std::make_unique<T>(...): T's constructor (the last name before the closing '>').
                j = k + 2
                while j + 1 < len(words) and words[j + 1] == '::':
                    j += 2
                if j < len(words) and re.match(r'[A-Za-z_]', words[j]):
                    fn.calls.add(words[j])
                    fn.callkinds[words[j]].add('any')
                    # The object is destroyed by its owner or at the scope's end: T's destructor (2026-12-16).
                    fn.calls.add('~' + words[j])
                    fn.callkinds['~' + words[j]].add('dtor')
            if (w[0].isupper() and re.match(r'[a-z_]\w*$', nxt) and nxt not in KEYWORDS and k + 2 < len(words) and
                    words[k + 2] in ('(', ';', '{') and prev in ('', ';', '{', '}', '::', ')')):
                # A local `Type name(...)` / `Type name;` / `Type name{...}`: Type's constructor runs (2026-12-14; like
                # make_unique above). It resolves only to a constructor (a method of class Type named Type), so a
                # plain struct, or a nested type sharing a method's name (`HeroWorld::Town wt;`), adds nothing.
                fn.calls.add(w)
                fn.callkinds[w].add('ctor')
                fn.calls.add('~' + w)  # and destroyed at the scope's end (2026-12-16)
                fn.callkinds['~' + w].add('dtor')
            kind = 'member' if prev in ('.', '->') else ('q:' + words[k - 2]) if prev == '::' and k >= 2 else 'free'
            if kind == 'member' and k >= 2 and words[k - 2] in local_types and (k < 3 or words[k - 3] not in ('.', '->', '::')):
                # A method of a local whose type is declared in the function (2026-12-16, AUD-UI-13): the type's
                # own and its bases' methods, as C++ looks it up (`source.Draw(...)` of a Bitmap16, not a widget's).
                kind = 'r:' + local_types[words[k - 2]]
            if nxt == '(' or (nxt == '<' and prev in ('.', '->', '::', '=', '(', ',', 'return', ';', '{', '}')):
                fn.calls.add(w)
                fn.callkinds[w].add(kind)
            elif prev in ('&', '(', ',', '=', '{', 'return') and nxt in (',', ')', ';', '}'):
                fn.calls.add(w)  # a function passed by name (callbacks, tables)
                fn.callkinds[w].add('any')
            elif prev in ('.', '->') and nxt in (',', ')'):
                fn.calls.add(w)  # a callback member passed to a caller (`Call(w.host->castSpell, spell)`)
                fn.callkinds[w].add('member')
        self.funcs.append(fn)

    def _declaration(self, rel, head, header_lines, cby, used):
        words = [x for x, _ in head]
        if 'function' in words or '(*' in ''.join(words):
            self._hook(head, words, header_lines, cby, used)
            return
        if '(' not in words:
            return
        fh = function_head(head)
        if not fh:
            return
        hl = header_lines(head[0][1]) + list(range(head[0][1], head[-1][1] + 1))
        texts = [t for ln in hl for t in cby.get(ln, [])]
        hosts = {}
        claims, marks, stub = self._scan(texts, hosts)
        if claims or hosts:
            used.update(ln for ln in hl if ln in cby)
            self.decls.append((rel, fh[0].split('::')[-1], claims - set(marks), stub,
                               {g: t for g, t in marks.items() if g not in hosts}, hl, hosts))

    def _hook(self, head, words, header_lines, cby, used):
        """A callback member (std::function or a function pointer) whose comment names the original it stands for:
        calling it by its name covers that original."""
        end = len(words)
        for q, w in enumerate(words):
            if w in ('=', '{') and q > 0:
                end = q
                break
        # The declared names: the identifier before each top-level `,` and the last one (`a, b;`).
        names, depth = [], 0
        for q, w in enumerate(words[:end]):
            depth += w in ('<', '(')
            depth -= w in ('>', ')')
            if depth == 0 and (w == ',' or q == end - 1):
                cand = words[q - 1] if w == ',' else w
                if re.match(r'[A-Za-z_]\w*$', cand) and cand not in KEYWORDS:
                    names.append(cand)
        if not names:
            return
        self.file_hooks.update(names)
        self.hook_names.update(names)
        name = names[-1]
        hl = header_lines(head[0][1]) + list(range(head[0][1], head[-1][1] + 1))
        claims, marks, _ = self._scan([t for ln in hl for t in cby.get(ln, [])])
        if claims:
            used.update(ln for ln in hl if ln in cby)
            self.hooks[name] |= claims - set(marks)

    def _attach_declarations(self):
        for rel, name, claims, stub, marks, _, hosts in self.decls:
            mod = self.module_of[rel]
            same = [f for f in self.module_funcs[mod] if f.name == name]
            if not same:
                cands = self.by_name.get(name, [])
                same = cands if len(cands) == 1 else []
            if not same:
                # No definition found (an inline in a class, a pure virtual): the claim stays at module level.
                for g in claims:
                    self.file_claims.append((rel, 0, g, 'declaration ' + name, False, name))
                for g, (cb, t) in hosts.items():
                    self.file_hosts.append((rel, g, cb, t))
                continue
            # A group comment over several declarations: a claim goes to the module function of its name if any.
            rest = set()
            for g in claims:
                nm = norm(self.orig.short(g))
                named = [f for f in self.module_funcs[mod] if nm and norm(f.name) == nm]
                if named:
                    for f in named:
                        f.claims.add(g)
                else:
                    rest.add(g)
            for f in same:
                f.claims |= rest
                f.stub = f.stub or stub
                for g, t in marks.items():
                    f.marks.setdefault(g, t)
                for g, t in hosts.items():
                    f.hosts.setdefault(g, t)

    def _attach_file_claims(self):
        """File-level addresses: to the module function of the same name, else to the module."""
        self.module_claims = collections.defaultdict(set)   # module -> GOG addresses (port at module level)
        self.module_marks = collections.defaultdict(dict)   # module -> {GOG: text}
        self.module_where = {}
        self.module_hosts = collections.defaultdict(dict)   # module -> {GOG: (callback, text)}
        for rel, g, cb, text in self.file_hosts:
            self.module_hosts[self.module_of[rel]].setdefault(g, (cb, text))
        self.name_attached = 0
        for rel, ln, g, text, marked, nm in self.file_claims:
            mod = self.module_of[rel]
            if marked:
                self.module_marks[mod].setdefault(g, text[:160])
                continue
            wanted = {norm(self.orig.short(g))}
            if nm:
                wanted.add(norm(nm.split('::')[-1]))
            wanted.discard('')
            cls = self.orig.label(g).split('::')
            if len(cls) >= 2 and cls[-1].lstrip('~') == cls[-2]:
                wanted = set()  # constructors and destructors: no reliable name to match
            hits = [f for f in self.module_funcs[mod] if norm(f.name) in wanted]
            if hits:
                for f in hits:
                    if g not in f.claims:
                        f.claims.add(g)
                        self.name_attached += 1
            else:
                self.module_claims[mod].add(g)
                self.module_where.setdefault((mod, g), '%s:%d' % (rel, ln))

    def ancestors(self, cls):
        out, todo = set(), [cls]
        while todo:
            for b in self.bases.get(todo.pop(), ()):
                if b not in out:
                    out.add(b)
                    todo.append(b)
        return out

    def callees(self, fn):
        """Our functions a function may call (by name and the way it is called; within the file when the name is
        common). A free call `F(...)` resolves to free functions and to methods of the caller's own class, `x.F(...)`
        to methods, `Q::F(...)` to Q's; when nothing fits, to every function of the name."""
        out = []
        for nm in fn.calls:
            cands = self.by_name.get(nm)
            kinds = fn.callkinds.get(nm) or {'any'}
            if not cands and kinds == {'ctor'}:
                # a class with no constructor of its own (`using Base::Base`, or the compiler's): its bases' ones
                out.extend(c for b in self.ancestors(nm) for c in self.by_name.get(b, []) if c.cls == b)
                continue
            if not cands:
                continue
            if 'any' not in kinds:
                pick = []
                typed = False
                rk = [k[2:] for k in kinds if k.startswith('r:')]
                if rk and len(rk) == len(kinds):
                    # the type, its bases and (a virtual call) the classes derived from it
                    own = set(rk).union(*[self.ancestors(t) for t in rk])
                    own |= {c.cls for c in cands if c.cls and own & self.ancestors(c.cls)}
                    pick = [c for c in cands if c.cls in own]
                    if pick:
                        out.extend(pick)
                        continue
                    kinds = {'member'}  # a type with no such method of ours (a library type): any method
                if kinds == {'free'} and fn.cls:
                    # C++ lookup: an unqualified call in a method finds the class's and its bases' members first.
                    own = {fn.cls} | self.ancestors(fn.cls)
                    pick = [c for c in cands if c.cls in own]
                    if pick:
                        out.extend(pick)
                        continue
                for c in cands:
                    for k in kinds:
                        if (k == 'member' and c.cls) or (k == 'free' and (not c.cls or c.cls == fn.cls)) or \
                                (k == 'ctor' and c.cls == nm) or (k == 'dtor' and '~' + c.cls == nm) or (k.startswith('q:') and (c.cls == k[2:] or c.ns == k[2:])):
                            pick.append(c)
                            break
                if not pick:  # `Base::F(` of a class that inherits F: the bases' F (C++ qualified lookup)
                    qs = [k[2:] for k in kinds if k.startswith('q:')]
                    pick = [c for c in cands if c.cls and any(c.cls in self.ancestors(q) for q in qs)]
                if not pick:  # `ns::F(` of a namespace the parser did not see: the free functions
                    pick = [c for c in cands if not c.cls and any(k.startswith('q:') for k in kinds)]
                # A free call prefers the caller's own namespace (adv::CastSpell over combat::CastSpell).
                if kinds == {'free'} and fn.ns:
                    pick = [c for c in pick if c.ns == fn.ns] or pick
                if pick:
                    cands = pick
                elif kinds in ({'ctor'}, {'dtor'}):
                    continue  # a local of a type with no constructor (destructor) of ours
            if len(cands) > 4:
                same = [c for c in cands if c.file == fn.file] or [c for c in cands if c.module == fn.module]
                if same:
                    cands = same
            out.extend(cands)
        return out


# ---------------------------------------------------------------- the audit

def tier(orig, a):
    n, unit = orig.label(a), orig.unit.get(a, '')
    short = n.split('::')[-1]
    if NET_NAME.search(n) or NET_UNIT.search(unit):
        return 6, 'net/debug'
    if SOUND_NAME.search(n) or SOUND_NAME.search(unit):
        return 5, 'sound/video'
    if UI_UNIT.search(unit) or UI_NAME.search(n):
        return 4, 'ui'
    parts = n.split('::')
    if len(parts) >= 2 and short == '~' + parts[-2]:
        return 4, 'destructor'
    if len(parts) >= 2 and short == parts[-2]:
        return 3, 'constructor'
    if INIT_NAME.search(short):
        return 1, 'init/clear'
    if WRITE_NAME.search(short):
        return 2, 'state write'
    return 3, 'logic'


MAX_DEPTH = int(os.environ.get('H3_AUDIT_DEPTH', '4'))


def audit(orig, src, explain=None):
    """explain: a GOG address; prints how each of its callees is covered (the reached function and the path)."""
    fn_claims = collections.defaultdict(list)
    for fn in src.funcs:
        for g in fn.claims:
            fn_claims[g].append(fn)
    mod_claims = collections.defaultdict(list)
    for mod, gs in src.module_claims.items():
        for g in gs:
            if g not in fn_claims:
                mod_claims[g].append(mod)
    ported_anywhere = set(fn_claims) | set(mod_claims)
    rows, marked, ports, hosted, covered_via = [], [], [], [], []
    for g in sorted(ported_anywhere):
        if orig.ignored(g):
            continue
        covered, marks, stub = set(), {}, False
        mentions, inlined, hosts, reached_calls = {}, {}, {}, set()
        covers = {}
        if g in fn_claims:
            port, level = list(fn_claims[g]), 'function'
            mods = set()
            # A virtual of a host interface (a default body in the class): its overrides are the port too. Only methods
            # that claim no other original: a same-named method porting something else (combat's Sim::CastSpell next
            # to advManager::castSpell's HumanTurn::CastSpell) is another port, not an override.
            for f in fn_claims[g]:
                cands = src.by_name.get(f.name, [])
                if '::' in f.qname and 1 < len(cands) <= 6:
                    port += [c for c in cands if '::' in c.qname and c.qname != f.qname and c not in port and
                             (not c.claims or g in c.claims)]
        else:
            mods = set(mod_claims[g])
            port, level = [f for m in mods for f in src.module_funcs[m]], 'module'
            for m in mods:
                covered |= src.module_claims[m]
                for k, v in src.module_marks[m].items():
                    marks.setdefault(k, v)
                for k, v in src.module_hosts[m].items():
                    hosts.setdefault(k, v)
        direct = set(orig.calls.get(g, []))
        # Breadth first, at most MAX_DEPTH calls from the port: a port calls its callee's port directly or through a
        # few helpers; longer chains are artefacts of the by-name resolution (`x.ProcessMessage(` reaches every
        # class's ProcessMessage) and gave false credit (advManager::castSpell's samples through the combat screen).
        seen, todo = set(), collections.deque((f, 0) for f in port)
        port_ids = {id(f) for f in port}
        reached_modules = set(mods)
        parent, how = {}, {}  # id(fn) -> the function it was reached from; callee -> what covers it
        while todo:
            fn, depth = todo.popleft()
            if id(fn) in seen:
                continue
            seen.add(id(fn))
            reached_modules.add(fn.module)
            covered |= fn.claims
            if explain == g:
                for c in fn.claims:
                    how.setdefault(c, fn)
            if fn.claims and g not in fn.claims and id(fn) not in port_ids and (
                    fn.claims & direct or not any(set(orig.calls.get(x, [])) & direct for x in fn.claims)):
                continue  # a port of another original: its own callees are its own audit
            # (a port of an original that GOG inlines here, not a direct callee, is walked through like a helper: one
            # whose own callees are callees of this original too. Before 2026-11-30 every port of a non-callee was
            # walked through, so a port reaching any unrelated port that plays a sample got the sample's credit:
            # doEventResource's launchSample, the resource pickup's sound, was hidden that way.)
            # A plain comment naming a callee gives no credit any more (the strict rule, 2026-11-30); it is kept to
            # tell the newly exposed rows (`rule` strict) from the old ones.
            for k, v in fn.mentions.items():
                mentions.setdefault(k, v)
            for k, v in fn.inlined.items():
                inlined.setdefault(k, v)
            for k, v in fn.hosts.items():
                hosts.setdefault(k, v)
            for k, v in fn.covers.items():
                covers.setdefault(k, v)
            reached_calls |= fn.calls
            for nm in fn.calls:
                covered |= src.hooks.get(nm, set())
                if explain == g:
                    for c in src.hooks.get(nm, set()):
                        how.setdefault(c, (fn, 'callback ' + nm))
            for k, v in fn.marks.items():
                marks.setdefault(k, v)
            if id(fn) in port_ids and fn.stub and level == 'function':
                stub = True
            if depth >= MAX_DEPTH:
                continue
            for c in src.callees(fn):
                if id(c) not in seen:
                    parent.setdefault(id(c), fn)
                    todo.append((c, depth + 1))
        if explain == g:
            print('%s %s: port %s' % (hexa(g), orig.label(g), ', '.join(f.qname for f in port[:5])))
            for c in dict.fromkeys(orig.calls.get(g, [])):
                if orig.ignored(c):
                    continue
                h = how.get(c)
                if isinstance(h, tuple):
                    fn, what = h
                else:
                    fn, what = h, 'claimed'
                if fn is None:
                    state = ('implicit' if c in orig.implicit else 'module comment' if c in covered else
                             'marked' if c in marks else 'host: ' + hosts[c][0] if c in hosts else
                             'covers: ' + ' -> '.join(covers[c][0]) if c in covers else
                             'inlined comment' if c in inlined else 'comment only' if c in mentions else 'missing')
                    print('  %s %-40s %s' % (hexa(c), orig.label(c)[:40], state))
                    continue
                chain, f = [], fn
                while f is not None and len(chain) < 12:
                    chain.append('%s (%s:%d)' % (f.qname, f.file, f.line))
                    f = parent.get(id(f))
                print('  %s %-40s %s by %s' % (hexa(c), orig.label(c)[:40], what, ' <- '.join(chain)))
        if level == 'function':
            primary = min(port, key=lambda f: (g not in f.claims, len(f.claims), f.file, f.line))
            who, where = primary.qname, '%s:%d' % (primary.file, primary.line)
            # `claims` 0: a function the virtual-override expansion above added without a comment of its own on this
            # address (a same-named function: valueOfTown's Eval::Town pulled in ScreenWorld::Town and
            # TownManager::Town); branch_coverage.py takes the tier from a claiming row.
            for f in port:
                ports.append((g, level, f.qname, '%s:%d' % (f.file, f.line), 1 if g in f.claims else 0))
        else:
            m = sorted(mods)[0]
            who, where = 'module ' + m, src.module_where[(m, g)]
            for m in sorted(mods):
                ports.append((g, level, 'module ' + m, src.module_where[(m, g)], 1))
        for c in dict.fromkeys(orig.calls.get(g, [])):
            if c == g or orig.ignored(c) or c in covered or c in orig.implicit:
                continue
            tr, kind = tier(orig, c)
            if c in inlined and tr != 5:
                continue  # written out in the port (`Inlined here: ...`)
            row = {
                'tier': tr, 'kind': kind, 'level': level, 'our_function': who, 'file': where,
                'original': hexa(g), 'original_name': orig.label(g),
                'callee': hexa(c), 'callee_eng': hexa(orig.gog2eng[c]) if c in orig.gog2eng else '',
                'callee_name': orig.label(c), 'rule': '',
            }
            if c in covers:
                chain, text = covers[c]
                broken = check_chain(src, chain, c, reached_calls)
                if not broken:
                    row['why'] = text
                    covered_via.append(row)
                    continue
                row['status'] = 'covers'
                row['rule'] = 'covers'
                row['why'] = ('covers chain %s: %s; %s' % (' -> '.join(chain), broken, text))[:220]
                rows.append(row)
                continue
            if c in hosts:
                cb, text = hosts[c]
                exists = cb in src.by_name or cb in src.hook_names
                if exists and cb in reached_calls:
                    row['why'] = text
                    hosted.append(row)
                    continue
                row['status'] = 'host'
                row['rule'] = 'host'
                row['why'] = ('host callback %s %s: %s' % (
                    cb, 'is not called from this port' if exists else 'does not exist', text))[:220]
                rows.append(row)
                continue
            note = ''
            if c in mentions or c in inlined:
                # Covered before by a comment alone: newly exposed by the strict rule.
                row['rule'] = 'strict'
                if c in mentions:
                    note = 'named only in a comment at %s:%d' % mentions[c]
                else:
                    note = 'an `inlined` comment cannot stand for a sound/video call: %s' % inlined[c][:80]
            if c in marks:
                row['why'] = marks[c]
                marked.append(row)
            elif stub:
                row['why'] = 'the port is marked as a stub'
                marked.append(row)
            elif c in ported_anywhere:
                at = fn_claims[c][0].qname if c in fn_claims else 'module ' + mod_claims[c][0]
                homes = {f.module for f in fn_claims[c]} if c in fn_claims else set(mod_claims[c])
                if homes & reached_modules:
                    row['status'] = 'near'
                    row['why'] = 'ported as %s; this port reaches that module but not the function' % at
                else:
                    row['status'], row['why'] = 'unreached', 'ported as %s, not reached from this port' % at
                rows.append(row)
            elif c in src.all_mentions:
                rel, ln = src.all_mentions[c][0]
                row['status'], row['why'] = 'mentioned', 'only named in a comment at %s:%d' % (rel, ln)
                rows.append(row)
            else:
                row['status'], row['why'] = 'unported', 'not ported anywhere'
                rows.append(row)
            if note and 'status' in row:
                row['why'] = note + '; ' + row['why']
    order = {'unreached': 0, 'unported': 1, 'near': 2, 'mentioned': 3, 'host': 4, 'covers': 5}
    lv = {'function': 0, 'module': 1}
    rows.sort(key=lambda r: (r['tier'], order[r['status']], lv[r['level']], r['file'], r['original'], r['callee']))
    marked.sort(key=lambda r: (r['file'], r['original'], r['callee']))
    hosted.sort(key=lambda r: (r['file'], r['original'], r['callee']))
    marked += hosted  # done by the host through a callback the port calls (`host:`)
    covered_via.sort(key=lambda r: (r['file'], r['original'], r['callee']))
    return rows, marked, ports, fn_claims, mod_claims, covered_via


def check_chain(src, chain, callee, reached_calls):
    """'' when a `covers:` chain holds: its first link is called from the port's reach, each link calls the next, and
    the last link claims the callee (or is a callback member standing for it); else what breaks."""
    names = [x.split('::')[-1] for x in chain]
    if names[0] not in reached_calls:
        return '%s is not called from this port' % chain[0]
    for a, b in zip(names, names[1:]):
        fa = src.by_name.get(a, [])
        if not fa:
            return '%s is no function of ours' % a
        if not any(b in f.calls for f in fa):
            return '%s does not call %s' % (a, b)
    last = names[-1]
    if callee in src.hooks.get(last, set()):
        return ''
    fl = src.by_name.get(last, [])
    if not fl:
        return '%s is no function of ours' % last
    if not any(callee in f.claims for f in fl):
        return '%s does not claim the callee' % last
    return ''


FIELDS = ['tier', 'kind', 'status', 'level', 'our_function', 'file', 'original', 'original_name', 'callee',
          'callee_eng', 'callee_name', 'rule', 'why']


def write_csv(path, rows, fields):
    with open(path, 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=fields, extrasaction='ignore', lineterminator='\n')
        w.writeheader()
        for r in rows:
            w.writerow(r)


def key(r):
    return r['original'] + ' ' + r['callee']


def write_summary(path, src, rows, marked, fn_claims, mod_claims, top):
    by_tier = collections.Counter((r['tier'], r['kind'], r['status']) for r in rows)
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Call-graph audit summary\n\n')
        f.write('Generated by `tools/scripts/callgraph_audit.py`; the convention and the triage are in '
                '`re/notes/audit.md`.\n\n')
        f.write('- original functions attributed to our code: %d (to a function: %d, to a whole module only: %d)\n'
                % (len(fn_claims) + len(mod_claims), len(fn_claims), len(mod_claims)))
        f.write('- our functions: %d, of them claiming an original: %d\n' % (
            len(src.funcs), sum(1 for x in src.funcs if x.claims)))
        f.write('- missing calls (unmarked): %d; marked deliberate gaps: %d\n\n' % (len(rows), len(marked)))
        f.write('| tier | kind | status | rows |\n|---|---|---|---|\n')
        for k in sorted(by_tier):
            f.write('| %d | %s | %s | %d |\n' % (k[0], k[1], k[2], by_tier[k]))
        f.write('\nStatus: `unreached` = the callee is ported but this port does not reach it (the likeliest real '
                'omission), `mentioned` = only named in some other comment, `unported` = not ported at all.\n')
        f.write('\n## Top %d (tiers 1-2, function-level ports first)\n\n' % top)
        f.write('| tier | status | our function | original | callee |\n|---|---|---|---|---|\n')
        for r in [r for r in rows if r['tier'] <= 2][:top]:
            f.write('| %d | %s | `%s` %s | %s %s | %s %s |\n' % (
                r['tier'], r['status'], r['our_function'], r['file'], r['original'], r['original_name'],
                r['callee'], r['callee_name']))


def main():
    ap = argparse.ArgumentParser()
    here = os.path.dirname(os.path.abspath(__file__))
    ap.add_argument('--root', default=os.path.normpath(os.path.join(here, '..', '..')))
    ap.add_argument('--decomp', default=None)
    ap.add_argument('--out', default=None, help='output folder (default <root>/re/audit)')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--update-baseline', action='store_true')
    ap.add_argument('--top', type=int, default=80)
    ap.add_argument('--explain', default=None, help='a GOG address: how each of its callees is covered')
    a = ap.parse_args()
    root = a.root.replace('\\', '/')
    decomp = a.decomp
    if decomp is None:
        # The clone is git-ignored: in a worktree it lives in the main checkout.
        for cand in (root + '/Reference/homm3-decomp-src', root + '/../../../Reference/homm3-decomp-src'):
            if os.path.isdir(cand):
                decomp = cand
                break
    orig = Original(root, decomp)
    src = Sources(orig, root, ['src/h3', 'src/app'])
    rows, marked, ports, fn_claims, mod_claims, covered_via = audit(orig, src,
                                                                    int(a.explain, 16) if a.explain else None)
    if a.explain:
        return 0
    out = (a.out or root + '/re/audit').replace('\\', '/') + '/'
    os.makedirs(out, exist_ok=True)
    write_csv(out + 'missing_calls.csv', rows, FIELDS)
    write_csv(out + 'marked_calls.csv', marked, [f for f in FIELDS if f != 'status'])
    write_csv(out + 'covered_via.csv', covered_via, [f for f in FIELDS if f not in ('status', 'rule')])
    with open(out + 'ports.csv', 'w', newline='', encoding='utf-8') as f:
        w = csv.writer(f, lineterminator='\n')
        w.writerow(['original', 'original_eng', 'original_name', 'level', 'our_function', 'file', 'claims'])
        for g, level, who, where, claims in sorted(ports):
            w.writerow([hexa(g), hexa(orig.gog2eng[g]) if g in orig.gog2eng else '', orig.label(g), level, who,
                        where, claims])
    write_summary(out + 'summary.md', src, rows, marked, fn_claims, mod_claims, a.top)
    print('originals attributed: %d to functions (%d by name), %d to modules only; our functions %d; '
          'missing calls %d, marked %d, covered via a chain %d' % (
              len(fn_claims), src.name_attached, len(mod_claims), len(src.funcs), len(rows), len(marked),
              len(covered_via)))
    tiers = collections.Counter((r['tier'], r['kind'], r['status']) for r in rows)
    for k in sorted(tiers):
        print('  tier %d %-12s %-10s %d' % (k[0], k[1], k[2], tiers[k]))
    base_path = root + '/re/audit/baseline.csv'
    if a.update_baseline:
        # rule: where an accepted row came from. `old` = in the baseline before the strict rule (2026-11-30);
        # `strict` = a comment named the callee (no credit any more); `reach` = the narrowed call resolution exposed
        # it; `host` = a `host:` marker whose callback is missing or not called; `later` = accepted afterwards.
        # A row keeps the rule it had; the P1 triage (re/notes/parity-p1.md) works down the non-`old` rows.
        prev = {}
        if os.path.exists(base_path):
            for r in csv.DictReader(open(base_path, encoding='utf-8')):
                prev[r['original'] + ' ' + r['callee']] = r.get('rule') or 'old'
        first = not any(v != 'old' for v in prev.values())
        with open(base_path, 'w', newline='', encoding='utf-8') as f:
            w = csv.writer(f, lineterminator='\n')
            w.writerow(['original', 'callee', 'original_name', 'callee_name', 'tier', 'rule'])
            for r in sorted(rows, key=key):
                rule = prev.get(key(r)) or r.get('rule') or ('reach' if first else 'later')
                w.writerow([r['original'], r['callee'], r['original_name'], r['callee_name'], r['tier'], rule])
        print('baseline written: %d rows' % len(rows))
    if a.check:
        if not os.path.exists(base_path):
            print('no baseline: run with --update-baseline first')
            return 1
        known = {r['original'] + ' ' + r['callee'] for r in csv.DictReader(open(base_path, encoding='utf-8'))}
        new = [r for r in rows if key(r) not in known]
        if new:
            print('\nFAIL: %d missing call(s) not in the baseline. Port the call, or mark the gap at the port '
                  '(re/notes/audit.md), then rerun:' % len(new))
            for r in new:
                print('  %s %s (%s %s) -> %s %s [%s, %s]' % (r['file'], r['our_function'], r['original'],
                                                             r['original_name'], r['callee'], r['callee_name'],
                                                             r['kind'], r['status']))
            return 1
        gone = len(known - {key(r) for r in rows})
        print('check passed: no new missing calls (%d baseline rows are now covered or marked)' % gone)
    return 0


if __name__ == '__main__':
    sys.exit(main())

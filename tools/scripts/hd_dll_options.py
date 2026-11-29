"""Ties every injection of the patcher dump to the setting that makes the plugin install it.

The plugins install their patches with patcher_x86 (PatcherInstance methods: WriteHiHook, WriteLoHook, WriteDword,
WriteHexPatch, ...) from a few installer functions, each group under a condition on a setting read just before, e.g.

    puVar2 = (uint *)FUN_01004b30("HD.UI.Ext.CombatMgr");      // HdCommon_Get
    if ((*puVar2 & 2) != 0) {
      (**(code **)(*DAT_01119bbc + 0x1c))(DAT_01119bbc,0x493f10,1,1,1,FUN_010b4570);   // WriteHiHook
      ...

The input is the Ghidra pseudocode of every DLL function whose instructions hold an injection address
(tools/scripts/ghidra/ExportDllExeRefs.java selects them, DecompileFunction.java prints them; both run on copies of the
DLLs in a Ghidra project of their own). The parser follows the block structure of the pseudocode: the stack of
enclosing conditions, the variables and globals that hold a setting's value (assigned from a call with the setting's
name as its argument), the patcher instances (created from the instance name, "HD.TE" etc.) and the installer
functions called under a condition (their patches inherit it).

Output: re/patchmap/hd_option_map.csv — address, module (patcher instance), dll, installer function, call (the
patcher method offset or the helper), condition (settings substituted; "" = installed unconditionally), and the
condition with the called-from path.

Usage: python -I tools/scripts/hd_dll_options.py <repo root> <dir with <dll>.<n>.c files>
"""
import collections
import csv
import glob
import os
import re
import sys

FUNC_HDR = re.compile(r'^// (\S+) @ ([0-9a-f]{8})$')
# A setting name: HD Mod's shared variables ("HD.UI.Ext.SpellBook"), launcher keys, SoD_SP's ini keys.
SETTING = re.compile(r'"((?:HD\+?|UI|Fix|Misc|Sys|Graphics|Sound|HotA)\.[A-Za-z0-9_.+]+)"')
ASSIGN_CALL = re.compile(r'^\s*(\w+)\s*=\s*(?:\([^()]*\))?\s*(\w+)\(([^;]*)\);')
ASSIGN = re.compile(r'^\s*(\*?\w+(?:\[\w+\])?)\s*=\s*(.+);')
CALL_FUN = re.compile(r'\b(FUN_[0-9a-f]{8}|LAB_[0-9a-f]{8})\b')
ADDR = re.compile(r'(?:&?(?:DAT|LAB|PTR|FUN|BYTE|switchD|caseD)_00([0-9a-f]{6})\b|0x00?([4-6][0-9a-f]{5})\b)')
PATCH_CALL = re.compile(r'\(\*\*\(code \*\*\)\(?\*(\w+)(?: \+ (0x[0-9a-f]+|\d+))?\)?\)\((\w+),\s*([^,)]+)')
HELPER_CALL = re.compile(r'\b(FUN_[0-9a-f]{8})\((\w+),\s*([^,)]+)')
HANDLER = re.compile(r'\b(?:FUN|LAB)_((?:0|1)[0-9a-f]{7})\b')
INSTANCE = re.compile(r'^\s*(\w+)\s*=\s*\([^)]*\)\(\*\*\(code \*\*\)\*\w+\)\(\w+,\s*"([^"]+)"\)')


def parse_file(path, dll, patch_addrs, modules):
    """Yields per function: list of (address, instance var, call, condition list), calls (callee, conditions)."""
    funcs = {}
    cur = None
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.rstrip('\n')
        m = FUNC_HDR.match(line)
        if m:
            cur = {'name': m.group(1), 'entry': m.group(2), 'patches': [], 'calls': [], 'stack': [], 'vars': {},
                   'inst': {}, 'pending': None}
            funcs[m.group(2)] = cur
            continue
        if cur is None:
            continue
        s = line.strip()
        vars_ = cur['vars']
        # Instances: X = (...)(**(code **)*patcher)(patcher,"HD.TE")
        mi = INSTANCE.match(line)
        if mi and mi.group(2) in modules:
            cur['inst'][mi.group(1)] = mi.group(2)
        # Setting values: v = f("HD.X") / v = *w / DAT = v.
        ma = ASSIGN.match(line)
        if ma:
            lhs, rhs = ma.group(1), ma.group(2)
            ms = SETTING.search(rhs)
            if ms and '(' in rhs:
                vars_[lhs] = ms.group(1)
            else:
                rv = rhs.strip()
                key = vars_.get(rv) or (vars_.get(rv[1:]) and '*' + vars_.get(rv[1:]) if rv.startswith('*') else None)
                if key:
                    vars_[lhs] = key.lstrip('*')
                elif lhs in vars_ and lhs not in cur['inst']:
                    del vars_[lhs]
        cond = None
        if s.startswith('if (') or s.startswith('} else if (') or s.startswith('else if ('):
            cond = s[s.index('if (') + 3:]
            cond = cond[:cond.rfind(')') + 1] if cond.endswith('{') or cond.endswith(')') else cond
        elif s.startswith('while (') or s.startswith('for (') or s.startswith('switch') or s.startswith('do {'):
            cond = '<loop>'
        # Block structure: Ghidra prints "if (c) {", "}", "else {", "do {", "} while (c);", "case n:" etc.
        opens = s.count('{')
        closes = s.count('}')
        for _ in range(closes):
            if cur['stack']:
                last = cur['stack'].pop()
                cur['pending'] = last
        if s.startswith('else') or s.startswith('} else'):
            prev = cur['pending']
            neg = '!(' + prev + ')' if prev and prev not in ('<loop>', '') else ''
            if cond and cond != '<loop>':
                neg = (neg + ' && ' if neg else '') + subst(cond, vars_)
            for _ in range(opens):
                cur['stack'].append(neg)
        else:
            for i in range(opens):
                cur['stack'].append(subst(cond, vars_) if cond and cond != '<loop>' and i == 0 else '')
        conds = [c for c in cur['stack'] if c]  # Ghidra puts no patch call on a brace-less "if (c) goto ...;" line
        # Patch calls.
        # The handler: the last DLL function named in the call's arguments (WriteHiHook(..., handler)).
        handlers = HANDLER.findall(line)
        handler = handlers[-1] if len(handlers) > 1 or (handlers and not HELPER_CALL.search(line)) else ''
        for mp in PATCH_CALL.finditer(line):
            a = to_addr(mp.group(4))
            if a in patch_addrs:
                cur['patches'].append((a, cur['inst'].get(mp.group(3), vars_.get(mp.group(3), '')), mp.group(2) or '+0',
                                       list(conds), handler))
        for mh in HELPER_CALL.finditer(line):
            a = to_addr(mh.group(3))
            if a in patch_addrs:
                cur['patches'].append((a, cur['inst'].get(mh.group(2), ''), mh.group(1), list(conds), handler))
        for mc in CALL_FUN.finditer(line):
            cur['calls'].append((mc.group(1)[4:], list(conds)))
    return funcs


def to_addr(tok):
    tok = tok.strip().lstrip('&').strip()
    m = re.match(r'^(?:\(\w+ \*?\))?(?:0x([0-9a-f]+)|(?:DAT|LAB|PTR|FUN|BYTE)_([0-9a-f]{8}))', tok)
    if not m:
        return None
    return int(m.group(1) or m.group(2), 16)


def subst(cond, vars_):
    out = cond
    for v, k in sorted(vars_.items(), key=lambda kv: -len(kv[0])):
        out = re.sub(r'\*\s*\(\w+ \*\)' + re.escape(v) + r'\b', '[' + k + ']', out)
        out = re.sub(r'\*' + re.escape(v) + r'\b', '[' + k + ']', out)
        out = re.sub(r'(?<![\w*])' + re.escape(v) + r'\b', '[' + k + ']', out)
    return out


def main(root, decdir):
    pr = list(csv.DictReader(open(root + '/re/patchmap/hd_sodsp_patches.csv', encoding='utf-8')))
    patch_addrs = {int(r['address'], 16) for r in pr}
    modules = {r['module'] for r in pr}
    rows = []
    for dll in sorted({os.path.basename(p).rsplit('.', 2)[0] for p in glob.glob(decdir + '/*.[0-9].c')}):
        funcs = {}
        for p in sorted(glob.glob(decdir + '/' + dll + '.[0-9].c')):
            funcs.update(parse_file(p, dll, patch_addrs, modules))
        # Callers' conditions: a function called from another one under a condition inherits it.
        callers = collections.defaultdict(list)
        for f in funcs.values():
            for callee, conds in f['calls']:
                if callee in funcs and callee != f['entry']:
                    callers[callee].append((f['entry'], conds))

        def inherited(entry, seen):
            if entry in seen or not callers.get(entry):
                return [([], [])]
            out = []
            for caller, conds in callers[entry]:
                for path, cc in inherited(caller, seen | {entry}):
                    out.append((path + [caller], cc + conds))
            return out[:8]

        for f in funcs.values():
            inh = inherited(f['entry'], set())
            for a, inst, call, conds, handler in f['patches']:
                own = ' && '.join(conds)
                full = sorted({' && '.join(cc + conds) for _, cc in inh})
                paths = sorted({'>'.join(p) for p, _ in inh if p})
                rows.append({'address': '0x%08x' % a, 'module': inst, 'dll': dll, 'installer': f['entry'],
                             'call': call, 'handler': handler, 'condition': own, 'effective_condition': ' || '.join(
                                 '(' + c + ')' if c else '1' for c in full),
                             'called_from': ' '.join(paths)})
    rows.sort(key=lambda r: (r['address'], r['dll']))
    out = root + '/re/patchmap/hd_option_map.csv'
    with open(out, 'w', newline='', encoding='utf-8') as fo:
        w = csv.DictWriter(fo, list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
    # Coverage of the dump.
    have = collections.defaultdict(set)
    for r in rows:
        have[r['address']].add(r['module'])
    hit = sum(1 for r in pr if r['module'] in have.get(r['address'], ()) or '' in have.get(r['address'], ()))
    any_ = sum(1 for r in pr if r['address'] in have)
    print(len(rows), 'install sites ->', out)
    print('dump injections with an install site of the same module:', hit, '/', len(pr), ' any module:', any_)
    per = collections.Counter(r['module'] for r in pr if not (r['module'] in have.get(r['address'], ()) or '' in have.get(r['address'], ())))
    print('not found by module:', dict(per.most_common()))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])

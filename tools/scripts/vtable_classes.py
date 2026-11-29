"""Game classes by vftable: the list of tables, who writes them (constructors/destructors) and the inheritance hierarchy.

Step 1: python -I vtable_classes.py list <Heroes3.exe> <h3api_symbols_rus.csv> <out_dir>
  vftable — all addresses that the code writes into an object as a vftable (MOV dword ptr [reg(+disp)], imm32 -> code pointer),
  plus the known H3API labels. The tables lie back to back (there is no RTTI): end = start of the next one.
  Output: vftables.csv (address, slots, h3api_class, slot0..), vftables.txt (addresses for Ghidra).
Step 2 (after ExportVtableWriters.java): python -I vtable_classes.py analyze <out_dir>
  Writing functions: in a constructor the base table is written before the class table (the base is constructed first),
  in a destructor, later. A chain of writes of different vftables to the same operand ([ESI], [EAX+0x30]) in one function
  gives base -> derived pairs; votes are collected over all functions. Slot check: the derived class is not shorter than the base, and some
  of the base's slots (non-overridden methods) match. Output: classes.csv, hierarchy.txt.
"""
import collections, csv, json, os, re, struct, sys

def load_exe(path):
    b = open(path, 'rb').read(); pe = struct.unpack_from('<I', b, 0x3c)[0]
    n = struct.unpack_from('<H', b, pe + 6)[0]; opt = struct.unpack_from('<H', b, pe + 20)[0]
    secs = []
    for i in range(n):
        o = pe + 24 + opt + 40 * i
        vs, va, rs, ro = struct.unpack_from('<IIII', b, o + 8)
        secs.append((0x400000 + va, max(vs, rs), ro))
    def rd(a):
        for va, sz, ro in secs:
            if va <= a < va + sz and ro + a - va + 4 <= len(b): return struct.unpack_from('<I', b, ro + a - va)[0]
    return b, rd

CODE = (0x401000, 0x639000)
is_code = lambda v: v is not None and CODE[0] <= v < CODE[1]

mode, args = sys.argv[1], sys.argv[2:]
if mode == 'list':
    exe, syms, out = args
    b, rd = load_exe(exe)
    known = {int(r['address'], 16): r['name'].replace('::vftable', '')
             for r in csv.DictReader(open(syms, encoding='utf-8')) if r['kind'] == 'vtable'}
    written = set()
    pat = re.compile(rb'\xC7[\x00-\x03\x06\x07]|\xC7[\x40-\x43\x46\x47].|\xC7[\x80-\x83\x86\x87]....', re.S)
    for m in pat.finditer(b):
        if m.end() + 4 > len(b): continue
        imm = struct.unpack_from('<I', b, m.end())[0]
        if 0x639000 <= imm < 0x700000 and is_code(rd(imm)): written.add(imm)
    starts = sorted(written | set(known))
    rows = []
    for i, a in enumerate(starts):
        nxt = starts[i + 1] if i + 1 < len(starts) else a + 4096
        slots = []
        while a + 4 * len(slots) < nxt and is_code(rd(a + 4 * len(slots))): slots.append(rd(a + 4 * len(slots)))
        rows.append(dict(address=f'0x{a:08x}', slots=len(slots), h3api_class=known.get(a, ''),
                         written=a in written, slot_funcs=' '.join(f'{s:08x}' for s in slots)))
    with open(os.path.join(out, 'vftables.csv'), 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys())); w.writeheader(); w.writerows(rows)
    open(os.path.join(out, 'vftables.txt'), 'w').write('\n'.join(r['address'] for r in rows) + '\n')
    c = collections.Counter(r['slots'] for r in rows)
    print(len(rows), 'vftables (', len(written), 'written by code,', len(known), 'H3API labels,',
          len(set(known) - written), 'labels never written ); slot histogram:', sorted(c.items())[:12], '...')

elif mode == 'analyze':
    out = args[0]
    vt = {int(r['address'], 16): r for r in csv.DictReader(open(os.path.join(out, 'vftables.csv'), encoding='utf-8'))}
    slots = {a: [int(x, 16) for x in r['slot_funcs'].split()] for a, r in vt.items()}
    def to_addr(x):
        return int(x, 16) if re.fullmatch(r'[0-9a-fA-F]{6,8}', x) else -1  # EXTERNAL:... -> -1
    funcs = {}
    for l in open(os.path.join(out, 'vtable_writes.jsonl'), encoding='utf-8'):
        j = json.loads(l); funcs[int(j['func'], 16)] = j
    # Destructors: slot 0 of every vftable (vDestroy / scalar deleting dtor) and the bodies they call for this.
    dtor = {s[0] for s in slots.values() if s}
    for f in list(dtor):
        for e in funcs.get(f, {}).get('events', []):
            if e['t'] == 'C' and e['obj'] == 'THIS' and e['off'] == 0: dtor.add(to_addr(e['to']))

    memo = {}
    def this_seq(f, depth=0):
        """Sequence of vftables that function f (including its calls) writes into its this+off: {off: [vt...]}."""
        if f in memo: return memo[f]
        memo[f] = {}
        res = collections.defaultdict(list)
        if depth < 6:
            for e in funcs.get(f, {}).get('events', []):
                if e['obj'] != 'THIS' or e['off'] < 0: continue
                if e['t'] == 'W': res[e['off']].append(int(e['vt'], 16))
                else:
                    for off, seq in this_seq(to_addr(e['to']), depth + 1).items(): res[e['off'] + off].extend(seq)
        memo[f] = dict(res)
        return memo[f]

    votes = collections.defaultdict(lambda: collections.Counter())
    examples = {}
    for f, j in funcs.items():
        objs = collections.defaultdict(list)   # (obj, off) -> [vt...] with calls expanded
        for e in j['events']:
            if e['obj'] == '?' or e['off'] < 0: continue
            if e['t'] == 'W': objs[(e['obj'], e['off'])].append(int(e['vt'], 16))
            else:
                for off, seq in this_seq(to_addr(e['to'])).items(): objs[(e['obj'], e['off'] + off)].extend(seq)
        for (obj, off), seq in objs.items():
            seq = [v for i, v in enumerate(seq) if i == 0 or seq[i - 1] != v]
            if len(seq) < 2: continue
            rev = obj == 'THIS' and f in dtor
            if rev: seq = seq[::-1]
            for i in range(len(seq) - 1):
                key = (seq[i], seq[i + 1])
                # The derived class is not shorter than the base: when lengths differ, the slot count sets the direction (the function could be
                # a destructor that did not get into the list, and then the write order is reversed).
                if len(slots.get(key[0], [])) > len(slots.get(key[1], [])): key = (key[1], key[0])
                votes[key]['dtor' if rev else 'ctor'] += 1
                examples.setdefault(key, f'0x{f:08x}')
    # The base of a derived class is the pair with the most votes; opposite votes are counted as a conflict.
    parent = {}
    for (b, d), c in votes.items():
        if b == d: continue
        n = sum(c.values()) - sum(votes.get((d, b), {}).values())
        if n <= 0: continue
        if d not in parent or n > parent[d][1]: parent[d] = (b, n, dict(c))
    # Breaking cycles: the edge with the smaller margin is removed.
    for d in list(parent):
        seen, x = [], d
        while x in parent and x not in seen: seen.append(x); x = parent[x][0]
        if x in seen:
            cyc = seen[seen.index(x):]
            weakest = min(cyc, key=lambda y: parent[y][1])
            parent.pop(weakest, None)
    def shared(b, d):
        sb, sd = slots.get(b, []), slots.get(d, [])
        return sum(1 for i in range(min(len(sb), len(sd))) if sb[i] == sd[i])
    # Missing links. With an inlined base constructor/destructor, MSVC drops the intermediate vfptr write
    # (it is overwritten immediately), so the chain gives the nearest OBSERVABLE ancestor, not necessarily the direct base.
    # For H3API classes the direct base is taken from the H3API declaration if it lies between the found ancestor and the class
    # (or if no ancestor was found at all): H3DlgCaptionButton -> H3DlgDefButton, H3NetworkDlg -> H3ExtendedDlg.
    method = {d: 'chain' for d in parent}
    by_name = {r['h3api_class']: a2 for a2, r in vt.items() if r['h3api_class']}
    h3par = {}
    if len(args) > 1:
        for r in csv.DictReader(open(args[1], encoding='utf-8')):
            if r['offset'] == '0': h3par.setdefault(r['class'].replace('h3::', ''), r['base'].replace('h3::', ''))
    def h3_ancestors(name):
        out, x = [], h3par.get(name)
        while x: out.append(x); x = h3par.get(x)
        return out
    def chain_ancestors(x):
        out = []
        while x in parent: x = parent[x][0]; out.append(x)
        return out
    for d in sorted(vt):
        name = vt[d]['h3api_class']
        if not name: continue
        h3anc = [by_name[x] for x in h3_ancestors(name) if x in by_name]   # H3API ancestors that have a vftable
        if not h3anc: continue
        direct = h3anc[0]
        cur = parent.get(d, (None,))[0]
        if cur == direct: continue
        if cur is None or cur in h3anc[1:] or cur in chain_ancestors(direct):
            parent[d] = (direct, parent.get(d, (0, 0))[1], dict(parent.get(d, (0, 0, {}))[2], h3api_direct=True))
            method[d] = 'h3api' if cur is None else 'chain+h3api'
    rows = []
    for a in sorted(vt):
        p = parent.get(a)
        rows.append(dict(vtable=f'0x{a:08x}', slots=len(slots[a]), h3api=vt[a]['h3api_class'],
                         base=f'0x{p[0]:08x}' if p else '', base_h3api=vt[p[0]]['h3api_class'] if p and p[0] in vt else '',
                         method=method.get(a, '') if p else '', votes=json.dumps(p[2]) if p else '', margin=p[1] if p else '', example=examples.get((p[0], a), '') if p else '',
                         base_slots=len(slots.get(p[0], [])) if p else '', shared_slots=shared(p[0], a) if p else ''))
    with open(os.path.join(out, 'classes.csv'), 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys())); w.writeheader(); w.writerows(rows)
    kids = collections.defaultdict(list)
    for d, p in parent.items(): kids[p[0]].append(d)
    lines = []
    def show(a, dep):
        r = vt[a]; p = parent.get(a)
        lines.append('  ' * dep + f"0x{a:08x} [{len(slots[a])}] {r['h3api_class']}" + (f"   (votes {p[1]}, shared {shared(p[0], a)})" if p else ''))
        for k in sorted(kids[a]): show(k, dep + 1)
    roots = [a for a in sorted(vt) if a not in parent]
    for a in roots:
        if kids[a]: show(a, 0)
    lone = [a for a in roots if not kids[a]]
    lines.append(f'\n# {len(lone)} vftables without base or children:')
    lines += [f"0x{a:08x} [{len(slots[a])}] {vt[a]['h3api_class']}" for a in lone]
    open(os.path.join(out, 'hierarchy.txt'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')
    bad = [r for r in rows if r['base'] and (r['slots'] < r['base_slots'])]
    print(len(rows), 'vftables;', len(parent), 'with base;', sum(1 for a in roots if kids[a]), 'roots with children;',
          len(lone), 'standalone;', len(bad), 'links where derived has fewer slots than base;',
          len(dtor), 'destructor functions')

elif mode == 'plan':
    # Step 3: python -I vtable_classes.py plan <out_dir> <vtables_game.csv H3API> [class_bases.csv H3API]
    # Markup plan: class names (known from H3API, otherwise <nearest known ancestor>_<vftable address> / Class_<address>),
    # vftable labels and types, constructors (C::C), destructors (C::~C, slot 0 is C::vDestroy), methods in slots
    # (the slot name of a known ancestor or vfunc_<k>) with the ancestor's signatures. Output: game_classes_plan.csv, game_classes_signatures.csv.
    out, vg_path = args[0], args[1]
    vt = {int(r['address'], 16): r for r in csv.DictReader(open(os.path.join(out, 'vftables.csv'), encoding='utf-8'))}
    slots = {a: [int(x, 16) for x in r['slot_funcs'].split()] for a, r in vt.items()}
    cls = {int(r['vtable'], 16): r for r in csv.DictReader(open(os.path.join(out, 'classes.csv'), encoding='utf-8'))}
    parent = {a: int(r['base'], 16) for a, r in cls.items() if r['base']}
    known = {a: r['h3api_class'] for a, r in vt.items() if r['h3api_class']}
    game = collections.defaultdict(dict)   # H3API class -> slot -> vtables_game row
    for r in csv.DictReader(open(vg_path, encoding='utf-8')): game[r['class'].replace('h3::', '')][int(r['slot'])] = r
    # The slots of these classes are already marked up by ApplyH3ApiVtables (only classes with virtual methods declared in H3API).
    done_before = {a for a in known if known[a] in game}

    def ancestors(a):
        res, x = [], a
        while x in parent and parent[x] not in res: x = parent[x]; res.append(x)
        return res

    def known_anc(a):
        return next((x for x in ancestors(a) if x in known), None)

    # H3API bases without a vftable address (H3Manager, H3ResourceItem): an unnamed table gets the H3API class name
    # if all of its known direct descendants in H3API inherit exactly that class (and it is not yet taken by another table).
    h3par = {}
    if len(args) > 2:
        for r in csv.DictReader(open(args[2], encoding='utf-8')):
            # empty utility bases (H3Allocator, H3Uncopyable — size 1) are not counted
            if r['offset'] == '0' and int(r['base_size']) > 1: h3par.setdefault(r['class'].replace('h3::', ''), r['base'].replace('h3::', ''))
    taken = set(known.values())
    for a in sorted(vt):
        if a in known: continue
        kids = [d for d, b in parent.items() if b == a and d in known]
        bases_ = {h3par.get(known[d]) for d in kids}
        if kids and len(bases_) == 1:
            x = bases_.pop()
            if x and x not in taken: known[a] = x; taken.add(x); print('named by H3API base:', f'{a:#010x}', x, '<-', [known[d] for d in kids])
    # Manual class names (class_name_overrides.csv next to the output): by the H3API names of their constructors etc.
    ov_path = os.path.join(out, 'class_name_overrides.csv')
    if os.path.exists(ov_path):
        for r in csv.DictReader(open(ov_path, encoding='utf-8')):
            a = int(r['vtable'], 16)
            if a in vt and a not in known and r['name'] not in taken: known[a] = r['name']; taken.add(r['name'])
    name = {}
    for a in vt:
        if a in known: name[a] = known[a]
        else:
            k = known_anc(a)
            name[a] = f"{known[k] if k else 'Class'}_{a:08X}"

    # Manual slot names for bases whose table is described in H3API by a struct rather than by virtual methods
    # (slot_names.csv next to the output: H3Manager {start, stop, processMessage}, H3ResourceItem {vDestroy, ...}).
    manual = collections.defaultdict(dict)
    sn_path = os.path.join(out, 'slot_names.csv')
    if os.path.exists(sn_path):
        for r in csv.DictReader(open(sn_path, encoding='utf-8')): manual[r['class']][int(r['slot'])] = r['name']

    def slot_name(a, k):
        """Name and signature row of slot k: from the H3API class itself or from the nearest known ancestor."""
        for x in [a] + ancestors(a):
            # the slot must really exist in the ancestor's vftable in the exe (H3DlgBasePanel has 1 slot in the game, not 4)
            if k >= len(slots[x]) or x not in known: continue
            if k in game.get(known[x], {}): return game[known[x]][k]['method'], game[known[x]][k], known[x]
            if k in manual.get(known[x], {}): return manual[known[x]][k], None, known[x]
        return ('vDestroy' if k == 0 else f'vfunc_{k}'), None, None

    funcs = {}
    for l in open(os.path.join(out, 'vtable_writes.jsonl'), encoding='utf-8'):
        j = json.loads(l); funcs[int(j['func'], 16)] = j
    to_addr = lambda x: int(x, 16) if re.fullmatch(r'[0-9a-fA-F]{6,8}', x) else -1
    plan, sigs = [], []
    # 1. vftable
    for a in sorted(vt):
        plan.append(dict(kind='vtable', address=f'0x{a:08x}', name=f'{name[a]}::vftable', type=f'ptr[{len(slots[a])}]',
                         comment=f"vftable {name[a]} [{len(slots[a])}]" + (f", base {name[parent[a]]}" if a in parent else '')))
    # 2. Methods in slots: the owner is the most basic class in whose table the function sits in the same slot.
    occ = collections.defaultdict(list)
    for a, s_ in slots.items():
        for k, f in enumerate(s_): occ[f].append((a, k))
    slot0_owner = {}
    for f, lst in sorted(occ.items()):
        ks = {k for _, k in lst}
        if len(ks) != 1: continue                       # one function in different slots is a shared stub
        k = next(iter(ks))
        owners = [a for a, _ in lst if all(b == a or a in ancestors(b) for b, _ in lst)]
        if not owners: continue
        o = owners[0]
        if k == 0 and slot_name(o, 0)[0] == 'vDestroy': slot0_owner[f] = o
        if o in done_before: continue                    # H3API classes were marked up earlier (ApplyH3ApiVtables)
        meth, row, from_cls = slot_name(o, k)
        where = ' '.join(f'{name[a]}[{k}]' for a, _ in lst)
        plan.append(dict(kind='func', address=f'0x{f:08x}', name=f'{name[o]}::{meth}', type='method',
                         comment=f'virtual {name[o]}::{meth} (slot {k}' + (f', name from {from_cls}' if from_cls else '') + f'); in: {where}'))
        if row and row['ret']:
            args_ = row['args'].split('; ') if row['args'] else []
            sigs.append(dict(address=f'0x{f:08x}', name=f'{name[o]}::{meth}', eng_address='', convention='__thiscall',
                             ret=row['ret'], args='; '.join([f'h3::{from_cls}*'] + args_),
                             argnames='; '.join(['this'] + ['' for _ in args_]), nsites=0, conflict=False,
                             source=f'vftable slot {k}, signature of {from_cls}::{meth}'))
    # 3. Constructors and destructors. The role of a function is determined by the order inside it for this+0:
    #    a call that writes the base vfptr BEFORE its own write -> constructor (the base is constructed first);
    #    AFTER its own write -> destructor (the base is destroyed last). Slot 0 (vDestroy) is a destructor.
    #    Roles propagate through calls: from a destructor after its write, to destructors; from a constructor before the write, to
    #    constructors. A "leaf" (one write, no such calls) is a constructor only if it is called on a fresh
    #    object (the result of new or an object on the stack); otherwise the role is undetermined and the function is not named.
    named = {int(p_['address'], 16) for p_ in plan if p_['kind'] == 'func'}
    # Seed destructors: slot 0 only for families where it really is vDestroy (for H3Manager slot 0 is start).
    slot0 = set(occ_f for occ_f, lst in occ.items() if any(k == 0 and slot_name(v, 0)[0] == 'vDestroy' for v, k in lst))
    this_writes = {}
    for f, j in funcs.items():
        ws = [i for i, e in enumerate(j['events']) if e['t'] == 'W' and e['obj'] == 'THIS' and e['off'] == 0]
        if ws: this_writes[f] = ws

    def writer_calls(f):
        """(event index, called function) — calls on this+0 of functions that themselves write a vfptr into their own this."""
        return [(i, to_addr(e['to'])) for i, e in enumerate(funcs[f]['events'])
                if e['t'] == 'C' and e['obj'] == 'THIS' and e['off'] == 0 and to_addr(e['to']) in this_writes]

    role = {}
    for f, ws in this_writes.items():
        wc = writer_calls(f)
        if any(i > ws[0] for i, _ in wc): role[f] = 'dtor'
        elif any(i < ws[-1] for i, _ in wc): role[f] = 'ctor'
    for f in slot0:
        if f in this_writes or f in funcs: role[f] = 'dtor'
    changed = True
    while changed:
        changed = False
        for f, r in list(role.items()):
            if f not in funcs: continue
            ws = this_writes.get(f, [])
            for i, g in writer_calls(f):
                if g in role: continue
                if r == 'dtor' and (not ws or i > ws[0]): role[g] = 'dtor'; changed = True
                elif r == 'ctor' and ws and i < ws[-1]: role[g] = 'ctor'; changed = True
    fresh = set()
    for f, j in funcs.items():
        for e in j['events']:
            if e['t'] == 'C' and e['off'] == 0 and (e['obj'].startswith('R') or e['obj'] == 'STK'): fresh.add(to_addr(e['to']))
    for f, ws in this_writes.items():
        if f not in role and f in fresh: role[f] = 'ctor'
    undecided = 0
    for f, ws in sorted(this_writes.items()):
        if f in named or f in slot0: continue
        r = role.get(f)
        if r is None: undecided += 1; continue
        evs = funcs[f]['events']
        a = int(evs[ws[0] if r == 'dtor' else ws[-1]]['vt'], 16)
        if a not in vt: continue
        nm = name[a]
        if r == 'dtor':
            plan.append(dict(kind='func', address=f'0x{f:08x}', name=f'{nm}::~{nm}', type='dtor',
                             comment=f'destructor of {nm} (writes its vfptr {a:#010x} first, base vfptr later)'))
        else:
            plan.append(dict(kind='func', address=f'0x{f:08x}', name=f'{nm}::{nm}', type='ctor',
                             comment=f'constructor of {nm} (writes its vfptr {a:#010x} last)'))
    print(undecided, 'functions write a vfptr to this but their role (ctor/dtor) is undecided; left unnamed')
    with open(os.path.join(out, 'game_classes_plan.csv'), 'w', newline='', encoding='utf-8') as fo:
        w = csv.DictWriter(fo, fieldnames=['kind', 'address', 'name', 'type', 'comment']); w.writeheader(); w.writerows(plan)
    with open(os.path.join(out, 'game_classes_signatures.csv'), 'w', newline='', encoding='utf-8') as fo:
        w = csv.DictWriter(fo, fieldnames=['address', 'name', 'eng_address', 'convention', 'ret', 'args', 'argnames', 'nsites', 'conflict', 'source'])
        w.writeheader(); w.writerows(sigs)
    c = collections.Counter(p_['type'] if p_['kind'] == 'func' else 'vtable' for p_ in plan)
    print(dict(c), len(sigs), 'signatures;', sum(1 for a in vt if a not in known), 'unknown classes named')

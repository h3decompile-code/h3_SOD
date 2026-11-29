"""Automatic triage of the window constructors' branch gaps (UI coverage blocks, re/notes/branch_coverage.md).

The windows' constructors are long runs of `new widget(...)` and `m_widgets.push_back(w)`: most of their unreached
blocks are the arm of an operator new that returned NULL and the arms of the inlined vector<widget*>::insert the widget
count never takes. This tool disassembles the functions of the given homm3-decomp files (dumpbin /disasm of the GOG
exe), builds each function's CFG from re/coverage/gog_blocks.csv.gz and marks the gap blocks reachable only through:
  newnull  the NULL edge after `call operator new` (eax or a copy of it tested): reason error
  middle   insert's "not at the end" arm ((end - end) >> 2 >= 1): dead
  growth   insert's growth arm when it is a gap (the constructor's reserve covers the push): dead
  insert   the other gaps inside an inlined insert (from its capacity test to its end label): dead
  reserve  reserve over a non-empty vector, at the constructor's start: dead
and writes one row per block to stdout as branch_triage.csv rows (func,from,to,reason,note). The rest of the gaps are
listed per function on stderr: those are the real branches (a test case or a reason by hand).

Usage: python -I tools/scripts/ui_gap_classifier.py --dumpbin <dumpbin.exe> [--exe <GOG exe>] [--left re/decomp/left.csv]
           --files src/townmgr.cpp,src/tradpost.cpp [--tier ui] >> re/audit/branch_triage.csv
(--exe defaults to H3_GOG_EXE; re/decomp/left.csv comes from tools/scripts/decomp_left.py; VS 2019's dumpbin is under
VC/Tools/MSVC/<ver>/bin/Hostx86/x86.)
"""
import argparse
import collections
import csv
import gzip
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..')).replace(chr(92), '/')
ap = argparse.ArgumentParser()
ap.add_argument('--dumpbin', required=True)
ap.add_argument('--exe', default=os.environ.get('H3_GOG_EXE', ''))
ap.add_argument('--left', default=ROOT + '/re/decomp/left.csv')
ap.add_argument('--files', required=True)
ap.add_argument('--tier', default='ui')
args = ap.parse_args()
files = args.files.split(',')
m = {}
for r in csv.DictReader(open(args.left, encoding='utf-8')):
    if any(r['decomp'].startswith(x) for x in files):
        m[int(r['gog'], 16)] = r['name']
fblocks = collections.defaultdict(list)
bsize = {}
for r in csv.DictReader(gzip.open(ROOT + '/re/coverage/gog_blocks.csv.gz', 'rt')):
    f = int(r['func'], 16)
    if f in m:
        b = int(r['start'], 16)
        fblocks[f].append(b)
        bsize[b] = int(r['size'], 16)
# Disassemble each contiguous run of blocks on its own (a linear sweep over the jump tables between them loses sync).
ins = []
for f in sorted(fblocks):
    bl = sorted(fblocks[f])
    runs = []
    s = e = bl[0]
    for a in bl:
        if a != e:
            runs.append((s, e))
            s = a
        e = a + bsize[a]
    runs.append((s, e))
    for s, e in runs:
        t = subprocess.run([args.dumpbin, '/nologo', '/disasm:nobytes', '/range:0x%X,0x%X' % (s, e - 1), args.exe],
                           capture_output=True, text=True).stdout
        for line in t.splitlines():
            mm = re.match(r'\s+([0-9A-F]{8}): (.*)$', line)
            if mm:
                ins.append((int(mm.group(1), 16), re.sub(r'\s+', ' ', mm.group(2).strip())))
idx = {a: i for i, (a, t) in enumerate(ins)}
gaprows = [r for r in csv.DictReader(open(ROOT + '/re/audit/branch_gaps.csv', encoding='utf-8'))
           if int(r['func'], 16) in m and r['tier'] == args.tier]
allgap = {int(r['block'], 16) for r in gaprows}
gaps = [r for r in gaprows if r['reason'] in ('open', 'test')]


def text(b):
    i=idx.get(b); out=[]
    if i is None: return out
    while i<len(ins) and ins[i][0]<b+bsize[b]:
        out.append(ins[i]); i+=1
    return out
NEW = 'call 00616ED2'  # operator new


def tail(b,n):  # last n instructions up to the end of block b, crossing into previous straight code
    t=text(b)
    i=idx[t[-1][0]]
    return [x[1] for x in ins[max(0,i-n):i+1]]
def analyse(f):
    bl=sorted(fblocks[f]); succ={}; dead={}; regions=[]
    for k,b in enumerate(bl):
        t=text(b)
        if not t: succ[b]=[]; continue
        last=t[-1][1]; nxt=bl[k+1] if k+1<len(bl) and bl[k+1]==b+bsize[b] else None
        s=[]
        mj=re.match(r'(j\w+) ([0-9A-F]{8})$',last)
        if mj:
            tgt=int(mj.group(2),16)
            if mj.group(1)=='jmp': s=[tgt]
            else:
                s=[tgt]+([nxt] if nxt else [])
                tl=tail(b,7); j=mj.group(1)
                # K1: new returned NULL (eax or a copy of it tested right after the call)
                if j in ('je','jne'):
                    w=tail(b,11)[:-1]; k=None
                    for q in range(len(w)-1,-1,-1):
                        if w[q].startswith('call'):
                            k=q if w[q]==NEW else None
                            break
                    if k is not None:
                        al={'eax'}|{mm.group(1) for x in w[k+1:] for mm in [re.match(r'mov (e\w\w),eax$',x)] if mm}
                        if any(any(x=='test %s,%s'%(r_,r_) or re.match(r'cmp %s,e\w\w$'%r_,x) for r_ in al) for x in w[k+1:]):
                            if j=='je': dead[(b,tgt)]='newnull'
                            elif nxt: dead[(b,nxt)]='newnull'
                # K2/K3: (X - Y) >> 2 >= 1 before a vector insert of one element
                if j=='jae' and b in allgap:
                    w=tl[:-1]
                    mc=[x for x in w if re.match(r'cmp e\w\w,[0-9A-F]+h?$',x)]
                    if mc and not mc[-1].endswith(',1') and any(re.match(r'sar e\w\w,2$',x) for x in w):
                        regions.append((b,tgt,'reserve'))
                if j=='jae':
                    w=tl[:-1]; R=None
                    for q in range(len(w)-1,-1,-1):
                        mc=re.match(r'cmp (e\w\w),1$',w[q])
                        if mc: R=mc.group(1); break
                    if R and any(x=='sar %s,2'%R for x in w):
                        sub=[x for x in w if re.match(r'sub %s,e\w\w$'%R,x)]
                        if sub:
                            Y=sub[-1].split(',')[1]
                            regions.append((b+bsize[b],tgt,'insert'))
                            if any(x=='mov %s,%s'%(R,Y) for x in w): dead[(b,tgt)]='middle'
                            elif nxt and nxt in allgap: dead[(b,nxt)]='growth'
        elif last.startswith('ret') or last.startswith('jmp'):
            s=[]   # indirect jump: the targets are roots below
        else:
            s=[nxt] if nxt else []
        succ[b]=s
    preds=collections.defaultdict(list)
    for b in bl:
        for x in succ[b]: preds[x].append(b)
    roots=[b for b in bl if not preds[b]]
    if f not in roots: roots.append(f)
    def reach(removed):
        seen=set(roots); st=list(roots)
        while st:
            b=st.pop()
            for x in succ.get(b,[]):
                if (b,x) in removed or x in seen or x not in succ: continue
                seen.add(x); st.append(x)
        return seen
    out={}
    for kind in ('newnull','middle','growth'):
        rem={e for e,k in dead.items() if k==kind}
        r=reach(rem)
        for b in bl:
            if b not in r and b not in out: out[b]=kind
    def jt(b):
        t=text(b)
        mj=re.match(r'j\w+ ([0-9A-F]{8})$',t[-1][1]) if t else None
        return int(mj.group(1),16) if mj else None
    for lo,hi,kind in regions:
        if kind=='insert':
            for b in bl:
                if lo<=b<hi:
                    t=jt(b)
                    if t and hi<t<hi+0x140: hi=t
        for b in bl:
            if lo<=b<hi and b not in out: out[b]=kind
    return out,succ,preds


NOTES = {
    'newnull': ('error', '%s: operator new returned NULL (VC6: no throw): the object is not built (a NULL widget or memError)'),
    'growth': ('dead', '%s: inlined vector<widget*>::insert(end, 1, w), the growth arm: the capacity the constructor reserved (or an earlier growth left) covers this push on every path; no state but the vector'),
    'middle': ('dead', '%s: inlined vector<widget*>::insert(end, 1, w), the insert-before-the-end arm ((end - end) >> 2 >= 1 is never true)'),
    'insert': ('dead', '%s: inlined vector<widget*>::insert(end, 1, w): the arm the fixed number of earlier pushes never takes (in-place fill after a growth, a second fill loop, the size <= 1 doubling)'),
    'reserve': ('dead', "%s: inlined vector::reserve over a vector that already holds elements: a new window's widget list is empty"),
}
res = {}
for f in fblocks:
    res.update(analyse(f)[0])
w = csv.writer(sys.stdout, lineterminator=chr(10))
left = collections.Counter()
for g in gaps:
    b = int(g['block'], 16)
    k = res.get(b)
    if k:
        w.writerow([g['func'], g['block'], g['block'], NOTES[k][0], NOTES[k][1] % g['name']])
    else:
        left[g['name']] += 1
for n, c in left.most_common():
    print('%5d %s' % (c, n), file=sys.stderr)

"""Prepares the markup input tables for ENG SoD 3.2 HD (the reference build) from the tables made for RUS.

Functions are translated via re/match/eng_rus_map.csv (+ eng_rus_map_extra.csv: add/fix/drop), data via
re/match/data_map_extra.csv (manual pairs) and re/match/data_map.csv.
Rows that already have an eng_address use it. Whatever was not translated goes to the report (stdout) and does not get into the tables.

Output:
  re/h3api/h3api_signatures_eng.csv  — from h3api_signatures_rus.csv, _rus_extra.csv, _rus_renames.csv (address = ENG);
  re/h3api/vtable_addrs_eng.csv      — from vtable_addrs.csv (the address column = ENG);
  re/types/lod_signatures_eng.csv    — from lod_signatures.csv;
  re/types/lod_labels_eng.csv        — from lod_labels.csv.

Usage: python -I tools/scripts/port_markup_eng.py [--root <project root>]
"""
import argparse
import csv
import os
import sys


def load_maps(root):
    fmap, dmap = {}, {}
    with open(os.path.join(root, 're/match/eng_rus_map.csv'), newline='', encoding='utf-8') as f:
        for r in csv.DictReader(f):
            fmap[int(r['rus'], 16)] = int(r['eng'], 16)
    extra = os.path.join(root, 're/match/eng_rus_map_extra.csv')
    if os.path.exists(extra):
        with open(extra, newline='', encoding='utf-8') as f:
            for r in csv.DictReader(f):
                rus, eng = int(r['rus'], 16), int(r['eng'], 16)
                if r['action'] in ('add', 'fix'):
                    fmap[rus] = eng
                elif r['action'] == 'drop':
                    fmap.pop(rus, None)
    # Manual data pairs (found by analyzing the code) take precedence over the automatic map.
    dextra = os.path.join(root, 're/match/data_map_extra.csv')
    if os.path.exists(dextra):
        with open(dextra, newline='', encoding='utf-8') as f:
            for r in csv.DictReader(f):
                dmap[int(r['rus'], 16)] = int(r['eng'], 16)
    with open(os.path.join(root, 're/match/data_map.csv'), newline='', encoding='utf-8') as f:
        for r in csv.DictReader(f):
            dmap.setdefault(int(r['rus'], 16), int(r['eng'], 16))
    return fmap, dmap


def read(path):
    with open(path, newline='', encoding='utf-8') as f:
        rd = csv.DictReader(f)
        return rd.fieldnames, list(rd)


def write(path, fields, rows):
    with open(path, 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=fields, lineterminator='\n')
        w.writeheader()
        w.writerows(rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    root = os.path.normpath(ap.parse_args().root)
    fmap, dmap = load_maps(root)
    missing = []

    def to_eng(addr_hex, eng_hex, table, what):
        if eng_hex:
            return int(eng_hex, 16)
        a = int(addr_hex, 16)
        if a in table:
            return table[a]
        missing.append(what + ' ' + addr_hex)
        return None

    # H3API signatures (same order as in the RUS markup: main, additions, renames).
    out, fields = [], None
    for name in ('h3api_signatures_rus.csv', 'h3api_signatures_rus_extra.csv', 'h3api_signatures_rus_renames.csv'):
        fields, rows = read(os.path.join(root, 're/h3api', name))
        for r in rows:
            e = to_eng(r['address'], r.get('eng_address', ''), fmap, 'signature ' + r['name'])
            if e is None:
                continue
            r = dict(r)
            r['eng_address'] = r['address']  # in the ENG table this holds the RUS address (for reference)
            r['address'] = '0x%08x' % e
            out.append(r)
    fields = [('rus_address' if c == 'eng_address' else c) for c in fields]
    for r in out:
        r['rus_address'] = r.pop('eng_address')
    write(os.path.join(root, 're/h3api/h3api_signatures_eng.csv'), fields, out)
    print('signatures:', len(out))

    # vftable H3API.
    fields, rows = read(os.path.join(root, 're/h3api/vtable_addrs.csv'))
    out = []
    for r in rows:
        e = to_eng(r['rus_address'], '', dmap, 'vtable ' + r['class'])
        if e is None:
            continue
        r = dict(r)
        r['address'] = '0x%08x' % e
        out.append(r)
    write(os.path.join(root, 're/h3api/vtable_addrs_eng.csv'), ['class', 'address'] + [c for c in fields if c != 'class'], out)
    print('vtables:', len(out))

    # LOD markup (manual).
    fields, rows = read(os.path.join(root, 're/types/lod_signatures.csv'))
    out = []
    for r in rows:
        e = to_eng(r['address'], r.get('eng_address', ''), fmap, 'lod signature ' + r['name'])
        if e is None:
            continue
        r = dict(r)
        r['eng_address'] = r['address']
        r['address'] = '0x%08x' % e
        out.append(r)
    fields = [('rus_address' if c == 'eng_address' else c) for c in fields]
    for r in out:
        r['rus_address'] = r.pop('eng_address')
    write(os.path.join(root, 're/types/lod_signatures_eng.csv'), fields, out)
    print('lod signatures:', len(out))

    fields, rows = read(os.path.join(root, 're/types/lod_labels.csv'))
    out = []
    for r in rows:
        e = to_eng(r['address'], '', dmap, 'label ' + r['name'])
        if e is None:
            continue
        r = dict(r)
        r['address'] = '0x%x' % e
        out.append(r)
    write(os.path.join(root, 're/types/lod_labels_eng.csv'), fields, out)
    print('lod labels:', len(out))

    for m in missing:
        print('MISSING', m)
    return 0


if __name__ == '__main__':
    sys.exit(main())

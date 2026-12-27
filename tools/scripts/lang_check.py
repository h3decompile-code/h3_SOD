"""Language file checker for the mod version's texts (src/h3/content/text.h, docs/settings-ui.md section 11).

Checks the language files of every owner:
  - core:   lang/<code>.json                (our own texts; every shipped language must hold every key)
  - groups: lang/<group>/<code>.json        (a built-in option group: hd, sodsp, ...; same rule)
  - mods:   --mod <package dir>             (<dir>/lang/<code>.json; <dir>/mod.json's defaultLanguage must hold every
                                             key, other languages may miss some: a warning)
and reports:
  error    a file that is not a flat JSON object of strings
  error    a key missing in a required language (core and groups: en and ru; a mod: its default language)
  error    a key used in src/ (CoreText / CoreGameText / LocalText("core", ...)) that lang/en.json does not have
  error    argument names that differ between the languages of one key, or a broken placeholder
  warning  a key of lang/*.json no source file names (unused); with --strict an error
  warning  a key a mod's non-default language misses

Placeholders: {name}, {name, plural, one {...} few {...} many {...} other {...}} (nested placeholders and # inside a
branch), {{ and }} for literal braces - the syntax h3::content::FormatLocalized implements.

Usage:
  python -I tools/scripts/lang_check.py [--root <repo>] [--mod <dir>]... [--strict]
Exit code 1 when there is an error.
"""
import argparse
import json
import os
import re
import sys

REQUIRED = ['en', 'ru']  # the languages we ship (2026-11-27)
SOURCE_EXT = ('.cpp', '.h', '.inc')
# Calls that name a core key literally.
CALL_RE = re.compile(r'\b(?:CoreText|CoreGameText)\s*\(\s*"([^"]+)"|\bLocalText\s*\(\s*"core"\s*,\s*"([^"]+)"')
STRING_RE = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def load_flat(path, problems):
    try:
        with open(path, encoding='utf-8-sig') as f:
            data = json.load(f, object_pairs_hook=lambda pairs: pairs)
    except (OSError, ValueError) as e:
        problems.append(('error', f'{path}: {e}'))
        return None
    if not isinstance(data, list):
        problems.append(('error', f'{path}: not a JSON object'))
        return None
    texts = {}
    for k, v in data:
        if not isinstance(v, str):
            problems.append(('error', f'{path}: the value of "{k}" is not a string'))
            continue
        if k in texts:
            problems.append(('warning', f'{path}: "{k}" is repeated (the last value wins)'))
        texts[k] = v
    return texts


def matching_brace(s, i):
    depth = 0
    for k in range(i, len(s)):
        if s[k] == '{':
            depth += 1
        elif s[k] == '}':
            depth -= 1
            if depth == 0:
                return k
    return -1


def placeholders(text, out=None):
    """The placeholder signature of a text: {'name'} for {name}, 'name:plural' for a plural argument. Raises
    ValueError on an unclosed brace or a bad plural."""
    if out is None:
        out = set()
    i = 0
    while i < len(text):
        c = text[i]
        if c in '{}' and i + 1 < len(text) and text[i + 1] == c:
            i += 2
            continue
        if c == '}':
            raise ValueError(f'a stray "}}" at {i}')
        if c != '{':
            i += 1
            continue
        close = matching_brace(text, i)
        if close < 0:
            raise ValueError(f'an unclosed "{{" at {i}')
        inner = text[i + 1:close]
        parts = inner.split(',', 2)
        name = parts[0].strip()
        if not re.fullmatch(r'[A-Za-z_][\w.]*', name):
            raise ValueError(f'a bad placeholder name "{name}"')
        if len(parts) == 1:
            out.add(name)
        elif parts[1].strip() == 'plural' and len(parts) == 3:
            out.add(name + ':plural')
            branches, j = parts[2], 0
            seen = set()
            while j < len(branches):
                while j < len(branches) and branches[j].isspace():
                    j += 1
                if j >= len(branches):
                    break
                o = branches.find('{', j)
                if o < 0:
                    raise ValueError(f'a plural of "{name}" without a branch body')
                sel = branches[j:o].strip()
                if not re.fullmatch(r'one|few|many|other|=-?\d+', sel):
                    raise ValueError(f'a bad plural selector "{sel}"')
                cl = matching_brace(branches, o)
                if cl < 0:
                    raise ValueError(f'an unclosed plural branch "{sel}"')
                seen.add(sel)
                placeholders(branches[o + 1:cl], out)
                j = cl + 1
            if 'other' not in seen and 'many' not in seen:
                raise ValueError(f'a plural of "{name}" without an "other" (or "many") branch')
        else:
            raise ValueError(f'an unknown placeholder kind "{inner}"')
        i = close + 1
    return out


def check_owner(name, folder, problems, required, default_language=None):
    files = {}
    for fn in sorted(os.listdir(folder)):
        p = os.path.join(folder, fn)
        if os.path.isfile(p) and fn.lower().endswith('.json') and fn.lower() != 'mod.json':
            texts = load_flat(p, problems)
            if texts is not None:
                files[fn[:-5].lower()] = texts
    if not files:
        return {}
    must = required if default_language is None else [default_language]
    all_keys = set().union(*[set(t) for t in files.values()])
    for lang in must:
        if lang not in files:
            problems.append(('error', f'{name}: no {lang}.json'))
            continue
        for k in sorted(all_keys - set(files[lang])):
            problems.append(('error', f'{name}: "{k}" missing in {lang}'))
    if default_language is not None:
        for lang, texts in files.items():
            if lang in must:
                continue
            for k in sorted(all_keys - set(texts)):
                problems.append(('warning', f'{name}: "{k}" missing in {lang} (shown in a fallback language)'))
    for k in sorted(all_keys):
        sigs = {}
        for lang, texts in sorted(files.items()):
            if k not in texts:
                continue
            try:
                # The argument names must agree; whether one is a plural may differ (English needs fewer plurals).
                sigs[lang] = frozenset(n.split(':')[0] for n in placeholders(texts[k]))
            except ValueError as e:
                problems.append(('error', f'{name}: "{k}" in {lang}: {e}'))
        if len(set(sigs.values())) > 1:
            desc = '; '.join(f'{lang}: {{{", ".join(sorted(s))}}}' for lang, s in sigs.items())
            problems.append(('error', f'{name}: "{k}" has different placeholders: {desc}'))
    return files


def scan_sources(root):
    used, literals = set(), set()
    src = os.path.join(root, 'src')
    for dirpath, _, filenames in os.walk(src):
        for fn in filenames:
            if not fn.endswith(SOURCE_EXT):
                continue
            with open(os.path.join(dirpath, fn), encoding='utf-8', errors='replace') as f:
                text = f.read()
            code = '\n'.join(line for line in text.splitlines() if not line.lstrip().startswith('//'))
            for m in CALL_RE.finditer(code):
                used.add(m.group(1) or m.group(2))
            literals.update(STRING_RE.findall(text))
    return used, literals


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--root', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
    ap.add_argument('--mod', action='append', default=[], help='a mod package folder (mod.json + lang/)')
    ap.add_argument('--strict', action='store_true', help='unused keys are errors')
    args = ap.parse_args()
    root = os.path.abspath(args.root)
    lang = os.path.join(root, 'lang')
    problems = []
    if not os.path.isdir(lang):
        print(f'lang_check: no {lang}')
        return 1
    core = check_owner('core', lang, problems, REQUIRED)
    groups = 0
    for d in sorted(os.listdir(lang)):
        if os.path.isdir(os.path.join(lang, d)):
            check_owner(d, os.path.join(lang, d), problems, REQUIRED)
            groups += 1
    used, literals = scan_sources(root)
    en = core.get('en', {})
    for k in sorted(used - set(en)):
        problems.append(('error', f'core: "{k}" is used in src/ but not in lang/en.json'))
    # a choice's hint is asked for by the choice's name + '.hint' (graphics_model.cpp)
    hints = {k + '.hint' for k in literals}
    for k in sorted(set(en) - literals - hints):
        problems.append(('error' if args.strict else 'warning', f'core: "{k}" is not used in src/'))
    for m in args.mod:
        default = 'en'
        try:
            with open(os.path.join(m, 'mod.json'), encoding='utf-8-sig') as f:
                default = json.load(f).get('defaultLanguage', 'en')
        except (OSError, ValueError) as e:
            problems.append(('warning', f'{m}: mod.json: {e} (default language en)'))
        if os.path.isdir(os.path.join(m, 'lang')):
            check_owner(os.path.basename(os.path.normpath(m)), os.path.join(m, 'lang'), problems, REQUIRED, default)
        else:
            problems.append(('error', f'{m}: no lang folder'))
    errors = [p for p in problems if p[0] == 'error']
    for kind, text in problems:
        print(f'{kind}: {text}')
    print(f'lang_check: core {len(en)} keys in {len(core)} languages, {groups} option groups, {len(args.mod)} mods; '
          f'{len(errors)} errors, {len(problems) - len(errors)} warnings')
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())

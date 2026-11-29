"""Resolves merge conflicts by keeping both sides (ours, then theirs), for append-only docs like docs/status.md.

Usage: python -I tools/scripts/merge_keep_both.py FILE...
Read the result afterwards: it suits sections appended by both branches, not edits of the same lines.
"""
import re
import sys

for path in sys.argv[1:]:
    text = open(path, encoding='utf-8').read()
    text = re.sub(r'<<<<<<< [^\n]*\n(.*?)=======\n(.*?)>>>>>>> [^\n]*\n',
                  lambda m: m.group(1) + '\n' + m.group(2), text, flags=re.S)
    open(path, 'w', encoding='utf-8', newline='\n').write(text)

"""The frozen-build oracle's symbol check (re/notes/oracle-replay.md).

h3_oracle links two engines: the current one and the frozen original compiled with /Dh3=h3frz /Dapp=appfrz. Every
symbol of the frozen engine must then be in h3frz:: / appfrz:: (or be the standard library's, shared harmlessly). A
symbol outside those namespaces defined by both engines' libraries is a problem: a plain duplicate stops the link
(LNK2005), but a COMDAT one (an inline function or a template instance of the global namespace) is silently bound to
one engine's copy for both. This lists the external symbols each side's libraries define (dumpbin /symbols) and fails
on any defined by both that is neither renamed nor the standard library's / the C runtime's.

    python -I tools/scripts/oracle_symbols.py FROZEN.lib... --current CURRENT.lib...

Needs dumpbin: H3_DUMPBIN (ctest sets it next to the build's linker), else dumpbin on PATH (vcvars32). Exit 0 clean, 1 shared symbols found, 2 dumpbin failed.
"""
import re
import os
import subprocess
import sys

# dumpbin /symbols: "01A 00000000 SECT5  notype ()    External     | ?name (demangled)".
LINE = re.compile(r"^\s*[0-9A-F]+\s+[0-9A-F]+\s+(SECT[0-9A-F]+|UNDEF|ABS)\s+.*?\b(External)\s+\|\s+(\S+)")
# Symbols both engines may share: the standard library, the C runtime's and the SDK's inline functions, the compiler's
# helpers, Windows' GUIDs and WRL, and the oracle's own neutral interface (oracle_api.h: the same source on both sides).
SHARED_OK = re.compile(r"std@@|@stdext@@|@Concurrency@@|@Microsoft@@|@oracle@@|__std_|^\?\?_[0-9A-Z]|^\?\?_R|"
                       r"^__|^_?_?real@|^__xmm@|^_IID_|^_GUID_|^\?\?\$|@\?\$basic_|@\?\$_|^\?_Fac|^\?id@\?\$|"
                       r"^\?\?2@YAPAXIPAX@Z$|^\?_OptionsStorage@|^\?(memchr|strstr|strchr|strrchr|wcschr|wcsstr|_open)@@|"
                       r"^_(fprintf|printf|sprintf|snprintf|sscanf|vsnprintf|vsprintf|vfprintf|swprintf|wmemset|wmemcpy|"
                       r"wmemmove|wmemcmp|wmemchr)$")
RENAMED = ("h3frz", "appfrz")


def defined(libs):
    out = set()
    for lib in libs:
        r = subprocess.run([os.environ.get("H3_DUMPBIN", "dumpbin"), "/nologo", "/symbols", lib], capture_output=True, text=True, errors="replace")
        if r.returncode != 0:
            print("oracle_symbols: dumpbin failed on %s: %s" % (lib, r.stderr.strip()[:400]))
            sys.exit(2)
        for line in r.stdout.splitlines():
            m = LINE.match(line)
            if m and m.group(1).startswith("SECT"):
                out.add(m.group(3))
    return out


def main():
    args = sys.argv[1:]
    if "--current" not in args:
        print(__doc__)
        return 2
    i = args.index("--current")
    frozen_libs, current_libs = args[:i], args[i + 1:]
    frozen = defined(frozen_libs)
    current = defined(current_libs)
    shared = sorted(s for s in frozen & current if not any(n in s for n in RENAMED) and not SHARED_OK.search(s))
    outside = sum(1 for s in frozen if not any(n in s for n in RENAMED))
    print("oracle_symbols: frozen %d external symbols (%d outside h3frz/appfrz), current %d; shared and suspect: %d"
          % (len(frozen), outside, len(current), len(shared)))
    for s in shared[:200]:
        print("  " + s)
    return 1 if shared else 0


if __name__ == "__main__":
    sys.exit(main())

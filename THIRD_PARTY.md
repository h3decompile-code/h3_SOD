# Third-party materials

| What | Author | License | How it is used |
|---|---|---|---|
| [homm3-decomp](https://github.com/sushi-shi/homm3-decomp) | sushi-shi | CC0-1.0 | the matching decompilation of the reference exe: read for every ported function (confirmed by our diff tests); original function and vtable names ported onto our builds (`re/match/homm3decomp_*.csv`, `re/notes/homm3-decomp*.md`); names and `VA(...)` addresses in code comments. Revisions used: `4eb9098` (tables), `231263f` and `e5ffd06` (sources) |
| [H3API](https://github.com/RoseKavalier/H3API) | RoseKavalier | MIT | addresses, signatures, structures and vtables of English SoD 3.2, ported onto our builds (`re/h3api`); revision `92255ab` |
| HD Mod / SoD_SP patch list | HD Mod (baratorch), SoD_SP | — | only facts are kept: the addresses and kinds of their patches (`re/patchmap/`), taken from the patcher's own dump on an installed copy, and our descriptions of what each patch does. The mod version reimplements that behavior in our own code; no code or data of HD Mod or SoD_SP is included, and the game does not load them (only the test stand runs an installed copy to compare with) |
| Map "{Paragon} Ultimate Edition 3.3" | its author | — | not included. A release may hold recordings and saved games of a game our computer player played on it: they hold the state of that game, as any saved game does |

Heroes of Might and Magic III and its data belong to their rights holders (Ubisoft). No game files, code bytes or
resources are included; numbers, addresses, layouts and short descriptions of the original's behavior are the result
of our own analysis.

Tools used for the analysis but not included in the repository: Ghidra (Apache 2.0), REA, Microsoft Visual C++ (to
build H3API types into a PDB).

# How this repository is fed

The work happens in a private working project; this repository receives only committed and verified work from it,
by `scripts/sync_from_workdir.py`. The layout here mirrors the working project, minus everything that must not be
published (the game and reference exes, the Ghidra database, decompiler dumps, internal logs, reports).

## Branches and tags

| Branch | Fed from (working project) | `scripts/sync_profile.txt` |
|---|---|---|
| `main` | until the freeze: `master`; after it: branch `original-freeze` (the 1:1 original and fixes of bugs the original also has) | `rev=master`, then `rev=original-freeze` |
| `mod` | `master` (the mod version), created from `main` at the freeze | `rev=master` |

Tags follow the working project's milestones (`original-freeze-N` on `main`, `mod-<milestone>` on `mod`). GitHub
Releases hold only our exe and the install scripts, never game files.

**One commit per published version.** GitHub has only these two branches. Their history holds nothing but the
versions: `main` starts with one root commit, the frozen original (`original-freeze-1`), and each later freeze is one
more commit. `mod` is one commit per mod milestone on top of `main`, so its diff against `main` is exactly the mod.
The syncs between versions are committed only locally. Before a version is pushed, they are squashed into one
commit:

```
git reset --soft origin/<branch>        # or, for the first version: git checkout --orphan <branch>
git commit -m "Original 1:1, freeze N"  # or "Mod: <milestone>"
git tag original-freeze-N               # or mod-<milestone>
```

## Releases

One archive per release, `h3_SOD-release-N-win32.zip`, which is unpacked into the game folder (there are no install
scripts). It holds:
- the portable `h3_original.exe`, built from `main`;
- the portable `h3_mod.exe`, built from `mod`;
- `lang\*.json`;
- a README.

It holds nothing else: no game files, no HD Mod files, no reference exes. Each exe and the archive are scanned with
Microsoft Defender before upload. See [install/README.md](../install/README.md).

From release 2 on, the archive is the mod version's: `scripts/make_release.ps1 -Version N [-Extras <folder>]` builds
the portable 64-bit `h3_mod.exe` from this checkout, stages it with `H3SOD_Data\lang`, the README
(`scripts/release_readme.txt`) and the extra files, checks the exe for machine paths and private strings, scans with
Defender and writes `build/release/h3_SOD-release-N-win64.zip`. Nothing is uploaded by it.

## Contributions

Anyone can fork the repository and open a pull request. Only the maintainer can push.

Pull requests are not merged here, because this repository is generated from the working project and the next sync
would overwrite a merged change. Instead:
1. A pull request is reviewed and tested against the diff tests.
2. Once the maintainer accepts it, the change is ported into the working project with its author credited.
3. The pull request is closed when the change appears in the next published version.

Actions on pull requests from forks need the maintainer's approval. Security issues can be reported privately
through GitHub's vulnerability reporting.

Branches `main` and `mod` cannot be deleted or force-pushed, and the version tags (`original-freeze-*`, `release-*`,
`mod-*`) cannot be moved or deleted. Only the maintainer can bypass these rules, for example to put `mod` on top of a
new freeze.

## A sync

```
git checkout <branch>
python -I scripts/sync_from_workdir.py --workdir <working project> --dry-run
python -I scripts/sync_from_workdir.py --workdir <working project>
git add -A
git commit -m "Sync from workdir <rev> <hash>"   # local; squashed into the next version before a push
```

The script takes files from a commit (never from a working folder), copies what `scripts/sync_map.csv` lists, and
stops without writing anything if its leak check finds: denied folders or game/binary file types, files over 5 MB,
long byte runs, paths to a developer's machine, e-mail addresses other than the project's public ones, internal
wording of the working project (references to its owner, its working sessions and branches), strings of a local
deny-list, or a hand-written file it would overwrite. The working logs of the porting and testing rounds stay in the
working project; `re/notes` here holds the subsystem write-ups. Accepted findings (test inputs) are listed in
`scripts/sync_allow.txt`. Files deleted in the source are deleted here; `scripts/synced_files.txt` lists the synced
files, `scripts/last_sync.txt` the revision.

Hand-written here (never overwritten by the sync): `README.md`, `THIRD_PARTY.md`, `docs/README.md`, `docs/status.md`,
`docs/building.md`, `docs/publishing.md`, `install/`, `re/README.md`, `re/exports/markup/README.md`, `scripts/`.

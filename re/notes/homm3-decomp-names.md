# Porting homm3-decomp names onto ENG HD and RUS (2026-10-16)

The homm3-decomp tables (`Reference\homm3-decomp\`, CC0, GOG Complete addresses) have been ported onto both of our builds.
The Ghidra database was not changed. The Ghidra script has been written and checked by compilation (javac with the Ghidra 12.1.4 jar files), but has not been run.

| File | What |
|---|---|
| `tools\scripts\port_homm3decomp.py` | the porting; paths are relative to the project root (`--root`), undname is located automatically (vswhere/VS/PATH, `--undname`) |
| `re\match\homm3decomp_functions_{eng,rus}.csv` | functions: game, zlib, CRT/STL (5642 / 5622 rows) |
| `re\match\homm3decomp_vtables_{eng,rus}.csv` | vftables with original class names (352 / 351) |
| `re\match\homm3decomp_runtime_{eng,rus}.csv` | CRT/STL (LIBCMT/LIBCPMT) and zlib: functions and 28 zlib data tables |
| `tools\scripts\ghidra\ApplyHomm3DecompNames.java` | applying the CSVs to the database (not run) |

Rerun: `python -I tools/scripts/port_homm3decomp.py`. The result is deterministic. The byte-by-byte check needs the exes:
`Reference\GOG_Complete\`, `Reference\SoD32_ENG_HD\` (they are not in git) and `Original\Heroes3.exe`. Without the exes only the porting via the map remains.

## Input data (verified)

- The addresses in `match_baseline.tsv`, `functions.tsv`, `runtime-functions.tsv`, `zlib-map.tsv` and `vtables.tsv` are **RVAs**
  (+0x400000). In `function-name-review.tsv` (`windows_va`) they are **VAs**. The script has a check for this.
- In `gog_<b>_map.csv` the `eng` column is **GOG**, and `rus` is the target build. `match_builds.py` takes the features in the order
  `(eng_path, rus_path)`, and the GOG features were passed to it first. Verified on `LODFile::open`
  (GOG 0x4fa8a0 → ENG 0x4faf30 / RUS 0x4fac50), `GetBitmap816`, `GetSprite`, `uncompress` and `hero::getDefenseFactor`:
  everything matches the table in `homm3-decomp.md`.
- Actual counts: `match_baseline` has 4823 names (SOURCE.md says 4821), `vtables.tsv` has **352** tables (761 is the number of
  lines in the file including comments), runtime has 912 functions, zlib has 69 functions and 28 data tables. Review has 1079 rows:
  588 of them have a VA (all of these are in the baseline), 491 have no VA. These 491 are inlined functions without their own body in the exe;
  there is nothing to port there.

## How the porting was done

1. The `gog_<b>_map.csv` map (match_builds).
2. Functions that are not in the map (Ghidra in GOG merged them with neighbors or did not find a pair): the offset of the neighboring pair or
   of the containing function, with a **byte-by-byte check**. Only absolute addresses and rel32 may differ.
3. A body search over all the code: the linker lays out template COMDATs differently. An anchor without addresses is taken;
   the body must be unique both in GOG and in the build; the size must be at least 12 bytes.
4. Every ported function was checked byte by byte over its whole length against the homm3-decomp census (the `code` column).
5. vftables: first the data map under which all known slots matched (GOG slots are carried over by the function map).
   The other tables are searched for between the found neighbors (in `.rdata` the order is the same): by offset, by the map or by a unique
   complete slot match. A partial match is allowed (`*_partial`): slot 0 (`??_G`) and small methods are folded by the linker
   (/OPT:ICF) differently in different builds.
6. Names are parsed by `undname` from VS 2019. The `name` column is ready for Ghidra: spaces are replaced with `_`,
   `` `anonymous namespace' `` → `anonymous_namespace`. The VC6 anonymous namespace `?%<path>` (3 names from ForceFeedback)
   is not understood by undname, so it is parsed as anonymous. In the `decorated` column such names contain the original path
   of the NWC developers from the game itself (`C:\Dev\Heroes 3 Exp 2\...`). There are no paths from our machine in the files.

## Results

| | ENG HD (reference) | RUS |
|---|---|---|
| game and zlib names (of 4823) | **4742** (98.3%) | **4721** (97.9%) |
| — baseline / review / zlib | 4102 / 571 / 69 | 4098 / 554 / 69 |
| CRT/STL (of 912) | 900 | 901 |
| zlib data (of 28) | 28 | 28 |
| method: map / neighbor offset / inside a merge / search | 5292 / 261 / 38 / 51 | 5283 / 254 / 38 / 47 |
| confidence high / medium / low | 5572 / 68 / 2 | 5499 / 78 / 45 |
| code matched byte by byte (`code=equal`) | 5635 (otherwise 7) | 5537 (otherwise 85) |
| Ghidra function at the address: present / absent / inside another | 5339 / 265 / 38 | 5328 / 256 / 38 |
| decision new / same / differs / conflict | 5288 / 134 / 220 / **0** | 5268 / 134 / 220 / **0** |
| vftables (of 352) / all known slots matched | 352 / 329 | 351 / 334 |

- Size (`size_match`): matched for 5008 (ENG). For another 277 the census is longer, but there are no other functions inside: these are jump
  tables and data after the code (`data`). Other cases: `catch` 24 (catch blocks, which in Ghidra are separate `Catch@`),
  `split` 16 (Ghidra cut the function), `merged` 14 (Ghidra merged it with the next one). The RUS figures are similar.
- `code=differs` in ENG — 7 functions where Complete and SoD differ: `chooseBallistaTarget`, `keepAttack`, `earlySetup`,
  `oldmain`, `doCampaignWindow`, `readPrefsFromRegistry`, `vector<type_artifact>::erase`. In RUS there are 85 of these: they are the known
  RUS differences (`re\diff`). The name is correct, but the homm3-decomp code for them is a hint, not a reference.
- **Check of our classes:** all 178 constructors and 149/152 destructors from `re\classes` matched homm3-decomp by kind
  (`??0`/`??1`/`??_G`), 0 discrepancies. In RUS, 1107 `new` rows currently carry a name from the classes,
  of which 1008 are auto-generated names (`vfunc_N`, `<Ancestor>_<ADDRESS>`).

### Match with H3API

At the addresses with an H3API name (ENG 359, RUS 358), 354 functions in each build got a name from homm3-decomp.
134 (38%) agree by meaning, 220 (62%) diverge. Only method names are compared, because the classes are named
differently (`H3Hero`/`hero`). A match is counted when the names are equal or one contains the other (from 4 letters),
and also when the constructor/destructor kind is the same (taking into account `Construct/Init/Create/Destroy` from H3API).
Most `differs` are simply other names for the same thing: `H3Lod::Load` = `LODFile::open`,
`H3Hero::GetArmorerPower` = `hero::getDefenseFactor`, `H3LoadedPcx::Load` = `ResourceManager::GetBitmap816`,
`H3Dlg::vShow` = `heroWindow::open`.

H3API errors (the name is not about this function; ENG addresses):
- `H3Stream::endl` 0x61a031 — actually `fprintf`; `H3Random::ThreadLocalSingleton::SetLastError` 0x619e2b — `_dosmaperr`;
  `...::Get` 0x61d8c3 — `_getptd`; `H3WString::Append_0060B0FB` — `std::_Xlen`;
- `H3Dlg::H3Dlg` 0x597aa0 and `H3Dlg::~H3Dlg_00597B50` are `videoPause`/`videoResume`;
- `H3Hero::Show/Hide` 0x4d7840/0x4d7950 — `type_obscuring_object::obscureCell/restoreCell`;
- `H3MainSetup::AddObjectAttribute` 0x4d15f0 — `std::vector<CObjectType>::insert`; `H3String::Init`/`Realloc` —
  `basic_string::_Tidy`/`_Copy`; `H3Creature::HasUpgrade/GetUpgrade` — the free functions `isBaseCreature`/`upgradedCreatureType`;
- a body folded by the linker: `H3String::Dereference` (ENG 0x4040f0, RUS 0x47aaa0) = `TreasureData::~TreasureData`.
- 48 H3API names sit on CRT/STL. For example, `H3Malloc`/`H3Free` are `operator new/delete`, `H3Stream::f*` is stdio,
  `H3WString::*` is `std::basic_string<unsigned short>`, `H3Random::Rand/Srand` are `rand/srand`. This confirms step 5 of the plan.

H3API names for which homm3-decomp has no name (5 in ENG, 4 in RUS): `H3InputManager::AddMouseOverMessage` (the address is inside a
function), `H3ScreenChat::H3ScreenChat/~H3ScreenChat`, `H3Dlg::RMB_Show` (ENG only), `AddSize4`.

### vftables and classes

Of our 348 vftables, 343 got an original name, and 283 of those are currently auto-named. 5 are not covered: these are STL tables
that are not in `vtables.tsv`. By slot 0 they are `std::ios_base`, `std::basic_ios<char>`, `std::locale::_Locimp`,
`std::locale::facet`, `std::basic_ios<unsigned short>`.

The slot count differs for 4 tables, and homm3-decomp is right: our boundary is placed too far, because the next table
is not written by the code. These are `TTerrainPlacementOp::TAbstractMap` (7 slots, ours has 14, `Class_0063F9D8`),
`TRoadOp::TAbstractMap` (7 versus 14), `CAnimatedDlg` (14 versus 28, `H3BaseDlg_0063FE84`) and `CSingleSelectionNetMsgHandler`
(4 versus 20). RUS has no `ResourceManager::t_stdio_file_adapter`: there is no loading from disk there.
H3API ↔ original pairs by vftable (54): `H3AdventureMgrDlg`=`TAdventureMapWindow`, `H3LoadedPcx`=`Bitmap816`,
`H3LoadedPcx16`=`Bitmap16Bit`, `H3DlgPcx`=`bitmapBorder`, `H3NetworkDlg`=`CAdvPopup`, and so on.

### Conflicts

There are no conflicts. It was checked whether several names land on one address or one name on several addresses. This holds
by construction: the map is one-to-one, the recovery does not take already occupied addresses, and the decorated names are unique.
The CRT initializers `$E<n>` (the number is unique only within an .obj) are renamed to `<obj>_$E<n>`.

## What was not ported and why

ENG: 81 game names and 12 CRT/STL. RUS: 102 game names and 11 CRT/STL.
- `too_small` (less than 12 bytes, the neighbor offset was not confirmed): ENG 40 + 8. These are tiny bodies such as `ret`
  (`widget::onSetFocus`, `getRealWidth`), usually folded by the linker.
- `duplicate_in_gog` (the body occurs in GOG several times, e.g. `std::vector<T*>::size`): ENG 36 + 4, there is no unambiguous pair.
- `not_found` in RUS — 28 functions, and this is expected: RUS has no loading from disk. These are the Victor library (`loadpcx`, `pcxinfo`,
  `allocimage`, `victor*`), `Bitmap816/Bitmap24Bit::importPCXFile`, `t_stdio_file_adapter::read`,
  `ResourceManager::RemapGraphics/SaturateGraphics/loadPalette/GetPalette24`, `isVersionCompatible`.
  In ENG only `combatManager::drawMoatOverlay` was not found: in Complete it is different.
- The rest are minor (`too_generic`, `target_taken`).
- Not ported at all: the 491 review rows without VA (inlined functions); 1162 unnamed `.CRT$XCU` initializers;
  5125 SEH funclets (in Ghidra these are `Unwind@`/`Catch@`); 26 functions without a name in the census.
- 65 CRT entries are pieces of a foreign COFF section (`runtime_part*`, e.g. `_global_unwind2_part1`). Their name is derived from the section
  symbol, so by default they are not applied.

## Recommendation

**Policy.** If a function has an H3API name (354 per build), it stays primary, and the homm3-decomp name is added as a
secondary label and as a line in the function comment. The reasons are as follows. Types and markup in the database are tied to the H3API names:
329 signatures, 83 virtual methods, vftable structures and `this` of the form `h3::H3Hero*`. The docs, the comments in `src\` and the diff tests
are written against these names and addresses. The secondary label can still be found by symbol search.
The exception is the explicit H3API errors from the list above and the 48 names on CRT: those should be fixed manually (USER_DEFINED) or via
a small CSV override. Where there is no H3API name (`new`), the homm3-decomp name becomes primary. Our auto-generated names from the classes
(`vfunc_N`, class `<Ancestor>_<ADDRESS>`) are replaced, and the old name stays as a secondary label.

**What to apply first.** First ENG HD (the reference), program `/Heroes3_ENG_HD.exe`, then RUS the same way.
1. Functions with `decision=new`, `confidence=high`, `code=equal` without `runtime_part*`. In ENG these are 5179 functions: 4946 of them
   already exist as functions in Ghidra, 229 will be created, and at 4 addresses inside other functions only a label is set. In RUS — 5093 functions.
   Together with them — the vftables with a full slot check (ENG 329, RUS 334) and the 28 zlib data tables.
2. Then `same`/`differs` as secondary labels (354), the `*_partial` vftables, the `medium` rows, and cutting merges (`split`) after
   reviewing the `INSIDE` report.
3. Manually — the H3API errors and the 7 functions with `code=differs` in ENG. The emptied namespaces `h3::<Ancestor>_<ADDRESS>` can be deleted
   or renamed via `RenameClass.java`.

Before writing, make a backup (`re\ghidra_backup_pre_homm3decomp`) and a dry run with `-readOnly`.

## Format for Ghidra

`ImportH3Api.java` (`rename` mode) is not suitable. It puts everything into `h3::` and builds namespaces via
`NamespaceUtils.createNamespaceHierarchy`, which cuts `std::basic_string<char,std::char_traits<char>,...>` at the inner `::`.
In addition, it appends `_maybe`, and in `rename` mode it would overwrite the H3API names (they are IMPORTED too).
`ApplyGameClasses.java` also adds `h3::` and sets `__thiscall` on everything. Therefore a separate
`ApplyHomm3DecompNames.java` was written. It reads any of the three CSVs by their header, splits names at `::` taking `<>` into account, sets
the calling convention only if the signature has not been set yet, adds secondary labels and the line `homm3-decomp: ...` to the comment,
does not touch H3API and manual names, and writes a report (RENAME/SECONDARY/INSIDE/NOFUNC).
Options: `min=high|medium|low`, `onlynew`, `equal`, `partial`, `split`, `parts`, `keepauto`. Step 1 for ENG:

```
& cmd /c "`"<root>\tools\ghidra-headless.cmd`" `"<root>\re\ghidra`" H3 -process Heroes3_ENG_HD.exe -noanalysis -scriptPath `"<root>\tools\scripts\ghidra`" -postScript ApplyHomm3DecompNames.java `"<root>\re\match\homm3decomp_functions_eng.csv+<root>\re\match\homm3decomp_vtables_eng.csv+<root>\re\match\homm3decomp_runtime_eng.csv`" `"<root>\re\match\homm3decomp_apply_eng.txt`" min=high onlynew equal"
```

Columns of `homm3decomp_functions_*`: `address` (build), `gog_address`, `decorated`, `name` (for Ghidra), `demangled`,
`convention`, `kind`, `source` (baseline/review/zlib/runtime; review means the name is in `function-name-review.tsv`,
i.e. it was inferred from meaning), `review` (the decision there), `unit`, `method`/`confidence` (how the address was found), `gog_size`/`target_size`/
`size_match`, `code`, `target_func`, `h3api_name`, `class_plan_name` (the name from `re\classes` at the RUS address of the same function;
classes are not marked up in the ENG database), `decision`, `note`.

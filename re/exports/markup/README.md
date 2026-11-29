# Ghidra markup

Text export of our Ghidra database markup: names, signatures, types, labels, typed data and comments.
It can be restored in your own Ghidra database built from your own copy of the exe.

## Programs

| Folder | Build | Exe that matches it |
|---|---|---|
| `Heroes3_GOG_Complete/` | **reference**: English GOG Complete | `HEROES3.EXE`, sha256 `47544156…6f35c1` |
| `Heroes3_ENG_HD/` | English SoD 3.2 run by HD Mod | `_HD3_Data\Heroes3.exe`, sha256 `60f0df04…c03224` |
| `Heroes3/` | Russian SoD 3.2 (secondary reference) | `Heroes3.exe`, sha256 `d6dbf4ce…86b328` |

The markup is tied to addresses, so it only fits that exact build. `meta.json` lists the sha256 of every memory block
loaded from the file; the import checks them before changing anything.

## Files

| File | Contents |
|---|---|
| `meta.json` | program, exe sha256, image base, language, sha256 of every file-backed memory block |
| `types.jsonl` | data types (structures, unions, enums, typedefs, function definitions), one per line |
| `functions.jsonl` | every function: entry point, name and namespace, signature when it is not the default one |
| `labels.jsonl` | named labels (imported or user-defined) |
| `data.jsonl` | defined data with our name or our type |
| `comments.jsonl` | all comments |
| `symbols.csv` | flat `address,kind,name` list for other tools (IDA, x64dbg, scripts) |

A type reference is a path (`/h3types.pdb/h3/H3Hero`, `/int`) or an object: `{"ptr": ref}` for a pointer,
`{"arr": ref, "n": count, "elen": element length}` for an array. The full format is described at the top of
[`ExportMarkup.java`](../../../tools/scripts/ghidra/ExportMarkup.java).

## Restoring the markup

Tested with Ghidra 12.1.4.

1. Import your exe into a Ghidra project. Auto-analysis is optional: the import creates any missing functions itself.
2. Run [`ImportMarkup.java`](../../../tools/scripts/ghidra/ImportMarkup.java) on that program and pick the folder that matches your exe
   (from the Script Manager it asks for the folder).

Headless:

```
analyzeHeadless <project folder> <project name> -import Heroes3.exe -scriptPath tools/scripts/ghidra -postScript ImportMarkup.java re/exports/markup/Heroes3_GOG_Complete
```

If your exe differs from the exported build, the import stops without changing anything. The `force` argument skips that check.
Running the import again gives the same result.

To export your own markup in the same format, run [`ExportMarkup.java`](../../../tools/scripts/ghidra/ExportMarkup.java) with an output folder.

# Whole-record copies in the save, map, campaign and network I/O (audit 2026-11-28)

Why: the mod version targets x64 and must read and write every classic save and map byte for byte
(`docs/architecture-plan.md` 3.4, 3.6). A record copied whole between memory and a file buffer (`memcpy`, a block
`Write`/`Read` of `sizeof(record)`, a `reinterpret_cast` over a buffer, a `#pragma pack` struct used as a file image)
ties the file to the host's layout: pointer size, padding, `long`, byte order. This note lists every such place found
in `src/h3/save`, `src/h3/map` (`.h3m`), `src/h3/campaign` and `src/h3/net`, says what it holds and whether it breaks on
x64, and records which ones are converted to field codecs.

Searched: `memcpy`, `fread`/`fwrite`, `sizeof(`, `reinterpret_cast`, `#pragma pack`, and every `Write(`/`Read(`/`Get(`
whose destination is not a byte array. Not listed: copies of byte arrays (`uint8_t`/`int8_t`/`char` arrays and the
RAW byte images such as `PlayerRecord::raw`, `setupOptions`, `CreatureBank::raw`, `EventRecord::raw`,
`MapHeader::raw`): bytes have no layout, so they are the same on x64; the fields inside RAW images are read at
explicit offsets.

Legend for "x64": **layout** = the bytes change on x64 (pointer or padding in the copied record); **endian** = only
the host byte order matters (fixed-width integers, no padding): the same on x86 and x64 Windows, wrong only on a
big-endian host; **none** = bytes only.

## 1. Save write and read (`src/h3/save`) - converted

All of these are now encoded field by field (`h3/io/le.h` little-endian codecs, record codecs in
`h3/save/save_records.h`). Each writer still makes the original's single write of the block, so the write sizes and
the checks on their results are unchanged; each reader reads the block once and decodes it.

| Record | Where (write / read) | Size | Fields | Pointers | x64 before |
|---|---|---|---|---|---|
| `HeroArtifact[19]` hero body slots | `SaveHero` / `ReadHero` | 0x98 (0x90 below version 31: 18 slots) | id, extra (int32) | none | endian (struct of 2 int32, no padding) |
| `HeroArtifact[64]` backpack | `SaveHero` / `ReadHero` | 0x200 | id, extra | none | endian |
| army `types[7]`, `counts[7]` | `SaveArmy` / `ReadArmy` (heroes, towns, mines, dwellings, garrisons, monsters) | 2 x 0x1c | int32 | none | endian |
| town `recruits[14]` | `SaveTown` / `ReadTown` | 0x1c | int16 | none | endian |
| town `dwellingBonus[14]` | `SaveTown` / `ReadTown` | 0x38 | int32 | none | endian |
| town `built`, `builtIncluded`, `buildable` | `SaveTown` / `ReadTown` | 3 x 8 | uint64 bitset<64> | none | endian |
| town `spells[5][6]` | `SaveTown` / `ReadTown` | 0x78 | int32 | none | endian |
| dwelling `counts[4]` | `SaveGenerator` / dwellings in `LoadObjectVector` | 8 | int16 | none | endian |
| timed event `resources[7]` (map and town events) | `SaveTimedEvent` / `ReadTimedEvent` | 0x1c | int32 | none | endian |
| town event `buildings` | `SaveFullMap` / `LoadTownEventList` | 8 | uint64 bitset<48> | none | endian |
| town event `creatures[7]` | `SaveFullMap` / `LoadTownEventList` | 0xe | uint16 | none | endian |
| resource quest `resources` | `SaveResourceQuest` / `LoadResourceQuest` | 0x1c | int32 | none | endian |
| seer hut reward | `SaveFullMap` (was 3 `memcpy`) / scalar reads | 0xc | rewardType, reward, reward2 (int32) | none | endian |
| shroud record entries | `SaveRecord` type 11 / scalar reads | 8 each | x, yz, before, after (uint16) | none | endian |
| `artifactMerchant[7]` | `SaveGame` / `ReadGame` | 0x1c | int32 | none | endian |
| packed position vectors (monoliths x16, whirlpools, gate positions, gate exits, creature bank lists) | `SaveVector` / `ReadPoints` | word count + 4 x n | uint32 / int32 | none | endian |
| universities | `SaveVector` | word count + 0x10 x n | RAW 16 bytes | none | none |
| black markets | `SaveGame` | count byte + 0x1c x n | RAW 0x1c bytes (`std::array`) | none | none (now copied element by element into the block, no reliance on the vector's contiguity) |
| scalars | `io::Word`/`io::Dword`/`io::U32` (save_io.h), `Reader::U16`/`U32`, `Put16`/`Put32`, `LegacyI16`/`LegacyI32` | 2 / 4 | - | - | endian (were `memcpy` of a host integer) |

Heap and stack values the original writes into saves (kept as opaque 4-byte or smaller values, never pointers in our
records): the monster quest's packed position word (`QuestTail::f44`, heap bits above 0x3ff), the boat position
word's stack bits (`SaveExtras::boatPositionBits`), the 32 header bytes after the map kind (`headerStack`) and the
save name buffer's bytes after the NUL (`nameBuffer`) - both stack garbage. The record classes' vtable (+0x00) and the
hero/boat pointer at +0x08 of the replay records are not written: the save takes the hero id (+0x1a) or the boat index
(+0x19) through the pointer, and our `EventRecord` keeps those ids (`hero`, `boat`). No pointer-sized field of ours is
written to a save.

Left as they are (byte arrays, no layout): hero `name`, `secSkill`, `secSkillPosition`, `primarySkill`,
`learnedSpells`, `availableSpells`, `blockedSlots`; town `guildSpells`; skill quest `primary`; the RAW images'
offset writes (`SavePlayer`, `SaveSetupOptions`, `SaveMapHeader`, `SaveCreatureBanks`, `SaveRecord`); `tileVision`;
`artifactBanned`, `randomArtifacts`, `bannedSkills`, `heroOwner`, `obeliskVisited`, `visited`, `keymasters`,
`cartographers`, `f1f644`, `f4e372`, `isDead`, campaign `b24`, the rumour buffers.

Proof: the save diff tests (Diff_SaveGame_*, Diff_LoadGame_*, the save round trips) compare our bytes with the
original's; the codecs have unit tests (`tests/unit/test_save_records.cpp`).

## 2. `.h3m` reading (`src/h3/map`) - list only

The map readers port the original's per-field `TAbstractFile::read` calls one to one, including their partial-read
semantics (a short read fills only the leading bytes of the destination; several reads are not checked). Most fields
are read into 4-byte byte slots (`Slot4`, `a8.b`, `aC.b`) or straight into RAW byte images (`MapHeader::raw`,
`ScenarioState::heroSetups`, the hero setup records), which are layout-free. The places that read straight into a
typed field (host-endian, layout-independent: fixed-width integers, no struct with padding or pointers):

| Where | Destination | Size | x64 |
|---|---|---|---|
| `h3m_events.cpp:19` `ReadTimedEvent` | `TimedEvent::resources` int32[7] | 28 | endian (a short read fills the leading bytes) |
| `h3m_quests.cpp:160` resource quest | `Quest::resources` std::array<int32,7> | 28 | endian |
| `h3m_events.cpp`, `h3m_town_events.cpp` | `firstDay`, `period` uint16; event count int32 | 2 / 4 | endian |
| `h3m_io.cpp:26,45` `ReadString`, `ReadLengthPrefixedString` | length uint32 | 4 | endian |
| `h3m_map.cpp:73,107-119` | dword/word locals | 2 / 4 | endian |
| `h3m_objects.cpp` (about 25 sites: army type/count words, amounts, templates, counts, artifact ids, factions) | int16/uint16/int32/uint32 locals and fields | 2 / 4 | endian |
| `h3m_scenario.cpp:232`, `h3m_towns.cpp:37,60,64,89` | counts, ids, army words | 2 / 4 | endian |
| `h3m_towns.cpp:74,76,103` | `built`, `disabled`, event `buildings` uint64 from 6 bytes (`memcpy`) | 6 | endian |
| `h3m_map.cpp:81,99,103` | `msk` name, 6-byte masks | 6-8 | none |

None of them breaks on x64. Converting them means wrapping each read in a byte slot plus a decoder while keeping the
partial-read behaviour (a 28-byte read that stops after 9 bytes must leave the other 19 bytes of the destination as
they were); worth doing together with the map codec of 3.6, not here. Not file images, also listed for completeness:
`campaign_file.cpp:319,323` and `score.cpp:21,22` copy exe tables (`int32` arrays) from the exe image.

## 3. Campaign files (`src/h3/campaign`) - list only

`campaign_file.cpp` reads the `.h3c` header and scenarios with `Get(f, p, n)` / `GetValue<T>(f, v)` (a host
integer of `sizeof(T)` bytes: int8/int16/int32 only) and strings; `Get(f, b.skills.data(), 4)` reads bytes. No struct
is read whole: x64 endian only. The campaign part of the save (`SaveCampaign` / `ReadCampaign`) writes field by field
(bytes, dwords, low words); its crossover heroes go through `SaveHero` (section 1).

## 4. Network game-state transfer (`src/h3/net`) - list only

| Where | Record | Size | Pointers | x64 |
|---|---|---|---|---|
| `remote.h` `NetMsg` (CNetMsg), sent as raw memory (`remote.cpp:240` `Send(msg, msg->size)`), compressed past the header (`remote.cpp:184-213`) | from, dpidFrom, subType, size, uncompressedSize | 0x14 (static_assert) | none | endian |
| `net_game.h:323-326` `MsgPlayerPos`, `MsgDpid`, `MsgClaimGarrison`; `remote.cpp` `PingMsg`, `DpidMsg` | NetMsg + int32/uint32 fields | 0x18 / 0x1c | none | endian (no static_assert on these sizes yet) |
| `save_transfer.cpp:35-38,83,155-159,392,495` | the save transfer messages: NetMsg header copied into a byte vector, block number/size dwords, the save's bytes | 0x1c + block | none | endian; the payload is the save file itself (section 1) |
| `save_diff.cpp` (CDiffFile) | 12-byte diff header and run headers (`memcpy` of uint32) | 12 / 8 | none | endian |
| `net_combat.cpp:278-283`, `net_game.cpp:1105-1108` | the hero's skill message: header, id, secSkill (28 bytes), primarySkill (4), secSkillCount (int32) at fixed offsets | 0x3c | none | endian |
| `net_game.cpp:855-857` | a hero image's x/y/z words at +0, +2, +4 | 2 each | none | endian |
| `net_game.h:46` `NetPlayerInfo` (CNetPlayerInfo) | dpid, name[24], version | 0x20 (static_assert) | none | endian; in memory only (fields copied one by one) |
| `transport.cpp` | our TCP transport frames: written and read field by field (`W`/`R` with `PutU32`, GUIDs as 16 bytes) | - | none | endian |
| `dplay_com.h` `DpName`, `DpSessionDesc2`, `DpLConnection`, `DpChat` | DirectPlay API structs (pointer members) filled for the in-process COM interface (`transport.cpp:1037-1057`, `1315-1325`, `1400-1418`) | 0x10.. on x86 | **yes** (`char*`, `void*`) | **layout**, but never written to a file or the wire: they are the DirectPlay ABI of the process itself, rebuilt from the transport's own fields. The `static_assert(sizeof(DpName) == 0x10 \|\| sizeof(void*) != 4)` already allows the x64 size. |

So the network wire format is pointer-free and the same on x64; the only pointer-holding structs are API structs,
which are correct per build. Classic network play keeps the original protocol (3.6); an x64 mod version talks to an
x86 original only if these messages keep their sizes, which they do.

## 5. Resource formats (outside the task, noted)

`#pragma pack(push, 1)` file images: `res/lod.h` (LOD entry), `res/def.h` (DEF headers), `res/font.h` (FNT header).
Fixed-width integers and char arrays only: endian, not layout. Not converted.

## Result

The only places whose bytes would change on x64 are the DirectPlay API structs, which never reach a file. Every
whole-record copy in the save path is now an explicit field codec; the `.h3m`, campaign and network paths copy only
fixed-width integers (host little-endian), listed above for the map/save codec work of 3.6.

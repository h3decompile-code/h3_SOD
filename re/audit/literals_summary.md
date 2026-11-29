# Literal audit (tools/scripts/literal_audit.py)

Numeric literals in code outside their destination (0 and 1 not counted), per module and class; `named` = already in a constexpr / enum / const table / static_assert; `limits` = fixed-count rows for the `Limits` work (named ones included). Classes: docs/architecture-plan.md, section 4.

| module | unnamed | addr | offset | id | bit | balance | limit | ui | quirk | unclass | named | limits |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| app | 698 | 0 | 21 | 148 | 67 | 48 | 66 | 185 | 0 | 163 | 177 | 16 |
| app/control | 138 | 0 | 0 | 11 | 37 | 6 | 5 | 0 | 0 | 79 | 48 | 0 |
| h3/adv | 1742 | 6 | 85 | 365 | 232 | 467 | 96 | 0 | 2 | 489 | 1500 | 27 |
| h3/av | 117 | 0 | 2 | 16 | 3 | 19 | 8 | 0 | 0 | 69 | 40 | 0 |
| h3/campaign | 76 | 8 | 3 | 13 | 6 | 16 | 1 | 0 | 0 | 29 | 105 | 0 |
| h3/combat | 941 | 88 | 57 | 125 | 20 | 337 | 63 | 0 | 2 | 249 | 891 | 7 |
| h3/content | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 2128 | 5 |
| h3/core | 93 | 0 | 1 | 8 | 24 | 18 | 3 | 0 | 0 | 39 | 249 | 0 |
| h3/game | 960 | 110 | 9 | 215 | 39 | 216 | 54 | 0 | 0 | 317 | 830 | 10 |
| h3/io | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 0 |
| h3/map | 1177 | 0 | 118 | 241 | 203 | 98 | 108 | 0 | 0 | 409 | 442 | 21 |
| h3/mod | 20 | 0 | 0 | 4 | 0 | 9 | 0 | 0 | 0 | 7 | 243 | 0 |
| h3/mod/h3mod | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 5 | 0 |
| h3/model | 25 | 0 | 0 | 7 | 0 | 5 | 11 | 0 | 0 | 2 | 26 | 9 |
| h3/net | 392 | 0 | 26 | 107 | 36 | 16 | 49 | 0 | 0 | 158 | 373 | 9 |
| h3/play | 314 | 0 | 19 | 123 | 6 | 35 | 47 | 0 | 0 | 84 | 155 | 10 |
| h3/res | 788 | 0 | 10 | 90 | 136 | 120 | 41 | 0 | 1 | 390 | 1524 | 1 |
| h3/rmg | 471 | 0 | 6 | 117 | 11 | 127 | 11 | 0 | 0 | 199 | 976 | 3 |
| h3/save | 833 | 0 | 150 | 138 | 67 | 23 | 32 | 0 | 0 | 423 | 86 | 8 |
| h3/town | 51 | 0 | 5 | 1 | 2 | 16 | 6 | 0 | 0 | 21 | 86 | 2 |
| h3/ui | 382 | 0 | 3 | 60 | 32 | 26 | 7 | 166 | 0 | 88 | 273 | 0 |
| h3/ui/advmap | 941 | 0 | 5 | 76 | 28 | 50 | 32 | 506 | 2 | 242 | 548 | 8 |
| h3/ui/combat | 957 | 14 | 10 | 180 | 5 | 102 | 15 | 487 | 1 | 143 | 474 | 2 |
| h3/ui/menu | 2452 | 7 | 63 | 304 | 12 | 82 | 99 | 1487 | 4 | 394 | 980 | 15 |
| h3/ui/mods | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 191 | 0 |
| h3/ui/screens | 5398 | 0 | 11 | 525 | 23 | 208 | 106 | 3969 | 0 | 556 | 3507 | 56 |
| **total** | 18966 | 233 | 604 | 2874 | 989 | 2044 | 860 | 6800 | 12 | 4550 | 15858 | 209 |

Fixed-count limits by kind: army7 56, backpack64 5, heroes156 43, map144 12, player_mask 13, players8 37, towns48 28, worn19 15

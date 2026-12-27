# Literal audit (tools/scripts/literal_audit.py)

Numeric literals in code outside their destination (0 and 1 not counted), per module and class; `named` = already in a constexpr / enum / const table / static_assert; `limits` = fixed-count rows for the `Limits` work (named ones included). Classes: docs/architecture-plan.md, section 4.

| module | unnamed | addr | offset | id | bit | balance | limit | ui | quirk | unclass | named | limits |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| app | 616 | 0 | 22 | 145 | 41 | 40 | 76 | 163 | 0 | 129 | 452 | 15 |
| app/control | 123 | 0 | 0 | 11 | 35 | 18 | 5 | 0 | 0 | 54 | 204 | 0 |
| app/media | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1463 | 0 |
| app/platform | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 7 | 0 |
| app/replay | 737 | 0 | 2 | 106 | 32 | 445 | 18 | 0 | 0 | 134 | 612 | 2 |
| h3/adv | 1847 | 118 | 81 | 358 | 240 | 474 | 104 | 0 | 1 | 471 | 1753 | 28 |
| h3/av | 118 | 0 | 1 | 18 | 3 | 19 | 8 | 0 | 0 | 69 | 43 | 0 |
| h3/campaign | 77 | 8 | 3 | 13 | 6 | 17 | 1 | 0 | 0 | 29 | 119 | 0 |
| h3/combat | 955 | 88 | 57 | 132 | 20 | 336 | 67 | 0 | 0 | 255 | 936 | 10 |
| h3/content | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 2128 | 5 |
| h3/core | 93 | 0 | 1 | 8 | 24 | 18 | 3 | 0 | 0 | 39 | 250 | 0 |
| h3/game | 982 | 117 | 7 | 218 | 40 | 219 | 54 | 0 | 0 | 327 | 1023 | 10 |
| h3/io | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 0 |
| h3/map | 1410 | 0 | 100 | 317 | 236 | 105 | 119 | 0 | 0 | 533 | 591 | 26 |
| h3/mod | 140 | 0 | 1 | 45 | 23 | 16 | 3 | 0 | 0 | 52 | 314 | 1 |
| h3/mod/h3mod | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 5 | 0 |
| h3/model | 25 | 0 | 0 | 7 | 0 | 5 | 11 | 0 | 0 | 2 | 26 | 9 |
| h3/net | 383 | 0 | 26 | 97 | 36 | 17 | 49 | 0 | 0 | 158 | 393 | 10 |
| h3/play | 312 | 0 | 19 | 125 | 9 | 34 | 41 | 0 | 0 | 84 | 205 | 9 |
| h3/res | 833 | 0 | 10 | 106 | 147 | 134 | 39 | 0 | 1 | 396 | 1784 | 1 |
| h3/rmg | 467 | 0 | 6 | 117 | 11 | 126 | 11 | 0 | 0 | 196 | 1004 | 3 |
| h3/save | 930 | 0 | 143 | 168 | 92 | 33 | 38 | 0 | 0 | 456 | 209 | 9 |
| h3/town | 59 | 0 | 5 | 4 | 0 | 18 | 9 | 0 | 0 | 23 | 113 | 2 |
| h3/ui | 406 | 0 | 1 | 54 | 35 | 27 | 9 | 185 | 0 | 95 | 481 | 0 |
| h3/ui/advmap | 901 | 0 | 2 | 82 | 39 | 49 | 37 | 494 | 2 | 196 | 656 | 8 |
| h3/ui/combat | 1000 | 14 | 11 | 196 | 5 | 120 | 16 | 481 | 0 | 157 | 761 | 2 |
| h3/ui/menu | 1875 | 9 | 59 | 285 | 12 | 79 | 93 | 991 | 1 | 346 | 1834 | 16 |
| h3/ui/mods | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 400 | 0 |
| h3/ui/screens | 5112 | 0 | 10 | 562 | 32 | 212 | 110 | 3663 | 0 | 523 | 5041 | 55 |
| **total** | 19401 | 354 | 567 | 3174 | 1118 | 2561 | 921 | 5977 | 5 | 4724 | 22808 | 221 |

Fixed-count limits by kind: army7 62, backpack64 5, heroes156 46, map144 10, player_mask 14, players8 41, towns48 28, worn19 15

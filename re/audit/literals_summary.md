# Literal audit (tools/scripts/literal_audit.py)

Numeric literals in code outside their destination (0 and 1 not counted), per module and class; `named` = already in a constexpr / enum / const table / static_assert; `limits` = fixed-count rows for the `Limits` work (named ones included). Classes: docs/architecture-plan.md, section 4.

| module | unnamed | addr | offset | id | bit | balance | limit | ui | quirk | unclass | named | limits |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| app | 699 | 0 | 21 | 148 | 67 | 49 | 66 | 185 | 0 | 163 | 176 | 16 |
| app/control | 138 | 0 | 0 | 12 | 37 | 6 | 5 | 0 | 0 | 78 | 48 | 0 |
| h3/adv | 2950 | 6 | 85 | 843 | 484 | 509 | 287 | 0 | 2 | 734 | 1768 | 152 |
| h3/av | 117 | 0 | 2 | 16 | 3 | 19 | 8 | 0 | 0 | 69 | 40 | 0 |
| h3/campaign | 192 | 8 | 3 | 49 | 13 | 21 | 25 | 0 | 1 | 72 | 95 | 17 |
| h3/combat | 2488 | 88 | 57 | 811 | 118 | 566 | 141 | 0 | 2 | 705 | 1108 | 27 |
| h3/content | 877 | 0 | 0 | 875 | 0 | 0 | 2 | 0 | 0 | 0 | 920 | 5 |
| h3/core | 93 | 0 | 1 | 8 | 24 | 18 | 3 | 0 | 0 | 39 | 249 | 0 |
| h3/game | 1347 | 110 | 9 | 353 | 45 | 258 | 136 | 0 | 2 | 434 | 898 | 28 |
| h3/map | 1855 | 0 | 118 | 625 | 350 | 115 | 135 | 0 | 2 | 510 | 443 | 33 |
| h3/mod | 20 | 0 | 0 | 4 | 0 | 9 | 0 | 0 | 0 | 7 | 7 | 0 |
| h3/model | 25 | 0 | 0 | 7 | 0 | 5 | 11 | 0 | 0 | 2 | 23 | 9 |
| h3/net | 412 | 0 | 22 | 109 | 36 | 16 | 49 | 0 | 0 | 180 | 372 | 9 |
| h3/play | 327 | 0 | 19 | 128 | 6 | 42 | 47 | 0 | 0 | 85 | 155 | 10 |
| h3/res | 849 | 0 | 10 | 132 | 141 | 120 | 41 | 0 | 1 | 404 | 1492 | 1 |
| h3/rmg | 878 | 0 | 7 | 262 | 51 | 137 | 73 | 0 | 0 | 348 | 946 | 18 |
| h3/save | 1012 | 0 | 151 | 225 | 72 | 39 | 51 | 0 | 0 | 474 | 75 | 22 |
| h3/town | 201 | 0 | 5 | 43 | 5 | 41 | 38 | 0 | 0 | 69 | 92 | 16 |
| h3/ui | 401 | 0 | 3 | 77 | 33 | 25 | 7 | 166 | 0 | 90 | 266 | 0 |
| h3/ui/advmap | 1201 | 0 | 5 | 222 | 78 | 48 | 53 | 545 | 2 | 248 | 523 | 21 |
| h3/ui/combat | 1176 | 14 | 10 | 314 | 8 | 105 | 41 | 498 | 1 | 185 | 527 | 5 |
| h3/ui/menu | 2771 | 7 | 68 | 485 | 12 | 93 | 121 | 1566 | 4 | 415 | 929 | 21 |
| h3/ui/screens | 5896 | 0 | 11 | 904 | 37 | 171 | 184 | 4036 | 0 | 553 | 3588 | 116 |
| **total** | 25925 | 233 | 607 | 6652 | 1620 | 2412 | 1524 | 6996 | 17 | 5864 | 14740 | 526 |

Fixed-count limits by kind: army7 205, backpack64 20, heroes156 66, map144 15, player_mask 11, players8 151, towns48 29, worn19 29

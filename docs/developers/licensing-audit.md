---
id: developers-licensing-audit
title: Donor Licence Compatibility Audit
category: developers
summary: Audit record of donor source licences, how they combine with ForeverCore and the module's AGPL-3.0 grant, and release gates.
tags: [license, legal, audit, compliance]
relates_to:
  - developers-architecture
  - developers-donor-hierarchy
---

# Donor licence compatibility audit

**Status:** Open

**Scope:** donor-derived source and data in this repository, and the module's combination with ForeverCore

**Baseline reviewed:** module repository `main` at `0774a3e10c5529b315cd7f55306ebeadd94c0f58`; core pinned in `forever/PINNED_CORE`

This is an engineering provenance record, not legal advice. A repository-level licence file is evidence, but retained file headers and upstream history can grant different or additional terms. Compatibility must be established for the actual files included in a build.

## Licences of the two sides

| Component | Grant | Evidence |
| :--- | :--- | :--- |
| This repository's original work | AGPL-3.0-or-later | `LICENSE` (AGPL-3.0 text) and `NOTICE.md` ("AGPL-3.0-or-later") |
| ForeverCore | GPL-2.0-or-later in its source headers; `COPYING` holds the GPL-2.0 text | core `COPYING`; core source headers ("either version 2 of the License, or (at your option) any later version") |

`GPL-2.0-or-later` can be taken under GPL-3.0 terms, which the AGPL-3.0 module can combine with. A donor file that is `GPL-2.0-only` is not compatible with either side without additional permission; such a file must stay out of the combined build or be replaced.

## Initial donor matrix

| Donor | Pinned evidence reviewed | Use recorded in provenance | Current finding |
| --- | --- | --- | --- |
| `Shyalya/tortoise-wow@1f9497e` | Root `LICENSE`: AGPL-3.0 | Foundational Tortoise/Vanilla PlayerBots tree copied as a baseline | Repository-level grant is AGPL-3.0; retained upstream notices still need a file-by-file map |
| `cmangos/playerbots@c33dfac` | No root `LICENSE` or `COPYING` found at the pinned tree root | Underlying PlayerBots behavior and vendored lineage | **Unresolved:** establish grants from file notices and upstream history before treating code as GPL-2.0-only or GPL-2.0-or-later |
| `cmangos/mangos-classic@9b682be` | Root `LICENSE`: GPL-2.0 text | Host/API patterns, mostly reimplemented | No copied body is identified by the current provenance entries; if one is added, record the exact grant variant |
| `mangoszero/server@1817ae1` | Root `LICENSE`: GPL-3.0 text | Lifecycle patterns, recorded as reimplemented | Compatible as a reference; any future copied body must retain its grant and notices |
| `mod-playerbots/mod-playerbots@5397110cba48` | Root `LICENSE`: GPL-2.0 text; sampled ported source headers grant version 2 or later | Modern generic strategies and nine class contexts | Headered GPL-2.0-or-later files can move to GPLv3-compatible terms; audit all copied/ported files rather than extrapolating from the sample |
| `mod-playerbots/mod-playerbots@b6696bdb` (data only) | Root `LICENSE`: GPL-2.0 text; `data/sql/playerbots/base/ai_playerbot_texts.sql` carries no file header | Full `ai_playerbot_texts` seed (1,739 rows) ported as `data/sql/world/20260913090000_world.sql`, INSERT-only | **Unresolved:** headerless data file, exact grant variant (only vs or-later) not established from the file itself; release gate applies before distribution. The module builds its text manager now but reads only the 52 rows listed in the next row; the rest of the seed stays a repository asset. |
| `mod-playerbots/mod-playerbots@b6696bdb` (data only; bot text delivery) | Root `LICENSE`: GPL-2.0 text; `data/sql/playerbots/base/ai_playerbot_texts.sql` carries no file header | 52 rows of the 44 names the engine asks for, copied into `forever/sql/world/2026_11_27_00_tortoisebots_bot_texts.sql` with the English and eight locale cells and seed order kept; the item-use row is respelled to `%target`, the key the engine fills | **Unresolved:** the same headerless data file and an unestablished grant variant; the release gate applies before a build that ships the rows is distributed. |
| `Shyalya/tortoise-wow@05ba90b2` (data only) | Repository root `LICENSE`: AGPL-3.0; the `modules/mod-playerbots` subtree carries no `LICENSE` of its own and `sql/world/classic/ai_playerbot_weightscales.sql` has no file header | Vanilla spec weight scales (28 spec rows, 180 stat-weight rows) ported as `data/sql/world/20260916090001_world.sql`; ForeverCore delivery is `forever/sql/world/2026_11_20_20_tortoisebots_weightscales.sql` (29 scales, 238 weights) | **Unresolved:** headerless data file inside an AGPL-3.0 repository whose own upstream grant is not established from the file itself; release gate applies |
| `T-imothy/tortoise-wow@0fb4d7c` branch `mantech-turtle` (data only; file blob `7497bbaf`, last changed in `8415f1b`; Shyalya `mod-playerbots` lineage) | Fork root `LICENSE`: AGPL-3.0; the `modules/mod-playerbots` subtree carries no `LICENSE`, `COPYING` or `NOTICE`; `sql/world/classic/ai_playerbot_named_location.sql` has no file header | `FISH_LOCATION` fishing spots ported as `data/sql/world/20261013150000_world.sql`: 52,766 of the dump's 54,038 rows (maps 0 and 1; 1,264 instance-map rows and 8 rows with no terrain height left out). The 17 `AV_*` named points (map 30) are ported as `data/sql/world/20261013100000_world.sql`: the same dump, a DELETE of the `AV_` names, then the 17 rows; delivered together as `forever/sql/world/2026_11_30_00_tortoisebots_named_locations.sql` | **Unresolved:** headerless data file inside an AGPL-3.0 repository, same grant gap as the weight scales. ForeverCore reads these rows through `ai_playerbot_named_location`; the Turtle-tree migration is their recorded source |
| `jrad7/mod-dungeon-clear@da0bdfbc` | Root `LICENSE`: AGPL-3.0-or-later; `DungeonClearMath.cpp` carries the AzerothCore AGPL v3 header | The pull aggro-count estimate (`EstimateAggroCount`), rewritten as `ai/playerbot/PullAggroEstimatePolicy.h` with the vanilla core's wake-up rules; no block copied verbatim | AGPL into AGPL; the file header names the donor file, function and commit |
| `jrad7/mod-dungeon-clear@da0bdfbc` (walk ring) | Root `LICENSE`: AGPL-3.0-or-later; `DungeonClearMath.cpp`'s header (the base of `PullAggroEstimatePolicy.h`) | The walk/stand/fight-point ring, its call-for-help hops and the drag sweep (`EstimateAggroRing`, `ReadPullJoiners`, `ReadPullAhead`) are new code written from TortoiseBots' own measurements; no donor source was read or copied for it | AGPL into AGPL; the new code adds no donor-derived block, and the file's existing header names the donor file, function and commit |
| `jrad7/mod-dungeon-clear@da0bdfbc` (rez hold) | Root `LICENSE`: AGPL-3.0-or-later; `DcRezDecision.h` carries the AzerothCore AGPL v3 header | The resurrection-hold decision idea (`DcRezDecision`: hold while a living resurrector can act, wait for its mana, fall back to the revive order), rewritten as `runtime/RezHoldPolicy.h` with 1.12 classes and spells; no block copied verbatim | AGPL into AGPL; the file header names the donor file, function and commit |
| `NathanHandley/mod-ah-bot-plus@f6858329` | Root `LICENSE` / `AuctionHouseBot.cpp` header: Trinity/MaNGOS/Nathan Handley copyright, GPL-2.0-or-later ("either version 2 of the License, or (at your option) any later version") | AH bot seller/buyer service, item pool filtering, and pricing/stack logic (`AhBotService`, `AhBotSellerAccount`, `AhBotItemPool`, `AhBotPricing`), adapted first for Turtle WoW 1.12 data and then for ForeverCore's auction house | GPL-2.0-or-later; retained donor copyright and notice plus commit pinned in ported file headers |
| `Karrz1/TrinityCore` branch `forever-bots` (core) | `COPYING`: GPL-2.0 text; headers grant version 2 or later | Target core | The combined build must satisfy AGPL-3.0 and every included module component's compatible terms; GPL-2.0-or-later is compatible |
| `Karrz1/Karrz-playerbots-wow-forever@f61b4b4` (design idea only) | Root `LICENSE`: GPL-2.0 text | The boss movement owner rule (`ai/playerbot/BossMovementOwnerPolicy.h`): Karrz's `RaidOrder` keeps the move, the post (`at_post`, `post_enemy`) and the attack target apart (`Bot/Raid/RaidOrder.h`, `RaidCombat.cpp`, `RaidBrain.cpp`), read as the design for one owner per bot per tick; new code written for our row engine, no block copied | No donor code or data enters the module; the header cites the files and commit |
| `Karrz1/TrinityCore` branch `forever-bots` (dungeon tactics data, `b441bf74e0`) | Branch tree: GPL-2.0 (`COPYING`; headers grant version 2 or later); the author agreed to reuse with credit | The boss spell tactics of `src/modules/PlayerbotV2/Bot/Dungeon/Tactics/DungeonTacticsData_stockade.cpp`, `_sfk.cpp` and `_bfd.cpp` are converted (data rows and mapping only, no donor C++) by `forever/tools/karrz_tactics_convert.py` into `forever/sql/world/2026_12_01_00_tortoisebots_boss_tactics_karrz.sql` | GPL-2.0-or-later; the migration header and the converter name the donor files, branch and commit |
| `Warkdev/BestInSlotClassic@302ab4ecca` (data only) | Root `LICENSE.txt`: the GNU GPL version 2 text with no copyright line and no "or any later version" clause; `README.md` credits the theorycrafting sources and states no grant; GitHub classifies the repository as `GPL-2.0` (only) | Best-in-slot rankings per class, spec, phase and slot, parsed by `tools/hire_gear/sources/bisclassic/parse.py` into `tools/hire_gear/data/bisclassic.json.gz`; the add-on's Lua files are not vendored. `tools/hire_gear/generate.py` picks the hire-gear sets from those rankings and `forever/tools/gen_hire_tiers.py` writes them as `forever/sql/world/2026_11_25_01_tortoisebots_hire_gear.sql` | **Unresolved:** the licence file states version 2 without an or-later clause, so the rankings are GPL-2.0-only as far as the files show, which AGPL-3.0 cannot absorb. The derived tier rows reach the module's shipped SQL, so the release gate blocks a distributed build until the author's permission or a compatible replacement is recorded |

## Release gate

Before publishing a binary or operating a combined network service:

- [ ] Map every copied or ported file to its donor repository, pinned commit and source path (donor table above; per-change detail in the pull request and Git history).
- [ ] Record the effective expression for each mapped file (`GPL-2.0-only`, `GPL-2.0-or-later`, `GPL-3.0`, `AGPL-3.0`, or unresolved) and the evidence supporting it.
- [ ] Preserve donor copyright and licence notices in copied/ported files.
- [ ] Resolve every GPL-2.0-only or unclear component before combining it with the AGPL-3.0 module, either through additional permission or a clean compatible replacement.
- [ ] Reconcile `NOTICE.md`, README badges/metadata and release artifacts with the completed matrix.
- [ ] Have the completed matrix reviewed by a qualified open-source licensing professional if the project will be publicly deployed or distributed.

Until those checks are complete, the documentation must not state categorically that every standalone module source file is uniformly GPL-2.0 or that the combined binary is automatically AGPL-3.0 merely because the module's own grant is AGPL-3.0.

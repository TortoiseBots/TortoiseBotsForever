# What real WoW Forever players use (aotc.gg, read 2026-11-24)

Statistics from aotc.gg, which reads the official WoW Forever armory. They show what real players run on the
Forever trees and items, not on Turtle 1.18.1. Use them as a reference for bot behaviour on ForeverCore. The core's own
data (DB2 and the world database) still wins when the two disagree.

The files without a `pvp` in their name cover every region and realm type. The `pvp` files are the same pages read
with only one PvP ruleset of the site's "Region and ruleset" filter selected at a time (US PvP, EU PvP, KR PvP,
TW PvP), so they show where PvP-realm players build and gear differently. "60" means level 60 characters. A spec on
aotc.gg is the tree that holds the most points.

| File | What |
|---|---|
| `talent-picks.csv` | For every spec, level group (`10-19` … `50-59`, `60`, `all`) and talent: the share of characters with enough points who took it (`pick_pct`), the usual rank, the talent's spell id, and its place in the tree (`tab`, `row`, `col`). `our_trait_node`, `our_talent_id` and `our_max_rank` match it to our trees in `talent-trees-70959.csv` (from PR #235) by class and name. All 9,807 rows match. |
| `talent-picks-pvp.csv` | The same columns as `talent-picks.csv` plus `ruleset` (`US PvP` … `TW PvP`), one set of rows per ruleset. Written by the PvP pass (the file appears with the first PvP pass); the four rulesets together are the PvP sample the diff uses. |
| `pvp-talent-diff.md` | Per spec, the talents whose level-60 pick rate on the PvP realms differs from `talent-picks.csv` by more than the threshold (15 percentage points unless the compare step is told otherwise). The PvP rate is the four rulesets weighted by eligible characters, and the table shows each talent's all-realm rate, PvP rate, change, character count and how many rulesets contributed. Generated, never edited by hand. |
| `talent-tree-points.csv` | Average points per tree for every spec and level group. It shows how the points move into each tree while players level. |
| `talent-splits-60.csv` | The 20 most common point splits (e.g. `12/8/31`) per spec at 60, with share and character count. |
| `stat-priority-60.csv` | aotc.gg's stat priority per spec at 60: order, stat and weight, highest first. Stats the site marks as about equal share an order number (`about_equal_to_previous` = yes). |
| `gear-60.csv` | The 20 most worn items per slot, and item-set bonus use (`Set: …` rows), per spec at 60. `population` is `best_geared` (the top-geared characters) or `all_60`. `wowhead_id` is the item id. |
| `enchants-60.csv` | The most used enchants per slot, per spec at 60, in the same two populations. `wowhead_id` names the item that teaches or applies the enchant (empty for "No enchant"). |
| `gear-pvp.csv`, `enchants-pvp.csv` | The gear and enchant pages read per PvP ruleset, in the columns of `gear-60.csv` and `enchants-60.csv` plus `ruleset`. Only written when those pages carry the same filter; a pass logs a note and skips them when they do not. |
| `spec-population.csv` | The share of each spec among a class's level 60 characters. |
| `census-classes.csv` | Every class: characters tracked, Alliance and Horde counts, characters at 60 and their share of the class. |
| `census-races.csv` | Every race: faction, share of its faction, share of female characters. |
| `census-class-gender.csv` | Share of female characters per class. |
| `census-race-class-pairs.csv` | The 10 most and 10 least played race and class pairs. |
| `census-levels.csv` | Characters per level from 10 to 60 (Blizzard hides lower levels). The median is 24; 2.9% are 60. |
| `behaviour-stats.csv` | Lifetime totals: causes of death (Normal and PvP rulesets), how players travel (flight path, hearthstone, summon, portal), what they consume (drinks, food, potions, bandages, elixirs, healthstones) and the favourite bandages. |
| `new-forever-bosses.csv` | Bosses that are new in WoW Forever, their instance, and the share of characters who killed each. |
| `legacy-achievements.csv` | The 65 achievements that award a Legacy Point (raids, dungeons, reputations, PvP ranks, Field of Honor weeks, class levels, professions). They name Forever-only content such as Hyjal Summit, the Barrow Deeps and the Darkspear Islands factions. |

## Limits

- aotc.gg reads the live Forever game. Our pinned ForeverCore build can differ; check a talent or item against the
  core before code uses it.
- These are human choices. Bots should follow the common ones, not every outlier: low `pick_pct` rows are noise.
- There is no levelling route data (zones, quests). The level groups only tell how talent points are spent.
- No raw player names or guilds are kept here.

## Refreshing

The site blocks plain HTTP clients with a bot check, so read it from a normal browser and do not try to get around
the check. Only the owner does this, in a browser they use normally.

Each `recv.py` start writes into its own run folder (`<raw-dir>/run-<UTC timestamp>`), printed at startup, and each
PvP pass leaves a small `run-<stamp>.json` declaration of what it set out to read. A page the script refused leaves
no dump behind, and an earlier session's dumps stay where they are, so converting a run folder reads exactly that
session. Keep the printed folder: it is the `<run-dir>` the convert step takes.

### All realms (default pass)

1. `python3 -I forever/tools/aotc/recv.py <raw-dir>`: a small receiver on 127.0.0.1:8799 that saves each page as JSON
   in a new run folder. Leave it running for the whole pass.
2. Open any `https://www.aotc.gg/forever/...` page, paste `forever/tools/aotc/scrape.js` into the DevTools console and
   keep the tab in front. About an hour; `window.__aotcLog` shows one `ok` line per page and ends with `DONE`.
3. `python3 -I forever/tools/aotc/convert.py <run-dir> forever/data/aotc forever/data/waterys/talent-trees-70959.csv`
   writes every CSV file above. It also writes `talent-unmatched.csv`, which lists talents not found in our trees.
   That file should be empty; do not commit it.

### PvP realms (PvP pass)

The same receiver and the same console. For each of the four PvP options of the "Region and ruleset" filter (US PvP,
EU PvP, KR PvP, TW PvP) the script opens a freshly loaded page, switches the site's other realm types off *before*
it selects that ruleset, and then proves the numbers on the page belong to it before reading them: the page's own
results label must name that ruleset, and the result rows must change after the selection (or the page must already
have shown that ruleset alone and name it). The label is required — rows that merely changed, with no ruleset named,
are not accepted, because they can be a half-applied selection. Each talent level group and each gear or enchant tab
is checked the same way. A page that cannot be proven is logged with `ERR` and is not posted, so a slow, failed or
changed site shows up as missing PvP files, never as all-realm or mixed numbers filed as PvP.

1. Start `recv.py <raw-dir>` as above and note the run folder it prints. One folder can hold a default pass and a
   PvP pass; the PvP dumps have their own names (`talents_pvp_<class>_<spec>_<ruleset>.json`, `gear_pvp_*`,
   `enchants_pvp_*`). A new receiver start gets a new folder, so a second PvP attempt cannot mix with the first.
2. Open any `https://www.aotc.gg/forever/...` page, type `window.__aotcPvpOnly = 1` in the DevTools console, then paste
   `forever/tools/aotc/scrape.js`. Keep the tab in front. `window.__aotcLog` starts with `PVP start US PvP`, then one
   `ok pvp ...` line per page and ruleset, and ends with `DONE PVP`.
   - About 10–15 minutes per ruleset for the talent grids (27 specs x 7 level groups), plus about 15–20 minutes per
     ruleset for gear and enchants. The whole pass is about two hours, so it is fine to run it one ruleset at a time:
     with the receiver running, call `window.__aotcPvp({rulesets: ['US PvP']})` in the same tab (the script is still
     loaded), or `window.__aotcPvp({rulesets: ['EU PvP'], kinds: ['talents']})` for talents only. `kinds` takes
     `talents`, `gear` and `enchants`.
   - Only those four PvP labels are accepted: `window.__aotcPvp({rulesets: ['US Normal']})` logs an `ERR` and runs
     nothing, so a Normal or Roleplay realm can never end up in a PvP file.
   - A page whose log line starts with `ERR` was not posted. That is deliberate: if the filter or its selected state
     cannot be read, if the result rows carry no ruleset label, if the numbers do not change, or if the page names
     another ruleset, the script skips the page instead of filing all-realm numbers as PvP. The log says which of
     those it saw, and names what the filter offered, so a changed filter label is easy to see.
   - If the gear or enchant pages have no ruleset filter, the log says so once and those two files are not written.
3. Run the same convert command on that run folder. A run folder that holds only PvP dumps is fine: the all-realm
   files are left as they are, and the PvP rows are compared against the `talent-picks.csv` already in
   `forever/data/aotc`. The pass writes `talent-picks-pvp.csv`, `gear-pvp.csv`, `enchants-pvp.csv` (when those dumps
   exist) and `pvp-talent-diff.md` into `forever/data/aotc`. A PvP dump whose `ruleset` is not one of the four PvP
   labels, or whose file name does not end with its own ruleset (`…_us-pvp.json`), is printed and skipped. The run
   also prints the rulesets its dumps cover and `missing PvP captures (N): …` for every page the pass declared but
   did not post, so a skipped page is visible before the report is used. The diff uses level 60 and calls a talent
   different at more than 15 percentage points; `--pvp-threshold 10` changes that, and `--pvp-levels all` compares
   the all-level data instead.
4. Read `pvp-talent-diff.md` before anything uses it: a talent near the threshold with few PvP characters is weak
   evidence, and the `PvP chars` and `PvP rulesets` columns say how much data stands behind the row.

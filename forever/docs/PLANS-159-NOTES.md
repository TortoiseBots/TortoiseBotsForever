# TBF #159: the vanilla dungeon plans, re-anchored to this world (2026-11-23)

Branch `waterys/dungeon-plans-159` off `origin/dev` (09463517a). Zero core changes, zero module code changes: plan rows
(`forever/sql/world/2026_11_23_10` to `_26`), their spawn data (`forever/data/plans`), the generator and its test.

## 1. Why the rows had to change

The plan files are the agent's (`forever-agent/dungeons/<plan>.json`), written on Turtle WoW. `plan-export --forever`
turns them into this module's rows, but every unit row keeps its Turtle position, and `.tb plan check` matches unit rows
to the pinned world DB's creature spawns (TbPlanMatch.h: 5 yd matched, 15 yd near, one-to-one). On dev, the Deadmines rows
(`2026_11_20_11`, an export of forever-agent b7c87854) check offline as **161 matched, 15 near, 47 missing**. The misses:

* **patrols**: the Turtle patrol row stands at the first point of Turtle's path; this world's patroller has its own spawn
  point and path (`creature_addon.PathId`), often 5-20 yd away;
* **one patrol named by two pull groups**: both rows want the same spawn, so one of them is always missing;
* **Turtle-only creatures**: Defias Companion 3450 (in 8 Deadmines rows) has no spawn on map 36 here;
* **Turtle-only packs**: the Deadmines hall (leg 5) has three packs that are not in this world, at points the navmesh
  does not reach either.

The good news: this world's classic spawns are Turtle's spawns with 20000000 added to the id (spawn 79144 there is
20079144 here, same entry, same place), so nearly every pack member is still where the plan says.

## 2. What the generator does

`forever/tools/plan_rows_forever.py --sql <export> --out <file>` (the docstring has the rules) reads the exporter's
rows and the map's spawn list (`forever/data/plans/spawns-map<N>.tsv`, and the patrollers' waypoints in
`paths-map<N>.tsv`, both written from `TDB_full_world_forever_2026_10_14.sql`: the TDB this core names), then:

1. pack, boss and first rows take the nearest free spawn of their entry within 15 yd;
2. a patrol row that repeats an earlier step's patrol is dropped (the creature dies at the first step); the others take
   the free patroller whose spawn or waypoint path passes nearest (25 yd);
3. a pack row still unmatched takes the nearest free spawn within 30 yd (logged);
4. rows of entries with no spawn on the map are dropped and the entry leaves the step's `entries`; a boss step for a
   boss with no spawn is dropped too, unless the boss is an event boss of this world (Balnazzar 10813: Dathrohan turns
   into him);
5. a pull step left with no unit row is dropped and its leg renumbered, unless its pack is in this world and every
   spawn of it already is an earlier step's unit row (a re-pull of a cleared pack: the step stays);
6. per-plan fixes (section 3).

Every kept row is written at its spawn's exact position. The source text names the agent commit and the TDB.
`forever/tools/test_plan_rows_forever.py` re-runs the module's match against the committed spawn lists for every file
(every unit row must match, one-to-one), checks the text widths against the columns and the step numbering, and tests
the rules on a made-up map.

Export command (forever-agent dc169d89, built from source; the shipped bin/ is older and has no `--forever` check):
`forever-agent plan-export --forever --allow-draft --approach-hops --mmaps <test server mmaps> --out <dir>/ <plan>`.
`--skip-legs death_prophet_rakameg` (Razorfen Downs) and `--skip-legs duke_dreadmoore,scorn` (Scarlet Graveyard): legs
that only walk to a Turtle-only boss (Scorn is the Scourge invasion's, not a dungeon spawn).

## 3. Deadmines: the doors of this world

From the in-game checks on this world (client 70959 on the repack, sessions 17-18):

| object | in this world | plan |
|---|---|---|
| Heavy Door 17153 (factory) | opens on a click | `open` + `wait_object` (as exported) |
| Mast Room Door 16400 (after Sneed) | opens on a click; the core also links it to Sneed's death | **new `open` before the wait** |
| Foundry Door 16399 (after Gilnid) | opens on a click; lever 101834 next to it opens nothing | **new `open` before the wait** |
| Iron Clad Door 16397 | blown open by the Defias Cannon 16398 (needs Defias Gunpowder 5397, from the chest 17155) | `loot` 17155, `open` 16398, `wait_object` 16397 active_alt (as exported) |
| Heavy Door 17154 (west area) | not checked in game | `open` + `wait_object` (as exported) |

An `open` on a door that is already open does nothing (`TbRunTasksPure.h` `AlreadyUsed`: "already open: not used
again"), so the new rows are safe when Sneed's or Gilnid's death opened the door first.

### Gnomeregan: the leg 3 wall (pull groups 7-13)

Live runs on 2026-12-03 and 2026-12-04 chained the seven pulls of the descent from the z -291 tier to the z -318 tier:
the packs stand 17-35 yd apart (pull groups 10-12 are 16.7 and 17.4 yd apart), the party arrives with the healer at
2-15 % mana, a death or two per pull turns into a full wipe and the run's steps 151-157 cost 6+ deaths. The fix is in the
generator (`fix_gnomeregan`), not in the rows: a `rest` row before the first pull with `kPlanFlagRestFull` (1048576),
which holds the rest gate to 95 % health and 95 % mana for every member (its 60 s cap bounds it) instead of the ordinary
90/80/60 end lines — the 2026-12-04 run rested one second on the row without the flag because the party stood above
those lines; and, for each of the seven pulls, a `move` row at a back-off stand right before the pull with
`kPlanFlagStandPull` (8192) on the pull, so the party waits on the cleared ramp above its pack and the pack walks up to
it. Each stand is 18-27 yd from its pack's nearest spawn and at least 37 yd from the pack not cleared yet; the points are
on map 90's mesh (floor z read from the server's own mmaps, a complete walk between consecutive stands).

Three more rows fix the joins the 2026-12-04 run saw. Pull group 8's radius is 10 yd instead of the 14.3 yd the
re-anchor grew: the Mobile Alert System 7849 that spawns 10.7 yd from the row's centre (guid 20030144) counted as a
pack member and joined its fight. That spawn's loop runs 177 yd from the spawn to its far point and back, and its lane
passes 24.2 yd from pull group 8's stand and 16.1 yd from pull group 9's, so a `move` + stand-pull `pull` pair right
before the rest-to-full row and pull group 7's stand pulls it alone first, at its own waypoint 5 (-828.690 489.572
-303.937, 98.3 yd from the nearest wall pack, 99.0 and 97.6 yd from the units of pull groups 7 and 8). It goes before
group 7's stand, not group 8's: pulled later it joined pull group 7's fight (try 1) or pull group 8's (try 2) in the
2026-12-04 live runs. It also goes before the rest row, not after it: the rest is what group 7 opens the wall on, and a
7849 fight after it spent the party's health and mana again (the rest row happens where the patrol died). The pull's 70 yd radius keeps the whole loop inside the step's patroller listing (radius + 30 =
100 yd, the farthest point 98.6 yd), so the stand-pull gate always sees the patrol and waits for it; a patrol that misses one loop is
fetched by the straggler pull. The row's unit row is the spawn the row owns: another 7849 spawn's loop is also
inside that range (20030141's path reaches about 71 yd from the stand), and the run binds the row to 20030144's
spawn rather than to the entry, so a live 20030141 never holds or is fetched by it. The other wall patrol (guid
20030143, its path 800301430) stays 109 yd from that stand, outside the gate's clearance. A `wait_clear` row right after pull group 10, at that pack's own centre with 12 yd, holds
the party on the cleared ground until the 6232 there is dead: pull group 11's stand stands 10.9 yd from its spawn, and
the 6232 joined pull group 11 as a second pack. The row guards the 6232's own spawn: a 6232 left alive there out of
combat (the 2026-12-04 run advanced at the timeout and opened group 11 beside it) pauses the row with its entry
instead of letting the party walk on. Pull group 11's own pack is 16.5 yd from the wait's point, outside its
radius. Dark Iron Land Mine 8035 has no spawn row on map 90 in the pinned TDB because the wall's Dark Iron Agent 6212
summons it in combat: its SmartAI casts spell 11802 (Dark Iron Land Mine) on itself every 20-24 s (`smart_scripts`
entry 6212, id 1, target self), and the spell summons 8035 at the agent's feet for 1 min. No row can pull or wait for
it; the pull of the 6212 brings it and the party fights it at the stand.

## 4. The plans

### Current event replacements (December 5)

These counts supersede the November export counts below for these nine plans. The
historical match/navmesh results do **not** certify the changed routes.

| plan | replacement | legs | steps | units |
|---|---|---|---|---|
| scholomance | `2026_12_03_90` | 11 | 639 | 353 |
| stratholme_live | `2026_12_03_91` | 3 | 185 | 208 |
| dire_maul_east | `2026_12_03_92` + `2026_12_06_00` live fix | 4 | 356 | 278 |
| dire_maul_west | `2026_12_03_93` | 6 | 439 | 249 |
| stratholme_undead | `2026_12_03_94` | 6 | 209 | 299 |
| sunken_temple | `2026_12_03_95` | 8 | 4328 | 342 |
| blackrock_depths | `2026_12_03_96` | 10 | 928 | 937 |
| lower_blackrock_spire | `2026_12_03_97` | 8 | 438 | 358 |
| maraudon_orange | `2026_12_03_98` + `2026_12_06_02` sludge fix | 7 | 856 | 338 |

Maraudon (orange)'s `2026_12_06_02` migration (issue #929, the 2026-12-06 level-46 runs: two wipes and a back-off pause at run
steps 10 and 11, the run's step number being the 1-based index across the legs, so leg 0 seq 9 and 10) replaces leg 0's rows
only (44 steps, 24 pulls, 92 unit rows; the plan row, the other legs and `kill_first` stay, and `2026_12_03_98` stays
byte-identical for the regeneration test). Pull group 6 (two Creeping Sludges 12222) and pull group 7 (five) were walked in to
at 0 yd among neighbours: group 11 stands 12.9 yd from group 6, group 8 16.2 yd from group 7, and groups 6, 11 and 9 27-28 yd
from it, so one pull took two or three packs. Groups 6 and 11 (it sat on the way back, so it moves up behind group 6) now each
have a `pull stand` move 21-23 yd from their nearest sludge and 32 yd or more from every unit still alive (points of map 349's
navmesh with a walk between them; patroller 12243's lap through the cave, which is not in the plan, passes 10-15 yd from the
cave's later packs). Live run 2 (PR #935) passed both with no death (party minimum 21 % and 35 %) but wiped twice at group 7: its
fight held seven sludges (group 7's five and group 8's two, 16-18 yd from its nearest two, inside the 20 yd call-for-help ring, so
they wake together in either pull order; a pull walks the tank only to its pull range and the party fights at the stand, so no
stand splits them) and three of the first five deaths stood 2.5-9.4 yd from group 8's idle 5 yd Poison Shock pulses. Seven
elites are a wipe for a level-46 party, so **groups 7 and 8 are not fought**: their pull, stand and unit rows (7) are gone.
Groups 9 (four 12222) and 10 (three 12220) stand 19.5 yd apart, one more wake group of seven (no pull of three or fewer exists),
so they are skipped too (7 more unit rows: 106 - 14 = 92). No boss, door or key depends on them and no kept row of any leg is
within 26.8 yd (3D) of one of the fourteen sludges. The walk goes round them: group 11's stand (953 -292), three `bypass path`
moves (931 -262, 918 -256, 895.5 -277.3), each hop a complete walk on the map 349 navmesh (read with the forever-agent navmesh
planner on the test server's mmaps) and each of the three 26.8 yd or more from every skipped sludge. Group 12 (926.7 -312.4)
lies across a pool (water level -50.2, floor 3.3-3.8 yd under it over x 902-923, y -288 to -316: live run 3 had the move refused
as crossing liquid, and a priest died wading it at 917.3 -308.4), so the walk goes on four more `bypass path` moves down the dry
west shore (901.5 -296.6, 896.5 -303.9, 896.9 -313.1, 902.9 -319.1; floor cells the game's liquid query reported dry) and a
`pull stand` at 913.1 -319.8 south of the pool (3.9 yd or more from every wet cell scanned; the navmesh path of each hop crosses
no water polygon). That floor passes 16 yd from groups 13 and 14, inside the 20 yd wake ring: a live check must show whether
they stay asleep. The cave has one link to the rest of leg 0 (and to the floor below), a neck at about 924 -255, and it is
23.1 yd from group 10's westernmost sludge (932.0 -233.2): no walkable path keeps 25 yd there (the widest crossing on the
navmesh is about 23 yd), so the 14 yd hop between the first two bypass points passes at that distance, a margin of about a yard
against the 22 yd wake range of a level-48 creature (20 yd plus the levels above the party). `kill_first` keeps 12222: it only
orders the focus within a fight and keeps the entry out of crowd control and of deferral; it does not make a pack hit the party
at once. Eleven moves are added: two stands, the four bypass points and five route points that keep every leg-0 move-to-move hop
at 60 yd or less (including the 102.8 yd walk in from the entrance, seq 0 to 6, one of the plan's 32 load warnings; the other 31
are in legs 1-6 and unchanged).
Three Constrictor Vines 12220 that no pull row named (887.3 -278.7, 889.7 -282.2, 888.3 -275.1, rooted) stand 7.5-8.3 yd from the
west bypass point 895.5 -277.3: live run 3 fought them mid-move with the Celebrian Dryad 11793 whose patrol lap passes them, so
they are a `pull vines west` row of their own (radius 5 round 888.4 -278.6) right after the bypass point 918 -256, 35.3 yd from the
nearest vine (leg 0 is now 49 steps, 25 pulls, 95 unit rows). Live run 4b wiped at group 11 on the same rows run 3 passed (party
minimum 52 %): the held priest trailed the tank onto the pulled sludge's path 13.7 yd ahead of the stand, was hit and ran 27 yd
north-east to 16.6 yd from group 7 and 13.5 yd from group 8 (seven sludges woke), and the tank at 4-39 % health then ran onto
group 10's vines (2.8 yd). That is run behaviour (issue #945), not a row: the stand 953 -292 stays (22.6 yd from group 11, 39.4
yd from group 7), and flag 8192 would not hold the party on the Forever host (the run reads no tank shot range there).
Live run 5 (PR #935 at 831310271: 0 deaths, steps 0-30) passed group 12 from the stand and the neck groups, but the step 23 fight
engaged group 12 and group 14's three 12220 vines (921.98 -335.18, 915.16 -341.19, 915.77 -335.57), 17.8 / 21.5 / 16.0 yd from the
stand 913.1 -319.8 (nearest member 10.6 yd from them), and the vine pull at step 16 took the Celebrian Dryad 11793 with it. Group 12
(926.7 -312.4) is 23.2 yd from the nearest vine and 15.5 yd from the stand; the navmesh floor that reaches group 12 without passing
it is the one south of the pool (the way to its north-east side runs past the pack itself), so no stand keeps its pull 22 yd (the
wake ring of a level 48 creature) from the vines. Group 14 is therefore pulled first (`pull group 14`, the old row and unit rows
moved before group 12) and the `pull stand` row is repeated before group 12 so the party gathers again (leg 0: 50 steps, 25 pulls,
95 unit rows). Live run 6 (steps 0-30, 0 wipes, 1 unrelated death) pulled group 14 from 913.1 -319.8, 15.5 yd from group 12, and a 12219
of group 12 joined (4 engaged, party minimum 41 %). The stand before group 14 is now the dry bypass point of the step before it,
902.9 -319.1: 24.7 yd from group 12 and 25.0 / 25.3 / 20.9 yd from the vines, navmesh floor -48.9 (1.3 yd above the pool's water level
-50.2, 3.8 yd from the nearest wet cell), every hop to and from it a complete walk on the map 349 navmesh with no water polygon
(the straight walk from it to the nearest vine passes 22.9 yd from group 12, to the pack's point 22.7 yd; the eastern vine is itself
23.2 yd from group 12 and the walk to it passes 20.4 yd: a live check decides). The stand before group 12 stays 913.1 -319.8.
The `pull stand` rows are plain move rows: `AiPlayerbot.DungeonRunPullStand`, `StandClearance` and `StandDiscipline` (0 by default) only
switch the tank's firing-stand rule (`PullStandRuleOn`, `runtime/DungeonRunPolicy.h:13426-13430`), which also needs a ranged shot
range (`leadShotYd > kShotMarginYd`) that the Forever host never reads (`TbRunFacts.cpp:2399`), so the rows walk the same with every
setting of the three keys. The dryad is group 13's patroller (spawn 906.332 -335.134, path 800541290, lap through
894.6 -281.2 and 893.1 -281.4, 4.9-7 yd from the vines): its unit row is now a `patrol` row of `pull vines west` and leaves group 13,
which keeps the other dryad (904.478 -335.754, 11.3 yd from the nearest vine). That one is not idle: the world DB makes it the
formation member of the patroller (leader 20054129, member 20054128 at 1.955 yd, group AI 515), so it walks the lap with it and both
join every fight the patroller joins (live runs 5 and 6: 2 x 11793 + 2 x 12220 at the vines west, the first at the bypass point
918 -256, 6.5 yd from the lap's node 5); its pull row finds the pack gone. Not live-proved: whether group 13 stays asleep; the whole stretch past step 22 needs a live check.

Dire Maul East's `2026_12_06_00` migration is rows-only (the `2026_12_03_92` bytes stay): the spawn-point group is
pulled in parts from the start stand, the treant/crusher and satyr packs get a stand out of the next live pack's reach,
and 40 route points plus 5 pull stands leave no move-to-move hop over 60 yd (issue #920's live run).

All nine regenerate byte-for-byte on dev after #840's repull-preservation change.
Migrations 90–98 were already applied in the [PR test run](https://github.com/TortoiseBots/TortoiseBotsForever/pull/864#issuecomment-7434046889),
so their bytes, including headers, remain unchanged. The additive migration
`2026_12_05_90_tortoisebots_high_plan_needs.sql` clears inherited item requirements
for the five high-dungeon replacements, which define none; 95–98 already clear
`ai_dungeon_leg_need` and name `low_plan_events.py` correctly in their headers.

Sunken Temple's 2,348 → 4,328 steps are intentional: **1,979 retrace moves and
one barrier check**, with no duplicated combat or companion rows. See the
[route accounting and limits](low-plan-events.md#sunken-temple-route-accounting).
The test run loaded all nine plans but did not reach their new event sequences;
end-to-end completion, reverse-path walkability and recovery remain unproven.

### Historical November export evidence

The following table and not-exported list describe the original November snapshot,
not the current availability or counts of the replacement plans above.

Offline `.tb plan check` = the module's match run on the committed spawn list (my copy reproduces the live numbers of
Ragefire Chasm, 95 matched 1 near 7 optional, and Wailing Caverns, 193 matched). Navmesh = forever-agent
`plan-check --forever` on the test server's mmaps (the plan file's own points, before the drops; "detour" findings are
warnings about long ways round to a pull spot, not failures).

| plan | file | legs | steps | units | check (matched / near / missing) | dropped rows / pull steps / boss steps | navmesh |
|---|---|---|---|---|---|---|---|
| deadmines | `2026_11_23_10` | 15 | 184 | 171 | 170 / 1 / 0 | 60 / 4 / 0 | 6 of 205 points fail (1 root) - the 3 dropped hall pulls |
| blackfathom_deeps | `2026_11_23_11` | 7 | 322 | 205 | 202 / 3 / 0 | 27 / 9 / 1 | 43 of 244 points fail (2 root, 41 re-anchored after an earlier failure) |
| blackrock_depths | `2026_11_23_12` | 10 | 909 | 935 | 935 / 0 / 0 | 5 / 0 / 0 | 39 of 1000 points fail (1 root, 38 re-anchored after an earlier failure) |
| dire_maul_east | `2026_11_23_13` | 4 | 306 | 278 | 273 / 5 / 0 | 56 / 1 / 0 | ok, 275 points on the map 429 navmesh |
| dire_maul_north | `2026_11_23_14` | 5 | 151 | 244 | 239 / 5 / 0 | 29 / 0 / 0 | ok, 243 points on the map 429 navmesh |
| gnomeregan | `2026_11_23_15` | 5 | 176 | 165 | 165 / 0 / 0 | 3 / 3 / 0 | 1 of 186 points fail (0 root, 1 re-anchored after an earlier failure); the patrol row's two points are waypoint 5 of the patrol's own path and were not re-run through the navmesh check |
| lower_blackrock_spire | `2026_11_23_16` | 7 | 437 | 358 | 357 / 1 / 0 | 55 / 1 / 0 | 10 of 385 points fail (1 root, 9 re-anchored after an earlier failure) |
| maraudon_orange | `2026_11_23_17` | 6 | 781 | 348 | 348 / 0 / 0 | 79 / 0 / 0 | 1 of 349 points fail (1 root, 0 re-anchored after an earlier failure) |
| maraudon_purple | `2026_11_23_18` | 6 | 1498 | 395 | 395 / 0 / 0 | 95 / 2 / 0 | 1 of 401 points fail (1 root, 0 re-anchored after an earlier failure) |
| razorfen_downs | `2026_11_23_19` | 3 | 488 | 209 | 208 / 1 / 0 | 24 / 1 / 0 | 38 of 264 points fail (2 root, 36 re-anchored after an earlier failure) |
| razorfen_kraul | `2026_11_23_20` | 9 | 452 | 177 | 177 / 0 / 0 | 18 / 8 / 1 | 64 of 287 points fail (1 root, 63 re-anchored after an earlier failure) |
| scarlet_armory | `2026_11_23_21` | 2 | 75 | 74 | 73 / 1 / 0 | 18 / 7 / 1 | 14 of 84 points fail (1 root, 13 re-anchored after an earlier failure) |
| scarlet_graveyard | `2026_11_23_22` | 3 | 80 | 93 | 93 / 0 / 0 | 15 / 6 / 0 | 20 of 119 points fail (1 root, 19 re-anchored after an earlier failure) |
| scarlet_library | `2026_11_23_23` | 3 | 83 | 77 | 77 / 0 / 0 | 8 / 2 / 1 | 4 of 84 points fail (1 root, 3 re-anchored after an earlier failure) |
| scholomance | `2026_11_23_24` | 10 | 638 | 353 | 353 / 0 / 0 | 101 / 33 / 0 | 3 of 524 points fail (1 root, 2 re-anchored after an earlier failure) |
| stormwind_stockade | `2026_11_23_25` | 5 | 96 | 90 | 90 / 0 / 0 | 0 / 0 / 0 | ok, 87 points on the map 34 navmesh |
| stratholme_live | `2026_11_23_26` | 3 | 184 | 208 | 208 / 0 / 0 | 23 / 2 / 0 | ok, 231 points on the map 329 navmesh |

What the navmesh failures are, after the drops: the off-mesh points of Deadmines (hall), Razorfen Downs (the Rakameg
leg), Scarlet Armory, Graveyard and Library were all in packs or legs that are not in this world, and none of those
points is in the files any more (checked by grep). What stays: Blackfathom Deeps' first point (-323.9 193.8 -64.7) is in
the entrance water and the mesh has no dry way to it (partial path, 10.7 yd short), so that plan needs a mapping walk
before a live run; every other root failure is a "detour" (a pull spot 28-44 yd away whose walked way is 90-450 yd: the
tank finds no firing spot within range), which the run leader's approach-stand search handles but which only a live
walk proves. **At the November snapshot, no plan except Deadmines had had a live run** (section 5).

Blackfathom Deeps was regenerated after a live run with an entry walk: leg 0 now opens at the instance entrance and the world mesh's own 401.5 yd route (26 move rows, every hop a complete path-check on map 48) ends at the pool edge, where the plan's original pool point follows as a 4 yd swim. The walk's one route in runs past the packs leg 2 pulls, so seven of leg 2's pull groups (0, 5, 6, 40, 41, 43 and 44: the packs of 4815, 4818 and 4821, whose unit rows stand 1.3-12.4 yd off a walk point) are pulled on the way in: each pack's own pull row keeps its stand, radius and entries and moves to just before the walk point nearest it, with its unit rows (leg 2's rows stay and find their units gone). That file is 355 steps, 205 unit rows; the 322 in the table above is the 2026-11-23 export.

Not exported (the exporter refuses rows this module has no format for; nothing written):

| plan | why |
|---|---|
| dire_maul_west | 5 `hold` rows (Tendris, Illyanna, Immol'thar) |
| scarlet_cathedral | a `hold` at Mograine |
| shadowfang_keep | a `gossip` step (the courtyard door) |
| stratholme_undead | a `hold` at Baron Rivendare |
| sunken_temple | a `wait_for` on units and a `hold` at Atal'alarion |
| uldaman | `use_item`, a boss `loot_item`, a `ritual` (the Keepers' altar), `hold` |
| zulfarrak | an `area_trigger` step, `wait_for` on units, `leftover_entries` |
| upper_blackrock_spire | a raid plan (kind `raid`): the rows are a dungeon plan |

Turtle-only maps (no spawn in this world, not exported): crescent_grove, dragonmaw_retreat, emerald_sanctum,
frostmane_hollow, gilneas_city, hateforge_quarry, karazhan_crypt, lower_karazhan_halls, upper_karazhan_halls,
stormwind_vault, stormwrought_ruins, timbermaw_hold, windhorn_canyon; black_morass is the Burning Crusade's map 269.
Raids (molten_core, onyxias_lair, blackwing_lair, zul_gurub, ruins/temple of Ahn'Qiraj, naxxramas) are not in this ticket.

## 5. Live

**Deadmines: live-proven to the last boss (2026-11-23, Waterys Island Test server, Audrey's OK).**

Server: core b441bf74 (dev's pin), module = local test branch `test/159-live` (this branch + the open talent PRs #235/#249,
never pushed; the trait-tree talent builds are only there), the plan rows applied by hand (`forever/sql/README.md`), boot:
`Loaded 19 dungeon plans ... 0 rows refused`, `Loaded 4675 dungeon step units for 19 plans (0 rows refused)`.

Party: level 22, the `rfc/kits-level22.csv` gear (protection warrior with the new shield, section 6), `.tb spec` + `.tb
talents` (#235 builds: 13 points each), one bot per account, a GM commander bot (`.tb master party Dmtank Dmcmd`), roles set.
`.tb plan deadmines check Dmtank`: **units=171 matched=170 near=1 missing=0 steps=128 steps_ok=128 steps_short=0** (the
offline numbers).

| segment | time | steps | result |
|---|---|---|---|
| run 1 (`.tb run start Dmtank deadmines`) | 17:51-18:25 | 0-84 | Rhahk'Zor and Sneed's Shredder dead, 61 pulls, 9 deaths, 1 wipe (step 29, a Defias Evoker pull; the run revived itself). Paused at step 84: "no walkable path toward -186.0 -533.0 51.3": two `pull group N approach` moves of the dropped hall packs were left in the rows. **Fixed** in the generator (an approach move goes with its pull group) and the test; the rows reloaded with `.tb plan reload` (no restart) |
| run 2 (`from leg gilnid`) | 18:27-18:50 | 84-126 | Gilnid dead; 8 deaths, 1 wipe (step 101, Goblin Engineers). Paused at step 126 (`wait_clear` after the gunpowder: "waited 90 s; 1 hostiles still near the spot"); one `.tb run resume`: "no hostile within 45 yd" |
| run 2 after the resume | 18:51-19:21 | 126-184 | cannon used, the Iron Clad Door `active_alt`; Mr. Smite, Captain Greenskin and **Edwin VanCleef dead**: `state=done note=plan done (1 wipe, 2 near wipes, 3 lead deaths)` |

Doors, as planned: Heavy Door 17153 and 17154 `open ... done: opened`; Mast Room Door 16400 and Foundry Door 16399 `open ...
done: already open (state 0): not used again` (the boss's death had opened them; the new rows are harmless); the gunpowder
`loot ... done: 5397:1`, the cannon `open ... used`, `object ... 16397:active_alt`.

Totals: about 87 minutes of run time, 22 deaths, 2 wipes, 2 pauses (one plan bug, fixed; one `wait_clear` timeout). Level 22
was enough; no level-24 retry was needed. Setup findings (test-server only, no code change): `.tb create` takes only accounts
named in `TortoiseBots.Create.TestAccounts` (added for TBRAID20-25); talents auto-spend into the default tree on `.tb level`,
so `.tb spec` must come first (or `reset talents` + `.tb talents`); the kits' priest/mage daggers and rogue crossbow need the
weapon skill (`.tb learn` 1180 / 5011); a masterless tank has no engine (`.tb master party` first); loot filled the tank's
bags below the 12 free slots a run start needs (two bags each).

**Zul'Farrak: first live run (2026-12-06, forever-test1, TBF #928).** 90 minutes from step 0 to step 177 of 312 (83 pulls
planned, 47 done): it stopped three times in leg 9 and once in leg 11, all plan rows. Leg 9's 27 opening rows ran a route
over ground with no navmesh (`no walkable path toward 1718.4 1431.2`, then `unreachable` on every hop); the way back from the
north pulls crossed the pool (`crosses or ends in liquid`); the gong row asked for the Mallet of Zul'Farrak (item 9240),
which this world does not have (`no bot of the party carries item 9240`, `.tb additem` stores nothing). Leg 11's first chest
stand was 3.55 yd from the chest and the lead bot stopped 3.5 yd short of it (`too-far`, reach 5 yd); the other 30
chest stands of leg 11 sat 3.0-3.6 yd from their chests. Fixed by
`2026_12_06_00_tortoisebots_plan_zulfarrak_leg9_fix.sql` (leg 9 renumbered 0..13: starts at the leg 8 end, dry east-bank
way back, no `use_on`; the boss row waits for Gahz'rilla at his spot and the run goes on; all 31 chest stands 1.5 yd from their chests),
pinned by `test_zulfarrak_leg9_and_chest_fix` in `forever/tools/test_plan_rows_forever.py`. Gahz'rilla himself cannot be
summoned in this world until ForeverCore has the Mallet. Still open: ten other plan moves more than 60 yd from the move
before them (loader warning).

## 6. The protection warrior's shield (kits)

Both RFC kits gave the protection warrior a two-hander in the off hand (level 18: Big Bad Basher 276887, level 22: Bronze
Battle Axe 7958, InventoryType 17), so the tank had no shield. Now: level 18 off_hand Bear Buckler 4821 (shield, green, req
18, ilvl 23; main hand Quilboar Toothpick 276888, already a one-hander); level 22 main_hand Blurred Axe 4824 (req 22, ilvl
27), off_hand Guardian Buckler 4820 (shield, green, req 20, ilvl 25). `rfc/strict_check_kits.py` now refuses a protection
warrior off_hand that is not InventoryType 14, and its lists gained what they missed (shields as prot armour, the one-hand
axe as a warrior weapon). Run on both files: 0 failures (dev's files: exactly the 2 two-handed off hands). The armory pickle
it reads was not on this PC: a stand-in was built from 70959 ItemSparse.db2 + Item.db2 and the TDB hotfix item rows.

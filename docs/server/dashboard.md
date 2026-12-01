---
id: server-dashboard
title: Observability Dashboard & Telemetry
category: server
summary: How the ForeverCore build feeds the optional web dashboard over UDP, the module settings that control it, and what each tab and API answers.
tags: [server, observability, telemetry, dashboard, metrics, prometheus]
relates_to:
  - server-settings-logging
  - server-bot-pool
  - server-admin-commands
---

# Observability Dashboard & Telemetry

The observability service is an optional standalone program that shows what the bot population is doing: a web dashboard with a live map, plus a Prometheus metrics endpoint. The game server sends it status updates as non-blocking UDP datagrams.

For the module's logging settings, see [Logging & diagnostic settings](settings/logging.md).

## Architecture

The module's dashboard sender (`TortoiseBots.Dashboard.*`) builds the datagrams on the world thread and sends them over UDP (default `127.0.0.1:9195`). The Go daemon in `tools/observability` serves the dashboard and metrics:

```text
Game server (TortoiseBots module)
    │  UDP: HEARTBEAT + BOT_BATCH, BOT_APPEARANCE, SERVER_INFO, BOT_EVENTS, anomalies
    ▼
Go daemon (tools/observability)
    ├──► Web dashboard (:8095/dashboard)
    ├──► Prometheus metrics (:8095/metrics)
    ├──► REST API (/api/v1/status, /api/v1/bots, /api/v1/issues, ...)
    └──► Live stream (/api/v1/live)
```

While `TortoiseBots.Dashboard.Enable = 0` nothing is built or sent.

## Module settings

All keys live in `worldserver.conf.d/tortoisebots.conf`:

| Key | Default | Meaning |
| :--- | :---: | :--- |
| `TortoiseBots.Dashboard.Enable` | 1 | Send the roster to the dashboard. Only while `TortoiseBots.Enable = 1`. |
| `TortoiseBots.Dashboard.Host` | `127.0.0.1` | Where the daemon listens. A host name is resolved at config load. |
| `TortoiseBots.Dashboard.Port` | 9195 | The daemon's `-udp-port`. |
| `TortoiseBots.Dashboard.AutoStart` | 1 | Start the dashboard program with the server. Only while `TortoiseBots.Enable = 1` and `TortoiseBots.Dashboard.Enable = 1`. |
| `TortoiseBots.Dashboard.HttpPort` | 8095 | The dashboard's `-http-port`. A busy port moves it to the next free one (up to nine later), never to one of the server's own ports. |
| `TortoiseBots.Dashboard.HttpHost` | empty | The dashboard's `-http-host`. Empty = `127.0.0.1`, or `0.0.0.0` inside a container. A busy-port check probes this address. |
| `TortoiseBots.Dashboard.Bin` | empty | The dashboard program to start. Empty = look next to `worldserver`. |
| `TortoiseBots.Dashboard.DataDir` | empty | The dashboard's `-data-dir`: where it reads the remaining tables and writes `dashboard.log` and its counters. Empty = the folder of `ItemsFile` (normally `LogsDir`). |
| `TortoiseBots.Dashboard.ArtDir` | empty | The dashboard's `-art-dir`: the ForeverCore art folder (`maps/`, `icons/`) from `gen_forever_art.py`. Empty = no client art. |
| `TortoiseBots.Dashboard.Ui3D` | 1 | The dashboard's `-ui-3d` 3D model viewer. It loads model data from Wowhead. |
| `TortoiseBots.Dashboard.IntervalMs` | 2000 | How often the roster is sent (at least 500). |
| `TortoiseBots.Dashboard.ItemsFile`, `UiMapsFile`, `SpellsFile`, `TalentsFile`, `NamesFile` | empty | Where the module writes the data tables the daemon reads. Empty = `<LogsDir>/tortoisebots-*.json`. The auto-start passes `ItemsFile` and `UiMapsFile` as the daemon's `-items-file` and `-uimaps-file`; a hand-started daemon needs those flags (or a `-data-dir` holding files with the default names). |
| `TortoiseBots.Dashboard.Runs` | 1 | Send dungeon runs to the Commanders tab. Engine build only, and only while the dashboard is enabled. |
| `TortoiseBots.Dashboard.RunSummaryDir` | empty | Folder for `<run>.summary.json` files (Dungeon runs tab). Empty = no summary files. |
| `TortoiseBots.Dashboard.Behaviour` | 1 | Count bot deaths, trips and item uses next to the players' published shares for the Server tab. Engine build only. In memory, no database; lost on restart. 0 stops counting and hides the panels. |
| `TortoiseBots.Dashboard.TraceDir` | empty | Folder for a summary of every dungeon or raid run with bots. Empty = `<LogsDir>/runs`. |

Point the daemon's `-trace-dir` (`TBDASH_TRACE_DIR`) at the same folder when you start it by hand.

ForeverCore's shipped `LogsDir` is empty, which means its working folder. The module's files follow it: `dashboard.log`, `tortoisebots-*.json` and `runs/` land beside `worldserver` then, and a non-empty `LogsDir` puts them in that folder.

## Quick setup

What you need:

- The server running (database and worldserver), with the module enabled.
- A game account with GM rank 2 or higher. You sign in to the dashboard with the same name and password you use in the game.
- The daemon binary and the database login the server uses.

### Automatic start with `worldserver`

The server starts the dashboard by itself. Build the program once and put it next to `worldserver`:

```bash
cd tools/observability
go build -o tortoise-observability ./cmd/server                     # Windows: -o tortoise-observability.exe
cp tortoise-observability /path/to/the/folder/holding/worldserver/
```

Then start the server as usual. With `TortoiseBots.Enable = 1`, `TortoiseBots.Dashboard.Enable = 1` and `TortoiseBots.Dashboard.AutoStart = 1` (all default), the server:

- passes its own database login from `worldserver.conf` and the ForeverCore flavor, so sign-in uses the realm's Battle.net accounts and GM rank; a sixth `;ssl` value in a database setting is not part of the database name, though the dashboard connects without TLS;
- reads the module's tables from the exact `TortoiseBots.Dashboard.ItemsFile` and `UiMapsFile` files (wherever they are) and the rest from `TortoiseBots.Dashboard.DataDir`, and the client art from `TortoiseBots.Dashboard.ArtDir`, so items show icons and the map shows pictures;
- runs in the server's working folder, so a relative `LogsDir` or catalog setting names the same folder the module wrote to;
- listens on `TortoiseBots.Dashboard.HttpPort` and the address in `TortoiseBots.Dashboard.HttpHost`. It checks that address for an existing listener: another program holding the port moves the dashboard to the next free one (up to nine later), and a dashboard already answering there is reused instead of starting a second copy. It never takes a port the server opens itself (`WorldServerPort`, `Ra.Port`, `SOAP.Port`, `StatusServer.Port`, whether those services are on or not; an out-of-range value counts where the core really listens: the world port is clamped to 1-65535, and `Ra.Port` and `SOAP.Port` wrap as 16-bit numbers), even when `HttpPort` names one: the dashboard starts before the world opens its port, so it could not see the clash;
- starts the dashboard on exactly the chosen port (`-http-port-exact`). If another program takes that port before the dashboard binds it, the dashboard exits and the server runs without it; it never moves up on its own, where it could take a port the server opens a moment later;
- writes its output to `dashboard.log` in the data folder, and a GM sees the address in chat after logging in;
- stops the dashboard when the server shuts down. On Linux it gives it up to 15 seconds to finish its own shutdown and save queued fights. On Windows it ends it at once, without that shutdown: no stop request can reach it there yet ([#510](https://github.com/TortoiseBots/TortoiseBotsForever/issues/510)), so fights still queued are lost. A dashboard that was already running when the server started is left alone.

Inside a container the dashboard binds all interfaces (`0.0.0.0`) so a published port is reachable; `TortoiseBots.Dashboard.HttpHost` overrides that. The auto-started dashboard listens for telemetry on loopback: when `TortoiseBots.Dashboard.Host` names another machine (a dashboard container, for example), start that dashboard yourself instead.

If the program is somewhere else, set `TortoiseBots.Dashboard.Bin` (an absolute path, or a path relative to the `worldserver` folder). Without the program the server logs one line and runs without a dashboard.

### The Forever start script (by hand)

`tools/observability/run-dashboard-forever.sh` starts the binary with ForeverCore's defaults and accepts extra flags:

```bash
./tools/observability/run-dashboard-forever.sh
```

It expects `tools/observability/tortoise-observability`. Its environment variables and defaults:

| Variable | Default |
| :--- | :--- |
| `TBDASH_CORE` | `forever` |
| `DB_HOST`, `DB_PORT` | `127.0.0.1`, `3310` |
| `DB_USER`, `DB_PASSWORD` | `trinity`, `trinity` |
| `DB_LOGIN`, `DB_CHAR`, `DB_WORLD` | `auth`, `characters`, `world` |
| `HTTP_HOST`, `HTTP_PORT` | `127.0.0.1`, `8095` |
| `UDP_HOST`, `UDP_PORT` | `127.0.0.1`, `9195` |
| `MIN_GM_LEVEL` | `2` |

Set the variables for your server, then open `http://localhost:8095` and sign in. If port 8095 is taken, the daemon says so; pass `-http-port` (or set `HTTP_PORT`) to move it.

### Manual start

```bash
./tortoise-observability -core forever \
  -db-host 127.0.0.1 -db-port 3310 -db-user USER -db-pass PASSWORD \
  -db-name auth -db-char characters -db-world world \
  -http-host 127.0.0.1 -http-port 8095 -udp-host 127.0.0.1 -udp-port 9195 -min-gm-level 2
```

### Sign-in problems

| Symptom | Check |
| :--- | :--- |
| "invalid username or password" | The dashboard shows this for every sign-in problem. Check the database login first, then the GM rank, then that the account belongs to this realm. |
| Blocked after 5 attempts | Wait 5 minutes or restart the daemon. |
| Page opens but stays empty | `TortoiseBots.Enable = 1`, `TortoiseBots.Dashboard.Enable = 1`, and the host/port match the daemon. |
| Page does not open | The daemon is not running. A hand-started daemon prints to its terminal; when the server starts it, read `dashboard.log` in the module's data folder, and the server log says why it could not start. |

## What the dashboard shows

| Tab | Key questions | What it reads |
| :--- | :--- | :--- |
| **Overview** | Is the server healthy? | Population, world tick rate, population graphs, state census. |
| **Bots** | Who is online and what are they doing? | Roster with level, class, role, gold, gear and guild; real players are shown too. |
| **Map** | Where is the fleet? | 2D world and zone map with player and bot markers and trails. |
| **3D map** | Where are the bots in 3D? | The agent repository's reusable 3D viewer in a frame, fed by the roster: pick a map or dungeon copy, follow a bot. |
| **Commanders** | Who leads a bot party? | Bound commanders, party health, orders, live fight view and map layers. |
| **Dungeon runs** | How did the traced runs go? | Run summaries from `-trace-dir`: success rate, clear times, boss kills, wipes, deaths. |
| **Dungeons** | What is running now? | Instance copies with bots, member health, player badges. |
| **Raids** | What raid copies hold bots? | Raid copies by group; a bound group links to its Commanders card. |
| **Raid coverage** | Which boss abilities have an answer? | The coded answers and the gaps. |
| **Progress** | Are bots levelling? | XP per hour, level-up timeline, average gear item level. |
| **Activity** | What happened? | Quests, rare loot, gathered nodes, kills. |
| **Guild orders** | What are guild bots doing? | Orders, progress and destinations. |
| **Auction House** | What is on the market? | Listings by bots and players. |
| **Issues** | Which bots are stuck? | Navigation stalls, long deaths, unreachable targets. |
| **Server** | What settings are live? | Rates and the engine's live configuration flags. |

**What the Forever sender does not send:** per-bot AI visit counters. That panel reads empty or says so; everything else in the roster is filled from the live engine and the core. The pool's level-band health and lineages are sent in `SERVER_INFO.pool` (below).

### Pool health and lineages (Server tab)

The Forever sender also builds a `pool` block into `SERVER_INFO` once a minute, from the pool registry and the character cache in memory (no character-table read): `total` and `ceiling` with `ceiling_reached`, `low_pool`/`low_wanted` (the stock the lineages keep below the level cap), `per_hour`, `sixty`, the alt counters (`alts`, `alts_24h`, `alts_alliance`, `alts_horde`), `oldest_sixty_unseen_sec` against `sixty_cycle_sec` (a level 60's expected turn through the ladder), `character_db_bytes` (one `information_schema` read every ten minutes) and `bands` (`name`, `pool`, `online`, `target` per level-ladder band). It is absent while the pool is off. The Server tab draws it as POOL · LINEAGES; each character's profile page shows its line from the `tortoise_bots_lineage` rows.

### Pool vs census (Server tab)
The Forever sender also builds a `pool_census` block into `SERVER_INFO` once a minute, from the pool registry in memory — its class, race, gender and rolled spec counts, plus the live shares the pool picker uses. The Server tab draws it as three panels: class, race, and gender with the per-class spec mix. Each row shows the pool count and share next to the census share, so the pool can be checked against the live game. The level row is a reference only: a fresh pool bot rolls a start level between 1 and 60 and then levels by playing, so its levels are not expected to match the census's. Nothing here reads the characters table.

### Bot behaviour vs players (Server tab)

The module counts what the bots do and shows each share next to the players' published behaviour ([the behaviour statistics data set](../../forever/data/aotc/behaviour-stats.csv)). The player numbers are used exactly as published and never renormalised, so the shares add to 99-101% where the site itself rounds. The counts live in memory: nothing here reads or writes the database. The tally runs only in the engine build (every event hook is engine-only); with the engine off the key is ignored and no block is sent. The tally starts at world start (the first time the switch is on), is not reset by a config reload, by a bot logging out or by turning the dashboard feed off, and is lost on a server restart. Turning `TortoiseBots.Dashboard.Behaviour` back on resumes the old tally. The daemon keeps the newest configuration packet of a server session and ignores an older one that arrives late, so a delayed block cannot reappear after the switch was turned off.

The Server tab draws the three groups plus the far-off note from the `behaviour` block of `SERVER_INFO` (sent once a minute, so no extra request), and `GET /api/v1/behaviour` returns the same block.

**What is counted**, one call at each event site, for bots without an active player master and not in a battleground (the engine's own rule for its death count):

| Group | Kinds | Counted where |
| :--- | :--- | :--- |
| Deaths by cause | Monsters · Dungeons and raids · Other players · Environment | The bot's death handling, once per death, from the killer it already recorded |
| Trips | Flight paths taken · Times hearthed | A taxi path that activated · a hearthstone whose cast started |
| Items used | Beverages · Food · Health potions · Bandages · Mana potions · Elixirs · Healthstones | Every successful item use, plus a "free meal" the item cheat gives a bot without taking it from a bag |

**How to read the numbers**

- **Deaths:** the environment (a fall, drowning, fatigue) wins first; a killing blow the core reports with no attacker (a damage-over-time tick whose caster has left the map) is credited to the last unit that damaged the bot in the previous 30 seconds, unless that damage was environmental; then a player killer, which stays "other players" even inside a dungeon; then a creature inside a dungeon or raid, which reads as "dungeons and raids" because the published category means "died in a dungeon or raid"; every other creature is a monster. A death with no known killer is counted apart (`unknown_deaths`) and is not in the group's total. A player's pet or guardian that lands the killing blow has a creature entry, so it counts as a monster or an instance kill.
- **Trips:** a hearth counts when the cast starts; a fight that interrupts it is not subtracted. Summons and mage portals are listed with their player share but never counted: the engine cannot accept a summon on this core, and it has no bot portal handler. The page shows them as "not possible on this build", and they stay out of the shares and out of the far-off note. A bot following its master's flight is not counted either: that route requires an active player master, which the counted-bot rule excludes.
- **Items:** a use counts when the item's on-use spell started. Flasks, scrolls and protection potions are consumables too, but they are not one of the published kinds and are not counted. A free meal (item cheat) counts as the meal kind it replaces and is also reported as `cheat_meals`.
- **Use check:** from one hour of counting on the switch the block names any of bandages, health potions and mana potions that are still at zero. It answers "do bots use these at all", not how the share compares; a zero there is the finding. The clock starts when counting starts, so a key turned on after hours of uptime is not warned about at once.

**Shares and the far-off note.** A bot share is its count over the group's wired kinds, in per mille, rounded half up. A kind is judged only once its group has 50 events; before that it reads "collecting". A kind is far below when the players use it at 5% or more and the bots reach less than a third of that, or when it is 10 points behind whatever the player share; far above is the same with triple and leading. The far-off block lists the kinds that trip those rules, and the diagnostic report repeats them.

**The log.** Once an hour the module logs one line per group and the far-off list under the `tortoisebots` logger at INFO, and at WARN when the use check still misses a kind, for example `behaviour use check: bandage=0 health_potion=12 mana_potion=4 MISSING bandage`.

### State census

| State | Meaning |
| :--- | :--- |
| **Combat** | In combat. |
| **Moving** | A movement generator owns the bot. |
| **Busy** | Standing still but doing real work: looting, casting, sitting to eat/drink, movement within 45 s, or a fight/XP gain within 60 s. |
| **Stalled** | Standing still for 45+ s with only churn: an active travel target or a changing action name, no movement, loot, cast, sit, fight or XP gain. |
| **Resting** | The rest flag is set. |
| **Idle** | No movement, action, cast, loot or target for 45+ s. |
| **Dead** | A corpse. |

### Bot profile

Clicking a bot opens a profile read from the character database: vitals, location, strategies, gear and item level, talents, spells, professions, skills, bags, and recent kills, quests and loot.

### 3D map positions

`GET /api/v1/map/positions` is the bounded, read-only feed a 3D viewer (the agent repository's reusable scene component) draws. It is served from the roster the module already publishes on the world thread every `TortoiseBots.Dashboard.IntervalMs` (at least 500 ms), so a request adds no world-thread work, no database read and no new datagram: it is a projection of the last complete snapshot, filtered and capped in memory.

Query parameters:

| Parameter | Meaning |
| :--- | :--- |
| `map` (required) | The map id (`0` Eastern Kingdoms, `1` Kalimdor, `34` Deadmines, ...). A missing or non-numeric value is a 400. |
| `instance` (optional) | One instance copy (`GET /api/v1/dungeons` shows them); absent means every copy of the map. A module older than the instance field is read as the open world (`0`). |
| `limit` (optional) | Fewer rows (1 to 500). A larger value is capped at 500; a non-positive one is a 400. |

The answer carries `map`, `instance` (when asked), the roster `seq`, `updated_at`, `age_ms`, `refresh_ms` (the observed gap between the last two cycles), `stale` (older than the roster's 8 s TTL), `total` (matching units before the cap), `limit`, `truncated` and `rows`. One row holds `guid`, `name`, `player`, `kind`, `class`, `role`, `level`, `group`, `hp`, `max_hp`, `x`, `y`, `z`, `o` (facing in radians, 0 = +x north), `target`, `state`, `subgroup` and `instance`.

The cap keeps the lowest guids, so the same units stay in the scene between polls instead of reshuffling; `total`/`truncated` say what did not fit. Poll no faster than `refresh_ms` once it is known, and skip a cycle whose `seq` did not change.

```bash
# log in with a GM game account (rank 2 or higher), then read one map
curl -s -c /tmp/tbdash.cookies -H 'Content-Type: application/json' \
  -d '{"username":"GMNAME","password":"PASSWORD"}' \
  http://127.0.0.1:8095/api/v1/auth/login
curl -s -b /tmp/tbdash.cookies \
  'http://127.0.0.1:8095/api/v1/map/positions?map=0&limit=20' | python3 -m json.tool
```

The module serves no scene geometry. The server has the navigation-mesh files, but they are binary triangle tiles meant for pathfinding, and turning them into a walkable surface is not a cheap read of the roster. The 3D view draws the units on an empty ground; real terrain, walls and textures stay the optional client-file stage below.

### The 3D map tab

The **3D map** tab embeds the agent repository's reusable viewer (`tools/observability/web/static/view3d/`, copied with its own licence and one compatibility edit in `overlay.js` so a structured cast renders its name) in a frame. It covers **dungeons and raids only**: the picker lists instance copies that currently hold units, with their count. Bots and real players appear together with name and health, coloured by faction: Alliance blue, Horde red, an unknown race grey, and the followed unit gold. **Follow** chooses the unit the camera tracks. The scene keeps the nearest 200 units around the follow target and the caption says when the rest are left out.

A corner panel shows the client's own in-game dungeon map for the followed unit's floor: selected from its height against the floor's z range, or with a floor picker when the art has no z bands. Unit dots use class colours, the followed unit is ringed in gold, and a click on a dot follows that unit. **Enlarge** grows the panel; **Underlay** shows the same floor art faintly under the 3D frame.

The Commander tab's map has the same **3D** button next to Layers: it covers the 2D map with the viewer, focused on that group's lead and following its party, and toggles back. The 2D map and its layers keep working underneath, and when no `--map-dir` picture folder is configured it reuses the generated dungeon floor art in the same picture picker. The Bots list and a bot's profile also open the standalone tab on that bot.

The component reads these routes (all read-only and behind the normal GM login):

| Route | Answer |
| :--- | :--- |
| `GET /api/view3d/live?id=m<map>i<instance>[g<guid>]` | One frame of the roster on that map and instance copy, capped to the nearest 200 units around the focus. `state` is `live`; `waiting` (no complete roster yet) and `no-serve` (stale roster) answer 503, which clears the markers. |
| `GET /api/state` | The component's own slot picker: one entry per map/instance copy, then one per unit (the same ids). |
| `GET /api/view3d/scene?map=<id>&tiles=<row>:<col>,...` | An empty scene with a note: this dashboard has no navigation-mesh reader, so no ground is drawn. A malformed map or tile list is a 400. |
| `GET /api/view3d/records` | An empty list (there is no replay on this dashboard). |
| `GET /api/view3d/assets/<mapId>/...` | The optional scene folder, served read-only. |
| `GET /api/view3d/char?spec=<json>` | The dressed character GLB for one unit's `appearance` spec; see [Dressed character models](#dressed-character-models-generated-locally). |

A live unit carries its position, facing, health, power, target and state. Players and bots carry `race` and `gender` from the character sweep, so the viewer draws their race model; they never carry a creature `display_id`. NPC and mob units leave `race`/`gender` absent and are the only ones for which `display_id` is meaningful; the commander report does not carry one yet, so it stays absent until that feed or a creature-table join supplies it. `action` comes from the commander report or the roster. A cast is included when the commander report has one (`cast.name`, `cast.target`); the module does not yet report a bot's cast id or cast time.

Every character unit also carries an `appearance` spec with the race, gender, class, the saved customization choices and the equipped display items, so a viewer can request a dressed model instead of a plain capsule:

```json
"appearance": {
  "race": 2, "gender": 0, "class": 1,
  "customizations": [{"optionId": 9020, "choiceId": 62227}],
  "items": [{"slot": 1, "displayId": 50000}, {"slot": 21, "displayId": 60000}]
}
```

`items[].slot` is the WoW inventory type (head 1, shoulder 3, chest 5, legs 7, feet 8, wrists 9, hands 10, back 16, tabard 19, main hand 21, off hand 22, ranged 15/25/26), so the exporter can place a piece without the item template. The choices come from the module: `BOT_APPEARANCE` datagrams carry the in-memory `Player` customizations for a character whose look is new or changed, and repeat an unchanged look every 5 minutes to repair a lost datagram. The equipped items come from the character database: the daemon looks them up for the live roster once a minute. A character the character sweep has not reached yet has no race, so it has no `appearance` and the viewer keeps its plain marker.

## Dungeon and raid map art (generated locally)

The panel's floor art is the client's own in-game dungeon map, generated from the operator's install. It is never committed or shipped:

```bash
python3 tools/observability/scripts/gen_forever_art.py \
  --client "/path/to/World of Warcraft" \
  --dbc-dir "/path/to/extracted/dbc/enUS" \
  --listfile /path/to/build-listfile.csv \
  --out /path/to/forever-art --only dungeons
```

The script prefers UiMap rows of type Dungeon/Micro with `UiMapAssignment` world bounds. The classic-derived client this project targets has none, so it falls back to the client's own `interface/worldmap/<dungeon>/<stem><floor>_<tile>.blp` folders, found through the build listfile, and takes the map bounds from `web/data/zones.json`. It writes `<out>/dungeons/<id>.webp` per floor plus `<out>/dungeons/index.json` (map, name, floor, image, `loc_left`/`loc_right`/`loc_top`/`loc_bottom`, optional `z_min`/`z_max`). Point the daemon's `--art-dir` at `<out>`; the daemon serves the folder read-only under `/forever-art/dungeons/`. The listfile can be generated for the installed build with any CASC listfile source; the art itself always comes from the local client.

The classic build has one bounds rectangle per instance, so every floor shares it and the index carries no z band; the floor picker is then the way to change floors. A client with dungeon UiMaps gives each floor its own bounds and z range.



## 3D scene files (generated locally)

The optional scene folder is the same one the agent's `forever-agent scene3d-export` writes from the operator's own game client. Nothing in it is committed or distributed:

```bash
forever-agent scene3d-export --install "/path/to/World of Warcraft" --map 70 --out ~/forever-agent/scene3d
```

Point the daemon at it with `-scene3d-dir` (or `TBDASH_SCENE3D_DIR`). The folder's layout is `<out>/<mapId>/` with `index.json`, `terrain/<row>_<col>.glb`, `placements/*.json` and `wmo|m2/<fdid>.glb`; `internal/scene3d` serves only those names, only regular files inside the folder, and never follows a symlink out of it. A viewer version that loads the GLBs picks them up from that route; the component copied today draws the units only. Unset, the daemon logs that no scene folder is configured and the view stays on its empty ground.

### Dressed character models (generated locally)

The live frame's `appearance` spec lets the viewer draw a character as it looks in game: the race body with its saved customization choices and the equipped armour, weapons and accessories. The model is exported from the operator's own client by a running forever-agent dashboard, and the TBF dashboard only forwards the request:

```bash
./tortoise-observability ... -view3d-char-url http://127.0.0.1:8081
```

(or `TBDASH_VIEW3D_CHAR_URL`). The value names the forever-agent dashboard root; the TBF daemon answers `GET /api/view3d/char?spec=...` by asking that dashboard's own `/api/view3d/char` with the same spec and streaming the GLB back, so the browser stays on the TBF origin and needs no CORS setup. Credentials may be in the URL (`http://user:pass@host:port`); the agent's own login rules still apply.

Without `-view3d-char-url`, the daemon serves an already exported cache from the scene folder: `chars/<sha256-of-the-spec>.glb`, hashed either over the spec string the viewer sends or over its base64url-decoded JSON (the two cache spellings the exporter may use). That is the name the exporter writes when it caches a model, so a folder exported ahead of time works with no agent running. The scene-folder allowlist accepts exactly that name.

Any miss (no flag, no cached file, an unreachable agent, a spec the exporter refuses) is a 404 or the agent's own error; the viewer then falls back to the character's race miniature.

### Dungeons and raids

- **Dungeons** groups live copies by instance id, so two runs of the same dungeon stay apart. Selecting one shows the map, the party and the first living tank as the anchor.
- **Raids** groups copies by raid and group. An unbound group shows roster data only; a bound group links to its Commanders card and its run line.

### Commanders and maps

Each Commanders card draws a live map of its party with a **Map layers** panel (map picture, party, enemies, route, threat, events, objects). The choice is kept in the browser.

With a folder of client map pictures the maps draw the game's map under the party; without one the markers still work and the map says the picture is missing.

### Dungeon runs tab

The **Dungeon runs** tab reads the run summaries the server writes to `TortoiseBots.Dashboard.RunSummaryDir` or `TraceDir` (see [Run trace](run-trace.md)). It shows per dungeon: runs, success rate, best and median clear time, boss kill times, wipes and deaths. Build and driver filters narrow every number. This is not the live **Dungeons** tab: that one shows the instance copies right now, this one the finished and running traced runs.

## Issue tracking

The daemon turns persistent problems into episodes:

- **Stuck navigation (`STUCK`)**: a moving bot whose position stays frozen for 60+ seconds.
- **Prolonged death (`DEAD_LONG`)**: a dead bot that neither releases nor revives for more than 2 minutes.
- **Unreachable target (`UNREACHABLE_TARGET`)**: a bot keeps a hostile target more than 45 yards away or out of line of sight for 10 seconds.
- **Action loop (`ACTION_LOOP`)**: the same action fails five times within 2 seconds (a counter only, not an episode).

Episodes pass an age gate before alerting (5 minutes by default; `UNREACHABLE_TARGET` after 2 minutes), so transient pathing pauses do not alert.

## Telemetry APIs and metrics

Prometheus metrics at `http://localhost:8095/metrics` include:

- `tortoisebots_active_count{class,role}`
- `tortoisebots_state_ratio{state}`
- `tortoisebots_grinding_xp_per_hour_total`
- `tortoisebots_issues_active{type}`
- `tortoisebots_anomalies_total{type}`
- `tortoisebots_snapshots_total`

Selected REST endpoints (login required, same GM rank):

- `GET /api/v1/status`, `/api/v1/bots`, `/api/v1/issues`
- `GET /api/v1/map/positions` (one map's units, capped; see below)
- `GET /api/view3d/live`, `/api/view3d/scene`, `/api/view3d/records`, `/api/view3d/assets/...`, `/api/view3d/char`, `/api/state` (the 3D map; see below)
- `GET /api/v1/armory/bots`, `/api/v1/armory/bot/{guid}`
- `GET /api/v1/behaviour`
- `GET /api/v1/commanders`, `/api/v1/dungeons`, `/api/v1/raids`
- `GET /api/v1/dungeon-runs`, `/api/v1/dungeon-runs/<map>/runs`
- `GET /api/v1/activity`, `/api/v1/activity/loot`, `/api/v1/activity/quests`
- `GET /api/v1/auctions`
- `WS /api/v1/stream`

For the fight debugger, map layers, agent maps and per-endpoint fields, see [`tools/observability/README.md`](../../tools/observability/README.md).

## Pool KPI report

For offline analysis of a long run:

```bash
python3 tools/pool_kpi_report.py \
  --bots-json path/to/bots.json \
  --logs /path/to/logs \
  --reset "2026-10-02 12:54" \
  --baseline tools/pool_kpi_baseline_2026-10-02.json
```

It reports level progression and XP rate, deaths per minute and prolonged ghosts, and whether bots move to level-appropriate zones. Other flags: `--db-cmd`, `--save-baseline`, `--out`, `--anomaly-totals-json`.

## Map artwork

Map images are client assets and are not bundled:

```bash
python3 -m pip install mpyq Pillow
python3 tools/observability/scripts/gen_zone_maps.py \
  --data "/path/to/WoW/Data" \
  --out tools/observability/maps
```

Point the Map tab and the daemon's `-map-dir` (or `TBDASH_MAP_DIR`) at that folder.

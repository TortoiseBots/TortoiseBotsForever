# PCMD R3: the player's run surface (`.bot run`)

TBF #300 round R3. The repo's round notes name R3 as `.bot run` (R1 binding, R1b hires, R2 orders, R3 run, R4
`.bot commander view`); the spec file itself is not in the tree. This round ports the player-facing run verbs over the
existing run engine, not the GameMaster's `<leader>`-addressed surface.

## What was built

- The rule (`forever/src/host/player/TbPlayerCommanderPure.h`): `PlayerRunVerbs`, `IsPlayerRunVerb`,
  `IsNonPlayerRunWord`, `PlayerRunVerbList`, and `JudgeRun`. The decision order is the one switch (`RunSurfaceOn`), the
  caller's standing binding, then the card's own shape (`RunAllowed`). The six verbs are `start`, `stop`, `pause`,
  `resume`, `status`, `events`; `decisions`, `system`, `lfg`, `for`, `reloadplans`, `list`, `mode`, `here` and `skip`
  are GameMaster-only and answer `unsupported`.
- The handler (`forever/src/host/player/TbPlayerCmdRun.cpp`): the caller's binding supplies the lead bot, so the
  GameMaster's `<leader>` word is not typed. `start [<plan>] [from step <N> | from leg <leg>] [lead=player [tank <Bot>]]`
  resolves the one plan of the map when no plan is named, parses a placed start with `DungeonRun::ParseStartArgs`, runs
  `run::PreflightStart` and then `run::StartRun` (bot-led) or `run::StartPlayerLedRun` (`lead=player`). The other verbs
  read `run::Find`/`run::All`, run `run::PreflightRunControl` (the shared owner/observer rule), then
  `run::StopRun`/`PauseRun`/`ResumeRun`. `events` reads the record's ring with `since=`.
- Answers use the one `Outcome`/`Emit` builder every `.bot` commander verb uses: one human run line
  (`TortoiseBots: run <Lead>: <plan> <state>, step <N>/<steps> (<kind> <leg>)`, the pause note or stop reason), the
  event rows for `events`, then one `TBM:ACTION_ACK|run <verb>|party|<n>|<detail>` or `TBM:ACTION_ERR`.
- Dispatch (`TbPlayerCmd.cpp`) routes `run` beside `commander` and `cmd`, before the unknown-verb refusal; `.bot help`
  shows the run rows under `cmdr::SurfaceOn()`.
- The addon's existing `run` verb (`host/TbAddonInfo.cpp`) keeps its `status`, `here` and `list` readers, and its
  mutations (`start|stop|pause|resume|events`) now run the same player handler with the reply sink set, so chat and the
  addon answer one way.
- No new config key: `AiPlayerbot.DungeonSelfClear` is the run switch and the card's own shape is the bind's. No core
  change, no direct database query, no CMake edit (`forever/src/**/*.cpp` is globbed).

## Behaviour choices

- A Remote binding starts a **bot-led** plan (the binding's lead bot leads its own party); an InParty binding starts a
  **player-led** plan with `lead=player` (you lead and walk, the lead bot or `tank <Bot>` pulls). The engine's own
  `not-leader` refusal tells an InParty caller to add `lead=player`.
- No plan named: the one loaded plan for the map is used (lead bot's map for bot-led, the caller's map for player-led);
  none or several answer `no-plan` naming them.
- `from ...` is bot-led only, as on `.tb run`; `tank <Bot>` is player-led only and defaults to the binding's lead.
- The binding is not changed by any run verb. A bot-led start still binds the party to the tank through `run::StartRun`
  as `.tb run` does, and the engine restores the player's commander entries when the run ends.

## Tests

- `forever/tools/test_player_commander.cpp`: 675 checks, 0 failed. New cases `run_verb_list_and_non_player_words` and
  `run_needs_the_switch_and_a_card` (the switch, the card, the shape; a Remote card with `RemoteCommander = 0` is
  `disabled`).
- `forever/tools/test_player_commander_wiring.py`: 39 tests OK, all mutations caught. New pins: Dispatch routes `run`
  before the unknown-verb refusal; the help rows are gated; the handler uses `cmd::ResolveBinding`/`BindingKindOf` and
  `JudgeRun`, and the start/control verbs call the shared engine entry points; the GameMaster words are
  `unsupported`; the addon mutation path calls the player handler with the reply sink; the docs list the round.
  `PLAYER_CMDR_MUTATE=1` adds `run-surface-gate-dropped`, `run-binding-gate-dropped` and `run-shape-gate-dropped`.
- Gates: `python3 tools/verify_okf.py` PASSED, `python3 tools/test_forever_no_direct_queries.py` 5 tests OK,
  `python3 forever/tools/slice_registry_check.py --quiet` `(a)=0`, `python3 forever/tools/gen_aiplayerbot_conf.py --check`
  matches, `git diff --check` clean.

## Build

Not built here (the lead builds once): the new file is compiled in both `TORTOISEBOTS_SLICE1=ON` (the real handler) and
`OFF` (its stub), and `TbAddonInfo.cpp` compiles against the stub in OFF. No other translation unit was changed.

## Live check (owed)

Server with `AiPlayerbot.RemoteCommander = 1` and `AiPlayerbot.DungeonSelfClear = 1`; a non-GM account with four own
characters and `.bot add` for each, a dungeon plan loaded for the map.

**Remote (bot-led):**
1. Invite the four bots, promote the tank bot, `/leave`.
2. `.bot commander bind <Tank>` → ok.
3. Walk the party into a dungeon whose plan is loaded. `.bot run start` → `TortoiseBots: run <Tank>: <plan> running, step 1/<steps> ...` and an ACK.
4. `.bot cmd stay` → `not-bound`/`in-run` (a running run refuses orders). `.bot run pause` → paused; `.bot cmd stay` → accepted; `.bot run resume`.
5. `.bot run status`; `.bot run events since=0` → event rows.
6. `.bot run stop` → `stopped`; `.bot run status` still reads the record; `.bot commander status` shows the binding unchanged.

**InParty (player-led):**
1. Stay in the party with the bots, `.bot commander bind <Tank> <B> <C> <D> inparty` → ok.
2. Inside the plan's dungeon, `.bot run start <plan> lead=player` → player-led line; the tank pulls. Without `lead=player` the answer is `not-leader` (add the word).
3. `.bot run pause`; `.bot cmd follow` accepted; `.bot run resume`; `.bot run stop` → the bots follow you again.

**Addon:** `run start <plan>`, `run pause`, `run resume`, `run stop` send the same lines plus the one `TBM:ACTION_ACK`/`ERR`;
`run status` also reads a Remote binding's run (the caller is outside its party); `here` and `list` are unchanged.

**Refusals:** `.bot run start` with no binding → `not-bound`; with `AiPlayerbot.DungeonSelfClear = 0` → `disabled`; `.bot run decisions` → `unsupported`; `.bot run events since=x` → `bad-argument`.

## Limits

- `.bot commander view` (R4) is not here; `.bot run` does not add `list`/`here`/`mode` to chat (the addon's read-only
  readers already exist). `.bot run skip` is not on the TBF `.tb run` surface, so it is `unsupported`.
- The player surface does not offer `speed=` or `until` (the `.tb` test knobs), and a held/ended run's record is read
  only through `status`/`events`.

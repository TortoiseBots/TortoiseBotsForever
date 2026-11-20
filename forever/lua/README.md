# ForeverCore test toolkit (Lua, runs in ForeverLua; TEST SERVERS ONLY)

The `.tt` GM command of the agent's test toolkit, ported from the Eluna toolkit (`tools/eluna/test-toolkit`) to the
ForeverLua module (`TortoiseBots/forever-lua`, built into ForeverCore with `-DBUILD_FOREVER_LUA=1`,
`ForeverLua.Enable = 1`, `ForeverLua.CommandRoots = "tt"`). Written for the ForeverLua API; no Eluna calls.

The protocol is unchanged: `.tt <sub> [args] #<id>` is answered with one system line `TTJSON {...}`
(`v`, `cmd`, `ok`, `id`, `ts`; `quiet` and `place` answer twice, `read` 1 and `read` 2 with `final`). The one change is
that guids are ObjectGuid strings (`ObjectGuid::ToString`, e.g. `Creature-0-1-2-3-14-0000A1B2C3`), not 64-bit hex numbers.

| File | What |
|---|---|
| `tt/tt_core.lua` | config, helpers, reply line, unit snapshot, the `.tt` dispatcher (`Cmd.register("tt", ...)`) |
| `tt/tt_query.lua` | `q floor`, `q units`, `q unit`, `q los`, `q gos`, `q group` |
| `tt/tt_actions.lua` | `quiet`, `clearto`, `place`, `reset` |
| `tests/mock_tt_test.lua` | mock test with plain `lua5.4` (fake handles), no server |

Left out on purpose: `q inst` and `q link` (saved instance data and `creature_linking` need raw SQL, which ForeverLua does
not offer) and the `TTEV` telemetry (a separate slice). `reset` runs `.instance unbind <map>` with the caller's own
rights (the Eluna call that unbound every group member is not in the module).

Install on a test server: copy `tt/*.lua` and (for the live self-test) `forever-lua/scripts/selftest/selftest.lua` into the
`ForeverLua.ScriptPath` folder, then `.lua reload`. `.tt selftest #id` and `.tt selftest-loop` are the live checks.

Live check (2026-11-20, `forever-test2`, core c0341987 with the ForeverLua module ON): `.tt q floor/units/group`, `quiet`, `clearto`, `place` and the module selftest passed; every reply carried ObjectGuid strings.

"use strict";
// Run by commandersjs_test.go under node: the ForeverCore Server tab's live bot settings. renderServerPanel draws the
// sections foreverBotsSections builds from SERVER_INFO; the check runs that builder with the section helpers stubbed and
// asserts every pool, tuning, group, world and log row the module sends.
//   node server_panel_check.js <app.js>
const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const src = fs.readFileSync(path.resolve(process.argv[2]), "utf8");
function grab(name) {
  const re = new RegExp(`^  function ${name}\\(`, "m"), m = re.exec(src);
  assert.ok(m, `${name} not found in app.js`);
  const end = src.indexOf("\n  }\n", m.index);
  assert.ok(end > m.index, `${name} has no end`);
  return src.slice(m.index, end + 4);
}

const ctx = { console };
vm.createContext(ctx);
vm.runInContext(grab("foreverBotsSections"), ctx);

const seen = [];
const settingsSection = (title, rows) => { seen.push({ title, rows }); return title; };
const num = (v) => String(v);
const flagBadge = (v) => (v === "1" ? "on" : "off");
const cfg = (k) => "AiPlayerbot." + k;

const info = {
  bots: {
    active_alone: 10, pool_budget_us: 2000, pool_budget_gate_ms: 50, dashboard_interval_ms: 2000,
    group_nearby: "1", raid_nearby: "0", invite_player: "1", timed_logout: "0", remote_commander: "1",
    force_active_near: "1", limit_combat: "0", auto_do_quests: "1",
    avoid_towns: "1", leave_zones: "0", lft: "1", bg: "0", ah_buyer: "1", level_ladder: "1",
    disable_activity: "0", camps_enabled: "0",
    bot_loot_uncommon: 1.5, bot_loot_rare: 1.2, ah_market: "1",
    auto_learn_trainer_spells: "1", auto_learn_quest_spells: "1", auto_learn_quest_spells_alts: "0",
    level_up_mounts: "1", turtle_mount_at_level: 40,
  },
  rates: { bot_xp_mult: 2 },
  diagnostics: { perf_mon: "0", bot_events: "1", unreachable: "0", deaths: "1" },
  pool: { total: 40, ceiling: 100 },
  pool_census: { total: 5 },
  behaviour: { any: 1 },
};
let poolDrawn = 0;
ctx.foreverBotsSections(info, num, flagBadge, settingsSection, cfg,
  (pool, n, c) => { poolDrawn += 1; assert.strictEqual(pool.total, 40); return "POOL-HEALTH"; },
  () => "CENSUS", () => "BEHAVIOUR");

assert.deepStrictEqual(seen.map((s) => s.title),
  ["BOTS · POOL", "BOTS · TUNING", "BOTS · GROUPS", "BOTS · WORLD", "DIAGNOSTICS · LOGS"]);
const rows = (title) => {
  const section = seen.find((s) => s.title === title);
  assert.ok(section, title + " missing");
  return section.rows;
};
const row = (title, label) => {
  const found = rows(title).find((r) => r[0] === label);
  assert.ok(found, `${title}: ${label} missing`);
  return found;
};
const is = (title, label, value, hint) => {
  const r = row(title, label);
  assert.strictEqual(r[1], value, `${title}: ${label}`);
  if (hint) assert.strictEqual(r[2], hint, `${title}: ${label} hint`);
};

// The pool block (size and bands), the alone share, the tick budget and the dashboard interval.
assert.strictEqual(poolDrawn, 1, "the pool block is drawn");
is("BOTS · POOL", "Active alone", "10", "AiPlayerbot.botActiveAlone");
is("BOTS · POOL", "Pool budget", "2000 µs / 50 ms", "AiPlayerbot.PoolTickBudgetUs / AiPlayerbot.PoolBudgetWhenTickOverMs");
is("BOTS · POOL", "Dashboard interval", "2000 ms", "TortoiseBots.Dashboard.IntervalMs");

// Tuning: XP, loot, the market and the auto-learn/mount flags.
is("BOTS · TUNING", "XP rate", "2", "AiPlayerbot.XPRate");
is("BOTS · TUNING", "Loot rate uncommon", "1.5", "AiPlayerbot.BotLootRateUncommon");
is("BOTS · TUNING", "Loot rate rare", "1.2", "AiPlayerbot.BotLootRateRare");
is("BOTS · TUNING", "Auto-learn trainer spells", "on", "AiPlayerbot.AutoLearnTrainerSpells");
is("BOTS · TUNING", "Auto-learn quest spells (alts)", "off", "AiPlayerbot.AutoLearnQuestSpellsAlts");
is("BOTS · TUNING", "Level-up mounts", "on", "AiPlayerbot.LevelUpMounts");
is("BOTS · TUNING", "Turtle mount at level", "40", "AiPlayerbot.TurtleMountAtLevel");

// Group and raid behaviour.
is("BOTS · GROUPS", "Group nearby", "on", "AiPlayerbot.RandomBotGroupNearby");
is("BOTS · GROUPS", "Raid nearby", "off", "AiPlayerbot.RandomBotRaidNearby");
is("BOTS · GROUPS", "Auto quests", "on", "AiPlayerbot.AutoDoQuests");

// World flags and the log switches.
is("BOTS · WORLD", "LFT", "on", "AiPlayerbot.RandomBotLftEnabled");
is("BOTS · WORLD", "Camps", "off", "AiPlayerbot.CampEnabled");
is("DIAGNOSTICS · LOGS", "PerfMon", "off", "AiPlayerbot.PerfMonEnabled");
is("DIAGNOSTICS · LOGS", "deaths log", "on", "deaths.csv");

// The panel actually draws the builder: a ForeverCore info object goes through it.
assert.ok(/\$\{foreverBotsSections\(info, num, flagBadge, settingsSection, cfg, poolSection, poolCensusSection, behaviourSection\)\}/.test(src),
  "the Forever server branch does not draw foreverBotsSections");

console.log("server panel ui ok");

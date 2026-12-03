"use strict";
// Run by commandersjs_test.go under node: the Guild orders tab (web/static/js/app.js). Rows keep a fixed order between polls
// (needs-you, running, finished; newest first, bot name as the tie-break; children oldest first), the guild filter is a
// labelled select with full names and in-progress counts (hidden for one guild), and the opened order shows a per-type stage
// stepper derived from its state, step and history. Every reason is in plain words, never an internal token.
const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const appPath = path.resolve(process.argv[2]);
const src = fs.readFileSync(appPath, "utf8");

function grab(name) {
  const m = new RegExp(`^  function ${name}\\(`, "m").exec(src);
  assert.ok(m, `${name} not found in app.js`);
  const end = src.indexOf("\n  }\n", m.index);
  assert.ok(end > m.index, `${name} has no closing brace in app.js`);
  return src.slice(m.index, end + 4);
}

// A one-line or multi-line const object from app.js, so the check reads the same wording the page uses.
function grabConst(name) {
  const m = new RegExp(`^  const ${name} = `, "m").exec(src);
  assert.ok(m, `${name} not found in app.js`);
  const rest = src.slice(m.index);
  const oneLine = rest.indexOf(";\n");
  const multiLine = rest.indexOf("\n  };\n");
  assert.ok(oneLine !== -1, `${name} has no end in app.js`);
  const end = multiLine !== -1 && multiLine < oneLine ? multiLine + "\n  };\n".length : oneLine + 2;
  return rest.slice(0, end);
}

function order(props) {
  return Object.assign({
    bot_guid: 1, bot: "Bot", class: 1, guild: "Guild A", giver: "Giver", parent: "", parent_guid: 0,
    type: "farm", item_id: 100, item_name: "Item", quality: 1, icon: "", amount: 1, hours: 0, keep: false,
    delivered: 0, carried: 0, state: "working", reason: "-", step: "-", supply_item: 0, supply_name: "",
    supply_count: 0, supply_vendor: false, farm_zone: 0, worked_sec: 0, nogain_sec: 0, need: null, bring: null,
    given: null, created_at: 1000, updated_at: 1100, online: true, steps: [],
  }, props || {});
}

const ctx = {
  console,
  document: { getElementById: () => null },
  state: { bots: [] },
  gord: { open: {}, data: { trails: {} } },
  esc: (v) => String(v == null ? "" : v).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;"),
  getZoneName: (id) => ({ 12: "Durotar", 28: "Felwood", 400: "Thousand Needles" })[id] || `Zone ${id}`,
  classColor: () => "#c69b6d",
  classNameById: () => "Warrior",
  getItemIconUrl: (icon) => `/forever-art/icons/${icon}.png`,
  formatMoney: (c) => `${Math.floor((c || 0) / 10000)}g`,
  goB: (s) => `<strong>${String(s == null ? "" : s)}</strong>`,
  routeHash: (r) => `#${r.tab}/bot/${r.bot}/${r.ptab}`,
};
vm.createContext(ctx);

vm.runInContext(["GO_FINISHED", "GO_STATE", "GO_TYPE", "GO_SOURCE", "GO_REASON", "GO_HOW", "GO_TRAIL"]
  .map(grabConst).join("\n"), ctx);

vm.runInContext([
  grab("goReason"), grab("goAgo"), grab("goClock"), grab("goDur"), grab("goKids"), grab("goNeedsYou"),
  grab("goTreeRunning"), grab("goTreeNeedsYou"), grab("goRank"), grab("goSortOrders"), grab("goSortKids"),
  grab("goGuildChoices"), grab("goTypeLabel"), grab("goHave"), grab("goZone"), grab("goSince"),
  grab("goReagents"), grab("goStages"), grab("goStepper"), grab("goNow"), grab("goBar"), grab("goPill"),
  grab("goHistory"), grab("goLoot"), grab("goWhere"), grab("goBotHref"), grab("goDetails"), grab("goRow"),
].join("\n"), ctx);

// The bot name in a row opens the bot's bags over the tab.
function checkBotLink(row) {
  if (!row.includes('class="go-who bot-link"') || !row.includes("#guildorders/bot/")) {
    throw new Error("guild order row lacks the bot profile link");
  }
}

// ---- sample orders: one of each type, a craft with a sub-order, a needs-you order, a cant and a finished one ----------
const needs = order({
  bot_guid: 2, bot: "Bravo", guild: "Guild A", type: "craft", item_name: "Linen Bag", state: "waiting", reason: "needitems",
  created_at: 900, updated_at: 1000,
  need: [{ item_id: 2320, name: "Coarse Thread", count: 2 }, { item_id: 2605, name: "Blue Dye", count: 1 }],
});
const farm = order({
  bot_guid: 1, bot: "Alpha", guild: "Guild B", item_name: "Peacebloom", icon: "1234", amount: 5, step: "farm", farm_zone: 12,
  delivered: 2, carried: 1, created_at: 1000, updated_at: 1200,
  steps: [
    { at: 1010, state: "working", reason: "-", step: "farm", item_name: "Peacebloom", farm_zone: 12, delivered: 0 },
    { at: 1100, state: "working", reason: "-", step: "farm", item_name: "Peacebloom", farm_zone: 12, delivered: 2 },
  ],
});
const buy = order({
  bot_guid: 3, bot: "Echo", guild: "Guild B", type: "buy", item_name: "Mithril Ore", amount: 2, step: "ah",
  created_at: 950, updated_at: 1050,
});
const finished = order({
  bot_guid: 4, bot: "Delta", guild: "Guild A", item_name: "Silverleaf", state: "done", delivered: 1,
  created_at: 1100, updated_at: 1160, steps: [{ at: 1160, state: "done", reason: "-", step: "-", item_name: "Silverleaf" }],
});
const cant = order({
  bot_guid: 5, bot: "Charlie", guild: "Guild A", item_name: "Fadeleaf", amount: 3, state: "cant", reason: "nosource",
  created_at: 800, updated_at: 860,
});
const child = order({
  bot_guid: 6, bot: "Foxtrot", guild: "Guild A", item_id: 2320, item_name: "Coarse Thread", amount: 3, delivered: 1,
  step: "craft", parent_guid: 2, parent: "Bravo", created_at: 930, updated_at: 1020,
});
const enchant = order({
  bot_guid: 7, bot: "Golf", guild: "Guild C", type: "enchant", item_name: "Enchant Bracer - Stamina", state: "ready",
  created_at: 700, updated_at: 760,
});

const kids = new Map([[needs.bot_guid, [child]]]);
const roots = [farm, buy, enchant, finished, cant, needs];

// ---- deterministic order: needs-you first, then running, then finished; newest first, bot name as tie-break --------------
const sorted = Array.from(ctx.goSortOrders(roots, kids), (o) => o.bot);
assert.deepStrictEqual(sorted, ["Bravo", "Alpha", "Echo", "Golf", "Delta", "Charlie"],
  "needs-you, then running newest first, then finished newest first: " + sorted.join(","));
assert.deepStrictEqual(Array.from(ctx.goSortOrders(roots, kids), (o) => o.bot), sorted, "the same data sorts the same way every poll");
const sibling = order({ bot_guid: 8, bot: "Aardvark", created_at: 930 });
assert.deepStrictEqual(Array.from(ctx.goSortKids([child, sibling]), (o) => o.bot), ["Aardvark", "Foxtrot"],
  "children are oldest first, the bot name as the tie-break");

// ---- guild select: full names, in-progress counts, All first; nothing for a single guild -------------------------------
assert.deepStrictEqual(Array.from(ctx.goGuildChoices(roots, kids), (c) => c.label),
  ["All guilds (4)", "Guild A (1)", "Guild B (2)", "Guild C (1)"], "full guild names with in-progress counts");
assert.deepStrictEqual(Array.from(ctx.goGuildChoices([farm, buy], kids)), [], "one guild needs no filter");

// ---- per-type stages --------------------------------------------------------------------------------------------------
const farmStages = ctx.goStages(farm, []);
assert.deepStrictEqual(Array.from(farmStages, (s) => s.label),
  ["Check bags & mail", "Travel to zone", "Gather / hunt", "Deliver (bank or mail)"], "farm stages");
assert.deepStrictEqual(Array.from(farmStages, (s) => s.state), ["done", "done", "current", "pending"], "farm runs at Gather");
assert.strictEqual(farmStages[1].detail, "Durotar", "the travel stage names the zone");
assert.strictEqual(farmStages[2].detail, "3 of 5 gathered", "the gather stage counts what it holds and delivered");

const buyStages = ctx.goStages(buy, []);
assert.deepStrictEqual(Array.from(buyStages, (s) => s.label),
  ["Check bags & mail", "Auction house", "Collect from mailbox", "Deliver"], "buy stages");
assert.deepStrictEqual(Array.from(buyStages, (s) => s.state), ["done", "current", "pending", "pending"], "buy runs at the auction house");

const craftStages = ctx.goStages(needs, [child]);
assert.deepStrictEqual(Array.from(craftStages, (s) => s.label), ["Reagents", "Craft", "Deliver"], "craft stages");
assert.strictEqual(craftStages[1].detail, "0 of 1 crafted", "the craft stage counts the crafted amount");
const reagents = Array.from(craftStages[0].rows || []);
assert.strictEqual(reagents.length, 2, "one line per reagent: " + JSON.stringify(reagents));
assert.ok(reagents.some((r) => r.name === "Coarse Thread" && /sub-order/.test(r.source) && r.mini === "6:930"),
  "a sub-order reagent names the child bot and links its row");
assert.ok(reagents.some((r) => r.name === "Blue Dye" && r.source === "asked you"), "a missing reagent says it is asked of you");

const enchantStages = ctx.goStages(enchant, []);
assert.deepStrictEqual(Array.from(enchantStages, (s) => s.label), ["Materials", "Meet", "Enchant", "Done"], "enchant stages");
assert.deepStrictEqual(Array.from(enchantStages, (s) => s.state), ["done", "current", "pending", "pending"], "ready waits at Meet");

const cantStages = ctx.goStages(cant, []);
const failed = cantStages.find((s) => s.state === "failed");
assert.ok(failed, "a cant order shows one failed stage");
assert.strictEqual(failed.reason, "found no way to get it", "the reason is in plain words, not the token");
assert.ok(!JSON.stringify(cantStages).includes("nosource"), "the raw reason token never reaches a stage");

assert.ok(ctx.goStages(finished, []).every((s) => s.state === "done"), "a finished order has every stage done");
assert.ok(ctx.goStepper(finished, []).includes("All stages done · total time 1 min"), "a finished order shows its total time");

// ---- rows and opened details: type in a word, progress, icon, sub-order link, no internal tokens ----------------------
const rows = roots.map((o) => ctx.goRow(o, ctx.goKids(kids, o.bot_guid), 0)).join("") +
  ctx.goRow(child, [], 1);
checkBotLink(rows);
assert.ok(rows.includes("2 / 5 delivered"), "the progress bar reads as a delivered count");
assert.ok(rows.includes(">Farm<") && rows.includes(">Craft<") && rows.includes(">Buy<") && rows.includes(">Enchant<"),
  "every row names its order type in a word");
assert.ok(rows.includes('class="go-icon"') && rows.includes("/forever-art/icons/1234.png"), "an item icon is drawn");
assert.ok(rows.includes('color:#c69b6d'), "the bot keeps its class colour");

ctx.gord.open = {};
roots.forEach((o) => { ctx.gord.open[`${o.bot_guid}:${o.created_at}`] = true; });
ctx.gord.open[`${child.bot_guid}:${child.created_at}`] = true;
const opened = roots.map((o) => ctx.goRow(o, ctx.goKids(kids, o.bot_guid), 0)).join("") +
  ctx.goRow(child, [], 1);
["nosource", "needitems", "cannot:", "lowskill", "norange", "norecipe", "bagsfull", "noauctioneer", "nolisting",
  "needsprofession", ">working<", ">deliver<", ">farm<", ">ah<"].forEach((token) => {
  assert.ok(!opened.includes(token), "no internal token leaks: " + token);
});
assert.ok(opened.includes('data-mini="6:930"'), "the sub-order reagent row links the child row");
assert.ok(opened.includes("from Foxtrot (sub-order)"), "the reagent names the child bot");
assert.ok(opened.includes("found no way to get it"), "the failed stage explains itself in words");

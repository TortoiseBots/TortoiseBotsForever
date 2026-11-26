"use strict";
// Run under node by forever/tools/test_aotc_scope.py: the scraper's scope rules, without a browser or a DOM.
// A PvP capture is only posted when the result rows themselves proved they were rendered for exactly the requested
// ruleset: the page names that ruleset in its results and the rows changed after the selection (or the page already
// showed only it), the filter holds that ruleset alone, and no render that showed the requested ruleset together
// with another was taken for the final one. A selection switches the other options off before the requested one on,
// so that mixed render is never produced. A label that names another ruleset stops the capture; no refresh, no
// label, or a control that redraws alone is not proof, and a page that never names the scope is skipped.
// Normal and Roleplay realms are refused before any page is opened, and only the four PvP labels produce a file name.
const assert = require("assert");
const path = require("path");

const S = require(path.resolve(process.argv[2] || path.join(__dirname, "scrape.js")));

let checks = 0;
const failures = [];
function check(what, fn) {
  checks += 1;
  try {
    fn();
  } catch (e) {
    failures.push(what);
    console.log("FAIL: " + what + ": " + e.message);
  }
}

// --- only the four PvP rulesets are scopes ----------------------------------------------------------------
for (const label of ["US PvP", "EU PvP", "KR PvP", "TW PvP", "us pvp", "EU-pvp"]) {
  check("accepts the PvP ruleset " + label, () => assert.ok(S.canonRuleset(label)));
}
check("canonicalises the accepted labels", () => assert.deepStrictEqual(
  ["us pvp", "EU-pvp", "kr", "tw pvp"].map(S.canonRuleset), ["US PvP", "EU PvP", null, "TW PvP"]));
for (const label of ["US Normal", "EU Roleplay", "KR Normal", "XX PvP", "PvP", "", null, undefined]) {
  check("rejects the non-PvP label " + JSON.stringify(label), () => assert.strictEqual(S.canonRuleset(label), null));
}
check("the four accepted labels are exactly the PvP rulesets", () => assert.deepStrictEqual(S.PVP_RULESETS, ["US PvP", "EU PvP", "KR PvP", "TW PvP"]));
check("a pass refuses a Normal realm instead of scraping", () => assert.deepStrictEqual(S.canonRulesets(["US PvP", "US Normal"]), {error: "US Normal"}));
check("a pass refuses a Roleplay realm", () => assert.deepStrictEqual(S.canonRulesets(["EU Roleplay"]), {error: "EU Roleplay"}));
check("a pass keeps the other valid rulesets in order, once each", () => assert.deepStrictEqual(
  S.canonRulesets(["EU PvP", "US PvP", "eu-pvp"]), {rulesets: ["EU PvP", "US PvP"]}));
check("the file-name suffix of each ruleset matches the converter's names", () => assert.deepStrictEqual(
  S.PVP_RULESETS.map(S.rulesetSlug), ["us-pvp", "eu-pvp", "kr-pvp", "tw-pvp"]));

// --- what counts as proof of the result scope --------------------------------------------------------------
const verdict = o => S.scopeVerdict(Object.assign({want: "US PvP"}, o));
const ROWS_A = ["Mortal Strike: 90.0%: 180 of 200 characters with enough points"];
const ROWS_B = ["Mortal Strike: 95.0%: 95 of 100 characters with enough points"];
check("changed rows are proof when the page shows no label", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_B, labels: []}), "ok"));
check("unchanged rows are not proof without a label", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_A, labels: []}), "wait"));
check("a matching label alone is not proof when the selection was changed", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_A, labels: ["US PvP"], alreadyScoped: false}), "wait"));
check("a matching label proves a page that already showed that scope", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_A, labels: ["US PvP"], alreadyScoped: true}), "ok"));
check("a matching label without loaded rows is not proof", () =>
  assert.strictEqual(verdict({rowsBefore: [], rowsNow: [], labels: ["US PvP"], alreadyScoped: true}), "wait"));
check("an already selected level group or tab needs a page label, not a refresh", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_A, labels: [], alreadyScoped: true}), "wait"));
check("an already selected level group or tab is accepted as its own render", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_A, labels: [], controlActive: true}), "ok"));
check("an already selected control is still stopped by another ruleset label", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_A, labels: ["EU PvP"], controlActive: true}), "mismatch"));
check("a label for another ruleset stops the capture", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_B, labels: ["EU PvP"]}), "mismatch"));
check("two labels on the page stop the capture", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_B, labels: ["US PvP", "EU PvP"]}), "mismatch"));
check("labels are compared without case", () =>
  assert.strictEqual(verdict({rowsBefore: ROWS_A, rowsNow: ROWS_B, labels: ["us pvp"]}), "ok"));

// --- the selection order: other options off before the wanted one goes on ----------------------------------
const step = o => S.nextClick(Object.assign({want: "US PvP", radio: false}, o));
check("a mixed selection is cleared before the wanted option is selected", () => {
  const state = {"US PvP": false, "EU PvP": true, "KR PvP": true};
  const clicks = [];
  for (let i = 0; i < 10; i++) {
    const next = step({options: Object.keys(state).map(label => ({label, on: state[label]}))});
    if (!next) break;
    clicks.push(next);
    state[next] = !state[next];
    if (next === "US PvP")
      assert.ok(!Object.keys(state).some(l => l !== "US PvP" && state[l]), "US PvP came on while another was on");
  }
  assert.deepStrictEqual(clicks, ["EU PvP", "KR PvP", "US PvP"]);
  assert.deepStrictEqual(state, {"US PvP": true, "EU PvP": false, "KR PvP": false});
});
check("the wanted option is not clicked while another is still on", () => assert.notStrictEqual(
  step({options: [{label: "US PvP", on: false}, {label: "EU PvP", on: true}, {label: "KR PvP", on: true}]}), "US PvP"));
check("a cleared list takes the selection click on the wanted option", () => assert.strictEqual(
  step({options: [{label: "US PvP", on: false}, {label: "EU PvP", on: false}]}), "US PvP"));
check("a final selection needs no click", () => assert.strictEqual(
  step({options: [{label: "US PvP", on: true}, {label: "EU PvP", on: false}]}), null));
check("a radio group selects the wanted option in one click", () => assert.strictEqual(
  step({radio: true, options: [{label: "US PvP", on: false}, {label: "EU PvP", on: true}]}), "US PvP"));
check("a selected radio group needs no click", () => assert.strictEqual(
  step({radio: true, options: [{label: "US PvP", on: true}, {label: "EU PvP", on: false}]}), null));

// --- the wait: a delayed refresh is awaited, a failed one times out, a scope change stops it ---------------
(async () => {
  // delayed refresh: the rows arrive for the ruleset after 1.2 s
  let clock = 0, reads = 0;
  const delayed = await S.awaitScopedResults(() => {
    reads += 1;
    return {rows: clock >= 1200 ? ROWS_B : ROWS_A, labels: []};
  }, "US PvP", {rowsBefore: ROWS_A, pollMs: 500, waitMs: 10000, sleep: async ms => { clock += ms; }});
  check("a delayed refresh is waited for and accepted", () => {
    assert.strictEqual(delayed.verdict, "ok");
    assert.ok(reads >= 3, "the wait polled " + reads + " times");
    assert.ok(clock >= 1200 && clock < 10000, "the refresh landed at " + clock + " ms");
  });

  // failed refresh: the page never updates, and the wait stops
  clock = 0; reads = 0;
  const failed = await S.awaitScopedResults(() => {
    reads += 1;
    return {rows: ROWS_A, labels: []};
  }, "US PvP", {rowsBefore: ROWS_A, pollMs: 500, waitMs: 10000, sleep: async ms => { clock += ms; }});
  check("a failed refresh times out instead of passing", () => assert.strictEqual(failed.verdict, "timeout"));
  check("the failed wait stops at the time limit", () => {
    assert.ok(reads <= 22, "the wait polled " + reads + " times");
    assert.ok(clock >= 10000 && clock <= 10500, "the wait stopped at " + clock + " ms");
  });

  // scope change between captures: the page switches to another ruleset after the first look
  clock = 0;
  const changed = await S.awaitScopedResults(() => {
    const first = clock === 0;
    return {rows: ROWS_A, labels: first ? [] : ["EU PvP"]};
  }, "US PvP", {rowsBefore: ROWS_A, pollMs: 500, waitMs: 10000, sleep: async ms => { clock += ms; }});
  check("a scope change between captures is not posted", () => {
    assert.strictEqual(changed.verdict, "mismatch");
    assert.deepStrictEqual(changed.labels, ["EU PvP"]);
  });

  // an already selected level group or tab (its rows are the page's own render): accepted without a label
  reads = 0;
  const control = await S.awaitScopedResults(() => {
    reads += 1;
    return {rows: ROWS_A, labels: []};
  }, "US PvP", {rowsBefore: ROWS_A, controlActive: true, pollMs: 500, waitMs: 2000, sleep: async () => {}});
  check("an already selected control is accepted as its own render", () => {
    assert.strictEqual(control.verdict, "ok");
    assert.strictEqual(reads, 1);
  });

  // a page already showing the scope: accepted on the first look, no refresh needed
  reads = 0;
  const already = await S.awaitScopedResults(() => {
    reads += 1;
    return {rows: ROWS_A, labels: ["US PvP"]};
  }, "us pvp", {rowsBefore: ROWS_A, alreadyScoped: true, pollMs: 500, waitMs: 10000, sleep: async () => {}});
  check("an already-scoped page is accepted without a refresh", () => {
    assert.strictEqual(already.verdict, "ok");
    assert.strictEqual(reads, 1);
  });

  // the filter control redraws, the data does not: the label that comes with it is not proof either
  clock = 0;
  const redraw = await S.awaitScopedResults(() => ({rows: ROWS_A, labels: ["US PvP"]}), "US PvP",
    {rowsBefore: ROWS_A, alreadyScoped: false, pollMs: 500, waitMs: 2000, sleep: async ms => { clock += ms; }});
  check("a filter redraw without new rows is not posted", () => assert.strictEqual(redraw.verdict, "timeout"));

  // --- a ruleset selection: the page's label is required, and a mixed render is never the final one ---------
  const MIXED_ROW = ["Mortal Strike: 92.5%: 370 of 400 characters with enough points"];
  const strict = (read, o) => S.awaitScopedResults(read, "US PvP", Object.assign(
    {rowsBefore: ROWS_A, pollMs: 500, waitMs: 10000, requireLabel: true, retryMismatch: true,
     sleep: async ms => { clock += ms; }}, o));

  // the intermediate render shows the requested ruleset together with the old one, before the final refresh
  clock = 0; reads = 0;
  const mixed = await strict(() => {
    reads += 1;
    if (clock < 1500) return {rows: MIXED_ROW, labels: ["US PvP", "EU PvP"], filterOk: false};
    return {rows: ROWS_B, labels: ["US PvP"], filterOk: true};
  });
  check("mixed rows and a mixed label are not the final result", () => {
    assert.strictEqual(mixed.verdict, "ok");
    assert.strictEqual(reads, 4, "the wait looked " + reads + " times");
    assert.ok(clock >= 1500, "the wait accepted the render at " + clock + " ms");
  });
  check("the accepted render is the final one", () => assert.deepStrictEqual(mixed.labels, ["US PvP"]));

  // mixed rows that only differ from the capture before the change, while the page names no ruleset
  clock = 0; reads = 0;
  const mixedUnlabelled = await strict(() => {
    reads += 1;
    return clock < 1500 ? {rows: MIXED_ROW, labels: [], filterOk: false} : {rows: ROWS_B, labels: ["US PvP"], filterOk: true};
  });
  check("mixed rows without a label wait for the final refresh", () => {
    assert.strictEqual(mixedUnlabelled.verdict, "ok");
    assert.strictEqual(reads, 4, "the wait looked " + reads + " times");
  });

  // rows that changed but were never named: nothing proves which ruleset they belong to, so the capture is skipped
  clock = 0;
  const unlabelled = await strict(() => ({rows: ROWS_B, labels: [], filterOk: true}), {waitMs: 2000});
  check("rows without a scope label are skipped, not filed as PvP", () => assert.strictEqual(unlabelled.verdict, "no-scope"));

  // a page that already showed the requested ruleset still needs its own label
  clock = 0;
  const scopedNoLabel = await strict(() => ({rows: ROWS_A, labels: [], filterOk: true}), {alreadyScoped: true, waitMs: 2000});
  check("an already selected ruleset still needs the page's label", () => assert.strictEqual(scopedNoLabel.verdict, "no-scope"));
  clock = 0;
  const scopedLabel = await strict(() => ({rows: ROWS_A, labels: ["US PvP"], filterOk: true}), {alreadyScoped: true, waitMs: 2000});
  check("a page already showing and naming the ruleset is accepted without a refresh", () =>
    assert.strictEqual(scopedLabel.verdict, "ok"));

  // the label arrives, the rows never change and the scope was not already there: no proof of the switch
  clock = 0;
  const stale = await strict(() => ({rows: ROWS_A, labels: ["US PvP"], filterOk: true}), {waitMs: 2000});
  check("a label without a new render is not proof of the switch", () => assert.strictEqual(stale.verdict, "timeout"));

  // another realm type still on in the filter: not final, even when the rows and the label already look right
  clock = 0; reads = 0;
  const settling = await strict(() => {
    reads += 1;
    return clock < 1000 ? {rows: ROWS_B, labels: ["US PvP"], filterOk: false} : {rows: ROWS_B, labels: ["US PvP"], filterOk: true};
  });
  check("a filter that still holds another realm type is not final", () => {
    assert.strictEqual(settling.verdict, "ok");
    assert.strictEqual(reads, 3, "the wait looked " + reads + " times");
  });

  // the previous ruleset's label lingers for a moment while the selection settles
  clock = 0; reads = 0;
  const relabelled = await strict(() => {
    reads += 1;
    return clock < 1000 ? {rows: MIXED_ROW, labels: ["EU PvP"], filterOk: false} : {rows: ROWS_B, labels: ["US PvP"], filterOk: true};
  });
  check("a stale label during the switch is waited out", () => {
    assert.strictEqual(relabelled.verdict, "ok");
    assert.strictEqual(reads, 3, "the wait looked " + reads + " times");
  });

  // a page that keeps naming another ruleset is refused at the deadline
  clock = 0;
  const stuck = await strict(() => ({rows: MIXED_ROW, labels: ["EU PvP"], filterOk: false}), {waitMs: 2000});
  check("a page that keeps naming another ruleset is refused", () =>
    assert.strictEqual(stuck.verdict, "mismatch"));
  check("the refusal names the ruleset the page shows", () => assert.deepStrictEqual(stuck.labels, ["EU PvP"]));

  console.log("scope_check: " + checks + " checks, " + failures.length + " failed");
  if (failures.length) process.exitCode = 1;
})();

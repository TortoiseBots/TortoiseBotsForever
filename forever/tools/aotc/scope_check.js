"use strict";
// Run under node by forever/tools/test_aotc_scope.py: the scraper's scope rules, without a browser or a DOM.
// A PvP capture is only posted when the result rows themselves proved they were rendered for exactly the requested
// ruleset: they changed after the selection, or the page names that ruleset and already showed exactly it, or the
// level group/population was already selected (the page's own render) and the page names no other ruleset. A label
// that names another ruleset stops the capture; no refresh, no label, or a control that redraws alone is not proof.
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

  console.log("scope_check: " + checks + " checks, " + failures.length + " failed");
  if (failures.length) process.exitCode = 1;
})();

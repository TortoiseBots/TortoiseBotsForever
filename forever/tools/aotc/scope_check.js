"use strict";
// Run under node by forever/tools/test_aotc_scope.py: the scraper's scope rules, without a browser or a DOM.
// A PvP capture is a talents page loaded at the ruleset's own URL (a path suffix, no query parameter). It is only
// posted when both the page title and the visible value of the "Region and ruleset" dropdown name exactly that
// ruleset; a page that names none, another ruleset, or two is refused. Normal and Roleplay realms are refused
// before any page is opened, and only the four PvP labels produce a file name or a URL suffix.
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

// --- the PvP page is a talents URL with the ruleset as a path suffix --------------------------------------
check("the US PvP retribution page is the URL the site serves", () => assert.strictEqual(
  S.talentsPvpPath("paladin", "retribution", "US PvP"), "/forever/talents/paladin/retribution/us/pvp"));
check("every ruleset maps to its region path", () => assert.deepStrictEqual(
  S.PVP_RULESETS.map(r => S.talentsPvpPath("mage", "fire", r)),
  ["/forever/talents/mage/fire/us/pvp", "/forever/talents/mage/fire/eu/pvp",
   "/forever/talents/mage/fire/kr/pvp", "/forever/talents/mage/fire/tw/pvp"]));
check("a ruleset label in lower case builds the same URL", () => assert.strictEqual(
  S.talentsPvpPath("mage", "fire", "tw pvp"), "/forever/talents/mage/fire/tw/pvp"));
check("a Normal or Roleplay realm has no PvP URL", () => assert.deepStrictEqual(
  ["US Normal", "EU Roleplay", "", null].map(r => S.talentsPvpPath("mage", "fire", r)), [null, null, null, null]));

// --- what the page itself must say ------------------------------------------------------------------------
const names = text => S.namedRulesets(text);
check("a title names the ruleset it was loaded for", () => assert.deepStrictEqual(
  names("WoW Forever Retribution Paladin Talents on US PvP"), ["US PvP"]));
check("a title that mentions two realm types names both", () => assert.deepStrictEqual(
  names("Talents on US PvP and EU PvP"), ["US PvP", "EU PvP"]));
check("a Normal realm is named as such, not as PvP", () => assert.deepStrictEqual(names("Talents on US Normal"), ["US Normal"]));
check("text without a realm type names nothing", () => assert.deepStrictEqual(
  ["", "Region and ruleset", "WoW Forever Retribution Paladin Talents"].map(names), [[], [], []]));
check("hyphenated labels are recognised", () => assert.deepStrictEqual(names("Showing US-PvP data"), ["US PvP"]));

const scope = (title, filter, want = "US PvP") => S.pageScope({want, title, filter});
check("the page and dropdown naming the ruleset is accepted", () => {
  const got = scope("WoW Forever Retribution Paladin Talents on US PvP", "US PvP");
  assert.strictEqual(got.ok, true);
  assert.strictEqual(got.ruleset, "US PvP");
});
check("the dropdown's label may carry the control's caption", () => assert.strictEqual(
  scope("WoW Forever Retribution Paladin Talents on US PvP", "Region and ruleset: US PvP").ok, true));
check("a title naming another ruleset is refused", () => {
  const got = scope("WoW Forever Retribution Paladin Talents on EU PvP", "US PvP");
  assert.strictEqual(got.ok, false);
  assert.ok(/page title names EU PvP/.test(got.why), got.why);
});
check("a dropdown showing another ruleset is refused", () => {
  const got = scope("WoW Forever Retribution Paladin Talents on US PvP", "EU PvP");
  assert.strictEqual(got.ok, false);
  assert.ok(/ruleset dropdown names EU PvP/.test(got.why), got.why);
});
check("a page title that names no ruleset is refused", () => {
  const got = scope("WoW Forever Retribution Paladin Talents", "US PvP");
  assert.strictEqual(got.ok, false);
  assert.ok(/page title names no ruleset/.test(got.why), got.why);
});
check("a missing dropdown is refused even when the title matches", () => {
  const got = scope("WoW Forever Retribution Paladin Talents on US PvP", "");
  assert.strictEqual(got.ok, false);
  assert.ok(/ruleset dropdown names no ruleset/.test(got.why), got.why);
});
check("a title naming two rulesets is refused", () => assert.strictEqual(
  scope("Talents on US PvP and EU PvP", "US PvP").ok, false));
check("a dropdown naming two rulesets is refused", () => assert.strictEqual(
  scope("Talents on US PvP", "US PvP / EU PvP").ok, false));
check("a Normal realm never matches a PvP request", () => assert.strictEqual(
  scope("Talents on US Normal", "US Normal").ok, false));
check("a PvP request for a Normal ruleset is refused outright", () => {
  const got = scope("Talents on US Normal", "US Normal", "US Normal");
  assert.strictEqual(got.ok, false);
  assert.ok(/is not a PvP ruleset/.test(got.why), got.why);
});
check("the title is compared without case", () => assert.strictEqual(
  scope("woW forever talents on us pvp", "us pvp").ok, true));

// --- the PvP pass collects talents only ------------------------------------------------------------------
check("the PvP pass has no gear or enchant kind", () => assert.deepStrictEqual(S.PVP_KINDS, ["talents"]));
check("gear and enchants are still known site page kinds", () => assert.ok(
  S.PAGE_KINDS.includes("gear") && S.PAGE_KINDS.includes("enchants")));

// --- the PvP Build page: one per spec, title must name class and spec -------------------------------------
check("the build page is the spec's /pvp URL", () => assert.deepStrictEqual(
  [S.pvpBuildPath("hunter", "beast-mastery"), S.pvpBuildPath("paladin", "retribution")],
  ["/forever/hunter/beast-mastery/pvp", "/forever/paladin/retribution/pvp"]));
check("a title naming the class and spec is accepted", () => assert.strictEqual(
  S.buildTitleOk("WoW Forever Retribution Paladin PvP Build", "paladin", "retribution").ok, true));
check("the title check is case- and hyphen-insensitive", () => assert.strictEqual(
  S.buildTitleOk("wow forever beast mastery hunter pvp build", "hunter", "beast-mastery").ok, true));
check("a title naming another spec is refused", () => {
  const got = S.buildTitleOk("WoW Forever Holy Paladin PvP Build", "paladin", "retribution");
  assert.strictEqual(got.ok, false);
  assert.ok(/names no retribution/.test(got.why), got.why);
});
check("a title naming another class is refused", () => {
  const got = S.buildTitleOk("WoW Forever Retribution Paladin PvP Build", "warrior", "arms");
  assert.strictEqual(got.ok, false);
  assert.ok(/names no warrior/.test(got.why), got.why);
});
check("the gear line from the page parses into slot, item, pct, count and total", () => assert.deepStrictEqual(
  S.gearRow("Head: Premier Scaled Headguard: 26%, 25 of 98 characters"),
  ["Head", "Premier Scaled Headguard", 26, 25, 98]));
check("a rare gear sample keeps its below-0.1% floor", () => assert.deepStrictEqual(
  S.gearRow("Hands: Test Gauntlets: <0.1%, 1 of 2,000 characters"),
  ["Hands", "Test Gauntlets", 0.05, 1, 2000]));
check("a heading or unrelated line is not a gear row", () => assert.deepStrictEqual(
  [S.gearRow("Head"), S.gearRow("Stat priority: Healing"), S.gearRow("")], [null, null, null]));
check("a point split line parses", () => assert.deepStrictEqual(
  S.splitRow("31/20/0: 62.5%, 125 of 200 characters"), ["31/20/0", 62.5, 125, 200]));
check("a point split without a total still parses", () => assert.deepStrictEqual(
  S.splitRow("12/8/31: 4.1%, 4 characters"), ["12/8/31", 4.1, 4, null]));
check("a line without a split is not a split row", () => assert.strictEqual(S.splitRow("Most common"), null));

console.log("scope_check: " + checks + " checks, " + failures.length + " failed");
if (failures.length) process.exitCode = 1;

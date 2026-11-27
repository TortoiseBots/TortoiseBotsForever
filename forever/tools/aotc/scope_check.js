"use strict";
// Run under node by forever/tools/test_aotc_scope.py: the scraper's scope rules, without a browser (the dropdown
// rule is checked against a tiny fake DOM).
// A PvP capture is a talents page loaded at the ruleset's own URL (a path suffix, no query parameter). It is only
// posted when both the page title and the value of the visible control whose accessible name is exactly "Region and
// ruleset" name exactly that ruleset; a hidden copy, a control that only shows a ruleset, or any other control
// cannot stand in, and a page that names none, another ruleset, or two is refused. Normal and Roleplay realms are
// refused before any page is opened, and only the four PvP labels produce a file name or a URL suffix. A PvP Build
// page is accepted only when its title says it is that class and spec's PvP Build page and the page yields both its
// talent point splits and its gear, so an ordinary spec page or a section a parser missed is refused.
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

// --- the ruleset guard reads only the visible "Region and ruleset" control --------------------------------
// A tiny fake DOM: the guard needs querySelectorAll, labels, closest, computed style and client rects only.
function matches(node, selector) {
  return String(selector).split(",").some(part => {
    const m = part.trim().match(/^([a-z0-9]+)?((?:\[[^\]]+\])*)(:checked)?$/i);
    if (!m) throw new Error("fake DOM selector not supported: " + part);
    if (m[1] && node.tagName !== m[1].toUpperCase()) return false;
    if (m[3] && !(node.tagName === "INPUT" && node.checked)) return false;
    for (const a of m[2].matchAll(/\[([a-z-]+)(?:="([^"]*)")?\]/gi)) {
      if (!(a[1] in node.attrs)) return false;
      if (a[2] !== undefined && node.attrs[a[1]] !== a[2]) return false;
    }
    return true;
  });
}
function descendants(root) {
  return root.children.flatMap(c => [c].concat(descendants(c)));
}
function onScreen(node) {
  for (let x = node; x; x = x.parent) {
    if ("hidden" in x.attrs || x.attrs["aria-hidden"] === "true") return false;
    const s = x.style || {};
    if (s.display === "none" || s.visibility === "hidden" || s.visibility === "collapse") return false;
  }
  return true;
}
function el(tag, o = {}) {
  const node = {
    tagName: tag.toUpperCase(), attrs: o.attrs || {}, ownText: o.text || "", style: o.style || {},
    checked: !!o.checked, selected: !!o.selected, children: [], labels: [], parent: null,
    getAttribute: name => (name in node.attrs ? node.attrs[name] : null),
    matches: selector => matches(node, selector),
    closest(selector) {
      for (let x = node; x; x = x.parent) if (matches(x, selector)) return x;
      return null;
    },
    querySelectorAll: selector => descendants(node).filter(x => matches(x, selector)),
    querySelector(selector) {
      return node.querySelectorAll(selector)[0] || null;
    },
    getClientRects: () => (onScreen(node) ? [{}] : []),
    appendChild(child) {
      child.parent = node;
      node.children.push(child);
      return child;
    },
  };
  Object.defineProperty(node, "textContent", {get: () =>
    [node.ownText].concat(node.children.map(c => c.textContent)).join(" ").replace(/\s+/g, " ").trim()});
  if (tag.toLowerCase() === "select")
    Object.defineProperty(node, "selectedOptions", {get: () => node.children.filter(c => c.selected)});
  return node;
}
function page(...kids) {
  const body = el("main");
  for (const k of kids) body.appendChild(k);
  body.defaultView = {getComputedStyle: n => n.style || {}};
  const doc = {
    defaultView: body.defaultView, getElementById: () => null,
    querySelectorAll: selector => descendants(body).filter(n => matches(n, selector)),
  };
  const adopt = n => {
    n.ownerDocument = doc;
    n.children.forEach(adopt);
  };
  adopt(body);
  return doc;
}
const value = doc => S.visibleFilterText(doc);
const ruleset = (doc, want = "US PvP", title = "Talents on US PvP") => S.pageScope({want, title, filter: value(doc)});
check("the visible Region and ruleset control supplies the value", () => assert.strictEqual(
  value(page(el("button", {attrs: {"aria-label": "Region and ruleset"}, text: "US PvP"}))), "Region and ruleset US PvP"));
check("a hidden copy of the control cannot supply the value", () => assert.strictEqual(
  value(page(el("button", {attrs: {"aria-label": "Region and ruleset"}, text: "US PvP", style: {display: "none"}}),
    el("button", {attrs: {"aria-label": "US PvP"}}))), ""));
check("a visible unrelated select cannot outvote the real dropdown", () => {
  const stray = el("select");
  stray.appendChild(el("option", {text: "US PvP", selected: true}));
  const real = el("button", {attrs: {"aria-label": "Region and ruleset"}});
  real.appendChild(el("span", {attrs: {"aria-pressed": "true", "aria-label": "EU PvP"}}));
  const doc = page(stray, real);
  assert.strictEqual(value(doc), "EU PvP");
  assert.strictEqual(S.pageScope({want: "US PvP", title: "Talents on US PvP", filter: value(doc)}).ok, false);
});
check("a hidden select with another ruleset cannot satisfy the guard", () => {
  const hidden = el("select", {style: {display: "none"}});
  hidden.appendChild(el("option", {text: "US PvP", selected: true}));
  const real = el("button", {attrs: {"aria-label": "Region and ruleset"}});
  real.appendChild(el("span", {attrs: {"aria-checked": "true", "aria-label": "US Normal"}}));
  const filter = value(page(hidden, real));
  assert.strictEqual(filter, "US Normal");
  assert.strictEqual(S.pageScope({want: "US PvP", title: "Talents on US PvP", filter}).ok, false);
});
check("a native select is read through its own label", () => {
  const sel = el("select", {attrs: {"aria-label": "Region and ruleset"}});
  sel.appendChild(el("option", {text: "EU Normal"}));
  sel.appendChild(el("option", {text: "US PvP", selected: true}));
  assert.strictEqual(value(page(sel)), "US PvP");
});
check("a select inside the Region and ruleset label is read", () => {
  const wrap = el("label", {text: "Region and ruleset"});
  const sel = el("select");
  sel.appendChild(el("option", {text: "US PvP", selected: true}));
  wrap.appendChild(sel);
  assert.strictEqual(value(page(wrap)), "US PvP");
});
check("a pressed option inside the dropdown is its value", () => {
  const trig = el("button", {attrs: {"aria-label": "Region and ruleset"}});
  trig.appendChild(el("span", {attrs: {"aria-pressed": "true", "aria-label": "US PvP"}}));
  assert.strictEqual(value(page(trig)), "US PvP");
});
check("two visible dropdowns naming different rulesets are refused as ambiguous", () => {
  const us = el("button", {attrs: {"aria-label": "Region and ruleset"}});
  us.appendChild(el("span", {attrs: {"aria-pressed": "true", "aria-label": "US PvP"}}));
  const eu = el("button", {attrs: {"aria-label": "Region and ruleset"}});
  eu.appendChild(el("span", {attrs: {"aria-pressed": "true", "aria-label": "EU PvP"}}));
  assert.strictEqual(value(page(us, eu)), "");
});
// A control that only shows a ruleset says nothing about which control the page has: it must not stand in for the
// real select, even when the title agrees with it. This is the case that used to slip through.
check("a visible control that only shows a ruleset is not read", () =>
  assert.strictEqual(value(page(el("button", {attrs: {"aria-label": "US PvP"}}))), ""));
check("a correct title with an unrelated visible US PvP control is refused", () =>
  assert.strictEqual(ruleset(page(el("button", {attrs: {"aria-label": "US PvP"}}))).ok, false));
check("a control whose name carries the value is not the Region and ruleset control", () =>
  assert.strictEqual(value(page(el("button", {attrs: {"aria-label": "Region and ruleset: US PvP"}}))), ""));
check("the name is matched as a whole and without case", () => assert.deepStrictEqual(
  ["Region and ruleset", "region and ruleset", "Region and Ruleset"].map(n =>
    value(page(el("button", {attrs: {"aria-label": n}, text: "US PvP"})))),
  ["Region and ruleset US PvP", "region and ruleset US PvP", "Region and Ruleset US PvP"]));
check("a name with extra words is refused", () =>
  assert.strictEqual(value(page(el("button", {attrs: {"aria-label": "Region and ruleset menu"}, text: "US PvP"}))), ""));
check("two closed controls showing different rulesets are refused", () => assert.strictEqual(
  value(page(el("button", {attrs: {"aria-label": "US PvP"}}), el("button", {attrs: {"aria-label": "EU PvP"}}))), ""));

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
check("an ordinary spec page is refused as a build page", () => {
  const got = S.buildTitleOk("WoW Forever Retribution Paladin", "paladin", "retribution");
  assert.strictEqual(got.ok, false);
  assert.ok(/not a PvP Build page/.test(got.why), got.why);
});
check("a talents page is refused as a build page", () => assert.strictEqual(
  S.buildTitleOk("WoW Forever Retribution Paladin Talents on US PvP", "paladin", "retribution").ok, false));
check("a PvP Build page title without the spec is refused", () => assert.strictEqual(
  S.buildTitleOk("WoW Forever Paladin PvP Build", "paladin", "retribution").ok, false));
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
check("a split button's trailing sentence does not hide the row", () => assert.deepStrictEqual(
  S.splitRow("12/8/31: 67%, 67 characters. Showing its most common build"), ["12/8/31", 67, 67, null]));
check("a split whose count names the spec and total still parses", () => assert.deepStrictEqual(
  S.splitRow("12/8/31: 64.9%, 2,747 of 4,232 Retribution Paladin characters. Show its most common build"),
  ["12/8/31", 64.9, 2747, 4232]));
check("a line without a split is not a split row", () => assert.strictEqual(S.splitRow("Most common"), null));
check("a build capture with splits and gear is accepted", () =>
  assert.deepStrictEqual(S.buildDataOk({splits: [["31/20/0", 50, 5, null]], gear: [["Head", "Helm", 1, 1, 2]]}), {ok: true}));
check("a build capture without any talent split is refused", () => {
  const got = S.buildDataOk({splits: [], gear: [["Head", "Helm", 1, 1, 2]]});
  assert.strictEqual(got.ok, false);
  assert.ok(/no talent point splits/.test(got.why), got.why);
});
check("a build capture without gear is refused", () => {
  const got = S.buildDataOk({splits: [["31/20/0", 50, 5, null]], gear: []});
  assert.strictEqual(got.ok, false);
  assert.ok(/no gear/.test(got.why), got.why);
});

console.log("scope_check: " + checks + " checks, " + failures.length + " failed");
if (failures.length) process.exitCode = 1;

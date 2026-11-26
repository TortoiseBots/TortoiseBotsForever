// Paste into the DevTools console of any https://www.aotc.gg/forever/... page (a real browser: the site's
// bot check blocks plain HTTP clients, and this script must not be used to get around it).
// It opens each spec page in a hidden same-origin frame, reads it and POSTs one JSON file per page to
// forever/tools/aotc/recv.py on 127.0.0.1:8799, which keeps every receiver session in its own run folder. Keep the
// tab in front: Chrome slows background tabs.
// Default pass, about an hour in all: classes, census, stats and Legacy Points pages, then talents (27 specs x 7 level
// groups), stat priority, gear and enchants.
// PvP pass: set `window.__aotcPvpOnly = 1` before pasting (or call `window.__aotcPvp({...})` in the same tab) and it
// reads the same talent, gear and enchant pages with one PvP option of the "Region and ruleset" filter selected at a
// time, posting each result with a `ruleset` field. The other selected options are switched off before the requested
// one is selected, and a capture is posted only when the page's own results label names the requested ruleset and
// the results are fresh (or the page already showed exactly it); the filter must still hold that ruleset alone. A
// page without that evidence is skipped and logged, never filed as PvP. Steps: forever/data/aotc/README.md.
(() => {
const SPECS = {paladin:['retribution','protection','holy'], druid:['feral','restoration','balance'], warrior:['protection','fury','arms'],
  shaman:['enhancement','restoration','elemental'], hunter:['beast-mastery','marksmanship','survival'], priest:['shadow','holy','discipline'],
  rogue:['combat','subtlety','assassination'], mage:['frost','arcane','fire'], warlock:['affliction','demonology','destruction']};
const PVP_RULESETS = ['US PvP', 'EU PvP', 'KR PvP', 'TW PvP'];
const PAGE_KINDS = ['talents', 'gear', 'enchants'];
const TALENT_COLS = 'name,spell,row,col,pct,chars,eligible,usualRank,maxRank';
const POLL_MS = 500, SCOPE_WAIT_MS = 10000;
const sleep = ms => new Promise(r => setTimeout(r, ms));
const post = (n, o) => fetch('http://127.0.0.1:8799/' + n, {method: 'POST', body: JSON.stringify(o)});
const slug = s => s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
const log = m => { if (typeof window !== 'undefined' && window.__aotcLog) window.__aotcLog.push(m); };
async function frame(path) {
  const f = document.createElement('iframe');
  f.style.cssText = 'width:1200px;height:900px;position:fixed;left:-3000px;top:0';
  document.body.appendChild(f);
  await new Promise(r => { f.onload = r; f.src = path; });
  await sleep(3000);
  return f;
}
// Talent grid: 4 columns, empty cells kept, so the cell index gives row and column.
function grabTalents(doc) {
  const grids = [...doc.querySelectorAll('div.grid.grid-cols-4')].filter(g => g.querySelector('a[data-wowhead]'));
  const avgs = [...doc.querySelectorAll('[aria-label^="Average "]')].map(e => e.getAttribute('aria-label'));
  const trees = grids.map((g, ti) => {
    const tal = [];
    [...g.children].forEach((c, i) => {
      const a = c.querySelector('a[data-wowhead]'); if (!a) return;
      const l = a.getAttribute('aria-label');
      const m = l.match(/^(.*?): ([\d.]+)%: ([\d,]+) of ([\d,]+) characters with enough points(?:, usual rank (\d+) of (\d+))?/);
      const sp = (a.getAttribute('href') || '').match(/spell[=\/](\d+)/);
      const mx = c.textContent.match(/(\d+)\/(\d+)/);
      // rare labels ("<0.1%", "no character ...") stay raw in the name; convert.py parses them
      tal.push([m ? m[1] : l, sp ? +sp[1] : 0, Math.floor(i / 4), i % 4, m ? +m[2] : null, m ? +m[3].replace(/,/g, '') : null,
        m ? +m[4].replace(/,/g, '') : null, m && m[5] ? +m[5] : 0, m && m[6] ? +m[6] : (mx ? +mx[2] : null)]);
    });
    return {avg: avgs[ti] || null, t: tal};
  });
  const splits = [...doc.querySelectorAll('button')].map(b => (b.getAttribute('aria-label') || b.textContent).trim())
    .map(t => t.match(/^(\d+\/\d+\/\d+): ([\d.]+)%, ([\d,]+) of/)).filter(Boolean).map(m => [m[1], +m[2], +m[3].replace(/,/g, '')]);
  return {trees, splits};
}
// One talent dump: every level group of the page as it stands (already filtered to a ruleset when given). With a
// ruleset each level group must be shown for that ruleset before it is read; an unverified group drops the page.
async function talentData(f, path, cls, spec, ruleset, guard) {
  const doc = f.contentDocument;
  const out = {url: path, cls, spec, cols: TALENT_COLS, brackets: {}};
  if (ruleset) out.ruleset = ruleset;
  for (const b of [...doc.querySelectorAll('[role=group][aria-label="Talent level"] button')]) {
    const group = b.textContent.trim();
    if (ruleset) {
      const seen = await readAfterActivate(doc, b, guard, ruleset);
      if (seen.verdict !== 'ok') throw new Error('level group "' + group + '" not shown for ' + ruleset + ' (' + refusal(seen) + ')');
    } else {
      b.click(); await sleep(2000);
    }
    out.brackets[group] = grabTalents(doc);
  }
  f.remove();
  return out;
}
// The "Region and ruleset" filter. The site draws it as a popover of toggles on some views and as an inline list
// on others, so its options are found by their label text ("US PvP", "EU Normal", ...), not by markup.
const OPTION_RE = /^(?:region and ruleset\s*:?\s*)?(?:([A-Z]{2})\s*[-\u2013\u00b7]?\s*(PvP|Normal|Roleplay)|(PvP|Normal|Roleplay)\s*\(?([A-Z]{2})\)?)(?:\s*\(\d[\d,.% ]*\))?$/i;
const MENTION_RE = /(US|EU|KR|TW)\s*[-\u2013\u00b7]?\s*(PvP|Normal|Roleplay)/gi;
const ROW_RE = /^.*: (<?[\d.]+)%, ([\d,]+) of ([\d,]+) characters$/;
const OPTION_SEL = 'button,[role=option],[role=menuitem],[role=menuitemcheckbox],[role=menuitemradio],[role=radio],[role=checkbox],[aria-checked],[aria-pressed],label,input[type=checkbox],input[type=radio]';
const TRIGGER_SEL = 'button,[role=combobox],[role=button],summary,[aria-haspopup]';
const title = s => s.charAt(0).toUpperCase() + s.slice(1).toLowerCase();
function optionLabelOf(m) {
  const rule = title(m[2] || m[3]);
  return (m[1] || m[4]).toUpperCase() + ' ' + (rule === 'Pvp' ? 'PvP' : rule);
}
function rulesetOptions(doc) {
  const found = [];
  for (const el of doc.querySelectorAll(OPTION_SEL)) {
    const text = (el.getAttribute('aria-label') || el.textContent || '').trim().replace(/\s+/g, ' ');
    const m = text.match(OPTION_RE); if (!m) continue;
    // a <label> wraps its input and is the control that receives the click; keep one entry per control
    const w = el.closest('label') || el;
    const label = optionLabelOf(m);
    if (!found.some(o => o.w === w)) found.push({w, label});
  }
  return found;
}
function filterTrigger(doc) {
  const hits = [...doc.querySelectorAll(TRIGGER_SEL)].filter(e => /region and ruleset/i.test(
    (e.getAttribute('aria-label') || '') + ' ' + (e.textContent || '')));
  // the innermost trigger: a wrapper's text contains the phrase too
  return hits.sort((a, b) => (a.textContent || '').length - (b.textContent || '').length)[0] || null;
}
async function openRulesets(doc) {
  let opts = rulesetOptions(doc);
  for (let i = 0; i < 3 && !opts.length; i++) {
    const t = filterTrigger(doc); if (!t) break;
    t.click(); await sleep(1200); opts = rulesetOptions(doc);
  }
  return opts;
}
// true/false when the control states it, null when it does not (then no capture is accepted on that alone).
function optionState(w) {
  const own = w.matches('input') ? [w] : [...w.querySelectorAll('input[type=checkbox],input[type=radio]')];
  if (own.length === 1) return own[0].checked;
  for (const a of ['aria-checked', 'aria-pressed', 'aria-selected']) {
    const v = w.getAttribute(a);
    if (v === 'true') return true;
    if (v === 'false') return false;
  }
  const ds = w.getAttribute('data-state');
  if (ds) return /^(checked|on|active|selected)$/.test(ds) ? true : /^(unchecked|off|inactive)$/.test(ds) ? false : null;
  return null;
}
const radioLike = w => w.matches('input[type=radio],[role=radio],[role=menuitemradio]') ||
  !!w.querySelector('input[type=radio],[role=radio],[role=menuitemradio]');
// Only the four PvP rulesets are valid scopes; a Normal or Roleplay realm is refused, never filed as PvP.
function canonRuleset(s) {
  if (s == null) return null;
  const m = String(s).trim().replace(/\s+/g, ' ').match(/^(US|EU|KR|TW)\s*[-\u2013\u00b7]?\s*(PvP|Normal|Roleplay)$/i);
  if (!m || m[2].toLowerCase() !== 'pvp') return null;
  return m[1].toUpperCase() + ' PvP';
}
function canonRulesets(asked) {
  const out = [];
  for (const r of asked) {
    const c = canonRuleset(r);
    if (!c) return {error: String(r)};
    if (!out.includes(c)) out.push(c);
  }
  return {rulesets: out};
}
// The result rows themselves (percentages and counts), never the filter controls: the talent grid labels, else the
// gear and enchant list rows. This is what a refresh is judged by.
function resultRows(doc, guard) {
  const root = doc.querySelector('article') || doc.body;
  if (!root) return [];
  const widgets = (guard && guard.widgets) || [];
  // a control or anything that carries one (a popover wrapper) is not a result row
  const inFilter = el => widgets.some(w => w === el || w.contains(el) || el.contains(w));
  const grid = [...root.querySelectorAll('a[data-wowhead][aria-label]')]
    .filter(a => !inFilter(a)).map(a => (a.getAttribute('aria-label') || '').trim()).filter(t => t.includes('%'));
  if (grid.length) return grid;
  return [...root.querySelectorAll('span.sr-only')].filter(s => !inFilter(s))
    .map(s => s.textContent.trim()).filter(t => ROW_RE.test(t));
}
// A ruleset name the page shows for its results (a chip or heading in the results area), with the filter's own
// controls left out. Empty means the page shows no scope label, so only a result refresh can vouch for the scope.
function scopeLabels(doc, guard) {
  const root = doc.querySelector('article') || doc.body;
  if (!root) return [];
  const g = guard || {};
  const trig = g.trigger || filterTrigger(doc);
  const widgets = g.widgets || [];
  const inFilter = el => widgets.some(w => w === el || w.contains(el) || el.contains(w)) ||
    (trig && (trig === el || trig.contains(el))) || !!el.closest('[role=menu],[role=listbox],[role=dialog]');
  const out = new Set();
  for (const el of root.querySelectorAll('*')) {
    if (inFilter(el)) continue;
    const raw = (el.getAttribute && el.getAttribute('aria-label')) || el.textContent || '';
    const text = raw.trim();
    if (!text || text.length > 32) continue;
    for (const m of text.matchAll(MENTION_RE)) out.add(optionLabelOf(m));
  }
  return [...out];
}
// The one decision a capture makes:
//   mismatch - the page names a different ruleset, or more than one;
//   wait     - nothing proves the rows were rendered for `want` yet;
//   ok       - the rows are non-empty and either changed after the selection, or the page was already showing
//              exactly that scope before anything was touched and names it, or the control this read is for was
//              already selected (its rows are the page's own render) and the page names no other scope.
// `requireLabel` (a ruleset selection) adds the page's own label for `want` as proof: rows that merely differ can
// be a half-applied or stale selection, so without the label nothing is accepted. `filterOk` is the filter state
// at the same look; a second realm type still on means the selection is not final.
function scopeVerdict(o) {
  const want = String(o.want).toLowerCase();
  const labels = (o.labels || []).map(l => String(l).toLowerCase());
  if (labels.length && !(labels.length === 1 && labels[0] === want)) return 'mismatch';
  if (o.filterOk === false) return 'wait';
  if (!o.rowsNow || !o.rowsNow.length) return 'wait';
  if (o.requireLabel) {
    if (!labels.length) return 'wait';
    const before = o.rowsBefore || [];
    return before.join('\n') !== o.rowsNow.join('\n') || o.alreadyScoped === true ? 'ok' : 'wait';
  }
  const before = o.rowsBefore || [];
  if (before.join('\n') !== o.rowsNow.join('\n')) return 'ok';
  if (o.controlActive === true) return 'ok';
  return labels.length === 1 && o.alreadyScoped === true ? 'ok' : 'wait';
}
// The filter must still hold `want` alone. When its options are no longer in the page (the popover is closed and
// unmounted) there is nothing to read, and the label or refresh check carries the capture.
function filterStateOk(doc, want) {
  const opts = rulesetOptions(doc);
  if (!opts.length) return true;
  const target = opts.find(o => o.label.toLowerCase() === want.toLowerCase());
  if (!target || optionState(target.w) !== true) return false;
  return !opts.some(o => o.label.toLowerCase() !== want.toLowerCase() && optionState(o.w) === true);
}
// Polls until the result rows prove the requested scope, the page names another scope, or the wait runs out.
// `retryMismatch` waits a label for another ruleset out while a selection settles; at the deadline it is reported.
// `requireLabel` turns "rows, but no label ever named `want`" into `no-scope`, so the caller skips the capture.
async function awaitScopedResults(read, want, o = {}) {
  const pollMs = o.pollMs || POLL_MS;
  const waitMs = o.waitMs === undefined ? SCOPE_WAIT_MS : o.waitMs;
  const wait = o.sleep || sleep;
  let labels = [], filterOk;
  for (let waited = 0; ; waited += pollMs) {
    const state = read();
    labels = state.labels || [];
    filterOk = state.filterOk;
    const verdict = scopeVerdict({rowsBefore: o.rowsBefore, rowsNow: state.rows, labels, want,
      alreadyScoped: o.alreadyScoped, controlActive: o.controlActive, filterOk, requireLabel: o.requireLabel});
    if (verdict === 'ok' || (verdict === 'mismatch' && !o.retryMismatch)) return {verdict, labels, filterOk};
    if (waited >= waitMs) {
      if (verdict === 'mismatch') return {verdict, labels, filterOk};
      return {verdict: o.requireLabel && !labels.length ? 'no-scope' : 'timeout', labels, filterOk};
    }
    await wait(pollMs);
  }
}
// Which option to click next, or null when the selection is final: with a checkbox list every other selected
// option is switched off before the wanted one comes on, so the page can never render the wanted ruleset together
// with another (that render would otherwise be a candidate for the final result). A radio group deselects the rest
// itself, so it takes one click on the wanted option.
function nextClick(o) {
  const want = String(o.want).toLowerCase();
  const on = (o.options || []).filter(x => x.on === true);
  if (o.radio) return on.some(x => x.label.toLowerCase() === want) ? null : o.want;
  const other = on.find(x => x.label.toLowerCase() !== want);
  if (other) return other.label;
  return on.some(x => x.label.toLowerCase() === want) ? null : o.want;
}
// Selects `want` alone and does not return until the results are shown for it. Returns {ok:true, guard} or
// {ok:false, noFilter}; every refusal is logged with what the page offered or currently shows.
async function applyRuleset(doc, want) {
  const where = doc.location.pathname;
  if (!canonRuleset(want)) { log('ERR ' + want + ' is not a PvP ruleset'); return {ok: false}; }
  const opts = await openRulesets(doc);
  if (!opts.length) {
    const noFilter = !filterTrigger(doc);
    log('ERR no "Region and ruleset" filter on ' + where);
    return {ok: false, noFilter};
  }
  const guard = {widgets: opts.map(o => o.w), trigger: filterTrigger(doc)};
  const target = opts.find(o => o.label.toLowerCase() === want.toLowerCase());
  if (!target) { log('ERR filter has no ' + want + ' on ' + where + ' (found: ' + opts.map(o => o.label).join(', ') + ')'); return {ok: false}; }
  if (optionState(target.w) === null) { log('ERR cannot read the filter state on ' + where); return {ok: false}; }
  const alreadyScoped = optionState(target.w) === true &&
    !opts.some(o => o.label.toLowerCase() !== want.toLowerCase() && optionState(o.w) === true);
  const before = resultRows(doc, guard);
  const radio = radioLike(target.w);
  // the option list is read again before each click, because the page may redraw the controls
  for (let n = 0; n < 20; n++) {
    const now = (await openRulesets(doc)).map(o => ({label: o.label, on: optionState(o.w), w: o.w}));
    const step = nextClick({want, radio, options: now});
    if (!step) break;
    const hit = now.find(o => o.label.toLowerCase() === step.toLowerCase());
    if (!hit) break;
    hit.w.click();
    await sleep(step.toLowerCase() === want.toLowerCase() ? 1000 : 600);
  }
  if (!filterStateOk(doc, want)) { log('ERR could not switch every other realm type off on ' + where); return {ok: false}; }
  doc.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape', bubbles: true}));
  const seen = await awaitScopedResults(
    () => ({rows: resultRows(doc, guard), labels: scopeLabels(doc, guard), filterOk: filterStateOk(doc, want)}), want,
    {rowsBefore: before, alreadyScoped, requireLabel: true, retryMismatch: true});
  if (seen.verdict !== 'ok') {
    log('ERR cannot verify the results are for ' + want + ' on ' + where + ' (' + refusal(seen) + ')');
    return {ok: false};
  }
  return {ok: true, guard};
}
// What a refused capture says: the scope the page names instead, the unproven render, or the way the wait ended.
function refusal(seen) {
  if (seen.verdict === 'mismatch') return 'the page names ' + seen.labels.join(', ');
  if (seen.verdict === 'no-scope') return 'the page names no ruleset for the results, capture skipped';
  if (seen.verdict !== 'timeout') return seen.verdict;
  if (seen.filterOk === false) return 'the filter still holds another realm type';
  return 'the results did not refresh';
}
// Switches a level group or population and waits for its rows, for a capture already scoped to `want`.
async function readAfterActivate(doc, control, guard, want) {
  const was = optionState(control);
  const before = resultRows(doc, guard);
  if (was !== true) control.click();
  const seen = await awaitScopedResults(
    () => ({rows: resultRows(doc, guard), labels: scopeLabels(doc, guard)}), want,
    {rowsBefore: before, alreadyScoped: was === true, controlActive: was === true});
  if (seen.verdict !== 'ok') return seen;
  if (!filterStateOk(doc, want)) return {verdict: 'scope-lost', labels: seen.labels};
  if (optionState(control) === false) return {verdict: 'control-not-selected', labels: seen.labels};
  return seen;
}
// Gear and enchant lists: rows "<name>: <pct>%, <n> of <N> characters" under one H2 per slot.
function listRows(doc) {
  const re = /^(.*): (<?[\d.]+)%, ([\d,]+) of ([\d,]+) characters$/; const out = []; let slot = '';
  const w = doc.createTreeWalker(doc.querySelector('article'), NodeFilter.SHOW_ELEMENT); let n;
  while ((n = w.nextNode())) {
    if (/^H[23]$/.test(n.tagName)) slot = n.textContent.trim();
    else if (n.tagName === 'SPAN' && n.classList.contains('sr-only')) {
      const m = n.textContent.trim().match(re); if (!m) continue;
      const li = n.closest('li') || n.parentElement; const a = li && li.querySelector('a[data-wowhead]');
      const d = a ? (a.getAttribute('data-wowhead') || '') + ' ' + (a.getAttribute('href') || '') : '';
      const id = (d.match(/(item|ench|spell)[=\/]\d+/) || [''])[0].replace('/', '=');
      out.push([slot, m[1], id, m[2].startsWith('<') ? 0.05 : +m[2], +m[3].replace(/,/g, ''), +m[4].replace(/,/g, '')]);
    }
  }
  return out;
}
// One gear or enchant dump: both populations of the page as it stands, each switched and checked for `ruleset`.
async function listData(f, path, cls, spec, kind, ruleset, guard) {
  const doc = f.contentDocument;
  const out = {url: path, cls, spec, kind, pops: {}};
  if (ruleset) out.ruleset = ruleset;
  for (const b of [...doc.querySelectorAll('button')].filter(b => /^(Best geared|All level 60)/.test(b.textContent.trim()))) {
    const pop = b.textContent.trim().startsWith('Best') ? 'best_geared' : 'all_60';
    if (ruleset) {
      const seen = await readAfterActivate(doc, b, guard, ruleset);
      if (seen.verdict !== 'ok') throw new Error('population "' + b.textContent.trim() + '" not shown for ' + ruleset + ' (' + refusal(seen) + ')');
    } else {
      b.click(); await sleep(2000);
    }
    for (let k = 0; k < 3; k++) {
      const more = [...doc.querySelectorAll('button')].filter(x => /^Show more$/.test(x.textContent.trim()));
      if (!more.length) break; more.forEach(x => x.click()); await sleep(1200);
    }
    out.pops[pop] = listRows(doc);
  }
  f.remove();
  return out;
}
async function talents(cls, spec) {
  const path = '/forever/talents/' + cls + '/' + spec;
  await post('talents_' + cls + '_' + spec, await talentData(await frame(path), path, cls, spec));
}
async function listPage(cls, spec, kind) {
  const path = '/forever/' + cls + '/' + spec + '/' + kind;
  await post(kind + '_' + cls + '_' + spec, await listData(await frame(path), path, cls, spec, kind));
}
async function overview(cls, spec) {
  const f = await frame('/forever/' + cls + '/' + spec);
  const t = f.contentDocument.querySelector('article').innerText;
  const tokens = ((t.split('Stat priority')[1] || '').split('Gear')[0]).split('\n').map(s => s.trim()).filter(Boolean);
  await post('overview_' + cls + '_' + spec, {cls, spec, tokens}); f.remove();
}
// Spec share of each class's level 60s, from the classes page.
async function population() {
  const f = await frame('/forever/classes');
  const lines = f.contentDocument.querySelector('article').innerText.split('\n').map(s => s.trim()).filter(Boolean);
  const rows = [];
  for (let i = 0; i < lines.length; i++) {
    const m = lines[i].match(/^([\d,]+) at 60$/); if (!m) continue;
    const cls = lines[i - 1].toLowerCase();
    for (let k = i + 1; k + 1 < lines.length && /^\d+%$/.test(lines[k + 1]); k += 2)
      rows.push([cls, lines[k].toLowerCase().replace(/ /g, '-'), +lines[k + 1].replace('%', ''), +m[1].replace(/,/g, '')]);
  }
  await post('population', {rows}); f.remove();
}
// Census: the page text plus the level chart (one bar per level 10-60, scaled from the stated level 10 count).
async function census() {
  const f = await frame('/forever/population/live'); const doc = f.contentDocument;
  const text = doc.querySelector('article').innerText;
  const h = [...doc.querySelectorAll('h2,h3')].find(x => /Level distribution/.test(x.textContent));
  let sec = h; for (let i = 0; i < 4 && !sec.querySelector('svg'); i++) sec = sec.parentElement;
  const hs = [...sec.querySelector('svg').querySelectorAll('rect')].map(r => +r.getAttribute('height'));
  const peak = +text.match(/Level 10 \(the peak\): ([\d,]+)/)[1].replace(/,/g, '');
  await post('census', {levels: hs.map((x, i) => [10 + i, Math.round(x * peak / hs[0])]), text}); f.remove();
}
async function textPage(path, name) {
  const f = await frame(path);
  await post(name, {path, text: f.contentDocument.querySelector('article,main').innerText}); f.remove();
}
// PvP mode: the same pages with one "Region and ruleset" PvP option selected. A page whose results cannot be shown
// to belong to that ruleset is logged and skipped; the first page without a filter stops that kind for the pass.
async function talentsPvp(cls, spec, ruleset, skip) {
  const path = '/forever/talents/' + cls + '/' + spec;
  const f = await frame(path);
  const got = await applyRuleset(f.contentDocument, ruleset);
  if (!got.ok) {
    f.remove();
    if (got.noFilter) {
      skip.talents = true;
      log('note: talent pages have no "Region and ruleset" filter; PvP talents not collected');
    }
    throw new Error('ruleset ' + ruleset + ' not applied on ' + path);
  }
  try {
    await post('talents_pvp_' + cls + '_' + spec + '_' + slug(ruleset), await talentData(f, path, cls, spec, ruleset, got.guard));
  } catch (e) { f.remove(); throw e; }
}
async function listPagePvp(cls, spec, kind, ruleset, skip) {
  if (skip[kind]) return;
  const path = '/forever/' + cls + '/' + spec + '/' + kind;
  const f = await frame(path);
  const got = await applyRuleset(f.contentDocument, ruleset);
  if (!got.ok) {
    f.remove();
    if (got.noFilter) {
      skip[kind] = true;
      log('note: ' + kind + ' pages have no "Region and ruleset" filter; PvP ' + kind + ' not collected');
    }
    throw new Error('ruleset ' + ruleset + ' not applied on ' + path);
  }
  try {
    await post(kind + '_pvp_' + cls + '_' + spec + '_' + slug(ruleset), await listData(f, path, cls, spec, kind, ruleset, got.guard));
  } catch (e) { f.remove(); throw e; }
}
async function pvpPass(o = {}) {
  const asked = Array.isArray(o.rulesets) && o.rulesets.length ? o.rulesets : PVP_RULESETS;
  const valid = canonRulesets(asked);
  if (valid.error) {
    log('ERR "' + valid.error + '" is not a PvP ruleset; accepted: ' + PVP_RULESETS.join(', ') + '; PvP pass not run');
    return;
  }
  const kinds = o.kinds || PAGE_KINDS;
  const badKind = kinds.find(k => !PAGE_KINDS.includes(k));
  if (badKind) { log('ERR unknown page kind "' + badKind + '" (accepted: ' + PAGE_KINDS.join(', ') + '); PvP pass not run'); return; }
  const classes = o.classes || Object.keys(SPECS);
  const specs = o.specs || null;
  const pairs = [];
  for (const c of classes) for (const s of SPECS[c] || []) if (!specs || specs.includes(s)) pairs.push([c, s]);
  // what this pass is about to read, so the converter can name the captures a refusal left missing; one document
  // per pass started, so several passes into one run folder are all covered
  const stamp = 'run-' + new Date().toISOString().replace(/[^0-9]/g, '');
  try { await post(stamp, {pvp: true, started: new Date().toISOString(), rulesets: valid.rulesets, kinds, pairs}); }
  catch (e) { log('ERR cannot reach recv.py: ' + e + '; nothing is saved until it runs'); }
  const skip = {};
  for (const ruleset of valid.rulesets) {
    log('PVP start ' + ruleset);
    for (const c of classes) for (const s of SPECS[c] || []) {
      if (specs && !specs.includes(s)) continue;
      for (const kind of kinds) {
        if (skip[kind]) continue;
        try {
          if (kind === 'talents') await talentsPvp(c, s, ruleset, skip);
          else await listPagePvp(c, s, kind, ruleset, skip);
          log('ok pvp ' + kind + ' ' + c + ' ' + s + ' ' + ruleset);
        } catch (e) { log('ERR pvp ' + kind + ' ' + c + ' ' + s + ' ' + ruleset + ' ' + e); }
        await sleep(1000);
      }
    }
    log('PVP done ' + ruleset);
  }
  log('DONE PVP');
}
async function defaultPass() {
  await population();
  await census();
  await textPage('/forever/stats', 'page_stats');
  await textPage('/forever/legacy-points', 'page_legacy_points');
  for (const [c, ss] of Object.entries(SPECS)) for (const s of ss)
    for (const job of [() => talents(c, s), () => overview(c, s), () => listPage(c, s, 'gear'), () => listPage(c, s, 'enchants')]) {
      try { await job(); log('ok ' + c + ' ' + s); } catch (e) { log('ERR ' + c + ' ' + s + ' ' + e); }
      await sleep(1000);
    }
  log('DONE');
}
// Under node the scope rules are exported for forever/tools/aotc/scope_check.js; in the browser the pass starts.
if (typeof window !== 'undefined') {
  window.__aotcLog = [];
  window.__aotcPvp = (o = {}) => pvpPass(o);
  window.__aotcDefault = () => defaultPass();
  // `__aotcPvpOnly` starts the PvP pass instead of the default one: set it before pasting, or object to narrow it
  // (e.g. `window.__aotcPvpOnly = {rulesets: ['US PvP'], kinds: ['talents']}`).
  if (window.__aotcPvpOnly) pvpPass(typeof window.__aotcPvpOnly === 'object' ? window.__aotcPvpOnly : {});
  else defaultPass();
} else if (typeof module !== 'undefined' && module.exports) {
  module.exports = {PVP_RULESETS, PAGE_KINDS, canonRuleset, canonRulesets, rulesetSlug: slug,
    scopeVerdict, awaitScopedResults, optionLabelOf, OPTION_RE, nextClick};
}
})();

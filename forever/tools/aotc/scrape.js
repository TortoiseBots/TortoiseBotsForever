// Paste into the DevTools console of any https://www.aotc.gg/forever/... page (a real browser: the site's
// bot check blocks plain HTTP clients, and this script must not be used to get around it).
// It opens each spec page in a hidden same-origin frame, reads it and POSTs one JSON file per page to
// forever/tools/aotc/recv.py on 127.0.0.1:8799, which keeps every receiver session in its own run folder. Keep the
// tab in front: Chrome slows background tabs.
// Default pass, about an hour in all: classes, census, stats and Legacy Points pages, then talents (27 specs x 7 level
// groups), stat priority, gear and enchants.
// PvP pass: set `window.__aotcPvpOnly = 1` before pasting (or call `window.__aotcPvp({...})` in the same tab) and it
// loads each spec's talents page at the ruleset's own URL (`/<region>/pvp` path suffix), posting the page with a
// `ruleset` field. The site has that ruleset control on talents pages only, so gear and enchants are not read per
// ruleset. A capture is posted only when both the page title and the value shown by the visible control whose
// accessible name is exactly "Region and ruleset" name the requested ruleset; only that control counts, so a hidden
// copy, another dropdown or a control that merely shows "US PvP" cannot stand in for it, and anything else is
// logged and skipped, never filed as PvP.
// The pass also reads each spec's PvP Build page (`/forever/<class>/<spec>/pvp`): the top 100 characters of that
// spec by K/D across every ruleset, with their point splits, stat priority and gear. One `pvp-build-<class>-<spec>`
// dump per spec, accepted only when the page title says it is that class and spec's PvP Build page (an ordinary spec
// page is refused) and the page yields both its talent point splits and its gear. Steps: forever/data/aotc/README.md.
(() => {
const SPECS = {paladin:['retribution','protection','holy'], druid:['feral','restoration','balance'], warrior:['protection','fury','arms'],
  shaman:['enhancement','restoration','elemental'], hunter:['beast-mastery','marksmanship','survival'], priest:['shadow','holy','discipline'],
  rogue:['combat','subtlety','assassination'], mage:['frost','arcane','fire'], warlock:['affliction','demonology','destruction']};
const PVP_RULESETS = ['US PvP', 'EU PvP', 'KR PvP', 'TW PvP'];
const PAGE_KINDS = ['talents', 'gear', 'enchants'];
// The site has a "Region and ruleset" control on talents pages only (gear/enchant URLs have no ruleset suffix).
const PVP_KINDS = ['talents'];
const TALENT_COLS = 'name,spell,row,col,pct,chars,eligible,usualRank,maxRank';
const TALENT_GROUPS = ['10\u201319', '20\u201329', '30\u201339', '40\u201349', '50\u201359', '60', 'All levels'];
const LEVEL_POLL_MS = 500;
const LEVEL_WAIT_MS = 10000;
const SPLIT_RE = /^(\d+\/\d+\/\d+): ([\d.]+)%, ([\d,]+) of(?: ([\d,]+))?/;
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
    .map(t => t.match(SPLIT_RE)).filter(Boolean).map(m => [m[1], +m[2], +m[3].replace(/,/g, '')]);
  return {trees, splits};
}
function buttonActive(b) {
  for (const a of ['aria-pressed', 'aria-selected', 'aria-checked']) {
    const v = b.getAttribute(a);
    if (v === 'true') return true;
    if (v === 'false') return false;
  }
  const cur = b.getAttribute('aria-current');
  if (cur === 'false') return false;
  if (cur) return true;
  const ds = b.getAttribute('data-state');
  if (ds) return /^(checked|on|active|selected)$/.test(ds) ? true : /^(unchecked|off|inactive)$/.test(ds) ? false : null;
  return null;
}
function levelSelectionOk(buttons, target) {
  if (buttonActive(target) === false) return false;
  for (const other of buttons) {
    if (other !== target && buttonActive(other) === true) return false;
  }
  return true;
}
function hasTalents(data) {
  return Array.isArray(data && data.trees) && data.trees.length > 0 &&
    data.trees.every(tr => Array.isArray(tr.t) && tr.t.length > 0);
}
function treeCellsSignature(tree) {
  return JSON.stringify((tree && tree.t) || []);
}
function splitLabelsOf(doc) {
  return [...doc.querySelectorAll('button')].map(b => (b.getAttribute('aria-label') || b.textContent).trim())
    .filter(t => SPLIT_RE.test(t));
}
function avgCountOf(label) {
  const m = String(label || '').match(/\bover ([\d,]+) characters\b/);
  return m ? m[1].replace(/,/g, '') : null;
}
function splitTotalOf(label) {
  const m = String(label || '').match(SPLIT_RE);
  return m && m[4] ? m[4].replace(/,/g, '') : null;
}
function uniqueCountMatches(counts) {
  const present = counts.filter(Boolean);
  return new Set(present).size <= 1;
}
function grabSnapshot(doc) {
  const data = grabTalents(doc);
  const avgNodes = doc.querySelectorAll('[aria-label^="Average "]').length;
  const splitLabels = splitLabelsOf(doc);
  return {data, avgNodes, splitLabels};
}
function sectionsComplete(snap, minTrees = 1) {
  const data = snap.data;
  if (!hasTalents(data) || data.trees.length < minTrees) return false;
  if (snap.avgNodes > 0 && (snap.avgNodes !== data.trees.length || data.trees.some(tr => tr.avg == null))) return false;
  if (!uniqueCountMatches(data.trees.map(tr => avgCountOf(tr.avg)))) return false;
  if (!uniqueCountMatches(snap.splitLabels.map(splitTotalOf))) return false;
  return true;
}
function allSectionsRefreshed(before, now) {
  if (!sectionsComplete(now, before.data.trees.length)) return false;
  const prevTrees = before.data.trees;
  const curTrees = now.data.trees;
  for (let i = 0; i < prevTrees.length; i++) {
    if (curTrees[i].t.length < prevTrees[i].t.length) return false;
    if (treeCellsSignature(curTrees[i]) === treeCellsSignature(prevTrees[i])) return false;
    if (prevTrees[i].avg != null && (curTrees[i].avg == null || curTrees[i].avg === prevTrees[i].avg)) return false;
  }
  if (before.splitLabels.length > 0) {
    if (!now.splitLabels.length) return false;
    if (JSON.stringify(now.splitLabels) === JSON.stringify(before.splitLabels)) return false;
  }
  return true;
}
function levelButtons(doc) {
  return [...doc.querySelectorAll('[role=group][aria-label="Talent level"] button')];
}
// One talent dump: every expected level group of the page. Clicking a level button polls until the button
// selection holds, the page finished a loading cycle or every tree, average-point label and split list has
// refreshed (unless that group was already active on load), and any ruleset guard still holds; a missing, empty
// or stuck group drops the page.
async function talentData(f, path, cls, spec, ruleset, opts = {}) {
  const wait = opts.sleep || sleep;
  const pollMs = opts.pollMs || LEVEL_POLL_MS;
  const waitMs = opts.waitMs === undefined ? LEVEL_WAIT_MS : opts.waitMs;
  const out = {url: path, cls, spec, cols: TALENT_COLS, brackets: {}};
  if (ruleset) out.ruleset = ruleset;
  try {
    let doc = f.contentDocument;
    let buttons = levelButtons(doc);
    for (let waited = 0; !buttons.length && waited < waitMs; waited += pollMs) {
      await wait(pollMs);
      doc = f.contentDocument;
      buttons = levelButtons(doc);
    }
    const byGroup = new Map();
    for (const b of buttons) {
      const label = b.textContent.trim();
      if (!byGroup.has(label)) byGroup.set(label, b);
    }
    for (const group of TALENT_GROUPS) {
      if (!byGroup.has(group)) throw new Error('level group "' + group + '" is missing');
    }
    // Wait for the initial grid before clicking away so a late first render is never filed under the next group.
    let initialBusy = doc.querySelectorAll('[aria-busy="true"]').length > 0;
    let initial = grabSnapshot(doc);
    for (let waited = 0; (initialBusy || !sectionsComplete(initial)) && waited < waitMs; waited += pollMs) {
      await wait(pollMs);
      doc = f.contentDocument;
      initialBusy = doc.querySelectorAll('[aria-busy="true"]').length > 0;
      initial = grabSnapshot(doc);
    }
    if (initialBusy) throw new Error('level group "' + TALENT_GROUPS[0] + '" did not finish loading');
    if (!sectionsComplete(initial)) throw new Error('level group "' + TALENT_GROUPS[0] + '" rendered an empty talent grid');

    const ordered = [...TALENT_GROUPS].sort((a, b) => {
      const aa = buttonActive(byGroup.get(a)) === true ? 0 : 1;
      const bb = buttonActive(byGroup.get(b)) === true ? 0 : 1;
      return aa - bb;
    });
    const captured = new Map();
    let deferredFirst = false;

    for (let i = 0; i < ordered.length; i++) {
      const group = ordered[i];
      doc = f.contentDocument;
      buttons = levelButtons(doc);
      const b = buttons.find(x => x.textContent.trim() === group);
      if (!b) throw new Error('level group "' + group + '" is missing');

      const wasActive = buttonActive(b);
      const alreadyActive = wasActive === true && levelSelectionOk(buttons, b);
      const before = grabSnapshot(doc);
      if (!alreadyActive) b.click();

      let accepted = null;
      let lastScope = {ok: true};
      let lastSelection = true;
      let lastBusy = false;
      let sawBusy = false;
      let lastNonEmpty = false;
      for (let waited = 0; ; waited += pollMs) {
        doc = f.contentDocument;
        buttons = levelButtons(doc);
        const curBtn = buttons.find(x => x.textContent.trim() === group);
        if (!curBtn) throw new Error('level group "' + group + '" is missing');
        lastBusy = doc.querySelectorAll('[aria-busy="true"]').length > 0;
        sawBusy = sawBusy || lastBusy;
        lastSelection = levelSelectionOk(buttons, curBtn);
        lastScope = ruleset ? pageScope({want: ruleset, title: doc.title, filter: visibleFilterText(doc)}) : {ok: true};
        const now = grabSnapshot(doc);
        lastNonEmpty = sectionsComplete(now, before.data.trees.length);
        // A completed loading cycle proves the grid was re-rendered even when the new bracket's numbers are the same
        // as the previous one's; requiring a value change alone would reject a valid identical bracket.
        const changed = alreadyActive || allSectionsRefreshed(before, now) || (sawBusy && !lastBusy);
        if (!lastBusy && lastSelection && lastScope.ok && lastNonEmpty && changed) {
          accepted = now.data;
          break;
        }
        if (waited >= waitMs) break;
        await wait(pollMs);
      }

      if (!accepted) {
        if (wasActive === null && !captured.size && !deferredFirst &&
            !lastBusy && lastSelection && lastScope.ok && lastNonEmpty) {
          deferredFirst = true;
          ordered.push(group);
          continue;
        }
        if (!lastScope.ok) throw new Error('level group "' + group + '" no longer shows ' + ruleset + ' (' + lastScope.why + ')');
        if (!lastSelection) throw new Error('level group "' + group + '" is not active');
        if (lastBusy) throw new Error('level group "' + group + '" did not finish loading');
        if (!lastNonEmpty) throw new Error('level group "' + group + '" rendered an empty talent grid');
        throw new Error('level group "' + group + '" did not refresh the talent grid');
      }
      captured.set(group, accepted);
    }
    for (const group of TALENT_GROUPS) out.brackets[group] = captured.get(group);
    return out;
  } finally {
    if (f && typeof f.remove === 'function') f.remove();
  }
}
// The "Region and ruleset" control (talents pages only). Its values are recognised by their label text
// ("US PvP", "EU Normal", ...), not by markup, because the site draws it as a popover on one view and an inline
// list on another. Only the control itself counts, and only by the accessible name of its caption. A ruleset is
// also a path suffix on the talent URL, so the PvP pass loads the page for a ruleset and only has to read it back.
const MENTION_RE = /(US|EU|KR|TW)\s*[-\u2013\u00b7]?\s*(PvP|Normal|Roleplay)/gi;
const TRIGGER_SEL = 'button,[role=combobox],[role=button],summary,[aria-haspopup],select';
const title = s => s.charAt(0).toUpperCase() + s.slice(1).toLowerCase();
function optionLabelOf(m) {
  const rule = title(m[2] || m[3]);
  return (m[1] || m[4]).toUpperCase() + ' ' + (rule === 'Pvp' ? 'PvP' : rule);
}
// The rulesets a text names, in order and once each: canonical PvP labels ("US PvP"), other realm types as written.
function namedRulesets(text) {
  const out = [];
  for (const m of String(text || '').matchAll(MENTION_RE)) {
    const label = optionLabelOf(m);
    if (!out.includes(label)) out.push(label);
  }
  return out;
}
// The one control the guard reads is the site's "Region and ruleset" select. Its accessible name is exactly that
// caption; a control that only shows a ruleset (a standalone "US PvP" button) proves nothing about which control
// the page has, so it is refused instead of being read.
const RULESET_CONTROL = 'region and ruleset';
// A control counts only when it is on screen: a hidden copy or another dropdown must not stand in for the real
// "Region and ruleset" control.
function shown(e) {
  if (typeof e.closest === 'function' && e.closest('[hidden],[aria-hidden="true"]')) return false;
  const view = e.ownerDocument && e.ownerDocument.defaultView;
  const style = view && view.getComputedStyle ? view.getComputedStyle(e) : null;
  if (style && (style.display === 'none' || style.visibility === 'hidden' || style.visibility === 'collapse')) return false;
  if (typeof e.getClientRects === 'function') return e.getClientRects().length > 0;
  return e.offsetParent != null;
}
// The control's accessible name: aria-labelledby, else aria-label, else its <label> text with the value the control
// itself shows taken out (a wrapping label also holds the chosen option's text).
function accessibleName(e) {
  const doc = e.ownerDocument;
  const byId = String(e.getAttribute('aria-labelledby') || '').split(/\s+/).filter(Boolean)
    .map(id => (doc && typeof doc.getElementById === 'function' ? doc.getElementById(id) : null))
    .filter(Boolean);
  if (byId.length) return byId.map(x => x.textContent || '').join(' ').replace(/\s+/g, ' ').trim();
  const own = String(e.getAttribute('aria-label') || '').replace(/\s+/g, ' ').trim();
  if (own) return own;
  const labels = e.labels && e.labels.length ? [...e.labels]
    : (typeof e.closest === 'function' && e.closest('label') ? [e.closest('label')] : []);
  const value = String(e.textContent || '').replace(/\s+/g, ' ').trim();
  return labels.map(l => String(l.textContent || '').replace(/\s+/g, ' ').trim())
    .map(t => (value ? t.split(value).join(' ') : t))
    .join(' ').replace(/\s+/g, ' ').trim();
}
// What a control currently shows: a native <select>'s chosen option, else the option inside it marked checked,
// pressed or selected, else the control's own label.
function filterValueOf(e) {
  const sel = typeof e.matches === 'function' && e.matches('select') ? e : (e.querySelector ? e.querySelector('select') : null);
  if (sel) {
    const chosen = sel.selectedOptions ? [...sel.selectedOptions] : [...sel.querySelectorAll('option')].filter(o => o.selected);
    return chosen.map(o => o.textContent || '').join(' ').trim();
  }
  const on = [...e.querySelectorAll('[aria-checked="true"],[aria-pressed="true"],[aria-selected="true"],input:checked')];
  if (on.length) return on.map(x => (x.getAttribute('aria-label') || '') + ' ' + (x.textContent || '')).join(' ').trim();
  return ((e.getAttribute('aria-label') || '') + ' ' + (e.textContent || '')).trim();
}
// The one visible control whose accessible name is exactly "Region and ruleset". A labelled control that is hidden
// gets no second chance from another control; several visible ones that disagree prove nothing and are refused.
function filterControl(doc) {
  const candidates = [...doc.querySelectorAll(TRIGGER_SEL)]
    .filter(e => accessibleName(e).toLowerCase() === RULESET_CONTROL && shown(e));
  if (!candidates.length) return null;
  const named = candidates.map(e => namedRulesets(filterValueOf(e))).filter(n => n.length === 1).map(n => n[0]);
  if (new Set(named).size > 1) return null;
  return candidates[0];
}
// What the ruleset dropdown currently shows; '' when there is no single visible control to read.
function visibleFilterText(doc) {
  const control = filterControl(doc);
  return control ? filterValueOf(control) : '';
}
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
// A capture's proof: both the page title ("... Talents on US PvP") and the dropdown's visible value must name the
// requested ruleset and nothing else. Rows that merely differ cannot show which ruleset rendered them, so a page
// that does not say it is refused instead of filed as PvP.
function pageScope(o) {
  const want = canonRuleset(o.want);
  if (!want) return {ok: false, why: '"' + o.want + '" is not a PvP ruleset'};
  for (const [where, text] of [['page title', o.title], ['ruleset dropdown', o.filter]]) {
    const names = namedRulesets(text);
    if (!names.length) return {ok: false, why: 'the ' + where + ' names no ruleset'};
    if (names.length > 1) return {ok: false, why: 'the ' + where + ' names ' + names.join(', ')};
    if (names[0].toLowerCase() !== want.toLowerCase()) return {ok: false, why: 'the ' + where + ' names ' + names[0]};
  }
  return {ok: true, ruleset: want};
}
// The talents URL for a ruleset: the site keeps a ruleset as a path suffix, never a query parameter.
function talentsPvpPath(cls, spec, ruleset) {
  const want = canonRuleset(ruleset);
  if (!want) return null;
  return '/forever/talents/' + cls + '/' + spec + '/' + want.slice(0, 2).toLowerCase() + '/pvp';
}
// The PvP Build page: the top 100 characters of one spec by K/D, every ruleset mixed, so it has no ruleset suffix.
function pvpBuildPath(cls, spec) {
  return '/forever/' + cls + '/' + spec + '/pvp';
}
const words = s => String(s || '').toLowerCase().replace(/[-_]+/g, ' ').replace(/\s+/g, ' ').trim();
// The build page is accepted only when its title says it is the PvP Build page of the class and spec it was opened
// for; an ordinary spec page names the same class and spec and is refused.
function buildTitleOk(title, cls, spec) {
  const t = words(title);
  if (!t.includes('pvp build')) return {ok: false, why: 'the page title is not a PvP Build page'};
  if (!t.includes(words(cls))) return {ok: false, why: 'the page title names no ' + cls};
  if (!t.includes(words(spec))) return {ok: false, why: 'the page title names no ' + words(spec)};
  return {ok: true};
}
// One gear line: "Head: Premier Scaled Headguard: 26%, 25 of 98 characters".
function gearRow(text) {
  const m = String(text || '').trim().replace(/\s+/g, ' ')
    .match(/^(.*?): (.*?): (<?[\d.]+)%, ([\d,]+) of ([\d,]+) characters$/);
  if (!m) return null;
  return [m[1].trim(), m[2].trim(), m[3].startsWith('<') ? 0.05 : +m[3], +m[4].replace(/,/g, ''), +m[5].replace(/,/g, '')];
}
// One talent point split: "31/20/0: 62.5%, 125 of 200 characters"; the site's buttons append a sentence after it
// ("… characters. Show its most common build"), and the total is optional.
function splitRow(text) {
  const m = String(text || '').trim().replace(/\s+/g, ' ')
    .match(/^(\d+\/\d+\/\d+): ([\d.]+)%, ([\d,]+)(?: of ([\d,]+))?.*?characters\b/);
  if (!m) return null;
  return [m[1], +m[2], +m[3].replace(/,/g, ''), m[4] ? +m[4].replace(/,/g, '') : null];
}
// The talent splits the page lists: a button's label or text, else the page's own lines.
function buildSplits(doc) {
  const root = doc.querySelector('article') || doc.body;
  const out = [];
  const add = text => {
    const row = splitRow(text);
    if (row && !out.some(x => x[0] === row[0])) out.push(row);
  };
  for (const b of root.querySelectorAll('button')) {
    add(b.getAttribute('aria-label') || '');
    add(b.textContent);
  }
  if (!out.length) for (const line of root.innerText.split('\n')) add(line);
  return out;
}
// The gear lines, with the slot inline; the site's accessible row spans come first, the visible text is the fallback.
function buildGear(doc) {
  const root = doc.querySelector('article') || doc.body;
  const out = [];
  for (const s of root.querySelectorAll('span.sr-only')) {
    const row = gearRow(s.textContent); if (row) out.push(row);
  }
  if (!out.length) for (const line of root.innerText.split('\n')) {
    const row = gearRow(line); if (row) out.push(row);
  }
  return out;
}
// The stat priority tokens between the "Stat priority" and "Gear" headings, as the overview page states them.
function statTokens(doc) {
  const t = (doc.querySelector('article') || doc.body).innerText;
  return ((t.split('Stat priority')[1] || '').split('Gear')[0]).split('\n').map(s => s.trim()).filter(Boolean);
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
// One gear or enchant dump: both populations of the page as it stands. The site offers no ruleset control on these
// pages, so only the default pass reads them.
async function listData(f, path, cls, spec, kind) {
  const doc = f.contentDocument;
  const out = {url: path, cls, spec, kind, pops: {}};
  for (const b of [...doc.querySelectorAll('button')].filter(b => /^(Best geared|All level 60)/.test(b.textContent.trim()))) {
    const pop = b.textContent.trim().startsWith('Best') ? 'best_geared' : 'all_60';
    b.click(); await sleep(2000);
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
// PvP mode: each spec's talents page loaded at the ruleset's own URL, so the ruleset is the server's render. Both
// the page title and the dropdown's visible value must name it; anything else is logged and skipped, never filed
// as PvP. Gear and enchant pages have no ruleset control on the site, so this pass does not read them per ruleset.
async function talentsPvp(cls, spec, ruleset) {
  const path = talentsPvpPath(cls, spec, ruleset);
  if (!path) throw new Error('"' + ruleset + '" is not a PvP ruleset');
  const f = await frame(path);
  const doc = f.contentDocument;
  const seen = pageScope({want: ruleset, title: doc.title, filter: visibleFilterText(doc)});
  if (!seen.ok) {
    f.remove();
    throw new Error('ruleset ' + ruleset + ' not shown by ' + path + ' (' + seen.why + ')');
  }
  try {
    await post('talents_pvp_' + cls + '_' + spec + '_' + slug(ruleset), await talentData(f, path, cls, spec, ruleset));
  } catch (e) { f.remove(); throw e; }
}
// A build capture must hold every section the page documents: a page with gear but no talent point splits is a
// parser miss, not a page the site serves, so it is refused instead of filed with the section silently missing.
function buildDataOk(o) {
  if (!(o.splits || []).length) return {ok: false, why: 'the page lists no talent point splits'};
  if (!(o.stat_tokens || []).length) return {ok: false, why: 'the page lists no stat priority'};
  if (!(o.gear || []).length) return {ok: false, why: 'the page lists no gear'};
  return {ok: true};
}
// One spec's PvP Build page: splits, stat priority and gear of the top 100 characters by K/D, all rulesets mixed.
async function pvpBuild(cls, spec) {
  const path = pvpBuildPath(cls, spec);
  const f = await frame(path);
  const doc = f.contentDocument;
  const seen = buildTitleOk(doc.title, cls, spec);
  if (!seen.ok) {
    f.remove();
    throw new Error('PvP build page ' + path + ' refused (' + seen.why + ')');
  }
  const out = {url: path, cls, spec, kind: 'pvp_build', splits: buildSplits(doc), stat_tokens: statTokens(doc),
    gear: buildGear(doc)};
  const ready = buildDataOk(out);
  if (!ready.ok) {
    f.remove();
    throw new Error('PvP build page ' + path + ' refused (' + ready.why + ')');
  }
  f.remove();
  await post('pvp-build-' + cls + '-' + spec, out);
}
async function pvpPass(o = {}) {
  const asked = Array.isArray(o.rulesets) && o.rulesets.length ? o.rulesets : PVP_RULESETS;
  const valid = canonRulesets(asked);
  if (valid.error) {
    log('ERR "' + valid.error + '" is not a PvP ruleset; accepted: ' + PVP_RULESETS.join(', ') + '; PvP pass not run');
    return;
  }
  const kinds = o.kinds || PVP_KINDS;
  const badKind = kinds.find(k => !PAGE_KINDS.includes(k));
  if (badKind) { log('ERR unknown page kind "' + badKind + '" (accepted: ' + PAGE_KINDS.join(', ') + '); PvP pass not run'); return; }
  if (kinds.some(k => !PVP_KINDS.includes(k))) log('note: gear/enchants: no ruleset filter on the site; not collected');
  if (!kinds.some(k => PVP_KINDS.includes(k))) { log('PVP pass has no page kind it can read; not run'); return; }
  const builds = o.builds === undefined ? true : !!o.builds;
  const classes = o.classes || Object.keys(SPECS);
  const specs = o.specs || null;
  const pairs = [];
  for (const c of classes) for (const s of SPECS[c] || []) if (!specs || specs.includes(s)) pairs.push([c, s]);
  // what this pass is about to read, so the converter can name the captures a refusal left missing; one document
  // per pass started, so several passes into one run folder are all covered
  const stamp = 'run-' + new Date().toISOString().replace(/[^0-9]/g, '');
  const declared = {pvp: true, started: new Date().toISOString(), rulesets: valid.rulesets, kinds: PVP_KINDS, pairs};
  if (builds) declared.builds = pairs;
  try { await post(stamp, declared); }
  catch (e) { log('ERR cannot reach recv.py: ' + e + '; nothing is saved until it runs'); }
  if (builds) {
    log('PVP build start');
    for (const [c, s] of pairs) {
      try { await pvpBuild(c, s); log('ok pvp-build ' + c + ' ' + s); }
      catch (e) { log('ERR pvp-build ' + c + ' ' + s + ' ' + e); }
      await sleep(1000);
    }
    log('PVP build done');
  }
  for (const ruleset of valid.rulesets) {
    log('PVP start ' + ruleset);
    for (const c of classes) for (const s of SPECS[c] || []) {
      if (specs && !specs.includes(s)) continue;
      try { await talentsPvp(c, s, ruleset); log('ok pvp talents ' + c + ' ' + s + ' ' + ruleset); }
      catch (e) { log('ERR pvp talents ' + c + ' ' + s + ' ' + ruleset + ' ' + e); }
      await sleep(1000);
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
  // (e.g. `window.__aotcPvpOnly = {rulesets: ['US PvP'], specs: ['retribution']}`).
  if (window.__aotcPvpOnly) pvpPass(typeof window.__aotcPvpOnly === 'object' ? window.__aotcPvpOnly : {});
  else defaultPass();
} else if (typeof module !== 'undefined' && module.exports) {
  module.exports = {PVP_RULESETS, PVP_KINDS, PAGE_KINDS, canonRuleset, canonRulesets, rulesetSlug: slug,
    optionLabelOf, MENTION_RE, namedRulesets, pageScope, visibleFilterText, talentsPvpPath, pvpBuildPath,
    buildTitleOk, buildDataOk, gearRow, splitRow, talentData};
}
})();

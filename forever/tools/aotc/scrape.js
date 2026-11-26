// Paste into the DevTools console of any https://www.aotc.gg/forever/... page (a real browser: the site's
// bot check blocks plain HTTP clients, and this script must not be used to get around it).
// It opens each spec page in a hidden same-origin frame, reads it and POSTs one JSON file per page to
// forever/tools/aotc/recv.py on 127.0.0.1:8799. Keep the tab in front: Chrome slows background tabs.
// Default pass, about an hour in all: classes, census, stats and Legacy Points pages, then talents (27 specs x 7 level
// groups), stat priority, gear and enchants.
// PvP pass: set `window.__aotcPvpOnly = 1` before pasting (or call `window.__aotcPvp({...})` in the same tab) and it
// reads the same talent, gear and enchant pages with one PvP option of the "Region and ruleset" filter selected at a
// time, posting each result with a `ruleset` field. Steps and timings: forever/data/aotc/README.md, "Refreshing".
(() => {
const SPECS = {paladin:['retribution','protection','holy'], druid:['feral','restoration','balance'], warrior:['protection','fury','arms'],
  shaman:['enhancement','restoration','elemental'], hunter:['beast-mastery','marksmanship','survival'], priest:['shadow','holy','discipline'],
  rogue:['combat','subtlety','assassination'], mage:['frost','arcane','fire'], warlock:['affliction','demonology','destruction']};
const PVP_RULESETS = ['US PvP', 'EU PvP', 'KR PvP', 'TW PvP'];
const TALENT_COLS = 'name,spell,row,col,pct,chars,eligible,usualRank,maxRank';
const sleep = ms => new Promise(r => setTimeout(r, ms));
const post = (n, o) => fetch('http://127.0.0.1:8799/' + n, {method: 'POST', body: JSON.stringify(o)});
const slug = s => s.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
const log = m => window.__aotcLog.push(m);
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
// One talent dump: every level group of the page as it stands (already filtered to a ruleset when given).
async function talentData(f, path, cls, spec, ruleset) {
  const doc = f.contentDocument;
  const out = {url: path, cls, spec, cols: TALENT_COLS, brackets: {}};
  if (ruleset) out.ruleset = ruleset;
  for (const b of doc.querySelectorAll('[role=group][aria-label="Talent level"] button')) {
    b.click(); await sleep(2000); out.brackets[b.textContent.trim()] = grabTalents(doc);
  }
  f.remove();
  return out;
}
// The "Region and ruleset" filter. The site draws it as a popover of toggles on some views and as an inline list
// on others, so its options are found by their label text ("US PvP", "EU Normal", ...), not by markup. The script
// never guesses: when the filter is absent or its selection cannot be read, the page is skipped and logged, so
// all-realm numbers never end up in the PvP files.
const OPTION_RE = /^(?:region and ruleset\s*:?\s*)?(?:([A-Z]{2})\s*[-\u2013\u00b7]?\s*(PvP|Normal|Roleplay)|(PvP|Normal|Roleplay)\s*\(?([A-Z]{2})\)?)(?:\s*\(\d[\d,.% ]*\))?$/i;
const OPTION_SEL = 'button,[role=option],[role=menuitem],[role=menuitemcheckbox],[role=menuitemradio],[role=radio],[role=checkbox],[aria-checked],[aria-pressed],label,input[type=checkbox],input[type=radio]';
const TRIGGER_SEL = 'button,[role=combobox],[role=button],summary,[aria-haspopup]';
const title = s => s.charAt(0).toUpperCase() + s.slice(1).toLowerCase();
function rulesetOptions(doc) {
  const found = [];
  for (const el of doc.querySelectorAll(OPTION_SEL)) {
    const text = (el.getAttribute('aria-label') || el.textContent || '').trim().replace(/\s+/g, ' ');
    const m = text.match(OPTION_RE); if (!m) continue;
    // a <label> wraps its input and is the control that receives the click; keep one entry per control
    const w = el.closest('label') || el;
    const rule = title(m[2] || m[3]);
    const label = (m[1] || m[4]).toUpperCase() + ' ' + (rule === 'Pvp' ? 'PvP' : rule);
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
// true/false when the control states it, null when it does not (then the page is skipped, never guessed).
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
async function applyRuleset(doc, want) {
  const where = doc.location.pathname;
  // the numbers as the page shows them: visible text plus the aria-labels the grid and lists carry
  const shown = () => {
    const a = doc.querySelector('article'); if (!a) return '';
    return [...a.querySelectorAll('[aria-label]')].map(e => e.getAttribute('aria-label')).join('\n') + '\n' + a.textContent;
  };
  const before = shown();
  const opts = await openRulesets(doc);
  if (!opts.length) { log('ERR no "Region and ruleset" filter on ' + where); return false; }
  const target = opts.find(o => o.label.toLowerCase() === want.toLowerCase());
  if (!target) { log('ERR filter has no ' + want + ' (found: ' + opts.map(o => o.label).join(', ') + ')'); return false; }
  if (optionState(target.w) === null) { log('ERR cannot read the filter state on ' + where); return false; }
  if (optionState(target.w) !== true) { target.w.click(); await sleep(1500); }
  // one ruleset at a time: switch every other selected option off (a radio group does that itself). The
  // option list is read again after each click, because the page may redraw the controls.
  if (!radioLike(target.w)) for (let guard = 0; guard < 20; guard++) {
    const on = (await openRulesets(doc)).filter(o => o.label.toLowerCase() !== want.toLowerCase() && optionState(o.w) === true);
    if (!on.length) break;
    on[0].w.click(); await sleep(600);
  }
  const now = (await openRulesets(doc)).find(o => o.label.toLowerCase() === want.toLowerCase());
  if (!now || optionState(now.w) !== true) { log('ERR ' + want + ' does not read as selected on ' + where); return false; }
  const others = (await openRulesets(doc)).filter(o => o.label.toLowerCase() !== want.toLowerCase() && optionState(o.w) === true);
  if (others.length) { log('ERR could not switch off ' + others.map(o => o.label).join(', ') + ' on ' + where); return false; }
  doc.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape', bubbles: true}));
  await sleep(2500);  // let the page fetch and redraw the filtered numbers
  // the numbers should have moved; if not, the owner sees it instead of trusting an empty or stale page
  if (shown() === before) log('note: the page numbers did not change after selecting ' + want + ' on ' + where);
  return true;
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
// One gear or enchant dump: both populations of the page as it stands.
async function listData(f, path, cls, spec, kind, ruleset) {
  const doc = f.contentDocument;
  const out = {url: path, cls, spec, kind, pops: {}};
  if (ruleset) out.ruleset = ruleset;
  for (const b of [...doc.querySelectorAll('button')].filter(b => /^(Best geared|All level 60)/.test(b.textContent.trim()))) {
    b.click(); await sleep(2000);
    for (let k = 0; k < 3; k++) {
      const more = [...doc.querySelectorAll('button')].filter(x => /^Show more$/.test(x.textContent.trim()));
      if (!more.length) break; more.forEach(x => x.click()); await sleep(1200);
    }
    out.pops[b.textContent.trim().startsWith('Best') ? 'best_geared' : 'all_60'] = listRows(doc);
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
// PvP mode: the same pages with one "Region and ruleset" PvP option selected. A page that shows no filter is
// logged and skipped, and the first gear (or enchant) page without the filter stops that kind for the whole pass.
async function talentsPvp(cls, spec, ruleset) {
  const path = '/forever/talents/' + cls + '/' + spec;
  const f = await frame(path); const doc = f.contentDocument;
  if (!await applyRuleset(doc, ruleset)) { f.remove(); throw new Error('ruleset filter not usable on ' + path); }
  const out = await talentData(f, path, cls, spec, ruleset);
  await post('talents_pvp_' + cls + '_' + spec + '_' + slug(ruleset), out);
}
async function listPagePvp(cls, spec, kind, ruleset, skip) {
  if (skip[kind]) return;
  const path = '/forever/' + cls + '/' + spec + '/' + kind;
  const f = await frame(path); const doc = f.contentDocument;
  if (!await applyRuleset(doc, ruleset)) {
    skip[kind] = true; log('note: ' + kind + ' pages have no usable ruleset filter; PvP ' + kind + ' not collected');
    f.remove(); throw new Error('ruleset filter not usable on ' + path);
  }
  const out = await listData(f, path, cls, spec, kind, ruleset);
  await post(kind + '_pvp_' + cls + '_' + spec + '_' + slug(ruleset), out);
}
async function pvpPass(o = {}) {
  const rulesets = o.rulesets || PVP_RULESETS;
  const kinds = o.kinds || ['talents', 'gear', 'enchants'];
  const classes = o.classes || Object.keys(SPECS);
  const skip = {};
  for (const ruleset of rulesets) {
    log('PVP start ' + ruleset);
    for (const c of classes) for (const s of SPECS[c] || []) for (const kind of kinds) {
      if (skip[kind]) continue;
      try {
        if (kind === 'talents') await talentsPvp(c, s, ruleset);
        else await listPagePvp(c, s, kind, ruleset, skip);
        log('ok pvp ' + kind + ' ' + c + ' ' + s + ' ' + ruleset);
      } catch (e) { log('ERR pvp ' + kind + ' ' + c + ' ' + s + ' ' + ruleset + ' ' + e); }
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
window.__aotcLog = [];
window.__aotcPvp = (o = {}) => pvpPass(o);
window.__aotcDefault = () => defaultPass();
// `__aotcPvpOnly` starts the PvP pass instead of the default one: set it before pasting, or object to narrow it
// (e.g. `window.__aotcPvpOnly = {rulesets: ['US PvP'], kinds: ['talents']}`).
if (window.__aotcPvpOnly) pvpPass(typeof window.__aotcPvpOnly === 'object' ? window.__aotcPvpOnly : {});
else defaultPass();
})();

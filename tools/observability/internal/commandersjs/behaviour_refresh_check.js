"use strict";
// Run by commandersjs_test.go under node: a queued snapshot must not restore a Behaviour panel that a newer
// server_info disabled, and an older-seq server info of the same session must not overwrite a newer one.
const assert = require("assert");
const fs = require("fs");
const path = require("path");
const vm = require("vm");

const appPath = path.resolve(process.argv[2]);
const src = fs.readFileSync(appPath, "utf8");
const RefreshRate = require(path.join(path.dirname(appPath), "refresh.js"));

function grab(name) {
  const re = new RegExp(`^  function ${name}\\(`, "m");
  const m = re.exec(src);
  if (!m) return "";
  const end = src.indexOf("\n  }\n", m.index);
  assert.ok(end > m.index, `${name} end not found`);
  return src.slice(m.index, end + 4);
}

const hsCode = grab("handleStreamMessage");
assert.ok(hsCode, "handleStreamMessage not found in app.js");
const applyInfoCode = grab("applyServerInfo");

function runScenario(pauseAtStart, useSeq) {
  let now = 1000;
  let nextTimer = 1;
  const env = {
    now: () => now,
    setTimer: () => nextTimer++,
    clearTimer: () => {},
  };
  const gate = RefreshRate.createGate(pauseAtStart ? 0 : 10, env);
  let renders = 0;
  let flagSyncs = 0;
  const ctx = {
    Date,
    Array,
    refreshGate: gate,
    state: {
      snapshotSeq: 0,
      lastSnapshotAt: 0,
      bots: [],
      grinding: null,
      serverInfo: null,
      activeTab: "server",
      dungeons: { at: 0 },
      raids: { at: 0, eventAt: 0 },
    },
    applyServerStatus: () => {},
    goTick: () => {},
    applyIssues: () => {},
    updateOverviewMetrics: () => {},
    renderLive: () => {},
    renderServerPanel: () => { renders += 1; },
    applyCommanderTabFlag: () => { flagSyncs += 1; },
    dgnOnScreen: () => false,
    dgnPollDue: () => false,
    raidsOnScreen: () => false,
    raidsPollDue: () => false,
    appendConsoleLog: () => {},
    esc: (v) => String(v),
  };
  vm.createContext(ctx);
  vm.runInContext([applyInfoCode, hsCode].filter(Boolean).join("\n"), ctx);

  const infoWithBehaviour = (seq) => (useSeq
    ? { session: 7, seq, bots: { enabled: "1" }, behaviour: { groups: [{ id: "deaths", total: 10, kinds: [] }] } }
    : { bots: { enabled: "1" }, behaviour: { groups: [{ id: "deaths", total: 10, kinds: [] }] } });
  const infoDisabled = (seq) => (useSeq
    ? { session: 7, seq, bots: { enabled: "1" } }
    : { bots: { enabled: "1" } });

  // 1. First snapshot establishes the gate baseline and shows the Behaviour panel.
  ctx.handleStreamMessage({
    event: "snapshot",
    data: { seq: 1, bots: [], info: infoWithBehaviour(5) },
  });
  assert.ok(ctx.state.serverInfo && ctx.state.serverInfo.behaviour, "initial snapshot enables behaviour");

  // 2. Second snapshot arrives inside the gate window (or while paused), so it is queued with enabled behaviour.
  now += 2000;
  ctx.handleStreamMessage({
    event: "snapshot",
    data: { seq: 2, bots: [], info: infoWithBehaviour(6) },
  });

  // 3. Before the queued snapshot flushes, the user disables Behaviour and the server sends server_info without it.
  ctx.handleStreamMessage({
    event: "server_info",
    data: infoDisabled(7),
  });
  assert.strictEqual(ctx.state.serverInfo.behaviour, undefined, "server_info disables behaviour");

  // 4. The queued snapshot is restored (resume / refresh / timer). The disabled state must survive.
  gate.flush();
  assert.strictEqual(
    ctx.state.serverInfo.behaviour,
    undefined,
    `queued snapshot (paused=${pauseAtStart}, seq=${useSeq}) re-enabled a disabled Behaviour panel`
  );
  assert.ok(renders >= 2 && flagSyncs >= 1);

  // 5. Even if a delayed snapshot or REST response delivers an older seq in the same session, it is ignored.
  if (useSeq) {
    ctx.handleStreamMessage({
      event: "snapshot",
      data: { seq: 3, bots: [], info: infoWithBehaviour(6) },
    });
    gate.flush();
    assert.strictEqual(ctx.state.serverInfo.behaviour, undefined, "older-seq snapshot info must not re-enable behaviour");
  }
}

runScenario(true, true);
runScenario(true, false);
runScenario(false, true);
runScenario(false, false);

console.log("behaviour refresh ok");

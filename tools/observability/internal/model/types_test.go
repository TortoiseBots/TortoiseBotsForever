package model

import (
	"encoding/json"
	"testing"
)

// The emitter writes the bots object with each field in its natural JSON type:
// pool sizes/intervals/budgets as numbers, flags as "0"/"1" strings. Typing
// Bots as map[string]string made encoding/json reject the whole datagram, which
// left the Server panel and the diagnostic report permanently empty.
func TestServerInfoPayloadAcceptsMixedBotsValues(t *testing.T) {
	raw := `{"v":8,"session":1,"seq":2,"ts":3,"type":"SERVER_INFO",
		"module_version":"test","rates":{"xp_kill":1.5},
		"bots":{"min_random":100,"update_interval":120,"group_nearby":"1","auto_do_quests":"0"},
		"diagnostics":{"bot_events":"1"}}`

	var info ServerInfoPayload
	if err := json.Unmarshal([]byte(raw), &info); err != nil {
		t.Fatalf("SERVER_INFO payload must unmarshal: %v", err)
	}
	if info.Bots["min_random"] != float64(100) || info.Bots["group_nearby"] != "1" {
		t.Fatalf("bots values not preserved: %+v", info.Bots)
	}
	if info.ModuleVersion != "test" || info.Rates["xp_kill"] != 1.5 {
		t.Fatalf("scalar fields lost: %+v", info)
	}
}

// The pool census is an object of small arrays; the daemon passes
// it through untouched so the Server panel can draw pool vs census.
func TestServerInfoPayloadKeepsPoolCensus(t *testing.T) {
	raw := `{"v":12,"session":1,"seq":2,"ts":3,"type":"SERVER_INFO",
		"pool_census":{"total":2,"census_composition":1,"census_spec":1,
		"classes":[{"id":3,"count":1,"census_pm":150}],
		"races":[{"id":95,"faction":0,"count":1,"census_pm":52}],
		"genders":[{"id":0,"count":1,"census_pm":647},{"id":1,"count":1,"census_pm":353}],
		"specs":[{"class":3,"tab":0,"count":1,"census_pm":610}]}}`

	var info ServerInfoPayload
	if err := json.Unmarshal([]byte(raw), &info); err != nil {
		t.Fatalf("pool_census must unmarshal: %v", err)
	}
	if info.PoolCensus["total"] != float64(2) || info.PoolCensus["census_spec"] != float64(1) {
		t.Fatalf("pool census scalars lost: %+v", info.PoolCensus)
	}
	classes, ok := info.PoolCensus["classes"].([]any)
	if !ok || len(classes) != 1 {
		t.Fatalf("class array lost: %+v", info.PoolCensus["classes"])
	}
	if row := classes[0].(map[string]any); row["id"] != float64(3) || row["census_pm"] != float64(150) {
		t.Fatalf("class row lost: %+v", row)
	}
}

// The behaviour block is the module's bot-vs-player tally (#278): three groups
// of kinds, the far-off list and the use check. The daemon passes it through
// untouched, so the Server tab and the diagnostic report read the one payload.
func TestServerInfoPayloadKeepsBehaviour(t *testing.T) {
	raw := `{"v":12,"session":1,"seq":2,"ts":3,"type":"SERVER_INFO",
		"behaviour":{"enabled":1,"since":1764000000,"uptime_s":7200,"min_sample":50,
		"groups":[{"id":"items","title":"Items used by kind","total":12,
		           "kinds":[{"id":"bandage","name":"Bandages used","bots":0,"bot_pm":0,"player_pm":70,"wired":1,"verdict":"far_below","why":""}]}],
		"unknown_deaths":3,"cheat_meals":210,
		"far_off":[{"group":"items","kind":"bandage","name":"Bandages used","bot_pm":0,"player_pm":70,"verdict":"far_below"}],
		"use_check":{"bandage":0,"health_potion":12,"mana_potion":4,"healthstone":0,"missing":["bandage"],"checked":1}}}`

	var info ServerInfoPayload
	if err := json.Unmarshal([]byte(raw), &info); err != nil {
		t.Fatalf("behaviour must unmarshal: %v", err)
	}
	if info.Behaviour["since"] != float64(1764000000) {
		t.Fatalf("behaviour scalars lost: %+v", info.Behaviour)
	}
	groups, ok := info.Behaviour["groups"].([]any)
	if !ok || len(groups) != 1 {
		t.Fatalf("behaviour groups lost: %+v", info.Behaviour["groups"])
	}
	group := groups[0].(map[string]any)
	if kinds, ok := group["kinds"].([]any); !ok || len(kinds) != 1 {
		t.Fatalf("behaviour kinds lost: %+v", group["kinds"])
	}
	farOff, ok := info.Behaviour["far_off"].([]any)
	if !ok || len(farOff) != 1 {
		t.Fatalf("behaviour far_off lost: %+v", info.Behaviour["far_off"])
	}
	if row := farOff[0].(map[string]any); row["verdict"] != "far_below" {
		t.Fatalf("far-off row lost: %+v", row)
	}
}

// Issue #872: pre-v11 modules send no kind; the daemon backfills it from the
// player/alt flags so old and new servers render the same.
func TestKindFromFlags(t *testing.T) {
	if KindFromFlags(true, true) != KindPlayer {
		t.Fatalf("player must win over alt")
	}
	if KindFromFlags(false, true) != KindAlt {
		t.Fatalf("alt flag must map to alt")
	}
	if KindFromFlags(false, false) != KindPool {
		t.Fatalf("no flags must map to pool")
	}
	raw := `{"name":"Old","guid":7,"player":false,"alt":true,"role":"","level":1,"hp":1,"max_hp":1,"power":0,"max_power":0,"state":"idle"}`
	var b BotSnapshot
	if err := json.Unmarshal([]byte(raw), &b); err != nil {
		t.Fatalf("batch row must unmarshal: %v", err)
	}
	if b.Kind != "" || !b.Alt || b.Player {
		t.Fatalf("old row must carry flags and no kind: %+v", b)
	}
	if KindFromFlags(b.Player, b.Alt) != KindAlt {
		t.Fatalf("old alt row must backfill to alt")
	}
}

// Guild rows are additive: a new module sends the name, an older one omits
// it and the row reads guildless.
func TestGuildField(t *testing.T) {
	raw := `{"name":"New","guid":8,"role":"","level":1,"hp":1,"max_hp":1,"power":0,"max_power":0,"guild":"Knights","state":"idle"}`
	var b BotSnapshot
	if err := json.Unmarshal([]byte(raw), &b); err != nil {
		t.Fatalf("batch row must unmarshal: %v", err)
	}
	if b.Guild != "Knights" {
		t.Fatalf("guild name lost: %+v", b)
	}
	old := `{"name":"Old","guid":7,"role":"","level":1,"hp":1,"max_hp":1,"power":0,"max_power":0,"state":"idle"}`
	var o BotSnapshot
	if err := json.Unmarshal([]byte(old), &o); err != nil {
		t.Fatalf("old batch row must unmarshal: %v", err)
	}
	if o.Guild != "" {
		t.Fatalf("old row must read guildless: %+v", o)
	}
}

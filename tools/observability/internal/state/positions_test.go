package state

import (
	"encoding/json"
	"testing"
	"time"

	"tortoise-observability/internal/model"
)

// mapBot builds one roster row on a map copy. A nil instance is a module
// older than the instance field.
func mapBot(guid uint32, name string, mapID uint32, instance uint32) model.BotSnapshot {
	inst := instance
	return model.BotSnapshot{
		GUID: guid, Name: name, Kind: "pool", MapID: mapID, Instance: &inst,
		HP: 100, MaxHP: 100, State: "idle",
	}
}

func rowGUIDs(rows []model.MapPositionRow) []uint32 {
	out := make([]uint32, len(rows))
	for i, r := range rows {
		out[i] = r.GUID
	}
	return out
}

func uint32Ptr(v uint32) *uint32 { return &v }

func TestMapPositionsFiltersMapAndInstance(t *testing.T) {
	c := newClock()
	s := newTestStore(c)
	openWorld := mapBot(1, "World1", 0, 0)
	openWorld2 := mapBot(2, "World2", 0, 0)
	otherMap := mapBot(3, "Elsewhere", 1, 0)
	copyFive := mapBot(4, "Tank", 70, 5)
	copySix := mapBot(5, "Healer", 70, 6)
	copyFivePlayer := mapBot(6, "Player", 70, 5)
	copyFivePlayer.Player = true
	publishRoster(s, 1, openWorld, openWorld2, otherMap, copyFive, copySix, copyFivePlayer)

	feed := s.MapPositions(70, nil, 500)
	if feed.Total != 3 || feed.Truncated || len(feed.Rows) != 3 {
		t.Fatalf("map 70: total=%d truncated=%v rows=%d", feed.Total, feed.Truncated, len(feed.Rows))
	}
	if got := rowGUIDs(feed.Rows); got[0] != 4 || got[1] != 5 || got[2] != 6 {
		t.Fatalf("rows are not guid-ordered: %v", got)
	}

	one := s.MapPositions(70, uint32Ptr(5), 500)
	if one.Total != 2 || len(one.Rows) != 2 || one.Rows[0].GUID != 4 || one.Rows[1].GUID != 6 {
		t.Fatalf("instance 5: %+v", one.Rows)
	}
	if one.Instance == nil || *one.Instance != 5 {
		t.Fatalf("feed instance: %v", one.Instance)
	}
	if !one.Rows[1].Player {
		t.Fatal("a real player in the copy must stay in the feed")
	}

	if got := s.MapPositions(70, uint32Ptr(0), 500); got.Total != 0 || len(got.Rows) != 0 {
		t.Fatalf("open-world copy of map 70: %+v", got.Rows)
	}
	if got := s.MapPositions(999, nil, 500); got.Total != 0 || got.Rows == nil {
		t.Fatalf("unknown map must answer an empty list, not null: %+v", got)
	}
}

// A module older than the instance field reports none; the feed reads that as
// the open world, so ?instance=0 still shows it.
func TestMapPositionsReadsMissingInstanceAsOpenWorld(t *testing.T) {
	c := newClock()
	s := newTestStore(c)
	old := mapBot(7, "Old", 0, 0)
	old.Instance = nil
	publishRoster(s, 1, old)

	feed := s.MapPositions(0, uint32Ptr(0), 500)
	if feed.Total != 1 || len(feed.Rows) != 1 || feed.Rows[0].GUID != 7 {
		t.Fatalf("missing instance: %+v", feed.Rows)
	}
	if feed.Rows[0].Instance != nil {
		t.Fatalf("an absent instance must stay absent, not become 0: %v", *feed.Rows[0].Instance)
	}
}

func TestMapPositionsCapsRows(t *testing.T) {
	c := newClock()
	s := newTestStore(c)
	bots := make([]model.BotSnapshot, 0, MaxPositionRows+1)
	for i := uint32(1); i <= MaxPositionRows+1; i++ {
		bots = append(bots, mapBot(i, "Bot", 70, 3))
	}
	publishRoster(s, 1, bots...)

	feed := s.MapPositions(70, nil, 3)
	if feed.Total != MaxPositionRows+1 || !feed.Truncated || len(feed.Rows) != 3 {
		t.Fatalf("limit 3: total=%d truncated=%v rows=%d", feed.Total, feed.Truncated, len(feed.Rows))
	}
	if got := rowGUIDs(feed.Rows); got[0] != 1 || got[1] != 2 || got[2] != 3 {
		t.Fatalf("the cap must keep the lowest guids: %v", got)
	}

	// No limit, a zero and an oversized one all mean the hard cap.
	for _, limit := range []int{0, -4, MaxPositionRows * 10} {
		got := s.MapPositions(70, nil, limit)
		if got.Limit != MaxPositionRows || len(got.Rows) != MaxPositionRows || !got.Truncated {
			t.Fatalf("limit %d: limit=%d rows=%d truncated=%v", limit, got.Limit, len(got.Rows), got.Truncated)
		}
	}
}

func TestMapPositionsRowFormat(t *testing.T) {
	c := newClock()
	s := newTestStore(c)
	inst := uint32(9)
	bot := model.BotSnapshot{
		GUID: 42, Name: "Tanky", Kind: "hired", Class: "warrior", Role: "tank",
		Level: 60, GroupID: 77, SubGroup: 2,
		HP: 800, MaxHP: 1200,
		X: 12.5, Y: -3.25, Z: 4.75, O: 1.5,
		Target: "Wolf", State: "combat",
		MapID: 209, Instance: &inst,
	}
	publishRoster(s, 1, bot)

	feed := s.MapPositions(209, uint32Ptr(9), 500)
	if len(feed.Rows) != 1 {
		t.Fatalf("rows: %+v", feed.Rows)
	}
	row := feed.Rows[0]
	if row.GUID != 42 || row.Name != "Tanky" || row.Kind != "hired" || row.Class != "warrior" || row.Role != "tank" ||
		row.Level != 60 || row.GroupID != 77 || row.SubGroup != 2 || row.Player {
		t.Fatalf("identity fields: %+v", row)
	}
	if row.HP != 800 || row.MaxHP != 1200 || row.X != 12.5 || row.Y != -3.25 || row.Z != 4.75 || row.O != 1.5 {
		t.Fatalf("place and health: %+v", row)
	}
	if row.Target != "Wolf" || row.State != "combat" {
		t.Fatalf("target and state: %+v", row)
	}
	if row.Instance == nil || *row.Instance != 9 {
		t.Fatalf("instance: %v", row.Instance)
	}
}

func TestMapPositionsFreshness(t *testing.T) {
	c := newClock()
	s := newTestStore(c)

	empty := s.MapPositions(0, nil, 500)
	if !empty.Stale || empty.UpdatedAt != 0 || empty.AgeMs != 0 || empty.RefreshMs != 0 || empty.Seq != 0 {
		t.Fatalf("empty store: %+v", empty)
	}

	publishRoster(s, 1, mapBot(1, "Alpha", 0, 0))
	first := s.MapPositions(0, nil, 500)
	if first.Stale || first.Seq != 1 || first.UpdatedAt != c.now.Unix() || first.AgeMs != 0 || first.RefreshMs != 0 {
		t.Fatalf("first cycle: %+v", first)
	}

	c.Advance(2 * time.Second)
	publishRoster(s, 2, mapBot(1, "Alpha", 0, 0))
	second := s.MapPositions(0, nil, 500)
	if second.RefreshMs != 2000 || second.AgeMs != 0 || second.Stale {
		t.Fatalf("second cycle: %+v", second)
	}
	if second.UpdatedAt != c.now.Unix() || second.Seq != 2 {
		t.Fatalf("second cycle stamp: %+v", second)
	}

	// A long silence is a gap like any other: it is reported, while a fresh
	// cycle brings the rate back to the module's own interval.
	c.Advance(9 * time.Second)
	stale := s.MapPositions(0, nil, 500)
	if !stale.Stale || stale.AgeMs != 9000 || stale.RefreshMs != 2000 {
		t.Fatalf("stale feed: %+v", stale)
	}
	publishRoster(s, 3, mapBot(1, "Alpha", 0, 0))
	after := s.MapPositions(0, nil, 500)
	if after.RefreshMs != 9000 || after.Stale {
		t.Fatalf("the gap that ended a pause is reported: %+v", after)
	}
	c.Advance(2 * time.Second)
	publishRoster(s, 4, mapBot(1, "Alpha", 0, 0))
	back := s.MapPositions(0, nil, 500)
	if back.RefreshMs != 2000 {
		t.Fatalf("the next cycle restores the module's interval: %+v", back)
	}
}

// The wire names are the viewer's contract; a rename must fail here.
func TestMapPositionsJSONShape(t *testing.T) {
	c := newClock()
	s := newTestStore(c)
	bot := mapBot(1, "Alpha", 209, 9)
	bot.X, bot.Y, bot.Z, bot.O = 1.5, 2.5, 3.5, 4.5
	bot.HP, bot.MaxHP = 70, 90
	bot.Target, bot.State = "Wolf", "combat"
	publishRoster(s, 1, bot)

	raw, err := json.Marshal(s.MapPositions(209, uint32Ptr(9), 500))
	if err != nil {
		t.Fatal(err)
	}
	var feed map[string]json.RawMessage
	if err := json.Unmarshal(raw, &feed); err != nil {
		t.Fatal(err)
	}
	for _, key := range []string{"map", "instance", "seq", "updated_at", "age_ms", "refresh_ms", "stale", "total", "limit", "truncated", "rows"} {
		if _, ok := feed[key]; !ok {
			t.Errorf("feed JSON has no %q: %s", key, raw)
		}
	}
	var rows []map[string]json.RawMessage
	if err := json.Unmarshal(feed["rows"], &rows); err != nil || len(rows) != 1 {
		t.Fatalf("rows: %v %s", err, feed["rows"])
	}
	for _, key := range []string{"guid", "name", "hp", "max_hp", "x", "y", "z", "o", "target", "state", "instance"} {
		if _, ok := rows[0][key]; !ok {
			t.Errorf("row JSON has no %q: %s", key, feed["rows"])
		}
	}
}

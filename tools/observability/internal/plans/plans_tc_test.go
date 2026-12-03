package plans

import (
	"context"
	"database/sql"
	"database/sql/driver"
	"io"
	"strings"
	"sync"
	"testing"

	"github.com/go-sql-driver/mysql"
)

// worldDriver is a tiny database/sql driver standing in for a ForeverCore world database: the creature reads use the TrinityCore
// spelling (`Classification`, `MovementType`), and the Turtle columns (level_max, detection_range, rank, movement_type) are not
// accepted at all.
type worldDriver struct {
	mu      sync.Mutex
	queries []string
}

type worldConn struct{ d *worldDriver }

func (c worldConn) Prepare(string) (driver.Stmt, error) { return nil, driver.ErrSkip }
func (c worldConn) Close() error                        { return nil }
func (c worldConn) Begin() (driver.Tx, error)           { return nil, driver.ErrSkip }

type worldRows struct {
	cols []string
	rows [][]driver.Value
	i    int
}

func (r *worldRows) Columns() []string { return r.cols }
func (r *worldRows) Close() error      { return nil }
func (r *worldRows) Next(dest []driver.Value) error {
	if r.i >= len(r.rows) {
		return io.EOF
	}
	copy(dest, r.rows[r.i])
	r.i++
	return nil
}

func (c worldConn) QueryContext(_ context.Context, query string, _ []driver.NamedValue) (driver.Rows, error) {
	c.d.mu.Lock()
	defer c.d.mu.Unlock()
	c.d.queries = append(c.d.queries, query)
	switch {
	case strings.Contains(query, "FROM `ai_dungeon_plan`"):
		return &worldRows{cols: []string{"plan", "map", "source", "comment"}, rows: [][]driver.Value{{"ragefire_chasm", int64(389), "test", ""}}}, nil
	case strings.Contains(query, "FROM `ai_dungeon_leg`"):
		return &worldRows{cols: []string{"leg", "name"}, rows: [][]driver.Value{{int64(0), "entrance"}}}, nil
	case strings.Contains(query, "FROM `ai_dungeon_step`"):
		return &worldRows{cols: []string{"leg", "seq", "kind", "entry", "x", "y", "z", "radius", "entries", "comment"}, rows: [][]driver.Value{
			{int64(0), int64(1), "move", int64(0), float64(1), float64(2), float64(3), float64(0), "", ""},
			{int64(0), int64(2), "pull", int64(0), float64(10), float64(20), float64(0), float64(12), "11321", "first pack"},
			{int64(0), int64(3), "boss", int64(11520), float64(30), float64(40), float64(0), float64(30), "", ""},
		}}, nil
	case strings.Contains(query, "FROM `creature_template`"):
		if !strings.Contains(query, "`Classification`") {
			return nil, &mysql.MySQLError{Number: 1054, Message: "Unknown column in 'field list'"}
		}
		// the two literal 0 columns come back as integers, as MySQL sends them
		return &worldRows{cols: []string{"entry", "name", "0", "0", "Classification", "flags_extra"}, rows: [][]driver.Value{
			{int64(11321), "Searing Blade Cultist", int64(0), int64(0), int64(1), int64(0)},
			{int64(11520), "Taragaman the Hungerer", int64(0), int64(0), int64(3), int64(0)},
		}}, nil
	case strings.Contains(query, "FROM `creature`"):
		if !strings.Contains(query, "`MovementType`") {
			return nil, &mysql.MySQLError{Number: 1054, Message: "Unknown column in 'field list'"}
		}
		return &worldRows{cols: []string{"guid", "id", "position_x", "position_y", "position_z", "MovementType"}, rows: [][]driver.Value{
			{int64(5001), int64(11321), float64(11), float64(21), float64(0), int64(2)},
		}}, nil
	}
	return nil, &mysql.MySQLError{Number: 1146, Message: "Table doesn't exist"}
}

func (d *worldDriver) Open(string) (driver.Conn, error) { return worldConn{d}, nil }

var worldDriverSeq int

func openWorldDB(t *testing.T) (*sql.DB, *worldDriver) {
	t.Helper()
	d := &worldDriver{}
	worldDriverSeq++
	name := "plans-world-test-" + string(rune('a'+worldDriverSeq))
	sql.Register(name, d)
	db, err := sql.Open(name, "")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { db.Close() })
	return db, d
}

func countQueries(d *worldDriver, sub string) int {
	d.mu.Lock()
	defer d.mu.Unlock()
	n := 0
	for _, q := range d.queries {
		if strings.Contains(q, sub) {
			n++
		}
	}
	return n
}

// TestForeverSchemaRead: the creature reads use ForeverCore's columns once each: the rank comes from `Classification`, the patrol
// flag from `creature`.`MovementType`, and level and detection are 0 (unknown).
func TestForeverSchemaRead(t *testing.T) {
	db, drv := openWorldDB(t)
	p, err := Build(context.Background(), NewSQLSource(db), "ragefire_chasm")
	if err != nil {
		t.Fatalf("Build: %v", err)
	}
	if len(p.Steps) != 3 || p.Steps[2].N != "Taragaman the Hungerer" || p.Steps[1].N != "Searing Blade Cultist" {
		t.Fatalf("steps = %+v", p.Steps)
	}
	if len(p.Mobs) != 1 {
		t.Fatalf("mobs = %+v", p.Mobs)
	}
	m := p.Mobs[0]
	if m.E != 11321 || m.N != "Searing Blade Cultist" || m.Rank != 1 || !m.Patrol || m.Lvl != 0 || m.Det != 0 {
		t.Fatalf("mob = %+v, want rank 1 from Classification, patrol from MovementType, level and detection 0", m)
	}
	if countQueries(drv, "`Classification`") != 1 || countQueries(drv, "`MovementType`") != 1 {
		t.Fatalf("creature reads: %v", drv.queries)
	}
	// No Turtle spelling is ever sent.
	for _, col := range []string{"`level_max`", "`detection_range`", "`rank`", "`movement_type`"} {
		if countQueries(drv, col) != 0 {
			t.Fatalf("%s queried: %v", col, drv.queries)
		}
	}
}

// TestQueriesHaveNoLiterals: the SQL keeps its arguments as placeholders.
func TestQueriesHaveNoLiterals(t *testing.T) {
	for _, q := range []string{QueryPlan, QueryLegs, QuerySteps, QueryTemplates, QuerySpawns} {
		if strings.Contains(q, "'") {
			t.Fatalf("query contains a quoted literal: %s", q)
		}
	}
}

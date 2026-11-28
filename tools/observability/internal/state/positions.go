package state

import (
	"sort"

	"tortoise-observability/internal/model"
)

// MaxPositionRows caps one map feed. A 3D scene draws dots, not a census: the
// cap keeps a capital full of bots from turning one poll into a multi-megabyte
// answer. The rows that fit are the lowest guids, so the set stays put between
// polls instead of reshuffling as bots move.
const MaxPositionRows = 500

// MapPositions projects the last published roster onto one map (and, when
// instance is not nil, one instance copy). It reads the snapshot the world
// thread already produced for the dashboard: no world-thread work, no
// database, and only the matching rows are copied.
//
// A row with no instance field (a module older than the instance field) is
// read as the open world, the same fallback GroupDungeonRuns uses.
func (s *Store) MapPositions(mapID uint32, instance *uint32, limit int) model.MapPositions {
	if limit <= 0 || limit > MaxPositionRows {
		limit = MaxPositionRows
	}

	s.mu.RLock()
	defer s.mu.RUnlock()

	now := s.now()
	out := model.MapPositions{
		MapID: mapID,
		Limit: limit,
		Rows:  []model.MapPositionRow{},
	}
	if instance != nil {
		inst := *instance
		out.Instance = &inst
	}

	matched := make([]model.MapPositionRow, 0, len(s.bots))
	for _, entry := range s.bots {
		snap := entry.snap
		if snap.MapID != mapID {
			continue
		}
		if instance != nil && positionInstance(snap.Instance) != *instance {
			continue
		}
		matched = append(matched, positionRow(snap))
	}
	sort.Slice(matched, func(i, j int) bool { return matched[i].GUID < matched[j].GUID })

	out.Total = len(matched)
	out.Truncated = len(matched) > limit
	if out.Truncated {
		matched = matched[:limit]
	}
	out.Rows = matched

	out.Seq = s.lastSeq
	if !s.lastSnapshotAt.IsZero() {
		out.UpdatedAt = s.lastSnapshotAt.Unix()
		out.AgeMs = now.Sub(s.lastSnapshotAt).Milliseconds()
		if out.AgeMs < 0 {
			out.AgeMs = 0
		}
		out.RefreshMs = s.snapshotGap.Milliseconds()
	}
	out.Stale = s.lastSnapshotAt.IsZero() || now.Sub(s.lastSnapshotAt) > s.cfg.BotTTL
	return out
}

// positionInstance reads a roster row's instance copy; a module that does not
// report one is in the open world (0), as far as the feed can tell.
func positionInstance(instance *uint32) uint32 {
	if instance == nil {
		return 0
	}
	return *instance
}

// positionRow trims one roster row to the map feed's fields.
func positionRow(b model.BotSnapshot) model.MapPositionRow {
	return model.MapPositionRow{
		GUID:     b.GUID,
		Name:     b.Name,
		Surname:  b.Surname,
		Player:   b.Player,
		Kind:     b.Kind,
		Class:    b.Class,
		Role:     b.Role,
		Level:    b.Level,
		GroupID:  b.GroupID,
		HP:       b.HP,
		MaxHP:    b.MaxHP,
		X:        b.X,
		Y:        b.Y,
		Z:        b.Z,
		O:        b.O,
		Target:   b.Target,
		State:    b.State,
		SubGroup: b.SubGroup,
		Instance: b.Instance,
	}
}

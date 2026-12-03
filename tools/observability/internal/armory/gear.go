package armory

import (
	"tortoise-observability/internal/model"
)

// Equipment slots that carry no gear value: the shirt (EQUIPMENT_SLOT_BODY)
// and the tabard. Every other filled slot 0-18 counts, weapons/offhand/ranged
// included.
const (
	slotShirt  = 3
	slotTabard = 18
)

// GearRollup returns the equipped-gear summary the level bands and the Bots
// tab read. It is a diagnostic snapshot the daemon runs on a slow timer
// (minutes), never per tick.
func (s *Service) GearRollup() (map[uint32]model.BotGear, error) {
	return s.gearRollupForever()
}

// ExistingCharacters returns the guid of every character that still exists,
// so the activity rollup can forget the ones a pool reset deleted.
func (s *Service) ExistingCharacters() (map[uint32]struct{}, error) {
	rows, err := s.db.Query(`SELECT guid FROM characters WHERE deleteDate IS NULL`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()

	out := make(map[uint32]struct{})
	for rows.Next() {
		var guid uint32
		if err := rows.Scan(&guid); err != nil {
			return nil, err
		}
		out[guid] = struct{}{}
	}
	return out, rows.Err()
}

// CompletedQuestsRollup returns the lifetime completed quest count for every pool bot.
func (s *Service) CompletedQuestsRollup() (map[uint32]uint64, error) {
	return s.completedQuestsRollupForever()
}

// SpellsLearnedRollup returns the lifetime known spell count for every pool bot.
func (s *Service) SpellsLearnedRollup() (map[uint32]uint64, error) {
	return s.spellsLearnedRollupForever()
}

// OpenQuestsRollup returns the currently active (in progress or ready to hand in) quests for every pool bot.
func (s *Service) OpenQuestsRollup() (map[uint32][]uint32, error) {
	return s.openQuestsRollupForever()
}

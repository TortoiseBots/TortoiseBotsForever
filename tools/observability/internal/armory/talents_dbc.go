package armory

// Item enchantment names from the operator's own DBC files. Nothing else is
// read from DBC: spells, talents and skills come from the module's JSON
// catalogues.

import (
	"encoding/binary"
	"fmt"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
)

var (
	dbcMu           sync.Mutex
	dbcEnchantments = map[string]map[uint32]string{}
)

func loadDBCEnchantments(dir string) (map[uint32]string, error) {
	dbcMu.Lock()
	defer dbcMu.Unlock()
	if ench, ok := dbcEnchantments[dir]; ok {
		return ench, nil
	}
	raw, err := os.ReadFile(filepath.Join(dir, "SpellItemEnchantment.dbc"))
	if err != nil {
		return nil, err
	}
	if len(raw) < 20 {
		return nil, fmt.Errorf("SpellItemEnchantment.dbc too short")
	}
	nRec := binary.LittleEndian.Uint32(raw[4:8])
	recSize := binary.LittleEndian.Uint32(raw[12:16])
	if recSize < 56 || uint32(len(raw)) < 20+nRec*recSize {
		return nil, fmt.Errorf("SpellItemEnchantment.dbc truncated")
	}
	strBlock := raw[20+nRec*recSize:]
	ench := make(map[uint32]string, nRec)
	for i := uint32(0); i < nRec; i++ {
		off := 20 + i*recSize
		id := binary.LittleEndian.Uint32(raw[off : off+4])
		strOff := binary.LittleEndian.Uint32(raw[off+52 : off+56])
		s := strings.TrimSpace(dbcString(strBlock, strOff))
		if s != "" {
			ench[id] = s
		}
	}
	dbcEnchantments[dir] = ench
	return ench, nil
}

func dbcString(block []byte, off uint32) string {
	if int(off) >= len(block) {
		return ""
	}
	end := int(off)
	for end < len(block) && block[end] != 0 {
		end++
	}
	return string(block[off:end])
}

func (s *Service) parseEnchantments(raw string) []ItemEnchantmentInfo {
	raw = strings.TrimSpace(raw)
	if raw == "" {
		return nil
	}
	tokens := strings.Fields(raw)
	if len(tokens) < 3 {
		return nil
	}

	var enchMap map[uint32]string
	if s.cfg.DBCDir != "" {
		enchMap, _ = loadDBCEnchantments(s.cfg.DBCDir)
	}
	enchName := func(id uint32) string {
		if enchMap != nil && enchMap[id] != "" {
			return enchMap[id]
		}
		return s.cfg.Lookups.GetEnchant(id)
	}

	var result []ItemEnchantmentInfo

	// Slot 0: Permanent enchantment / armor kit (tokens 0, 1, 2)
	permID, _ := strconv.ParseUint(tokens[0], 10, 32)
	if permID > 0 {
		desc := enchName(uint32(permID))
		if desc == "" {
			desc = fmt.Sprintf("Enchantment #%d", permID)
		}
		result = append(result, ItemEnchantmentInfo{
			ID:          uint32(permID),
			Description: desc,
			Slot:        0,
		})
	}

	// Slot 1: Temporary enchantment / poison / stone / oil (tokens 3, 4, 5)
	if len(tokens) >= 6 {
		tempID, _ := strconv.ParseUint(tokens[3], 10, 32)
		if tempID > 0 {
			durationMs, _ := strconv.ParseUint(tokens[4], 10, 32)
			charges, _ := strconv.ParseUint(tokens[5], 10, 32)
			desc := enchName(uint32(tempID))
			if desc == "" {
				desc = fmt.Sprintf("Enhancement #%d", tempID)
			}
			result = append(result, ItemEnchantmentInfo{
				ID:          uint32(tempID),
				Description: desc,
				Slot:        1,
				Duration:    uint32(durationMs / 1000),
				Charges:     uint32(charges),
			})
		}
	}

	return result
}

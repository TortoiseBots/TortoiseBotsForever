package armory

import (
	"database/sql"
	"fmt"
	"strings"
	"time"

	_ "github.com/go-sql-driver/mysql"

	"tortoise-observability/internal/foreveritems"
)

type Config struct {
	DBHost     string
	DBPort     int
	DBUser     string
	DBPassword string
	CharDB     string
	WorldDB    string
	LogonDB    string
	// DBCDir optionally points at the operator's own extracted DBC files.
	// Only item enchantment names are read from them; the module's JSON
	// catalogues carry everything else.
	DBCDir string
	// Items holds the ForeverCore item catalog exported by TortoiseBots
	// (tortoisebots-items.json).
	Items   *foreveritems.Store
	Lookups *foreveritems.Lookups
	DataDir string
	ArtDir  string
	// LiveStats returns live character stats from BOT_STATS when fresh.
	LiveStats func(guid uint32) (CharacterStats, bool)
	// ForeverData holds spells, talents, skills and factions catalogs exported for ForeverCore.
	ForeverData *ForeverCatalog
	// LiveAuras returns active auras from BOT_STATS when fresh: [spellId, remaining_ms, stacks, positive].
	LiveAuras func(guid uint32) [][]int64
}

type Service struct {
	cfg Config
	db  *sql.DB
}

func NewService(cfg Config) (*Service, error) {
	dsn := fmt.Sprintf("%s:%s@tcp(%s:%d)/%s?timeout=5s&parseTime=false",
		cfg.DBUser, cfg.DBPassword, cfg.DBHost, cfg.DBPort, cfg.CharDB)

	db, err := sql.Open("mysql", dsn)
	if err != nil {
		return nil, fmt.Errorf("failed to open database: %w", err)
	}

	// Diagnostic tool, not a hot path.
	db.SetMaxOpenConns(5)
	db.SetMaxIdleConns(2)
	db.SetConnMaxLifetime(5 * time.Minute)

	return &Service{cfg: cfg, db: db}, nil
}

// botListLimit bounds one armory list response. The list holds every pool bot
// plus every player character, capped so a huge realm cannot make the page
// fetch an unbounded answer.
const botListLimit = 10000

// likeEscape guards the name search against callers smuggling % _ or \ into
// the match.
func likeEscape(s string) string {
	s = strings.ReplaceAll(s, `\`, `\\`)
	s = strings.ReplaceAll(s, `%`, `\%`)
	s = strings.ReplaceAll(s, `_`, `\_`)
	return s
}

func (s *Service) ListBots(query string) ([]BotSummary, error) {
	return s.listBotsForever(query)
}

// professionSkillIDs are the trade and secondary skills (core SharedDefines.h
// SKILL_*).
const professionSkillIDs = "129,164,165,171,182,185,186,197,202,333,356,393,755"

// resolveBotProfessions reads every character's profession skills in one
// single-table read (no join to characters), for the list column and filter.
func (s *Service) resolveBotProfessions(bots []BotSummary) {
	rows, err := s.db.Query("SELECT guid, skill, value, `max` FROM character_skills WHERE skill IN (" + professionSkillIDs + ")")
	if err != nil {
		return
	}
	defer rows.Close()
	byGUID := map[uint32][]SkillEntry{}
	for rows.Next() {
		var guid uint32
		var se SkillEntry
		if rows.Scan(&guid, &se.Skill, &se.Value, &se.Max) == nil {
			byGUID[guid] = append(byGUID[guid], se)
		}
	}
	for i := range bots {
		bots[i].Professions = byGUID[bots[i].GUID]
	}
}

// resolveBotGuilds names each character's guild from the database, so the
// list can filter by guild for offline bots too (live rows carry it as well).
// guild_member only holds guilded characters: one short read, no join to
// characters.
func (s *Service) resolveBotGuilds(bots []BotSummary) {
	rows, err := s.db.Query("SELECT gm.guid, g.name FROM guild_member gm JOIN guild g ON g.guildid = gm.guildid")
	if err != nil {
		return
	}
	defer rows.Close()
	byGUID := map[uint32]string{}
	for rows.Next() {
		var guid uint32
		var name string
		if rows.Scan(&guid, &name) == nil {
			byGUID[guid] = name
		}
	}
	for i := range bots {
		bots[i].Guild = byGUID[bots[i].GUID]
	}
}

// petAutocastOn is ACT_ENABLED in pet_spell.active (autocast on).
const petAutocastOn = 0xC1

func isMissingTable(err error) bool {
	if err == nil {
		return false
	}
	msg := err.Error()
	return strings.Contains(msg, "doesn't exist") || strings.Contains(msg, "does not exist") ||
		strings.Contains(msg, "Table") && strings.Contains(msg, "unknown")
}

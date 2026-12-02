package main

import (
	"net/http"
)

// corePorted says which parts of the dashboard the game core feeds. The Turtle module feeds everything. ForeverCore (the port)
// feeds the commander cards, the fight window of an unbound raid group (AiPlayerbot.ObservabilityRaids) and the boss tactic rows
// its five-man engine acts on, so the Raid coverage tab is fed; it runs no raid boss logic yet, so the Raids tab says so. The pages
// read this once and say so on the tabs it concerns instead of showing an empty list that looks like "nothing is happening".
type corePorted struct {
	Raids           bool `json:"raids"`            // raid groups run by the module's raid boss logic (the Raids tab's fights and bosses)
	Coverage        bool `json:"coverage"`         // the boss tactic rows the bots act on (the Raid coverage tab)
	CommanderOrders bool `json:"commander_orders"` // orders sent from a commander (the Commanders tab's order log and buttons)
	Combat          bool `json:"combat"`           // the live combat window on the Commanders card
}

type coreView struct {
	Core   string     `json:"core"`
	Ported corePorted `json:"ported"`
}

// coreInfo answers GET /api/v1/core for the daemon's -core flavour.
func coreInfo(core string) coreView {
	if core == "forever" {
		// The module ships the Ragefire Chasm and Wailing Caverns boss tactic rows and its five-man engine acts on them, so the
		// coverage view's rows are live there; raid bosses have no rows yet, which a map with no rows says on its own card.
		return coreView{Core: "forever", Ported: corePorted{Coverage: true, CommanderOrders: true, Combat: true}}
	}
	return coreView{Core: "turtle", Ported: corePorted{Raids: true, Coverage: true, CommanderOrders: true, Combat: true}}
}

func coreHandler(core string) http.HandlerFunc {
	view := coreInfo(core)
	return func(w http.ResponseWriter, r *http.Request) {
		writeJSON(w, view)
	}
}

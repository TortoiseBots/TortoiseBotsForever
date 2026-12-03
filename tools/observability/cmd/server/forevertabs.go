package main

import (
	"net/http"
)

// corePorted says which parts of the dashboard ForeverCore feeds. The port feeds the commander cards and the fight window of an
// unbound raid group (AiPlayerbot.ObservabilityRaids); it runs no raid boss logic yet, so the Raids tab says so. The pages read
// this once and say so on the tabs it concerns instead of showing an empty list that looks like "nothing is happening".
type corePorted struct {
	Raids           bool `json:"raids"`            // raid groups run by the module's raid boss logic (the Raids tab's fights and bosses)
	CommanderOrders bool `json:"commander_orders"` // orders sent from a commander (the Commanders tab's order log and buttons)
	Combat          bool `json:"combat"`           // the live combat window on the Commanders card
}

type coreView struct {
	Core   string     `json:"core"`
	Ported corePorted `json:"ported"`
}

// coreInfo answers GET /api/v1/core.
func coreInfo() coreView {
	return coreView{Core: "forever", Ported: corePorted{CommanderOrders: true, Combat: true}}
}

func coreHandler() http.HandlerFunc {
	view := coreInfo()
	return func(w http.ResponseWriter, r *http.Request) {
		writeJSON(w, view)
	}
}

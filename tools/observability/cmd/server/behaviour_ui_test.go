package main

import (
	"os"
	"strings"
	"testing"
)

// TestBehaviourUISection pins the Server tab's behaviour panels (#278): one
// section per group plus the far-off note, fed by the pushed SERVER_INFO (no
// extra request), and drawn in both server-panel branches.
func TestBehaviourUISection(t *testing.T) {
	raw, err := os.ReadFile("../../web/static/js/app.js")
	if err != nil {
		t.Fatalf("read app.js: %v", err)
	}
	js := string(raw)
	for _, want := range []string{
		"function behaviourSection(",
		"BOT BEHAVIOUR · DEATHS",
		"BOT BEHAVIOUR · TRIPS",
		"BOT BEHAVIOUR · ITEMS",
		"BOT BEHAVIOUR · FAR OFF",
		"far_below",
		"not possible on this build",
		"collecting (",
	} {
		if !strings.Contains(js, want) {
			t.Errorf("app.js does not contain %q", want)
		}
	}
	// The Turtle branch calls it inline; the Forever branches go through foreverBotsSections, which adds it directly.
	if n := strings.Count(js, "${behaviourSection(info.behaviour, num)}") + strings.Count(js, "+ behaviourSection(info.behaviour, num)"); n != 2 {
		t.Errorf("renderServerPanel draws the behaviour panels %d times, want 2", n)
	}
	// A group id or verdict arrives from the server: look it up in a Map, never index an object (Object.prototype
	// would answer), and leave the unknown-group title unescaped because settingsSection escapes it already.
	if !strings.Contains(js, "BEHAVIOUR_TITLES.get(group.id)") {
		t.Error("the behaviour group title is not a guarded lookup")
	}
	if !strings.Contains(js, "BEHAVIOUR_VERDICTS.get(k.verdict)") {
		t.Error("the behaviour verdict badge is not a guarded lookup")
	}
	if strings.Contains(js, "`BOT BEHAVIOUR · ${esc(") {
		t.Error("the unknown-group title is escaped twice")
	}
	diag := js[strings.Index(js, "function buildDiagReport()"):]
	if end := strings.Index(diag, "\n  function "); end >= 0 {
		diag = diag[:end]
	}
	if !strings.Contains(diag, "- behaviour:") || !strings.Contains(diag, "far_off=") {
		t.Error("the diagnostic report has no behaviour line")
	}
}

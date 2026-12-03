package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"strings"
	"testing"
)

func TestCoreInfo(t *testing.T) {
	rec := httptest.NewRecorder()
	coreHandler()(rec, httptest.NewRequest(http.MethodGet, "/api/v1/core", nil))
	if rec.Code != http.StatusOK {
		t.Fatalf("status %d", rec.Code)
	}
	var got, want any
	if err := json.Unmarshal(rec.Body.Bytes(), &got); err != nil {
		t.Fatalf("%v: %s", err, rec.Body.String())
	}
	_ = json.Unmarshal([]byte(`{"core":"forever","ported":{"raids":false,"commander_orders":true,"combat":true}}`), &want)
	g, _ := json.Marshal(got)
	w, _ := json.Marshal(want)
	if string(g) != string(w) {
		t.Errorf("got %s, want %s", g, w)
	}
}

// TestCoreRouteWired guards the route: behind the GM session like every API route.
func TestCoreRouteWired(t *testing.T) {
	src, err := os.ReadFile("main.go")
	if err != nil {
		t.Fatal(err)
	}
	if !strings.Contains(string(src), `mux.HandleFunc("GET /api/v1/core", requireAuth(coreHandler()))`) {
		t.Error("main.go does not serve GET /api/v1/core behind requireAuth")
	}
}

package main

import (
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestAppAPI(t *testing.T) {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "roms"), 0o755)
	os.WriteFile(filepath.Join(dir, "roms", "jeu.gba"), []byte("x"), 0o644)
	a := &App{dir: dir, offline: true, social: newSocial(nil), phase: "horsligne"}
	started := ""
	a.launch = func(app *App, file, join string) error { started = file; return nil }
	srv := httptest.NewServer(a.handler())
	defer srv.Close()

	var st stateJSON
	r, _ := http.Get(srv.URL + "/api/state")
	json.NewDecoder(r.Body).Decode(&st)
	if len(st.Games) != 1 || st.Games[0].File != "jeu.gba" || st.Phase != "horsligne" {
		t.Fatalf("state %+v", st)
	}
	post := func(path, body, ctype string) map[string]any {
		r, err := http.Post(srv.URL+path, ctype, strings.NewReader(body))
		if err != nil {
			t.Fatal(err)
		}
		if r.StatusCode != 200 {
			return map[string]any{"status": r.StatusCode}
		}
		m := map[string]any{}
		json.NewDecoder(r.Body).Decode(&m)
		return m
	}
	// another site's form can't start a game
	if m := post("/api/play", `{"file":"jeu.gba"}`, "text/plain"); m["status"] != 405 || started != "" {
		t.Fatalf("plain post %v %q", m, started)
	}
	if m := post("/api/play", `{"file":"../x.gba"}`, "application/json"); m["error"] == nil {
		t.Fatalf("path accepted %v", m)
	}
	if m := post("/api/play", `{"file":"jeu.gba"}`, "application/json"); m["error"] != nil || started != "jeu.gba" {
		t.Fatalf("play %v %q", m, started)
	}
	if m := post("/api/play", `{"file":"jeu.gba"}`, "application/json"); m["error"] == nil {
		t.Fatalf("second game started %v", m)
	}
	if r, _ := http.Get(srv.URL + "/"); r.StatusCode != 200 {
		t.Fatalf("page %d", r.StatusCode)
	}
	// the bank and the Pokédex: from the cloud, so nothing while offline, said why
	var c map[string]any
	r, _ = http.Get(srv.URL + "/api/collection")
	json.NewDecoder(r.Body).Decode(&c)
	if c["bank"] != nil || c["error"] == nil {
		t.Fatalf("collection offline %v", c)
	}
	a.mu.Lock()
	a.account = &Account{UID: "u"}
	a.mu.Unlock()
	a.fetchCollection = func(*Account) ([]byte, []byte, error) {
		return []byte(`{"entries":[{"id":"x"}]}`), []byte(`{"games":[]}`), nil
	}
	r, _ = http.Get(srv.URL + "/api/collection")
	c = nil
	json.NewDecoder(r.Body).Decode(&c)
	if b, ok := c["bank"].(map[string]any); !ok || len(b["entries"].([]any)) != 1 {
		t.Fatalf("collection %v", c)
	}
	if lib := loadPlayed(dir); lib["jeu.gba"] == 0 {
		t.Fatal("not marked played")
	}
}

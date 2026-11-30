package main

import (
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestTitles(t *testing.T) {
	for in, want := range map[string]string{"Pokémon Emerald": "Émeraude", "Pokémon FireRed": "Rouge Feu", "Pokémon Unbound": "Unbound",
		"Pokémon Black 2": "Noire 2", "Pokémon Gold": "Or"} {
		if got := shortTitle(in); got != want {
			t.Errorf("%s: %s, want %s", in, got, want)
		}
	}
	if got := fileTitle("Pokemon - Version Emeraude (France).gba"); got != "Version Emeraude" {
		t.Errorf("file title %q", got)
	}
}

func TestLibrary(t *testing.T) {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "roms"), 0o755)
	os.MkdirAll(filepath.Join(dir, "saves"), 0o755)
	os.WriteFile(filepath.Join(dir, "roms", "a.gba"), []byte("x"), 0o644)
	os.WriteFile(filepath.Join(dir, "roms", "b.nds"), []byte("y"), 0o644)
	os.WriteFile(filepath.Join(dir, "roms", "notes.txt"), []byte("z"), 0o644)
	os.WriteFile(filepath.Join(dir, "saves", "a.sav"), []byte("s"), 0o644)
	markPlayed(dir, "b.nds", time.Now().Add(time.Hour))
	lib := library(dir)
	if len(lib) != 2 || lib[0].File != "b.nds" || lib[0].Console != "DS" || lib[1].Saved == 0 {
		t.Fatalf("%+v", lib)
	}
}

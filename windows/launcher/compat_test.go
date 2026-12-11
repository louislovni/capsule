package main

import (
	"crypto/sha1"
	"encoding/hex"
	"os"
	"path/filepath"
	"testing"
)

// The player's games: an official cart recognised by its header, a hack by its SHA-1, an unknown file.
func TestIdentifyRoms(t *testing.T) {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "roms"), 0o755)
	cart := make([]byte, 0x400)
	copy(cart[0xAC:], "BPRE")
	cart[0xBC] = 1
	os.WriteFile(filepath.Join(dir, "roms", "FireRed.gba"), cart, 0o644)
	hack := []byte("a hack's bytes")
	os.WriteFile(filepath.Join(dir, "roms", "Hack.gba"), hack, 0o644)
	os.WriteFile(filepath.Join(dir, "roms", "Other.gba"), []byte("other"), 0o644)
	sum := sha1.Sum(hack)
	list := `{"games": [
	 {"title": "Pokémon FireRed", "console": "GBA", "kind": "official", "version": "", "code": "BPRE", "revisions": [0, 1],
	  "sha1": [], "companion": true, "assistant": true, "bank": "yes"},
	 {"title": "Pokémon Hack", "console": "GBA", "kind": "hack", "version": "1.0", "sha1": ["` + hex.EncodeToString(sum[:]) + `"],
	  "companion": false, "assistant": true, "bank": "likely", "base": {"code": "BPRE", "rev": 0, "title": "Pokémon FireRed (USA)"}}
	]}`
	os.WriteFile(filepath.Join(dir, "compat.json"), []byte(list), 0o644)
	_, games, owned, err := identifyRoms(dir)
	if err != nil {
		t.Fatal(err)
	}
	got := map[string]string{}
	for _, m := range games {
		if m.match != nil {
			got[m.file] = m.match.Title
		} else {
			got[m.file] = ""
		}
	}
	if got["FireRed.gba"] != "Pokémon FireRed" || got["Hack.gba"] != "Pokémon Hack" || got["Other.gba"] != "" || len(got) != 3 {
		t.Errorf("games: %v", got)
	}
	if len(owned) != 1 || owned[0].code != "BPRE" || owned[0].rev != 1 {
		t.Errorf("owned: %+v", owned)
	}
	if _, err := os.Stat(filepath.Join(dir, "capsule", "sha1.json")); err != nil {
		t.Errorf("the SHA-1s aren't kept: %v", err)
	}
}

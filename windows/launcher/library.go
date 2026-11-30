package main

// The home screen's library (ui_windows.go): the player's games in the roms folder, named as the iPhone app names them
// (compat.json's title in French, else the file's name tidied), each with its save's time, when it was last played
// from here and the colours of its card - the same on every platform, so it is tested on Linux.

import (
	"encoding/json"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"time"
)

type libGame struct {
	File      string `json:"file"`
	Title     string `json:"title"`     // "Émeraude", "Unbound"
	FullTitle string `json:"fullTitle"` // "Pokémon Émeraude"
	Console   string `json:"console"`   // GBA, GB, DS
	Kind      string `json:"kind"`      // "Jeu GBA", "Hack GBA", "Jeu inconnu"
	Companion bool   `json:"companion"`
	Bank      bool   `json:"bank"`
	Sha1      string `json:"sha1"`
	Saved     int64  `json:"saved"`  // the save's time (Unix seconds), 0 = none yet
	Played    int64  `json:"played"` // last started from here, 0 = never
	Theme     string `json:"theme"`  // the card's gradient (CSS)
}

// French names for the official games (compat.json is in English, as the carts' own English titles).
var frenchTitles = []struct{ en, fr string }{
	{"FireRed", "Rouge Feu"}, {"LeafGreen", "Vert Feuille"}, {"HeartGold", "HeartGold"}, {"SoulSilver", "SoulSilver"},
	{"Black 2", "Noire 2"}, {"White 2", "Blanche 2"}, {"Emerald", "Émeraude"}, {"Ruby", "Rubis"}, {"Sapphire", "Saphir"},
	{"Gold", "Or"}, {"Silver", "Argent"}, {"Crystal", "Cristal"}, {"Red", "Rouge"}, {"Blue", "Bleue"}, {"Yellow", "Jaune"},
	{"Diamond", "Diamant"}, {"Pearl", "Perle"}, {"Platinum", "Platine"}, {"Black", "Noire"}, {"White", "Blanche"},
}

// shortTitle: "Pokémon Emerald" -> "Émeraude", "Pokémon Unbound" -> "Unbound"; a title without "Pokémon" stays.
func shortTitle(title string) string {
	t := strings.TrimSpace(title)
	for _, p := range []string{"Pokémon ", "Pokemon ", "POKéMON ", "POKEMON "} {
		t = strings.TrimPrefix(t, p)
	}
	for _, v := range []string{" Version", " version"} {
		t = strings.TrimSuffix(t, v)
	}
	for _, f := range frenchTitles {
		if t == f.en {
			return f.fr
		}
	}
	return t
}

var fileNoise = regexp.MustCompile(`\s*[\(\[][^\)\]]*[\)\]]`)

// fileTitle: a ROM's file name tidied ("Pokemon - Version Emeraude (France).gba" -> "Version Emeraude").
func fileTitle(file string) string {
	t := strings.TrimSuffix(file, filepath.Ext(file))
	t = fileNoise.ReplaceAllString(t, "")
	t = strings.NewReplacer("_", " ", ".", " ").Replace(t)
	for _, p := range []string{"Pokemon - ", "Pokémon - ", "Pokemon ", "Pokémon "} {
		if len(t) > len(p) && strings.EqualFold(t[:len(p)], p) {
			t = t[len(p):]
		}
	}
	t = strings.Join(strings.Fields(t), " ")
	if t == "" {
		return file
	}
	return t
}

// gameTheme: the card's colours from the game's name - each game its own, as the iPhone tints with the game.
func gameTheme(title string) string {
	t := strings.ToLower(title)
	pick := func(keys ...string) bool {
		for _, k := range keys {
			if strings.Contains(t, k) {
				return true
			}
		}
		return false
	}
	g := func(a, b, c, d string) string {
		return "linear-gradient(135deg, " + a + " 0%, " + b + " 35%, " + c + " 70%, " + d + " 100%)"
	}
	switch {
	case pick("émeraude", "emeraude", "emerald", "vert feuille", "leafgreen", "vert"):
		return g("#d4efdc", "#8fd0b0", "#b9d6e8", "#d9f0de")
	case pick("rouge feu", "firered", "rubis", "ruby", "rouge", "red"):
		return g("#f6dcc2", "#eca176", "#e8c0b4", "#f3cfa6")
	case pick("saphir", "sapphire", "bleu", "blue", "cristal", "crystal", "aqua"):
		return g("#dce8f7", "#9fc0e8", "#c2c6ea", "#e0ecf8")
	case pick("unbound", "glace", "ice"):
		return g("#e3e9f6", "#aebfe6", "#c8b4e0", "#e4ecf8")
	case t == "or" || strings.HasPrefix(t, "or ") || pick("gold", "heartgold", "jaune", "yellow"):
		return g("#fbf0cc", "#ecc977", "#e7c3a0", "#f7e6b4")
	case pick("argent", "silver", "soulsilver", "platine", "platinum"):
		return g("#eceef2", "#c3c8d6", "#c9bfdc", "#e8eaf0")
	case pick("noire", "black", "blanche", "white"):
		return g("#e2e0dd", "#b2aca6", "#c9b8c8", "#dedad6")
	case pick("diamant", "diamond", "perle", "pearl"):
		return g("#e6e8f6", "#b8bde8", "#e4c3d8", "#eceaf6")
	default:
		return g("#f0e6d8", "#d8bf99", "#c2b6d8", "#efe2cf")
	}
}

func consoleOf(file string) string {
	switch strings.ToLower(filepath.Ext(file)) {
	case ".nds":
		return "DS"
	case ".gb", ".gbc":
		return "GB"
	default:
		return "GBA"
	}
}

func playedPath(dir string) string { return filepath.Join(dir, "capsule", "joues.json") }

func loadPlayed(dir string) map[string]int64 {
	m := map[string]int64{}
	if b, err := os.ReadFile(playedPath(dir)); err == nil {
		json.Unmarshal(b, &m)
	}
	return m
}

// markPlayed: the game was started now (the home screen's "Reprendre" is the last one).
func markPlayed(dir, file string, at time.Time) {
	m := loadPlayed(dir)
	m[file] = at.Unix()
	os.MkdirAll(filepath.Dir(playedPath(dir)), 0o755)
	if b, err := json.Marshal(m); err == nil {
		os.WriteFile(playedPath(dir), b, 0o644)
	}
}

// library: the games in roms, the last played (or else the last saved) first, then by name.
func library(dir string) []libGame {
	var out []libGame
	_, games, _, err := identifyRoms(dir)
	if err != nil { // no compat.json: the files alone
		entries, _ := os.ReadDir(filepath.Join(dir, "roms"))
		for _, e := range entries {
			if !e.IsDir() && romExts[strings.ToLower(filepath.Ext(e.Name()))] {
				games = append(games, romMatch{file: e.Name()})
			}
		}
	}
	played := loadPlayed(dir)
	for _, m := range games {
		g := libGame{File: m.file, Console: consoleOf(m.file), Sha1: m.sha, Played: played[m.file]}
		if m.match != nil {
			g.FullTitle = m.match.Title
			for _, f := range frenchTitles {
				if strings.HasSuffix(m.match.Title, " "+f.en) {
					g.FullTitle = strings.TrimSuffix(m.match.Title, f.en) + f.fr
				}
			}
			g.Title = shortTitle(m.match.Title)
			if m.match.Console != "" {
				g.Console = m.match.Console
			}
			kind := "Jeu "
			if m.match.Kind == "hack" {
				kind = "Hack "
			}
			g.Kind = kind + g.Console
			g.Companion = m.match.Companion
			g.Bank = m.match.Bank == "yes"
		} else {
			g.Title = fileTitle(m.file)
			g.FullTitle = g.Title
			g.Kind = "Jeu " + g.Console
		}
		stem := strings.TrimSuffix(m.file, filepath.Ext(m.file))
		if info, err := os.Stat(filepath.Join(dir, "saves", stem+".sav")); err == nil {
			g.Saved = info.ModTime().Unix()
		}
		g.Theme = gameTheme(g.Title + " " + m.file)
		out = append(out, g)
	}
	sort.SliceStable(out, func(i, j int) bool {
		a, b := max(out[i].Played, out[i].Saved), max(out[j].Played, out[j].Saved)
		if a != b {
			return a > b
		}
		return strings.ToLower(out[i].Title) < strings.ToLower(out[j].Title)
	})
	return out
}

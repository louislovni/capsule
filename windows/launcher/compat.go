package main

// COMPATIBLE GAMES on PC: the iPhone app's list (App/Library/compat.json, shipped beside Capsule.exe) against the
// player's games, recognised by their SHA-1 (kept per file version in capsule/sha1.json) or, for an official cart of its
// own size, by its header. Titles and checksums only, never where to get a game.

import (
	"crypto/sha1"
	"encoding/hex"
	"encoding/json"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strings"
)

type compatBase struct {
	Code     *string `json:"code"`
	Rev      *int    `json:"rev"`
	Official *string `json:"official"`
	Title    string  `json:"title"`
}

type compatGame struct {
	Title      string      `json:"title"`
	Console    string      `json:"console"`
	Kind       string      `json:"kind"`
	Version    string      `json:"version"`
	Code       *string     `json:"code"`
	Revisions  []int       `json:"revisions"`
	Sha1       []string    `json:"sha1"`
	Companion  bool        `json:"companion"`
	Assistant  bool        `json:"assistant"`
	Bank       string      `json:"bank"`
	Unverified bool        `json:"unverified"`
	Note       *string     `json:"note"`
	Base       *compatBase `json:"base"`
}

type compatOwned struct {
	code  string
	rev   int
	title string
}

func (g compatGame) name() string {
	if g.Version != "" {
		return g.Title + " (" + g.Version + ")"
	}
	return g.Title
}

// romHeader: the cart's code and revision (GBA at 0xAC / 0xBC, DS at 0x0C / 0x1E); ok false for anything else.
func romHeader(path string) (code string, rev int, ok bool) {
	ext := strings.ToLower(filepath.Ext(path))
	at, r := -1, -1
	switch ext {
	case ".nds":
		at, r = 0x0C, 0x1E
	case ".gba":
		at, r = 0xAC, 0xBC
	default:
		return "", 0, false
	}
	f, err := os.Open(path)
	if err != nil {
		return "", 0, false
	}
	defer f.Close()
	head := make([]byte, 0x200)
	if _, err := io.ReadFull(f, head); err != nil {
		return "", 0, false
	}
	return string(head[at : at+4]), int(head[r]), true
}

func fileSha1(path string) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h := sha1.New()
	if _, err := io.Copy(h, f); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

// clean: no tab or new line inside a row, and the accents the game's font lacks (it has é) as their plain letter.
func clean(s string) string {
	return strings.NewReplacer("\t", " ", "\n", " ", "\r", " ",
		"à", "a", "â", "a", "ä", "a", "è", "e", "ê", "e", "ë", "e", "î", "i", "ï", "i", "ô", "o", "ö", "o",
		"ù", "u", "û", "u", "ü", "u", "ç", "c", "À", "A", "É", "E", "È", "E", "Ê", "E", "Ç", "C").Replace(s)
}

// romMatch: one of the player's games, recognised or not.
type romMatch struct {
	file  string
	match *compatGame
	sha   string
}

// identifyRoms: compat.json beside Capsule.exe, the player's games (roms, by name) with what each is, and the official
// carts they own (a hack's base game). The SHA-1s are kept per file version in capsule/sha1.json.
func identifyRoms(dir string) ([]compatGame, []romMatch, []compatOwned, error) {
	data, err := os.ReadFile(filepath.Join(dir, "compat.json"))
	if err != nil {
		return nil, nil, nil, err
	}
	var file struct {
		Games []compatGame `json:"games"`
	}
	if err := json.Unmarshal(data, &file); err != nil {
		return nil, nil, nil, err
	}
	cachePath := filepath.Join(dir, "capsule", "sha1.json")
	cache := loadManifest(cachePath)
	changed := false

	var games []romMatch
	var owned []compatOwned
	entries, _ := os.ReadDir(filepath.Join(dir, "roms"))
	sort.Slice(entries, func(i, j int) bool { return strings.ToLower(entries[i].Name()) < strings.ToLower(entries[j].Name()) })
	for _, e := range entries {
		info, err := e.Info()
		if !e.IsDir() && err == nil && threeDSExts[strings.ToLower(filepath.Ext(e.Name()))] {
			games = append(games, romMatch{file: e.Name()})
			continue
		}
		if e.IsDir() || err != nil || !romExts[strings.ToLower(filepath.Ext(e.Name()))] {
			continue
		}
		path := filepath.Join(dir, "roms", e.Name())
		stamp := fmt.Sprintf("%s|%d|%d", e.Name(), info.Size(), info.ModTime().Unix())
		sha := cache[stamp]
		if sha == "" {
			if sha, err = fileSha1(path); err != nil {
				continue
			}
			cache[stamp] = sha
			changed = true
		}
		var match *compatGame
		for i := range file.Games {
			for _, s := range file.Games[i].Sha1 {
				if s == sha {
					match = &file.Games[i]
				}
			}
			if match != nil {
				break
			}
		}
		code, rev, ok := romHeader(path)
		// A hack keeps its base game's header: only an official cart's own size counts as that cart.
		if match == nil && ok && (strings.EqualFold(filepath.Ext(path), ".nds") || info.Size() <= 16<<20) {
			for i := range file.Games {
				g := &file.Games[i]
				if g.Kind != "official" || g.Code == nil || *g.Code != code {
					continue
				}
				in := g.Revisions == nil
				for _, r := range g.Revisions {
					in = in || r == rev
				}
				if in {
					match = g
					break
				}
			}
		}
		if match != nil && match.Kind == "official" {
			owned = append(owned, compatOwned{code: code, rev: rev, title: match.Title})
		}
		games = append(games, romMatch{e.Name(), match, sha})
	}
	if changed {
		os.MkdirAll(filepath.Dir(cachePath), 0o755)
		if b, err := json.Marshal(cache); err == nil {
			os.WriteFile(cachePath, b, 0o644)
		}
	}
	return file.Games, games, owned, nil
}

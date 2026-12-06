package main

import "encoding/json"

// coopLink: Capsule's co-op (JOUER ENSEMBLE: windows/coop_pc.c, as pokedaisy.exe has it) for the game played in this
// window: built into capsule_bridge.dll (coop_windows.go), none elsewhere. All its calls on the player's thread.
type coopLink interface {
	poll()                    // every loop: sockets, discovery, the links
	afterRun()                // after each frame the core ran: the presence out, the partners' in
	notice() string           // a notice to show, once ("" none)
	offered() bool            // the game can play together
	menuRow() string          // its menu's row ("JOUER ENSEMBLE", "...  CONNECTE")
	page() (string, []string) // its page: title and rows
	pick(row int) bool        // a row picked; true = the page closes
	code(text string)         // a room's code typed in (its "Rejoindre avec un code" row)
	left()                    // the page closed (an open invite closes)
	end()                     // the game closing
}

// coopView: what the page's "Jouer ensemble" panel shows ("c <json>" to the page).
type coopView struct {
	Offered bool     `json:"offered"`
	Row     string   `json:"row"`
	Open    bool     `json:"open"`
	Title   string   `json:"title,omitempty"`
	Rows    []string `json:"rows,omitempty"`
}

func (v coopView) note() string {
	b, _ := json.Marshal(v)
	return "c " + string(b)
}

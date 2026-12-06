package main

// Friends for the game on the PC, as on iPhone (App/Online/Social.swift) and Android (Friends.kt), in the same
// Firestore documents: presence/UID (online, on what game, the co-op key), friendships, joins/ID (asking a friend to
// join their game). pokedaisy.exe speaks to this through the bridge's "s" channel, a line at a time:
//
//	game -> here:  g <rom sha1>\t<co-op key>\t<title>   the game being played (empty fields: none)
//	               f                                    the friends, please
//	               r <uid>\t<this save's partner key>   ask that friend to join their game
//	               a <join id>\t<1|0>                   the answer to a request
//	               k <key>                              a room's code at the relay for this device's key
//	               q <code>                             the key a room's code stands for
//	here -> game:  A <0|1>                              signed in or not
//	               F <uid>\t<name>\t<online>\t<playing>\t<game>\t<rom>\t<key> ... then "F."
//	               R wait|ok <key> <already>|no <text>  the request's progress
//	               J <id>\t<name>\t<game>\t<key>\t<already>   a friend asking to join
//	               K <code>|-                           the room's code (- none: the relay didn't answer)
//	               Q <key>|-|!                          the code's key (- unknown or expired, ! the relay didn't answer)

import (
	"bufio"
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"sort"
	"strings"
	"sync"
	"time"
)

type Social struct {
	account *Account
	mu      sync.Mutex
	name    string
	// the game being played
	rom, key, title string
	playing         bool
	out             net.Conn
	onAssist        func(json []byte) // the game's companion data (relay.go's "i"), to Capsule's window
	answered        map[string]bool
	shown           map[string]bool
}

func newSocial(account *Account) *Social {
	return &Social{account: account, answered: map[string]bool{}, shown: map[string]bool{}}
}

// root: documents anywhere in the database (not under users/UID).
func (s *Social) db() store { return store{account: s.account, root: ""} }

func (s *Social) send(format string, args ...any) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.out != nil {
		fmt.Fprintf(s.out, format+"\n", args...)
	}
}

func oneLine(v string) string { return strings.NewReplacer("\t", " ", "\n", " ").Replace(v) }

func (s *Social) serve(local net.Conn, r *bufio.Reader) {
	s.mu.Lock()
	if s.out != nil {
		s.out.Close()
	}
	s.out = local
	s.mu.Unlock()
	signedIn := s.account != nil
	if signedIn {
		s.send("A 1")
	} else {
		s.send("A 0")
	}
	stop := make(chan struct{})
	if signedIn {
		go s.loop(stop)
	}
	for {
		line, err := r.ReadString('\n')
		if err != nil {
			break
		}
		line = strings.TrimRight(line, "\r\n")
		if len(line) < 1 {
			continue
		}
		arg := strings.TrimSpace(line[1:])
		switch line[0] {
		case 'g':
			f := strings.SplitN(arg, "\t", 3)
			for len(f) < 3 {
				f = append(f, "")
			}
			s.mu.Lock()
			s.rom, s.key, s.title, s.playing = strings.ToLower(f[0]), f[1], f[2], f[2] != ""
			s.mu.Unlock()
			if signedIn {
				go s.presence(true)
			}
		case 'f':
			if signedIn {
				go s.friends()
			} else {
				s.send("F.")
			}
		case 'r':
			f := strings.SplitN(arg, "\t", 2)
			for len(f) < 2 {
				f = append(f, "")
			}
			if signedIn {
				go s.ask(f[0], f[1])
			} else {
				s.send("R no Connecte-toi a ton compte au lancement de Capsule")
			}
		case 'k': // a room's code at the relay, for this key (no account needed)
			go func(key string) {
				if code := relayCode(key); code != "" {
					s.send("K %s", code)
				} else {
					s.send("K -")
				}
			}(arg)
		case 'q': // the key a typed room code stands for
			go func(code string) {
				key, ok := relayKey(code)
				switch {
				case !ok:
					s.send("Q !")
				case key == "":
					s.send("Q -")
				default:
					s.send("Q %s", key)
				}
			}(arg)
		case 'a':
			f := strings.SplitN(arg, "\t", 2)
			if len(f) == 2 && signedIn {
				s.mu.Lock()
				s.answered[f[0]] = true
				s.mu.Unlock()
				go s.answer(f[0], f[1] == "1")
			}
		}
	}
	close(stop)
	s.mu.Lock()
	if s.out == local {
		s.out = nil
		s.playing = false
	}
	s.mu.Unlock()
	local.Close()
	if signedIn {
		s.presence(false)
	}
}

// loop: the presence every minute, the requests to join every 5 seconds while a co-op game is played.
func (s *Social) loop(stop chan struct{}) {
	beat := time.NewTicker(60 * time.Second)
	poll := time.NewTicker(5 * time.Second)
	defer beat.Stop()
	defer poll.Stop()
	if p, err := s.db().get("profiles/" + s.account.UID); err == nil && p != nil {
		s.name = p.str("name")
	}
	s.presence(true)
	for {
		select {
		case <-stop:
			return
		case <-beat.C:
			s.presence(true)
		case <-poll.C:
			s.incoming()
		}
	}
}

func sv(v string) map[string]any { return map[string]any{"stringValue": v} }
func bv(v bool) map[string]any   { return map[string]any{"booleanValue": v} }
func tv(t time.Time) map[string]any {
	return map[string]any{"timestampValue": t.UTC().Format("2006-01-02T15:04:05.000Z")}
}
func av(v ...string) map[string]any {
	values := []any{}
	for _, x := range v {
		values = append(values, sv(x))
	}
	return map[string]any{"arrayValue": map[string]any{"values": values}}
}

func (s *Social) presence(online bool) {
	s.mu.Lock()
	at := time.Now()
	if !online {
		at = at.Add(-time.Hour)
	}
	fields := map[string]any{
		"name": sv(s.name), "at": tv(at), "game": sv(s.title), "console": sv(map[bool]string{true: "PC"}[s.playing]),
		"rom": sv(s.rom), "coopKey": sv(s.key), "playing": bv(s.playing),
	}
	s.mu.Unlock()
	s.db().set("presence/"+s.account.UID, fields)
}

// arrayContains: the documents of collection whose array field holds value.
func (s *Social) arrayContains(collection, field, value string) ([]doc, error) {
	token, err := s.account.Token()
	if err != nil {
		return nil, err
	}
	body := map[string]any{"structuredQuery": map[string]any{
		"from":  []any{map[string]any{"collectionId": collection}},
		"where": map[string]any{"fieldFilter": map[string]any{"field": map[string]any{"fieldPath": field}, "op": "ARRAY_CONTAINS", "value": sv(value)}},
		"limit": 100,
	}}
	var rows []struct {
		Document *rawDoc `json:"document"`
	}
	req := jsonRequest("POST", firestoreHost+"/v1/projects/"+projectID+"/databases/(default)/documents:runQuery", body)
	req.Header.Set("Authorization", "Bearer "+token)
	if err := do(req, &rows); err != nil {
		return nil, err
	}
	var docs []doc
	for _, r := range rows {
		if r.Document != nil {
			docs = append(docs, toDoc(*r.Document))
		}
	}
	return docs, nil
}

type friendInfo struct {
	uid, name, pair string
	online, playing bool
	game, rom, key  string
}

func (s *Social) friendList() []friendInfo {
	me := s.account.UID
	rows, err := s.arrayContains("friendships", "members", me)
	if err != nil {
		return nil
	}
	var list []friendInfo
	for _, d := range rows {
		if !boolOf(d, "accepted") {
			continue
		}
		other := ""
		for _, m := range listOf(d, "members") {
			if m != me {
				other = m
			}
		}
		if other == "" {
			continue
		}
		f := friendInfo{uid: other, name: mapStr(d, "names", other), pair: d.id}
		if p, err := s.db().get("presence/" + other); err == nil && p != nil {
			f.online = time.Since(p.time("at")) < 150*time.Second
			f.playing = boolOf(*p, "playing")
			f.game, f.rom, f.key = p.str("game"), strings.ToLower(p.str("rom")), p.str("coopKey")
		}
		list = append(list, f)
	}
	sort.Slice(list, func(i, j int) bool {
		if list[i].online != list[j].online {
			return list[i].online
		}
		return strings.ToLower(list[i].name) < strings.ToLower(list[j].name)
	})
	return list
}

func (s *Social) friends() {
	for _, f := range s.friendList() {
		s.send("F %s\t%s\t%d\t%d\t%s\t%s\t%s", f.uid, oneLine(f.name), b2i(f.online), b2i(f.playing), oneLine(f.game), f.rom, f.key)
	}
	s.send("F.")
}

func b2i(b bool) int {
	if b {
		return 1
	}
	return 0
}

// ask: a request to join friend uid's game, and its answer (two minutes at most).
func (s *Social) ask(uid, partner string) {
	var friend *friendInfo
	for _, f := range s.friendList() {
		if f.uid == uid {
			f := f
			friend = &f
		}
	}
	s.mu.Lock()
	rom, key, title := s.rom, s.key, s.title
	s.mu.Unlock()
	switch {
	case friend == nil || !friend.online || !friend.playing || friend.key == "":
		s.send("R no Cet ami ne joue pas a un jeu pour jouer ensemble")
		return
	case friend.rom != rom:
		s.send("R no Pas le meme jeu que %s", oneLine(friend.name))
		return
	case partner == "full":
		s.send("R no Ta partie a deja 3 partenaires (4 joueurs au plus)")
		return
	case partner != "" && partner != friend.key:
		s.send("R no Ta partie a deja un autre partenaire")
		return
	}
	already := partner == friend.key
	me := s.account.UID
	var made rawDoc
	err := s.db().request("POST", "joins", map[string]any{"fields": map[string]any{
		"from": sv(me), "to": sv(uid), "members": av(me, uid), "pair": sv(friend.pair), "fromName": sv(s.name),
		"fromKey": sv(key), "game": sv(title), "rom": sv(friend.rom), "already": bv(already), "status": sv("asked"),
		"at": tv(time.Now()),
	}}, &made)
	if err != nil {
		s.send("R no La demande n'est pas partie")
		return
	}
	id := toDoc(made).id
	s.send("R wait")
	for i := 0; i < 60; i++ {
		time.Sleep(2 * time.Second)
		d, err := s.db().get("joins/" + id)
		if err != nil || d == nil {
			continue
		}
		switch d.str("status") {
		case "accepted":
			s.db().delete("joins/" + id)
			s.send("R ok %s %d", friend.key, b2i(already))
			return
		case "declined":
			s.db().delete("joins/" + id)
			s.send("R no %s a refuse", oneLine(friend.name))
			return
		}
	}
	s.db().delete("joins/" + id)
	s.send("R no %s n'a pas repondu", oneLine(friend.name))
}

func (s *Social) incoming() {
	s.mu.Lock()
	rom := s.rom
	s.mu.Unlock()
	if rom == "" {
		return
	}
	me := s.account.UID
	rows, err := s.arrayContains("joins", "members", me)
	if err != nil {
		return
	}
	for _, d := range rows {
		s.mu.Lock()
		skip := s.answered[d.id] || s.shown[d.id]
		s.mu.Unlock()
		if skip || d.str("to") != me || d.str("status") != "asked" || time.Since(d.time("at")) > 2*time.Minute ||
			strings.ToLower(d.str("rom")) != rom {
			continue
		}
		s.mu.Lock()
		s.shown[d.id] = true
		s.mu.Unlock()
		s.send("J %s\t%s\t%s\t%s\t%d", d.id, oneLine(d.str("fromName")), oneLine(d.str("game")), d.str("fromKey"), b2i(boolOf(d, "already")))
		return
	}
}

func (s *Social) answer(id string, accept bool) {
	status := "declined"
	if accept {
		status = "accepted"
	}
	s.db().request("PATCH", "joins/"+id+"?updateMask.fieldPaths=status", map[string]any{"fields": map[string]any{"status": sv(status)}}, nil)
}

func boolOf(d doc, key string) bool {
	v, _ := d.fields[key]["booleanValue"].(bool)
	return v
}

func listOf(d doc, key string) []string {
	var out []string
	arr, _ := d.fields[key]["arrayValue"].(map[string]any)
	values, _ := arr["values"].([]any)
	for _, v := range values {
		if m, ok := v.(map[string]any); ok {
			if s, ok := m["stringValue"].(string); ok {
				out = append(out, s)
			}
		}
	}
	return out
}

func mapStr(d doc, key, field string) string {
	m, _ := d.fields[key]["mapValue"].(map[string]any)
	f, _ := m["fields"].(map[string]any)
	v, _ := f[field].(map[string]any)
	s, _ := v["stringValue"].(string)
	if s == "" {
		return "?"
	}
	return s
}

// relayCode: a 6-character code at the relay standing for this key for 15 minutes ("" when it can't be had), as the
// phones' Relay.makeCode.
func relayCode(key string) string {
	if len(key) != 64 {
		return ""
	}
	c := &http.Client{Timeout: 15 * time.Second}
	body, _ := json.Marshal(map[string]string{"key": key})
	r, err := c.Post(strings.TrimRight(relayBase, "/")+"/code", "application/json", bytes.NewReader(body))
	if err != nil {
		relayLogf("room code: %v", err)
		return ""
	}
	defer r.Body.Close()
	var out struct {
		Code string `json:"code"`
	}
	if r.StatusCode != 200 || json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&out) != nil {
		relayLogf("room code: status %d", r.StatusCode)
		return ""
	}
	relayLogf("room code %s for %.8s…", out.Code, key)
	return oneLine(out.Code)
}

// relayKey: the key a code stands for ("" unknown or expired); false when the relay can't be reached.
func relayKey(code string) (string, bool) {
	clean := strings.Map(func(r rune) rune {
		if (r >= 'A' && r <= 'Z') || (r >= '0' && r <= '9') {
			return r
		}
		if r >= 'a' && r <= 'z' {
			return r - 32
		}
		return -1
	}, code)
	if clean == "" {
		return "", true
	}
	c := &http.Client{Timeout: 15 * time.Second}
	r, err := c.Get(strings.TrimRight(relayBase, "/") + "/code/" + url.PathEscape(clean))
	if err != nil {
		relayLogf("code %s: %v", clean, err)
		return "", false
	}
	defer r.Body.Close()
	relayLogf("code %s: status %d", clean, r.StatusCode)
	if r.StatusCode == 404 {
		return "", true
	}
	var out struct {
		Key string `json:"key"`
	}
	if r.StatusCode != 200 || json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&out) != nil {
		return "", false
	}
	if len(out.Key) != 64 || strings.Trim(strings.ToLower(out.Key), "0123456789abcdef") != "" {
		return "", true
	}
	return out.Key, true
}

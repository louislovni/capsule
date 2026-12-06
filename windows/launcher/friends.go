package main

// AMIS on the PC, as on the phones (Android Friends.kt, iPhone AccountStore.swift / Social.swift), in the same Firestore
// documents: profiles/UID (the name friends see, the friend code), codes/CODE (a code's account), friendships/A_B
// (members, names, requester, accepted). The page's friends card: its code to give, a friend's to enter, the requests
// both ways, renaming, removing.

import (
	"crypto/rand"
	"errors"
	"fmt"
	"math/big"
	"sort"
	"strings"
	"time"
)

const friendAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"

// create: a document at collection/id that must not exist yet (false when it does).
func (s *Social) create(collection, id string, fields map[string]any) (bool, error) {
	err := s.db().request("POST", collection+"?documentId="+id, map[string]any{"fields": fields}, nil)
	var ae *apiError
	if errors.As(err, &ae) && ae.status == 409 {
		return false, nil
	}
	return err == nil, err
}

// patch: only these fields of the document.
func (s *Social) patch(path string, fields map[string]any) error {
	q := []string{}
	for k := range fields {
		q = append(q, "updateMask.fieldPaths="+k)
	}
	sort.Strings(q)
	return s.db().request("PATCH", path+"?"+strings.Join(q, "&"), map[string]any{"fields": fields}, nil)
}

// profile: this account's name and friend code (a code made the first time, as the phones do).
func (s *Social) profile() (string, string, error) {
	me := s.account.UID
	p, err := s.db().get("profiles/" + me)
	if err != nil {
		return "", "", err
	}
	name, code := "", ""
	if p != nil {
		name, code = p.str("name"), p.str("code")
	}
	if code == "" {
		for i := 0; i < 8 && code == ""; i++ {
			c := make([]byte, 6)
			for k := range c {
				n, _ := rand.Int(rand.Reader, big.NewInt(int64(len(friendAlphabet))))
				c[k] = friendAlphabet[n.Int64()]
			}
			ok, err := s.create("codes", string(c), map[string]any{"uid": sv(me)})
			if err != nil {
				return "", "", err
			}
			if ok {
				code = string(c)
			}
		}
		if code == "" {
			return "", "", errors.New("pas de code ami disponible")
		}
		if name == "" {
			name = "Dresseur"
		}
		if err := s.db().set("profiles/"+me, map[string]any{"name": sv(name), "code": sv(code), "updatedAt": tv(time.Now())}); err != nil {
			return "", "", err
		}
	}
	s.mu.Lock()
	s.name = name
	s.mu.Unlock()
	return name, code, nil
}

type friendRow struct {
	UID     string `json:"uid"`
	Pair    string `json:"pair"`
	Name    string `json:"name"`
	State   string `json:"state"` // "ok" friends, "in" asked by them, "out" asked by me
	Online  bool   `json:"online"`
	Playing bool   `json:"playing"`
	Game    string `json:"game"`
	Mine    string `json:"mine"` // the player's own copy of the game they play ("" none)
	rom     string
}

// allFriends: the friendships, accepted or asked, with the accepted ones' presence.
func (s *Social) allFriends() ([]friendRow, error) {
	me := s.account.UID
	rows, err := s.arrayContains("friendships", "members", me)
	if err != nil {
		return nil, err
	}
	var list []friendRow
	for _, d := range rows {
		other := ""
		for _, m := range listOf(d, "members") {
			if m != me {
				other = m
			}
		}
		if other == "" {
			continue
		}
		f := friendRow{UID: other, Pair: d.id, Name: mapStr(d, "names", other), State: "ok"}
		if f.Name == "" {
			f.Name = "?"
		}
		if !boolOf(d, "accepted") {
			f.State = "in"
			if d.str("requester") == me {
				f.State = "out"
			}
		} else if p, err := s.db().get("presence/" + other); err == nil && p != nil {
			f.Online = time.Since(p.time("at")) < 150*time.Second
			f.Playing = boolOf(*p, "playing")
			f.Game, f.rom = p.str("game"), strings.ToLower(p.str("rom"))
		}
		list = append(list, f)
	}
	sort.Slice(list, func(i, j int) bool {
		if list[i].Online != list[j].Online {
			return list[i].Online
		}
		return strings.ToLower(list[i].Name) < strings.ToLower(list[j].Name)
	})
	return list, nil
}

// addFriend: asks the account with this code (their request to me, already there, is accepted by it).
func (s *Social) addFriend(raw string) error {
	me := s.account.UID
	c := strings.ToUpper(strings.Join(strings.Fields(raw), ""))
	if len(c) != 6 {
		return errors.New("un code ami a 6 caractères")
	}
	d, err := s.db().get("codes/" + c)
	if err != nil {
		return err
	}
	if d == nil || d.str("uid") == "" {
		return fmt.Errorf("aucun joueur avec le code %s", c)
	}
	other := d.str("uid")
	if other == me {
		return errors.New("c'est ton propre code")
	}
	name, _, err := s.profile()
	if err != nil {
		return err
	}
	otherName := "?"
	if p, err := s.db().get("profiles/" + other); err == nil && p != nil && p.str("name") != "" {
		otherName = p.str("name")
	}
	pair := me + "_" + other
	if other < me {
		pair = other + "_" + me
	}
	ok, err := s.create("friendships", pair, map[string]any{
		"members":   av(me, other),
		"names":     map[string]any{"mapValue": map[string]any{"fields": map[string]any{me: sv(name), other: sv(otherName)}}},
		"requester": sv(me), "accepted": bv(false), "createdAt": tv(time.Now()),
	})
	if err != nil || ok {
		return err
	}
	existing, err := s.db().get("friendships/" + pair)
	if err != nil {
		return err
	}
	if existing != nil && existing.str("requester") == other && !boolOf(*existing, "accepted") {
		return s.patch("friendships/"+pair, map[string]any{"accepted": bv(true)})
	}
	return errors.New("vous êtes déjà amis (ou la demande est partie)")
}

// pairOf: a friendship of this account (never another's).
func (s *Social) pairOf(pair string) error {
	if !strings.Contains(pair, s.account.UID) || strings.ContainsAny(pair, "/?#") {
		return errors.New("pas une de tes amitiés")
	}
	return nil
}

func (s *Social) acceptFriend(pair string) error {
	if err := s.pairOf(pair); err != nil {
		return err
	}
	return s.patch("friendships/"+pair, map[string]any{"accepted": bv(true)})
}

func (s *Social) removeFriend(pair string) error {
	if err := s.pairOf(pair); err != nil {
		return err
	}
	return s.db().delete("friendships/" + pair)
}

func (s *Social) rename(name string) error {
	name = strings.TrimSpace(name)
	if r := []rune(name); len(r) > 40 {
		name = string(r[:40])
	}
	if name == "" {
		return errors.New("un nom, s'il te plaît")
	}
	if err := s.patch("profiles/"+s.account.UID, map[string]any{"name": sv(name), "updatedAt": tv(time.Now())}); err != nil {
		return err
	}
	s.mu.Lock()
	s.name = name
	s.mu.Unlock()
	go s.presence(true)
	return nil
}

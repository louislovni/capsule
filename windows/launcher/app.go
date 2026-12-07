package main

// Capsule's window (ui_windows.go) talks to this: a small HTTP server on 127.0.0.1 that serves the page (ui/, built
// into the program) and its JSON - the games, the account and the saves' sync, the friends - and starts a game. The
// same on every platform, so it is tested on Linux (app_test.go); only the window itself is Windows'.

import (
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
)

//go:embed ui
var uiFiles embed.FS

type App struct {
	dir     string
	offline bool
	social  *Social
	bridge  int // the co-op relay and friends' port for pokedaisy.exe (relay.go)

	mu       sync.Mutex
	account  *Account
	phase    string // "connexion", "synchro", "pret", "horsligne", "erreur"
	message  string // what the sync said, or why it couldn't
	synced   time.Time
	playing  string // the ROM file being played, "" = none
	friends  []friendInfo
	friendAt time.Time
	launch   func(app *App, file, join string) error // starts pokedaisy.exe (a test's own); join: a friend's uid to ask

	// the game's companion data (pokedaisy.exe, twice a second while it runs) and when it came
	assist   []byte
	assistAt time.Time
	// the assistant's map (setAssistMap): a PNG and how many have come (the page asks for a new one when it grew)
	assistMap   []byte
	assistMapNo int

	// a newer Capsule: "" none, "telechargement", "pret" (installed: a restart takes it), "erreur"
	update, updateVersion string

	// the dex's and the bank's data from the cloud (the iPhone sends them: users/UID/meta/pokedex, "#banque")
	collection      []byte
	collectionAt    time.Time
	fetchCollection func(account *Account) (bank, dex []byte, err error)

	// The game's window inside this one (embed_windows.go; nil elsewhere): the game's process (0 = it ended), where the
	// page's game slot is (the page's pixels and its scale; w = 0: not shown), and the game in a window of its own.
	embed *gameEmbed
	float bool // "Fenêtre séparée": the game in its own window

	// The game played in this window, as on the phones (player.go; nil: none, or pokedaisy.exe's): its core runs here.
	player *player
	// inPage: games are played here when the bridge and its core are beside Capsule.exe (Windows), not in pokedaisy.exe.
	inPage func(file string) bool
	// fullscreen: the window over the whole screen, or back as it was ("Grand écran"; Windows, ui_windows.go)
	fullscreen func(on bool)
}

// gameEmbed: what the window does with the game's (ui_windows.go fills it in).
type gameEmbed struct {
	started func(pid int)
	place   func(x, y, w, h, scale int) // scale: the page's devicePixelRatio, in thousandths
	free    func(float bool)
}

// setAssistMap: the running game's assistant map (a PNG), for the page's Carte tab.
func (a *App) setAssistMap(b []byte) {
	a.mu.Lock()
	a.assistMap = append([]byte(nil), b...)
	a.assistMapNo++
	a.mu.Unlock()
}

// setAssist: the running game's assistant data (its JSON), from pokedaisy.exe or the player here.
func (a *App) setAssist(b []byte) {
	if !json.Valid(b) {
		return
	}
	a.mu.Lock()
	a.assist, a.assistAt = append([]byte(nil), b...), time.Now()
	a.mu.Unlock()
}

func newApp(dir string, offline bool) *App {
	a := &App{dir: dir, offline: offline, social: newSocial(nil), phase: "connexion", launch: startGame, fetchCollection: cloudCollection}
	a.social.onAssist = a.setAssist
	relayLog.Lock()
	relayLog.path = filepath.Join(dir, "coop", "relais.txt")
	relayLog.Unlock()
	a.bridge = startBridge(a.social)
	// The cores' messages and the bridge's steps (and a crash's place): capsule/coeur.log, this session's.
	os.Setenv("CAPSULE_CORE_LOG", filepath.Join(dir, "capsule", "coeur.log"))
	return a
}

// checkForUpdate: a newer Capsule fetched and put in place while the window is up; a restart takes it.
func (a *App) checkForUpdate() {
	latest, ok := latestVersion()
	if !ok {
		return
	}
	a.mu.Lock()
	a.update, a.updateVersion = "telechargement", latest
	for a.playing != "" { // pokedaisy.exe can't be replaced while it runs
		a.mu.Unlock()
		time.Sleep(5 * time.Second)
		a.mu.Lock()
	}
	a.mu.Unlock()
	err := fetchUpdate(a.dir)
	a.mu.Lock()
	if err != nil {
		a.update = "erreur"
	} else {
		a.update = "pret"
	}
	a.mu.Unlock()
}

// restart: the new Capsule started, this one gone (the window closes with it).
func (a *App) restart() error {
	a.mu.Lock()
	ready, playing := a.update == "pret", a.playing != ""
	a.mu.Unlock()
	if !ready {
		return fmt.Errorf("pas de mise à jour prête")
	}
	if playing {
		return fmt.Errorf("ferme d'abord le jeu")
	}
	if err := startCapsule(a.dir, nil); err != nil {
		return err
	}
	go func() {
		time.Sleep(300 * time.Millisecond)
		os.Exit(0)
	}()
	return nil
}

// start: the sign-in and the first sync, in the background (the window is up meanwhile).
func (a *App) start() {
	// What the last update replaced or no longer ships goes, offline too; again a little later, for a file the Capsule
	// that just closed (after an update) still held.
	go func() {
		cleanOldFiles(a.dir)
		time.Sleep(15 * time.Second)
		cleanOldFiles(a.dir)
	}()
	if !a.offline && version != "dev" && os.Getenv("CAPSULE_NO_UPDATE") == "" {
		go a.checkForUpdate()
	}
	if a.offline {
		a.set("horsligne", "Hors ligne : pas de synchronisation.")
		return
	}
	go a.signIn()
}

func (a *App) set(phase, message string) {
	a.mu.Lock()
	a.phase, a.message = phase, message
	if phase == "pret" {
		a.synced = time.Now()
	}
	a.mu.Unlock()
}

func (a *App) signIn() {
	a.set("connexion", "Connexion à ton compte…")
	account, err := signIn(a.dir)
	if err != nil {
		a.set("erreur", "Connexion impossible : "+err.Error()+". Les jeux se lancent quand même, sans synchronisation.")
		return
	}
	if err := useAccountFolders(a.dir, account.UID); err != nil {
		a.set("erreur", "Les dossiers du compte : "+err.Error())
		return
	}
	a.mu.Lock()
	a.account = account
	a.mu.Unlock()
	a.social.mu.Lock()
	a.social.account = account
	a.social.mu.Unlock()
	go a.presenceLoop()
	a.sync("Récupération des sauvegardes du cloud…")
}

func (a *App) sync(title string) {
	a.mu.Lock()
	account := a.account
	a.mu.Unlock()
	if account == nil {
		return
	}
	a.set("synchro", title)
	report, err := syncSaves(a.dir, account)
	if err != nil {
		a.set("erreur", "Échec de la synchronisation : "+err.Error())
		return
	}
	a.mu.Lock()
	a.collection = nil // the bank may have changed with it
	a.mu.Unlock()
	a.set("pret", strings.TrimSpace(report))
}

// presenceLoop: online on the friends' lists while the window is open (a game's own connection says what's played).
func (a *App) presenceLoop() {
	for {
		a.mu.Lock()
		playing := a.playing != ""
		a.mu.Unlock()
		if !playing {
			a.social.presence(true)
		}
		time.Sleep(60 * time.Second)
	}
}

func (a *App) friendList() []friendInfo {
	a.mu.Lock()
	signedIn := a.account != nil
	fresh := time.Since(a.friendAt) < 20*time.Second
	list := a.friends
	a.mu.Unlock()
	if !signedIn || fresh {
		return list
	}
	a.mu.Lock()
	a.friendAt = time.Now() // one fetch at a time
	a.mu.Unlock()
	list = a.social.friendList()
	a.mu.Lock()
	a.friends = list
	a.mu.Unlock()
	return list
}

type friendJSON struct {
	UID     string `json:"uid"`
	Pair    string `json:"pair"`
	Name    string `json:"name"`
	Online  bool   `json:"online"`
	Playing bool   `json:"playing"`
	Game    string `json:"game"`
	Mine    string `json:"mine"` // the player's own copy of that game (its file), "" = none
}

type stateJSON struct {
	Version  string       `json:"version"`
	Account  string       `json:"account"`
	Phase    string       `json:"phase"`
	Message  string       `json:"message"`
	Synced   int64        `json:"synced"`
	Playing  string       `json:"playing"`
	Games    []libGame    `json:"games"`
	Friends  []friendJSON `json:"friends"`
	Folder   string       `json:"folder"`
	Offline  bool         `json:"offline"`
	SignedIn bool         `json:"signedIn"`
	Update   string       `json:"update"`
	UpdateTo string       `json:"updateTo"`
	Embedded bool         `json:"embedded"` // the game shows inside this window (not in one of its own)
	InPage   bool         `json:"inPage"`   // ...played by this program itself, drawn in the page's canvas (/ws/game)
}

func (a *App) state() stateJSON {
	games := library(a.dir)
	friends := []friendJSON{}
	for _, f := range a.friendList() {
		j := friendJSON{UID: f.uid, Pair: f.pair, Name: f.name, Online: f.online, Playing: f.online && f.playing, Game: f.game}
		for _, g := range games {
			if f.rom != "" && strings.EqualFold(g.Sha1, f.rom) {
				j.Mine = g.File
			}
		}
		friends = append(friends, j)
	}
	a.mu.Lock()
	defer a.mu.Unlock()
	s := stateJSON{Version: version, Phase: a.phase, Message: a.message, Playing: a.playing, Games: games, Friends: friends,
		Folder: filepath.Join(a.dir, "roms"), Offline: a.offline, SignedIn: a.account != nil,
		Update: a.update, UpdateTo: a.updateVersion, Embedded: a.embed != nil && !a.float, InPage: a.player != nil}
	if a.account != nil {
		s.Account = a.account.Email
	}
	if !a.synced.IsZero() {
		s.Synced = a.synced.Unix()
	}
	if s.Games == nil {
		s.Games = []libGame{}
	}
	return s
}

// play: the game started, its saves sent up as they change, and once more when it's closed.
func (a *App) play(file, join string) error {
	if file == "" || strings.ContainsAny(file, `/\`) || !isGame(file) {
		return fmt.Errorf("jeu inconnu")
	}
	if _, err := os.Stat(filepath.Join(a.dir, "roms", file)); err != nil {
		return fmt.Errorf("ce jeu n'est plus dans le dossier roms")
	}
	if len(join) > 128 || strings.ContainsAny(join, "\x00\n\r\t ") {
		return fmt.Errorf("ami inconnu")
	}
	a.mu.Lock()
	if a.playing != "" {
		a.mu.Unlock()
		return fmt.Errorf("un jeu est déjà lancé")
	}
	if a.update == "telechargement" {
		a.mu.Unlock()
		return fmt.Errorf("la mise à jour se télécharge : encore quelques secondes")
	}
	a.playing = file
	a.mu.Unlock()
	markPlayed(a.dir, file, time.Now())
	if err := a.launch(a, file, join); err != nil {
		a.mu.Lock()
		a.playing = ""
		a.mu.Unlock()
		return err
	}
	return nil
}

// startGame: the game played in this window (startPlayer, its co-op too) when it can be, else pokedaisy.exe beside this
// program, straight into the game; the window is told when it's closed. join: a friend's join request to answer.
func startGame(a *App, file, join string) error {
	var inPageErr error
	if a.inPage != nil && a.inPage(file) {
		if inPageErr = a.startPlayer(file, join); inPageErr == nil {
			return nil
		}
	}
	// The old separate player, only where it's still there (it no longer comes with Capsule).
	if _, err := os.Stat(filepath.Join(a.dir, "pokedaisy.exe")); err != nil {
		if inPageErr != nil {
			return fmt.Errorf("le jeu ne démarre pas : %v", inPageErr)
		}
		return fmt.Errorf("le jeu ne démarre pas : il manque des fichiers de Capsule, retélécharge-le")
	}
	cmd := exec.Command(filepath.Join(a.dir, "pokedaisy.exe"), "--data", a.dir, filepath.Join(a.dir, "roms", file))
	cmd.Dir = a.dir
	cmd.Env = os.Environ()
	if a.bridge != 0 {
		cmd.Env = append(cmd.Env, fmt.Sprintf("CAPSULE_BRIDGE=%d", a.bridge))
	}
	if join != "" { // Rejoindre: the game asks that friend as soon as it's up (coop_pc.c)
		cmd.Env = append(cmd.Env, "CAPSULE_JOIN="+join)
	}
	a.mu.Lock()
	embed := a.embed
	if embed != nil {
		// the game's window inside this one (main.c's embed_tick), unless the player wants it apart
		cmd.Env = append(cmd.Env, "CAPSULE_EMBED=1")
		a.float = false
	}
	a.mu.Unlock()
	if err := cmd.Start(); err != nil {
		return fmt.Errorf("le jeu ne démarre pas : %v", err)
	}
	if embed != nil {
		embed.started(cmd.Process.Pid)
	}
	a.mu.Lock()
	account := a.account
	a.mu.Unlock()
	done := make(chan struct{})
	watching := make(chan struct{})
	if account != nil {
		go func() {
			watchSaves(a.dir, account, 10*time.Second, 5*time.Second, done)
			close(watching)
		}()
	} else {
		close(watching)
	}
	go func() {
		cmd.Wait()
		if embed != nil {
			embed.started(0)
		}
		close(done)
		<-watching
		a.sync("Envoi des sauvegardes…") // before the game counts as over: closing the window waits for it
		a.mu.Lock()
		a.playing = ""
		a.mu.Unlock()
	}()
	return nil
}

// startPlayer: the game played here (player.go), its saves watched and sent up as pokedaisy.exe's are. An error: the
// core didn't open (pokedaisy.exe then takes the game).
func (a *App) startPlayer(file, join string) error {
	p := newPlayer()
	p.launcherPort, p.join = a.bridge, join
	p.onMap = a.setAssistMap
	a.mu.Lock()
	a.assistMap = nil // the last game's map isn't this one's
	a.mu.Unlock()
	opened := make(chan error, 1)
	go func() {
		err := p.run(a.dir, file, a.setAssist, func(err error) { opened <- err })
		if err != nil {
			select {
			case opened <- err:
			default:
			}
		}
	}()
	if err := <-opened; err != nil {
		return err
	}
	a.mu.Lock()
	a.player = p
	account := a.account
	a.mu.Unlock()
	done := make(chan struct{})
	watching := make(chan struct{})
	if account != nil {
		go func() {
			watchSaves(a.dir, account, 10*time.Second, 5*time.Second, done)
			close(watching)
		}()
	} else {
		close(watching)
	}
	go func() {
		<-p.done
		close(done)
		<-watching
		a.mu.Lock()
		a.player = nil
		a.mu.Unlock()
		a.sync("Envoi des sauvegardes…") // before the game counts as over: closing the window waits for it
		a.mu.Lock()
		a.playing = ""
		a.mu.Unlock()
	}()
	return nil
}

// stopGame: the game played here closed (its save written); pokedaisy.exe's closes itself.
func (a *App) stopGame() {
	a.mu.Lock()
	p := a.player
	a.mu.Unlock()
	if p != nil {
		p.stop()
	}
}

// cloudCollection: the bank's file (its JSON) and the games' dex summary, as the iPhone sends them.
func cloudCollection(account *Account) (bank, dex []byte, err error) {
	s := store{account: account, root: "users/" + account.UID}
	files, err := s.list("files")
	if err != nil {
		return nil, nil, err
	}
	for _, d := range files {
		if d.str("name") == bankName {
			if bank, err = s.download(d); err != nil {
				return nil, nil, err
			}
		}
	}
	if d, err := s.get("meta/pokedex"); err == nil && d != nil {
		dex = []byte(d.str("json"))
	}
	return bank, dex, nil
}

// collectionJSON: {"bank": the bank file or null, "dex": the summary or null, "error": why not}, kept a minute.
func (a *App) collectionJSON(fresh bool) []byte {
	a.mu.Lock()
	account := a.account
	cached, at := a.collection, a.collectionAt
	a.mu.Unlock()
	if account == nil {
		why := "Connecte-toi à ton compte : l'encyclopédie et la banque viennent de ton téléphone, par le cloud."
		if a.offline {
			why = "Hors ligne : l'encyclopédie et la banque viennent du cloud."
		}
		b, _ := json.Marshal(map[string]any{"bank": nil, "dex": nil, "error": why})
		return b
	}
	if cached != nil && !fresh && time.Since(at) < time.Minute {
		return cached
	}
	bank, dex, err := a.fetchCollection(account)
	out := map[string]any{"bank": nil, "dex": nil}
	if err != nil {
		out["error"] = "Le cloud ne répond pas : " + err.Error()
	}
	if json.Valid(bank) {
		out["bank"] = json.RawMessage(bank)
	}
	if json.Valid(dex) {
		out["dex"] = json.RawMessage(dex)
	}
	b, _ := json.Marshal(out)
	if err == nil {
		a.mu.Lock()
		a.collection, a.collectionAt = b, time.Now()
		a.mu.Unlock()
	}
	return b
}

func (a *App) isPlaying() bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	return a.playing != ""
}

func (a *App) switchAccount() {
	a.mu.Lock()
	busy := a.playing != ""
	a.mu.Unlock()
	if busy || a.offline {
		return
	}
	signOut(a.dir)
	a.mu.Lock()
	a.account = nil
	a.friends = nil
	a.mu.Unlock()
	a.social.mu.Lock()
	a.social.account = nil
	a.social.mu.Unlock()
	go a.signIn()
}

func (a *App) handler() http.Handler {
	mux := http.NewServeMux()
	page, _ := fs.Sub(uiFiles, "ui")
	mux.Handle("/", http.FileServer(http.FS(page)))
	reply := func(w http.ResponseWriter, v any) {
		w.Header().Set("Content-Type", "application/json; charset=utf-8")
		w.Header().Set("Cache-Control", "no-store")
		json.NewEncoder(w).Encode(v)
	}
	body := func(r *http.Request) map[string]string {
		m := map[string]string{}
		json.NewDecoder(http.MaxBytesReader(nil, r.Body, 4096)).Decode(&m)
		return m
	}
	// Only this page's own requests: a POST from another site can't start a game (no CORS, JSON body, same origin).
	post := func(f func(r *http.Request) (any, error)) http.HandlerFunc {
		return func(w http.ResponseWriter, r *http.Request) {
			if r.Method != http.MethodPost || r.Header.Get("Content-Type") != "application/json" {
				http.Error(w, "", http.StatusMethodNotAllowed)
				return
			}
			v, err := f(r)
			if err != nil {
				reply(w, map[string]string{"error": err.Error()})
				return
			}
			reply(w, v)
		}
	}
	mux.HandleFunc("/api/state", func(w http.ResponseWriter, r *http.Request) { reply(w, a.state()) })
	// The game played here: its pictures out, the page's keys in (player.go). This page's own only (its Origin).
	mux.HandleFunc("/ws/game", func(w http.ResponseWriter, r *http.Request) {
		if o := r.Header.Get("Origin"); o != "" && o != "http://"+r.Host {
			http.Error(w, "", http.StatusForbidden)
			return
		}
		a.mu.Lock()
		p := a.player
		a.mu.Unlock()
		if p == nil {
			http.Error(w, "pas de jeu", http.StatusNotFound)
			return
		}
		ws, err := pageAccept(w, r)
		if err != nil {
			return
		}
		defer ws.close()
		defer func() {
			if v := recover(); v != nil {
				pageLog(fmt.Sprintf("ws handler panic: %v", v))
			}
		}()
		// The page says "a" for each picture it drew: no more than two on their way (a page slower than the game, its
		// pictures queued up and it stopped answering).
		credit := make(chan struct{}, 2)
		credit <- struct{}{}
		credit <- struct{}{}
		go func() {
			for {
				m, err := ws.read()
				if err != nil {
					if err != io.EOF {
						pageLog("ws read: " + err.Error())
					}
					ws.close()
					return
				}
				if string(m) == "a" {
					select {
					case credit <- struct{}{}:
					default:
					}
					continue
				}
				p.input(string(m))
			}
		}()
		for _, m := range p.stickyNotes() { // the controls, as the page had them before it connected again
			if ws.write(0x1, []byte(m)) != nil {
				return
			}
		}
		var buf []byte
		var seen uint64
		for {
			select {
			case <-credit:
			case <-time.After(time.Second): // an answer lost: go on
			}
			var notes []string
			buf, seen, notes = p.next(seen, buf)
			if buf == nil {
				return
			}
			for _, m := range notes {
				if ws.write(0x1, []byte(m)) != nil {
					return
				}
			}
			if len(buf) == 0 { // only words: the picture's credit stays
				select {
				case credit <- struct{}{}:
				default:
				}
				continue
			}
			if ws.write(0x2, buf) != nil {
				return
			}
		}
	})
	// The page's own report (play.js: the game's socket, its pictures, its errors): capsule/coeur.log-page.txt
	mux.HandleFunc("/api/pagelog", func(w http.ResponseWriter, r *http.Request) {
		b, _ := io.ReadAll(io.LimitReader(r.Body, 4096))
		pageLog(string(b))
	})
	mux.HandleFunc("/api/stop", post(func(r *http.Request) (any, error) {
		a.stopGame()
		return map[string]bool{"ok": true}, nil
	}))
	mux.HandleFunc("/api/collection", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json; charset=utf-8")
		w.Header().Set("Cache-Control", "no-store")
		w.Write(a.collectionJSON(r.URL.Query().Get("fresh") != ""))
	})
	// The game's companion data: its JSON (retro_pd_assist's), or null when no game sent any lately.
	mux.HandleFunc("/api/assistmap", func(w http.ResponseWriter, r *http.Request) {
		a.mu.Lock()
		b, no := a.assistMap, a.assistMapNo
		live := a.playing != ""
		a.mu.Unlock()
		w.Header().Set("Cache-Control", "no-store")
		w.Header().Set("X-Map-No", strconv.Itoa(no))
		if !live || b == nil {
			http.Error(w, "", http.StatusNotFound)
			return
		}
		w.Header().Set("Content-Type", "image/png")
		w.Write(b)
	})
	mux.HandleFunc("/api/assist", func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "application/json; charset=utf-8")
		w.Header().Set("Cache-Control", "no-store")
		a.mu.Lock()
		b, fresh := a.assist, a.playing != "" && time.Since(a.assistAt) < 10*time.Second
		a.mu.Unlock()
		if !fresh || b == nil {
			w.Write([]byte("null"))
			return
		}
		w.Write(b)
	})
	mux.HandleFunc("/api/play", post(func(r *http.Request) (any, error) {
		b := body(r)
		return map[string]bool{"ok": true}, a.play(b["file"], b["join"])
	}))
	// Where the page's game slot is, in its pixels, and its devicePixelRatio (w = 0: the slot isn't shown): the game's
	// window goes there.
	mux.HandleFunc("/api/gamerect", post(func(r *http.Request) (any, error) {
		b := body(r)
		n := func(k string) int { v, _ := strconv.Atoi(b[k]); return v }
		if a.embed != nil {
			a.embed.place(n("x"), n("y"), n("w"), n("h"), n("scale"))
		}
		a.mu.Lock()
		p := a.player
		a.mu.Unlock()
		if p != nil && n("w") > 0 {
			s := float64(n("scale")) / 1000
			if s <= 0 {
				s = 1
			}
			p.setPanel(int(float64(n("w"))*s+0.5), int(float64(n("h"))*s+0.5))
		}
		return map[string]bool{"ok": true}, nil
	}))
	// "Fenêtre séparée" / "Dans Capsule": the game in a window of its own, or back in this one.
	mux.HandleFunc("/api/gamewin", post(func(r *http.Request) (any, error) {
		float := body(r)["mode"] == "float"
		a.mu.Lock()
		a.float = float
		a.mu.Unlock()
		if a.embed != nil {
			a.embed.free(float)
		}
		return map[string]bool{"ok": true}, nil
	}))
	mux.HandleFunc("/api/fullscreen", post(func(r *http.Request) (any, error) {
		if a.fullscreen != nil {
			a.fullscreen(body(r)["on"] == "1")
		}
		return map[string]bool{"ok": true}, nil
	}))
	mux.HandleFunc("/api/open", post(func(r *http.Request) (any, error) {
		switch body(r)["what"] {
		case "roms":
			openBrowser(filepath.Join(a.dir, "roms"))
		case "saves":
			openBrowser(filepath.Join(a.dir, "saves"))
		case "lisezmoi":
			openBrowser(filepath.Join(a.dir, "LISEZMOI.txt"))
		}
		return map[string]bool{"ok": true}, nil
	}))
	// Supprimer la sauvegarde (the hero's button): not the game being played; then a sync takes it off the account.
	mux.HandleFunc("/api/deletesave", post(func(r *http.Request) (any, error) {
		file := body(r)["file"]
		a.mu.Lock()
		playing, signedIn := a.playing, a.account != nil
		a.mu.Unlock()
		if file == "" || filepath.Base(file) != file {
			return nil, fmt.Errorf("jeu inconnu")
		}
		if playing == file {
			return nil, fmt.Errorf("ferme d'abord le jeu")
		}
		if err := deleteSave(a.dir, file); err != nil {
			return nil, err
		}
		if signedIn {
			go a.sync("Synchronisation…")
		}
		return map[string]bool{"ok": true}, nil
	}))
	mux.HandleFunc("/api/sync", post(func(r *http.Request) (any, error) {
		go a.sync("Synchronisation…")
		return map[string]bool{"ok": true}, nil
	}))
	mux.HandleFunc("/api/restart", post(func(r *http.Request) (any, error) {
		return map[string]bool{"ok": true}, a.restart()
	}))
	// AMIS (friends.go): this account's name and friend code, the requests both ways; and what the card does.
	mux.HandleFunc("/api/social", func(w http.ResponseWriter, r *http.Request) {
		if r.Method == http.MethodPost {
			post(func(r *http.Request) (any, error) { return a.socialDo(body(r)) })(w, r)
			return
		}
		v, err := a.socialInfo()
		if err != nil {
			reply(w, map[string]string{"error": err.Error()})
			return
		}
		reply(w, v)
	})
	mux.HandleFunc("/api/account", post(func(r *http.Request) (any, error) {
		a.switchAccount()
		return map[string]bool{"ok": true}, nil
	}))
	return mux
}

// serve: the page's server on a free port of 127.0.0.1; its address.
func (a *App) serve() (string, error) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return "", err
	}
	go http.Serve(ln, a.handler())
	return "http://" + ln.Addr().String() + "/", nil
}

type socialJSON struct {
	Name     string      `json:"name"`
	Code     string      `json:"code"`
	Requests []friendRow `json:"requests"` // asked by them ("in") or by this account ("out")
}

func (a *App) socialReady() (*Social, error) {
	a.mu.Lock()
	signedIn := a.account != nil
	a.mu.Unlock()
	if !signedIn || a.offline {
		return nil, errors.New("connecte-toi à ton compte")
	}
	return a.social, nil
}

func (a *App) socialInfo() (socialJSON, error) {
	s, err := a.socialReady()
	if err != nil {
		return socialJSON{}, err
	}
	name, code, err := s.profile()
	if err != nil {
		return socialJSON{}, err
	}
	all, err := s.allFriends()
	if err != nil {
		return socialJSON{}, err
	}
	v := socialJSON{Name: name, Code: code, Requests: []friendRow{}}
	for _, f := range all {
		if f.State != "ok" {
			v.Requests = append(v.Requests, f)
		}
	}
	return v, nil
}

func (a *App) socialDo(b map[string]string) (any, error) {
	s, err := a.socialReady()
	if err != nil {
		return nil, err
	}
	switch b["op"] {
	case "add":
		err = s.addFriend(b["code"])
	case "accept":
		err = s.acceptFriend(b["pair"])
	case "remove":
		err = s.removeFriend(b["pair"])
	case "rename":
		err = s.rename(b["name"])
	default:
		err = errors.New("?")
	}
	a.mu.Lock()
	a.friendAt = time.Time{} // the list again on the next state
	a.mu.Unlock()
	if err != nil {
		return nil, err
	}
	return map[string]bool{"ok": true}, nil
}

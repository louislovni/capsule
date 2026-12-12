package main

// The game played inside Capsule's window, as on the phones: the core runs here (core.go: the bridge), its frames go to
// the page's canvas over a WebSocket (/ws/game, pagews.go), the page sends the keys, the mouse on a DS's touch screen and
// fast-forward back, the sound goes out here (audio_*.go) and paces the game. Saves: the same file as the old player's
// (saves/<game>.sav, the phones' name), kept in saves/capsule-backups first, written as the game saves.

import (
	"bytes"
	"encoding/binary"
	"fmt"
	"image"
	"image/png"
	"math"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

type audioOut interface {
	queued() int // buffers still playing
	write(samples []int16)
	close()
}

type player struct {
	keys    atomic.Uint32
	state   atomic.Int32 // a save state asked for: 1 save, 2 load (F2 / F4, the old player's keys)
	speed   atomic.Int32 // VITESSE: frames per tick, 1 (normal) to 4 (the page's x1..x4)
	relief  atomic.Bool  // VUE 3D (an essay): the page wants the map's relief with each frame ("r 1")
	stopped atomic.Bool
	panel   atomic.Pointer[string] // a new screen size for the core, picked up between frames

	mu      sync.Mutex
	cond    *sync.Cond
	frame   []byte // the last frame for the page: w, h (uint32 LE each), then R, G, B, A
	frameNo uint64
	analog  [2][2]atomic.Int32 // the sticks, from the page ("j")
	single  atomic.Int32       // a 3DS game on one screen, from the page ("one"): 0 both, 1 one; -1 not said
	dump    atomic.Bool        // F9 ("d"): the 3DS game's memory and screens into the log's folder
	battle  atomic.Int32       // a 3DS battle's action from the page's panel ("b"): 1 + the action, 0 none
	pointer struct {
		set     bool
		down    bool
		x, y    int
		pending bool
	}

	done chan struct{}

	// co-op (coop.go): the launcher's port and a friend's join request to answer, set before run; the page's panel
	// ("c o" open, "c p <row>" pick, "c x" closed) on its way to the player's thread
	launcherPort int
	join         string
	coopCmds     chan string
	optCmds      chan string // the Options panel: "<key> <value>" (options.go)
	// the assistant's map: its picture (a PNG) to the page's server now and then (onMap, set before run), and the
	// places the page asks about ("z <x> <y>", its pixels): their wild monster and items back as "z <json>"
	onMap    func(png []byte)
	zoneCmds chan [2]int

	// what the game says to the page between its pictures (pagews.go): "r <tab> <slot>" (the assistant asked for),
	// "n <text>" (a notice), "c <json>" (the co-op panel: coopView), "o <json>" (the options: gameOptions)
	notes []string
	// the last word of each kind the page draws its controls from ("o" options, "c" co-op, "e" events): a page
	// connecting again (its socket reopened) gets them at once, else its speed, sound and options stayed hidden
	sticky map[byte]string
}

func newPlayer() *player {
	p := &player{done: make(chan struct{}), coopCmds: make(chan string, 16), optCmds: make(chan string, 16), zoneCmds: make(chan [2]int, 4)}
	p.cond = sync.NewCond(&p.mu)
	p.single.Store(-1)
	return p
}

// coreFor: the core a game runs on, beside Capsule.exe.
func coreFor(dir, file string) string {
	name, old := "capsule_gb.dll", "pokedaisy_gbc_libretro.dll"
	if strings.EqualFold(filepath.Ext(file), ".nds") {
		name, old = "capsule_ds.dll", "pokedaisy_ds_libretro.dll"
	}
	if threeDSExts[strings.ToLower(filepath.Ext(file))] {
		return filepath.Join(dir, "capsule_3ds.dll") // Azahar's (.github/workflows/core3ds.yml)
	}
	if _, err := os.Stat(filepath.Join(dir, name)); err != nil {
		if _, err := os.Stat(filepath.Join(dir, old)); err == nil {
			return filepath.Join(dir, old) // a folder from before the cores' new names
		}
	}
	return filepath.Join(dir, name)
}

// savePath: "Game.sav" for "Game.gba" in saves/, as the old player and the phones name it.
func savePath(dir, file string) string {
	return filepath.Join(dir, "saves", strings.TrimSuffix(file, filepath.Ext(file))+".sav")
}

// backupSave: the save as it is, kept in saves/capsule-backups (the newest 20 per game; not twice the same), as
// the old player keeps them.
func backupSave(sav string) {
	d, err := os.ReadFile(sav)
	if err != nil || len(d) == 0 {
		return
	}
	dir := filepath.Join(filepath.Dir(sav), "capsule-backups")
	os.MkdirAll(dir, 0o755)
	stem := strings.TrimSuffix(filepath.Base(sav), filepath.Ext(sav)) + ".backup-"
	entries, _ := os.ReadDir(dir)
	var names []string
	for _, e := range entries {
		if strings.HasPrefix(e.Name(), stem) && strings.HasSuffix(e.Name(), ".sav") {
			names = append(names, e.Name())
		}
	}
	sort.Sort(sort.Reverse(sort.StringSlice(names)))
	if len(names) > 0 {
		if last, err := os.ReadFile(filepath.Join(dir, names[0])); err == nil && bytes.Equal(last, d) {
			return
		}
	}
	name := stem + time.Now().Format("20060102-150405") + ".sav"
	if os.WriteFile(filepath.Join(dir, name), d, 0o644) != nil {
		return
	}
	names = append([]string{name}, names...)
	for _, old := range names[min(len(names), 20):] {
		os.Remove(filepath.Join(dir, old))
	}
}

// run: the game, on this goroutine's own OS thread (the core's calls), until stop. setAssist gets the assistant's JSON;
// opened is told whether the core opened (nil) before the game runs.
func (p *player) run(dir, file string, setAssist func([]byte), opened func(error)) error {
	runtime.LockOSThread()
	defer runtime.UnlockOSThread()
	defer close(p.done)
	sav := savePath(dir, file)
	os.MkdirAll(filepath.Dir(sav), 0o755)
	backupSave(sav)
	panel := "960x640"
	if s := p.panel.Swap(nil); s != nil {
		panel = *s
	}
	expandSettings(filepath.Join(dir, "saves"))
	// this game's own settings (the account's) into host.ini before it starts; none yet: the page asks for them
	opts := loadOptions(dir)
	ownSettings := loadGameSettings(dir, file, &opts)
	if ownSettings {
		opts.save(dir)
	}
	scale3DS = opts.Res3DS
	core, err := openCore(dir, coreFor(dir, file), filepath.Join(dir, "roms", file), sav, filepath.Join(dir, "saves"), panel)
	if err != nil {
		return err
	}
	opened(nil)
	core.setLanguage("fr")
	// The core's HUD drawn in the game's own pixels is far too big on a PC screen: the page has the team, the
	// assistant, and in Grand écran a small HUD of its own (play.js).
	core.hudHidden(true)
	statePath := filepath.Join(dir, "states", file+".ss")
	defer func() {
		core.flushSave()
		core.destroy()
		backupSave(sav)
	}()
	// JOUER ENSEMBLE (the co-op games, Origin HeartGold's DS core too): coop_pc.c on this thread, its menu in the page's panel
	var co coopLink
	if !threeDSExts[strings.ToLower(filepath.Ext(file))] { // (no co-op on the 3DS: its ROM isn't one coop_pc.c reads)
		co = openCoop(dir, core, filepath.Join(dir, "roms", file), sav, p.launcherPort, p.join)
	}
	if co != nil {
		defer co.end() // before the core goes (deferred calls run last first)
	}
	coopOpen, coopSaid := false, ""
	// the extras (options.go): host.ini's, the page told of them; "o <key> <value>" from the page changes one
	applyOptions(core, &opts, filepath.Join(dir, "roms"))
	p.note(opts.note())
	if !ownSettings {
		p.note("g ask")
	}
	rate := core.audioRate()
	fps := float64(core.frameRateMilli()) / 1000
	if fps < 30 || fps > 120 {
		fps = 59.7275
	}
	var out audioOut
	if rate > 0 {
		if o, err := openAudio(rate); err == nil {
			out = o
			defer o.close()
		}
	}
	samples := make([]int16, 8192)
	var scene [10]int32
	var lights [32 * 5]float32
	var reliefBuf []byte
	var reliefRect [4]float32
	assist := make([]byte, 256<<10)
	zone := make([]byte, 64<<10)
	var mapBuf []uint32
	var mapSum uint64
	is3DS := threeDSExts[strings.ToLower(filepath.Ext(file))]
	menuSent := 0
	period := time.Duration(float64(time.Second) / fps)
	due := time.Now()
	fpsSince, fpsFrames := time.Now(), 0
	padSent := ""
	for n := 0; !p.stopped.Load(); n++ {
		// the pad as Windows reads it, to the page when it changes ("x <buttons> <LT> <RT> <LX> <LY> <RX> <RY>",
		// XInput's), "x -" when it goes: the page takes it with its own (play.js)
		if s, ok := readPad(); ok {
			if m := fmt.Sprintf("x %d %d %d %d %d %d %d", s.buttons, s.lt, s.rt, s.lx, s.ly, s.rx, s.ry); m != padSent {
				padSent = m
				p.note(m)
			}
		} else if padSent != "" && padSent != "x -" {
			padSent = "x -"
			p.note(padSent)
		}
		// the emulator's frames a second, to the page ("v <fps>"): the game's frames, all [runs] of a turn at x2..x4
		// (a turn counted once, it showed 45 at x4 for 180)
		if d := time.Since(fpsSince); d >= time.Second {
			p.note("v " + strconv.FormatFloat(float64(fpsFrames)/d.Seconds(), 'f', 1, 64))
			fpsSince, fpsFrames = time.Now(), 0
		}
		if s := p.panel.Swap(nil); s != nil {
			core.setPanel(*s)
		}
		core.setKeys(p.keys.Load())
		for s := range p.analog {
			core.setAnalog(s, int(p.analog[s][0].Load()), int(p.analog[s][1].Load()))
		}
		if v := p.single.Swap(-1); v >= 0 {
			core.setSingleScreen(v == 1)
		}
		if p.dump.Swap(false) {
			core.debugDump()
			p.note("n Capture enregistrée (mémoire + écrans)")
		}
		if v := p.battle.Swap(0); v > 0 {
			core.battleAction(int(v) - 1)
		}
		if n%4 == 0 && is3DS { // the battle's menu, to the page (its panel of moves over the top screen)
			if m := core.battleMenu(); m != menuSent {
				menuSent = m
				p.note("m " + strconv.Itoa(m))
			}
		}
		p.mu.Lock()
		if p.pointer.pending {
			p.pointer.pending = false
			core.setPointer(p.pointer.down, p.pointer.x, p.pointer.y)
		}
		p.mu.Unlock()
		// VITESSE: x2..x4, the frames before the last without their picture
		runs := int(p.speed.Load())
		if runs < 1 {
			runs = 1
		}
		fpsFrames += runs
	options:
		for {
			select {
			case cmd := <-p.optCmds:
				f := strings.Fields(cmd)
				if len(f) == 1 && f[0] == "reset" { // REDÉMARRER LE JEU
					core.reset()
					p.note("n Le jeu redémarre")
					continue
				}
				if len(f) == 1 && f[0] == "pc" { // the game's PC, where the game allows it (the phones' HUD button)
					if core.action(1) == 0 {
						p.note("n Le PC ne s'ouvre pas ici : sur la carte, hors d'un combat ou d'un menu")
					}
					continue
				}
				if len(f) >= 1 && f[0] == "events" { // ÉVÉNEMENTS: "events" (the list), "events <id>" (one given)
					if len(f) == 2 {
						id, _ := strconv.Atoi(f[1])
						switch core.eventGive(id) {
						case 0:
							p.note("n Reçu : il est dans ton sac (sauvegarde ensuite dans le jeu)")
						case 1:
							p.note("n Tu l'as déjà")
						case 2:
							p.note("n Pas maintenant : reviens en te promenant, hors d'un combat ou d'un menu")
						case 3:
							p.note("n Ta poche d'objets rares est pleine")
						}
					}
					if ev := core.events(); ev != "" {
						p.note("e " + ev)
					}
					continue
				}
				if len(f) == 1 && f[0] == "keep" { // RÉGLAGES DE CE JEU: as they are, kept for it
					opts.saveGame(dir, file)
					continue
				}
				if len(f) == 2 {
					v, _ := strconv.Atoi(f[1])
					if opts.set(f[0], v) {
						opts.save(dir)
						opts.saveGame(dir, file)
						applyOptions(core, &opts, filepath.Join(dir, "roms"))
					}
				}
				p.note(opts.note())
			default:
				break options
			}
		}
		if co != nil {
			co.poll()
			if s := co.notice(); s != "" {
				p.note("n " + s)
			}
		coop:
			for {
				select {
				case cmd := <-p.coopCmds:
					switch {
					case cmd == "o":
						coopOpen = true
					case cmd == "x":
						if coopOpen {
							co.left()
						}
						coopOpen = false
					case strings.HasPrefix(cmd, "k "):
						if coopOpen {
							co.code(strings.TrimSpace(cmd[2:]))
						}
					case strings.HasPrefix(cmd, "p "):
						row, _ := strconv.Atoi(cmd[2:])
						if coopOpen && co.pick(row) {
							co.left()
							coopOpen = false
						}
					}
					coopSaid = "" // the panel's next view goes now
				default:
					break coop
				}
			}
			if n%10 == 0 || coopSaid == "" {
				v := coopView{Offered: co.offered(), Row: co.menuRow(), Open: coopOpen}
				if coopOpen {
					v.Title, v.Rows = co.page()
				}
				if s := v.note(); s != coopSaid {
					coopSaid = s
					p.note(s)
				}
			}
		}
		// SON EN ACCÉLÉRÉ: fast, the game's sound at 1x (the fast frames without theirs, one frame's queued after)
		steady := core.ffSound(opts.FFSound && runs > 1)
		core.ffSprites(opts.FFSprites)
		for i := 0; i < runs; i++ {
			core.runFrame(steady || i < runs-1)
			if co != nil {
				co.afterRun()
			}
		}
		if steady {
			core.ffAudio()
		}
		if w, h, px := core.video(); px != nil {
			// the scene after it (the page's weather and night lights: play.js), and the lights while on the field
			sn := core.scene(scene[:])
			nl := 0
			if sn >= 4 && scene[3] != 0 {
				nl = core.lights(lights[:])
			}
			// VUE 3D: the map's relief, when the page asks for it and the field is on screen
			rw, rh := 0, 0
			if p.relief.Load() && sn >= 4 && scene[3] != 0 {
				if reliefBuf == nil {
					reliefBuf = make([]byte, 1024*1024)
				}
				rw, rh = core.relief(reliefBuf, &reliefRect)
			}
			p.publish(w, h, px, scene[:max(sn, 0)], lights[:max(nl, 0)*5], reliefBuf[:rw*rh], rw, rh, reliefRect)
		}
		for {
			k := core.audioRead(samples)
			if k <= 0 {
				break
			}
			if out != nil {
				buf := samples[:k*2]
				if opts.Volume < 100 { // VOLUME: the game's sound scaled
					for i, s := range buf {
						buf[i] = int16(int32(s) * int32(opts.Volume) / 100)
					}
				}
				out.write(buf)
			}
		}
		if asked, tab, slot := core.assistRequest(); asked {
			p.note("r " + strconv.Itoa(tab) + " " + strconv.Itoa(slot))
		}
		switch p.state.Swap(0) {
		case 1:
			os.MkdirAll(filepath.Dir(statePath), 0o755)
			if core.saveState(statePath) {
				p.note("n État sauvegardé")
			} else {
				p.note("n L'état n'a pas pu être sauvegardé")
			}
		case 2:
			if core.loadState(statePath) {
				p.note("n État chargé")
			} else {
				p.note("n Pas encore d'état sauvegardé")
			}
		}
		if n%30 == 0 && setAssist != nil {
			if k := core.assist(assist); k > 0 && k < len(assist) {
				setAssist(assist[:k])
			}
		}
		if n%60 == 15 && p.onMap != nil { // the map: again when it changed (the player moved on it)
			mapBuf, mapSum = sendMap(core, mapBuf, mapSum, p.onMap)
		}
		select {
		case z := <-p.zoneCmds:
			if k := core.assistZone(z[0], z[1], zone); k >= 0 && k < len(zone) {
				p.note("z " + string(zone[:k]))
			}
		default:
		}
		if n%120 == 0 {
			core.flushSave()
		}
		// pacing: the sound card's clock (a few buffers ahead), else the timer
		if out != nil && p.speed.Load() <= 1 {
			for out.queued() > 3 && !p.stopped.Load() {
				time.Sleep(time.Millisecond)
			}
		} else {
			due = due.Add(period)
			if d := time.Until(due); d > 0 {
				time.Sleep(d)
			} else if d < -100*time.Millisecond {
				due = time.Now()
			}
		}
	}
	return nil
}

// publish: the frame for the page (its pixels made opaque), then the scene after it: a count and lr_scene's int32s, a
// count and lr_lights' rects (5 float32s a light), then VUE 3D's relief (width, height, 4 float32s: the frame's 0..1 it
// covers, its bytes; 0 x 0 none), all little-endian.
func (p *player) publish(w, h int, px []byte, scene []int32, lights []float32, relief []byte, rw, rh int, rect [4]float32) {
	p.mu.Lock()
	need := 8 + w*h*4 + 4 + 4*len(scene) + 4 + 4*len(lights) + 8 + 16 + len(relief)
	if cap(p.frame) < need {
		p.frame = make([]byte, need)
	}
	f := p.frame[:need]
	binary.LittleEndian.PutUint32(f[0:], uint32(w))
	binary.LittleEndian.PutUint32(f[4:], uint32(h))
	copy(f[8:], px)
	for i := 8 + 3; i < 8+w*h*4; i += 4 {
		f[i] = 255
	}
	at := 8 + w*h*4
	binary.LittleEndian.PutUint32(f[at:], uint32(len(scene)))
	at += 4
	for _, v := range scene {
		binary.LittleEndian.PutUint32(f[at:], uint32(v))
		at += 4
	}
	binary.LittleEndian.PutUint32(f[at:], uint32(len(lights)/5))
	at += 4
	for _, v := range lights {
		binary.LittleEndian.PutUint32(f[at:], math.Float32bits(v))
		at += 4
	}
	// VUE 3D: the relief's width and height (0 x 0: none), the frame's 0..1 it covers, its bytes
	binary.LittleEndian.PutUint32(f[at:], uint32(rw))
	binary.LittleEndian.PutUint32(f[at+4:], uint32(rh))
	at += 8
	for _, v := range rect {
		binary.LittleEndian.PutUint32(f[at:], math.Float32bits(v))
		at += 4
	}
	copy(f[at:], relief)
	p.frame = f
	p.frameNo++
	p.cond.Broadcast()
	p.mu.Unlock()
}

// note: a word for the page, sent before the next picture.
func (p *player) note(s string) {
	p.mu.Lock()
	if len(s) > 1 && s[1] == ' ' && (s[0] == 'o' || s[0] == 'c' || s[0] == 'e' || s[0] == 'm') {
		if p.sticky == nil {
			p.sticky = map[byte]string{}
		}
		p.sticky[s[0]] = s
	}
	if len(p.notes) < 16 {
		p.notes = append(p.notes, s)
	}
	p.cond.Broadcast()
	p.mu.Unlock()
}

// next: the frame after number seen (waits for it), and its number, with the notes waiting; nil once stopped.
func (p *player) next(seen uint64, buf []byte) ([]byte, uint64, []string) {
	p.mu.Lock()
	defer p.mu.Unlock()
	for p.frameNo == seen && len(p.notes) == 0 && !p.stopped.Load() {
		p.cond.Wait()
	}
	if p.stopped.Load() {
		return nil, seen, nil
	}
	notes := p.notes
	p.notes = nil
	if p.frameNo == seen {
		return buf[:0], seen, notes
	}
	return append(buf[:0], p.frame...), p.frameNo, notes
}

func (p *player) stop() {
	p.stopped.Store(true)
	p.mu.Lock()
	p.cond.Broadcast()
	p.mu.Unlock()
}

// input: one message from the page: "k <keys>", "p <0|1> <x> <y>" (the touch screen, libretro's -32767..32767),
// "f <1..4>" (the speed, x1..x4), "s" / "l" (save / load the state, F2 / F4), "c ..." (the co-op panel), "o ..." (the options).
func (p *player) input(msg string) {
	f := strings.Fields(msg)
	if len(f) == 0 {
		return
	}
	n := func(i int) int {
		if i >= len(f) {
			return 0
		}
		v, _ := strconv.Atoi(f[i])
		return v
	}
	switch f[0] {
	case "x": // the page's own report (an error, its first picture drawn): capsule/coeur.log-page.txt
		pageLog("ws " + msg[2:])
	case "k":
		p.keys.Store(uint32(n(1)) & 0xFFFF)
	case "f":
		// "f <n>": the speed, x1..x4 (0 or 1: normal)
		v := n(1)
		if v < 1 {
			v = 1
		} else if v > 4 {
			v = 4
		}
		p.speed.Store(int32(v))
	case "r": // "r <0|1>": VUE 3D's relief with the frames, or not
		p.relief.Store(n(1) != 0)
	case "z": // the assistant's map, a place on it: "z <x> <y>" in its picture's pixels
		select {
		case p.zoneCmds <- [2]int{n(1), n(2)}:
		default:
		}
	case "s": // F2: save state
		p.state.Store(1)
	case "l": // F4: load state
		p.state.Store(2)
	case "o": // the Options panel: "o <key> <value>", "o ?" (the options again)
		select {
		case p.optCmds <- strings.TrimSpace(strings.TrimPrefix(msg, "o")):
		default:
		}
	case "c": // the "Jouer ensemble" panel: "c o", "c p <row>", "c x"
		select {
		case p.coopCmds <- strings.TrimSpace(strings.TrimPrefix(msg, "c")):
		default:
		}
	case "one": // a 3DS game on one screen ("one 1") or both ("one 0")
		if n(1) == 1 {
			p.single.Store(1)
		} else {
			p.single.Store(0)
		}
	case "d": // F9: the 3DS game's memory and screens (diagnostics)
		p.dump.Store(true)
	case "b": // a 3DS battle's panel: "b <action>" (a move, an item, another creature in, back)
		if a := n(1); a >= 0 && a < 0x20000 { // (lr_3ds_screen.h's LR3DS_ACT_*)
			p.battle.Store(int32(a) + 1)
		}
	case "j": // a stick: "j <0|1> <x> <y>" (-32767..32767)
		if s := n(1); s == 0 || s == 1 {
			p.analog[s][0].Store(int32(n(2)))
			p.analog[s][1].Store(int32(n(3)))
		}
	case "p":
		p.mu.Lock()
		p.pointer.down, p.pointer.x, p.pointer.y, p.pointer.pending = n(1) != 0, n(2), n(3), true
		p.mu.Unlock()
	}
}

// setPanel: the slot's size in the window's pixels: the core lays its picture out for it.
func (p *player) setPanel(w, h int) {
	if w < 240 || h < 160 {
		return
	}
	s := strconv.Itoa(w) + "x" + strconv.Itoa(h)
	p.panel.Store(&s)
}

// expandSettings: the core's settings (saves/capsule/settings.ini) with EXPAND, the map drawn to the edges of the
// game's slot, as the phones start it (EmulatorSession.swift's prepareCompanionSettings): without it the PC showed the
// game's bare picture, never wider, and its zoom did nothing. The PC has no menu to pick another, so ORIGINAL (0)
// left by the old separate player becomes EXPAND too; the file's other lines are kept.
func expandSettings(dataDir string) {
	path := filepath.Join(dataDir, "capsule", "settings.ini")
	d, _ := os.ReadFile(path)
	var out []string
	found := false
	for _, line := range strings.Split(strings.TrimRight(string(d), "\r\n"), "\n") {
		line = strings.TrimRight(line, "\r")
		if line == "" {
			continue
		}
		if k, v, ok := strings.Cut(line, "="); ok && strings.TrimSpace(k) == "aspect" {
			found = true
			if strings.TrimSpace(v) == "0" {
				line = "aspect=1"
			}
		}
		out = append(out, line)
	}
	if !found {
		out = append(out, "aspect=1")
	}
	os.MkdirAll(filepath.Dir(path), 0o755)
	os.WriteFile(path, []byte(strings.Join(out, "\n")+"\n"), 0o644)
}

// stickyNotes: the controls' words for a page connecting (see sticky).
func (p *player) stickyNotes() []string {
	p.mu.Lock()
	defer p.mu.Unlock()
	var out []string
	for _, k := range []byte{'o', 'c', 'e'} {
		if v, ok := p.sticky[k]; ok {
			out = append(out, v)
		}
	}
	return out
}

// sendMap: the assistant's map as a PNG to [to] when it changed since [sum] (its pixels' FNV-1a); the buffer and sum
// kept for the next time.
func sendMap(core gameCore, buf []uint32, sum uint64, to func([]byte)) ([]uint32, uint64) {
	w, h, drawn := core.assistMap(buf)
	if !drawn && w > 0 && h > 0 && w*h <= 1<<22 {
		buf = make([]uint32, w*h)
		w, h, drawn = core.assistMap(buf)
	}
	if !drawn || w <= 0 || h <= 0 {
		return buf, sum
	}
	px := buf[:w*h]
	s := uint64(14695981039346656037)
	for _, v := range px {
		s = (s ^ uint64(v)) * 1099511628211
	}
	if s == sum {
		return buf, sum
	}
	img := image.NewNRGBA(image.Rect(0, 0, w, h))
	for i, v := range px {
		img.Pix[4*i], img.Pix[4*i+1], img.Pix[4*i+2], img.Pix[4*i+3] = byte(v>>16), byte(v>>8), byte(v), 255
	}
	var out bytes.Buffer
	if png.Encode(&out, img) == nil {
		to(out.Bytes())
	}
	return buf, s
}

// pageLog: a line of the page's report, next to the cores' log.
func pageLog(line string) {
	log := os.Getenv("CAPSULE_CORE_LOG")
	if log == "" {
		return
	}
	if fh, err := os.OpenFile(log+"-page.txt", os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0o644); err == nil {
		fh.WriteString(time.Now().Format("15:04:05 ") + strings.TrimSpace(line) + "\n")
		fh.Close()
	}
}

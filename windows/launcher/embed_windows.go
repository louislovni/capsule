//go:build windows

package main

// The game inside Capsule's window: pokedaisy.exe started with CAPSULE_EMBED=1 opens its window hidden and borderless
// (main.c's embed_tick); this finds it (its process's SDL window) and makes it a child of this window - one window,
// the game drawn in it, moving with it - told where the "En jeu" screen's game slot is (/api/gamerect): the game puts
// itself there. "Fenêtre séparée" lets it go (an ordinary window again); closing this window closes the game in it.

import (
	"fmt"
	"os"
	"path/filepath"
	"sync"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"
)

var (
	user32                 = syscall.NewLazyDLL("user32.dll")
	procEnumWindows        = user32.NewProc("EnumWindows")
	procGetWindowThreadPid = user32.NewProc("GetWindowThreadProcessId")
	procGetClassNameW      = user32.NewProc("GetClassNameW")
	procGetWindowLongPtrW  = user32.NewProc("GetWindowLongPtrW")
	procSetWindowLongPtrW  = user32.NewProc("SetWindowLongPtrW")
	procPostMessageW       = user32.NewProc("PostMessageW")
	procAllowSetForeground = user32.NewProc("AllowSetForegroundWindow")
	procIsWindow           = user32.NewProc("IsWindow")
	procSetParent          = user32.NewProc("SetParent")
	procShowWindow         = user32.NewProc("ShowWindow")
	procSetWindowPos       = user32.NewProc("SetWindowPos")
	procSetFocus           = user32.NewProc("SetFocus")
	procCallWindowProcW    = user32.NewProc("CallWindowProcW")
)

const (
	gwlpWndProc = ^uintptr(3)  // GWLP_WNDPROC (-4)
	gwlExStyle  = ^uintptr(19) // GWL_EXSTYLE (-20)
	gwlStyle    = ^uintptr(15) // GWL_STYLE (-16)

	wsChild        = 0x40000000
	wsPopup        = 0x80000000
	wsClipSiblings = 0x04000000

	swpNoSize     = 0x0001
	swpNoMove     = 0x0002
	swpNoActivate = 0x0010
	swHide        = 0

	wmClose    = 0x0010
	wmActivate = 0x0006
)

type rect struct{ left, top, right, bottom int32 }

// Everything below runs under mu, on whatever thread calls it - not through the window's thread (webview's Dispatch):
// Windows drops its thread messages while the window is being resized or moved, and the slot's last moves were lost.
// The game is only posted to (never sent), and SetParent and the rest take any thread.
type embedder struct {
	host uintptr
	mu   sync.Mutex

	pid        atomic.Int64
	game       uintptr // the game's window, once found
	in         bool    // a child of host
	float      bool    // the player wants it apart
	x, y, w, h int     // the slot, in the page's pixels; w = 0: not shown
	scale      int     // the page's pixel to the window's, in thousandths (its devicePixelRatio)
	oldProc    uintptr
	log        *os.File // capsule/embed-capsule.log: what was found and posted (the first 3000 lines)
	logged     int
}

func (e *embedder) logf(format string, a ...any) {
	if e.log == nil || e.logged >= 3000 {
		return
	}
	e.logged++
	fmt.Fprintf(e.log, time.Now().Format("15:04:05.000")+" "+format+"\n", a...)
}

var (
	hostEmbed *embedder // the one window's (its window procedure is a plain function)
	enumProc  = syscall.NewCallback(enumGame)
	enumPid   uint32
	enumFound uintptr
)

func newEmbedder(host uintptr, dir string) *embedder {
	e := &embedder{host: host}
	e.log, _ = os.Create(filepath.Join(dir, "capsule", "embed-capsule.log"))
	hostEmbed = e
	e.oldProc, _, _ = procSetWindowLongPtrW.Call(host, gwlpWndProc, syscall.NewCallback(embedProc))
	return e
}

func (e *embedder) hooks() *gameEmbed {
	return &gameEmbed{
		started: e.started,
		place: func(x, y, w, h, scale int) {
			e.mu.Lock()
			defer e.mu.Unlock()
			e.x, e.y, e.w, e.h, e.scale = x, y, w, h, scale
			e.apply()
		},
		free: func(float bool) {
			e.mu.Lock()
			defer e.mu.Unlock()
			e.float = float
			if float {
				e.detach()
			} else {
				e.attach()
			}
		},
	}
}

// started: a game's process (0: it ended): its window looked for, up to 30 seconds.
func (e *embedder) started(pid int) {
	e.pid.Store(int64(pid))
	e.mu.Lock()
	e.game, e.in, e.float = 0, false, false
	e.mu.Unlock()
	if pid == 0 {
		return
	}
	go func() {
		for i := 0; i < 300 && e.pid.Load() == int64(pid); i++ {
			time.Sleep(100 * time.Millisecond)
			if h := gameWindow(pid); h != 0 {
				e.mu.Lock()
				if e.pid.Load() == int64(pid) {
					e.game = h
					e.logf("game %d: window %#x", pid, h)
					if !e.float {
						e.attach()
					}
				}
				e.mu.Unlock()
				return
			}
		}
	}()
}

// gameWindow (the finder's goroutine only): the process's SDL window, shown or not.
func gameWindow(pid int) uintptr {
	enumPid, enumFound = uint32(pid), 0
	procEnumWindows.Call(enumProc, 0)
	return enumFound
}

func enumGame(h, _ uintptr) uintptr {
	var p uint32
	procGetWindowThreadPid.Call(h, uintptr(unsafe.Pointer(&p)))
	if p != enumPid {
		return 1
	}
	var name [32]uint16
	n, _, _ := procGetClassNameW.Call(h, uintptr(unsafe.Pointer(&name[0])), 32)
	if syscall.UTF16ToString(name[:n]) == "SDL_app" {
		enumFound = h
		return 0
	}
	return 1
}

// The game's window moves, sizes, shows and hides itself in this window (main.c's embed_message): moved from here,
// SDL didn't know its new size and its pictures stayed at the old one. These post it where to go.
const (
	wmApp      = 0x8000
	embedPlace = wmApp + 0x343 // the slot in this window's client area: wParam x | y << 16, lParam w | h << 16
	embedHide  = wmApp + 0x344
	embedApart = wmApp + 0x345
)

func (e *embedder) attach() {
	if e.game == 0 || e.in {
		return
	}
	// a child of this window, over the page (the WebView's own child window): it moves and hides with it
	style, _, _ := procGetWindowLongPtrW.Call(e.game, gwlStyle)
	procSetWindowLongPtrW.Call(e.game, gwlStyle, style&^wsPopup|wsChild|wsClipSiblings)
	procSetParent.Call(e.game, e.host)
	procSetWindowPos.Call(e.game, 0 /* HWND_TOP */, 0, 0, 0, 0, swpNoMove|swpNoSize|swpNoActivate)
	e.logf("attach: child of %#x", e.host)
	e.in = true
	e.apply()
}

// release: the game's window a top-level one again, hidden (closing this window would destroy
// a child with it, before the game saved).
func (e *embedder) release() bool {
	if e.game == 0 || !e.in {
		return false
	}
	e.in = false
	if ok, _, _ := procIsWindow.Call(e.game); ok == 0 {
		e.game = 0
		return false
	}
	procShowWindow.Call(e.game, swHide)
	procSetParent.Call(e.game, 0)
	style, _, _ := procGetWindowLongPtrW.Call(e.game, gwlStyle)
	procSetWindowLongPtrW.Call(e.game, gwlStyle, style&^wsChild|wsPopup)
	return true
}

func (e *embedder) detach() {
	if e.release() {
		procAllowSetForeground.Call(uintptr(e.pid.Load()))
		procPostMessageW.Call(e.game, embedApart, 0, 0) // framed, its usual size, in the middle of the screen
	}
}

func (e *embedder) apply() {
	if e.game == 0 || !e.in {
		return
	}
	if e.w <= 0 || e.h <= 0 {
		ok, _, err := procPostMessageW.Call(e.game, embedHide, 0, 0)
		e.logf("hide: posted %d %v", ok, err)
		return
	}
	// the page's pixels to the window's client area's: its devicePixelRatio (not its width over this window's: one
	// changes before the other as the window is resized, and a slot sent in between went to the wrong size). The game
	// puts itself there, wherever this window is (main.c's embed_tick).
	s := float64(e.scale) / 1000
	if s <= 0 {
		s = 1
	}
	px := func(v int) int32 { return int32(float64(v)*s + 0.5) }
	pack := func(a, b int32) uintptr { return uintptr(uint32(uint16(a)) | uint32(uint16(b))<<16) }
	ok, _, err := procPostMessageW.Call(e.game, embedPlace, pack(px(e.x), px(e.y)), pack(px(e.w), px(e.h)))
	e.logf("place: page %d,%d %dx%d at %.3f -> %d,%d %dx%d posted %d %v", e.x, e.y, e.w, e.h, s,
		px(e.x), px(e.y), px(e.w), px(e.h), ok, err)
}

// embedProc: Capsule's window's own procedure, and around it: closed while the game is inside it, the game is closed
// too (one window): let go of first, hidden, then asked to close - it saves as on its own close, and Capsule sends the
// saves up once it's gone (ui_windows.go); a game put apart ("Fenêtre séparée") goes on. Brought back to the front
// with the game showing: the keyboard to the game (the WebView takes it otherwise).
func embedProc(hwnd, msg, wp, lp uintptr) uintptr {
	e := hostEmbed
	if msg == wmClose {
		// mu is only held around posts and quick calls; never wait for good on this thread (the window's)
		locked := false
		for i := 0; i < 100 && !locked; i++ {
			if locked = e.mu.TryLock(); !locked {
				time.Sleep(5 * time.Millisecond)
			}
		}
		if e.release() {
			procPostMessageW.Call(e.game, embedHide, 0, 0)
			procPostMessageW.Call(e.game, wmClose, 0, 0)
		}
		if locked {
			e.mu.Unlock()
		}
	}
	r, _, _ := procCallWindowProcW.Call(e.oldProc, hwnd, msg, wp, lp)
	if msg == wmActivate && wp&0xFFFF != 0 && e.mu.TryLock() {
		if e.in && e.w > 0 {
			procSetFocus.Call(e.game)
		}
		e.mu.Unlock()
	}
	return r
}

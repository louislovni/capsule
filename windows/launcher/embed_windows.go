//go:build windows

package main

// The game inside Capsule's window: pokedaisy.exe started with CAPSULE_EMBED=1 opens its window hidden and borderless
// (main.c's embed_tick); this finds it (its process's SDL window) and keeps it over the "En jeu" screen's game slot,
// where the page says the slot is (/api/gamerect): a window owned by this one (on top of it, hidden with it, out of
// the taskbar), moved with it. Not a child window: one in another process shares its input with this one and drew
// only part of its picture. "Fenêtre séparée" lets it go (an ordinary window again, which the game then shows), and
// so does closing this window while the game runs.

import (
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
	procClientToScreen     = user32.NewProc("ClientToScreen")
	procSetWindowPos       = user32.NewProc("SetWindowPos")
	procShowWindow         = user32.NewProc("ShowWindow")
	procSetForeground      = user32.NewProc("SetForegroundWindow")
	procIsWindow           = user32.NewProc("IsWindow")
	procGetClientRect      = user32.NewProc("GetClientRect")
	procGetWindowRect      = user32.NewProc("GetWindowRect")
	procCallWindowProcW    = user32.NewProc("CallWindowProcW")
)

const (
	gwlStyle    = ^uintptr(15) // GWL_STYLE (-16)
	gwlpWndProc = ^uintptr(3)  // GWLP_WNDPROC (-4)
	gwlExStyle  = ^uintptr(19) // GWL_EXSTYLE (-20)
	gwlpOwner   = ^uintptr(7)  // GWLP_HWNDPARENT (-8): a top-level window's owner

	wsChild            = 0x40000000
	wsPopup            = 0x80000000
	wsOverlappedWindow = 0x00CF0000
	wsVisible          = 0x10000000
	wsExToolWindow     = 0x00000080
	wsExAppWindow      = 0x00040000

	swpNoZOrder     = 0x0004
	swpNoActivate   = 0x0010
	swpFrameChanged = 0x0020
	swpShowWindow   = 0x0040

	swHide = 0

	wmClose            = 0x0010
	wmWindowPosChanged = 0x0047
)

type rect struct{ left, top, right, bottom int32 }

// Everything below runs on the window's thread (dispatch, or its window procedure): no lock. Only pid is read by the
// goroutine looking for the game's window.
type embedder struct {
	host     uintptr
	dispatch func(func())

	pid        atomic.Int64
	game       uintptr // the game's window, once found
	in         bool    // over the slot, owned by host
	float      bool    // the player wants it apart
	x, y, w, h int     // the slot, in the page's pixels; w = 0: not shown
	pageW      int     // the page's width in its pixels (the scale to the window's)
	oldProc    uintptr
}

var (
	hostEmbed *embedder // the one window's (its window procedure is a plain function)
	enumProc  = syscall.NewCallback(enumGame)
	enumPid   uint32
	enumFound uintptr
)

func newEmbedder(host uintptr, dispatch func(func())) *embedder {
	e := &embedder{host: host, dispatch: dispatch}
	hostEmbed = e
	e.oldProc, _, _ = procSetWindowLongPtrW.Call(host, gwlpWndProc, syscall.NewCallback(embedProc))
	return e
}

func (e *embedder) hooks() *gameEmbed {
	return &gameEmbed{
		started: e.started,
		place: func(x, y, w, h, pageW int) {
			e.dispatch(func() {
				e.x, e.y, e.w, e.h, e.pageW = x, y, w, h, pageW
				e.apply()
			})
		},
		free: func(float bool) {
			e.dispatch(func() {
				e.float = float
				if float {
					e.detach()
				} else {
					e.attach()
				}
			})
		},
	}
}

// started: a game's process (0: it ended): its window looked for, up to 30 seconds.
func (e *embedder) started(pid int) {
	e.pid.Store(int64(pid))
	e.dispatch(func() { e.game, e.in, e.float = 0, false, false })
	if pid == 0 {
		return
	}
	go func() {
		for i := 0; i < 300 && e.pid.Load() == int64(pid); i++ {
			time.Sleep(100 * time.Millisecond)
			found := make(chan uintptr, 1)
			e.dispatch(func() { found <- gameWindow(pid) })
			if h := <-found; h != 0 {
				e.dispatch(func() {
					if e.pid.Load() != int64(pid) {
						return
					}
					e.game = h
					if !e.float {
						e.attach()
					}
				})
				return
			}
		}
	}()
}

// gameWindow (the window's thread): the process's SDL window, shown or not.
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

func (e *embedder) attach() {
	if e.game == 0 || e.in {
		return
	}
	style, _, _ := procGetWindowLongPtrW.Call(e.game, gwlStyle)
	style = style&^(wsChild|wsOverlappedWindow|wsVisible) | wsPopup
	procSetWindowLongPtrW.Call(e.game, gwlStyle, style)
	ex, _, _ := procGetWindowLongPtrW.Call(e.game, gwlExStyle)
	procSetWindowLongPtrW.Call(e.game, gwlExStyle, ex&^wsExAppWindow|wsExToolWindow)
	procSetWindowLongPtrW.Call(e.game, gwlpOwner, e.host)
	e.in = true
	e.apply()
	if e.w > 0 {
		procSetForeground.Call(e.game) // the keyboard to the game
	}
}

func (e *embedder) detach() {
	if e.game == 0 || !e.in {
		return
	}
	e.in = false
	if ok, _, _ := procIsWindow.Call(e.game); ok == 0 {
		e.game = 0
		return
	}
	procSetWindowLongPtrW.Call(e.game, gwlpOwner, 0)
	style, _, _ := procGetWindowLongPtrW.Call(e.game, gwlStyle)
	procSetWindowLongPtrW.Call(e.game, gwlStyle, style&^(wsChild|wsPopup)|wsOverlappedWindow)
	ex, _, _ := procGetWindowLongPtrW.Call(e.game, gwlExStyle)
	procSetWindowLongPtrW.Call(e.game, gwlExStyle, ex&^wsExToolWindow|wsExAppWindow)
	// its usual size, over the middle of where Capsule's window is
	var r rect
	procGetWindowRect.Call(e.host, uintptr(unsafe.Pointer(&r)))
	const w, h = 976, 679 // main.c's 960 x 640 and a frame
	x, y := int(r.left+r.right)/2-w/2, int(r.top+r.bottom)/2-h/2
	procSetWindowPos.Call(e.game, 0, uintptr(x), uintptr(y), w, h, swpNoZOrder|swpFrameChanged|swpShowWindow)
	procSetForeground.Call(e.game)
}

func (e *embedder) apply() {
	if e.game == 0 || !e.in {
		return
	}
	if e.w <= 0 || e.h <= 0 || e.pageW <= 0 {
		procShowWindow.Call(e.game, swHide)
		return
	}
	// the page's pixels to the window's (its client width over the page's), then to the screen's
	var c rect
	procGetClientRect.Call(e.host, uintptr(unsafe.Pointer(&c)))
	s := float64(c.right) / float64(e.pageW)
	if s <= 0 {
		s = 1
	}
	px := func(v int) int32 { return int32(float64(v)*s + 0.5) }
	pt := struct{ x, y int32 }{px(e.x), px(e.y)}
	procClientToScreen.Call(e.host, uintptr(unsafe.Pointer(&pt)))
	procSetWindowPos.Call(e.game, 0, uintptr(pt.x), uintptr(pt.y), uintptr(px(e.w)), uintptr(px(e.h)),
		swpNoZOrder|swpFrameChanged|swpShowWindow|swpNoActivate)
}

// embedProc: Capsule's window's own procedure, and around it: moved or resized, the game's window goes with it;
// closed, the game's window let go first (it goes on, a window of its own).
func embedProc(hwnd, msg, wp, lp uintptr) uintptr {
	e := hostEmbed
	if msg == wmClose {
		e.detach()
	}
	r, _, _ := procCallWindowProcW.Call(e.oldProc, hwnd, msg, wp, lp)
	if msg == wmWindowPosChanged && e.in {
		e.apply()
	}
	return r
}

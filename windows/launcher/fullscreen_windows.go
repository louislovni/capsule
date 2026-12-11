//go:build windows

package main

// "Grand écran": Capsule's window over the whole screen it is on, without its frame, and back as it was.

import (
	"sync"
	"syscall"
	"unsafe"
)

var (
	user32                = syscall.NewLazyDLL("user32.dll")
	procGetWindowLongPtrW = user32.NewProc("GetWindowLongPtrW")
	procSetWindowLongPtrW = user32.NewProc("SetWindowLongPtrW")
	procShowWindow        = user32.NewProc("ShowWindow")
	procSetWindowPos      = user32.NewProc("SetWindowPos")
	procGetWindowRect     = user32.NewProc("GetWindowRect")
	procMonitorFromWindow = user32.NewProc("MonitorFromWindow")
	procGetMonitorInfoW   = user32.NewProc("GetMonitorInfoW")
	procIsZoomed          = user32.NewProc("IsZoomed")
)

const (
	gwlStyle           = ^uintptr(15) // GWL_STYLE (-16)
	wsOverlappedWindow = 0x00CF0000
	swpNoZOrder        = 0x0004
	swpFrameChanged    = 0x0020
	swpNoOwnerZOrder   = 0x0200
	swMaximize         = 3
	swRestore          = 9
	swpShowWindow      = 0x0040
	monitorNearest     = 2
)

type rect struct{ left, top, right, bottom int32 }

type monitorInfo struct {
	size          uint32
	monitor, work rect
	flags         uint32
}

func fullscreener(hwnd uintptr) func(on bool) {
	var (
		mu        sync.Mutex
		full      bool
		style     uintptr
		saved     rect
		maximized bool
	)
	return func(on bool) {
		mu.Lock()
		defer mu.Unlock()
		if on == full {
			return
		}
		if on {
			mon, _, _ := procMonitorFromWindow.Call(hwnd, monitorNearest)
			mi := monitorInfo{size: uint32(unsafe.Sizeof(monitorInfo{}))}
			if ok, _, _ := procGetMonitorInfoW.Call(mon, uintptr(unsafe.Pointer(&mi))); ok == 0 {
				return
			}
			z, _, _ := procIsZoomed.Call(hwnd)
			maximized = z != 0
			if maximized {
				// a maximized window keeps its frame and the work area (the taskbar's edge) whatever its style says:
				// restored first, maximized again on the way back
				procShowWindow.Call(hwnd, swRestore)
			}
			style, _, _ = procGetWindowLongPtrW.Call(hwnd, gwlStyle)
			procGetWindowRect.Call(hwnd, uintptr(unsafe.Pointer(&saved)))
			procSetWindowLongPtrW.Call(hwnd, gwlStyle, style&^wsOverlappedWindow)
			m := mi.monitor
			procSetWindowPos.Call(hwnd, 0, uintptr(m.left), uintptr(m.top), uintptr(m.right-m.left), uintptr(m.bottom-m.top),
				swpNoZOrder|swpNoOwnerZOrder|swpFrameChanged|swpShowWindow)
		} else {
			procSetWindowLongPtrW.Call(hwnd, gwlStyle, style)
			procSetWindowPos.Call(hwnd, 0, uintptr(saved.left), uintptr(saved.top), uintptr(saved.right-saved.left),
				uintptr(saved.bottom-saved.top), swpNoZOrder|swpNoOwnerZOrder|swpFrameChanged)
			if maximized {
				procShowWindow.Call(hwnd, swMaximize)
			}
		}
		full = on
	}
}

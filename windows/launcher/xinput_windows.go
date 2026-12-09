//go:build windows

package main

import (
	"syscall"
	"unsafe"
)

// The pad read by Windows itself (XInput: Xbox pads and those that act as one - a Scuf, most PC pads): the page's
// Gamepad API misses some of them (their sticks), and only reads them while its window has the focus.
var xinputGetState = func() *syscall.LazyProc {
	for _, name := range []string{"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"} {
		d := syscall.NewLazyDLL(name)
		if d.Load() == nil {
			return d.NewProc("XInputGetState")
		}
	}
	return nil
}()

type xinputState struct {
	packet  uint32
	buttons uint16
	lt, rt  uint8
	lx, ly  int16
	rx, ry  int16
}

// readPad: the first pad connected (0-3); ok false: none
func readPad() (s xinputState, ok bool) {
	if xinputGetState == nil {
		return s, false
	}
	for i := uintptr(0); i < 4; i++ {
		if r, _, _ := xinputGetState.Call(i, uintptr(unsafe.Pointer(&s))); r == 0 {
			return s, true
		}
	}
	return s, false
}

//go:build !windows

package main

type xinputState struct {
	packet  uint32
	buttons uint16
	lt, rt  uint8
	lx, ly  int16
	rx, ry  int16
}

func readPad() (xinputState, bool) { return xinputState{}, false }

//go:build windows

package main

import (
	"errors"
	"sync/atomic"
	"syscall"
	"unsafe"
)

// waveOut: the game's sound through winmm (no cgo, no library): a ring of buffers written as the frames come; how many
// are still playing paces the game (player.go), so it runs at the sound card's clock.
var (
	winmm                = syscall.NewLazyDLL("winmm.dll")
	procWaveOutOpen      = winmm.NewProc("waveOutOpen")
	procWaveOutPrepare   = winmm.NewProc("waveOutPrepareHeader")
	procWaveOutUnprepare = winmm.NewProc("waveOutUnprepareHeader")
	procWaveOutWrite     = winmm.NewProc("waveOutWrite")
	procWaveOutReset     = winmm.NewProc("waveOutReset")
	procWaveOutClose     = winmm.NewProc("waveOutClose")
	procTimeBeginPeriod  = winmm.NewProc("timeBeginPeriod")
	procTimeEndPeriod    = winmm.NewProc("timeEndPeriod")
)

type waveFormat struct {
	formatTag      uint16
	channels       uint16
	samplesPerSec  uint32
	avgBytesPerSec uint32
	blockAlign     uint16
	bitsPerSample  uint16
	cbSize         uint16
}

type waveHdr struct {
	data          *byte
	bufferLength  uint32
	bytesRecorded uint32
	user          uintptr
	flags         uint32
	loops         uint32
	next          uintptr
	reserved      uintptr
}

const (
	whdrDone     = 0x1
	whdrPrepared = 0x2
	waveBuffers  = 8
	waveMaxFrame = 4096 // stereo frames a buffer holds
)

type waveOut struct {
	h       uintptr
	hdrs    [waveBuffers]waveHdr
	bufs    [waveBuffers][]int16
	written [waveBuffers]bool
	next    int
}

func openAudio(rate int) (audioOut, error) {
	w := &waveOut{}
	f := waveFormat{formatTag: 1, channels: 2, samplesPerSec: uint32(rate), avgBytesPerSec: uint32(rate) * 4,
		blockAlign: 4, bitsPerSample: 16}
	if r, _, _ := procWaveOutOpen.Call(uintptr(unsafe.Pointer(&w.h)), 0xFFFFFFFF, uintptr(unsafe.Pointer(&f)), 0, 0, 0); r != 0 {
		return nil, errors.New("pas de sortie son")
	}
	for i := range w.bufs {
		w.bufs[i] = make([]int16, waveMaxFrame*2)
	}
	procTimeBeginPeriod.Call(1) // Sleep(1) a millisecond, for the pacing
	return w, nil
}

func (w *waveOut) flags(i int) uint32 { return atomic.LoadUint32(&w.hdrs[i].flags) }

// queued: the buffers written that haven't finished playing.
func (w *waveOut) queued() int {
	n := 0
	for i := range w.hdrs {
		if w.written[i] && w.flags(i)&whdrDone == 0 {
			n++
		}
	}
	return n
}

func (w *waveOut) write(samples []int16) {
	if len(samples) < 2 {
		return
	}
	i := w.next
	if w.written[i] && w.flags(i)&whdrDone == 0 {
		return // all still playing: this frame's sound is dropped
	}
	hdr := &w.hdrs[i]
	if hdr.flags&whdrPrepared != 0 {
		procWaveOutUnprepare.Call(w.h, uintptr(unsafe.Pointer(hdr)), unsafe.Sizeof(*hdr))
	}
	n := copy(w.bufs[i], samples)
	*hdr = waveHdr{data: (*byte)(unsafe.Pointer(&w.bufs[i][0])), bufferLength: uint32(n * 2)}
	procWaveOutPrepare.Call(w.h, uintptr(unsafe.Pointer(hdr)), unsafe.Sizeof(*hdr))
	procWaveOutWrite.Call(w.h, uintptr(unsafe.Pointer(hdr)), unsafe.Sizeof(*hdr))
	w.written[i] = true
	w.next = (i + 1) % waveBuffers
}

func (w *waveOut) close() {
	procWaveOutReset.Call(w.h)
	for i := range w.hdrs {
		if w.hdrs[i].flags&whdrPrepared != 0 {
			procWaveOutUnprepare.Call(w.h, uintptr(unsafe.Pointer(&w.hdrs[i])), unsafe.Sizeof(w.hdrs[i]))
		}
	}
	procWaveOutClose.Call(w.h)
	procTimeEndPeriod.Call(1)
}

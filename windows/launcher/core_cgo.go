//go:build lrcgo && !windows

package main

// The bridge built for the host (Core: capsule_bridge), for player_test.go: go test -tags lrcgo with
// CGO_CFLAGS=-I.../Core/bridge and CGO_LDFLAGS=-L<build> -lcapsule_bridge.

/*
#include <stdlib.h>
#include "lr_bridge.h"
*/
import "C"

import (
	"fmt"
	"unsafe"
)

type cgoCore struct{ c *C.LRCore }

func openCore(dir, corePath, rom, sav, dataDir, panel string) (gameCore, error) {
	cs := []*C.char{C.CString(corePath), C.CString(rom), C.CString(sav), C.CString(dataDir), C.CString(panel)}
	defer func() {
		for _, s := range cs {
			C.free(unsafe.Pointer(s))
		}
	}()
	C.lr_set_3ds_scale(C.int(scale3DS))
	c := C.lr_create(cs[0], cs[1], cs[2], cs[3], cs[4])
	if c == nil {
		return nil, fmt.Errorf("%s", C.GoString(C.lr_last_error()))
	}
	return &cgoCore{c}, nil
}

func (k *cgoCore) runFrame(discard bool) { C.lr_run_frame(k.c, C.bool(discard)) }

func (k *cgoCore) video() (int, int, []byte) {
	w, h := int(C.lr_video_width(k.c)), int(C.lr_video_height(k.c))
	p := C.lr_video_buffer(k.c)
	if p == nil || w <= 0 || h <= 0 {
		return 0, 0, nil
	}
	return w, h, unsafe.Slice((*byte)(unsafe.Pointer(p)), w*h*4)
}

func (k *cgoCore) audioRate() int      { return int(C.lr_audio_rate(k.c)) }
func (k *cgoCore) frameRateMilli() int { return int(C.lr_frame_rate_milli(k.c)) }

func (k *cgoCore) audioRead(out []int16) int {
	if len(out) < 2 {
		return 0
	}
	return int(C.lr_audio_read(k.c, (*C.int16_t)(unsafe.Pointer(&out[0])), C.size_t(len(out)/2)))
}

func (k *cgoCore) setKeys(keys uint32) { C.lr_set_keys(k.c, C.uint32_t(keys)) }
func (k *cgoCore) setAnalog(stick, x, y int) {
	C.lr_set_analog(k.c, C.int(stick), C.int(x), C.int(y))
}

func (k *cgoCore) battleAction(action int) { C.lr_battle_action(k.c, C.int(action)) }
func (k *cgoCore) debugDump()              { C.lr_debug_dump(k.c) }
func (k *cgoCore) battleMenu() int         { return int(C.lr_battle_menu(k.c)) }

func (k *cgoCore) setSingleScreen(single bool) {
	C.lr_set_single_screen(k.c, C.bool(single))
}

func (k *cgoCore) setPointer(down bool, x, y int) {
	C.lr_set_pointer(k.c, C.bool(down), C.int(x), C.int(y))
}

func (k *cgoCore) setPanel(panel string) {
	s := C.CString(panel)
	C.lr_set_panel(k.c, s)
	C.free(unsafe.Pointer(s))
}

func (k *cgoCore) setLanguage(code string) {
	s := C.CString(code)
	C.lr_set_language(k.c, s)
	C.free(unsafe.Pointer(s))
}

func (k *cgoCore) dsLayout(small bool) { C.lr_ds_layout(k.c, C.bool(small)) }

func (k *cgoCore) flushSave() bool { return bool(C.lr_flush_save(k.c)) }

func (k *cgoCore) assistMap(out []uint32) (int, int, bool) {
	var w, h C.int
	var p *C.uint32_t
	if len(out) > 0 {
		p = (*C.uint32_t)(unsafe.Pointer(&out[0]))
	}
	r := C.lr_assist_map(k.c, p, C.int(len(out)), &w, &h)
	if r == 0 {
		return 0, 0, false
	}
	return int(w), int(h), r == 1
}

func (k *cgoCore) assistZone(x, y int, buf []byte) int {
	if len(buf) == 0 {
		return -1
	}
	return int(C.lr_assist_zone(k.c, C.int(x), C.int(y), (*C.char)(unsafe.Pointer(&buf[0])), C.int(len(buf))))
}

func (k *cgoCore) assist(buf []byte) int {
	if len(buf) == 0 {
		return -1
	}
	return int(C.lr_assist(k.c, (*C.char)(unsafe.Pointer(&buf[0])), C.int(len(buf))))
}

func (k *cgoCore) hudHidden(h bool)     { C.lr_hud_hidden(k.c, C.bool(h)) }
func (k *cgoCore) difficulty(level int) { C.lr_difficulty(k.c, C.int(level)) }
func (k *cgoCore) zoom(step int)        { C.lr_zoom(k.c, C.int(step)) }

func (k *cgoCore) assistRequest() (bool, int, int) {
	var tab, slot C.int
	r := C.lr_assist_request(k.c, &tab, &slot)
	return r == 1, int(tab), int(slot)
}

func (k *cgoCore) saveState(path string) bool {
	s := C.CString(path)
	defer C.free(unsafe.Pointer(s))
	return bool(C.lr_save_state(k.c, s))
}

func (k *cgoCore) loadState(path string) bool {
	s := C.CString(path)
	defer C.free(unsafe.Pointer(s))
	return bool(C.lr_load_state(k.c, s))
}

func (k *cgoCore) cart(path string, set func(*C.char)) {
	if path == "" {
		set(nil)
		return
	}
	s := C.CString(path)
	defer C.free(unsafe.Pointer(s))
	set(s)
}
func (k *cgoCore) battleSprites(nds string) {
	k.cart(nds, func(s *C.char) { C.lr_battle_sprites(k.c, s) })
}
func (k *cgoCore) weatherCart(nds string) { k.cart(nds, func(s *C.char) { C.lr_weather_cart(k.c, s) }) }
func (k *cgoCore) follower(nds string)    { k.cart(nds, func(s *C.char) { C.lr_follower(k.c, s) }) }
func (k *cgoCore) ambience(ds bool, seasons int) {
	C.lr_ambience(k.c, C.bool(ds), C.int(seasons))
}
func (k *cgoCore) dynamicWeather(on bool) { C.lr_dynamic_weather(k.c, C.bool(on)) }
func (k *cgoCore) nature(on bool)         { C.lr_nature(k.c, C.bool(on)) }

func (k *cgoCore) events() string {
	buf := make([]byte, 8192)
	n := int(C.lr_events(k.c, (*C.char)(unsafe.Pointer(&buf[0])), C.int(len(buf))))
	if n <= 0 || n >= len(buf) {
		return ""
	}
	return string(buf[:n])
}

func (k *cgoCore) reset()               { C.lr_reset(k.c) }
func (k *cgoCore) action(a int) int     { return int(C.lr_action(k.c, C.int(a))) }
func (k *cgoCore) ffSound(on bool) bool { return bool(C.lr_ff_sound(k.c, C.bool(on))) }
func (k *cgoCore) ffAudio()             { C.lr_ff_audio(k.c) }
func (k *cgoCore) ffSprites(on bool)    { C.lr_ff_sprites(k.c, C.bool(on)) }
func (k *cgoCore) eventGive(id int) int { return int(C.lr_event_give(k.c, C.int(id))) }

func (k *cgoCore) scene(out []int32) int {
	if len(out) == 0 {
		return 0
	}
	return int(C.lr_scene(k.c, (*C.int32_t)(unsafe.Pointer(&out[0])), C.int(len(out))))
}

func (k *cgoCore) lights(out []float32) int {
	if len(out) < 5 {
		return 0
	}
	return int(C.lr_lights(k.c, (*C.float)(unsafe.Pointer(&out[0])), C.int(len(out)/5)))
}

func (k *cgoCore) relief(out []byte, rect *[4]float32) (int, int) {
	if len(out) == 0 {
		return 0, 0
	}
	var w, h C.int
	if C.lr_relief(k.c, (*C.uint8_t)(unsafe.Pointer(&out[0])), C.int(len(out)), &w, &h, (*C.float)(unsafe.Pointer(&rect[0]))) != 1 {
		return 0, 0
	}
	return int(w), int(h)
}

func (k *cgoCore) destroy() {
	if k.c != nil {
		C.lr_destroy(k.c)
		k.c = nil
	}
}

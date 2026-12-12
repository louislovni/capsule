//go:build windows

package main

import (
	"fmt"
	"path/filepath"
	"runtime"
	"syscall"
	"unsafe"
)

// dllCore: the bridge in capsule_bridge.dll (built with the cores: scripts/build_core.sh windows), called without cgo.
type dllCore struct {
	c     uintptr
	procs map[string]*syscall.Proc
}

var bridgeDLL *syscall.DLL

var (
	kernel32                = syscall.NewLazyDLL("kernel32.dll")
	procWideCharToMultiByte = kernel32.NewProc("WideCharToMultiByte")
	procGetShortPathNameW   = kernel32.NewProc("GetShortPathNameW")
)

// cstr: a C string for the bridge, in Windows' ANSI code page (its fopen and LoadLibraryA read paths so, as
// pokedaisy.exe's argv came: "creature" is fine, Go's UTF-8 isn't); a name the code page can't hold goes by its short
// (8.3) name when it has one. Keep it (runtime.KeepAlive) until the call that takes its address returned.
func cstr(s string) *byte {
	if b, ok := ansi(s); ok {
		return b
	}
	if w, err := syscall.UTF16PtrFromString(s); err == nil {
		buf := make([]uint16, 1024)
		if n, _, _ := procGetShortPathNameW.Call(uintptr(unsafe.Pointer(w)), uintptr(unsafe.Pointer(&buf[0])), 1024); n > 0 && n < 1024 {
			if b, ok := ansi(syscall.UTF16ToString(buf[:n])); ok {
				return b
			}
		}
	}
	b, _ := syscall.BytePtrFromString(s)
	return b
}

// ansi: s in the ANSI code page, NUL-terminated; false when a character has no place in it.
func ansi(s string) (*byte, bool) {
	w, err := syscall.UTF16FromString(s)
	if err != nil {
		return nil, false
	}
	out := make([]byte, len(w)*4+1)
	var lossy int32
	n, _, _ := procWideCharToMultiByte.Call(0 /* CP_ACP */, 0, uintptr(unsafe.Pointer(&w[0])), uintptr(len(w)),
		uintptr(unsafe.Pointer(&out[0])), uintptr(len(out)), 0, uintptr(unsafe.Pointer(&lossy)))
	if n == 0 || lossy != 0 {
		return nil, false
	}
	return &out[0], true // w ended with its NUL: so does out
}

func ptr(b *byte) uintptr { return uintptr(unsafe.Pointer(b)) }

// openCore: the game file on its core (the DS one for .nds), its battery save at sav, the core's files in dataDir.
func openCore(dir, corePath, rom, sav, dataDir, panel string) (gameCore, error) {
	if bridgeDLL == nil {
		d, err := syscall.LoadDLL(filepath.Join(dir, "capsule_bridge.dll"))
		if err != nil {
			return nil, err
		}
		bridgeDLL = d
	}
	core := &dllCore{procs: map[string]*syscall.Proc{}}
	for _, name := range []string{"lr_create", "lr_last_error", "lr_destroy", "lr_run_frame", "lr_set_keys",
		"lr_set_pointer", "lr_video_buffer", "lr_video_width", "lr_video_height", "lr_audio_rate", "lr_frame_rate_milli",
		"lr_audio_read", "lr_flush_save", "lr_set_panel", "lr_set_language", "lr_assist",
		"lr_assist_request", "lr_save_state", "lr_load_state", "lr_battle_sprites", "lr_weather_cart", "lr_ambience",
		"lr_dynamic_weather", "lr_nature", "lr_follower", "lr_scene", "lr_lights", "lr_events", "lr_event_give", "lr_hud_hidden", "lr_zoom", "lr_difficulty",
		"lr_reset", "lr_action", "lr_ff_sound", "lr_ff_audio", "lr_ff_sprites", "lr_assist_map", "lr_assist_zone", "lr_ds_layout"} {
		p, err := bridgeDLL.FindProc(name)
		if err != nil {
			return nil, err
		}
		core.procs[name] = p
	}
	for _, name := range []string{"lr_set_analog", "lr_set_single_screen", "lr_battle_action", "lr_battle_menu", "lr_debug_dump", "lr_relief"} { // (a newer bridge's)
		if p, err := bridgeDLL.FindProc(name); err == nil {
			core.procs[name] = p
		}
	}
	if p, err := bridgeDLL.FindProc("lr_set_3ds_scale"); err == nil {
		p.Call(uintptr(scale3DS))
	}
	a, b, c, d, e := cstr(corePath), cstr(rom), cstr(sav), cstr(dataDir), cstr(panel)
	h, _, _ := core.procs["lr_create"].Call(ptr(a), ptr(b), ptr(c), ptr(d), ptr(e))
	runtime.KeepAlive([]*byte{a, b, c, d, e})
	if h == 0 {
		why, _, _ := core.procs["lr_last_error"].Call()
		return nil, fmt.Errorf("%s", goString(why))
	}
	core.c = h
	return core, nil
}

// cmem: memory the bridge owns (a C pointer back from a call), as a Go pointer (not Go's, never moved or freed by it).
func cmem(p uintptr) unsafe.Pointer { return *(*unsafe.Pointer)(unsafe.Pointer(&p)) }

func goString(p uintptr) string {
	if p == 0 {
		return ""
	}
	b := unsafe.Slice((*byte)(cmem(p)), 1024)
	for i, c := range b {
		if c == 0 {
			return string(b[:i])
		}
	}
	return string(b)
}

func (k *dllCore) call(name string, args ...uintptr) uintptr {
	r, _, _ := k.procs[name].Call(append([]uintptr{k.c}, args...)...)
	return r
}

func boolArg(b bool) uintptr {
	if b {
		return 1
	}
	return 0
}

func (k *dllCore) runFrame(discard bool) { k.call("lr_run_frame", boolArg(discard)) }

func (k *dllCore) video() (int, int, []byte) {
	w, h := int(uint32(k.call("lr_video_width"))), int(uint32(k.call("lr_video_height")))
	p := k.call("lr_video_buffer")
	if p == 0 || w <= 0 || h <= 0 {
		return 0, 0, nil
	}
	return w, h, unsafe.Slice((*byte)(cmem(p)), w*h*4)
}

func (k *dllCore) audioRate() int      { return int(uint32(k.call("lr_audio_rate"))) }
func (k *dllCore) frameRateMilli() int { return int(uint32(k.call("lr_frame_rate_milli"))) }

func (k *dllCore) audioRead(out []int16) int {
	if len(out) < 2 {
		return 0
	}
	n := int(k.call("lr_audio_read", uintptr(unsafe.Pointer(&out[0])), uintptr(len(out)/2)))
	runtime.KeepAlive(out)
	return n
}

func (k *dllCore) setKeys(keys uint32) { k.call("lr_set_keys", uintptr(keys)) }

func (k *dllCore) setAnalog(stick, x, y int) {
	if k.procs["lr_set_analog"] != nil {
		k.call("lr_set_analog", uintptr(int32(stick)), uintptr(int32(x)), uintptr(int32(y)))
	}
}

func (k *dllCore) battleAction(action int) {
	if k.procs["lr_battle_action"] != nil {
		k.call("lr_battle_action", uintptr(int32(action)))
	}
}

func (k *dllCore) debugDump() {
	if k.procs["lr_debug_dump"] != nil {
		k.call("lr_debug_dump")
	}
}

func (k *dllCore) battleMenu() int {
	if k.procs["lr_battle_menu"] == nil {
		return 0
	}
	return int(int32(k.call("lr_battle_menu")))
}

func (k *dllCore) setSingleScreen(single bool) {
	if k.procs["lr_set_single_screen"] != nil {
		v := uintptr(0)
		if single {
			v = 1
		}
		k.call("lr_set_single_screen", v)
	}
}

func (k *dllCore) setPointer(down bool, x, y int) {
	k.call("lr_set_pointer", boolArg(down), uintptr(int32(x)), uintptr(int32(y)))
}

func (k *dllCore) setPanel(panel string) {
	p := cstr(panel)
	k.call("lr_set_panel", ptr(p))
	runtime.KeepAlive(p)
}

func (k *dllCore) setLanguage(code string) {
	p := cstr(code)
	k.call("lr_set_language", ptr(p))
	runtime.KeepAlive(p)
}

func (k *dllCore) flushSave() bool { return k.call("lr_flush_save")&0xFF != 0 }

func (k *dllCore) assist(buf []byte) int {
	if len(buf) == 0 {
		return -1
	}
	n := int(int32(k.call("lr_assist", uintptr(unsafe.Pointer(&buf[0])), uintptr(len(buf)))))
	runtime.KeepAlive(buf)
	return n
}

func (k *dllCore) assistMap(out []uint32) (int, int, bool) {
	var w, h int32
	var p uintptr
	if len(out) > 0 {
		p = uintptr(unsafe.Pointer(&out[0]))
	}
	r := int32(k.call("lr_assist_map", p, uintptr(len(out)), uintptr(unsafe.Pointer(&w)), uintptr(unsafe.Pointer(&h))))
	runtime.KeepAlive(out)
	if r == 0 {
		return 0, 0, false
	}
	return int(w), int(h), r == 1
}

func (k *dllCore) assistZone(x, y int, buf []byte) int {
	if len(buf) == 0 {
		return -1
	}
	n := int(int32(k.call("lr_assist_zone", uintptr(x), uintptr(y), uintptr(unsafe.Pointer(&buf[0])), uintptr(len(buf)))))
	runtime.KeepAlive(buf)
	return n
}

func (k *dllCore) hudHidden(h bool)     { k.call("lr_hud_hidden", boolArg(h)) }
func (k *dllCore) dsLayout(small bool)  { k.call("lr_ds_layout", boolArg(small)) }
func (k *dllCore) difficulty(level int) { k.call("lr_difficulty", uintptr(level)) }
func (k *dllCore) zoom(step int)        { k.call("lr_zoom", uintptr(int32(step))) }

func (k *dllCore) assistRequest() (bool, int, int) {
	var tab, slot int32
	r := k.call("lr_assist_request", uintptr(unsafe.Pointer(&tab)), uintptr(unsafe.Pointer(&slot)))
	return int32(r) == 1, int(tab), int(slot)
}

func (k *dllCore) saveState(path string) bool {
	p := cstr(path)
	r := k.call("lr_save_state", ptr(p))
	runtime.KeepAlive(p)
	return r&0xFF != 0
}

func (k *dllCore) loadState(path string) bool {
	p := cstr(path)
	r := k.call("lr_load_state", ptr(p))
	runtime.KeepAlive(p)
	return r&0xFF != 0
}

// cart: a path for the bridge, or NULL for "".
func (k *dllCore) cart(name, path string) {
	if path == "" {
		k.call(name, 0)
		return
	}
	p := cstr(path)
	k.call(name, ptr(p))
	runtime.KeepAlive(p)
}

func (k *dllCore) battleSprites(nds string) { k.cart("lr_battle_sprites", nds) }
func (k *dllCore) weatherCart(nds string)   { k.cart("lr_weather_cart", nds) }
func (k *dllCore) follower(nds string)      { k.cart("lr_follower", nds) }
func (k *dllCore) ambience(ds bool, seasons int) {
	k.call("lr_ambience", boolArg(ds), uintptr(seasons))
}
func (k *dllCore) dynamicWeather(on bool) { k.call("lr_dynamic_weather", boolArg(on)) }
func (k *dllCore) nature(on bool)         { k.call("lr_nature", boolArg(on)) }

func (k *dllCore) events() string {
	buf := make([]byte, 8192)
	n := int(int32(k.call("lr_events", uintptr(unsafe.Pointer(&buf[0])), uintptr(len(buf)))))
	runtime.KeepAlive(buf)
	if n <= 0 || n >= len(buf) {
		return ""
	}
	return string(buf[:n])
}

func (k *dllCore) reset()               { k.call("lr_reset") }
func (k *dllCore) action(a int) int     { return int(int32(k.call("lr_action", uintptr(a)))) }
func (k *dllCore) ffSound(on bool) bool { return k.call("lr_ff_sound", boolArg(on))&0xFF != 0 }
func (k *dllCore) ffAudio()             { k.call("lr_ff_audio") }
func (k *dllCore) ffSprites(on bool)    { k.call("lr_ff_sprites", boolArg(on)) }
func (k *dllCore) eventGive(id int) int { return int(int32(k.call("lr_event_give", uintptr(id)))) }

func (k *dllCore) scene(out []int32) int {
	if len(out) == 0 {
		return 0
	}
	n := int(int32(k.call("lr_scene", uintptr(unsafe.Pointer(&out[0])), uintptr(len(out)))))
	runtime.KeepAlive(out)
	return n
}

func (k *dllCore) lights(out []float32) int {
	if len(out) < 5 {
		return 0
	}
	n := int(int32(k.call("lr_lights", uintptr(unsafe.Pointer(&out[0])), uintptr(len(out)/5))))
	runtime.KeepAlive(out)
	return n
}

func (k *dllCore) relief(out []byte, rect *[4]float32) (int, int) {
	if len(out) == 0 || k.procs["lr_relief"] == nil {
		return 0, 0
	}
	var w, h int32
	ok := int32(k.call("lr_relief", uintptr(unsafe.Pointer(&out[0])), uintptr(len(out)), uintptr(unsafe.Pointer(&w)),
		uintptr(unsafe.Pointer(&h)), uintptr(unsafe.Pointer(&rect[0]))))
	runtime.KeepAlive(out)
	runtime.KeepAlive(rect)
	if ok != 1 {
		return 0, 0
	}
	return int(w), int(h)
}

func (k *dllCore) destroy() {
	if k.c != 0 {
		k.call("lr_destroy")
		k.c = 0
	}
}

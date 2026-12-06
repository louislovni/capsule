//go:build windows

package main

import (
	"os"
	"path/filepath"
	"runtime"
	"sync"
	"syscall"
	"unsafe"
)

// dllCoop: coop_pc.c in capsule_bridge.dll (windows/coop_bridge.c), the game's core through the bridge.
type dllCoop struct{ procs map[string]uintptr }

var coopInit sync.Once

// openCoop: co-op for a GBA game on core (nil when the bridge has none): the launcher's port for the relay and the
// friends, a friend's join request to answer.
func openCoop(dir string, core gameCore, romPath, sav string, launcherPort int, join string) coopLink {
	k, ok := core.(*dllCore)
	if !ok || bridgeDLL == nil {
		return nil
	}
	c := &dllCoop{procs: map[string]uintptr{}}
	for _, name := range []string{"capsule_coop_init", "capsule_coop_config", "capsule_coop_bridge_game", "capsule_coop_bridge_end",
		"capsule_coop_poll", "capsule_coop_after_run", "capsule_coop_notice", "capsule_coop_offered", "capsule_coop_menu_row",
		"capsule_coop_page", "capsule_coop_page_pick", "capsule_coop_page_left"} {
		p, err := bridgeDLL.FindProc(name)
		if err != nil {
			return nil // an older bridge
		}
		c.procs[name] = p.Addr()
	}
	for _, name := range []string{"capsule_coop_code_entry", "capsule_coop_page_code"} { // newer bridges: a room's code typed in
		if p, err := bridgeDLL.FindProc(name); err == nil {
			c.procs[name] = p.Addr()
		}
	}
	rom, err := os.ReadFile(romPath)
	if err != nil || len(rom) == 0 {
		return nil
	}
	coopInit.Do(func() {
		d := cstr(filepath.Join(dir, "coop"))
		c.call("capsule_coop_init", ptr(d))
		runtime.KeepAlive(d)
	})
	if c.procs["capsule_coop_code_entry"] != 0 {
		c.call("capsule_coop_code_entry", 1)
	}
	j := cstr(join)
	c.call("capsule_coop_config", uintptr(launcherPort), ptr(j))
	s := cstr(sav)
	c.call("capsule_coop_bridge_game", k.c, uintptr(unsafe.Pointer(&rom[0])), uintptr(len(rom)), ptr(s))
	runtime.KeepAlive([]*byte{j, s})
	runtime.KeepAlive(rom)
	return c
}

func (c *dllCoop) call(name string, args ...uintptr) uintptr {
	r, _, _ := syscall.SyscallN(c.procs[name], args...)
	return r
}

func (c *dllCoop) poll()           { c.call("capsule_coop_poll") }
func (c *dllCoop) afterRun()       { c.call("capsule_coop_after_run") }
func (c *dllCoop) notice() string  { return goString(c.call("capsule_coop_notice")) }
func (c *dllCoop) offered() bool   { return c.call("capsule_coop_offered")&0xFF != 0 }
func (c *dllCoop) menuRow() string { return goString(c.call("capsule_coop_menu_row")) }
func (c *dllCoop) left()           { c.call("capsule_coop_page_left") }
func (c *dllCoop) end()            { c.call("capsule_coop_bridge_end") }

func (c *dllCoop) page() (string, []string) {
	var title uintptr
	var rows [16]uintptr
	n := int(int32(c.call("capsule_coop_page", uintptr(unsafe.Pointer(&title)), uintptr(unsafe.Pointer(&rows[0])), 16)))
	out := make([]string, 0, n)
	for i := 0; i < n && i < len(rows); i++ {
		out = append(out, goString(rows[i]))
	}
	return goString(title), out
}

// code: a room's code typed in the page (Rejoindre avec un code).
func (c *dllCoop) code(text string) {
	if c.procs["capsule_coop_page_code"] == 0 {
		return
	}
	t := cstr(text)
	c.call("capsule_coop_page_code", ptr(t))
	runtime.KeepAlive(t)
}

func (c *dllCoop) pick(row int) bool { return c.call("capsule_coop_page_pick", uintptr(row))&0xFF != 0 }

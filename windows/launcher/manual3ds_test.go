//go:build lrcgo && manual

package main

import (
	"net"
	"net/http"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestManual3DS(t *testing.T) {
	dir := "/tmp/m3/dir"
	os.MkdirAll(filepath.Join(dir, "roms"), 0o755)
	os.MkdirAll(filepath.Join(dir, "saves"), 0o755)
	os.Setenv("CAPSULE_CORE_LOG", "/tmp/m3/coeur.log")
	a := &App{dir: dir, offline: true, social: newSocial(nil), phase: "horsligne", launch: startGame}
	a.inPage = func(string) bool { return true }
	ln, err := net.Listen("tcp", "127.0.0.1:18555")
	if err != nil {
		t.Fatal(err)
	}
	go http.Serve(ln, a.handler())
	time.Sleep(150 * time.Second)
}

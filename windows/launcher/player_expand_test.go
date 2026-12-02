package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestExpandSettings(t *testing.T) {
	dir := t.TempDir()
	expandSettings(dir)
	path := filepath.Join(dir, "pokedaisy", "settings.ini")
	if d, _ := os.ReadFile(path); string(d) != "aspect=1\n" {
		t.Fatalf("new: %q", d)
	}
	os.WriteFile(path, []byte("screen=2\r\naspect=0\r\nhud=1\r\n"), 0o644)
	expandSettings(dir)
	if d, _ := os.ReadFile(path); string(d) != "screen=2\naspect=1\nhud=1\n" {
		t.Fatalf("original: %q", d)
	}
	os.WriteFile(path, []byte("aspect=2\n"), 0o644)
	expandSettings(dir)
	if d, _ := os.ReadFile(path); string(d) != "aspect=2\n" {
		t.Fatalf("zoom out kept: %q", d)
	}
}

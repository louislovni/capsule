package main

import (
	"archive/zip"
	"os"
	"path/filepath"
	"testing"
)

func TestNewerVersion(t *testing.T) {
	cases := []struct {
		a, b string
		want bool
	}{{"0.1.184", "0.1.183", true}, {"0.1.183", "0.1.184", false}, {"0.1.184", "0.1.184", false},
		{"0.2.1", "0.1.999", true}, {"0.1.10", "0.1.9", true}, {"x", "0.1.1", false}, {"0.1.2", "dev", false}}
	for _, c := range cases {
		if got := newerVersion(c.a, c.b); got != c.want {
			t.Errorf("newerVersion(%q, %q) = %v", c.a, c.b, got)
		}
	}
}

func TestInstallKeepsPlayerFiles(t *testing.T) {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "saves"), 0o755)
	os.WriteFile(filepath.Join(dir, "saves", "a.sav"), []byte("mine"), 0o644)
	os.WriteFile(filepath.Join(dir, "Capsule.exe"), []byte("old"), 0o644)
	zp := filepath.Join(dir, "u.zip")
	f, _ := os.Create(zp)
	w := zip.NewWriter(f)
	for name, body := range map[string]string{"Capsule/Capsule.exe": "new", "Capsule/saves/a.sav": "theirs", "Capsule/licenses/x.txt": "l"} {
		e, _ := w.Create(name)
		e.Write([]byte(body))
	}
	w.Close()
	f.Close()
	if err := install(dir, zp); err != nil {
		t.Fatal(err)
	}
	read := func(p string) string { b, _ := os.ReadFile(filepath.Join(dir, p)); return string(b) }
	if read("Capsule.exe") != "new" || read("Capsule.exe.old") != "old" || read("saves/a.sav") != "mine" || read("licenses/x.txt") != "l" {
		t.Fatalf("exe=%q old=%q sav=%q", read("Capsule.exe"), read("Capsule.exe.old"), read("saves/a.sav"))
	}
	cleanOldFiles(dir)
	if _, err := os.Stat(filepath.Join(dir, "Capsule.exe.old")); err == nil {
		t.Fatal(".old kept")
	}
}

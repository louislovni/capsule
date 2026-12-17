package main

// syncSaves against a fake Firestore (the REST calls cloud.go makes: list, get, PATCH, DELETE), with two or three
// "devices" (data folders) on one account: what goes up, what comes down, what's a conflict.

import (
	"bytes"
	"encoding/binary"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"testing"
	"time"
)

type fakeFirestore struct {
	mu   sync.Mutex
	docs map[string]map[string]any // full document path -> fields
}

func (f *fakeFirestore) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	f.mu.Lock()
	defer f.mu.Unlock()
	path := strings.TrimPrefix(r.URL.Path, "/v1/")
	switch r.Method {
	case "GET":
		if fields, ok := f.docs[path]; ok {
			json.NewEncoder(w).Encode(map[string]any{"name": path, "fields": fields})
			return
		}
		// A collection: its direct documents.
		var list []map[string]any
		var keys []string
		for k := range f.docs {
			if strings.HasPrefix(k, path+"/") && !strings.Contains(k[len(path)+1:], "/") {
				keys = append(keys, k)
			}
		}
		sort.Strings(keys)
		for _, k := range keys {
			list = append(list, map[string]any{"name": k, "fields": f.docs[k]})
		}
		if len(list) == 0 && !strings.HasSuffix(path, "files") {
			w.WriteHeader(404)
			w.Write([]byte(`{"error":{"message":"not found"}}`))
			return
		}
		json.NewEncoder(w).Encode(map[string]any{"documents": list})
	case "PATCH":
		var body struct {
			Fields map[string]any `json:"fields"`
		}
		json.NewDecoder(r.Body).Decode(&body)
		f.docs[path] = body.Fields
		w.Write([]byte("{}"))
	case "DELETE":
		delete(f.docs, path)
		w.Write([]byte("{}"))
	}
}

func (f *fakeFirestore) count(part string) int {
	n := 0
	for k := range f.docs {
		if strings.Contains(k, part) {
			n++
		}
	}
	return n
}

func (f *fakeFirestore) chunks() int {
	n := 0
	for k := range f.docs {
		if strings.Contains(k, "/chunks/") {
			n++
		}
	}
	return n
}

type device struct {
	t   *testing.T
	dir string
	acc *Account
}

func newDevice(t *testing.T) device {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "saves"), 0o755)
	return device{t, dir, &Account{UID: "u1", idToken: "token", expires: time.Now().Add(time.Hour)}}
}

func (d device) write(name string, data []byte, mod time.Time) {
	p := filepath.Join(d.dir, "saves", name)
	if err := os.WriteFile(p, data, 0o644); err != nil {
		d.t.Fatal(err)
	}
	os.Chtimes(p, mod, mod)
}

func (d device) read(name string) []byte {
	data, _ := os.ReadFile(filepath.Join(d.dir, "saves", name))
	return data
}

func (d device) sync() string {
	report, err := syncSaves(d.dir, d.acc)
	if err != nil {
		d.t.Fatal(err)
	}
	return report
}

func (d device) backups() int {
	entries, _ := os.ReadDir(filepath.Join(d.dir, "backups", "cloud"))
	return len(entries)
}

// A 128 KB save (Emerald's flash) and the same with mGBA's 16-byte clock footer.
func save(fill byte) []byte { return bytes.Repeat([]byte{fill}, 128<<10) }
func withClock(data []byte, clock byte) []byte {
	return append(append([]byte{}, data...), bytes.Repeat([]byte{clock}, 16)...)
}

func init() { fileStoreBase = "" } // no file store unless a test sets one (filestore_test.go)

func TestSyncBetweenDevices(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL

	iphone, pc, android := newDevice(t), newDevice(t), newDevice(t)
	t0 := time.Now().Add(-time.Hour)

	// The iPhone's save (with a clock footer) goes up; the PC gets it.
	iphone.write("Emerald.sav", withClock(save(1), 7), t0)
	if r := iphone.sync(); !strings.Contains(r, "1 envoyée") {
		t.Fatalf("iphone first sync: %s", r)
	}
	if r := pc.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(pc.read("Emerald.sav"), withClock(save(1), 7)) {
		t.Fatalf("pc first sync: %s", r)
	}

	// The PC's core writes the same save back without the footer: nothing to send (the same save).
	pc.write("Emerald.sav", save(1), t0.Add(time.Minute))
	if r := pc.sync(); r != "Tout est déjà à jour." {
		t.Fatalf("footer-less copy was sent: %s", r)
	}

	// The iPhone's clock moves (footer only), the PC saves for real: the PC's progress reaches the iPhone, no conflict.
	iphone.write("Emerald.sav", withClock(save(1), 9), t0.Add(2*time.Minute))
	pc.write("Emerald.sav", save(2), t0.Add(3*time.Minute))
	if r := pc.sync(); !strings.Contains(r, "1 envoyée") {
		t.Fatalf("pc progress: %s", r)
	}
	if r := iphone.sync(); !strings.Contains(r, "1 reçue") || strings.Contains(r, "conflit") {
		t.Fatalf("iphone after pc progress: %s", r)
	}
	if !bytes.Equal(iphone.read("Emerald.sav"), save(2)) {
		t.Fatal("iphone didn't get the pc's progress")
	}

	// Both save for real while apart: the newer stays everywhere, the other is kept in backups.
	android.sync()
	iphone.write("Emerald.sav", withClock(save(3), 1), time.Now().Add(-10*time.Minute))
	android.write("Emerald.sav", save(4), time.Now().Add(-5*time.Minute))
	iphone.sync()
	if r := android.sync(); !strings.Contains(r, "conflit") {
		t.Fatalf("no conflict: %s", r)
	}
	if !bytes.Equal(android.read("Emerald.sav"), save(4)) || android.backups() == 0 {
		t.Fatal("the newer save didn't win, or the other wasn't kept")
	}
	if r := iphone.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(iphone.read("Emerald.sav"), save(4)) {
		t.Fatalf("iphone after the conflict: %s", r)
	}

	// Every piece belongs to the file or to a version in its history.
	if n, h := fake.chunks(), fake.count("/history/"); n != 1+h || h == 0 {
		t.Fatalf("%d pieces for 1 file and %d old versions", n, h)
	}

	// A file uploaded before "core" existed (no core field) still syncs by its whole hash.
	for k, fields := range fake.docs {
		if strings.Contains(k, "/files/") {
			delete(fields, "core")
		}
	}
	if r := pc.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(pc.read("Emerald.sav"), save(4)) {
		t.Fatalf("old cloud file: %s", r)
	}
}

func (d device) rom(name string, data []byte) {
	os.MkdirAll(filepath.Join(d.dir, "roms"), 0o755)
	if err := os.WriteFile(filepath.Join(d.dir, "roms", name), data, 0o644); err != nil {
		d.t.Fatal(err)
	}
}

func (fake *fakeFirestore) names() []string {
	var out []string
	for k, f := range fake.docs {
		if strings.Contains(k, "/files/") {
			out = append(out, f["name"].(map[string]any)["stringValue"].(string))
		}
	}
	sort.Strings(out)
	return out
}

// Saves follow the game, not the file name: the same ROM called differently on two devices shares its save, and a
// save uploaded by its file name (older versions) moves to its game's name.
func TestSyncByGame(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL
	emerald := bytes.Repeat([]byte("EMERALD!"), 4096)
	ruby := bytes.Repeat([]byte("RUBY...."), 4096)

	a, b, c, d := newDevice(t), newDevice(t), newDevice(t), newDevice(t)
	a.rom("Emerald.gba", emerald)
	a.write("Emerald.sav", save(1), time.Now().Add(-time.Hour))
	a.sync()
	if n := fake.names(); len(n) != 1 || !strings.HasPrefix(n[0], "rom:") {
		t.Fatalf("cloud names: %v", n)
	}

	// Another name for the same ROM: the save comes down under this device's name.
	b.rom("Pokemon Emeraude (FR).gba", emerald)
	if r := b.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(b.read("Pokemon Emeraude (FR).sav"), save(1)) {
		t.Fatalf("b: %s", r)
	}
	b.write("Pokemon Emeraude (FR).sav", save(2), time.Now().Add(-time.Minute))
	b.sync()
	if r := a.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(a.read("Emerald.sav"), save(2)) {
		t.Fatalf("a: %s", r)
	}

	// A device without the ROM keeps the save under the name it was last sent with, and stays quiet after.
	if r := d.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(d.read("Pokemon Emeraude (FR).sav"), save(2)) {
		t.Fatalf("d: %s", r)
	}
	if r := d.sync(); r != "Tout est déjà à jour." {
		t.Fatalf("d again: %s", r)
	}

	// An old upload by file name ("Ruby.sav"): moved to the game's name by a device with the ROM.
	old := store{account: a.acc, root: "users/u1"}
	old.upload("Ruby.sav", "", save(5), hashOf(save(5)), time.Now().Add(-2*time.Hour))
	c.rom("Ruby.gba", ruby)
	if r := c.sync(); !strings.Contains(r, "reçue") || !bytes.Equal(c.read("Ruby.sav"), save(5)) {
		t.Fatalf("c: %s", r)
	}
	for _, n := range fake.names() {
		if n == "Ruby.sav" {
			t.Fatalf("the old copy stayed: %v", fake.names())
		}
	}
	if n := fake.names(); len(n) != 2 {
		t.Fatalf("cloud names: %v", n)
	}
	if r := c.sync(); r != "Tout est déjà à jour." {
		t.Fatalf("c again: %s", r)
	}
	// A device that synced Ruby by its old name sees nothing change (same save, now under the game's name).
	a.rom("Ruby.gba", ruby)
	a.write("Ruby.sav", save(5), time.Now().Add(-2*time.Hour))
	if r := a.sync(); r != "Tout est déjà à jour." {
		t.Fatalf("a ruby: %s", r)
	}
	if fake.chunks() != 2+fake.count("/history/") {
		t.Fatalf("%d pieces", fake.chunks())
	}

	// An old upload equal to the save here: nothing to transfer, but it still moves to the game's name.
	old.upload("Sapphire.sav", "", save(6), hashOf(save(6)), time.Now().Add(-time.Hour))
	e := newDevice(t)
	e.rom("Sapphire.gba", bytes.Repeat([]byte("SAPPHIRE"), 4096))
	e.write("Sapphire.sav", save(6), time.Now().Add(-time.Hour))
	e.sync()
	for _, n := range fake.names() {
		if n == "Sapphire.sav" {
			t.Fatalf("the old copy stayed: %v", fake.names())
		}
	}
	if n := fake.names(); len(n) != 3 {
		t.Fatalf("cloud names: %v", n)
	}
}

// While a game runs: a save written goes up by itself (watchSaves), nothing comes down over it.
func TestPushWhilePlaying(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL
	a, b := newDevice(t), newDevice(t)
	a.write("Emerald.sav", save(1), time.Now().Add(-time.Hour))
	a.sync()
	b.sync()

	// The cloud moves on (b) while a plays: a's push brings nothing down.
	b.write("Emerald.sav", save(2), time.Now().Add(-time.Minute))
	b.sync()
	if err := pushSaves(a.dir, a.acc); err != nil {
		t.Fatal(err)
	}
	if !bytes.Equal(a.read("Emerald.sav"), save(1)) {
		t.Fatal("a push wrote over the save in use")
	}

	// A save made in the game goes up by itself.
	c := newDevice(t)
	c.write("Ruby.sav", save(3), time.Now().Add(-time.Hour))
	c.sync()
	done := make(chan struct{})
	finished := make(chan struct{})
	go func() { watchSaves(c.dir, c.acc, 20*time.Millisecond, 50*time.Millisecond, done); close(finished) }()
	time.Sleep(60 * time.Millisecond)
	c.write("Ruby.sav", save(4), time.Now())
	time.Sleep(300 * time.Millisecond)
	close(done)
	<-finished
	d := newDevice(t)
	d.sync()
	if !bytes.Equal(d.read("Ruby.sav"), save(4)) {
		t.Fatal("the save made in the game didn't go up")
	}
}

// Older versions of a save made on one device show up in another's SAVE HISTORY (its backups folder), once each, and
// the cloud keeps the newest 20 per game.
func TestCloudHistory(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL
	a, b := newDevice(t), newDevice(t)
	start := time.Now().Add(-48 * time.Hour)
	for i := 1; i <= 23; i++ {
		a.write("Emerald.sav", save(byte(i)), start.Add(time.Duration(i)*time.Hour))
		a.sync()
	}
	if h := fake.count("/history/"); h != historyKeep {
		t.Fatalf("%d versions kept in the cloud", h)
	}
	b.sync()
	backups, _ := filepath.Glob(filepath.Join(b.dir, "saves", "capsule-backups", "Emerald.backup-*.sav"))
	if len(backups) != historyKeep {
		t.Fatalf("%d versions in b's history", len(backups))
	}
	newest := filepath.Join(b.dir, "saves", "capsule-backups", "Emerald.backup-"+start.Add(22*time.Hour).Local().Format("20060102-150405")+".sav")
	if data, _ := os.ReadFile(newest); !bytes.Equal(data, save(22)) {
		t.Fatal("the version before the save isn't the newest backup")
	}
	// Nothing comes twice; a's own versions (already its backups) aren't copied back.
	if r := b.sync(); r != "Tout est déjà à jour." {
		t.Fatalf("b again: %s", r)
	}
	again, _ := filepath.Glob(filepath.Join(b.dir, "saves", "capsule-backups", "*"))
	if len(again) != historyKeep {
		t.Fatalf("%d files after a second sync", len(again))
	}
	if n := fake.chunks(); n != 1+historyKeep {
		t.Fatalf("%d pieces", n)
	}
}

// The ROM here downloaded again as "… (1)" (and the iPhone's name with a decomposed é): the game's save, which came
// down under the iPhone's name, becomes the ROM's own save file, and the game's next save goes up.
func TestSaveFollowsRenamedROM(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL

	iphone, pc := newDevice(t), newDevice(t)
	rom := bytes.Repeat([]byte{9}, 4096)
	iphoneName := "Pokémon Unbound (patched)"
	iphone.rom(iphoneName+".gba", rom)
	iphone.write(iphoneName+".sav", save(5), time.Now().Add(-time.Hour))
	if r := iphone.sync(); !strings.Contains(r, "1 envoyée") {
		t.Fatalf("iphone: %s", r)
	}
	// Before the ROM's new name: the save came down under the iPhone's name.
	pc.write(iphoneName+".sav", save(5), time.Now().Add(-time.Hour))
	pcName := "Pokémon Unbound (patched) (1)"
	pc.rom(pcName+".gba", rom)
	pc.sync()
	if !bytes.Equal(pc.read(pcName+".sav"), save(5)) {
		t.Fatal("the game's save didn't take the ROM's name")
	}
	if _, err := os.Stat(filepath.Join(pc.dir, "saves", iphoneName+".sav")); err == nil {
		t.Fatal("the save under the old name is still there")
	}
	pc.write(pcName+".sav", save(6), time.Now())
	if r := pc.sync(); !strings.Contains(r, "1 envoyée") {
		t.Fatalf("pc progress: %s", r)
	}
	if r := iphone.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(iphone.read(iphoneName+".sav"), save(6)) {
		t.Fatalf("iphone after pc progress: %s", r)
	}
}

// Supprimer la sauvegarde: the save goes from this device and the account, the other device deletes its own, and the
// next game saved here goes up again.
func TestDeleteSave(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL
	rom := bytes.Repeat([]byte("HGSS...."), 4096)
	a, b := newDevice(t), newDevice(t)
	a.rom("HG.nds", rom)
	b.rom("HG.nds", rom)
	a.write("HG.sav", save(1), time.Now().Add(-time.Hour))
	a.sync()
	b.sync()
	if !bytes.Equal(b.read("HG.sav"), save(1)) {
		t.Fatal("b didn't get the save")
	}
	if err := deleteSave(a.dir, "HG.nds"); err != nil {
		t.Fatal(err)
	}
	if fileExists(filepath.Join(a.dir, "saves", "HG.sav")) {
		t.Fatal("the save stayed")
	}
	a.sync()
	if len(loadDeleted(a.dir)) != 0 || fileExists(filepath.Join(a.dir, "saves", "HG.sav")) {
		t.Fatalf("a after sync: %v", loadDeleted(a.dir))
	}
	b.sync()
	if fileExists(filepath.Join(b.dir, "saves", "HG.sav")) {
		t.Fatal("b kept the deleted save")
	}
	if r := a.sync(); r != "Tout est déjà à jour." {
		t.Fatalf("a again: %s", r)
	}
	// A new game saved here: up again, and down on b.
	a.write("HG.sav", save(3), time.Now())
	a.sync()
	b.sync()
	if !bytes.Equal(b.read("HG.sav"), save(3)) {
		t.Fatal("b didn't get the new game")
	}
}

func TestThreeDSKey(t *testing.T) {
	dir := t.TempDir()
	os.MkdirAll(filepath.Join(dir, "roms"), 0o755)
	rom := make([]byte, 0x4400)
	copy(rom[0x100:], "NCSD")
	rom[0x120] = 0x20 // the game's partition at 0x20 * 0x200
	copy(rom[0x4100:], "NCCH")
	binary.LittleEndian.PutUint64(rom[0x4118:], 0x0004000000055E00)
	os.WriteFile(filepath.Join(dir, "roms", "Pokemon Y.3ds"), rom, 0o644)
	os.WriteFile(filepath.Join(dir, "roms", "jeu.3dsx"), []byte("3DSX"), 0o644)
	keys := romKeys(dir)
	if keys["Pokemon Y.sav"] != "rom:3DS0004000000055E00" || keys["jeu.sav"] != "" {
		t.Fatalf("keys %v", keys)
	}
}

package main

// The save files' bytes in the relay's file store, against a fake one: saves go there (no Firestore pieces), come
// down on the other device, their old versions go to the history and are trimmed from the store; files uploaded
// before (pieces in Firestore) still come down; with the store gone (503) the bytes go to Firestore again.

import (
	"bytes"
	"io"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"testing"
	"time"
)

type fakeFileStore struct {
	mu    sync.Mutex
	files map[string][]byte
	down  bool
}

func (f *fakeFileStore) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	f.mu.Lock()
	defer f.mu.Unlock()
	if f.down {
		w.WriteHeader(503)
		return
	}
	if !strings.HasPrefix(r.Header.Get("Authorization"), "Bearer ") {
		w.WriteHeader(401)
		return
	}
	name := strings.TrimPrefix(r.URL.Path, "/s/")
	switch r.Method {
	case "PUT":
		data, _ := io.ReadAll(r.Body)
		f.files[name] = data
		w.WriteHeader(204)
	case "GET":
		data, ok := f.files[name]
		if !ok {
			w.WriteHeader(404)
			return
		}
		w.Write(data)
	case "DELETE":
		delete(f.files, name)
		w.WriteHeader(204)
	}
}

func (f *fakeFileStore) count() int { f.mu.Lock(); defer f.mu.Unlock(); return len(f.files) }

func useFileStore(t *testing.T, store *fakeFileStore) {
	server := httptest.NewServer(store)
	before := fileStoreBase
	fileStoreBase = server.URL
	fileStoreOff.until = time.Time{}
	t.Cleanup(func() { server.Close(); fileStoreBase = before; fileStoreOff.until = time.Time{} })
}

func TestSavesInFileStore(t *testing.T) {
	fake := &fakeFirestore{docs: map[string]map[string]any{}}
	server := httptest.NewServer(fake)
	defer server.Close()
	firestoreHost = server.URL

	// One file from before the store: its pieces in Firestore.
	fileStoreBase = ""
	a, b := newDevice(t), newDevice(t)
	start := time.Now().Add(-48 * time.Hour)
	a.write("Ruby.sav", save(40), start)
	a.sync()
	if fake.chunks() != 1 {
		t.Fatalf("%d pieces for the old file", fake.chunks())
	}

	files := &fakeFileStore{files: map[string][]byte{}}
	useFileStore(t, files)
	for i := 1; i <= 23; i++ {
		a.write("Emerald.sav", save(byte(i)), start.Add(time.Duration(i)*time.Hour))
		a.sync()
	}
	if fake.chunks() != 1 {
		t.Fatalf("%d pieces in Firestore (only the old file's)", fake.chunks())
	}
	if n := files.count(); n != 1+historyKeep {
		t.Fatalf("%d files in the store", n)
	}
	for k, f := range fake.docs {
		if strings.Contains(k, "/files/") && f["name"].(map[string]any)["stringValue"] == "Emerald.sav" &&
			f["store"].(map[string]any)["stringValue"] != fileStoreName {
			t.Fatal("description doesn't say the store")
		}
	}
	b.sync()
	if !bytes.Equal(b.read("Emerald.sav"), save(23)) || !bytes.Equal(b.read("Ruby.sav"), save(40)) {
		t.Fatal("b didn't get both saves")
	}

	// The store goes away: the next save's bytes go to Firestore, and still come down.
	files.mu.Lock()
	files.down = true
	files.mu.Unlock()
	a.write("Emerald.sav", save(99), start.Add(30*time.Hour))
	a.sync()
	if fake.chunks() != 2 {
		t.Fatalf("%d pieces after the store went down", fake.chunks())
	}
	files.mu.Lock()
	files.down = false
	files.mu.Unlock()
	if r := b.sync(); !strings.Contains(r, "1 reçue") || !bytes.Equal(b.read("Emerald.sav"), save(99)) {
		t.Fatalf("b after the fallback: %s", r)
	}
}

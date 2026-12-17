package main

// The save files' bytes in the relay's file store (Cloudflare R2: relay/src/index.js, /s/), under the signed-in
// account; the descriptions stay in Firestore. With no storage there, the bytes go to Firestore in pieces as before,
// and those are still read: a description says where its bytes are ("store"). The iPhone's CloudSync.swift and
// Android's Cloud.kt do the same.

import (
	"bytes"
	"errors"
	"io"
	"net/http"
	"strings"
	"sync"
	"time"
)

const fileStoreName = "r2"

// fileStoreBase: the relay; tests point it at a fake, or "" (no file store: Firestore's pieces).
var fileStoreBase = relayBase

var fileStoreOff struct {
	sync.Mutex
	until time.Time
}

var fileStoreClient = &http.Client{Timeout: 2 * time.Minute}

func storeName(inStore bool) string {
	if inStore {
		return fileStoreName
	}
	return "firestore"
}

func fileStoreRequest(account *Account, method, id, version string, body []byte) (*http.Response, error) {
	if fileStoreBase == "" {
		return nil, errors.New("no file store")
	}
	token, err := account.Token()
	if err != nil {
		return nil, err
	}
	var reader io.Reader
	if body != nil {
		reader = bytes.NewReader(body)
	}
	req, err := http.NewRequest(method, strings.TrimRight(fileStoreBase, "/")+"/s/"+id+"_"+version, reader)
	if err != nil {
		return nil, err
	}
	req.Header.Set("Authorization", "Bearer "+token)
	if body != nil {
		req.Header.Set("Content-Type", "application/octet-stream")
	}
	return fileStoreClient.Do(req)
}

// fileStorePut: true once the bytes are stored; false sends them to Firestore.
func fileStorePut(account *Account, id, version string, data []byte) bool {
	fileStoreOff.Lock()
	off := time.Now().Before(fileStoreOff.until)
	fileStoreOff.Unlock()
	if off || fileStoreBase == "" {
		return false
	}
	resp, err := fileStoreRequest(account, "PUT", id, version, data)
	if err != nil {
		return false
	}
	resp.Body.Close()
	if resp.StatusCode == 503 || resp.StatusCode == 404 {
		// No storage there (yet): Firestore's pieces for a while instead of asking for every file.
		fileStoreOff.Lock()
		fileStoreOff.until = time.Now().Add(30 * time.Minute)
		fileStoreOff.Unlock()
	}
	return resp.StatusCode >= 200 && resp.StatusCode < 300
}

func fileStoreGet(account *Account, id, version string) ([]byte, error) {
	resp, err := fileStoreRequest(account, "GET", id, version, nil)
	if err != nil {
		return nil, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		return nil, errors.New("fichier manquant dans le cloud")
	}
	return io.ReadAll(resp.Body)
}

func fileStoreDelete(account *Account, id, version string) {
	if resp, err := fileStoreRequest(account, "DELETE", id, version, nil); err == nil {
		resp.Body.Close()
	}
}

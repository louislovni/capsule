// Automatic updates: at each start, the version published on the "windows" release (version.txt, written by the
// build) is compared with this one; a newer one is downloaded (Capsule-Windows.zip), put in place of this folder's
// program files (never roms/, saves/, states/ nor the account's files), and started instead. A program file in use
// (this one) can't be overwritten on Windows but can be renamed: it becomes NAME.old, deleted at the next start.
package main

import (
	"archive/zip"
	"fmt"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"time"
)

const (
	updateVersionURL = "https://github.com/louislovni/capsule/releases/download/windows/version.txt"
	updateZipURL     = "https://github.com/louislovni/capsule/releases/download/windows/Capsule-Windows.zip"
)

// newerVersion: "0.1.183" < "0.1.184", number by number; false for "dev" or anything unreadable.
func newerVersion(latest, current string) bool {
	parse := func(v string) []int {
		parts := strings.Split(strings.TrimSpace(v), ".")
		out := make([]int, 0, len(parts))
		for _, p := range parts {
			n, err := strconv.Atoi(p)
			if err != nil {
				return nil
			}
			out = append(out, n)
		}
		return out
	}
	a, b := parse(latest), parse(current)
	if a == nil || b == nil {
		return false
	}
	for i := 0; i < len(a) || i < len(b); i++ {
		x, y := 0, 0
		if i < len(a) {
			x = a[i]
		}
		if i < len(b) {
			y = b[i]
		}
		if x != y {
			return x > y
		}
	}
	return false
}

// oldName: where a file in use goes aside - NAME.old, or NAME.1.old, NAME.2.old… when an earlier one is still held
// (a Capsule or a game from before the last update, still running or stuck after a crash).
func oldName(target string) string {
	old := target + ".old"
	for i := 1; i < 100; i++ {
		os.Remove(old)
		if _, err := os.Stat(old); os.IsNotExist(err) {
			return old
		}
		old = fmt.Sprintf("%s.%d.old", target, i)
	}
	return old
}

// cleanOldFiles removes what an update left renamed (NAME.old) in the folder.
func cleanOldFiles(dir string) {
	filepath.Walk(dir, func(path string, info os.FileInfo, err error) error {
		if err != nil {
			return nil
		}
		if info.IsDir() && keptFolder(dir, path) {
			return filepath.SkipDir
		}
		if !info.IsDir() && strings.HasSuffix(path, ".old") {
			os.Remove(path)
		}
		return nil
	})
	os.Remove(filepath.Join(dir, ".mise-a-jour.zip"))
	// What Capsule no longer ships, once the files that replace it are here: the old separate player and its SDL, the
	// cores under their old names.
	if _, err := os.Stat(filepath.Join(dir, "capsule_gb.dll")); err == nil {
		for _, name := range []string{"pokedaisy.exe", "SDL2.dll", "pokedaisy_gbc_libretro.dll", "pokedaisy_ds_libretro.dll",
			filepath.Join("licenses", "SDL2-zlib.txt")} {
			os.Remove(filepath.Join(dir, name))
		}
	}
}

// keptFolder: the player's folders, which an update never touches.
func keptFolder(dir, path string) bool {
	rel, err := filepath.Rel(dir, path)
	if err != nil {
		return false
	}
	first := strings.Split(filepath.ToSlash(rel), "/")[0]
	switch strings.ToLower(first) {
	case "roms", "saves", "states", "capsule", "backups":
		return true
	}
	return false
}

// checkUpdate: true when a newer Capsule was put in place and has run (this one then just ends).
// latestVersion: the published Capsule's version, when it's newer than this one.
func latestVersion() (string, bool) {
	if version == "dev" || os.Getenv("CAPSULE_NO_UPDATE") != "" {
		return "", false
	}
	client := &http.Client{Timeout: 8 * time.Second}
	resp, err := client.Get(updateVersionURL)
	if err != nil {
		return "", false
	}
	body, _ := io.ReadAll(io.LimitReader(resp.Body, 64))
	resp.Body.Close()
	latest := strings.TrimSpace(string(body))
	if resp.StatusCode != 200 || !newerVersion(latest, version) {
		return "", false
	}
	return latest, true
}

// fetchUpdate: the published Capsule downloaded and put in place of this one's files.
func fetchUpdate(dir string) error {
	zipPath := filepath.Join(dir, ".mise-a-jour.zip")
	if err := download(updateZipURL, zipPath); err != nil {
		return err
	}
	defer os.Remove(zipPath)
	return install(dir, zipPath)
}

// startCapsule: the (new) Capsule.exe started, not waited for; it doesn't look for an update again.
func startCapsule(dir string, args []string) error {
	cmd := exec.Command(filepath.Join(dir, "Capsule.exe"), args...)
	cmd.Dir = dir
	cmd.Env = append(os.Environ(), "CAPSULE_NO_UPDATE=1")
	return cmd.Start()
}

// checkUpdate (the console's flow): a newer Capsule published is put in place and started instead of this one.
func checkUpdate(dir string, args []string) bool {
	cleanOldFiles(dir)
	latest, ok := latestVersion()
	if !ok {
		return false
	}
	fmt.Printf("Mise à jour : Capsule %s est disponible (tu as la %s).\n", latest, version)
	fmt.Println("Téléchargement…")
	if err := fetchUpdate(dir); err != nil {
		fmt.Println("  La mise à jour n'a pas pu être installée :", err)
		fmt.Println("  Capsule se lance dans sa version actuelle.")
		fmt.Println()
		return false
	}
	fmt.Printf("Capsule %s est installé. Redémarrage…\n\n", latest)
	cmd := exec.Command(filepath.Join(dir, "Capsule.exe"), args...)
	cmd.Dir = dir
	cmd.Stdin, cmd.Stdout, cmd.Stderr = os.Stdin, os.Stdout, os.Stderr
	cmd.Env = append(os.Environ(), "CAPSULE_NO_UPDATE=1")
	if err := cmd.Run(); err != nil {
		if exit, ok := err.(*exec.ExitError); ok {
			os.Exit(exit.ExitCode())
		}
		fmt.Println("Le nouveau Capsule n'a pas pu démarrer :", err)
		return false
	}
	return true
}

func download(url, path string) error {
	client := &http.Client{Timeout: 10 * time.Minute}
	resp, err := client.Get(url)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	if resp.StatusCode != 200 {
		return fmt.Errorf("serveur %d", resp.StatusCode)
	}
	tmp := path + ".part"
	f, err := os.Create(tmp)
	if err != nil {
		return err
	}
	_, err = io.Copy(f, resp.Body)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		os.Remove(tmp)
		return err
	}
	return os.Rename(tmp, path)
}

// install puts the archive's files (inside its "Capsule/" folder) in place of this folder's: each one in use is
// renamed NAME.old first; on a failure, the ones already replaced go back.
func install(dir, zipPath string) error {
	r, err := zip.OpenReader(zipPath)
	if err != nil {
		return err
	}
	defer r.Close()
	type moved struct{ path, old string }
	var done []moved
	undo := func() {
		for i := len(done) - 1; i >= 0; i-- {
			os.Remove(done[i].path)
			if done[i].old != "" {
				os.Rename(done[i].old, done[i].path)
			}
		}
	}
	for _, f := range r.File {
		name := filepath.ToSlash(f.Name)
		if i := strings.Index(name, "/"); i >= 0 && strings.EqualFold(name[:i], "Capsule") {
			name = name[i+1:]
		}
		if name == "" || strings.HasSuffix(name, "/") || strings.Contains(name, "..") {
			continue
		}
		target := filepath.Join(dir, filepath.FromSlash(name))
		if keptFolder(dir, target) {
			continue
		}
		if err := os.MkdirAll(filepath.Dir(target), 0o755); err != nil {
			undo()
			return err
		}
		src, err := f.Open()
		if err != nil {
			undo()
			return err
		}
		tmp := target + ".new"
		out, err := os.Create(tmp)
		if err == nil {
			_, err = io.Copy(out, src)
			if cerr := out.Close(); err == nil {
				err = cerr
			}
		}
		src.Close()
		if err != nil {
			os.Remove(tmp)
			undo()
			return err
		}
		old := ""
		if _, err := os.Stat(target); err == nil {
			old = oldName(target)
			if err := os.Rename(target, old); err != nil {
				os.Remove(tmp)
				undo()
				return fmt.Errorf("%s est utilisé (ferme le jeu) : %v", name, err)
			}
		}
		if err := os.Rename(tmp, target); err != nil {
			if old != "" {
				os.Rename(old, target)
			}
			undo()
			return err
		}
		done = append(done, moved{target, old})
	}
	return nil
}

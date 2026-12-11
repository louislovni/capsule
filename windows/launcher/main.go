// Capsule for Windows: its window (ui_windows.go, app.go) signs in to the Capsule account, brings the saves in from the
// cloud, plays the games (the cores beside this program) and sends the saves back.
// Same account, same files and same rules as the iPhone app (App/Online/CloudSync.swift).
package main

import (
	"fmt"
	"os"
	"path/filepath"
)

// Set at build time (-ldflags -X): the Google OAuth client of type "Desktop app".
var (
	googleClientID     = ""
	googleClientSecret = ""
	version            = "dev"
)

func main() {
	exe, err := os.Executable()
	if err != nil {
		fail(err)
	}
	dir := filepath.Dir(exe)
	for _, sub := range []string{"roms", "saves", "states"} {
		os.MkdirAll(filepath.Join(dir, sub), 0o755)
	}
	migrateOldNames(dir)
	fmt.Printf("Capsule %s pour Windows\n\n", version)

	args := os.Args[1:]
	if len(args) > 0 && (args[0] == "--deconnexion" || args[0] == "--logout") {
		signOut(dir)
		fmt.Println("Déconnecté. Au prochain lancement, Capsule redemandera ton compte Google.")
		pause()
		return
	}
	// "Changer de compte.bat": signed out, then straight to Google's account picker.
	if len(args) > 0 && args[0] == "--changer-de-compte" {
		signOut(dir)
		fmt.Println("Déconnecté. Choisis le compte Google à utiliser sur ce PC.")
		fmt.Println()
	}
	offline := len(args) > 0 && args[0] == "--hors-ligne"
	// Capsule's window (Windows 10 / 11): the games, the account, the friends - and the updates, in the background.
	if runWindow(dir, offline) {
		return
	}
	fmt.Println("Capsule a besoin de WebView2, le moteur web de Microsoft (déjà présent sur Windows 10 et 11 à jour).")
	fmt.Println("Installe-le depuis https://go.microsoft.com/fwlink/p/?LinkId=2124703 puis relance Capsule.")
	pause()
}

func fail(err error) {
	fmt.Println("Erreur :", err)
	pause()
	os.Exit(1)
}

func pause() {
	fmt.Println("\nAppuie sur Entrée pour fermer.")
	var line string
	fmt.Scanln(&line)
}

func plural(n int, one, many string) string {
	if n > 1 {
		return fmt.Sprintf("%d %s", n, many)
	}
	return fmt.Sprintf("%d %s", n, one)
}

// migrateOldNames: the folders the PC had from PokeDaisy, moved over once to Capsule's names - in saves/, pokedaisy/
// (the GBA core's settings), pokedaisy-ds/ (the DS core's) and pokedaisy-backups/ (the saves' copies) become capsule/,
// capsule-ds/ and capsule-backups/. Before the cores or this program write the new ones; a new one already there:
// the old one's files it lacks moved into it.
func migrateOldNames(dir string) {
	saves := filepath.Join(dir, "saves")
	for _, n := range [][2]string{{"pokedaisy", "capsule"}, {"pokedaisy-ds", "capsule-ds"}, {"pokedaisy-backups", "capsule-backups"}} {
		from, to := filepath.Join(saves, n[0]), filepath.Join(saves, n[1])
		if _, err := os.Stat(from); err != nil {
			continue
		}
		if _, err := os.Stat(to); err != nil {
			os.Rename(from, to)
			continue
		}
		entries, _ := os.ReadDir(from)
		for _, e := range entries {
			if _, err := os.Stat(filepath.Join(to, e.Name())); err != nil {
				os.Rename(filepath.Join(from, e.Name()), filepath.Join(to, e.Name()))
			}
		}
		os.Remove(from) // (only when emptied)
	}
}

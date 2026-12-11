// Capsule for Windows: signs in to the Capsule account, brings the saves in from the cloud,
// plays the game (the cores beside this program) and sends the saves back when it closes.
// Same account, same files and same rules as the iPhone app (App/Online/CloudSync.swift).
package main

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"time"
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
	// Capsule's window (Windows 10 / 11): the games, the account, the friends - and the updates, in the background;
	// "--console" keeps the old flow.
	if !(len(args) > 0 && args[0] == "--console") && runWindow(dir, offline) {
		return
	}
	// A newer Capsule published: put in place and started instead of this one.
	if !offline && checkUpdate(dir, args) {
		return
	}

	var account *Account
	if !offline {
		account, err = signIn(dir)
		if err != nil {
			fmt.Println("Connexion impossible :", err)
			fmt.Println("Le jeu se lance quand même, sans synchronisation.")
			fmt.Println()
		}
	}
	if account != nil {
		if err := useAccountFolders(dir, account.UID); err != nil {
			fail(err)
		}
		fmt.Println("Pour changer de compte : ferme Capsule et lance « Changer de compte.bat ».")
		fmt.Println()
	}
	if account != nil {
		syncNow(dir, account, "Récupération des sauvegardes du cloud…")
	}

	// COMPATIBLE GAMES in PokeDaisy's game list (X / Y): the list beside this program, the player's games recognised.
	if err := writeCompat(dir); err != nil && !os.IsNotExist(err) {
		fmt.Println("Liste des jeux compatibles indisponible :", err)
	}

	game := filepath.Join(dir, "pokedaisy.exe")
	cmd := exec.Command(game, "--data", dir)
	cmd.Dir = dir
	cmd.Stdout = nil
	cmd.Stderr = nil
	// The co-op relay and the friends, through this program (relay.go, social.go).
	if port := startBridge(newSocial(account)); port != 0 {
		cmd.Env = append(os.Environ(), fmt.Sprintf("CAPSULE_BRIDGE=%d", port))
	}
	if account != nil {
		fmt.Println("Le jeu est lancé. Chaque sauvegarde faite dans le jeu part dans le cloud quelques secondes après.")
	} else {
		fmt.Println("Le jeu est lancé.")
	}
	done := make(chan struct{})
	watching := make(chan struct{})
	if account != nil {
		go func() {
			watchSaves(dir, account, 10*time.Second, 5*time.Second, done)
			close(watching)
		}()
	} else {
		close(watching)
	}
	if err := cmd.Run(); err != nil {
		fmt.Println("Le jeu s'est arrêté :", err)
	}
	close(done)
	<-watching // a push under way ends before the last sync

	if account != nil {
		syncNow(dir, account, "Envoi des sauvegardes…")
	}
	fmt.Println("\nÀ bientôt !")
	time.Sleep(2 * time.Second)
}

func syncNow(dir string, account *Account, title string) {
	fmt.Println(title)
	report, err := syncSaves(dir, account)
	if err != nil {
		fmt.Println("  Échec de la synchronisation :", err)
		fmt.Println()
		return
	}
	fmt.Println(" ", report)
	fmt.Println()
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

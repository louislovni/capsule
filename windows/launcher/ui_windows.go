//go:build windows

package main

// Capsule's window on Windows: the home screen (ui/, served by app.go) in WebView2, the Edge engine Windows 10 and 11
// ship. Without it (an old Windows without the runtime), false: the console's flow runs as before.

import (
	"os"
	"path/filepath"
	"time"

	webview2 "github.com/jchv/go-webview2"
)

func runWindow(dir string, offline bool) bool {
	app := newApp(dir, offline)
	addr, err := app.serve()
	if err != nil {
		return false
	}
	data := filepath.Join(os.Getenv("LOCALAPPDATA"), "Capsule", "WebView2")
	w := webview2.NewWithOptions(webview2.WebViewOptions{
		Debug:     false,
		AutoFocus: true,
		DataPath:  data,
		WindowOptions: webview2.WindowOptions{
			Title:  "Capsule",
			Width:  1280,
			Height: 800,
			IconId: 0,
			Center: true,
		},
	})
	if w == nil {
		return false
	}
	defer w.Destroy()
	w.SetSize(1000, 640, webview2.HintMin)
	app.embed = newEmbedder(uintptr(w.Window()), w.Dispatch, dir).hooks() // the game inside this window (embed_windows.go)
	app.start()
	w.Navigate(addr)
	w.Run()
	// Closed while a game runs: the game inside closes too (embed_windows.go; one put apart goes on); its saves go up
	// once it is closed (the watcher's last push).
	for i := 0; i < 600 && app.isPlaying(); i++ {
		time.Sleep(time.Second)
	}
	return true
}

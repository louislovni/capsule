//go:build !windows

package main

// runWindow: Capsule's window is Windows' own (ui_windows.go); elsewhere (the tests' Linux) the console runs instead.
func runWindow(dir string, offline bool) bool { return false }

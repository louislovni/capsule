//go:build !windows

package main

// No co-op without the Windows bridge (the tests).
func openCoop(dir string, core gameCore, romPath, sav string, launcherPort int, join string) coopLink {
	return nil
}

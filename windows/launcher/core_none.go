//go:build !windows && !lrcgo

package main

import "errors"

// No bridge here (the launcher's tests without -tags lrcgo): no game plays.
func openCore(dir, corePath, rom, sav, dataDir, panel string) (gameCore, error) {
	return nil, errors.New("pas de cœur ici")
}

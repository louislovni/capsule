//go:build !windows

package main

import "errors"

// No sound here (the tests): the game goes by the timer.
func openAudio(rate int) (audioOut, error) { return nil, errors.New("pas de son ici") }

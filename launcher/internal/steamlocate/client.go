// Package steamlocate prepares SteamOS's Proton runtime for an already
// selected game executable. It never chooses a game installation.
package steamlocate

import (
	"errors"
	"os"
	"path/filepath"
)

// SteamRoot gives recovery the primary Steam prefix location without requiring
// an intact game, app manifest, Proton tool or loader.
func SteamRoot(gameExe string) (string, error) {
	plan, err := steamPaths(gameExe)
	return plan.Root, err
}

func steamPaths(gameExe string) (ProtonPlan, error) {
	game := filepath.Dir(gameExe)
	common := filepath.Dir(filepath.Dir(game))
	apps := filepath.Dir(common)
	if !filepath.IsAbs(gameExe) || filepath.Clean(gameExe) != gameExe ||
		filepath.Base(gameExe) != "armoredcore6.exe" || filepath.Base(game) != "Game" ||
		filepath.Base(common) != "common" || filepath.Base(apps) != "steamapps" {
		return ProtonPlan{}, errors.New("on SteamOS, install Tandem inside the game's steamapps/common/<game>/Game folder")
	}
	library := filepath.Dir(apps)
	// The game library can be on an SD card. Only look for the Steam
	// client here, never open its library index or look for another game.
	for _, candidate := range clientRoots(library) {
		if !filepath.IsAbs(candidate) {
			continue
		}
		root, err := filepath.EvalSymlinks(candidate)
		if err != nil {
			continue
		}
		if info, err := os.Stat(filepath.Join(root, "steamapps")); err == nil && info.IsDir() {
			return ProtonPlan{Root: root, library: library}, nil
		}
	}
	return ProtonPlan{}, errors.New("cannot locate the Steam client for Proton. Open Steam in Desktop Mode")
}

func clientRoots(library string) []string {
	var roots []string
	if info, err := os.Stat(filepath.Join(library, "config", "config.vdf")); err == nil && info.Mode().IsRegular() {
		roots = append(roots, library)
	}
	if data := os.Getenv("XDG_DATA_HOME"); filepath.IsAbs(data) {
		roots = append(roots, filepath.Join(data, "Steam"))
	}
	home, err := os.UserHomeDir()
	if err != nil {
		return roots
	}
	for _, base := range []string{home, filepath.Join(home, ".var/app/com.valvesoftware.Steam")} {
		for _, subdir := range []string{".local/share/Steam", ".steam/steam", ".steam/root"} {
			roots = append(roots, filepath.Join(base, subdir))
		}
	}
	return append(roots, filepath.Join(home, ".steam/debian-installation"))
}

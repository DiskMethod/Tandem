//go:build !windows

package steamlocate

import (
	"os"
	"path/filepath"
)

func clientRoots() []string {
	var roots []string
	if data := os.Getenv("XDG_DATA_HOME"); data != "" {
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

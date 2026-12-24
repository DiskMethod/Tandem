// Package gamepath shares the installation layout between launch and recovery.
package gamepath

import (
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"strings"
)

func named(path, name string) bool {
	base := filepath.Base(path)
	return base == name || runtime.GOOS == "windows" && strings.EqualFold(base, name)
}

// Directory returns the Game folder containing the actual Tandem installation.
// Recovery also uses this path when the game files are missing or damaged.
func Directory(home string) (string, error) {
	misplaced := errors.New("place the Tandem folder directly inside AC6's Game folder, next to armoredcore6.exe (Game/Tandem)")
	if !filepath.IsAbs(home) {
		return "", misplaced
	}
	real, err := filepath.EvalSymlinks(home)
	if err != nil || !named(real, "Tandem") || !named(filepath.Dir(real), "Game") {
		return "", misplaced
	}
	if st, err := os.Lstat(real); err != nil || !st.IsDir() {
		return "", misplaced
	}
	return filepath.Dir(real), nil
}

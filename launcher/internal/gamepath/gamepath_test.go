package gamepath

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestDirectoryRequiresGameTandem(t *testing.T) {
	root := filepath.Join(t.TempDir(), "My Steam Library", "AC6")
	game := filepath.Join(root, "Game")
	home := filepath.Join(game, "Tandem")
	if err := os.MkdirAll(home, 0700); err != nil {
		t.Fatal(err)
	}
	want, err := filepath.EvalSymlinks(game)
	if err != nil {
		t.Fatal(err)
	}
	// Recovery needs the directory even if the game executable is gone.
	if got, err := Directory(home); err != nil || got != want {
		t.Fatalf("got %q, %v; want %q", got, err, want)
	}
	for _, rel := range []string{
		"Tandem", "Game", "Game/Other", "Game/Mods/Tandem",
		"Game/Tandem/Tandem", "Game/Tandem/Tandem Files",
	} {
		path := filepath.Join(root, filepath.FromSlash(rel))
		if err := os.MkdirAll(path, 0700); err != nil {
			t.Fatal(err)
		}
		if got, err := Directory(path); err == nil || got != "" || !strings.Contains(err.Error(), "Game/Tandem") {
			t.Errorf("misplaced %q: got %q, %v", rel, got, err)
		}
	}
	t.Chdir(root)
	if _, err := Directory(filepath.Join("Game", "Tandem")); err == nil {
		t.Error("accepted a working-directory-relative path")
	}
}

func TestDirectoryChecksPhysicalLocation(t *testing.T) {
	root := t.TempDir()
	home := filepath.Join(root, "Game", "Tandem")
	outside := filepath.Join(root, "Downloads", "Tandem")
	for _, path := range []string{filepath.Dir(home), outside} {
		if err := os.MkdirAll(path, 0700); err != nil {
			t.Fatal(err)
		}
	}
	if _, err := Directory(home); err == nil {
		t.Fatal("accepted a missing installation folder")
	}
	if err := os.Symlink(outside, home); err != nil {
		t.Skipf("symlinks unavailable: %v", err)
	}
	if _, err := Directory(home); err == nil {
		t.Fatal("accepted a folder physically outside Game")
	}
}

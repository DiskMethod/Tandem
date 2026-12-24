package campaign

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"testing"
)

func TestProtonProfileSelection(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("Proton library layout")
	}
	root, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	install := filepath.Join(root, "Other Disk", "steamapps")
	paths := Paths{
		SteamRoot: filepath.Join(root, "Steam"),
		GameExe:   filepath.Join(install, "common", "AC6", "Game", "armoredcore6.exe"),
	}
	profile := filepath.Join("compatdata", "1888160", "pfx", "drive_c",
		"users", "steamuser", "AppData", "Roaming", "ArmoredCore6")
	installed := filepath.Join(install, profile)
	primary := filepath.Join(paths.SteamRoot, "steamapps", profile)
	check := func(want string) {
		t.Helper()
		if got, err := gameProfiles(paths); err != nil || got != want {
			t.Fatalf("got %s, want %s: %v", got, want, err)
		}
	}
	check(installed) // First launch, no profile created yet.
	if exists(installed) {
		t.Fatal("looking up the game created a save folder")
	}
	makeFile(t, filepath.Join(primary, "marker"), "primary")
	check(primary)
	// The game's new prefix has no profile yet. Never lock, repair,
	// or restore the old profile on the primary drive instead.
	prefix := filepath.Join(install, "compatdata", "1888160")
	if err := os.MkdirAll(prefix, 0700); err != nil {
		t.Fatal(err)
	}
	check(installed)
	if exists(installed) {
		t.Fatal("profile lookup must not populate an empty prefix")
	}
	makeFile(t, installed, "this is a file, not a save directory")
	if _, err := gameProfiles(paths); !errors.Is(err, errProfile) {
		t.Fatal("silently switched to another profile after a directory error")
	}
	if err := os.Remove(installed); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(filepath.Join(root, "missing"), installed); err != nil {
		t.Fatal(err)
	}
	if _, err := gameProfiles(paths); !errors.Is(err, errProfile) {
		t.Fatal("followed a broken link into a different library")
	}
	if err := os.Remove(installed); err != nil {
		t.Fatal(err)
	}
	makeFile(t, filepath.Join(installed, "marker"), "installed")
	check(installed)
}

func TestDedicatedBackup(t *testing.T) {
	root := t.TempDir()
	name := "70000000000000001"
	acct := filepath.Join(root, name)
	file := filepath.Join(acct, save)
	vanillaPath := filepath.Join(acct, "AC60000.sl2")
	makeFile(t, vanillaPath, "unchanged")
	makeFile(t, filepath.Join(acct, "AC60000.talpha"), "old")
	v, e := localVault(root, name, 3)
	if e != nil || v.backup() != nil || exists(v.home) {
		t.Fatal("backed up unrelated data")
	}
	dir := filepath.Join(v.home, "Duo")
	read := func() duoIndex {
		t.Helper()
		var r duoIndex
		b, e := os.ReadFile(filepath.Join(dir, "backups.json"))
		if e != nil || json.Unmarshal(b, &r) != nil {
			t.Fatalf("missing backup index: %v", e)
		}
		return r
	}
	path := func(text string) string { return filepath.Join(dir, filenameFor(stamp([]byte(text)))) }
	for _, data := range []string{"one", "one", "two", "tri"} {
		makeFile(t, file, data)
		if data == "two" {
			makeFile(t, file+".bak", "one")
		}
		if data == "tri" {
			makeFile(t, file+".bak", "two")
		}
		if e := v.backup(); e != nil {
			t.Fatal(e)
		}
		if read().Latest.Main != stamp([]byte(data)) || !exists(path(data)) {
			t.Fatal("wrong copy")
		}
	}
	r := read()
	if r.Latest.Backup != r.Previous.Main || !exists(path("one")) {
		t.Fatal("shared object lost")
	}
	makeFile(t, file, "new")
	makeFile(t, file+".bak", "tri")
	if e := v.backup(); e != nil || exists(path("one")) || !exists(path("two")) {
		t.Fatalf("rotation: %v", e)
	}
	latest := read()
	makeFile(t, file, "incomplete")
	if v.backup() == nil || read() != latest {
		t.Fatal("accepted partial main")
	}
	makeFile(t, file, "new")
	makeFile(t, path("new"), "bad")
	if v.backup() != nil || read() != latest {
		t.Fatal("damaged rolling copy with exact intact source did not recover")
	}
	bad, e := filepath.Glob(filepath.Join(dir, "snapshot-damaged-*.bin"))
	if e != nil || len(bad) != 1 {
		t.Fatal("no preserved damage")
	}
	for p, want := range map[string]string{path("new"): "new", bad[0]: "bad"} {
		if data, e := os.ReadFile(p); e != nil || string(data) != want {
			t.Fatal("bad snapshot replacement", e)
		}
	}
	for f, want := range map[string]string{file: "new", file + ".bak": "tri", vanillaPath: "unchanged", filepath.Join(acct, "AC60000.talpha"): "old"} {
		if b, e := os.ReadFile(f); e != nil || string(b) != want {
			t.Fatal("modified game data")
		}
	}
}

func TestDedicatedBackupLinks(t *testing.T) {
	root := t.TempDir()
	name := "70000000000000001"
	acct := filepath.Join(root, name)
	file := filepath.Join(acct, save)
	makeFile(t, file, "abc")
	v, e := localVault(root, name, 3)
	if e != nil {
		t.Fatal(e)
	}
	if e = os.Symlink(file, file+".bak"); e != nil {
		t.Skip("symlinks not available")
	}
	if v.backup() == nil {
		t.Fatal("accepted backup symlink")
	}
	if e = os.Remove(file + ".bak"); e != nil {
		t.Fatal(e)
	}
	if e = os.Symlink(t.TempDir(), filepath.Join(v.home, "Duo", "unmanaged")); e != nil {
		t.Fatal(e)
	}
	if e = v.backup(); e != nil {
		t.Fatal(e)
	}
	if _, e = os.Lstat(filepath.Join(v.home, "Duo", "unmanaged")); e != nil {
		t.Fatal("touched unrelated link")
	}
}

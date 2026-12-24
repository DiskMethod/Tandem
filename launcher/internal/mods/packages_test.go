package mods

import (
	"archive/zip"
	"bytes"
	"os"
	"path/filepath"
	"testing"
)

// Small, synthetic package. No downloads, game data or actual saves.
func TestLocalOverhaul(t *testing.T) {
	home := t.TempDir()
	for _, dir := range []string{"Mods", "Tandem Files"} {
		if err := os.Mkdir(filepath.Join(home, dir), 0700); err != nil {
			t.Fatal(err)
		}
	}
	var payload bytes.Buffer
	z := zip.NewWriter(&payload)
	var inventoryRows []fileRecord
	for path, value := range map[string]string{"regulation.bin": "settings", "map/MapStudio/area.msb.dcx": "map", "Readme.txt": "notes"} {
		w, err := z.Create(path)
		if err != nil {
			t.Fatal(err)
		}
		if _, err = w.Write([]byte(value)); err != nil {
			t.Fatal(err)
		}
		if path != "Readme.txt" {
			sum, _ := digest(bytes.NewBufferString(value))
			inventoryRows = append(inventoryRows, fileRecord{path, int64(len(value)), sum})
		}
	}
	if err := z.Close(); err != nil {
		t.Fatal(err)
	}
	download := filepath.Join(home, "Mods", "any name.ZIP")
	if err := os.WriteFile(download, payload.Bytes(), 0600); err != nil {
		t.Fatal(err)
	}
	original := releases[Inferno]
	t.Cleanup(func() { releases[Inferno] = original })
	spec := original
	spec.archive, _ = digest(bytes.NewReader(payload.Bytes()))
	spec.size = int64(payload.Len())
	spec.count = len(inventoryRows)
	spec.payload = inventory(inventoryRows)
	releases[Inferno] = spec
	lib, err := Inspect(home)
	if err != nil || !lib.Has(Original) || !lib.Has(Inferno) || lib.Has(Armoury) {
		t.Fatal("incorrect available profiles", err)
	}
	for _, id := range []uint32{Original, Inferno, Inferno} {
		if err = lib.Prepare(id, nil); err != nil {
			t.Fatal(err)
		}
	}
	if err = lib.Prepare(Armoury, nil); err == nil {
		t.Fatal("prepared an absent overhaul")
	}
	if _, err = os.Stat(filepath.Join(lib.packagePath(Inferno), "Readme.txt")); !os.IsNotExist(err) {
		t.Fatal("loaded a non-game file")
	}
	target := filepath.Join(lib.packagePath(Inferno), "regulation.bin")
	if err = os.WriteFile(target, []byte("user data"), 0600); err != nil {
		t.Fatal(err)
	}
	if err = lib.Prepare(Inferno, nil); err == nil {
		t.Fatal("accepted altered installed content")
	}
	if data, err := os.ReadFile(target); err != nil || string(data) != "user data" {
		t.Fatal("overwrote modified data")
	}
	if err = os.WriteFile(download, make([]byte, payload.Len()), 0600); err != nil {
		t.Fatal(err)
	}
	lib, err = Inspect(home)
	if err != nil || lib.Has(Inferno) || !lib.Has(Original) {
		t.Fatal("accepted a same-length replacement or lost Original")
	}
}

func TestArchiveAssets(t *testing.T) {
	for _, path := range []string{"../regulation.bin", "bin/run.exe", "patch.dll", "me3.toml", "map/../zone.dcx", "mod/saves.bin", ".ignored/asset.dcx", "other.me3"} {
		if asset(path) {
			t.Fatalf("not a loadable asset: %q", path)
		}
	}
}

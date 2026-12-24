package mods

import (
	"archive/zip"
	"bytes"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

const fixtureMap = "map/MapStudio/area.msb.dcx"

func writeFixture(t *testing.T, root, name, data string) {
	t.Helper()
	path := filepath.Join(root, name)
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(data), 0600); err != nil {
		t.Fatal(err)
	}
}

// The two synthetic releases use the same filenames, but different bytes.
func folderFixture(t *testing.T, home, name string, id uint32) string {
	t.Helper()
	root := filepath.Join(home, "Mods", name)
	if err := os.MkdirAll(filepath.Join(home, "Tandem Files"), 0700); err != nil {
		t.Fatal(err)
	}
	old := releases[id]
	t.Cleanup(func() { releases[id] = old })
	var files []fileRecord
	for _, path := range []string{"regulation.bin", fixtureMap} {
		data := Name(id) + path
		writeFixture(t, root, path, data)
		sum, err := digest(strings.NewReader(data))
		if err != nil {
			t.Fatal(err)
		}
		files = append(files, fileRecord{path, int64(len(data)), sum})
	}
	releases[id].regulationBytes = int64(len(Name(id) + "regulation.bin"))
	releases[id].count, releases[id].payload = len(files), inventory(files)
	return root
}

func TestExtractedOverhauls(t *testing.T) {
	home := t.TempDir()
	a := folderFixture(t, home, "My ACs 甲", Armoury)
	b := folderFixture(t, home, "A download (2)/Rubicon's Inferno", Inferno)
	ignored := []string{".DS_Store", "map/Thumbs.db", "Readme.txt", "map/area.prev", "map/a.dsaproj", "map/b.dsasbak"}
	for _, name := range ignored {
		writeFixture(t, a, name, "notes")
	}
	lib, err := Inspect(home)
	if err != nil || !lib.Has(Original) || !lib.Has(Armoury) || !lib.Has(Inferno) {
		t.Fatal("expected both folders beside Original", err)
	}
	for _, id := range []uint32{Armoury, Inferno} {
		if err := lib.Prepare(id, nil); err != nil {
			t.Fatal(err)
		}
		for _, name := range []string{"regulation.bin", fixtureMap} {
			data, err := os.ReadFile(filepath.Join(lib.packagePath(id), name))
			if err != nil || string(data) != Name(id)+name {
				t.Fatalf("%s: wrong content for %s: %v", Name(id), name, err)
			}
		}
	}
	for _, name := range ignored {
		if _, err := os.Lstat(filepath.Join(lib.packagePath(Armoury), name)); !os.IsNotExist(err) {
			t.Fatalf("staged non-game file %s", name)
		}
	}
	if err := os.Rename(b, filepath.Join(home, "removed")); err != nil {
		t.Fatal(err)
	}
	writeFixture(t, a, fixtureMap, strings.Repeat("x", len(Name(Armoury)+fixtureMap)))
	lib, err = Inspect(home)
	if err != nil || lib.Installed != 1 || lib.Prepare(Armoury, nil) == nil || lib.Prepare(Inferno, nil) == nil {
		t.Fatal("cached packages kept removed or changed overhauls active", err)
	}
}

func TestIncompleteOrMixedFolders(t *testing.T) {
	for _, problem := range []string{"missing regulation", "split", "altered", "extra asset", "program", "symlink"} {
		t.Run(problem, func(t *testing.T) {
			home := t.TempDir()
			root := folderFixture(t, home, "unpacked", Armoury)
			item := filepath.Join(root, fixtureMap)
			switch problem {
			case "missing regulation":
				if err := os.Remove(filepath.Join(root, "regulation.bin")); err != nil {
					t.Fatal(err)
				}
			case "split":
				if err := os.Rename(filepath.Join(root, "map"), filepath.Join(home, "Mods", "map")); err != nil {
					t.Fatal(err)
				}
			case "altered":
				writeFixture(t, root, fixtureMap, strings.Repeat("x", len(Name(Armoury)+fixtureMap)))
			case "extra asset":
				writeFixture(t, root, "map/extra.dcx", "extra")
			case "program":
				writeFixture(t, root, "bin/setup.exe", "unexpected")
			case "symlink":
				outside := filepath.Join(home, "elsewhere")
				if err := os.Rename(item, outside); err != nil {
					t.Fatal(err)
				}
				if err := os.Symlink(outside, item); err != nil {
					t.Skipf("symlinks unavailable: %v", err)
				}
			}
			lib, err := Inspect(home)
			if err != nil || lib.Installed != 1 {
				t.Fatal("expected only Original", err)
			}
		})
	}
}

func TestFolderChangedBeforePrepare(t *testing.T) {
	home := t.TempDir()
	root := folderFixture(t, home, "mod", Inferno)
	lib, err := Inspect(home)
	if err != nil || !lib.Has(Inferno) {
		t.Fatal("missing extracted download", err)
	}
	writeFixture(t, root, fixtureMap, strings.Repeat("x", len(Name(Inferno)+fixtureMap)))
	if err := lib.Prepare(Inferno, nil); err == nil {
		t.Fatal("published changed source")
	}
	if _, err := os.Lstat(lib.packagePath(Inferno)); !os.IsNotExist(err) {
		t.Fatal("failed import left a live package")
	}
}

func syntheticZip(t *testing.T, home string) string {
	t.Helper()
	root := folderFixture(t, home, "one copy", Inferno)
	var buf bytes.Buffer
	z := zip.NewWriter(&buf)
	if err := z.AddFS(os.DirFS(root)); err != nil {
		t.Fatal(err)
	}
	if err := z.Close(); err != nil {
		t.Fatal(err)
	}
	releases[Inferno].size = int64(buf.Len())
	releases[Inferno].archive, _ = digest(bytes.NewReader(buf.Bytes()))
	writeFixture(t, home, "Mods/second copy.ZIP", buf.String())
	return root
}

func TestArchiveAndFolderAreOneChoice(t *testing.T) {
	home := t.TempDir()
	syntheticZip(t, home)
	lib, err := Inspect(home)
	if err != nil || lib.Installed != 1|1<<Inferno || lib.sources[Inferno].extracted {
		t.Fatal("expected Original and one Inferno", err)
	}
	if err := lib.Prepare(Inferno, nil); err != nil {
		t.Fatal(err)
	}
}

func TestMixedFormats(t *testing.T) {
	home := t.TempDir()
	archiveRoot := syntheticZip(t, home)
	if err := os.Rename(archiveRoot, filepath.Join(home, "outside")); err != nil {
		t.Fatal(err)
	}
	folderFixture(t, home, ".", Armoury)
	lib, err := Inspect(home)
	if err != nil || !lib.Has(Inferno) || !lib.Has(Armoury) {
		t.Fatal("missed an extracted profile beside an archive", err)
	}
	for _, id := range []uint32{Armoury, Inferno} {
		if err := lib.Prepare(id, nil); err != nil {
			t.Fatal(err)
		}
		if !verify(lib.packagePath(id), releases[id]) {
			t.Fatal("copied extra files into the prepared package")
		}
	}
}

func TestRejectLinkedPackage(t *testing.T) {
	home := t.TempDir()
	dir := folderFixture(t, home, "my mod", Armoury)
	lib, err := Inspect(home)
	if err != nil || !lib.Has(Armoury) {
		t.Fatal("missing extracted profile", err)
	}
	dest := lib.packagePath(Armoury)
	if err := os.MkdirAll(filepath.Dir(dest), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(dir, dest); err != nil {
		t.Skipf("symlinks unavailable: %v", err)
	}
	if err := lib.Prepare(Armoury, nil); err == nil {
		t.Fatal("used a link in place of the installed package")
	}
}

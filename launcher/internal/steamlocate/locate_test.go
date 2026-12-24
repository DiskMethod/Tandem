package steamlocate

import (
	"fmt"
	"os"
	"path/filepath"
	"runtime"
	"slices"
	"testing"
)

func writeFixture(t *testing.T, path, data string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(data), 0600); err != nil {
		t.Fatal(err)
	}
}

func install(t *testing.T, root, name string) string {
	t.Helper()
	dir := filepath.Join(root, "steamapps", "common", name, "Game")
	writeFixture(t, filepath.Join(dir, "armoredcore6.exe"), "synthetic fixture")
	return dir
}

func TestPrimaryAndExternalLibrary(t *testing.T) {
	root, external, unrelated := t.TempDir(), t.TempDir(), t.TempDir()
	external = filepath.Join(external, "SSD 2", "SteamLibrary")
	first := install(t, root, gameName)
	second := install(t, external, "AC6 テスト")
	install(t, unrelated, gameName)
	writeFixture(t, filepath.Join(external, "steamapps", "appmanifest_1888160.acf"),
		`"AppState" { "appid" "1888160" "installdir" "AC6 テスト" "UserConfig" { "installdir" "bad" } }`)
	writeFixture(t, filepath.Join(root, "steamapps", "libraryfolders.vdf"), fmt.Sprintf("\ufeff"+`"libraryfolders" {
		"0" { "path" %q }
		// "1" { "path" %q }
		"2" { "path" %q "apps" { "999" "100" "path" %q } }
		"3" { "label" "A \"quoted\" label" "path" "relative" }
	}`, root, unrelated, external, unrelated))
	got, err := Find([]string{root, root, external})
	if err != nil || !slices.Equal(got, []string{first, second}) {
		t.Fatalf("multiple libraries: %q, %v", got, err)
	}
	got, err = Find([]string{root})
	if err != nil || !slices.Equal(got, []string{first, second}) {
		t.Fatalf("index only: %q, %v", got, err)
	}
}

func TestLegacyAndWindowsEscaping(t *testing.T) {
	root, external := t.TempDir(), t.TempDir()
	game := install(t, external, gameName)
	path := filepath.Join(root, "config", "libraryfolders.vdf")
	writeFixture(t, path, fmt.Sprintf(`"LibraryFolders" {"1" %q "2" {"Path" "D:\\Steam Games\\Library" }}`, external))
	m, err := readMetadata(path)
	if err != nil || !slices.Equal(m.libraries, []string{external, `D:\Steam Games\Library`}) {
		t.Fatalf("VDF paths: %q, %v", m.libraries, err)
	}
	// Do not inspect any real Windows drive, even on a Windows test host.
	writeFixture(t, path, fmt.Sprintf(`"LibraryFolders" {"1" %q}`, external))
	got, err := Find([]string{root})
	if err != nil || !slices.Equal(got, []string{game}) {
		t.Fatalf("legacy config: %q, %v", got, err)
	}
}

func TestMissingMalformedAndWrongApp(t *testing.T) {
	root := t.TempDir()
	// A compatibility prefix and another app's manifest aren't installations.
	install(t, filepath.Join(root, "steamapps/compatdata/1888160/pfx"), gameName)
	writeFixture(t, filepath.Join(root, "steamapps/appmanifest_1.acf"), "not a VDF")
	if got, err := Find([]string{root, "", "../relative"}); err != nil || len(got) != 0 {
		t.Fatalf("missing: %q, %v", got, err)
	}
	path := filepath.Join(root, "steamapps/libraryfolders.vdf")
	writeFixture(t, path, `"libraryfolders" { "0" { "path" "/unfinished"`)
	if _, err := Find([]string{root}); err == nil {
		t.Fatal("accepted a truncated library index")
	}
	install(t, root, gameName)
	if got, err := Find([]string{root}); err != nil || len(got) != 1 {
		t.Fatal("broken index hid primary installation")
	}
	writeFixture(t, path, `"libraryfolders" {}`)
	for _, manifest := range []string{
		`"AppState" { "appid" "1" "installdir" "ARMORED CORE VI FIRES OF RUBICON" }`,
		`"AppState" { "appid" "1888160" "installdir" "../other" }`,
	} {
		writeFixture(t, filepath.Join(root, "steamapps/appmanifest_1888160.acf"), manifest)
		if got, err := Find([]string{root}); err == nil || len(got) > 0 {
			t.Fatalf("accepted invalid manifest: %q, %v", got, err)
		}
	}
}

func TestNativeSteamAliases(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("Unix Steam roots only")
	}
	home := t.TempDir()
	t.Setenv("HOME", home)
	t.Setenv("XDG_DATA_HOME", "")
	root := filepath.Join(home, ".local/share/Steam")
	game := install(t, root, gameName)
	if err := os.MkdirAll(filepath.Join(home, ".steam"), 0755); err != nil {
		t.Fatal(err)
	}
	if err := os.Symlink(root, filepath.Join(home, ".steam/steam")); err != nil {
		t.Fatal(err)
	}
	got, err := Discover()
	if err != nil || !slices.Equal(got, []string{game}) {
		t.Fatalf("duplicate aliases: %q, %v", got, err)
	}
}

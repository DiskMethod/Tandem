//go:build !windows

package steamlocate

import (
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func writeFixture(t *testing.T, path, data string) {
	t.Helper()
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(path, []byte(data), 0700); err != nil {
		t.Fatal(err)
	}
}

func steamFixture(t *testing.T) (home, client, disk string) {
	t.Helper()
	home, err := filepath.EvalSymlinks(t.TempDir())
	if err != nil {
		t.Fatal(err)
	}
	t.Setenv("HOME", home)
	t.Setenv("XDG_DATA_HOME", "")
	t.Setenv("XDG_CACHE_HOME", filepath.Join(home, ".cache"))
	client = filepath.Join(home, ".local/share/Steam")
	disk = filepath.Join(home, `SD "card" 外部`)
	writeFixture(t, filepath.Join(client, "config/config.vdf"), `"InstallConfigStore" { "private" "local only" }`)
	// Neither a usable library index nor an indexed game is required.
	writeFixture(t, filepath.Join(client, "steamapps/libraryfolders.vdf"), "unreadable index")
	return home, client, disk
}

func app(t *testing.T, lib, id, folder string) string {
	t.Helper()
	manifest := fmt.Sprintf(`"AppState" { "appid" %q "installdir" %q "UserConfig" { "installdir" "ignored" } }`, id, folder)
	writeFixture(t, filepath.Join(lib, "steamapps", "appmanifest_"+id+".acf"), manifest)
	return filepath.Join(lib, "steamapps/common", folder)
}

func install(t *testing.T, lib string) string {
	t.Helper()
	game := filepath.Join(app(t, lib, appID, "AC6 テスト"), "Game", "armoredcore6.exe")
	writeFixture(t, game, "synthetic fixture")
	return game
}

func runtimeFixture(t *testing.T, lib, id, name string) string {
	t.Helper()
	dir := app(t, lib, id, name)
	writeFixture(t, filepath.Join(dir, "proton"), "tool")
	writeFixture(t, filepath.Join(dir, "toolmanifest.vdf"), "manifest")
	return dir
}

func mapping(entries string) string {
	return `"InstallConfigStore" { "Software" { "Valve" { "Steam" {
		"private" "local only"
		"CompatToolMapping" { ` + entries + ` }
	} } } }`
}

func TestProtonUsesSuppliedLibraryAndPrefix(t *testing.T) {
	home, client, disk := steamFixture(t)
	game := install(t, disk)
	install(t, client) // A second installation must not redirect or block this launch.
	decoy := filepath.Join(home, "Decoy")
	install(t, decoy)
	writeFixture(t, filepath.Join(client, "steamapps/libraryfolders.vdf"),
		fmt.Sprintf(`"libraryfolders" { "0" { "path" %q } "1" { "path" %q } }`, decoy, client))
	writeFixture(t, filepath.Join(client, "legacycompat/Steam.dll"), "runtime")
	writeFixture(t, filepath.Join(client, "ubuntu12_64/gameoverlayrenderer.so"), "lib")
	experimental := runtimeFixture(t, client, "1493710", "Proton - Experimental")
	stable := runtimeFixture(t, disk, "4628710", "Proton 11.0")
	record := func(lib, runtime string) {
		t.Helper()
		writeFixture(t, filepath.Join(lib, "steamapps/compatdata/1888160/config_info"),
			"11.0-100\n"+runtime+"/files/share/fonts/\n")
	}
	record(client, experimental)
	p, err := Proton(game)
	if err != nil || p.Root != client || p.Tool != "proton_experimental" {
		t.Fatalf("primary prefix fallback: %#v, %v", p, err)
	}
	record(disk, stable)
	p, err = Proton(game)
	if err != nil || p.Tool != "proton_11" {
		t.Fatalf("installed prefix: %#v, %v", p, err)
	}
	checkView(t, home, p, disk, client)
	record(disk, filepath.Join(client, "other tool"))
	if _, err := Proton(game); err == nil {
		t.Fatal("used primary runtime despite an unknown recorded installation")
	}
}

func TestProtonKeepsExplicitSelection(t *testing.T) {
	home, client, disk := steamFixture(t)
	game := install(t, disk)
	writeFixture(t, filepath.Join(client, "compatibilitytools.d/GE/compatibilitytool.vdf"), "custom")
	for _, tt := range []struct{ entries, want string }{
		{`"0" { "name" "proton_9" } "123" { "name" "other" }`, "proton_9"},
		{`"1888160" { "name" "GE-Proton" } "0" { "name" "proton_9" }`, "GE-Proton"},
	} {
		writeFixture(t, filepath.Join(client, "config/config.vdf"), mapping(tt.entries))
		p, err := Proton(game)
		if err != nil || p.Tool != tt.want {
			t.Fatalf("wrong explicit choice: %#v, %v", p, err)
		}
		checkView(t, home, p, disk, client)
	}
	writeFixture(t, filepath.Join(client, "config/config.vdf"), `"InstallConfigStore" { "CompatToolMapping" {`)
	runtimeFixture(t, client, "1493710", "Proton - Experimental")
	if _, err := Proton(game); err == nil {
		t.Fatal("silently replaced an unreadable mapping")
	}
}

func TestProtonPrimaryFirstRun(t *testing.T) {
	home, client, _ := steamFixture(t)
	game := install(t, client)
	writeFixture(t, filepath.Join(client, "config/config.vdf"), mapping(`
		// "1888160" { "name" "ignored" }
		"123" { "name" "ignored" } "0" { "nested" { "name" "ignored" } }`))
	if _, err := Proton(game); err == nil {
		t.Fatal("found a runtime in an unrelated setting")
	}
	runtimeFixture(t, client, "1493710", "Proton - Experimental")
	p, err := Proton(game)
	if err != nil || p.Tool != "proton_experimental" {
		t.Fatalf("wrong stock choice: %#v, %v", p, err)
	}
	checkView(t, home, p, client)
	if _, err := os.Stat(filepath.Join(client, "steamapps/compatdata")); !os.IsNotExist(err) {
		t.Fatal("preflight created a prefix")
	}
}

func checkView(t *testing.T, home string, p ProtonPlan, libraries ...string) {
	t.Helper()
	read := func(path string) string {
		t.Helper()
		data, err := os.ReadFile(path)
		if err != nil {
			t.Fatal(err)
		}
		return string(data)
	}
	originalIndex := filepath.Join(p.Root, "steamapps/libraryfolders.vdf")
	originalConfig := filepath.Join(p.Root, "config/config.vdf")
	index, config := read(originalIndex), read(originalConfig)
	support := filepath.Join(home, "Game", "Tandem", "Tandem Files")
	if err := os.MkdirAll(support, 0700); err != nil {
		t.Fatal(err)
	}
	view, clean, err := p.View(support)
	if err != nil {
		t.Fatal(err)
	}
	defer clean()
	cache, err := os.UserCacheDir()
	if err != nil || filepath.Dir(view) != cache || strings.ContainsAny(view, " :") {
		t.Fatalf("unsafe LD_PRELOAD path: %q, %v", view, err)
	}
	var want strings.Builder
	want.WriteString("\"libraryfolders\"\n{\n")
	for i, lib := range libraries {
		fmt.Fprintf(&want, "\t\"%d\" { \"path\" %q }\n", i, lib)
	}
	want.WriteString("}\n")
	if got := read(filepath.Join(view, "steamapps/libraryfolders.vdf")); got != want.String() {
		t.Fatalf("wrong ME3 library order: %s", got)
	}
	conf := filepath.Join(view, "config/config.vdf")
	if m, err := readMetadata(conf); err != nil || m.appTool != p.Tool || strings.Contains(read(conf), "private") {
		t.Fatalf("wrong runtime config: %#v, %v", m, err)
	}
	for _, rel := range []string{"legacycompat/Steam.dll", "ubuntu12_64/gameoverlayrenderer.so", "compatibilitytools.d/GE/compatibilitytool.vdf"} {
		source, err := os.Stat(filepath.Join(p.Root, rel))
		if os.IsNotExist(err) {
			continue
		}
		link, e := os.Stat(filepath.Join(view, rel))
		if err != nil || e != nil || !os.SameFile(source, link) {
			t.Fatalf("missing runtime link: %s", rel)
		}
	}
	clean()
	if _, err := os.Stat(view); !os.IsNotExist(err) {
		t.Fatal("leaked runtime view")
	}
	if got := read(originalIndex); got != index {
		t.Fatal("changed Steam library index")
	}
	if got := read(originalConfig); got != config {
		t.Fatal("changed Steam config")
	}
}

func TestProtonNeverSubstitutesAnotherGame(t *testing.T) {
	_, client, disk := steamFixture(t)
	original := install(t, client)
	runtimeFixture(t, client, "1493710", "Proton - Experimental")
	game := filepath.Join(disk, "steamapps/common/AC6/Game/armoredcore6.exe")
	manifest := filepath.Join(disk, "steamapps/appmanifest_1888160.acf")
	writeFixture(t, manifest, `"AppState" { "appid" "1888160" "installdir" "AC6" }`)
	if _, err := Proton(game); err == nil {
		t.Fatal("missing game accepted")
	}
	if err := os.MkdirAll(filepath.Dir(game), 0700); err != nil {
		t.Fatal(err)
	}
	if err := os.Link(original, game); err != nil {
		t.Fatal(err)
	}
	for _, data := range []string{
		`"AppState" { "appid" "1" "installdir" "AC6" }`,
		`"AppState" { "appid" "1888160" "installdir" "other" }`,
		`"AppState" { "appid" "1888160" "installdir" "../AC6" }`,
		`"AppState" {`,
	} {
		writeFixture(t, manifest, data)
		if _, err := Proton(game); err == nil {
			t.Fatalf("accepted wrong manifest despite a matching hard link elsewhere: %s", data)
		}
	}
}

func TestRecoveryWithoutGameOrRuntime(t *testing.T) {
	home, client, disk := steamFixture(t)
	game := filepath.Join(disk, "steamapps/common/AC6/Game/armoredcore6.exe")
	if got, err := SteamRoot(game); err != nil || got != client {
		t.Fatalf("recovery: %q, %v", got, err)
	}
	for _, path := range []string{
		"steamapps/common/AC6/Game/armoredcore6.exe",
		filepath.Join(home, "Game/armoredcore6.exe"),
		filepath.Join(filepath.Dir(game), "wrong.exe"),
	} {
		if _, err := SteamRoot(path); err == nil {
			t.Fatalf("accepted invalid SteamOS layout: %s", path)
		}
	}
}

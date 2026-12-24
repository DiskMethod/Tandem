package steamlocate

import (
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"testing"
)

func TestSteamOSProtonView(t *testing.T) {
	if runtime.GOOS == "windows" {
		t.Skip("Linux symlink layout")
	}
	home := t.TempDir()
	root := filepath.Join(home, "Steam")
	disk := filepath.Join(home, "space in path")
	write := func(dir, path, value string) {
		name := filepath.Join(dir, path)
		if err := os.MkdirAll(filepath.Dir(name), 0700); err != nil {
			t.Fatal(err)
		}
		if err := os.WriteFile(name, []byte(value), 0700); err != nil {
			t.Fatal(err)
		}
	}
	write(root, "steamapps/libraryfolders.vdf", "\"libraryfolders\" { \"0\" { \"path\" \""+root+"\" } \"1\" { \"path\" \""+disk+"\" } }")
	write(disk, "steamapps/appmanifest_1888160.acf", "\"AppState\" { \"appid\" \"1888160\" \"installdir\" \"AC6\" }")
	game := filepath.Join(disk, "steamapps/common/AC6/Game/armoredcore6.exe")
	write(filepath.Dir(game), "armoredcore6.exe", "fixture")
	write(root, "config/config.vdf", "\"InstallConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"private\" \"local only\" } } } }")
	write(root, "legacycompat/Steam.dll", "runtime")
	write(root, "ubuntu12_64/gameoverlayrenderer.so", "lib")
	for id, name := range map[string]string{"1493710": "Proton - Experimental", "4628710": "Proton 11.0"} {
		write(root, "steamapps/appmanifest_"+id+".acf", "\"AppState\" {\"appid\" \""+id+"\" \"installdir\" \""+name+"\"}")
		write(root, "steamapps/common/"+name+"/proton", "tool")
		write(root, "steamapps/common/"+name+"/toolmanifest.vdf", "manifest")
	}
	for _, v := range []struct{ name, tag string }{{"Proton - Experimental", "proton_experimental"}, {"Proton 11.0", "proton_11"}} {
		write(disk, "steamapps/compatdata/1888160/config_info", "11.0-100\n"+root+"/steamapps/common/"+v.name+"/files/share/fonts/\n")
		p, err := chooseProton([]string{root}, game)
		if err != nil || p.Tool != v.tag {
			t.Fatal("wrong runtime", p, err)
		}
		view, clean, e := p.View(home)
		if e != nil {
			t.Fatal(e)
		}
		orig := filepath.Join(root, "config", "config.vdf")
		conf := filepath.Join(view, "config", "config.vdf")
		if m, e := readMetadata(conf); e != nil || !m.explicitTool {
			t.Fatal("invalid mapping", e)
		}
		raw, _ := os.ReadFile(conf)
		if !strings.Contains(string(raw), v.tag) || strings.Contains(string(raw), "private") {
			t.Fatal("wrong configuration")
		}
		for _, path := range []string{"steamapps/libraryfolders.vdf", "legacycompat/Steam.dll", "ubuntu12_64/gameoverlayrenderer.so"} {
			x, err := os.Stat(filepath.Join(view, path))
			if err != nil {
				t.Fatal(err)
			}
			y, err := os.Stat(filepath.Join(root, path))
			if err != nil || !os.SameFile(x, y) {
				t.Fatal("runtime link")
			}
		}
		clean()
		if _, e := os.Stat(view); !os.IsNotExist(e) {
			t.Fatal("leaked mapping")
		}
		if b, e := os.ReadFile(orig); e != nil || !strings.Contains(string(b), "local only") {
			t.Fatal("changed Steam config")
		}
	}
	write(disk, "steamapps/compatdata/1888160/config_info", "11.0-100\n"+root+"/steamapps/common/Other/files/share/fonts/\n")
	if _, err := chooseProton([]string{root}, game); err == nil {
		t.Fatal("accepted another runtime")
	}
	write(root, "config/config.vdf", "\"InstallConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"CompatToolMapping\" { \"1888160\" { \"name\" \"existing\" } } } } } }")
	p, err := chooseProton([]string{root}, game)
	if err != nil || p.Tool != "" {
		t.Fatal("overrode existing choice", err)
	}
	dir, clean, err := p.View(home)
	if err != nil || !sameDir(dir, root) {
		t.Fatal("wrong root")
	}
	clean()
	if _, err := chooseProton([]string{root}, filepath.Join(root, "other.exe")); err == nil {
		t.Fatal("wrong install")
	}
}

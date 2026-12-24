package steamlocate

import (
	"bytes"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"strings"
)

// me3 0.13 reads config/config.vdf before starting Proton. On SteamOS a
// game managed entirely by Steam may not have a CompatToolMapping at all.
// Use the runtime recorded by this game's own compatdata, not a hard-coded
// machine name or a change to Steam's global configuration.
type ProtonPlan struct {
	Root, Tool string
}

var stock = []struct{ id, tool string }{
	{"1493710", "proton_experimental"}, {"4628710", "proton_11"},
	{"3658110", "proton_10"}, {"2805730", "proton_9"}, {"2348590", "proton_8"},
	{"2180100", "proton_hotfix"}, {"1887720", "proton_7"}, {"1580130", "proton_6"},
}

func Proton(game string) (ProtonPlan, error) { return chooseProton(clientRoots(), game) }

func chooseProton(roots []string, game string) (ProtonPlan, error) {
	gameStat, err := os.Stat(game)
	if err != nil {
		return ProtonPlan{}, errors.New("AC6 is missing from its Steam library.")
	}
	for _, r := range roots {
		root, e := filepath.EvalSymlinks(r)
		if e != nil || !localRoot(root) {
			continue
		}
		index, e := readMetadata(filepath.Join(root, "steamapps", "libraryfolders.vdf"))
		if e != nil {
			continue
		}
		var libs []string
		matched := false
		for _, lib := range index.libraries {
			if !localRoot(lib) {
				continue
			}
			p, err := filepath.EvalSymlinks(lib)
			if err != nil {
				continue
			}
			libs = append(libs, p)
			a, err := readMetadata(filepath.Join(p, "steamapps", "appmanifest_"+appID+".acf"))
			if err != nil || a.id != appID || !localFolder(a.dir) {
				continue
			}
			candidate := filepath.Join(p, "steamapps", "common", a.dir, "Game", "armoredcore6.exe")
			if st, err := os.Stat(candidate); err == nil && os.SameFile(st, gameStat) {
				matched = true
			}
		}
		if !matched {
			continue
		}
		plan := ProtonPlan{Root: root}
		// Keep explicit Steam compatibility selections (including custom
		// tools). Only supply the missing runtime mapping, never replace it.
		config, err := readMetadata(filepath.Join(root, "config", "config.vdf"))
		if err == nil && config.explicitTool {
			return plan, nil
		}
		if err != nil && !errors.Is(err, os.ErrNotExist) {
			// Some VDF variants are outside the small library parser.
			// If there's a mapping we don't understand, defer to me3.
			if !definitelyUnmapped(root) {
				return plan, nil
			}
		}
		recorded := ""
		for _, lib := range libs {
			p := filepath.Join(lib, "steamapps", "compatdata", appID, "config_info")
			if data := readPrefix(p, 8192); len(data) > 0 {
				// The second and third lines identify the fonts and libs
				// of the runtime used by Steam for this AC6 installation.
				for _, line := range strings.Split(string(data), "\n") {
					if stem, _, ok := strings.Cut(line, "/files/"); ok && localRoot(stem) {
						recorded = filepath.Clean(stem)
						break
					}
				}
			}
			if recorded != "" {
				break
			}
		}
		for _, item := range stock {
			for _, lib := range libs {
				apps := filepath.Join(lib, "steamapps")
				info, e := readMetadata(filepath.Join(apps, "appmanifest_"+item.id+".acf"))
				if e != nil || info.id != item.id || !localFolder(info.dir) {
					continue
				}
				path := filepath.Join(apps, "common", info.dir)
				if recorded != "" && !sameDir(path, recorded) {
					continue
				}
				command, e := os.Stat(filepath.Join(path, "proton"))
				if e != nil || !command.Mode().IsRegular() || command.Mode().Perm()&0111 == 0 {
					continue
				}
				if st, e := os.Stat(filepath.Join(path, "toolmanifest.vdf")); e != nil || !st.Mode().IsRegular() {
					continue
				}
				plan.Tool = item.tool
				return plan, nil
			}
		}
		return ProtonPlan{}, errors.New("AC6's Proton runtime wasn't found. Check Steam's Compatibility selection for AC6.")
	}
	return ProtonPlan{}, errors.New("Cannot match AC6 to the desktop Steam library.")
}

func localFolder(name string) bool {
	return name != "." && filepath.IsLocal(name) && !strings.ContainsAny(name, "/\\")
}

func sameDir(a, b string) bool {
	x, e := os.Stat(a)
	if e != nil || !x.IsDir() {
		return false
	}
	y, e := os.Stat(b)
	return e == nil && os.SameFile(x, y)
}

func readPrefix(path string, limit int64) []byte {
	info, e := os.Stat(path)
	if e != nil || !info.Mode().IsRegular() {
		return nil
	}
	f, e := os.Open(path)
	if e != nil {
		return nil
	}
	defer f.Close()
	b, e := io.ReadAll(io.LimitReader(f, limit))
	if e != nil {
		return nil
	}
	return b
}

func definitelyUnmapped(root string) bool {
	const limit = 4 << 20
	b := readPrefix(filepath.Join(root, "config", "config.vdf"), limit+1)
	return len(b) > 0 && len(b) <= limit && !bytes.Contains(bytes.ToLower(b), []byte("compattoolmapping"))
}

// The view contains one generated mapping and links to public runtime
// components. It contains no account metadata, user profiles or save files.
// The Steam library index points at the original library and AC6 prefix.
func (p ProtonPlan) View(base string) (dir string, cleanup func(), err error) {
	noop := func() {}
	if p.Tool == "" {
		return p.Root, noop, nil
	}
	known := false
	for _, s := range stock {
		if p.Tool == s.tool {
			known = true
		}
	}
	if !known || !localRoot(p.Root) {
		return "", noop, errors.New("Unrecognized Steam runtime selection.")
	}
	root, e := os.MkdirTemp(base, ".tandem-runtime-")
	if e != nil {
		return "", noop, e
	}
	clean := func() { _ = os.RemoveAll(root) } // temporary directory; never follows directory symlinks
	defer func() {
		if err != nil {
			clean()
		}
	}()
	for _, d := range []string{"config", "steamapps"} {
		if e = os.Mkdir(filepath.Join(root, d), 0700); e != nil {
			return "", noop, e
		}
	}
	for _, rel := range []string{"steamapps/libraryfolders.vdf", "ubuntu12_64", "ubuntu12_32", "linux64", "linux32", "legacycompat", "steamrtarm64"} {
		source := filepath.Join(p.Root, rel)
		if _, e = os.Stat(source); os.IsNotExist(e) && rel != "steamapps/libraryfolders.vdf" {
			continue
		}
		if e != nil {
			return "", noop, e
		}
		if e = os.Symlink(source, filepath.Join(root, rel)); e != nil {
			return "", noop, e
		}
	}
	config := fmt.Sprintf(`"InstallConfigStore"
{
"Software" {
"Valve" {
"Steam" {
"CompatToolMapping" {
"1888160" {
"name" "%s"
"config" ""
"priority" "250"
}
}
}
}
}
}
`, p.Tool)
	if e = os.WriteFile(filepath.Join(root, "config", "config.vdf"), []byte(config), 0600); e != nil {
		return "", noop, e
	}
	return root, clean, nil
}

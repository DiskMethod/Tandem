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

// Root is the actual Steam client, not the temporary view passed to ME3.
type ProtonPlan struct {
	Root, Tool string
	library    string
}

// Names recognized by the bundled ME3 0.13 compatibility-tool strategy.
var stock = []struct{ id, tool string }{
	{"1493710", "proton_experimental"}, {"4628710", "proton_11"},
	{"3658110", "proton_10"}, {"2805730", "proton_9"}, {"2348590", "proton_8"},
	{"2180100", "proton_hotfix"}, {"1887720", "proton_7"}, {"1580130", "proton_6"},
}

// Proton prepares a runtime for the exact executable supplied by preflight.
// ME3 still requires a Steam app record on Linux even when given --exe.
// Verify only the manifest next to this installation; never follow it to a game.
func Proton(gameExe string) (ProtonPlan, error) {
	p, err := steamPaths(gameExe)
	if err != nil {
		return ProtonPlan{}, err
	}
	if info, err := os.Lstat(gameExe); err != nil || !info.Mode().IsRegular() {
		return ProtonPlan{}, errors.New("AC6 is missing from the Game folder containing Tandem")
	}
	app, err := readMetadata(filepath.Join(p.library, "steamapps", "appmanifest_"+appID+".acf"))
	if err != nil || app.id != appID || app.dir != filepath.Base(filepath.Dir(filepath.Dir(gameExe))) {
		return ProtonPlan{}, errors.New("this Game folder does not match its Steam manifest for AC6. Verify the game in Steam")
	}

	// Keep the user's app-specific or default choice, including custom tools.
	config, err := readMetadata(filepath.Join(p.Root, "config", "config.vdf"))
	if err != nil && !errors.Is(err, os.ErrNotExist) && !definitelyUnmapped(p.Root) {
		return ProtonPlan{}, errors.New("cannot read Steam's Compatibility setting for AC6")
	}
	p.Tool = config.appTool
	if p.Tool == "" {
		p.Tool = config.defaultTool
	}
	if p.Tool == "" {
		p.Tool = stockTool(p.libraries())
	}
	if p.Tool == "" {
		return ProtonPlan{}, errors.New("AC6's Proton runtime wasn't found. Check Steam's Compatibility selection for AC6")
	}
	return p, nil
}

// ME3 uses the first matching manifest and the first existing compatdata
// directory, in that order of libraries. Match campaign's prefix selection.
func (p ProtonPlan) libraries() []string {
	if sameDir(p.library, p.Root) {
		return []string{p.library}
	}
	return []string{p.library, p.Root}
}

func stockTool(libraries []string) string {
	recorded := ""
	for _, lib := range libraries {
		prefix := filepath.Join(lib, "steamapps", "compatdata", appID)
		if _, err := os.Lstat(prefix); errors.Is(err, os.ErrNotExist) {
			continue
		}
		// Steam records the runtime's font and library paths in config_info.
		data := readPrefix(filepath.Join(prefix, "config_info"), 8192)
		for _, line := range strings.Split(string(data), "\n") {
			if stem, _, ok := strings.Cut(line, "/files/"); ok && filepath.IsAbs(stem) {
				recorded = filepath.Clean(stem)
				break
			}
		}
		break // Do not use another prefix's runtime, even without config_info.
	}
	for _, item := range stock {
		for _, lib := range libraries {
			apps := filepath.Join(lib, "steamapps")
			info, err := readMetadata(filepath.Join(apps, "appmanifest_"+item.id+".acf"))
			if err != nil || info.id != item.id || !localFolder(info.dir) {
				continue
			}
			path := filepath.Join(apps, "common", info.dir)
			if recorded != "" && !sameDir(path, recorded) {
				continue
			}
			command, err := os.Stat(filepath.Join(path, "proton"))
			if err != nil || !command.Mode().IsRegular() || command.Mode().Perm()&0111 == 0 {
				continue
			}
			if st, err := os.Stat(filepath.Join(path, "toolmanifest.vdf")); err == nil && st.Mode().IsRegular() {
				return item.tool
			}
		}
	}
	return ""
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

// View limits ME3's Linux adapter to the chosen library and Steam client.
// Do not link the real library index or config, or copy account information.
func (p ProtonPlan) View(base string) (dir string, cleanup func(), err error) {
	noop := func() {}
	if p.Tool == "" || !filepath.IsAbs(p.Root) || !filepath.IsAbs(p.library) {
		return "", noop, errors.New("incomplete Steam runtime selection")
	}
	// ME3 puts this path directly into LD_PRELOAD. Spaces and colons
	// there are separators, even in a correctly quoted --steam-dir.
	const separators = " :\t\n"
	if strings.ContainsAny(base, separators) {
		if cache, err := os.UserCacheDir(); err == nil && filepath.IsAbs(cache) &&
			!strings.ContainsAny(cache, separators) && os.MkdirAll(cache, 0700) == nil {
			base = cache
		}
	}
	root, err := os.MkdirTemp(base, ".tandem-runtime-")
	if err != nil {
		return "", noop, err
	}
	clean := func() { _ = os.RemoveAll(root) } // never follows directory symlinks
	defer func() {
		if err != nil {
			clean()
		}
	}()
	for _, d := range []string{"config", "steamapps"} {
		if err := os.Mkdir(filepath.Join(root, d), 0700); err != nil {
			return "", noop, err
		}
	}
	for _, rel := range []string{"ubuntu12_64", "ubuntu12_32", "linux64", "linux32", "legacycompat", "steamrtarm64", "compatibilitytools.d"} {
		source := filepath.Join(p.Root, rel)
		if _, err := os.Stat(source); os.IsNotExist(err) {
			continue
		} else if err != nil {
			return "", noop, err
		}
		if err := os.Symlink(source, filepath.Join(root, rel)); err != nil {
			return "", noop, err
		}
	}
	var index strings.Builder
	index.WriteString("\"libraryfolders\"\n{\n")
	for i, library := range p.libraries() {
		fmt.Fprintf(&index, "\t\"%d\" { \"path\" %q }\n", i, library)
	}
	index.WriteString("}\n")
	if err := os.WriteFile(filepath.Join(root, "steamapps", "libraryfolders.vdf"), []byte(index.String()), 0600); err != nil {
		return "", noop, err
	}
	config := fmt.Sprintf(`"InstallConfigStore"
{
"Software" {
"Valve" {
"Steam" {
"CompatToolMapping" {
"%s" {
"name" %q
"config" ""
"priority" "250"
}
}
}
}
}
}
`, appID, p.Tool)
	if err := os.WriteFile(filepath.Join(root, "config", "config.vdf"), []byte(config), 0600); err != nil {
		return "", noop, err
	}
	return root, clean, nil
}

// Package steamlocate locates the Steam installation of AC6 (1888160) only.
// Runtime lookup also checks the compatibility mapping and the per-app
// config_info runtime path. Never open user profiles or game saves.
package steamlocate

import (
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strings"
)

const (
	appID    = "1888160"
	gameName = "ARMORED CORE VI FIRES OF RUBICON"
)

// Discover checks Steam's normal client roots and their registered libraries.
func Discover() ([]string, error) { return Find(clientRoots()) }

// Find checks Steam client or library roots. It returns absolute Game directories,
// not executables. Absence is not an error. A broken index is reported only if
// there are no usable results. Callers must still verify the game's build.
func Find(roots []string) ([]string, error) {
	var games []string
	var firstErr error
	remember := func(err error) {
		if firstErr == nil && !errors.Is(err, os.ErrNotExist) {
			firstErr = err
		}
	}
	var found []os.FileInfo
	seen := make(map[string]bool)
	check := func(root string) {
		apps := filepath.Join(root, "steamapps")
		if seen[apps] {
			return
		}
		seen[apps] = true
		folder := gameName
		manifest := filepath.Join(apps, "appmanifest_"+appID+".acf")
		info, err := readMetadata(manifest)
		if err == nil {
			if info.id != appID || !filepath.IsLocal(info.dir) || strings.ContainsAny(info.dir, `\/`) || info.dir == "." {
				remember(fmt.Errorf("invalid AC6 manifest: %s", manifest))
				return
			}
			folder = info.dir
		} else if !errors.Is(err, os.ErrNotExist) {
			remember(err)
			return
		}
		game := filepath.Join(apps, "common", folder, "Game")
		exe, err := os.Stat(filepath.Join(game, "armoredcore6.exe"))
		if err != nil {
			remember(err)
			return
		}
		if !exe.Mode().IsRegular() {
			return
		}
		// Two different installs may hard-link the same executable. Deduplicate
		// aliases of the directory instead, notably ~/.steam/steam on SteamOS.
		dir, err := os.Stat(game)
		if err != nil {
			remember(err)
			return
		}
		for _, old := range found {
			if os.SameFile(old, dir) {
				return
			}
		}
		found = append(found, dir)
		games = append(games, game)
	}

	for _, root := range roots {
		if !localRoot(root) {
			continue
		}
		check(root)
		// The indexed apps list can be stale; verify the actual installation.
		for _, dir := range []string{"steamapps", "config"} {
			index, err := readMetadata(filepath.Join(root, dir, "libraryfolders.vdf"))
			if err != nil {
				remember(err)
				continue
			}
			for _, path := range index.libraries {
				if localRoot(path) {
					check(path)
				}
			}
		}
	}
	if len(games) != 0 {
		return games, nil
	}
	return nil, firstErr
}

func localRoot(path string) bool {
	// Don't follow drive-relative paths, UNC shares or Windows device names.
	return filepath.IsAbs(path) && !strings.HasPrefix(filepath.ToSlash(path), "//")
}

type metadata struct {
	explicitTool bool
	libraries    []string
	id, dir      string
}

// Steam writes quoted KeyValues. Tokenize, rather than matching lines, so that
// commented-out libraries and "path" fields inside unrelated blocks are ignored.
var (
	token    = regexp.MustCompile(`^(?:"(?:\\.|[^"\\])*"|//[^\n]*|[{}])`)
	numeric  = regexp.MustCompile(`^[0-9]+$`)
	unescape = strings.NewReplacer(`\\`, `\`, `\"`, `"`)
)

func readMetadata(path string) (metadata, error) {
	const limit = 4 << 20
	info, err := os.Stat(path)
	if err != nil {
		return metadata{}, err
	}
	invalid := fmt.Errorf("invalid Steam metadata: %s", path)
	if !info.Mode().IsRegular() || info.Size() > limit {
		return metadata{}, invalid
	}
	f, err := os.Open(path)
	if err != nil {
		return metadata{}, err
	}
	defer f.Close()
	data, err := io.ReadAll(io.LimitReader(f, limit+1))
	if err != nil {
		return metadata{}, err
	}
	if len(data) > limit {
		return metadata{}, invalid
	}
	var result metadata
	var stack []string
	var key string
	input := strings.TrimSpace(strings.TrimPrefix(string(data), "\ufeff"))
	for len(input) != 0 {
		s := token.FindString(input)
		input = strings.TrimLeft(input[len(s):], " \t\n\r")
		switch {
		case strings.HasPrefix(s, "//"):
			continue
		case s == "{":
			if key == "" || len(stack) >= 16 {
				return metadata{}, invalid
			}
			stack, key = append(stack, key), ""
		case s == "}":
			if key != "" || len(stack) == 0 {
				return metadata{}, invalid
			}
			stack = stack[:len(stack)-1]
		case len(s) < 2 || s[0] != '"':
			return metadata{}, invalid
		case key == "":
			key = strings.ToLower(s[1 : len(s)-1])
			if key == "" {
				return metadata{}, invalid
			}
		default:
			value := unescape.Replace(s[1 : len(s)-1])
			switch {
			case key == "name" && value != "" && isProtonMapping(stack):
				result.explicitTool = true
			case len(stack) == 1 && stack[0] == "appstate":
				switch key {
				case "appid":
					result.id = value
				case "installdir":
					result.dir = value
				}
			case len(stack) == 1 && stack[0] == "libraryfolders" && numeric.MatchString(key),
				len(stack) == 2 && stack[0] == "libraryfolders" && numeric.MatchString(stack[1]) && key == "path":
				result.libraries = append(result.libraries, value)
			}
			key = ""
		}
	}
	if len(stack) != 0 || key != "" {
		return metadata{}, invalid
	}
	return result, nil
}

// App-specific and default mappings both count. A matching key inside
// an unrelated Steam setting does not select a compatibility tool.
func isProtonMapping(path []string) bool {
	prefix := []string{"installconfigstore", "software", "valve", "steam", "compattoolmapping"}
	return len(path) == 6 && slices.Equal(path[:5], prefix) && (path[5] == appID || path[5] == "0")
}

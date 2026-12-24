package steamlocate

import (
	"fmt"
	"io"
	"os"
	"regexp"
	"slices"
	"strings"
)

const appID = "1888160"

// Only the app manifest and compatibility settings are needed. ME3 selects
// the app-specific tool in preference to the global "0" mapping.
type metadata struct {
	id, dir              string
	appTool, defaultTool string
}

// Parse quoted KeyValues so nested or commented-out settings are ignored.
var (
	token    = regexp.MustCompile(`^(?:"(?:\\.|[^"\\])*"|//[^\n]*|[{}])`)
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
				if stack[5] == appID {
					result.appTool = value
				} else {
					result.defaultTool = value
				}
			case len(stack) == 1 && stack[0] == "appstate":
				switch key {
				case "appid":
					result.id = value
				case "installdir":
					result.dir = value
				}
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

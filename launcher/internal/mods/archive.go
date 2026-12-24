// Package mods imports the two supported overhauls from archives or folders.
// Game files are never written into an AC6 installation. Only the one
// package selected for this launch is ever visible to the loader.
package mods

import (
	"archive/zip"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"sort"
	"strings"

	"github.com/nwaples/rardecode/v2"
)

const (
	Original uint32 = iota
	Armoury
	Inferno
	Count
)

type release struct {
	name, version, folder string
	size, regulationBytes int64
	count                 int
	archive, payload      string
}

var releases = [Count]release{
	Original: {name: "Original"},
	Armoury: {
		name: "AC6 Armoury", version: "1.58.1", folder: "armoury-1.58.1",
		size: 2782410433, regulationBytes: 1456384, count: 877,
		archive: "cb89c22cd9a2f569aaccd8e743eed3d866390ea8460b25b1767e8e9fea99299c",
		payload: "cee1ff653d2a59e2e31bdf67c4aed478517c1bc4b325a0b79262d9cdf078d03f",
	},
	Inferno: {
		name: "Rubicon's Inferno", version: "2.0.2", folder: "inferno-2.0.2",
		size: 1064263731, regulationBytes: 1456864, count: 192,
		archive: "3566ac863fb9eaa4b1782913bd8c541a385dd83acf33fb94850fa2379844484c",
		payload: "5abb0c0c0d05ec13d5c09d3f36e1f5ae79b60621739baff7bc7fce70988e614a",
	},
}

func Name(id uint32) string {
	if id >= Count {
		return "Unknown overhaul"
	}
	return releases[id].name
}

func Label(id uint32) string {
	if id == Original || id >= Count {
		return Name(id)
	}
	return Name(id) + " " + releases[id].version
}

// Keep the original release ID even for a folder with the same payload:
// choosing a different install format must not change saves or pairing.
func Identity(id uint32) string {
	if id >= Count {
		return ""
	}
	return releases[id].archive
}

func digest(src io.Reader) (string, error) {
	h := sha256.New()
	if _, err := io.Copy(h, src); err != nil {
		return "", err
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

var errMember = errors.New("invalid game asset in overhaul")
var errChanged = errors.New("the mod files changed during preparation")

type fileRecord struct {
	Path string
	Size int64
	Sum  string
}

// A sorted, path-sensitive digest distinguishes a complete package from
// partial extraction, extra files, and collisions under case folding.
func inventory(files []fileRecord) string {
	sort.Slice(files, func(i, j int) bool { return files[i].Path < files[j].Path })
	h := sha256.New()
	for _, f := range files {
		fmt.Fprintf(h, "%s\t%d\t%s\n", f.Path, f.Size, f.Sum)
	}
	return hex.EncodeToString(h.Sum(nil))
}

func asset(name string) bool {
	if len(name) > 200 || !fs.ValidPath(name) || !filepath.IsLocal(filepath.FromSlash(name)) {
		return false
	}
	for _, c := range name {
		if c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c >= '0' && c <= '9' || strings.ContainsRune("._/-", c) {
			continue
		}
		return false
	}
	for _, p := range strings.Split(name, "/") {
		if strings.HasPrefix(p, ".") || strings.HasSuffix(p, ".") {
			return false
		}
	}
	switch strings.ToLower(path.Ext(name)) {
	case ".bin":
		return name == "regulation.bin"
	case ".dcx", ".gfx", ".tpfbdt", ".tpfbhd":
		return strings.Contains(name, "/")
	}
	return false
}

func editorFile(name string) bool {
	switch strings.ToLower(path.Ext(name)) {
	case ".prev", ".dsaproj", ".dsasbak":
		return true
	}
	return name == "Readme.txt"
}

type extractor struct {
	root      *os.Root // nil when only computing a folder inventory
	files     []fileRecord
	names     map[string]bool
	remaining int64
	progress  func(int)
}

func newExtractor(root *os.Root, progress func(int)) *extractor {
	return &extractor{root: root, names: make(map[string]bool), remaining: 4 << 30, progress: progress}
}

func (e *extractor) copyEntry(name string, size int64, stream io.Reader) error {
	if editorFile(name) {
		return nil
	}
	key := strings.ToLower(name)
	if !asset(name) || size < 0 || size > 512<<20 || size > e.remaining || len(e.files) >= 2048 || e.names[key] {
		return errMember
	}
	e.names[key] = true
	e.remaining -= size
	h := sha256.New()
	var output io.Writer = h
	var dst *os.File
	if e.root != nil {
		local := filepath.FromSlash(name)
		if err := e.root.MkdirAll(filepath.Dir(local), 0755); err != nil {
			return err
		}
		f, err := e.root.OpenFile(local, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0644)
		if err != nil {
			return err
		}
		dst, output = f, io.MultiWriter(f, h)
	}
	n, err := io.Copy(output, io.LimitReader(stream, size+1))
	if dst != nil {
		err = errors.Join(err, dst.Close())
	}
	if err != nil || n != size {
		return errors.Join(errMember, err)
	}
	e.files = append(e.files, fileRecord{name, size, hex.EncodeToString(h.Sum(nil))})
	if e.progress != nil {
		e.progress(len(e.files))
	}
	return nil
}

func unpack(file *os.File, spec release, rar bool, folder string, progress func(int)) ([]fileRecord, error) {
	root, err := os.OpenRoot(folder)
	if err != nil {
		return nil, err
	}
	defer root.Close()
	e := newExtractor(root, progress)
	if rar {
		r, err := rardecode.NewReader(io.NewSectionReader(file, 0, spec.size), rardecode.MaxDictionarySize(256<<20))
		if err != nil {
			return nil, err
		}
		for {
			h, err := r.Next()
			if err == io.EOF {
				break
			}
			if err != nil {
				return nil, err
			}
			if h.LinkType != 0 || h.Encrypted || h.HeaderEncrypted || h.UnKnownSize {
				return nil, errMember
			}
			if h.IsDir {
				continue
			}
			if !h.Mode().IsRegular() {
				return nil, errMember
			}
			if err := e.copyEntry(h.Name, h.UnPackedSize, r); err != nil {
				return nil, err
			}
		}
	} else {
		r, err := zip.NewReader(file, spec.size)
		if err != nil {
			return nil, err
		}
		for _, member := range r.File {
			if member.FileInfo().IsDir() {
				continue
			}
			if !member.Mode().IsRegular() {
				return nil, errMember
			}
			stream, err := member.Open()
			if err != nil {
				return nil, err
			}
			err = e.copyEntry(member.Name, int64(member.UncompressedSize64), stream)
			closed := stream.Close()
			if err != nil || closed != nil {
				return nil, errors.Join(err, closed)
			}
		}
	}
	if !e.names["regulation.bin"] || len(e.files) != spec.count {
		return nil, errMember
	}
	return e.files, nil
}

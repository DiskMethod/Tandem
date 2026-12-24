package mods

import (
	"errors"
	"io/fs"
	"os"
	"path"
	"path/filepath"
	"strings"
)

// Extraction tools often add one or more wrapper directories. Start a
// separate inventory at each regulation.bin, never pooling sibling trees.
// A broken or unrelated folder must not hide a different, valid download.
func (lib *Library) findFolders(folder string) {
	mods, err := os.OpenRoot(folder)
	if err != nil {
		return
	}
	defer mods.Close()
	_ = fs.WalkDir(mods.FS(), ".", func(name string, d fs.DirEntry, err error) error {
		if err != nil || !d.Type().IsRegular() || d.Name() != "regulation.bin" {
			return nil
		}
		info, err := d.Info()
		if err != nil {
			return nil
		}
		dir := filepath.FromSlash(path.Dir(name))
		// A cheap rejection avoids hashing gigabytes for unrelated mods
		// or another copy of an archive we have already recognized.
		for id := Armoury; id < Count; id++ {
			spec := releases[id]
			if lib.Has(id) || info.Size() != spec.regulationBytes {
				continue
			}
			files, err := readFolder(mods, dir, nil, nil)
			if err == nil && len(files) == spec.count && inventory(files) == spec.payload {
				lib.sources[id] = source{name: dir, extracted: true}
				lib.Installed |= 1 << id
				break
			}
		}
		if lib.Has(Armoury) && lib.Has(Inferno) {
			return fs.SkipAll
		}
		return nil
	})
}

// These files can be present in a user's extraction but never go into
// the directory loaded by the game.
func metadata(name string) bool {
	base := strings.ToLower(path.Base(name))
	switch base {
	case ".ds_store", ".directory", "desktop.ini", "thumbs.db":
		return true
	}
	// A player can extract one download directly into Mods while keeping
	// the other archive beside it. Never copy or combine those archives.
	if !strings.Contains(name, "/") && (path.Ext(base) == ".zip" || path.Ext(base) == ".rar") {
		return true
	}
	return editorFile(name) || strings.HasPrefix(base, "._")
}

// Inventory the source again while copying: the files may have changed
// since the title was opened. Only a fully verified package is published.
func readFolder(mods *os.Root, name string, dest *os.Root, progress func(int)) ([]fileRecord, error) {
	if info, err := mods.Lstat(name); err != nil || !info.IsDir() {
		return nil, errMember
	}
	dir, err := mods.OpenRoot(name)
	if err != nil {
		return nil, err
	}
	defer dir.Close()
	return scanFolder(dir, newExtractor(dest, progress), true)
}

// Installed packages are stricter than downloads. ME3 sees every file
// in this directory, so even non-game files are unexpected here.
func verify(folder string, spec release) bool {
	dir, err := os.OpenRoot(folder)
	if err != nil {
		return false
	}
	defer dir.Close()
	files, err := scanFolder(dir, newExtractor(nil, nil), false)
	return err == nil && len(files) == spec.count && inventory(files) == spec.payload
}

func scanFolder(dir *os.Root, out *extractor, source bool) ([]fileRecord, error) {
	err := fs.WalkDir(dir.FS(), ".", func(name string, d fs.DirEntry, err error) error {
		if err != nil {
			return err
		}
		if d.IsDir() {
			if source && d.Name() == "__MACOSX" {
				return fs.SkipDir
			}
			return nil
		}
		if !d.Type().IsRegular() {
			return errMember
		}
		if source && metadata(name) {
			return nil
		}
		if !asset(name) {
			return errMember
		}
		f, err := dir.Open(filepath.FromSlash(name))
		if err != nil {
			return err
		}
		defer f.Close()
		info, err := f.Stat()
		if err != nil || !info.Mode().IsRegular() {
			return errors.Join(errMember, err)
		}
		return out.copyEntry(name, info.Size(), f)
	})
	if err != nil {
		return nil, err
	}
	if !out.names["regulation.bin"] {
		return nil, errMember
	}
	return out.files, nil
}

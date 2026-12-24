package mods

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"strings"
)

// Sources are relative to Mods. The prepared copy is never a source:
// removing the last matching folder or archive disables the overhaul.
type source struct {
	name      string
	extracted bool
}

type Library struct {
	Installed uint32
	sources   [Count]source
	support   string
}

// Inspect deliberately does not extract, create or update anything. Files
// of the wrong size and unrelated downloads are not offered as campaigns.
func Inspect(home string) (Library, error) {
	lib := Library{Installed: 1, support: filepath.Join(home, "Tandem Files")}
	path := filepath.Join(home, "Mods")
	st, err := os.Lstat(path)
	if errors.Is(err, os.ErrNotExist) {
		return lib, nil
	}
	if err != nil || !st.IsDir() {
		return lib, errors.New("Mods must be a local folder next to Start Tandem")
	}
	entries, err := os.ReadDir(path)
	if err != nil {
		return lib, errors.New("cannot read the Mods folder")
	}
	for _, e := range entries {
		if !e.Type().IsRegular() {
			continue
		}
		ext := strings.ToLower(filepath.Ext(e.Name()))
		if ext != ".rar" && ext != ".zip" {
			continue
		}
		info, err := e.Info()
		if err != nil {
			continue
		}
		for id := Armoury; id < Count; id++ {
			spec := releases[id]
			if info.Size() != spec.size || lib.Has(id) {
				continue
			}
			p := filepath.Join(path, e.Name())
			if digestFile(p, spec.size) != spec.archive {
				continue
			}
			lib.sources[id] = source{name: e.Name()}
			lib.Installed |= 1 << id
		}
	}
	// Prefer a verified archive when both forms of a release are present.
	if !lib.Has(Armoury) || !lib.Has(Inferno) {
		lib.findFolders(path)
	}
	return lib, nil
}

func (lib Library) Has(id uint32) bool { return id < Count && lib.Installed&(1<<id) != 0 }
func (lib Library) packagePath(id uint32) string {
	return filepath.Join(lib.support, "Packages", releases[id].folder)
}

func digestFile(path string, size int64) string {
	f, err := os.Open(path)
	if err != nil {
		return ""
	}
	defer f.Close()
	st, err := f.Stat()
	if err != nil || !st.Mode().IsRegular() || st.Size() != size {
		return ""
	}
	sum, err := digest(f)
	if err != nil {
		return ""
	}
	return sum
}

func (lib Library) stage(id uint32, tmp string, progress func(int)) ([]fileRecord, error) {
	mods, err := os.OpenRoot(filepath.Join(filepath.Dir(lib.support), "Mods"))
	if err != nil {
		return nil, err
	}
	defer mods.Close()
	from := lib.sources[id]
	if from.extracted {
		dest, err := os.OpenRoot(tmp)
		if err != nil {
			return nil, err
		}
		defer dest.Close()
		return readFolder(mods, from.name, dest, progress)
	}
	f, err := mods.Open(from.name)
	if err != nil {
		return nil, errChanged
	}
	defer f.Close()
	return unpack(f, releases[id], id == Armoury, tmp, progress)
}

// Prepare runs under the same single-installation lock as the game. A
// working folder is published only after all members have been read and
// verified. Never delete a player's modified package to repair a mismatch.
func (lib Library) Prepare(id uint32, progress func(int)) error {
	if !lib.Has(id) {
		return fmt.Errorf("add the %s archive or extracted folder to Tandem's Mods folder and restart", Label(id))
	}
	if id == Original {
		return nil
	}
	spec := releases[id]
	dest := lib.packagePath(id)
	base := filepath.Dir(dest)
	if err := os.Mkdir(base, 0755); err != nil && !errors.Is(err, os.ErrExist) {
		return err
	}
	if info, err := os.Lstat(base); err != nil || !info.IsDir() {
		return errors.New("Tandem Files/Packages is not a folder")
	}
	if info, err := os.Lstat(dest); err == nil {
		if info.IsDir() && verify(dest, spec) {
			return nil
		}
		return fmt.Errorf("%s has incomplete or changed files. Move %s out of Tandem Files/Packages, then reopen Tandem to rebuild it", Label(id), spec.folder)
	} else if !errors.Is(err, os.ErrNotExist) {
		return err
	}
	tmp, err := os.MkdirTemp(base, ".preparing-")
	if err != nil {
		return err
	}
	defer os.RemoveAll(tmp)
	files, err := lib.stage(id, tmp, progress)
	if err != nil {
		return fmt.Errorf("cannot prepare %s: %w", Label(id), err)
	}
	if len(files) != spec.count || inventory(files) != spec.payload {
		return errChanged
	}
	return os.Rename(tmp, dest)
}

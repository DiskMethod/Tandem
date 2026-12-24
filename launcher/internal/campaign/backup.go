package campaign

import (
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
)

// This rolling backup routine never writes to the save. Only two verified
// generations are retained here. Paired recovery is a separate store.
// The backup lives next to its local pilot and survives a kit upgrade.
type duoIndex struct {
	Version          int
	Owner            string
	Latest, Previous pairDigest
}

func (v vault) backup() error {
	source := filepath.Join(v.account, v.filenames()[0])
	if !exists(source) {
		return nil
	} // a new game has not saved yet
	if err := v.enter(); err != nil {
		return err
	}
	// Neither follow nor remove transactions belonging to another build.
	if exists(filepath.Join(v.home, "return-home.json")) {
		return errors.New("a previous experimental save operation is unfinished. No files were changed")
	}
	v.home = filepath.Join(v.home, "Duo")
	if err := v.enter(); err != nil {
		return err
	}
	path := filepath.Join(v.home, "backups.json")
	index := duoIndex{Version: 1, Owner: v.owner}
	raw, e := safeRead(path, 4096)
	if e == nil {
		var existing duoIndex
		if json.Unmarshal(raw, &existing) != nil || existing.Version != 1 || existing.Owner != v.owner ||
			!existing.Latest.valid() || (existing.Previous != (pairDigest{}) && !existing.Previous.valid()) {
			return errVault
		}
		index = existing
	} else if !os.IsNotExist(e) {
		return errVault
	}
	var pair pairDigest
	// Inspect both members before reading either. Reject a rotation
	// between reads; never combine a new main with an unrelated .bak.
	var before [2]os.FileInfo
	names := [2]string{source, source + ".bak"}
	for i, name := range names {
		before[i], e = os.Lstat(name)
		if i == 1 && os.IsNotExist(e) {
			continue
		}
		if e != nil || !before[i].Mode().IsRegular() || before[i].Size() != v.size {
			return errProfile
		}
	}
	if pair.Main, e = v.freezeIndexed(v.filenames()[0], false, &index); e != nil {
		return e
	}
	if pair.Backup, e = v.freezeIndexed(v.filenames()[1], true, &index); e != nil {
		if !errors.Is(e, errSaveIntegrity) {
			return e
		}
		// A good primary is still playable. Never index an internally
		// damaged optional companion as a trusted rolling copy.
		pair.Backup = ""
	}
	for i, name := range names {
		st, e := os.Lstat(name)
		if before[i] == nil && os.IsNotExist(e) {
			continue
		}
		if e != nil || before[i] == nil || !os.SameFile(before[i], st) || before[i].Size() != st.Size() ||
			!before[i].ModTime().Equal(st.ModTime()) {
			return errBusy
		}
	}
	if pair == index.Latest {
		return nil
	}
	stale := index.Previous
	index.Previous, index.Latest = index.Latest, pair
	if atomicRecord(path, index) != nil {
		return errVault
	}
	// Only reclaim verified, previously indexed objects owned by Duo.
	// Never scan for orphaned files or remove a shared object.
	for _, tag := range []string{stale.Main, stale.Backup} {
		if !validDigest(tag) || tag == pair.Main || tag == pair.Backup ||
			tag == index.Previous.Main || tag == index.Previous.Backup {
			continue
		}
		if _, e := v.object(tag); e == nil {
			_ = os.Remove(filepath.Join(v.home, filenameFor(tag)))
		}
	}
	return nil
}

func backupProfiles(root string, out *report, phase string) error {
	count := 0
	e := allProfiles(root, func(v vault) error {
		if !exists(filepath.Join(v.account, v.filenames()[0])) {
			return nil
		}
		if e := v.backup(); e != nil {
			return e
		}
		count++
		return nil
	})
	if e == nil {
		out.log("backup."+phase, count)
	}
	return e
}

package campaign

import (
	"encoding/hex"
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
)

// A library action is local. The peer cannot supply a path, choose the
// numbered slot or change the original name used when creating the run.
func (b *saveWorker) manageCampaign(pilot vault, card campaignRecord, q libraryRequest, reply *libraryResponse) error {
	if b.controller.permit != nil || b.library.selected == card.ID || b.library.bound == card.ID {
		return errBusy
	}
	slot, err := pilot.scope(card)
	if err != nil {
		return err
	}
	if !slot.libraryFolders() || exists(slot.journalPath()) {
		return errBusy
	}
	switch q.Op {
	case lcRename:
		// An unfinished proposal must still be reopened under its original name.
		if !card.Paired && card.Entered == 0 {
			return errBusy
		}
		slot.run.Alias = zeroString(q.Name[:])
		if slot.run.Alias == card.Name {
			slot.run.Alias = ""
		}
		if err := slot.writeCard(); err != nil {
			return err
		}
	case lcDelete:
		if err := slot.deleteCampaign(); err != nil {
			return err
		}
		delete(b.library.visited, card.ID)
	}
	updated, err := readLibrary(pilot)
	if err != nil {
		return err
	}
	reply.present(updated, q.Page)
	b.describe(updated, reply)
	return nil
}

// Keep the slot reserved and reject a delayed setup for its old ID. Never
// make a pre-migration Duo reappear after deleting its linked campaign.
const deletedCard = "deleted.json"

type deletion struct {
	ID     pointID
	Slot   uint32
	Owner  string
	Legacy bool
}

func (l *pilotLibrary) readDeletion(dir string, slot uint32) error {
	path := filepath.Join(dir, deletedCard)
	if !exists(path) {
		return nil
	}
	data, err := checkedData(path)
	var d deletion
	if err != nil || json.Unmarshal(data, &d) != nil || d.Owner != l.root.owner ||
		d.Slot != slot || d.ID.empty() {
		return errLibrary
	}
	l.deleted[d.ID] = true
	if d.Legacy {
		l.legacy, l.retiredLegacy = false, true
	}
	return nil
}

// Only files belonging to this campaign are in scope. Never recursively
// delete a directory: a player may also have put unrelated files in it.
func damagedCopy(name, prefix, suffix string) bool {
	if !strings.HasPrefix(name, prefix) || !strings.HasSuffix(name, suffix) {
		return false
	}
	code := strings.TrimSuffix(strings.TrimPrefix(name, prefix), suffix)
	_, err := hex.DecodeString(code)
	return len(code) == 8 && err == nil
}

func campaignData(name string, recovery bool) bool {
	if strings.HasPrefix(name, "snapshot-") && strings.HasSuffix(name, ".bin") &&
		validDigest(strings.TrimSuffix(strings.TrimPrefix(name, "snapshot-"), ".bin")) ||
		damagedCopy(name, "snapshot-damaged-", ".bin") {
		return true
	}
	if recovery {
		return name == recoverHistory || name == recoverSpare || damagedCopy(name, "points-damaged-", ".json")
	}
	return name == "backups.json"
}

func (v vault) deleteCampaign() error {
	c := v.run
	if c == nil || !v.libraryFolders() || v.home != v.campaignHome() || exists(v.journalPath()) {
		return errBusy
	}
	root, err := os.OpenRoot(v.account)
	if err != nil {
		return errLibrary
	}
	defer root.Close()
	dir, err := filepath.Rel(v.account, v.home)
	if err != nil || !filepath.IsLocal(dir) {
		return errLibrary
	}
	duo := filepath.Join(dir, "Duo")
	recovery := filepath.Join(duo, "Recovery")
	history := filepath.Join(recovery, c.Partner)
	saves := v.filenames()
	paths := []string{saves[0], saves[1]}
	for _, folder := range []string{duo, recovery, history} {
		info, err := root.Lstat(folder)
		if os.IsNotExist(err) {
			break
		}
		if err != nil || !info.IsDir() || info.Mode()&os.ModeSymlink != 0 {
			return errLibrary
		}
		if folder == recovery {
			continue
		}
		files, err := os.ReadDir(filepath.Join(v.account, folder))
		if err != nil {
			return errLibrary
		}
		for _, file := range files {
			name := file.Name()
			if campaignData(name, folder == history) {
				paths = append(paths, filepath.Join(folder, name))
			}
		}
	}
	// The two cards are removed last. On an interrupted removal the
	// missing-save row still offers Delete, not an automatic replacement.
	paths = append(paths, filepath.Join(dir, campaignCopy), filepath.Join(dir, campaignIndex))
	for _, path := range paths {
		info, err := root.Lstat(path)
		if !os.IsNotExist(err) && (err != nil || !info.Mode().IsRegular()) {
			return errLibrary
		}
	}
	record := deletion{ID: c.ID, Slot: c.Slot, Owner: c.Owner, Legacy: c.Legacy && (c.Paired || c.Entered != 0)}
	if err := writeData(filepath.Join(v.home, deletedCard), record); err != nil {
		return err
	}
	for _, path := range paths {
		if err := root.Remove(path); err != nil && !os.IsNotExist(err) {
			return errLibrary
		}
	}
	return nil
}

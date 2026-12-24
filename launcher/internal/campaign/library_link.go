package campaign

import (
	"encoding/hex"
	"errors"
	"os"
	"path/filepath"
)

// An interrupted link may already have a reserved copy. Compare its
// recovery points instead of proposing a second copy of the old save.
func (l pilotLibrary) previewLink(q libraryRequest, card campaignRecord, reply *libraryResponse) error {
	partner := hex.EncodeToString(q.Partner[:])
	peer := hex.EncodeToString(q.Mate[:])
	if peer == l.root.owner {
		return errRoster
	}
	var history recoveryLog
	var err error
	if card.ID.empty() {
		_, history, err = l.priorHistory(partner)
	} else {
		if !card.Legacy || !card.matches(peer, partner) || card.Paired || card.Entered != 0 {
			return errRoster
		}
		slot, e := l.root.scope(card)
		if e != nil {
			return e
		}
		store, e := pairedStore(slot, partner)
		if e != nil {
			return e
		}
		history, _, err = store.coldIndex()
	}
	if err != nil {
		return err
	}
	for i, p := range history.Points {
		reply.History[i] = p.ID
	}
	return nil
}

// Linking the pre-library Duo is a copy-once migration. It is never
// the template for a new run. Lookup by the authenticated partner first:
// someone else's unlabelled Duo on the same account is not a match.
func (l pilotLibrary) priorHistory(partner string) (recoveryStore, recoveryLog, error) {
	var empty recoveryLog
	v := l.root
	top := filepath.Join(v.home, "Duo", "Recovery")
	src := recoveryStore{vault: v, base: filepath.Dir(top), partner: partner}
	src.home = filepath.Join(top, partner)
	if !v.compatible() || !l.legacy || !validDigest(partner) || exists(v.journalPath()) {
		return src, empty, errPrior
	}
	for _, p := range []string{v.home, src.base, top} {
		if !exists(p) {
			return src, empty, nil
		}
		if !folder(p) {
			return src, empty, errPrior
		}
	}
	dirs, e := os.ReadDir(top)
	if e != nil {
		return src, empty, errPrior
	}
	known, match := false, false
	for _, d := range dirs {
		if !validDigest(d.Name()) {
			continue
		}
		if !d.IsDir() || !folder(filepath.Join(top, d.Name())) {
			return src, empty, errPrior
		}
		for _, f := range []string{recoverHistory, recoverSpare} {
			if exists(filepath.Join(top, d.Name(), f)) {
				known = true
				if d.Name() == partner {
					match = true
				}
			}
		}
	}
	if !known {
		return src, empty, nil
	}
	if !match {
		return src, empty, errRoster
	}
	db, _, e := src.coldIndex()
	if e != nil {
		return src, empty, errPrior
	}
	return src, db, nil
}

// Neither a disappearing target nor an interrupted setup permits a
// replace. The new slot is unreachable until campaign.json is published.
func copyNewFile(path string, data []byte) error {
	f, e := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_WRONLY, 0600)
	if e != nil {
		return errPrior
	}
	_, e = f.Write(data)
	if errors.Join(e, f.Sync(), f.Close()) != nil {
		return errPrior
	}
	b, e := safeRead(path, int64(len(data)))
	if e != nil || stamp(b) != stamp(data) {
		return errPrior
	}
	return nil
}

func (l pilotLibrary) linkOld(sc vault, proof pointID) error {
	if !sc.compatible() || sc.run == nil || !sc.run.Legacy || !sc.run.Started {
		return errPrior
	}
	src, old, e := l.priorHistory(sc.run.Partner)
	if e != nil {
		return e
	}
	if len(old.Points) > 0 {
		if _, ok := old.find(proof); !ok || proof.empty() {
			return errPrior
		}
	} else if !proof.empty() {
		return errPrior
	}
	// Preserve the pilot's own approved recovery points without
	// importing pending votes, staged writes or a restore permit.
	if len(old.Points) > 0 {
		dst, e := pairedStore(sc, sc.run.Partner)
		if e != nil {
			return e
		}
		next := old
		next.Pending, next.Before, next.Departure = nil, nil, nil
		next.Owner = dst.owner
		for tag := range next.objects() {
			b, e := src.object(tag)
			if e != nil {
				return errPrior
			}
			if e = copyNewFile(filepath.Join(dst.home, filenameFor(tag)), b); e != nil {
				return e
			}
		}
		if dst.update(recoveryLog{}, next) != nil {
			return errPrior
		}
		if _, e := dst.read(); e != nil {
			return errPrior
		}
		if old.Shared != nil {
			if shared, ok := old.find(*old.Shared); ok {
				sc.run.Book = shared.Book
			}
		}
	}
	names := sc.filenames()
	var oldStamps [2]os.FileInfo
	for i, from := range recoveryNames {
		path := filepath.Join(l.root.account, from)
		st, e := os.Lstat(path)
		if i == 1 && os.IsNotExist(e) {
			continue
		}
		if e != nil || !st.Mode().IsRegular() || st.Size() != sc.size {
			return errPrior
		}
		oldStamps[i] = st
	}
	for i, from := range recoveryNames {
		if oldStamps[i] == nil {
			continue
		}
		b, e := safeRead(filepath.Join(l.root.account, from), sc.size)
		if e != nil || int64(len(b)) != sc.size || !sc.intactMember(b) {
			return errSaveIntegrity
		}
		if e = copyNewFile(filepath.Join(sc.account, names[i]), b); e != nil {
			return e
		}
	}
	for i, from := range recoveryNames {
		before := oldStamps[i]
		after, e := os.Lstat(filepath.Join(l.root.account, from))
		if before == nil && os.IsNotExist(e) {
			continue
		}
		if e != nil || before == nil || !os.SameFile(before, after) || before.Size() != after.Size() ||
			!before.ModTime().Equal(after.ModTime()) {
			return errBusy
		}
	}
	return nil
}

// Verify the selected profile before AC6 reads it. A missing previously
// initialized save is never permission to silently start the story over.
func (v vault) activation() (bool, error) {
	if !v.compatible() || v.run == nil || !v.libraryFolders() || exists(v.journalPath()) {
		return false, errSlot
	}
	files := v.filenames()
	if !exists(filepath.Join(v.account, files[0])) {
		if v.run.Initialized || exists(filepath.Join(v.account, files[1])) {
			return false, errSlot
		}
		return true, nil
	}
	if e := v.backup(); e != nil {
		return false, e
	}
	return false, nil
}

package campaign

import (
	"os"
	"path/filepath"
	"time"
)

// A capture includes the primary and the presence or absence of its
// optional backup. A rename of either file invalidates both readings.
type saveStamp [2]os.FileInfo

var recoveryNames = [2]string{save, save + ".bak"}

func (s recoveryStore) files() (saveStamp, error) {
	var st saveStamp
	if !s.usable() {
		return st, errRecovery
	}
	for i, name := range s.filenames() {
		f, e := os.Lstat(filepath.Join(s.account, name))
		if os.IsNotExist(e) && i == 1 {
			continue
		}
		if e != nil || !f.Mode().IsRegular() || f.Size() != s.size {
			return st, errProfile
		}
		st[i] = f
	}
	return st, nil
}

func (a saveStamp) same(b saveStamp) bool {
	for i, x := range a {
		y := b[i]
		if x == nil || y == nil {
			if x != nil || y != nil {
				return false
			}
			continue
		}
		if !os.SameFile(x, y) || !x.ModTime().Equal(y.ModTime()) || x.Size() != y.Size() {
			return false
		}
	}
	return true
}

// The launcher keeps a stable, local byte image until both members have
// been re-read. A rejected candidate or a pending-point comparison cannot
// spill unindexed snapshots when AC6 is in a long burst of writes.
type pairImage struct {
	data  [2][]byte
	files pairDigest
}

func (s recoveryStore) samplePair(observed saveStamp) (pairImage, error) {
	var input pairImage
	st, e := s.files()
	if e != nil || !observed.same(st) {
		return input, errBusy
	}
	for i, name := range s.filenames() {
		if st[i] == nil {
			continue
		}
		data, e := safeRead(filepath.Join(s.account, name), s.size)
		if e != nil || int64(len(data)) != s.size {
			return pairImage{}, errBusy
		}
		input.data[i] = data
		if i == 0 {
			input.files.Main = stamp(data)
		} else {
			input.files.Backup = stamp(data)
		}
	}
	if !s.unchanged(input.files, st) {
		return pairImage{}, errBusy
	}
	for _, member := range input.data {
		if member != nil && !s.intactMember(member) {
			return pairImage{}, errSaveIntegrity
		}
	}
	return input, nil
}

func (s recoveryStore) unchanged(files pairDigest, st saveStamp) bool {
	for i, digest := range [2]string{files.Main, files.Backup} {
		tag, e := s.currentMember(i)
		if e != nil || digest != tag {
			return false
		}
	}
	after, e := s.files()
	return e == nil && st.same(after)
}

// Remove only objects created by this failed staging operation, and
// only if no *published* index or live transaction references them.
func (s recoveryStore) discardStaging(created []string) {
	if len(created) == 0 || exists(filepath.Join(s.base, repairRecord)) {
		return
	}
	db, e := s.read()
	if e != nil {
		return
	}
	keep := db.objects()
	for _, id := range created {
		if !keep[id] {
			if s.intact(id) {
				_ = os.Remove(filepath.Join(s.home, filenameFor(id)))
			}
		}
	}
}

func (s recoveryStore) storePair(input pairImage, old, next recoveryLog) (err error) {
	if !s.accepts(old) || !s.accepts(next) {
		return errContent
	}
	if !s.usable() || !input.files.valid() || exists(filepath.Join(s.base, repairRecord)) {
		return errRecovery
	}
	var created []string
	defer func() {
		if err != nil {
			s.discardStaging(created)
		}
	}()
	for i, id := range [2]string{input.files.Main, input.files.Backup} {
		if id == "" {
			continue
		}
		dest := filepath.Join(s.home, filenameFor(id))
		if !exists(dest) {
			if err = atomicBytes(dest, input.data[i]); err != nil {
				return err
			}
			created = append(created, id)
		}
		if _, e := s.object(id); e != nil {
			// Only an already indexed object with a second, checked
			// exact copy is recoverable. No cross-pilot reconstruction.
			if !old.objects()[id] || !s.usable() ||
				s.vault.repairSnapshot(id, input.data[i]) != nil {
				return errRecovery
			}
			if _, e = s.object(id); e != nil {
				return errRecovery
			}
		}
	}
	if !s.usable() {
		return errRecovery
	}
	return s.update(old, next)
}

func (s recoveryStore) prepare(proof offlineCheck, mark progress, st saveStamp, now time.Time) (recoveryPoint, error) {
	var candidate recoveryPoint
	id := proof.receiptFor(s.content(), mark)
	if id == (pointID{}) || !mark.valid() || now.Unix() <= 0 || exists(filepath.Join(s.base, repairRecord)) {
		return candidate, errRecovery
	}
	db, e := s.read()
	if e != nil {
		return candidate, e
	}
	if _, ok := db.find(id); ok || db.Pending != nil && db.Pending.ID == id {
		return candidate, errRecovery
	}
	if db.Recheck != nil {
		return candidate, errRecovery
	}
	input, e := s.samplePair(st)
	pair := input.files
	if e != nil {
		return candidate, e
	}
	// A brand new in-memory result may precede the corresponding disk
	// save. Do not relabel an already known file as later progress.
	if db.conflicts(pair.Main, mark) {
		return candidate, errBusy
	}
	candidate = recoveryPoint{ID: id, Created: now.Unix(), Book: mark, Files: pair, Check: proof}
	next := db
	next.Pending = &candidate
	return candidate, s.storePair(input, db, next)
}

func (s recoveryStore) promote(candidate recoveryPoint, st saveStamp) error {
	db, e := s.read()
	if e != nil || db.Recheck != nil || db.Pending == nil || *db.Pending != candidate {
		return errRecovery
	}
	// A pending point from an interrupted publication can take the
	// resume path without calling prepare again.
	if db.conflicts(candidate.Files.Main, candidate.Book) || !s.unchanged(candidate.Files, st) {
		return errBusy
	}
	if e = s.verify(candidate.Files); e != nil {
		return e
	}
	next := db
	next.Pending = nil
	next.Rejoined = nil
	next.Round = nil
	next.Points = append([]recoveryPoint{candidate}, db.Points...)
	if len(next.Points) > recoverDepth {
		// A durable local commit is not evidence of a durable peer
		// commit. Failed promotions must not slowly evict the fallback.
		for i := len(next.Points) - 1; i > 0; i-- {
			id := next.Points[i].ID
			if db.Shared != nil && *db.Shared == id || db.Listed != nil && *db.Listed == id {
				continue
			}
			next.Points = append(next.Points[:i], next.Points[i+1:]...)
			break
		}
		if len(next.Points) > recoverDepth {
			return errRecovery
		}
	}
	return s.update(db, next)
}

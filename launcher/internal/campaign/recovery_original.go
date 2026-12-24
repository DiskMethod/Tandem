package campaign

// An original may really be empty, truncated, the wrong length, or
// absent. Preserve whatever regular bytes exist without ever treating
// them as a recovery target. All targets still require the exact full
// size, both indexed digests, the right local owner, and a confirmed vote.
import (
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"io"
	"os"
	"path/filepath"
)

func priorValid(p pairDigest) bool {
	return (p.Main == "" || validDigest(p.Main)) && (p.Backup == "" || validDigest(p.Backup))
}

// Stream rather than allocating from an untrusted damaged file length.
// A missing member has a distinct representation from an empty file.
func streamMember(path string, copyTo io.Writer) (string, error) {
	first, e := os.Lstat(path)
	if os.IsNotExist(e) {
		return "", nil
	}
	if e != nil || !first.Mode().IsRegular() || first.Size() < 0 {
		return "", errInterrupted
	}
	f, e := os.Open(path)
	if e != nil {
		return "", errInterrupted
	}
	defer f.Close()
	live, e := f.Stat()
	if e != nil || !os.SameFile(first, live) {
		return "", errInterrupted
	}
	digest := sha256.New()
	var dst io.Writer = digest
	if copyTo != nil {
		dst = io.MultiWriter(digest, copyTo)
	}
	if _, e = io.CopyN(dst, f, first.Size()); e != nil {
		return "", errInterrupted
	}
	last, e := os.Lstat(path)
	if e != nil || !os.SameFile(first, last) || first.Size() != last.Size() ||
		!first.ModTime().Equal(last.ModTime()) {
		return "", errInterrupted
	}
	return hex.EncodeToString(digest.Sum(nil)), nil
}

func (s recoveryStore) currentMember(i int) (string, error) {
	if !s.usable() || i < 0 || i >= len(recoveryNames) {
		return "", errInterrupted
	}
	return streamMember(filepath.Join(s.account, s.filenames()[i]), nil)
}

func (s recoveryStore) intact(tag string) bool {
	if !s.usable() || !validDigest(tag) {
		return false
	}
	got, e := streamMember(filepath.Join(s.home, filenameFor(tag)), nil)
	return e == nil && got == tag
}

func (s recoveryStore) verifyBefore(p pairDigest) bool {
	return priorValid(p) && (p.Main == "" || s.intact(p.Main)) && (p.Backup == "" || s.intact(p.Backup))
}

func (s recoveryStore) preserveMember(index int, tag string) (bool, error) {
	if !validDigest(tag) || !s.usable() {
		return false, errInterrupted
	}
	dest := filepath.Join(s.home, filenameFor(tag))
	occupied := exists(dest)
	if occupied && s.intact(tag) {
		return false, nil
	}
	if occupied {
		db, e := s.read()
		if e != nil || !db.objects()[tag] || exists(filepath.Join(s.base, repairRecord)) {
			return false, errInterrupted
		}
	}
	temp, e := os.CreateTemp(s.home, ".tandem-stage-*")
	if e != nil {
		return false, errInterrupted
	}
	defer os.Remove(temp.Name())
	got, e := streamMember(filepath.Join(s.account, s.filenames()[index]), temp)
	if errors.Join(e, temp.Sync(), temp.Close()) != nil || got != tag || !s.usable() {
		return false, errInterrupted
	}
	if s.vault.installCheckedCopy(temp.Name(), tag, occupied) != nil || !s.intact(tag) {
		return false, errInterrupted
	}
	return !occupied, nil
}

func (s recoveryStore) preserveCurrent(running func() bool) (before pairDigest, err error) {
	db, e := s.read()
	if e != nil {
		return before, errRecovery
	}
	var created []string
	defer func() {
		if err != nil {
			s.discardStaging(created)
		}
	}()
	for i, field := range []*string{&before.Main, &before.Backup} {
		if running() {
			return before, errRunning
		}
		*field, e = s.currentMember(i)
		if e != nil {
			return before, e
		}
		if *field != "" {
			made, e := s.preserveMember(i, *field)
			if e != nil {
				return before, e
			}
			if made {
				created = append(created, *field)
			}
		}
	}
	for i, tag := range [2]string{before.Main, before.Backup} {
		if now, e := s.currentMember(i); e != nil || now != tag {
			return before, errBusy
		}
	}
	if running() {
		return before, errRunning
	}
	if len(db.Before) == 0 || db.Before[0] != before {
		next := db
		next.Before = append([]pairDigest{before}, db.Before...)
		if len(next.Before) > 2 {
			next.Before = next.Before[:2]
		}
		if e = s.update(db, next); e != nil {
			return before, e
		}
	}
	return before, nil
}

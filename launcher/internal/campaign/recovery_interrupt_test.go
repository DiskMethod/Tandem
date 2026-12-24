package campaign

import (
	"errors"
	"os"
	"path/filepath"
	"testing"
)

// Stop at *every* game-closed boundary, not just after the companion.
// This simulates an interrupted process, not a filesystem power-loss model.
func TestRecoveryJournalAllStops(t *testing.T) {
	if testing.Short() {
		t.Skip("repeated cold repair")
	}
	closed := func() bool { return false }
	var stopped, finished int
	for _, hasCompanion := range []bool{false, true} {
		for at := 1; at <= 20; at++ {
			d := sampleDuo(t)
			if hasCompanion {
				for i := range d.side {
					d.move(t, i, 2)
				}
			}
			d.common(t, 1)
			x := &d.side[0]
			s := x.ctrl.store
			p := x.ctrl.db.Points[0]
			savePilot(t, s, 0, 4)
			if e := s.authorize(p, closed); e != nil {
				t.Fatal(e)
			}
			calls := 0
			err := x.base.repair(func() bool { calls++; return calls == at })
			if calls >= at {
				stopped++
				if !errors.Is(err, errInterrupted) || !exists(x.base.journalPath()) {
					t.Fatal("lost approval", at, err)
				}
			} else if err != nil {
				t.Fatal(err)
			} else {
				finished++
			}
			db, e := s.read()
			if e != nil || len(db.Before) != 1 || !s.verifyBefore(db.Before[0]) {
				t.Fatal("before image", at, e)
			}
			for j, tag := range []string{p.Files.Main, p.Files.Backup} {
				old := []string{db.Before[0].Main, db.Before[0].Backup}[j]
				got, e := s.currentMember(j)
				if e != nil || got != tag && got != old {
					t.Fatal("unknown intermediate file", at, j)
				}
			}
			if e = x.base.repair(closed); e != nil || exists(x.base.journalPath()) {
				t.Fatal("not resumed", at, e)
			}
			for j, tag := range []string{p.Files.Main, p.Files.Backup} {
				got, e := s.currentMember(j)
				if e != nil || got != tag {
					t.Fatal("incorrect resumed pair", at, j)
				}
			}
			db, e = s.read()
			if e != nil || db.Recheck == nil || *db.Recheck != p.ID || !s.verifyBefore(db.Before[0]) ||
				saveText(t, s, "AC60000.sl2") != "retail untouched" {
				t.Fatal("receipt", at)
			}
			if calls < at {
				break
			}
		}
	}
	if finished != 2 || stopped < 14 {
		t.Fatal("missing stop coverage", finished, stopped)
	}
	t.Logf("resumed %d distinct journal stop boundaries, including companion removal, plus %d uninterrupted controls", stopped, finished)
}

// All bytes below are generated locally for this test. One pilot has a
// full-size original and a damaged archive of it, plus an earlier intact
// point. Recheck the new disk pair, preservation copies and damaged files.
func TestRecoveryFullPairDamage(t *testing.T) {
	if testing.Short() {
		t.Skip("real file sizes, synthetic contents only")
	}
	d := sampleDuo(t)
	x := &d.side[0]
	x.base.size = saveSize
	x.ctrl.store.size = saveSize
	s := x.ctrl.store
	seed := func(n byte) {
		for i, file := range recoveryNames {
			if e := atomicBytes(filepath.Join(s.account, file), fixtureSave(n+byte(i))); e != nil {
				t.Fatal(e)
			}
		}
	}
	seed(30)
	first := d.common(t, 1)
	before := x.ctrl.db.Points[0]
	seed(70)
	x.q.Book = testProgress(2)
	d.move(t, 1, 2)
	d.common(t, 2)
	current := x.ctrl.db.Points[0]
	original := current.Files
	for i, tag := range []string{original.Main, original.Backup} {
		dst := filepath.Join(s.home, filenameFor(tag))
		f, e := os.OpenFile(dst, os.O_WRONLY, 0)
		if e != nil {
			t.Fatal(e)
		}
		// Known directory magic, not a random encrypted byte.
		if _, e = f.WriteAt([]byte{0}, int64(i)); e != nil {
			t.Fatal(e)
		}
		if f.Close() != nil || s.intact(tag) {
			t.Fatal("fixture undamaged")
		}
	}
	closed := func() bool { return false }
	if err := s.authorize(before, closed); err != nil {
		t.Fatal(err)
	}
	damaged, _ := filepath.Glob(filepath.Join(s.home, "snapshot-damaged-*.bin"))
	if len(damaged) != 2 || !s.verifyBefore(original) || s.verify(original) != nil {
		t.Fatal("recoverable evidence lost")
	}
	for _, file := range damaged {
		if data, e := safeRead(file, saveSize); e != nil || len(data) != saveSize || intactGameSave(data) {
			t.Fatal("missing damaged data", e)
		}
	}
	if e := x.base.repair(closed); e != nil {
		t.Fatal(e)
	}
	for i, tag := range []string{before.Files.Main, before.Files.Backup} {
		got, e := s.currentMember(i)
		if e != nil || got != tag {
			t.Fatal("wrong selected member", i)
		}
	}
	db, e := s.read()
	if e != nil || db.Recheck == nil || *db.Recheck != first || len(db.Before) != 1 || db.Before[0] != original || !s.verifyBefore(original) {
		t.Fatal("bad prior record")
	}
	if s.confirmed(current) != nil || s.confirmed(before) != nil || saveText(t, s, "AC60000.sl2") != "retail untouched" {
		t.Fatal("target, repaired point, or retail sentinel")
	}
}

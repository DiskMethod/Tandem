package campaign

import (
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"testing"
	"time"
)

// Last committed point -> personal edits without a new point -> sortie
// -> both journals advance while only one PC writes its primary.
// Exercise a cold reopen before and after the delayed save arrives.
func TestDelayedPersonalPrimary(t *testing.T) {
	for slow := 0; slow < 2; slow++ {
		d := sampleDuo(t)
		prior := d.common(t, 1)
		for i := range d.side {
			savePilot(t, d.side[i].ctrl.store, i, 30)
			d.side[i].q.Flags |= storyList
		}
		if d.common(t, 1) != prior {
			t.Fatal("personal edit rotated history")
		}
		for i := range d.side {
			x := &d.side[i]
			x.q.Flags = x.q.Flags&leading | leftGarage
			x.q.Book = progress{}
		}
		d.steps(t, 6)
		for i := range d.side {
			x := &d.side[i]
			db, e := x.ctrl.store.read()
			if e != nil || db.Departure == nil || db.Departure.Book != testProgress(1) ||
				db.Departure.Main != stamp([]byte(saveText(t, x.ctrl.store, save))) || x.ctrl.unpublished != nil {
				t.Fatal("missing primary witness", e)
			}
			if db.objects()[db.Departure.Main] || len(db.Points) != 1 || db.Pending != nil {
				t.Fatal("negative observation became a backup")
			}
		}
		newRoom(d)
		d.move(t, 1-slow, 2)
		x := &d.side[slow]
		x.q.Book = testProgress(2)
		makeFile(t, filepath.Join(x.ctrl.store.account, save+".bak"), "backup-new-01")
		for j := 0; j < 52; j++ {
			if j == 25 {
				newRoom(d)
			}
			d.steps(t, 1)
			for i, y := range d.side {
				db, err := y.ctrl.store.read()
				if err != nil || len(db.Points) != 1 || db.Points[0].ID != prior ||
					(i == slow && db.Pending != nil) || y.r.UI.Flags&protectedNow != 0 || y.r.Code == pointsSafe {
					t.Fatal("premature protection after cold restart", j, i, err)
				}
			}
		}
		d.move(t, slow, 2)
		d.steps(t, 50)
		next := d.common(t, 2)
		if next == prior {
			t.Fatal("old label")
		}
		for i, y := range d.side {
			p := y.ctrl.db.Points[0]
			if p.ID != next || p.Book != testProgress(2) || p.Files.Main != stamp([]byte(fmt.Sprintf("pilot-%d/m-002", i))) {
				t.Fatal("did not protect the actual later file")
			}
		}
	}
}

func TestPendingDepartureConflict(t *testing.T) {
	d := sampleDuo(t)
	prior := d.common(t, 1)
	x := &d.side[0]
	s := x.ctrl.store
	// Already indexed bytes require no extra record.
	x.ctrl.depart()
	if x.ctrl.db.Departure != nil || x.ctrl.unpublished != nil {
		t.Fatal("duplicated history")
	}
	savePilot(t, s, 0, 70)
	d.steps(t, 4)
	st, e := s.files()
	if e != nil {
		t.Fatal(e)
	}
	// A prior interrupted staging may already have the wrong label. It
	// must not be promotable through the pending-resume shortcut either.
	queued, e := s.prepare(trialCheck(t), testProgress(2), st, d.now)
	if e != nil {
		t.Fatal(e)
	}
	x.ctrl.depart()
	if e = s.promote(queued, st); !errors.Is(e, errBusy) {
		t.Fatal("pending bypass", e)
	}
	db, e := s.read()
	if e != nil || db.Departure == nil || db.Shared == nil || *db.Shared != prior || len(db.Points) != 1 {
		t.Fatal("lost committed fallback")
	}
	savePilot(t, s, 0, 71)
	x.ctrl.depart()
	check, e := s.read()
	if e != nil || check.Departure == nil || *check.Departure != *db.Departure {
		t.Fatal("repeated away replaced witness")
	}
	// The application itself is authorized by the same store and point
	// validation as usual. A completed replacement ends the old trip.
	closed := func() bool { return false }
	if s.authorize(db.Points[0], closed) != nil || x.base.repair(closed) != nil {
		t.Fatal("authorized repair")
	}
	after, e := s.read()
	if e != nil || after.Departure != nil || after.Pending != nil || after.Recheck == nil || *after.Recheck != prior {
		t.Fatal("did not retire old exclusion")
	}
}

func TestPrimaryScopeAndCost(t *testing.T) {
	d := sampleDuo(t)
	d.common(t, 1)
	x := &d.side[0]
	s := x.ctrl.store
	old := x.ctrl.garage
	savePilot(t, s, 0, 77)
	path := filepath.Join(s.account, save)
	future := time.Now().Add(time.Minute)
	if err := os.Chtimes(path, future, future); err != nil {
		t.Fatal(err)
	}
	x.ctrl.depart()
	if x.ctrl.db.Departure != nil || old.file[0] == nil {
		t.Fatal("inferred a preflight file not seen in the garage")
	}
	// Time exactly one launcher-side observation at full file size;
	// these are deliberately unparseable padding bytes. A witness has no
	// positive authority over integrity, and may not store an object.
	x.ctrl.store.size = saveSize
	for _, n := range recoveryNames {
		f, err := os.OpenFile(filepath.Join(s.account, n), os.O_RDWR, 0600)
		if err != nil {
			t.Fatal(err)
		}
		err = f.Truncate(saveSize)
		if f.Close() != nil || err != nil {
			t.Fatal("fixture length", err)
		}
	}
	x.ctrl.park(testProgress(1))
	start := time.Now()
	x.ctrl.depart()
	elapsed := time.Since(start)
	g := x.ctrl.db.Departure
	if g == nil || x.ctrl.db.objects()[g.Main] || len(x.ctrl.db.Points) != 1 {
		t.Fatal("invalid negative receipt")
	}
	for i := 0; i < 100; i++ {
		x.ctrl.depart()
	}
	if x.ctrl.db.Departure != g || x.ctrl.unpublished != nil {
		t.Fatal("repeated departure I/O")
	}
	t.Logf("One %d-byte synthetic primary plus local metadata: %v (not a game frame); 100 idle repeats", saveSize, elapsed)
}

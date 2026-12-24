package campaign

import (
	"os"
	"path/filepath"
	"testing"
	"time"
)

func newRoom(d *testDuo) {
	for i := range d.side {
		x := &d.side[i]
		x.ctrl = recoveryController{store: x.ctrl.store}
		x.q.Room++
		x.q.Flags = atRest | atGarage | sameBooks
		if i == 1 {
			x.q.Flags |= leading
		}
		x.q.Peer = pointWire{}
		x.r = pointResponse{}
	}
}

func TestRestoreReopensBook(t *testing.T) {
	for _, which := range []string{"exact", "one refused", "wrong loaded book", "new sortie", "cycle mismatch"} {
		t.Run(which, func(t *testing.T) {
			d := sampleDuo(t)
			old := d.common(t, 1)
			for i := range d.side {
				d.move(t, i, 2)
			}
			newest := d.common(t, 2)
			for i := range d.side {
				d.command(i, old)
			}
			d.steps(t, 12)
			for i := range d.side {
				x := &d.side[i]
				confirm := which != "one refused" || i == 0
				if x.ctrl.permit == nil {
					t.Fatal("missing agreed permit")
				}
				ok, e := x.ctrl.permit.apply(func() bool { return false }, func(string) bool { return confirm })
				if e != nil || ok != confirm {
					t.Fatal(i, e)
				}
				db, e := x.ctrl.store.read()
				if e != nil || (db.Recheck != nil) != confirm || confirm && *db.Recheck != old {
					t.Fatal("not safe across restart", e)
				}
				if confirm {
					x.q.Book = testProgress(1)
				}
			}
			newRoom(d)
			if which == "new sortie" {
				for i := range d.side {
					x := &d.side[i]
					x.q.Flags = x.q.Flags&leading | leftGarage
					x.q.Book = progress{}
				}
				d.steps(t, 3)
				for i := range d.side {
					x := &d.side[i]
					x.q.Flags = x.q.Flags&leading | atRest | atGarage | sameBooks
					d.move(t, i, 3)
					x.q.Credited = testProgress(3).Cleared &^ testProgress(1).Cleared
				}
			}
			if which == "wrong loaded book" {
				// Both copies agree with one another, but neither loaded
				// the intended run. They must not displace the good point.
				for i := range d.side {
					d.side[i].q.Book = testProgress(2)
				}
			}
			if which == "cycle mismatch" {
				d.side[1].q.Book.Cycle++
			}
			var feedback [2]int
			for j := 0; j < 48; j++ {
				d.steps(t, 1)
				for i := range d.side {
					if d.side[i].r.Code == pointsLoaded {
						feedback[i]++
					}
				}
			}
			for i := range d.side {
				x := &d.side[i]
				if which == "exact" && feedback[i] < 6 || which != "exact" && feedback[i] != 0 {
					t.Fatal("loaded-record notice was lost or stale", which, feedback)
				}
				db, e := x.ctrl.store.read()
				if e != nil || !x.r.Wire.has(old) || !x.r.Wire.has(newest) {
					t.Fatal("lost history", e)
				}
				switch which {
				case "exact":
					if x.r.Code != pointsSafe || db.Recheck != nil || len(db.Points) != 2 ||
						db.Points[0].ID != old || x.r.UI.Rows[0].ID != old {
						t.Fatal("not verified", x.r.Code)
					}
				case "one refused", "cycle mismatch":
					if x.r.Code != pointsDifferent || len(db.Points) != 2 {
						t.Fatal("false reconciliation", x.r.Code)
					}
				case "wrong loaded book":
					if x.r.Code != pointsRecheck || db.Recheck == nil || len(db.Points) != 2 || x.r.UI.Flags&mayChoose == 0 {
						t.Fatal("restored files but never checked progress", x.r.Code)
					}
				case "new sortie":
					if x.r.Code != pointsSafe || db.Recheck != nil || len(db.Points) != 3 || db.Points[0].Book != testProgress(3) {
						t.Fatal("legitimate later credit", x.r.Code)
					}
				}
			}
		})
	}
}

func TestPointMutationAfterReady(t *testing.T) {
	for _, change := range []string{"withdraw", "deploy", "new partner", "expired", "tampered", "unreadable"} {
		t.Run(change, func(t *testing.T) {
			d := sampleDuo(t)
			old := d.common(t, 1)
			for i := range d.side {
				d.move(t, i, 2)
			}
			good := d.common(t, 2)
			for i := range d.side {
				d.command(i, old)
			}
			d.steps(t, 13)
			for i := range d.side {
				if d.side[i].ctrl.permit == nil {
					t.Fatal("not ready")
				}
			}
			x := &d.side[1]
			switch change {
			case "withdraw":
				d.command(1, pointID{})
			case "deploy":
				x.q.Flags = leftGarage
				x.q.Book = progress{}
			case "new partner":
				newRoom(d)
			case "expired":
				d.now = d.now.Add(maxPermitAge + time.Second)
			case "tampered":
				makeFile(t, filepath.Join(x.ctrl.store.home, filenameFor(x.ctrl.permit.point.Files.Main)), "XXXXXXXXXXXXX")
			case "unreadable":
				makeFile(t, filepath.Join(x.ctrl.store.home, recoverHistory), "corrupt")
			}
			d.steps(t, 16)
			for i, y := range d.side {
				if y.ctrl.permit != nil {
					t.Fatal("permit survived", change, i)
				}
				if change == "tampered" && (!y.r.Wire.has(good) || y.r.UI.Count != 1 || y.r.UI.Rows[0].ID != good) {
					t.Fatal("damaged point remained selectable or displaced a good one")
				}
			}
		})
	}
}

func TestPointSlowOrDamagedHistory(t *testing.T) {
	d := sampleDuo(t)
	old := d.common(t, 1)
	for i := range d.side {
		d.move(t, i, 2)
	}
	damaged := d.common(t, 2)
	p := d.side[0].ctrl.db.Points[0]
	s := d.side[0].ctrl.store
	makeFile(t, filepath.Join(s.home, filenameFor(p.Files.Main)), "XXXXXXXXXXXXX")
	newRoom(d)
	for i := range d.side {
		x := &d.side[i]
		x.q.Flags = atRest | x.q.Flags&leading
		x.q.Book = progress{}
	}
	d.steps(t, 16)
	for i, x := range d.side {
		if x.r.UI.Count != 1 || x.r.UI.Rows[0].ID != old || x.r.UI.Flags&mayChoose == 0 || (i == 0 && x.r.Wire.has(damaged)) {
			t.Fatal("unverified history entry", i)
		}
	}
	if e := os.Remove(filepath.Join(s.home, filenameFor(p.Files.Main))); e != nil {
		t.Fatal(e)
	}
	for i := range d.side {
		d.move(t, i, 3)
		d.side[i].q.Flags |= atGarage | sameBooks
	}
	d.common(t, 2)
	if !d.side[0].r.Wire.has(old) {
		t.Fatal("prior good fallback removed")
	}
}

func TestPointBusyAndUnverifiedCycle(t *testing.T) {
	d := sampleDuo(t)
	d.common(t, 1)
	for i := range d.side {
		d.move(t, i, 2)
	}
	x := &d.side[1]
	x.q.Flags = atRest | atGarage | writerBusy
	d.steps(t, 40)
	if x.r.Code != pointsBusy || x.r.UI.Count != 1 {
		t.Fatal("writer wasn't a veto")
	}
	x.q.Flags = atRest | atGarage | sameBooks
	x.q.Book.Cycle = 0
	if x.q.valid(x.q.Session) {
		t.Fatal("unknown cycle")
	}
	x.q.Book.Cycle = 10001
	if x.q.valid(x.q.Session) {
		t.Fatal("corrupt cycle")
	}
	x.q.Book.Cycle = 2
	d.steps(t, 40)
	if x.r.Code != pointsDifferent || len(x.ctrl.db.Points) != 1 {
		t.Fatal("matched incompatible cycles")
	}
	x.q.Book.Cycle = 1
	d.common(t, 2)
}

package campaign

import "testing"

// Earlier clears remain part of the same campaign even after the next
// garage has retired the interpreter's per-sortie promises.
func TestHistoryWithdrawal(t *testing.T) {
	for _, mode := range []string{"same count", "more clears", "smaller", "cached older", "only one anchor", "reopened"} {
		t.Run(mode, func(t *testing.T) {
			d := sampleDuo(t)
			prior := d.common(t, 1)
			for i := range d.side {
				d.move(t, i, 2)
				d.side[i].q.Flags |= storyList
			}
			latest := d.common(t, 2)
			if mode == "reopened" {
				newRoom(d)
			}
			b := testProgress(1)
			switch mode {
			case "same count", "reopened", "only one anchor":
				b.Cleared = 6
				b.Available = 8
			case "more clears":
				b.Cleared = 30
				b.Available = 32
			case "smaller":
				b.Cleared = 2
				b.Available = 32
			}
			for i := range d.side {
				x := &d.side[i]
				if mode == "only one anchor" && i == 1 {
					db, err := x.ctrl.store.read()
					if err != nil {
						t.Fatal(err)
					}
					changed := db
					changed.Shared = nil
					if x.ctrl.store.update(db, changed) != nil || x.ctrl.reload() != nil {
						t.Fatal("failed to model asymmetric receipt")
					}
				}
				savePilot(t, x.ctrl.store, i, 3)
				x.q.Flags |= storyList
				x.q.Book = b
				x.q.Credited = b.Cleared // local credits cannot excuse lost history
			}
			d.steps(t, 48)
			for i := range d.side {
				x := &d.side[i]
				db, err := x.ctrl.store.read()
				own := mode != "only one anchor" || i != 1
				if err != nil || len(db.Points) != 2 || db.Pending != nil || db.Listed == nil || *db.Listed != latest ||
					own && (db.Shared == nil || *db.Shared != latest) || x.r.Code != pointsRetracted ||
					(x.r.Wire.Flags&peerRetracted != 0) != own || !x.r.Wire.Salt.empty() ||
					x.r.UI.Flags&protectedNow != 0 || x.r.UI.Flags&mayChoose == 0 || x.ctrl.permit != nil {
					t.Fatal("regression not isolated", i, err, x.r.Code, x.r.Wire.Flags)
				}
				if _, ok := db.find(prior); !ok {
					t.Fatal("previous point evicted")
				}
				// A genuine correction makes promotion possible again.
				d.move(t, i, 4)
				x.q.Credited = 0
			}
			if next := d.common(t, 3); next == latest || next == prior {
				t.Fatal("did not recover")
			}
		})
	}
}

// The peer holding the newer anchor must publish a veto even on the
// first sample in a new room. Its partner might already have audited
// the only older object common to the two remaining catalogs.
func TestHistoryColdIntersection(t *testing.T) {
	for side := 0; side < 2; side++ {
		for _, delayed := range []bool{false, true} {
			d := sampleDuo(t)
			old := d.common(t, 1)
			lagging := &d.side[1-side]
			previous, err := lagging.ctrl.store.read()
			if err != nil {
				t.Fatal(err)
			}
			for i := range d.side {
				d.move(t, i, 2)
			}
			newest := d.common(t, 2)
			db, err := lagging.ctrl.store.read()
			if err != nil || lagging.ctrl.store.update(db, previous) != nil {
				t.Fatal("failed to set up the older catalog", err)
			}
			newRoom(d)
			for i := range d.side {
				d.side[i].q.Book = testProgress(1)
				d.side[i].q.Flags |= storyList
			}
			for n := 0; n < 24; n++ {
				mask := 3
				if delayed && (n == 3 || n == 4) {
					mask = 1 << (1 - side)
				}
				d.tick(t, 230, mask, mask)
				for i := range d.side {
					x := &d.side[i]
					if x.r.Code == pointsSafe || x.r.UI.Flags&protectedNow != 0 ||
						x.r.Wire.Flags&peerSteady != 0 || !x.r.Wire.Pending.empty() {
						t.Fatalf("transient stale recovery claim: newer=%d observer=%d sample=%d", side, i, n)
					}
				}
			}
			for i := range d.side {
				x := &d.side[i]
				idx, err := x.ctrl.store.read()
				want := old
				if i == side {
					want = newest
				}
				if err != nil || idx.Shared == nil || *idx.Shared != want || idx.Pending != nil ||
					x.r.Code != pointsRetracted || x.r.UI.Count != 1 || x.r.UI.Flags&mayChoose == 0 {
					t.Fatal("lost the prior common point or changed the anchor", i, x.r.Code, err)
				}
			}
		}
	}
}

func TestHistoryTurn(t *testing.T) {
	for _, mode := range []string{"ordinary", "counter capped", "ambiguous turn", "same chapter", "one witness",
		"earlier cycle", "earlier cycle same clears"} {
		t.Run(mode, func(t *testing.T) {
			d := sampleDuo(t)
			for i := range d.side {
				x := &d.side[i]
				x.q.Book = testProgress(5)
				x.q.Book.Chapter = 5
				if mode != "ordinary" {
					x.q.Book.Cycle = 10000
				}
			}
			old := d.common(t, 1)
			for i := range d.side {
				x := &d.side[i]
				savePilot(t, x.ctrl.store, i, 2)
				x.q.Book = testProgress(1)
				x.q.Book.Chapter = 1
				x.q.Book.Cycle = 10000
				if mode == "ordinary" {
					x.q.Book.Cycle = 2
				}
				if mode == "earlier cycle" || mode == "earlier cycle same clears" {
					x.q.Book.Cycle = 9999
					if mode == "earlier cycle same clears" {
						x.q.Book = testProgress(5)
						x.q.Book.Cycle = 9999
						x.q.Book.Chapter = 5
					}
				}
				if mode == "same chapter" {
					x.q.Book.Chapter = 5
				}
				if mode == "counter capped" || mode == "same chapter" || (mode == "one witness" && i == 0) {
					x.q.Flags |= cappedTurn
				}
			}
			if mode == "ordinary" || mode == "counter capped" {
				if d.common(t, 2) == old {
					t.Fatal("stale cycle")
				}
			} else {
				d.steps(t, 34)
				for i := range d.side {
					x := &d.side[i]
					if x.r.Code != pointsRetracted || x.r.UI.Flags&protectedNow != 0 || x.r.UI.Count != 1 {
						t.Fatal("false turn", i, x.r.Code)
					}
				}
			}
		})
	}
}

func TestRetractedFrame(t *testing.T) {
	w := pointWire{Room: 1, Serial: 1, Magic: pointsMagic, Flags: peerCapture | peerRest | peerGarage | peerRetracted, Book: testProgress(1)}
	if !w.valid(1) {
		t.Fatal("missing clear report")
	}
	for _, flag := range []uint32{peerList, peerSteady, peerLocked, peerReady, peerRechecking, peerDamaged, peerAway} {
		p := w
		p.Flags |= flag
		if p.valid(1) {
			t.Fatal("incompatible flags", flag)
		}
	}
	w.Pending = randomID()
	if w.valid(1) {
		t.Fatal("cannot also publish")
	}
}

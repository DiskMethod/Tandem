package campaign

import (
	"os"
	"path/filepath"
	"testing"
)

// Garage command lists aren't present during every post-sortie conversation.
// Drive the actual file store/peer exchange with a deterministic clock.
func returnFromSortie(t *testing.T, d *testDuo) {
	t.Helper()
	for i := range d.side {
		x := &d.side[i]
		x.q.Flags = x.q.Flags&leading | leftGarage
		x.q.Book = progress{}
		x.q.Credited = 0
	}
	d.steps(t, 4)
	for i := range d.side {
		x := &d.side[i]
		x.q.Flags = x.q.Flags&leading | atRest | atGarage | sameBooks | afterClear
		x.q.Credited = 2
		x.q.Book = testProgress(2)
	}
}

func TestAfterClearBeforeMissions(t *testing.T) {
	for late := 0; late < 2; late++ {
		d := sampleDuo(t)
		old := d.common(t, 1)
		returnFromSortie(t, d)
		d.move(t, 1-late, 2)
		slow := &d.side[late]
		// A rotated companion, matching labels, doubled clicks or
		// a slow peer may not relabel the previous primary.
		makeFile(t, filepath.Join(slow.ctrl.store.account, save+".bak"), "backup-new-01")
		d.steps(t, 30)
		for _, x := range d.side {
			if x.r.Code == pointsSafe || x.r.UI.Flags&protectedNow != 0 ||
				x.ctrl.db.Pending != nil || len(x.ctrl.db.Points) != 1 || x.ctrl.db.Points[0].ID != old {
				t.Fatal("premature publication", late, x.r.Code)
			}
		}
		d.move(t, late, 2)
		next := d.common(t, 2)
		if next == old {
			t.Fatal("kept the previous title")
		}
		for _, x := range d.side {
			if x.r.Wire.Flags&peerList != 0 || x.r.UI.Listed == 1 || x.ctrl.permit != nil ||
				x.ctrl.db.Points[0].Book != testProgress(2) || x.ctrl.db.Points[0].ID != next {
				t.Fatal("passive result turned into a menu, vote, or wrong book")
			}
		}
		// Do not rotate the history a second time on a subsequent visit.
		for i := range d.side {
			d.side[i].q.Flags &^= afterClear
			d.side[i].q.Flags |= storyList
		}
		if d.common(t, 2) != next {
			t.Fatal("duplicate point upon entering Missions")
		}
	}
}

func TestAfterClearSpansReloadAndUnequalReturns(t *testing.T) {
	// The two games unloaded for ~1 second on a retry. Later one
	// returned to the garage about 23 seconds before the other.
	for lead := 0; lead < 2; lead++ {
		d := sampleDuo(t)
		d.common(t, 1)
		returnFromSortie(t, d)
		for _, f := range []uint32{0, atRest, atRest, atRest, leftGarage} {
			for i := range d.side {
				x := &d.side[i]
				x.q.Flags = x.q.Flags&leading | f
				x.q.Book, x.q.Credited = progress{}, 0
			}
			d.steps(t, 1)
		}
		returnFromSortie(t, d)
		late := &d.side[1-lead]
		late.q.Flags = late.q.Flags&leading | leftGarage
		late.q.Book, late.q.Credited = progress{}, 0
		d.move(t, lead, 2)
		d.steps(t, 101)
		if d.side[lead].r.Code == pointsSafe || d.side[lead].ctrl.db.Pending != nil {
			t.Fatal("one pilot was still in the mission")
		}
		late.q.Flags = late.q.Flags&leading | atRest | atGarage | sameBooks | afterClear
		late.q.Credited = 2
		d.move(t, 1-lead, 2)
		d.common(t, 2)
	}
}

func TestAfterClearNeedsItsOwnDeparture(t *testing.T) {
	for _, changedAtDeparture := range []bool{false, true} {
		d := sampleDuo(t)
		d.common(t, 1)
		if changedAtDeparture {
			// Garage edits were made after the last protected sample.
			d.move(t, 0, 2)
		} else {
			// Old takeoff observed correctly, but neither game parked
			// another baseline before the second takeoff.
			returnFromSortie(t, d)
			d.steps(t, 1)
		}
		returnFromSortie(t, d)
		d.move(t, 0, 2)
		d.move(t, 1, 2)
		d.steps(t, 24)
		for _, x := range d.side {
			if x.r.Code == pointsSafe || x.ctrl.db.Pending != nil || len(x.ctrl.db.Points) != 1 {
				t.Fatal("used the previous takeoff", x.r.Code)
			}
		}
		for i := range d.side {
			d.side[i].q.Flags &^= afterClear
		}
		d.common(t, 2) // verified interactive garage remains usable
	}
}

func TestAfterClearVeto(t *testing.T) {
	d := sampleDuo(t)
	d.common(t, 1)
	returnFromSortie(t, d)
	x := &d.side[0]
	q := x.q
	if x.ctrl.returnedSave(q) {
		t.Fatal("no write")
	}
	d.move(t, 0, 2)
	if !x.ctrl.returnedSave(q) {
		t.Fatal("changed primary missed")
	}
	for _, bad := range []func(*pointRequest){
		func(m *pointRequest) { m.Flags |= storyList },
		func(m *pointRequest) { m.Flags |= writerBusy },
		func(m *pointRequest) { m.Credited = 0 },
		func(m *pointRequest) { m.Action = pointVote; m.Target = randomID(); m.Command = 1 },
	} {
		m := q
		bad(&m)
		if m.valid(m.Session) {
			t.Fatal("overbroad passive request", m.Flags)
		}
	}
	q.Credited = 1
	if x.ctrl.returnedSave(q) {
		t.Fatal("unrelated credit")
	}
	q = x.q
	q.Book, q.Credited = testProgress(3), 6
	if x.ctrl.returnedSave(q) {
		t.Fatal("several credits on one passive return")
	}
	q = x.q
	q.Book.Cycle++
	if x.ctrl.returnedSave(q) {
		t.Fatal("wrong cycle")
	}
	q = x.q
	q.Book.Cleared &^= 1
	if x.ctrl.returnedSave(q) {
		t.Fatal("withdrawn credit")
	}
	if err := os.Remove(filepath.Join(x.ctrl.store.account, save)); err != nil {
		t.Fatal(err)
	}
	if x.ctrl.returnedSave(x.q) {
		t.Fatal("missing primary")
	}
	x.ctrl.takeoff = parkedPrimary{}
	d.move(t, 0, 2)
	if x.ctrl.returnedSave(x.q) {
		t.Fatal("missing pre-flight witness")
	}
}

func TestPassiveAutomaticPassage(t *testing.T) {
	const chain = uint64(1<<33 | 1<<37) // 4030 immediately followed by 4200, not 4035
	if progressPassages[chain] != 4200 || progressPassages[1<<34|1<<37] != 0 {
		t.Fatal("wrong follow vocabulary")
	}
	for late := 0; late < 2; late++ {
		d := sampleDuo(t)
		old := d.common(t, 1)
		for i := range d.side {
			x := &d.side[i]
			x.q.Flags = x.q.Flags&leading | leftGarage
			x.q.Book = progress{}
		}
		d.steps(t, 3)
		final := testProgress(1)
		final.Cleared |= chain
		for i := range d.side {
			x := &d.side[i]
			savePilot(t, x.ctrl.store, i, 2) // first mission saved, not the second
			x.q.Leg = 4200
		}
		d.steps(t, 4)
		for i := range d.side { // unload / checkpoint retry is not a new departure
			x := &d.side[i]
			x.q.Leg = 0
			x.q.Flags = x.q.Flags&leading | atRest
		}
		d.steps(t, 2)
		for i := range d.side {
			x := &d.side[i]
			x.q.Flags = x.q.Flags&leading | leftGarage
		}
		d.steps(t, 3)
		for i := range d.side {
			x := &d.side[i]
			x.q.Book = final
			x.q.Flags = x.q.Flags&leading | atRest | atGarage | sameBooks | afterClear | afterChain
			x.q.Credited = chain
			if x.ctrl.returnedSave(x.q) {
				t.Fatal("first save was mistaken for both clears")
			}
		}
		savePilot(t, d.side[1-late].ctrl.store, 1-late, 3)
		d.steps(t, 26)
		for _, x := range d.side {
			if x.r.Code == pointsSafe || len(x.ctrl.db.Points) != 1 || x.ctrl.db.Points[0].ID != old {
				t.Fatal("one-sided publication")
			}
		}
		x := &d.side[late]
		savePilot(t, x.ctrl.store, late, 3)
		for which := 0; which < 8; which++ {
			q, ctrl := x.q, x.ctrl
			switch which {
			case 0:
				q.Flags &^= afterChain
			case 1:
				q.Credited &^= 1 << 33
			case 2:
				q.Book.Cleared |= 4
			case 3:
				q.Book.Cleared &^= 1
			case 4:
				q.Book.Cycle++
			case 5:
				ctrl.leg = 0
			case 6:
				ctrl.handoff = saveStamp{}
			case 7:
				q.Flags &^= afterClear
			}
			if q.valid(q.Session) && ctrl.returnedSave(q) {
				t.Fatal("invalid passive path", which)
			}
		}
		next := d.common(t, 2)
		if old == next {
			t.Fatal("unchanged receipt")
		}
		for _, side := range d.side {
			if side.r.Wire.Flags&peerList != 0 || side.ctrl.db.Points[0].Book != final {
				t.Fatal("passive path fabricated menu evidence or credited the wrong book")
			}
		}
	}
}

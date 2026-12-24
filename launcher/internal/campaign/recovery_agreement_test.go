package campaign

import (
	"bytes"
	"errors"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestPointReceiptProof(t *testing.T) {
	w := pointWire{Magic: pointsMagic, Room: 12, Serial: 8, Flags: peerRest | peerGarage | peerCapture, Book: testProgress(4)}
	for row := range w.History {
		w.History[row] = randomID()
		packet := w
		id := w.History[row]
		packet.Round = restoreRound{31, 32}
		if !packet.attest(id) || packet.restoreProof() != id || !packet.valid(12) {
			t.Fatal("sender row", row)
		}
		packet.Flags |= peerRechecking
		if !packet.valid(12) {
			t.Fatal("pending proof")
		}
		for _, change := range []func(*pointWire){
			func(x *pointWire) { x.Round.Local = 0 },
			func(x *pointWire) { x.Round.Partner = x.Round.Local },
			func(x *pointWire) { x.Flags &^= proofMask },
			func(x *pointWire) { x.Flags |= peerSteady },
			func(x *pointWire) { x.History[row] = pointID{} },
			func(x *pointWire) { x.Flags &^= peerCapture },
			func(x *pointWire) { x.Salt = randomID() },
			func(x *pointWire) { x.Pending = randomID() },
			func(x *pointWire) { x.Choice = id; x.Ballot = 11 },
		} {
			bad := packet
			change(&bad)
			if bad.valid(12) {
				t.Fatal("accepted mixed proof")
			}
		}
	}
	for _, bad := range []uint32{6 << proofShift, 7 << proofShift, 1 << 14, peerSteady | peerRechecking, peerRetracted | peerRechecking} {
		copy := w
		copy.Flags |= bad
		if copy.valid(12) {
			t.Fatal("invalid row or state", bad)
		}
	}
	q := sampleDuo(t).side[0].q
	q.Credited = q.Book.Available
	if q.valid(q.Session) {
		t.Fatal("offered is not cleared")
	}
	q.Credited = q.Book.Cleared
	q.Flags &^= sameBooks
	if q.valid(q.Session) {
		t.Fatal("credits without two matching books")
	}
}

func applyCommon(t *testing.T, d *testDuo, id pointID, masks int) {
	t.Helper()
	for i := range d.side {
		d.command(i, id)
	}
	d.steps(t, 12)
	for i := range d.side {
		x := &d.side[i]
		permit := x.ctrl.permit
		if permit == nil || permit.point.ID != id {
			t.Fatal("missing two-way vote")
		}
		accept := masks&(1<<i) != 0
		ok, err := permit.apply(func() bool { return false }, func(string) bool { return accept })
		if err != nil || ok != accept {
			t.Fatal("local choice", err)
		}
		if accept {
			x.q.Book = permit.point.Book
		}
	}
	newRoom(d)
}

func TestSameBookNeedsTwoRestores(t *testing.T) {
	for lead := 0; lead < 2; lead++ {
		d := sampleDuo(t)
		id := d.common(t, 1)
		// Before either test, both pilots already restored this exact ID
		// and agreed. That prior receipt cannot approve another rollback.
		applyCommon(t, d, id, 3)
		d.steps(t, 32)
		for i := range d.side {
			x := &d.side[i]
			if x.ctrl.db.Rejoined != nil || x.ctrl.db.Recheck != nil || x.r.Code != pointsSafe {
				t.Fatal("old receipt still active", x.r.Code)
			}
			savePilot(t, x.ctrl.store, i, 12+i) // purchases but unchanged mission list
		}
		applyCommon(t, d, id, 1<<lead)
		for tick := 0; tick < 32; tick++ {
			d.steps(t, 1)
			for _, x := range d.side {
				if x.r.Code == pointsLoaded || x.r.Code == pointsAdvanced {
					t.Fatal("unilateral receipt")
				}
			}
		}
		for i, x := range d.side {
			if x.r.Code != pointsUnpaired || x.r.UI.Flags&protectedNow != 0 || x.r.UI.Count != 1 ||
				x.r.UI.Flags&mayChoose == 0 || (x.ctrl.db.Recheck != nil) != (i == lead) {
				t.Fatalf("didn't preserve choice on side %d: %d", i, x.r.Code)
			}
		}
		applyCommon(t, d, id, 3)
		d.common(t, 1)
	}
}

func TestRestoreReceiptRestartBetweenChecks(t *testing.T) {
	for lead := 0; lead < 2; lead++ {
		d := sampleDuo(t)
		id := d.common(t, 1)
		for i := range d.side {
			d.move(t, i, 2)
		}
		d.common(t, 2)
		applyCommon(t, d, id, 3)
		// Let only one PC durably accept the post-restore check, then
		// restart both. Their index orders and proof rows now differ.
		for n := 0; n < 24 && d.side[lead].ctrl.db.Rejoined == nil; n++ {
			d.side[1-lead].ctrl.checkedSince = d.now
			d.steps(t, 1)
		}
		if d.side[lead].ctrl.db.Rejoined == nil || d.side[1-lead].ctrl.db.Recheck == nil {
			t.Fatal("missed split point")
		}
		newRoom(d)
		d.steps(t, 34)
		for _, x := range d.side {
			if x.r.Code != pointsSafe || x.ctrl.db.Recheck != nil || x.ctrl.db.Rejoined != nil || x.r.UI.Rows[0].ID != id {
				t.Fatal("did not resume a partial recheck", x.r.Code)
			}
		}
	}
}

func TestRestoreRequiresAllAddedAwards(t *testing.T) {
	for _, proof := range []uint64{0, 2, 6} {
		d := sampleDuo(t)
		id := d.common(t, 1)
		applyCommon(t, d, id, 3)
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
			x.q.Credited = 6
		}
		d.side[1].q.Credited = proof
		d.steps(t, 48)
		for _, x := range d.side {
			if proof == 6 {
				if x.r.Code != pointsSafe || len(x.ctrl.db.Points) != 2 {
					t.Fatal("new awards not recognized")
				}
			} else if x.ctrl.db.Recheck == nil || len(x.ctrl.db.Points) != 1 || (x.r.Code != pointsRecheck && x.r.Code != pointsUnpaired) {
				t.Fatal("crossed unverified awards", x.r.Code)
			}
		}
	}
}

func TestRecoveryLastCheckAfterStage(t *testing.T) {
	for member := 0; member <= 1; member++ {
		d := sampleDuo(t)
		for i := range d.side {
			d.move(t, i, 2)
		}
		d.common(t, 1)
		x := &d.side[0]
		s := x.ctrl.store
		savePilot(t, s, 0, 3)
		closed := func() bool { return false }
		if s.authorize(x.ctrl.db.Points[0], closed) != nil {
			t.Fatal("cannot emulate interrupted restore")
		}
		path := filepath.Join(s.account, recoveryNames[member])
		changed := false
		// Interrupt after the replacement companion has been flushed,
		// not during the preflight. Both members must be protected.
		err := x.base.repair(func() bool {
			staged, _ := filepath.Glob(filepath.Join(s.account, ".tandem-stage-*"))
			if len(staged) > 0 && !changed {
				makeFile(t, path, "owner changed after stage")
				changed = true
			}
			return false
		})
		if !changed || !errors.Is(err, errInterrupted) || saveText(t, s, recoveryNames[member]) != "owner changed after stage" || !exists(x.base.journalPath()) {
			t.Fatal("overwrote changed file", member, err)
		}
		if saveText(t, s, recoveryNames[1-member]) != []string{"pilot-0/b-002", "pilot-0/m-003"}[member] {
			t.Fatal("partial publication")
		}
		savePilot(t, s, 0, 3)
		if x.base.repair(closed) != nil || saveText(t, s, save) != "pilot-0/m-002" {
			t.Fatal("known interruption did not resume")
		}
	}
}

func TestRecoveryArchiveCollision(t *testing.T) {
	for _, kind := range []string{"indexed", "orphan", "directory", "link", "partial-stage"} {
		d := sampleDuo(t)
		d.common(t, 1)
		x := &d.side[0]
		s := x.ctrl.store
		first := x.ctrl.db.Points[0]
		for i := range d.side {
			d.move(t, i, 2)
		}
		if kind != "orphan" {
			d.common(t, 2)
		}
		tag := stamp([]byte("pilot-0/m-002"))
		path := filepath.Join(s.home, filenameFor(tag))
		corrupt := strings.Repeat("!", 13)
		switch kind {
		case "directory", "link":
			if err := os.Remove(path); err != nil {
				t.Fatal(err)
			}
			if kind == "directory" {
				if err := os.Mkdir(path, 0700); err != nil {
					t.Fatal(err)
				}
			} else if e := os.Symlink(filepath.Join(s.account, "AC60000.sl2"), path); e != nil {
				continue
			}
		default:
			makeFile(t, path, corrupt)
		}
		if kind == "partial-stage" {
			staged := filepath.Join(s.home, ".tandem-stage-test")
			makeFile(t, staged, "partial")
			if s.vault.installCheckedCopy(staged, tag, true) == nil {
				t.Fatal("partial stage accepted")
			}
		} else {
			err := s.authorize(first, func() bool { return false })
			if (err == nil) != (kind == "indexed") {
				t.Fatal(kind, err)
			}
		}
		bad, _ := filepath.Glob(filepath.Join(s.home, "snapshot-damaged-*.bin"))
		if kind == "indexed" {
			if len(bad) != 1 || !s.intact(tag) {
				t.Fatal("missing repaired archive")
			}
			if b, e := os.ReadFile(bad[0]); e != nil || !bytes.Equal(b, []byte(corrupt)) {
				t.Fatal("damaged member not preserved")
			}
			if x.base.repair(func() bool { return false }) != nil || saveText(t, s, save) != "pilot-0/m-001" {
				t.Fatal("earlier recovery failed")
			}
		} else if len(bad) != 0 || saveText(t, s, save) != "pilot-0/m-002" || exists(x.base.journalPath()) {
			t.Fatal("changed an unrelated object")
		}
		if saveText(t, s, "AC60000.sl2") != "retail untouched" {
			t.Fatal("cross-profile write")
		}
	}
}

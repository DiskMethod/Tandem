package campaign

import "testing"

// Reusing an ID is legitimate: a point can be the only common backup.
// Reusing a prior application of that ID is not. Exercise the windows
// before either acknowledgement, after one, and after both but before
// the ordinary steady exchange clears the durable proof.
func TestRepeatAtUnsettledPoint(t *testing.T) {
	for _, cut := range []int{0, 1, 2} {
		for _, side := range []int{0, 1} {
			d := sampleDuo(t)
			id := d.common(t, 1)
			applyCommon(t, d, id, 3)
			d.steps(t, 4)
			if cut != 0 {
				for j := 0; j < 30 && d.side[1-side].ctrl.db.Rejoined == nil; j++ {
					if cut == 1 {
						d.side[side].ctrl.checkedSince = d.now
					}
					d.steps(t, 1)
				}
			}
			for i := range d.side {
				x := &d.side[i]
				if (x.ctrl.db.Rejoined != nil) != (cut == 2 || cut == 1 && i != side) {
					t.Fatal("missed intended crash window", cut, i)
				}
			}
			other := d.side[1-side].ctrl.store
			savePilot(t, other, 1-side, 87)
			before := saveText(t, other, save)
			applyCommon(t, d, id, 1<<side)
			for j := 0; j < 30; j++ {
				d.steps(t, 1)
				for _, x := range d.side {
					if x.r.UI.Flags&protectedNow != 0 || x.r.Code == pointsLoaded ||
						x.r.Code == pointsAdvanced || x.r.Code == pointsSafe {
						t.Fatal("separate applications joined", cut, j, x.r.Code)
					}
				}
				if j == 15 {
					newRoom(d)
				}
			}
			if d.side[side].ctrl.db.Recheck == nil || saveText(t, other, save) != before {
				t.Fatal("unconfirmed recheck retired or declining pilot changed")
			}
			applyCommon(t, d, id, 3)
			d.common(t, 1)
		}
	}
}

func TestColdRoundPair(t *testing.T) {
	for _, legacy := range []bool{false, true} {
		d := sampleDuo(t)
		id := d.common(t, 1)
		for i := range d.side {
			s := d.side[i].ctrl.store
			p := d.side[i].ctrl.db.Points[0]
			closed := func() bool { return false }
			if s.authorize(p, closed) != nil || d.side[i].base.repair(closed) != nil {
				t.Fatal("cold application")
			}
			db, err := s.read()
			if err != nil || db.Recheck == nil || *db.Recheck != id || db.Round == nil || !db.Round.valid(true) || db.Round.Partner != 0 {
				t.Fatal("missing durable local instance", err)
			}
			if legacy {
				old := db
				old.Round = nil
				if s.update(db, old) != nil {
					t.Fatal("legacy setup")
				}
			}
		}
		newRoom(d)
		for j := 0; j < 26 && d.side[0].ctrl.db.Rejoined == nil; j++ {
			d.side[1].ctrl.checkedSince = d.now
			d.steps(t, 1)
		}
		a, b := d.side[0].ctrl.db, d.side[1].ctrl.db
		if a.Rejoined == nil || b.Recheck == nil || a.Round == nil || b.Round == nil ||
			a.Round.Partner != b.Round.Local || b.Round.Partner != 0 {
			t.Fatal("wrong cold acknowledgement", legacy)
		}
		newRoom(d)
		d.common(t, 1)
		for _, x := range d.side {
			if x.ctrl.db.Round != nil || x.ctrl.db.Recheck != nil || x.ctrl.db.Rejoined != nil {
				t.Fatal("round outlived recheck")
			}
		}
	}
}

func TestAppliedRoundShape(t *testing.T) {
	for _, p := range []restoreRound{{0, 0}, {1, 1}, {0, 1}, {1, 0}, {5, 7}, {7, 5}, {7, 0}, {5, 0}, {7, 9}, {9, 7}} {
		for _, q := range []restoreRound{{0, 0}, {1, 1}, {0, 1}, {1, 0}, {5, 7}, {7, 5}, {7, 0}, {5, 0}, {7, 9}, {9, 7}} {
			for _, phase := range []uint32{0, 1, 2, 3} {
				var a, b pointWire
				if phase&1 != 0 {
					a.Flags = peerRechecking
				}
				if phase&2 != 0 {
					b.Flags = peerRechecking
				}
				a.Round, b.Round = p, q
				allow := p.matches(b, phase&1 != 0)
				if allow != q.matches(a, phase&2 != 0) {
					t.Fatal("directional proof", p, q, phase)
				}
				if allow && (p.Local == 0 || q.Local == 0 || p.Local == q.Local ||
					p.Partner != q.Local && (p.Partner != 0 || phase&1 == 0) ||
					q.Partner != p.Local && (q.Partner != 0 || phase&2 == 0)) {
					t.Fatal("incompatible proofs", p, q, phase)
				}
			}
		}
	}
}

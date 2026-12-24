package campaign

import (
	"errors"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func trialCheck(t *testing.T) offlineCheck {
	t.Helper()
	a, e := newCheck(true)
	if e != nil {
		t.Fatal(e)
	}
	b, e := newCheck(false)
	if e != nil {
		t.Fatal(e)
	}
	a.Other = b.salt()
	return a
}

// An old list-backed point is different from the newest file. A premature
// one-sided promotion must never evict the last actual pair from the ring.
func TestRetentionNeedsTwoMissionLists(t *testing.T) {
	d := sampleDuo(t)
	d.side[0].q.Flags |= storyList
	first := d.common(t, 1)
	if d.side[0].ctrl.db.Listed != nil || d.side[1].ctrl.db.Listed != nil {
		t.Fatal("unilateral list pin")
	}
	d.side[0].q.Flags &^= storyList
	d.side[1].q.Flags |= storyList
	d.steps(t, 8)
	for i := range d.side {
		x := &d.side[i]
		if x.r.UI.Listed != 1 || x.ctrl.db.Listed == nil || *x.ctrl.db.Listed != first {
			t.Fatal("no paired list pin")
		}
		x.q.Flags &^= storyList
	}
	var newest pointID
	for n := 2; n < 11; n++ {
		for i := range d.side {
			d.move(t, i, n)
		}
		newest = d.common(t, min(n, recoverDepth))
		for _, x := range d.side {
			if !x.r.Wire.has(first) || *x.ctrl.db.Shared != newest || *x.ctrl.db.Listed != first || x.r.UI.Listed != uint32(min(n, recoverDepth)) {
				t.Fatal("lost previous mission-list witness")
			}
		}
	}
	s := d.side[0].ctrl.store
	for n := 11; n < 24; n++ {
		savePilot(t, s, 0, n)
		st, e := s.files()
		if e != nil {
			t.Fatal(e)
		}
		pending, e := s.prepare(trialCheck(t), testProgress(n), st, d.now)
		if e != nil {
			t.Fatal(e)
		}
		if e = s.promote(pending, st); e != nil {
			t.Fatal(e)
		}
		db, e := s.read()
		if e != nil || len(db.Points) != recoverDepth {
			t.Fatal("history", e)
		}
		for _, id := range []pointID{first, newest} {
			if p, ok := db.find(id); !ok || s.confirmed(p) != nil {
				t.Fatal("one-sided history evicted a fallback")
			}
		}
	}
	newRoom(d)
	for i := range d.side {
		x := &d.side[i]
		x.q.Book = progress{}
		x.q.Flags = x.q.Flags&leading | atRest
	}
	d.steps(t, 15)
	for _, x := range d.side {
		if x.r.UI.Count != 2 || x.r.UI.Rows[0].ID != newest || x.r.UI.Rows[1].ID != first || x.r.UI.Listed != 2 {
			t.Fatal("bad common history")
		}
	}
}

func TestPointRejectedWritesAreNotIndexed(t *testing.T) {
	d := sampleDuo(t)
	d.common(t, 1)
	s := d.side[0].ctrl.store
	// An in-memory clear isn't eligible while a previous primary remains.
	for i := 0; i < 12; i++ {
		makeFile(t, filepath.Join(s.account, save+".bak"), string(append([]byte("000000000000"), byte('a'+i))))
		st, e := s.files()
		if e != nil {
			t.Fatal(e)
		}
		if _, e = s.prepare(trialCheck(t), testProgress(2), st, d.now); !errors.Is(e, errBusy) {
			t.Fatal("relabel", e)
		}
	}
	entries, e := os.ReadDir(s.home)
	if e != nil || len(entries) != 3 { // one object plus both indexes
		t.Fatal("rejected pair left objects", len(entries), e)
	}
	savePilot(t, s, 0, 2)
	st, e := s.files()
	if e != nil {
		t.Fatal(e)
	}
	candidate, e := s.prepare(trialCheck(t), testProgress(2), st, d.now)
	if e != nil {
		t.Fatal(e)
	}
	// Replace the data in-place and restore mtime: metadata equality alone
	// cannot authorize publication after the friend's slow acknowledgment.
	file := filepath.Join(s.account, save)
	makeFile(t, file, "other-data-02")
	if e = os.Chtimes(file, time.Now(), st[0].ModTime()); e != nil {
		t.Fatal(e)
	}
	if !errors.Is(s.promote(candidate, st), errBusy) {
		t.Fatal("late write promoted")
	}
	db, e := s.read()
	if e != nil || len(db.Points) != 1 {
		t.Fatal("lost prior good point", e)
	}
}

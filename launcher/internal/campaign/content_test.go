package campaign

import (
	"bytes"
	"encoding/hex"
	"errors"
	"os"
	"path/filepath"
	"reflect"
	"strings"
	"testing"
	"time"
)

func TestContentLegacyVocabulary(t *testing.T) {
	const old = "0495eea0e14e12d54db8b42975eef8f4f651872d33254256f5ada80e910218ad"
	if LegacyGameplayID != old || storedContent(1, "") != old ||
		storedContent(1, GameplayID) != "" || storedContent(2, "") != "" ||
		storedContent(3, GameplayID) != "" || storedContent(2, strings.Repeat("0", 64)) != "" ||
		storedContent(2, strings.ToUpper(old)) != "" || storedContent(2, RegistryID) != RegistryID {
		t.Fatal("v1 must never follow the currently loaded profile")
	}
	book := progress{Cleared: 15, Locked: 128, Available: 256, Chapter: 4, Cycle: 1}
	h, w := pointID{1}, pointID{2}
	expected := pointKeyFor(old, h, w, book)
	if hex.EncodeToString(expected[:]) != "a196dd31d6d7cdf972ee9f10b0b3c4fd" {
		t.Fatal("reassigned an existing restore receipt")
	}
	if pointKeyFor(stamp([]byte("changed")), h, w, book) == expected {
		t.Fatal("different gameplay, same receipt")
	}
	if GameplayID == old && pointKey(h, w, book) != expected {
		t.Fatal("retail key changed")
	}
	edge := progress{Cycle: 1, Cleared: progressMask}
	if !edge.valid() {
		t.Fatal("top supported slot")
	}
	edge.Cleared = uint64(1) << progressBits
	if edge.valid() {
		t.Fatal("out-of-profile bit")
	}
	for i := 0; i < progressBits; i++ {
		edge.Cleared = uint64(1) << i
		if edge.valid() != (edge.Cleared&progressMask != 0) {
			t.Fatal("unexpected active or retired slot", i)
		}
	}
}

func TestContentCardUpgradeAndIsolation(t *testing.T) {
	b, q, v := libraryFixture(t)
	libraryCall(t, b, q, lcCreate, 10)
	sc := simulateSave(t, b, q, 11)
	libraryCall(t, b, q, lcBound, 11)
	libraryCall(t, b, q, lcEntered, 12)
	l, e := readLibrary(v)
	if e != nil || l.last() != q.ID || l.cards[0].Profile != GameplayID {
		t.Fatal("new campaign has no binding", e)
	}
	c := l.cards[0]
	main := filepath.Join(sc.campaignHome(), campaignIndex)
	copyName := filepath.Join(sc.campaignHome(), campaignCopy)
	write := func(path string, c campaignRecord) {
		t.Helper()
		if err := writeData(path, c); err != nil {
			t.Fatal(err)
		}
	}
	current := c
	c.Version, c.Profile = 1, ""
	if GameplayID != LegacyGameplayID {
		if c.compatible() {
			t.Fatal("silent reassignment of v1 under nonretail")
		}
		if _, e = v.scope(c); !errors.Is(e, errContent) {
			t.Fatal("foreign v1 scope", e)
		}
		write(main, c)
		write(copyName, c)
		if e = os.WriteFile(filepath.Join(v.account, save), bytes.Repeat([]byte{42}, int(v.size)), 0600); e != nil {
			t.Fatal(e)
		}
		l, e = readLibrary(v)
		if e != nil || l.legacy || !l.last().empty() || l.damaged {
			t.Fatal("adoption or continue under nonretail")
		}
		return
	}
	c.Book = progress{Cleared: (1 << 29) - 1, Cycle: 1, Available: 1 << 36}
	write(main, c)
	write(copyName, c)
	before, e := os.ReadFile(main)
	if e != nil {
		t.Fatal(e)
	}
	l, e = readLibrary(v)
	after, _ := os.ReadFile(main)
	if e != nil || !bytes.Equal(before, after) || len(l.cards) != 1 || l.damaged || !l.cards[0].sameRun(current) {
		t.Fatal("read-only listing changed v1 data", e)
	}
	legacy, e := v.scope(c)
	if e != nil || legacy.owner != sc.owner || sc.owner != stamp([]byte("tandem-run-v1:"+c.Owner+":"+hex.EncodeToString(c.ID[:]))) {
		t.Fatal("lost original recovery owner", e)
	}
	if e = legacy.writeCard(); e != nil {
		t.Fatal(e)
	}
	write(copyName, c) // interrupted after publishing the primary
	l, e = readLibrary(v)
	if e != nil || l.damaged || len(l.cards) != 1 || l.cards[0].Version != 2 ||
		l.cards[0].Profile != GameplayID || l.cards[0].Book != c.Book || l.last() != c.ID {
		t.Fatal("v1 spare / v2 primary disagreed", e)
	}
	foreign := current
	foreign.Profile = stamp([]byte("custom regulation"))
	if foreign.sameRun(current) || foreign.recoveryOwner() == current.recoveryOwner() {
		t.Fatal("aliased campaign")
	}
	unsupported := current
	unsupported.Version += 1
	write(main, unsupported)
	if l, e = readLibrary(v); e != nil || !l.damaged || !l.last().empty() {
		t.Fatal("future format downgraded through a legacy copy", e)
	}
	write(main, foreign)
	if e = legacy.writeCard(); !errors.Is(e, errContent) {
		t.Fatal("cached slot overwrote a conflicting binding", e)
	}
	l, e = readLibrary(v)
	if e != nil || !l.damaged || len(l.cards) != 0 || l.legacy {
		t.Fatal("conflicting copies admitted", e)
	}
	write(copyName, foreign)
	l, e = readLibrary(v)
	if e != nil || l.damaged || !l.last().empty() || len(l.cards) != 1 {
		t.Fatal("foreign is not damaged", e)
	}
	if _, e = v.scope(foreign); !errors.Is(e, errContent) {
		t.Fatal("opened incompatible card")
	}
	for _, op := range []uint32{lcSelect, lcPrior, lcLink, lcCreate, lcBound, lcAdvance, lcEntered} {
		ask := q
		ask.Op, ask.Book = op, c.Book
		var reply libraryResponse
		if err := b.libraryAction(ask, &reply, time.Now()); !errors.Is(err, errContent) {
			t.Fatalf("operation %d on foreign data: %v", op, err)
		}
	}
	n := 0
	if err := eachCampaign(b.root, true, func(item vault) error {
		if item.run != nil {
			n++
		}
		return nil
	}); err != nil || n > 0 {
		t.Fatal("cold restore reached an incompatible campaign", err)
	}
	other := freshRequest(b, q.Owner, q.Partner, "DUSK")
	libraryCall(t, b, other, lcCreate, 20)
	simulateSave(t, b, other, 3)
	libraryCall(t, b, other, lcBound, 21)
	libraryCall(t, b, other, lcEntered, 22)
	foreign.Entered = 440
	foreign.Book = progress{Cycle: 1, Cleared: 1 << 62}
	write(main, foreign)
	write(copyName, foreign)
	l, e = readLibrary(v)
	if e != nil || l.damaged || len(l.cards) != 2 {
		t.Fatal("foreign progress lost", e)
	}
	var r libraryResponse
	r.present(l, 0)
	if r.Last != other.ID || r.Selected.ID != other.ID || r.Cards[0].Flags&lcForeign == 0 ||
		r.Cards[0].Flags&(lcNoFile|lcCurrent) != 0 || r.Cards[0].Cycle != 0 || r.Cards[0].Clears != 0 {
		t.Fatal("incorrect continue card or projected foreign journal", r)
	}
}

func TestContentHistoryUpgradeAndSpare(t *testing.T) {
	d := sampleDuo(t)
	d.common(t, 1)
	for i := 2; i <= 5; i++ {
		d.move(t, 0, i)
		d.move(t, 1, i)
		d.common(t, i)
	}
	s := d.side[0].ctrl.store
	primary, spare := filepath.Join(s.home, recoverHistory), filepath.Join(s.home, recoverSpare)
	newLog, e := s.read()
	if e != nil || len(newLog.Points) != recoverDepth || newLog.Profile != GameplayID {
		t.Fatal(e)
	}
	old := newLog
	old.Schema, old.Profile = 1, ""
	for _, file := range []string{primary, spare} {
		if err := writeData(file, old); err != nil {
			t.Fatal(err)
		}
	}
	was, _ := os.ReadFile(primary)
	back, e := s.read()
	now, _ := os.ReadFile(primary)
	if e != nil || !bytes.Equal(was, now) || !reflect.DeepEqual(old, back) {
		t.Fatal("v1 listing rewrote a point", e)
	}
	if e = s.update(back, back); e != nil {
		t.Fatal(e)
	}
	for _, copy := range []bool{false, true} {
		got, e := s.readIndex(copy)
		if e != nil || !reflect.DeepEqual(got, newLog) {
			t.Fatal("point changed on upgrade", e)
		}
		for _, pt := range got.Points {
			if e = s.verify(pt.Files); e != nil {
				t.Fatal("lost point", e)
			}
		}
	}
	diff := newLog
	diff.Profile = stamp([]byte("different profile"))
	if err := writeData(primary, diff); err != nil {
		t.Fatal(err)
	}
	if _, spareUsed, e := s.coldIndex(); !errors.Is(e, errContent) || spareUsed {
		t.Fatal("cross-content fallback", e)
	}
	if e = s.update(newLog, newLog); !errors.Is(e, errContent) {
		t.Fatal("cached point overwrote another profile", e)
	}
	if e = s.update(diff, newLog); !errors.Is(e, errContent) {
		t.Fatal("retagged a foreign primary", e)
	}
	if e = s.update(newLog, diff); !errors.Is(e, errContent) {
		t.Fatal("foreign repair", e)
	}
	if err := writeData(spare, diff); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(primary, []byte("broken index"), 0600); err != nil {
		t.Fatal(err)
	}
	if _, _, e := s.coldIndex(); !errors.Is(e, errContent) {
		t.Fatal("foreign spare used", e)
	}
}

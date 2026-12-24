package campaign

import (
	"bytes"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"testing"
	"time"
)

func libraryCall(t *testing.T, b *saveWorker, q libraryRequest, op uint32, at int64) libraryResponse {
	t.Helper()
	q.Op = op
	var r libraryResponse
	if e := b.libraryAction(q, &r, time.UnixMilli(at)); e != nil {
		t.Fatalf("op %d: %v", op, e)
	}
	return r
}

func freshRequest(b *saveWorker, owner, partner [32]byte, name string) libraryRequest {
	q := libraryRequest{Session: b.key, Magic: libraryMagic, Serial: 1, Owner: owner, Partner: partner, Mate: sha256.Sum256([]byte("other")), ID: randomID()}
	copy(q.Name[:], name)
	copy(q.Wing[:], "Wingmate")
	return q
}

func simulateSave(t *testing.T, b *saveWorker, q libraryRequest, payload byte) vault {
	t.Helper()
	v, e := b.pilot(q.Owner)
	if e != nil {
		t.Fatal(e)
	}
	l, e := readLibrary(v)
	if e != nil {
		t.Fatal(e)
	}
	c, ok := l.byID(q.ID)
	if !ok {
		t.Fatal("missing row")
	}
	sc, e := v.scope(c)
	if e != nil {
		t.Fatal(e)
	}
	if e = os.WriteFile(filepath.Join(sc.account, sc.filenames()[0]), bytes.Repeat([]byte{payload}, int(sc.size)), 0600); e != nil {
		t.Fatal(e)
	}
	return sc
}

func mailboxCampaign(t *testing.T, b *saveWorker, owner, partner [32]byte) pointID {
	t.Helper()
	b.profileSize = 16
	q := freshRequest(b, owner, partner, "TWILIGHT")
	libraryCall(t, b, q, lcCreate, 50)
	simulateSave(t, b, q, 1)
	libraryCall(t, b, q, lcBound, 56)
	return q.ID
}

func libraryFixture(t *testing.T) (*saveWorker, libraryRequest, vault) {
	t.Helper()
	b := &saveWorker{root: t.TempDir(), support: t.TempDir(), key: randomID(), profileSize: 16}
	id := "70000000000000001"
	if e := os.MkdirAll(filepath.Join(b.root, id), 0700); e != nil {
		t.Fatal(e)
	}
	owner := sha256.Sum256(append(b.key[:16:16], id...))
	q := freshRequest(b, owner, sha256.Sum256([]byte("pair")), "DUSK")
	v, e := b.pilot(q.Owner)
	if e != nil {
		t.Fatal(e)
	}
	return b, q, v
}

func TestReservationRetryAndRelease(t *testing.T) {
	worker, request, root := libraryFixture(t)
	first := libraryCall(t, worker, request, lcCreate, 10).Selected
	retry := libraryCall(t, worker, request, lcCreate, 11).Selected
	if first.ID != request.ID || first.Slot == 0 || retry != first {
		t.Fatal("retry changed the reserved campaign")
	}
	simulateSave(t, worker, request, 1)
	libraryCall(t, worker, request, lcBound, 12)
	libraryCall(t, worker, request, lcEntered, 13)

	refuse := func(q libraryRequest, op uint32, want error) {
		t.Helper()
		q.Op = op
		err := worker.libraryAction(q, &libraryResponse{}, time.UnixMilli(14))
		if !errors.Is(err, want) {
			t.Fatalf("operation %d: got %v, want %v", op, err, want)
		}
	}
	// Neither a delayed click on a different campaign nor a valid request
	// during a pending restore may release the current pilot's slot.
	other := request
	other.ID = randomID()
	refuse(other, lcRelease, errRoster)
	permit := &restorePermit{}
	worker.controller.permit = permit
	refuse(request, lcRelease, errBusy)
	refuse(request, lcSelect, errBusy)
	refuse(other, lcCreate, errBusy)
	if worker.library.bound != request.ID || worker.controller.permit != permit {
		t.Fatal("denied action disturbed a pending restore")
	}
	worker.controller.permit = nil
	libraryCall(t, worker, request, lcRelease, 15)
	if !worker.library.selected.empty() || !worker.library.bound.empty() {
		t.Fatal("released slot is still selected")
	}
	request.Book = progress{Cleared: 1, Cycle: 1}
	refuse(request, lcAdvance, errSlot)
	library, err := readLibrary(root)
	if err != nil || len(library.cards) != 1 || library.last() != request.ID || library.cards[0].Book != (progress{}) {
		t.Fatal("late progress changed the released campaign", err)
	}
}

func TestLibraryIsolationAndLastPlayed(t *testing.T) {
	b, q, v := libraryFixture(t)
	for _, test := range []struct {
		obj  any
		size int
	}{{q, libraryRequestBytes}, {libraryResponse{}, libraryResponseBytes}, {libraryCard{}, 152}} {
		if binary.Size(test.obj) != test.size {
			t.Fatal("ABI", binary.Size(test.obj), test.size)
		}
	}
	list := q
	list.ID = pointID{}
	if r := libraryCall(t, b, list, lcList, 1); r.Total != 0 || !r.Last.empty() {
		t.Fatal("fictional run")
	}
	for _, name := range []string{"AC60000.sl2", save, TitleSave, "AC60000.tc0001.bak"} {
		if e := os.WriteFile(filepath.Join(v.account, name), bytes.Repeat([]byte{9}, 16), 0600); e != nil {
			t.Fatal(e)
		}
	}
	a := libraryCall(t, b, q, lcCreate, 10)
	if a.Selected.Slot != 2 || a.Selected.Flags != lcNewFile|lcUnfinished {
		t.Fatal(a.Selected)
	}
	one := simulateSave(t, b, q, 1)
	libraryCall(t, b, q, lcBound, 15)
	libraryCall(t, b, q, lcEntered, 20)
	book := progress{Cleared: 3, Available: 4, Cycle: 1}
	q.Book = book
	libraryCall(t, b, q, lcAdvance, 30)
	// Same pilots, same name, identical book and same platform. Not
	// even a distinct title can be relied on to identify this run.
	other := q
	other.ID = randomID()
	libraryCall(t, b, other, lcCreate, 40)
	two := simulateSave(t, b, other, 2)
	libraryCall(t, b, other, lcBound, 41)
	if r := libraryCall(t, b, list, lcList, 43); r.Last != q.ID || r.Selected.Clears != 2 {
		t.Fatal("selection changed Continue")
	}
	libraryCall(t, b, other, lcEntered, 19) // clock went backwards
	if r := libraryCall(t, b, list, lcList, 51); r.Last != other.ID || r.Total != 2 ||
		r.Selected.Flags&lcRepeated == 0 || r.Cards[1].Flags&lcRepeated == 0 {
		t.Fatal("last entered")
	}
	if one.owner == two.owner || one.filenames() == two.filenames() || one.home == two.home {
		t.Fatal("mixed profiles")
	}
	if e := b.backupVisitedCampaigns(); e != nil {
		t.Fatal(e)
	}
	for _, v := range []vault{one, two} {
		if !exists(filepath.Join(v.home, "Duo", "backups.json")) {
			t.Fatal("missing scope")
		}
	}
	// A stale local point cannot select the old run just because
	// the Steam friend is the same.
	pq := pointRequest{Owner: q.Owner, Partner: q.Partner, Campaign: q.ID}
	if _, e := b.account(pq); !errors.Is(e, errRoster) {
		t.Fatal("stale", e)
	}
	b.controller.loaded = true
	if reply := b.transact(pq, time.Now()); reply.Code != pointsUnavailable || !b.controller.loaded {
		t.Fatal("receipt for another campaign reset the selected controller")
	}
	pq.Campaign = other.ID
	if p, e := b.account(pq); e != nil || p.owner != two.owner {
		t.Fatal("selected", e)
	}
	forgery := q
	forgery.Mate[0] ^= 1
	forgery.Op = lcCreate
	var out libraryResponse
	if e := b.libraryAction(forgery, &out, time.Now()); !errors.Is(e, errRoster) {
		t.Fatal(e)
	}
	if r := libraryCall(t, b, q, lcSelect, 80); r.Selected.Flags&lcNewFile != 0 {
		t.Fatal("resume became new")
	}
	q.Op = lcBound
	if e := b.libraryAction(q, &out, time.Now()); !errors.Is(e, errSlot) {
		t.Fatal("empty slot accepted", e)
	}
	q.Page = 1
	libraryCall(t, b, q, lcBound, 81)
	if e := os.Remove(filepath.Join(one.account, one.filenames()[0])); e != nil {
		t.Fatal(e)
	}
	q.Op = lcSelect
	q.Page = 0
	if e := b.libraryAction(q, &out, time.Now()); !errors.Is(e, errSlot) {
		t.Fatal("missing save recreated", e)
	}
	for _, name := range []string{"AC60000.sl2", save, TitleSave, "AC60000.tc0001.bak"} {
		if data, e := os.ReadFile(filepath.Join(v.account, name)); e != nil || !bytes.Equal(data, bytes.Repeat([]byte{9}, 16)) {
			t.Fatal("touched", name, e)
		}
	}
}

func TestLibraryLinkAndPaging(t *testing.T) {
	b, q, v := libraryFixture(t)
	data := bytes.Repeat([]byte{7}, 16)
	if e := os.WriteFile(filepath.Join(v.account, save), data, 0600); e != nil {
		t.Fatal(e)
	}
	libraryCall(t, b, q, lcPrior, 1)
	a := libraryCall(t, b, q, lcLink, 2)
	if a.Selected.Flags&(lcStarted|lcLegacy) != (lcStarted | lcLegacy) {
		t.Fatal("migration")
	}
	if e := os.WriteFile(filepath.Join(v.account, save), bytes.Repeat([]byte{8}, 16), 0600); e != nil {
		t.Fatal(e)
	}
	if got, e := os.ReadFile(filepath.Join(v.account, "AC60000.tc0001")); e != nil || !bytes.Equal(got, data) {
		t.Fatal("live alias", e)
	}
	q.ID = randomID()
	q.Op = lcLink
	var result libraryResponse
	if e := b.libraryAction(q, &result, time.Now()); !errors.Is(e, errPrior) {
		t.Fatal("duplicate link", e)
	}
	for i := 0; i < 6; i++ {
		q.ID = randomID()
		libraryCall(t, b, q, lcCreate, int64(3+i))
	}
	q.ID = pointID{}
	q.Page = 1
	if r := libraryCall(t, b, q, lcList, 22); r.Count != 2 || r.Total != 7 || r.Flags&lcLegacy != 0 || r.Cards[1].ID != a.Selected.ID {
		t.Fatal("partial page")
	}
}

func TestLibraryImportsOnlyThePairedHistoryAndRestoresOneSlot(t *testing.T) {
	d := sampleDuo(t)
	first := d.common(t, 1)
	newest := first
	for n := 2; n <= 5; n++ {
		d.move(t, 0, n)
		d.move(t, 1, n)
		newest = d.common(t, n)
	}
	sharedID := randomID()
	for side := range d.side {
		v := d.side[side].base
		id := filepath.Base(v.account)
		b := &saveWorker{root: filepath.Dir(v.account), support: t.TempDir(), profileSize: v.size, key: randomID()}
		owner := sha256.Sum256(append(b.key[:16:16], id...))
		var partner [32]byte
		if _, e := hex.Decode(partner[:], []byte(d.side[side].ctrl.store.partner)); e != nil {
			t.Fatal(e)
		}
		q := freshRequest(b, owner, partner, "DUSK")
		q.ID = sharedID
		if _, e := hex.Decode(q.Mate[:], []byte(d.side[1-side].base.owner)); e != nil {
			t.Fatal(e)
		}
		other := q
		other.Partner[0] ^= 1
		other.Op = lcPrior
		var r libraryResponse
		if e := b.libraryAction(other, &r, time.Now()); !errors.Is(e, errRoster) {
			t.Fatal("other friend admitted", e)
		}
		history := libraryCall(t, b, q, lcPrior, 11).History
		if history[0] != newest || history[4] != first {
			t.Fatal("incorrect old history")
		}
		q.Proof = newest
		link := libraryCall(t, b, q, lcLink, 12)
		if link.Selected.Flags&lcUnfinished == 0 {
			t.Fatal("not yet bilateral")
		}
		if retry := libraryCall(t, b, q, lcLink, 13); retry.Selected.Slot != link.Selected.Slot {
			t.Fatal("lost pending link")
		}
		q.Page = 1
		q.Proof = pointID{}
		libraryCall(t, b, q, lcBound, 14)
		q.Page = 0
		libraryCall(t, b, q, lcEntered, 15)
		chosen, e := b.account(pointRequest{Owner: owner, Partner: partner, Campaign: sharedID})
		if e != nil {
			t.Fatal(e)
		}
		db, e := chosen.read()
		if e != nil || len(db.Points) != 5 || db.Points[4].ID != first {
			t.Fatalf("wrong history %v %d", e, len(db.Points))
		}
		b2, e := readLibrary(v)
		if e != nil || b2.legacy || b2.last() != sharedID {
			t.Fatal("wrong active run")
		}
		members := []string{v.owner, d.side[1-side].base.owner}
		sort.Strings(members)
		if b2.cards[0].Members[0] != members[0] || b2.cards[0].Members[1] != members[1] {
			t.Fatal("roster is role dependent")
		}
		other = q
		other.Proof = pointID{}
		other.ID = randomID()
		libraryCall(t, b, other, lcCreate, 20)
		sc := simulateSave(t, b, other, 55)
		libraryCall(t, b, other, lcBound, 21)
		libraryCall(t, b, other, lcEntered, 22)
		blank, e := b.account(pointRequest{Owner: owner, Partner: partner, Campaign: other.ID})
		if e != nil {
			t.Fatal(e)
		}
		if items, e := blank.read(); e != nil || len(items.Points) != 0 || blank.confirmed(db.Points[4]) == nil {
			t.Fatal("inherited old points")
		}
		// A cold repair follows the selected point's campaign even
		// when Continue was moved to a second run by the same pilots.
		if e = (restorePermit{store: chosen, until: time.Now().Add(time.Minute), point: db.Points[4]}).applyToFixture(); e != nil {
			t.Fatal(e)
		}
		shelf, e := readLibrary(v)
		restored, exists := shelf.byID(sharedID)
		if e != nil || !exists || restored.Book != db.Points[4].Book || restored.Entered != 15 || shelf.last() != other.ID {
			t.Fatal("restore left the old progress on the card or moved Continue", e)
		}
		if !bytes.Equal([]byte(saveText(t, blank, sc.filenames()[0])), bytes.Repeat([]byte{55}, 13)) {
			t.Fatal("replaced other run")
		}
		if saveText(t, chosen, chosen.filenames()[0]) != fmt.Sprintf("pilot-%d/m-001", side) ||
			saveText(t, chosen, save) != fmt.Sprintf("pilot-%d/m-005", side) ||
			saveText(t, chosen, "AC60000.sl2") != "retail untouched" {
			t.Fatal("wrong restore destination")
		}
		original, e := d.side[side].ctrl.store.read()
		if e != nil || len(original.Points) != 5 || original.Recheck != nil {
			t.Fatal("legacy was modified", e)
		}
	}
}

func (p restorePermit) applyToFixture() error {
	done, e := p.apply(func() bool { return false }, func(string) bool { return true })
	if e != nil {
		return e
	}
	if !done {
		return errRecovery
	}
	return nil
}

func TestGarageResume(t *testing.T) {
	b, q, _ := libraryFixture(t)
	libraryCall(t, b, q, lcCreate, 10)
	simulateSave(t, b, q, 1)
	libraryCall(t, b, q, lcBound, 11)
	q.Book = progress{Available: 3, Cycle: 2}
	libraryCall(t, b, q, lcEntered, 12)
	q.Book = progress{}
	selectSlot := func(ready bool) {
		t.Helper()
		r := libraryCall(t, b, q, lcSelect, 13)
		if (r.Selected.Flags&lcGarageReady != 0) != ready {
			t.Fatalf("expected garage %v; got flags %#x", ready, r.Selected.Flags)
		}
		bind := q
		bind.Page = 1
		libraryCall(t, b, bind, lcBound, 14)
	}
	selectSlot(false) // Unknown destination, no earlier common progress.
	change := q
	change.Page = placeGarage
	r := libraryCall(t, b, change, lcAdvance, 15)
	if r.Selected.Cycle != 2 || r.Selected.Clears != 0 {
		t.Fatal("a garage observation changed the campaign journal")
	}
	selectSlot(true) // No clears in this cycle, but a confirmed garage.
	change.Page = placeStory
	libraryCall(t, b, change, lcAdvance, 16)
	selectSlot(false) // Interrupted mission: resume as a pair.
	change.Page = placeGarage
	change.Book = progress{Available: 1, Cycle: 1}
	libraryCall(t, b, change, lcAdvance, 17)
	selectSlot(false) // Never infer that the opening mission is skippable.
	change.Op, change.Page = lcAdvance, 99
	if change.valid(b.key) {
		t.Fatal("unrecognized destination accepted")
	}
}

func TestExistingGarageResume(t *testing.T) {
	b, q, v := libraryFixture(t)
	libraryCall(t, b, q, lcCreate, 10)
	simulateSave(t, b, q, 1)
	libraryCall(t, b, q, lcBound, 11)
	q.Book = progress{Available: 3, Cycle: 2}
	libraryCall(t, b, q, lcEntered, 12)
	l, err := readLibrary(v)
	if err != nil {
		t.Fatal(err)
	}
	c, ok := l.byID(q.ID)
	if !ok {
		t.Fatal("missing campaign")
	}
	slot, err := v.scope(c)
	if err != nil {
		t.Fatal(err)
	}
	s, err := pairedStore(slot, c.Partner)
	if err != nil {
		t.Fatal(err)
	}
	db, err := s.read()
	if err != nil {
		t.Fatal(err)
	}
	proof, err := newCheck(true)
	if err != nil {
		t.Fatal(err)
	}
	other, err := newCheck(false)
	if err != nil {
		t.Fatal(err)
	}
	proof.Other = other.salt()
	p := recoveryPoint{ID: proof.receipt(q.Book), Created: 1, Check: proof, Book: q.Book,
		Files: pairDigest{Main: stamp([]byte("before buying parts"))}}
	db.Points, db.Shared = []recoveryPoint{p}, &p.ID
	check := func(want bool) {
		t.Helper()
		if err := writeData(filepath.Join(s.home, recoverHistory), db); err != nil {
			t.Fatal(err)
		}
		got := libraryCall(t, b, q, lcSelect, 13).Selected.Flags&lcGarageReady != 0
		if got != want {
			t.Fatalf("got garage %v, wanted %v", got, want)
		}
	}
	check(true)
	db.Departure = &garagePrimary{Main: p.Files.Main, Book: p.Book}
	check(false)
	db.Departure, db.Recheck = nil, &p.ID
	check(false)
	db.Recheck, db.Shared = nil, nil
	check(false)
}

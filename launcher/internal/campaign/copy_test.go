package campaign

import (
	"bytes"
	"errors"
	"os"
	"path/filepath"
	"testing"
	"time"

	"tandem/launcher/internal/mods"
)

func sharedOriginal(t *testing.T, payload byte) (*saveWorker, libraryRequest, vault) {
	t.Helper()
	b, q, _ := libraryFixture(t)
	b.play.Installed = 7
	libraryCall(t, b, q, lcCreate, 1)
	original := simulateSave(t, b, q, payload)
	libraryCall(t, b, q, lcBound, 2)
	q.Book = progress{Cycle: 2, Available: 3}
	q.Page = placeGarage
	libraryCall(t, b, q, lcEntered, 3)
	q.Book, q.Page = progress{}, 0
	libraryCall(t, b, q, lcRelease, 4)
	copy := freshRequest(b, q.Owner, q.Partner, "FIRE")
	copy.Proof = q.ID
	return b, copy, original
}

func TestArmouryCopy(t *testing.T) { testOriginalCopy(t, mods.Armoury) }
func TestInfernoCopy(t *testing.T) { testOriginalCopy(t, mods.Inferno) }

func testOriginalCopy(t *testing.T, target uint32) {
	t.Helper()
	b, q, original := sharedOriginal(t, 47)
	catalog := libraryRequest{Magic: q.Magic, Session: b.key, Serial: 1, Owner: q.Owner}
	source := libraryCall(t, b, catalog, lcSources, 5)
	if source.Count != 1 || source.Cards[0].ID != q.Proof || source.Cards[0].Flags&lcCanCopy == 0 {
		t.Fatal("the shared source was not selectable")
	}
	// A profile change returns to the proposal, not to a reserved slot.
	change := catalog
	change.Page, change.ID, change.Mission, change.Name = target, q.Proof, resumeNew, q.Name
	r := libraryCall(t, b, change, lcSwitch, 6)
	if r.Flags&lcSwitching == 0 || r.Total != 1 {
		t.Fatal("switch created a slot")
	}
	b.play.next, b.restart = b.restart, transition{}
	next, err := b.play.Next(7)
	if err != nil {
		t.Fatal(err)
	}
	b.play = next
	r = libraryCall(t, b, catalog, lcList, 7)
	if r.Resume.ID != q.Proof || r.Start.ID != q.Proof || r.Resume.Name != q.Name || r.Resume.Target != target || b.play.Active != target {
		t.Fatal("lost copy choice during restart")
	}
	preview := libraryCall(t, b, q, lcPrior, 8)
	if preview.Selected.ID != q.Proof || preview.History[0].empty() || !b.library.selected.empty() {
		t.Fatal("bad read-only preview")
	}
	first := libraryCall(t, b, q, lcCreate, 9).Selected
	if first.ID != q.ID || first.Origin != q.Proof || first.Slot == source.Cards[0].Slot || first.Cycle != 2 || first.Flags&(lcNewFile|lcStarted|lcCanCopy) != lcStarted {
		t.Fatalf("copy lost its slot or its progress: %+v", first)
	}
	if again := libraryCall(t, b, q, lcCreate, 10).Selected; again != first {
		t.Fatal("retry allocated another copy")
	}
	sourceFile := filepath.Join(original.account, original.filenames()[0])
	root, err := b.pilot(q.Owner)
	if err != nil {
		t.Fatal(err)
	}
	l, err := readLibrary(root)
	if err != nil {
		t.Fatal(err)
	}
	record, ok := l.byID(q.ID)
	if !ok || record.gameplay() != target || record.Book != (progress{Cycle: 2, Available: 3}) || record.Place != placeGarage {
		t.Fatal("wrong journal")
	}
	dest, err := root.scope(record)
	if err != nil {
		t.Fatal(err)
	}
	read := func(name string) []byte {
		t.Helper()
		d, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		return d
	}
	dstFile := filepath.Join(dest.account, dest.filenames()[0])
	if !bytes.Equal(read(sourceFile), read(dstFile)) || dest.home == original.home || exists(filepath.Join(dest.home, "Duo", "Recovery")) {
		t.Fatal("save bytes, slot or recovery history were not isolated")
	}
	q.Proof = pointID{}
	q.Page = 1
	libraryCall(t, b, q, lcBound, 11)
	libraryCall(t, b, q, lcEntered, 12)
	q.Page = 0
	simulateSave(t, b, q, 81)
	libraryCall(t, b, q, lcRelease, 13)
	if read(sourceFile)[0] != 47 || read(dstFile)[0] != 81 {
		t.Fatal("playing the copy changed the source")
	}
	if r = libraryCall(t, b, catalog, lcSources, 14); r.Count != 1 || r.Cards[0].ID != first.Origin {
		t.Fatal("offered a copy of a copy")
	}
	if FirstGameplay(b.support, 7).Active != target || FirstGameplay(b.support, 1).Active != mods.Original {
		t.Fatal("bad active profile after copy")
	}
}

func TestCopyRequiresSameOverhaul(t *testing.T) {
	b, q, _ := sharedOriginal(t, 16)
	b.play.Active = mods.Armoury
	armoury := libraryCall(t, b, q, lcPrior, 5).History[0]
	b.play.Active = mods.Inferno
	q.Op = lcCreate
	if err := b.libraryAction(q, &libraryResponse{}, time.UnixMilli(6)); !errors.Is(err, errOriginal) {
		t.Fatal("Armoury approval accepted after the destination changed", err)
	}
	if inferno := libraryCall(t, b, q, lcPrior, 7).History[0]; inferno == armoury {
		t.Fatal("copy receipts do not distinguish overhauls")
	}
	catalog := libraryRequest{Magic: q.Magic, Session: b.key, Serial: 1, Owner: q.Owner}
	if r := libraryCall(t, b, catalog, lcList, 8); r.Total != 1 || !b.library.selected.empty() {
		t.Fatal("a refused copy reserved a slot")
	}
}

func TestOverhaulsShareOnlyTheOriginalSource(t *testing.T) {
	b, q, _ := sharedOriginal(t, 16)
	b.play.Active = mods.Armoury
	libraryCall(t, b, q, lcPrior, 5)
	armoury := libraryCall(t, b, q, lcCreate, 6).Selected
	entered := q
	entered.Proof, entered.Page = pointID{}, 1 // The copied slot is occupied.
	libraryCall(t, b, entered, lcBound, 7)
	entered.Page = placeGarage
	libraryCall(t, b, entered, lcEntered, 8)
	entered.Page = 0
	libraryCall(t, b, entered, lcRelease, 9)

	b.play.Active = mods.Inferno
	q.ID = randomID()
	wrong := q
	wrong.Op, wrong.Proof = lcPrior, armoury.ID
	if err := b.libraryAction(wrong, &libraryResponse{}, time.UnixMilli(10)); !errors.Is(err, errOriginal) {
		t.Fatal("Armoury cannot be an Inferno source", err)
	}
	libraryCall(t, b, q, lcPrior, 11)
	inferno := libraryCall(t, b, q, lcCreate, 12).Selected
	if inferno.Slot == armoury.Slot || inferno.Origin != armoury.Origin {
		t.Fatal("the same Original should produce two independent campaigns")
	}
}

func TestCopyChecksRestoredOriginal(t *testing.T) {
	b, q, original := sharedOriginal(t, 17)
	b.play.Active = mods.Armoury
	store, err := pairedStore(original, original.run.Partner)
	if err != nil {
		t.Fatal(err)
	}
	db, err := store.read()
	if err != nil {
		t.Fatal(err)
	}
	write := func() {
		t.Helper()
		if err := writeData(filepath.Join(store.home, recoverHistory), db); err != nil {
			t.Fatal(err)
		}
	}
	book := progress{Cycle: 2, Available: 3}
	proof := trialCheck(t)
	point := recoveryPoint{ID: proof.receipt(book), Created: 1, Check: proof, Book: book,
		Files: pairDigest{Main: stamp(bytes.Repeat([]byte{17}, int(original.size)))}}
	// A backup in progress does not prevent a copy. A restore that still
	// needs verification does, even if it restored the very same bytes.
	db.Pending = &point
	write()
	libraryCall(t, b, q, lcPrior, 5)
	db.Pending, db.Points, db.Recheck = nil, []recoveryPoint{point}, &point.ID
	write()
	for _, op := range []uint32{lcCreate, lcPrior} {
		q.Op = op
		if err := b.libraryAction(q, &libraryResponse{}, time.UnixMilli(6)); !errors.Is(err, errOriginal) {
			t.Fatalf("operation %d accepted unverified restore: %v", op, err)
		}
	}
	db.Recheck = nil
	write()
	libraryCall(t, b, q, lcPrior, 7)
	libraryCall(t, b, q, lcCreate, 8)
}

func TestCopyRejectsChangedOrUnrelatedSource(t *testing.T) {
	for _, target := range []uint32{mods.Armoury, mods.Inferno} {
		t.Run(mods.Name(target), func(t *testing.T) { testRejectedCopy(t, target) })
	}
}

func testRejectedCopy(t *testing.T, target uint32) {
	t.Helper()
	b, q, original := sharedOriginal(t, 63)
	refuse := func(q libraryRequest, op uint32, want error) {
		t.Helper()
		q.Op = op
		if err := b.libraryAction(q, &libraryResponse{}, time.UnixMilli(10)); !errors.Is(err, want) {
			t.Fatalf("%d: got %v, wanted %v", op, err, want)
		}
	}
	refuse(q, lcPrior, errOriginal)
	b.play.Active = target
	refuse(q, lcCreate, errOriginal)
	bad := q
	bad.Proof = randomID()
	refuse(bad, lcPrior, errOriginal)
	bad = q
	bad.Mate[0] ^= 1
	refuse(bad, lcPrior, errRoster)
	bad = q
	bad.Partner[1] ^= 1
	refuse(bad, lcPrior, errRoster)
	before := libraryCall(t, b, q, lcPrior, 7).History[0]
	if err := os.WriteFile(filepath.Join(original.account, original.filenames()[0]), bytes.Repeat([]byte{2}, int(original.size)), 0600); err != nil {
		t.Fatal(err)
	}
	refuse(q, lcCreate, errOriginal)
	after := libraryCall(t, b, q, lcPrior, 9).History[0]
	if before != after {
		t.Fatal("the shared progress receipt includes pilot-specific equipment")
	}
	if !b.library.selected.empty() {
		t.Fatal("failure published a campaign")
	}
	bad = q
	bad.ID = randomID()
	refuse(bad, lcCreate, errOriginal)
	if r := libraryCall(t, b, bad, lcPrior, 10); r.History[0] == before {
		t.Fatal("receipt reused for a different campaign")
	}
}

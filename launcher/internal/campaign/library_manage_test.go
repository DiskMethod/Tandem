package campaign

import (
	"bytes"
	"encoding/binary"
	"errors"
	"os"
	"path/filepath"
	"testing"
	"time"
)

func management(q libraryRequest, op uint32, name string) libraryRequest {
	m := libraryRequest{Magic: libraryMagic, Session: q.Session, Serial: q.Serial, Owner: q.Owner, ID: q.ID, Op: op}
	copy(m.Name[:], name)
	return m
}

func managedSlot(t *testing.T, b *saveWorker, q libraryRequest, at int64) vault {
	t.Helper()
	libraryCall(t, b, q, lcCreate, at)
	slot := simulateSave(t, b, q, 4)
	libraryCall(t, b, q, lcBound, at+1)
	libraryCall(t, b, q, lcEntered, at+2)
	libraryCall(t, b, q, lcRelease, at+3)
	return slot
}

func TestManageLocalCampaign(t *testing.T) {
	b, q, v := libraryFixture(t)
	old := managedSlot(t, b, q, 10)
	second := q
	second.ID = randomID()
	other := managedSlot(t, b, second, 20)
	before, err := readLibrary(v)
	if err != nil {
		t.Fatal(err)
	}
	rename := management(q, lcRename, "NEW ALIAS")
	r := libraryCall(t, b, rename, lcRename, 30)
	if r.Last != second.ID || r.Total != 2 || zeroString(r.Cards[1].Name[:]) != "NEW ALIAS" || r.Cards[0].Flags&lcRepeated != 0 {
		t.Fatal("local title or last played incorrect", r)
	}
	after, err := readLibrary(v)
	a, _ := before.byID(q.ID)
	c, _ := after.byID(q.ID)
	if err != nil || !a.sameRun(c) || c.Name != a.Name || c.Entered != a.Entered || c.recoveryOwner() != a.recoveryOwner() {
		t.Fatal("rename changed identity or recency")
	}
	for _, path := range []string{campaignCopy, campaignIndex} {
		record, ok := readCard(v, filepath.Join(old.home, path), c.Slot)
		if !ok || record.displayName() != "NEW ALIAS" {
			t.Fatal("descriptor omitted alias", path)
		}
	}
	if r := libraryCall(t, b, q, lcSelect, 31); zeroString(r.Selected.Name[:]) != "NEW ALIAS" {
		t.Fatal("wrong selected name")
	}
	libraryCall(t, b, q, lcRelease, 32)
	firstFile := filepath.Join(old.account, old.filenames()[0])
	content, err := os.ReadFile(firstFile)
	if err != nil || !bytes.Equal(content, bytes.Repeat([]byte{4}, 16)) {
		t.Fatal("modified save during rename")
	}
	// Removing a neighboring slot leaves all unrelated and retail files alone.
	otherPath := filepath.Join(other.account, other.filenames()[0])
	for _, path := range []string{otherPath + ".bak", filepath.Join(v.account, "AC60000.sl2"), filepath.Join(v.account, TitleSave), filepath.Join(v.account, save)} {
		makeFile(t, path, "0123456789abcdef")
	}
	if e := other.backup(); e != nil {
		t.Fatal(e)
	}
	history, e := pairedStore(other, other.run.Partner)
	if e != nil {
		t.Fatal(e)
	}
	snapshot := filepath.Join(history.home, filenameFor(stamp([]byte("data"))))
	makeFile(t, snapshot, "data")
	makeFile(t, filepath.Join(history.home, recoverHistory), "bad")
	makeFile(t, filepath.Join(other.home, "Duo", "mine.txt"), "keep")
	remove := management(second, lcDelete, "")
	remove.Page = 1
	removed := libraryCall(t, b, remove, lcDelete, 33)
	if removed.Total != 1 || removed.Page != 0 || removed.Last != q.ID || zeroString(removed.Selected.Name[:]) != "NEW ALIAS" {
		t.Fatal("shelf was not refreshed")
	}
	for _, path := range []string{otherPath, otherPath + ".bak", snapshot, filepath.Join(other.home, "Duo", "backups.json"), filepath.Join(history.home, recoverHistory), filepath.Join(other.home, campaignIndex), filepath.Join(other.home, campaignCopy)} {
		if exists(path) {
			t.Fatal("remaining campaign data", path)
		}
	}
	for _, path := range []string{firstFile, filepath.Join(v.account, "AC60000.sl2"), filepath.Join(v.account, TitleSave), filepath.Join(v.account, save), filepath.Join(other.home, "Duo", "mine.txt")} {
		if !exists(path) {
			t.Fatal("unrelated file removed", path)
		}
	}
	if _, seen := b.library.visited[second.ID]; seen || b.backupVisitedCampaigns() != nil {
		t.Fatal("deleted campaign remained in exit backups")
	}
	if err := b.libraryAction(remove, &libraryResponse{}, time.Now()); !errors.Is(err, errSlot) {
		t.Fatal("stale delete", err)
	}
	second.Op = lcCreate
	if err := b.libraryAction(second, &libraryResponse{}, time.Now()); !errors.Is(err, errPrior) {
		t.Fatal("resurrected deleted run", err)
	}
	second.ID = randomID()
	next := libraryCall(t, b, second, lcCreate, 34)
	if next.Selected.Slot <= other.run.Slot {
		t.Fatal("numbered slot reused")
	}
}

func TestManageRejectUnsafeActions(t *testing.T) {
	b, q, _ := libraryFixture(t)
	remove := management(q, lcDelete, "")
	rename := management(q, lcRename, "RAVENS")
	reject := func(op libraryRequest, reason error) {
		t.Helper()
		if err := b.libraryAction(op, &libraryResponse{}, time.Now()); !errors.Is(err, reason) {
			t.Fatalf("got %v; need %v", err, reason)
		}
	}
	libraryCall(t, b, q, lcCreate, 1)
	reject(remove, errBusy)
	reject(rename, errBusy)
	slot := simulateSave(t, b, q, 1)
	libraryCall(t, b, q, lcBound, 2)
	reject(remove, errBusy)
	reject(rename, errBusy)
	libraryCall(t, b, q, lcEntered, 3)
	libraryCall(t, b, q, lcRelease, 4)
	b.controller.permit = &restorePermit{}
	reject(remove, errBusy)
	reject(rename, errBusy)
	b.controller.permit = nil
	reject(management(q, lcRename, "../DIR"), errLibrary)
	reject(management(q, lcDelete, "DUSK"), errLibrary)
	req := remove
	req.Partner = q.Partner
	reject(req, errLibrary)
	makeFile(t, slot.journalPath(), "pending")
	reject(rename, errBusy)
	reject(remove, errBusy)
	if err := os.Remove(slot.journalPath()); err != nil {
		t.Fatal(err)
	}
	path := filepath.Join(slot.account, slot.filenames()[1])
	if err := os.Symlink(filepath.Join(slot.account, slot.filenames()[0]), path); err == nil {
		reject(remove, errLibrary)
		if !slot.hasPrimary() {
			t.Fatal("invalid companion prompted partial deletion")
		}
	}
}

func TestDeleteUnfinishedMailbox(t *testing.T) {
	b, q, _ := libraryFixture(t)
	libraryCall(t, b, q, lcCreate, 10)
	libraryCall(t, b, q, lcRelease, 11)
	if err := b.libraryAction(management(q, lcRename, "RENAMED"), &libraryResponse{}, time.Now()); !errors.Is(err, errBusy) {
		t.Fatal("unfinished proposal renamed", err)
	}
	remove := management(q, lcDelete, "")
	remove.Serial = 7
	poll := func(req libraryRequest) libraryResponse {
		t.Helper()
		data, err := binary.Append(nil, binary.LittleEndian, req)
		if err != nil || atomicBytes(filepath.Join(b.support, libraryInbox), data) != nil {
			t.Fatal("inbox", err)
		}
		b.libraryPoll()
		var r libraryResponse
		reply, e := safeRead(filepath.Join(b.support, libraryOutbox), libraryResponseBytes)
		if e != nil {
			t.Fatal(e)
		}
		if _, e = binary.Decode(reply, binary.LittleEndian, &r); e != nil {
			t.Fatal(e)
		}
		return r
	}
	reply := poll(remove)
	if reply.Serial != 7 || reply.Code != lcOK || reply.Count != 0 || reply.Total != 0 || !reply.Last.empty() {
		t.Fatal("bad delete reply", reply)
	}
	q.ID = randomID()
	libraryCall(t, b, q, lcCreate, 12)
	libraryCall(t, b, q, lcRelease, 13)
	stale := management(q, lcDelete, "")
	for _, n := range []uint64{7, 6} {
		stale.Serial = n
		if poll(stale) != reply {
			t.Fatal("stale action changed reply")
		}
	}
	stale.Serial = 8
	stale.Op = lcList
	stale.ID = pointID{}
	if next := poll(stale); next.Total != 1 || next.Cards[0].ID != q.ID {
		t.Fatal("stale action changed campaign")
	}
}

func TestDeleteLegacyAndMissing(t *testing.T) {
	b, q, root := libraryFixture(t)
	original := filepath.Join(root.account, save)
	makeFile(t, original, "0123456789abcdef")
	libraryCall(t, b, q, lcLink, 1)
	q.Page = 1
	libraryCall(t, b, q, lcBound, 2)
	q.Page = 0
	libraryCall(t, b, q, lcEntered, 3)
	slot := b.library.visited[q.ID]
	libraryCall(t, b, q, lcRelease, 4)
	if err := os.Remove(filepath.Join(root.account, slot.filenames()[0])); err != nil {
		t.Fatal(err)
	}
	rename := management(q, lcRename, "MY DUO")
	if r := libraryCall(t, b, rename, lcRename, 5); r.Selected.Flags&lcNoFile == 0 || zeroString(r.Selected.Name[:]) != "MY DUO" {
		t.Fatal("a local rename must not recreate or relabel a missing save as healthy")
	}
	r := libraryCall(t, b, management(q, lcDelete, ""), lcDelete, 6)
	if r.Flags&lcLegacy != 0 || r.Total != 0 || !r.Last.empty() {
		t.Fatal("pre-migration save or deleted card resurfaced", r)
	}
	if err := slot.writeCard(); !errors.Is(err, errSlot) {
		t.Fatal("stale writer resurrected deleted card", err)
	}
	if data, e := os.ReadFile(original); e != nil || string(data) != "0123456789abcdef" {
		t.Fatal("old uncoupled save touched")
	}
}

func TestDeleteInterruptedRetry(t *testing.T) {
	b, q, v := libraryFixture(t)
	slot := managedSlot(t, b, q, 1)
	card := b.library.visited[q.ID].run
	// Simulate an interruption after removing the main save and secondary descriptor.
	record := deletion{ID: card.ID, Slot: card.Slot, Owner: card.Owner}
	if err := writeData(filepath.Join(slot.home, deletedCard), record); err != nil {
		t.Fatal(err)
	}
	for _, p := range []string{filepath.Join(slot.account, slot.filenames()[0]), filepath.Join(slot.home, campaignCopy)} {
		if err := os.Remove(p); err != nil {
			t.Fatal(err)
		}
	}
	l, err := readLibrary(v)
	if err != nil || len(l.cards) != 1 || l.cards[0].ID != q.ID {
		t.Fatal("missing-save row lost", err)
	}
	r := libraryCall(t, b, management(q, lcDelete, ""), lcDelete, 6)
	if r.Total != 0 || !r.Last.empty() {
		t.Fatal("retry did not finish the operation")
	}
}
